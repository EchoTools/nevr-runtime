#include "runtime/combat/combat.h"

#include <winsock2.h>
#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <deque>
#include <atomic>
#include <mutex>
#include <string>
#include <vector>

#include "core/logging.h"
#include "core/combat_balance/balance_values_gunpatch.h"
#include "core/combat_balance/balance_values.h"
#include "runtime/combat/barrier_copies.h"
#include "runtime/combat/capture_scores.h"
#include "runtime/combat/capture_time.h"
#include "runtime/combat/plugin_compat.h"
#include "runtime/combat/combat_wiring.h"
#include "runtime/combat/clean_exit.h"
#include "runtime/combat/combat_settings.h"
#include "runtime/combat/bindings/drone_script_surface.h"
#include "runtime/combat/drone.h"
#include "combat/drone/drone_follow_targets.h"
#include "runtime/combat/equip_cell.h"
#include "runtime/combat/item_use_relay.h"
#include "combat/item_use/item_use.h"
#include "combat/overcharge/overcharge.h"
#include "runtime/combat/bindings/apply_damage_pass_entry.h"
#include "combat/overcharge/heal_marker.h"
#include "combat/overcharge/self_cost.h"
#include "runtime/combat/bindings/heal_server_entry.h"
#include "runtime/combat/bindings/self_cost_pass.h"
#include "abi/echovr.h"
#include "runtime/hook/addresses.h"
#include "runtime/lifecycle/config.h"
#include "runtime/lifecycle/readable_memory.h"
#include "runtime/lifecycle/return_to_lobby_queue.h"
#include "runtime/combat/bindings/process_damage_pass_entry.h"
#include "runtime/combat/combat_edge.h"
#include "runtime/combat/podium_pages.h"
#include "runtime/combat/point_rate.h"
#include "runtime/combat/rules_state.h"
#include "runtime/combat/script_guard.h"
#include "runtime/combat/bindings/station_cells_entry.h"
#include "runtime/combat/tac_pick.h"
#include "runtime/combat/unlock_time.h"
#include "runtime/combat/write_gate.h"
#include "runtime/content/cargo_pin.h"
#include "runtime/compat/peer_message.h"
#include "runtime/compat/server_features.h"
#include "runtime/lifecycle/game_image_guard.h"
#include "runtime/lifecycle/service_config.h"
#include "runtime/patch/resource_override.h"

// The shared magazine script fix's PC binding (src/runtime/combat/bindings/shared_magazine.cpp): a binding has no header, so its one
// entry point is declared here, where it is called.
namespace nevr_combat::binding_shared_magazine {
void Register();
}  // namespace nevr_combat::binding_shared_magazine
// The DOT FIELD's two PC bindings (src/runtime/combat/bindings/dot_script.cpp and dot_trigger.cpp, ADR 0050 section 10). A binding is
// its .cpp and its fragment, with no header (cmake/NevrRuntimeBindings.cmake), so each one's entry point is declared here, where it
// is called.
namespace nevr_combat::binding_dot_script {
void Register();
}  // namespace nevr_combat::binding_dot_script
namespace nevr_combat::binding_dot_trigger {
void Register();
}  // namespace nevr_combat::binding_dot_trigger
// The UMBRAL VEIL wall's PC binding (src/runtime/combat/bindings/wall_script.cpp): the two node-entry detour rows and the
// checked global-length patch, registered in one call (ADR 0050 section 10; a binding has no header).
namespace nevr_combat::binding_wall_script {
void Register();
}  // namespace nevr_combat::binding_wall_script

namespace nevr_combat {

// The translocator's PC binding (src/runtime/combat/bindings/loc_script.cpp, #2242 H-LOC). A binding is its .cpp and its fragment,
// with no header (cmake/NevrRuntimeBindings.cmake), so its one entry point is declared here, where it is called.
namespace loc_script_binding {
void Register();
}  // namespace loc_script_binding

namespace {

// The cells Cat's scripts and his three plugins share: the zero tail of echovr.exe's last .data page, past its declared
// size (VirtualSize 0x108ca4 from VA 0x141ffc000), mapped read/write and never used by the game. Tokens, counters, the
// FX queue, the drone death token, the equip guard, the RULES mailbox: RVA 0x2104ca4 up to the page end 0x2105000.
constexpr std::uintptr_t kCellsRva = 0x2104ca4;
constexpr std::size_t kCellsLength = 0x2105000 - kCellsRva;

const char* OnOff(bool on) { return on ? "on" : "off"; }

void LogGroup(const GroupSpec& spec, const Setting& wanted, bool started, const char* reason) {
  if (!wanted.on) {
    Log(EchoVR::LogLevel::Info, "[NEVR.COMBAT] feature off name=\"%s\" key=combat.%s source=%s", spec.name, spec.key,
        SourceName(wanted.source));
  } else if (started) {
    Log(EchoVR::LogLevel::Info, "[NEVR.COMBAT] feature enabled name=\"%s\" key=combat.%s source=%s", spec.name, spec.key,
        SourceName(wanted.source));
  } else {
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.COMBAT] feature refused name=\"%s\" key=combat.%s source=%s reason=%s (the feature stays off)", spec.name,
        spec.key, SourceName(wanted.source), reason);
  }
}

// --- balance -----------------------------------------------------------------------------------------------------

std::mutex g_featuresLock;
std::vector<std::string> g_serverFeatures;  // guarded by g_featuresLock; set once by Install

std::mutex g_balanceLock;
std::deque<std::string> g_balanceBuffers;  // every buffer served stays valid for the process (the game keeps reading it)
int g_balanceOn = -1;                      // -1: not read yet

bool BalanceTransform(const void* original, uint64_t originalSize, const void** out, uint64_t* outSize, void*) {
  std::lock_guard<std::mutex> lock(g_balanceLock);
  if (g_balanceOn < 0) {
    const Settings s = ReadSettings([](const char* key) { return NevrCfgCombatValue(key); });
    const Setting& b = s.groups[static_cast<std::size_t>(Group::kBalance)];
    g_balanceOn = b.on ? 1 : 0;
    LogGroup(kGroups[static_cast<std::size_t>(Group::kBalance)], b, b.on, "");
  }
  if (g_balanceOn == 0) return false;
  std::string merged;
  std::size_t changed = 0;
  const balance::Result r = balance::ApplyShippedValues(static_cast<const std::uint8_t*>(original),
                                                        static_cast<std::size_t>(originalSize), &merged, &changed);
  if (r != balance::Result::kApplied) {
    Log(r == balance::Result::kUnchanged ? EchoVR::LogLevel::Info : EchoVR::LogLevel::Warning,
        "[NEVR.COMBAT] balance not applied resource=mp_weapon_settings result=%s size=%llu (the game's own values stay)",
        balance::ResultName(r), static_cast<unsigned long long>(originalSize));
    return false;
  }
  g_balanceBuffers.push_back(std::move(merged));
  *out = g_balanceBuffers.back().data();
  *outSize = g_balanceBuffers.back().size();
  Log(EchoVR::LogLevel::Info,
      "[NEVR.COMBAT] balance applied resource=mp_weapon_settings values=%llu size=%llu->%llu %s (the gun patch's differences and Cat's weapon tuning "
      "merged into the stock settings)",
      static_cast<unsigned long long>(changed), static_cast<unsigned long long>(originalSize),
      static_cast<unsigned long long>(*outSize),
      balance::ProbeText(balance::ReadProbe(static_cast<const std::uint8_t*>(*out), static_cast<std::size_t>(*outSize))).c_str());
  return true;
}

}  // namespace

void RegisterBalance() {
  const bool ok = RegisterResourceTransform(balance::kJsonResourceType, balance::kWeaponSettingsName, &BalanceTransform,
                                            nullptr, "EchoCombat balance values");
  Log(ok ? EchoVR::LogLevel::Info : EchoVR::LogLevel::Warning,
      "[NEVR.COMBAT] balance transform %s type=0x%016llx name=0x%016llx", ok ? "registered" : "not registered (no registry)",
      static_cast<unsigned long long>(balance::kJsonResourceType),
      static_cast<unsigned long long>(balance::kWeaponSettingsName));
}

void Install(std::uintptr_t gameBase, bool isServer) {
  static std::once_flag once;
  std::call_once(once, [gameBase, isServer] {
    const Settings s = ReadSettings([](const char* key) { return NevrCfgCombatValue(key); });
    const auto at = [&](Group g) -> const Setting& { return s.groups[static_cast<std::size_t>(g)]; };
    const auto spec = [](Group g) -> const GroupSpec& { return kGroups[static_cast<std::size_t>(g)]; };

    for (const Disabled& d : kNeverOn) {
      Log(EchoVR::LogLevel::Info, "[NEVR.COMBAT] feature disabled name=\"%s\" reason=\"%s\" (never on, whatever the config says)",
          d.name, d.reason);
    }

    // Every address Cat checks and writes is one build's: the runtime's image guard says this is that build (echovr.exe
    // 631547, sha256 b6d08277...2043; game_image_guard.cpp). Each site's own bytes are checked again before its write.
    if (!nevr_game_image_guard::IsSupportedGameModule(reinterpret_cast<const void*>(gameBase))) {
      for (const GroupSpec& g : kGroups) {
        if (g.group != Group::kBalance) LogGroup(g, at(g.group), false, "unsupported_game_build");
      }
      Log(EchoVR::LogLevel::Warning, "[NEVR.COMBAT] combat module not started reason=unsupported_game_build");
      return;
    }

    plugin_compat::InstallFaultHandler();

    // A stock-script fix, like the drone follow guard: the DOT FIELD's own script plays sounds that exist and stops
    // looking for a model it does not have (bindings/dot_script.cpp). It changes no gameplay value, so no group gates it.
    ::nevr_combat::binding_dot_script::Register();

    // A stock-script fix: a thrown DOT FIELD or drone no longer asks for a frisbee component it does not have, nor, when it
    // explodes, asks the engine to disable one (bindings/shared_magazine.cpp, its rules src/combat/shared_magazine/). It changes no
    // gameplay value, so no group gates it.
    ::nevr_combat::binding_shared_magazine::Register();

    // The DOT trigger fix (bindings/dot_trigger.cpp) gates on the script hook table, not a combat group, and the DOT FIELD has no
    // combat.* key of its own, so it is called ungated beside the DOT FIELD fix (#2805).
    ::nevr_combat::binding_dot_trigger::Register();

    // The shared cells are written by Cat's scripts and code alike: checked once against everything the runtime owns.
    const bool cells = GateWrite(reinterpret_cast<const void*>(gameBase + kCellsRva), kCellsLength,
                                 "EchoCombat .data-tail cells (tokens, counters, FX queue, RULES mailbox)");
    const char* const cellsRefused = "data_tail_cells_overlap";

    // The drone follow crash guard is a stock-game fix: it runs whatever combat.drone says. With combat.drone on, the drone's
    // observers go in first and hand the follow update its per-frame work (drone.h).
    const bool drone = at(Group::kDrone).on && cells;
    const nevr_combat::binding_follow_player_update::FrameWork work = drone ? drone::Start(gameBase, isServer) : nevr_combat::binding_follow_player_update::FrameWork{};
    const bool guard = nevr_combat::binding_follow_player_update::Install(gameBase, isServer, work);
    Log(guard ? EchoVR::LogLevel::Info : EchoVR::LogLevel::Warning,
        "[NEVR.COMBAT] feature %s name=\"drone follow crash guard\" group=stock-fixes va=0x%llx%s", guard ? "enabled" : "refused",
        static_cast<unsigned long long>(gameBase + nevr_combat_drone::kFollowUpdateRva),
        guard ? " (Follow skips while its target is null)" : " reason=hook_not_installed (see the lines above)");
    LogGroup(spec(Group::kDrone), at(Group::kDrone), guard && drone,
             !cells ? cellsRefused : "follow_update_hook_not_installed");
    // #2242: the drone's death explosion, from the stock drone script's dispatcher and two stubs (bindings/drone_script.cpp). It is
    // gated on the condition that installed the drone's own hooks (guard && drone), so it is not installed when they failed.
    if (guard && drone) nevr_combat::binding_drone_script::Register();

    const bool veilWanted = at(Group::kVeil).on && cells;
    const bool match = at(Group::kMatchControl).on && veilWanted;
    // #2876 (B1): the EquipInit tac mod pick is gated by combat.equip_init and combat.veil (the EC page it writes is the combat
    // net's); match control no longer gates it. The binding rides the combat net's start: installed before it, so the pick's slot
    // filter can be installed after. The observer and the slot filter are on together or not at all: when the filter is not
    // installed (refused, or the combat net did not start), the binding is taken back. A dispatch hook that failed leaves the
    // filter in place, so the binding stays, as it did before the move.
    const bool pickWanted = TacPickWanted(s, cells);
    const bool equipReady = !pickWanted || equip_init_bind::Install(gameBase);
    const bool veil = veilWanted && veilnet::Start(isServer, match, at(Group::kMedigun).on);
    // The pick's EC page (and the flag that publishes it to the observer's thread) is set after the binding, once the combat
    // net started: a call in the window before the page is set is not observed.
    const bool pick = pickWanted && veil && equipReady && tac_pick::Install(gameBase);
    // The slot filter rides the setters for the pick and for LOADOUTS; it goes in only when the pick's binding is bound (the
    // observer and the filter are on together or not at all).
    const bool slotsWanted = veil && SlotFilterWanted(s, cells);
    const bool slotsReady = !at(Group::kEquipInit).on || equipReady;
    if (slotsWanted && slotsReady) tac_pick::InstallSlots();
    if (pick && !tac_pick::SlotFilterInstalled() && equip_init_bind::Bound()) equip_init_bind::Remove();
    // The script guards read the tac mod VeilNet records from the player's profile update (equip_cell.h): with VeilNet off
    // nothing records it, so no guard would ever act.
    if (veil) script_guard::Register(reinterpret_cast<volatile std::uint64_t*>(gameBase + kEquipCellRva), isServer);
    // The equipment station's grids follow the cell counts VeilNet publishes for the tac mod list (station_cells_rules.h GameCellCounts);
    // with VeilNet off none is published and the station keeps its stock layout.
    if (veil) nevr_combat::binding_station_cells::Register();
    // The item-use relay (runtime/combat/item_use_relay.h, ADR 0050 rows 1 to 5): the UMBRAL VEIL, POINT, TRANSLOCATOR and OVERCHARGE
    // tokens travel as typed messages on the game's broadcaster (ADR 0051 rule 1). It rides combat.veil (D16) and the cells gate, since its
    // use counters and token blocks are in the cells region; it does not need VeilNet, which carries none of the four types.
    const bool itemUse = item_use_cutover::Start(veilWanted, isServer);
    // The translocator fix (bindings/loc_script.cpp, its rules src/combat/loc/loc_script_rules.h) takes the LOC token the item-use relay
    // adds and bumps the counter the relay reads. Both sit in the cells region GateWrite checked above, and the relay is armed only with
    // cells (veilWanted), so the fix is installed only where that check passed (#2805) and where its network half runs.
    if (itemUse) loc_script_binding::Register();
    // #2242 (H-BARR): the UMBRAL VEIL and NEUTRON barrier copies' marker and priming-hologram rows (barrier_copies.h). The copies
    // are the barrier VeilNet's tac mod uses, so they are registered where VeilNet runs, as the translocator fix is.
    if (veil) barrier_copies::Register();
    // #2242 (H-WALL-a): the barrier wall script's two node entries (0x6D30, 0x7190) run our reconstructed bodies, and its
    // global data length is patched for the decision cell. Registered where VeilNet runs, as the copies are; a wall is
    // created when the script loads.
    if (veil) nevr_combat::binding_wall_script::Register();
    LogGroup(spec(Group::kVeil), at(Group::kVeil), veil, !cells ? cellsRefused : "sendto_recvfrom_hooks_not_installed");
    LogGroup(spec(Group::kMatchControl), at(Group::kMatchControl), veilnet::MatchControlStarted(),
             !at(Group::kVeil).on ? "needs_combat.veil"
             : !cells             ? cellsRefused
             : !veil              ? "combat_net_not_started"
             : !veilnet::EventDispatchHooked() ? "event_dispatch_not_hooked"
                                               : "slot_setter_filter_not_installed");
  // #2876 (B1): with combat.equip_init off nothing is installed and the stock EquipInit runs. The pick no longer needs
  // combat.match_control. The state is the binding's, after the removal above (the slot filter failed).
  LogGroup(spec(Group::kEquipInit), at(Group::kEquipInit), equip_init_bind::Bound(),
           !at(Group::kVeil).on ? "needs_combat.veil"
           : !cells             ? cellsRefused
           : !veil              ? "veilnet_not_started"
                                : "binding_not_installed (see the lines above)");

    // POINT RATE and PAUSE also set how fast a capture point's points rise (point_rate.h), from the same mailbox.
    // The RULES page's starting scores reach the capture points through the same mailbox (capture_scores.h).
    // The RULES page's page 2 (LOADOUTS) pages on NEXT and starts where the mailbox's payload map says (podium_pages.h).
    if (veilnet::MatchControlStarted()) {
      point_rate::Register(reinterpret_cast<volatile std::uint8_t*>(gameBase + rules::kMailboxRva));
      capture_scores::Register(reinterpret_cast<volatile std::uint8_t*>(gameBase + rules::kMailboxRva));
      capture_time::Register(reinterpret_cast<volatile std::uint8_t*>(gameBase + rules::kMailboxRva));
      unlock_time::Register(reinterpret_cast<volatile std::uint8_t*>(gameBase + rules::kMailboxRva));
      podium_pages::Register();
    }

    const bool overcharge = at(Group::kOvercharge).on && cells && overcharge_cutover::Start(isServer, gameBase);
    // logging.md Rule 11: the settings PowerBoost (and MEDIGUN, when on) just read, by where each came from; the per-key
    // source lines are Debug (plugin_compat.cpp).
    if (overcharge) {
      const plugin_compat::IniSourceCounts sources = plugin_compat::IniSources();
      Log(EchoVR::LogLevel::Info,
          "[NEVR.COMBAT] PowerBoost settings read config_yaml=%d shipped=%d code=%d (a key config.yaml leaves out takes the "
          "value his release ships; code is a key his PowerBoost.ini does not carry)",
          sources.config, sources.shipped, sources.code);
    }
    LogGroup(spec(Group::kOvercharge), at(Group::kOvercharge), overcharge,
             !cells ? cellsRefused : "heal_damage_hooks_not_installed");
    // MEDIGUN does not run in this release: the OVERCHARGE path has no MEDIGUN, so the group is reported off whatever its setting says.
    LogGroup(spec(Group::kMedigun), at(Group::kMedigun), false, "not_in_this_release");

    // On by default, as his loader applies it on every start; the TerminateProcess stub is never written while combat.clean_exit is off.
    const bool cleanExit = at(Group::kCleanExit).on && clean_exit::Start();
    LogGroup(spec(Group::kCleanExit), at(Group::kCleanExit), cleanExit, "teardown_call_not_patched (see the line above)");

    int enabled = guard ? 1 : 0;
    enabled += (guard && drone) + veil + veilnet::MatchControlStarted() + overcharge + cleanExit;
    Log(EchoVR::LogLevel::Info,
        "[NEVR.COMBAT] combat module started server=%s features_enabled=%d drone=%s overcharge=%s medigun=%s veil=%s "
        "match_control=%s clean_exit=%s (balance is reported when mp_weapon_settings loads)",
        isServer ? "true" : "false", enabled, OnOff(guard && drone), OnOff(overcharge),
        OnOff(false), OnOff(veil), OnOff(veilnet::MatchControlStarted()),
        OnOff(cleanExit));

    // #2333: the features a server states to its clients, from what actually started (server_features.h). PLAN-v7 5.5 F7: a server
    // states EchoCombat only with a whole set of its own; its boot set was published in StartServer, before this Install (boot.cpp).
    const bool combatSet = nevr_cargo_pin::ServerHoldsSet();
    std::vector<std::string> features =
        nevr_server_features::CombatFeatures(veil, false, overcharge, combatSet);  // MEDIGUN is not stated: it does not run in this release
    if (isServer) {
      const bool noSet = nevr_server_features::WithheldForNoSet(veil, combatSet);
      Log(EchoVR::LogLevel::Info,
          "[NEVR.COMBAT] server features features=%s%s (the registration and the lobby settings carry them, so a client "
          "shows the EchoCombat tac mods only on a server that states them)",
          nevr_server_features::Joined(features).c_str(),
          noSet ? " reason=no_combat_set (this server holds no whole EchoCombat set, so it states none)"
                : "");
    }
    std::lock_guard<std::mutex> lock(g_featuresLock);
    g_serverFeatures = std::move(features);
  });
}

std::vector<std::string> ServerFeatures() {
  std::lock_guard<std::mutex> lock(g_featuresLock);
  return g_serverFeatures;
}

// ---- OVERCHARGE: the start from the ported path (combat.h, overcharge_cutover) ----------------------------------------------------------

namespace overcharge_cutover {

namespace {

// Set by Start when the heal and the process-damage pass-throughs are installed. A refusal the edge reports for good clears it.
bool g_wanted = false;
// Set once the damage path's rules pointer and clock are wired.
bool g_wired = false;

// WindowsHost's default clock (combat_host_windows.cpp SystemNowMs, GetTickCount64): the damage path's window times are read from the
// same clock as the rules' own.
std::uint64_t Clock() noexcept { return static_cast<std::uint64_t>(GetTickCount64()); }

// The heal route's use sink (heal_server.cpp, MarkerSink::send_use): a client's use of POWER BOOST goes to the server as the OVERCHARGE use
// message. The route can run on any thread and the host's Send requires the game-loop thread, so the sink only holds the use; SendHeldUse
// sends it from the frame.
std::mutex g_useLock;
nevr_combat::overcharge::PendingUse g_heldUse;
bool g_useWaitLogged = false;

void SendUseToAuthority(const nevr_combat::overcharge::OverchargeUse& use) {
  std::lock_guard<std::mutex> guard(g_useLock);
  if (g_heldUse.Refused()) {
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.COMBAT] overcharge use dropped reason=closed (OVERCHARGE is off: the edge refused a message type or was released, so the use is not held)");
    return;
  }
  if (g_heldUse.Hold(use, Clock())) {
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.COMBAT] overcharge use superseded damageable=%u (the use held for the game loop was replaced by a newer one)",
        static_cast<unsigned>(use.damageable));
  }
}

// Sends the held use from the game-loop thread. A use the authority is not ready for stays held: it is logged once as waiting, and sent on
// the first frame the connection takes it. A use still waiting after kHeldUseMaxMs is dropped with a log line.
void SendHeldUse(nevr_combat::overcharge::Messages<nevr_combat::WindowsHost>* messages) {
  std::lock_guard<std::mutex> guard(g_useLock);
  if (messages == nullptr) return;
  const nevr_combat::overcharge::PendingOutcome outcome =
      g_heldUse.Offer(Clock(), [messages](const nevr_combat::overcharge::OverchargeUse& use) {
        return messages->SendUse(use).status != nevr_combat::HostStatus::kNotReady;
      });
  switch (outcome) {
    case nevr_combat::overcharge::PendingOutcome::kWaiting:
      if (!g_useWaitLogged) {
        g_useWaitLogged = true;
        Log(EchoVR::LogLevel::Info,
            "[NEVR.COMBAT] overcharge use waiting for the authority connection (not_ready); it is sent when the connection takes it");
      }
      break;
    case nevr_combat::overcharge::PendingOutcome::kExpired:
      g_useWaitLogged = false;
      Log(EchoVR::LogLevel::Warning,
          "[NEVR.COMBAT] overcharge use dropped reason=expired (it waited for the authority longer than the limit and was not sent)");
      break;
    case nevr_combat::overcharge::PendingOutcome::kSent:
      g_useWaitLogged = false;
      break;
    case nevr_combat::overcharge::PendingOutcome::kNone:
      break;
  }
}

// The link cone's sends (bindings/update_active_heal_bubble.cpp SetConeRoute): a link or unlink the reconstructed body names goes out as the
// OVERCHARGE message. The body runs on the game-loop thread, the thread the host's Send needs.
void SendConeLink(const nevr_combat::overcharge::OverchargeLink& link) {
  if (auto* messages = nevr_combat_edge::Overcharge()) (void)messages->SendLink(link);
}
void SendConeUnlink(const nevr_combat::overcharge::OverchargeUnlink& unlink) {
  if (auto* messages = nevr_combat_edge::Overcharge()) (void)messages->SendUnlink(unlink);
}

// OVERCHARGE's cost to its user (self_cost.h): the server takes it from the game's frame, through the apply path (bindings/self_cost_pass.h). The
// flag says this process is the server, and only when the owner's switch is on (self_cost.h kSelfCostShips): a client never takes it (the use
// reaches the server as the OVERCHARGE message, and the server's windows are the clock's input), and with the switch off the whole cost path is
// inert and OVERCHARGE ships without its cost.
bool g_selfCostServer = false;
// Set by Start once the declined sinks are set: the per-frame flush has something to write through.
bool g_declinedSinks = false;
nevr_combat::overcharge::SelfCostClock g_selfCost;
std::atomic<bool> g_selfCostRefusedLogged{false};
std::atomic<bool> g_selfCostNotOwnedLogged{false};

// True while the net game is in a match (EchoVR::NetGameState::InGame): the damageable system the apply path last ran on belongs to the level
// of that match. The state is the net game's first field (hook/addresses.h NETGAME_STATE_OFFSET); the net game is read from the game context as
// the game's own GetNetGameFromContext does.
bool NetGameInGame() {
  if (g_pGame == nullptr ||
      !nevr_crash_recovery::IsReadableMemory(g_pGame, nevr_patch_addresses::CONTEXT_NETGAME_OFFSET + sizeof(void*))) {
    return false;
  }
  const void* const netGame = nevr_return_to_lobby_queue::NetGameFromContext(g_pGame);
  if (netGame == nullptr ||
      !nevr_crash_recovery::IsReadableMemory(netGame, nevr_patch_addresses::NETGAME_STATE_OFFSET + sizeof(std::uint32_t))) {
    return false;
  }
  std::uint32_t state = 0;
  std::memcpy(&state, static_cast<const std::uint8_t*>(netGame) + nevr_patch_addresses::NETGAME_STATE_OFFSET, sizeof state);
  return state == static_cast<std::uint32_t>(EchoVR::NetGameState::InGame);
}

// Whether the peer that sent an OVERCHARGE use owns the damageable the use names. A client names its own damageable, and the server can read
// only what the client claims: ADR 0050 section 3 leaves the sender-to-damageable check open ("Open: whether the server can check that ... an
// overcharge_*'s damageable belongs to the sender"). No mapping from a peer to its damageable is established in this tree, so no use is
// owned, and the cost is taken from nobody: taking it from a damageable a client merely names would let a client damage another player.
// Until this answers, OVERCHARGE has no cost to its user (the debt row of the commit that adds the cost names the owner and what ends it).
// This function is the (a) half of the cost: it is reached only from TickSelfCost, which does not run while the owner's switch is off
// (self_cost.h kSelfCostShips), so this answer and the switch land together.
bool OwnsDamageable(std::uint64_t /*peer*/, std::uint32_t /*damageable*/) { return false; }

// One server frame of the cost. A step that faulted ends that window's cost and says so; a window past the clock's slots, and a window whose
// sender's ownership cannot be shown, are each logged once.
void TickSelfCost(nevr_combat::overcharge::Messages<nevr_combat::WindowsHost>* messages) {
  if (!g_selfCostServer || messages == nullptr) return;
  if (nevr_combat::binding_apply_damage_pass::t_apply.inApply) return;  // this frame runs inside an apply on this thread (the frame driver is the game's
                                                           // clock call, which game code may make at any point): the next frame ticks the
                                                           // cost, so the step never applies from inside an apply
  if (!NetGameInGame()) {
    // Out of a match the damageable system is being rebuilt, and the pointer the apply path saw may be freed: forget it. The first hit of the
    // next match notes the new one.
    nevr_combat::binding_apply_damage_pass::g_last_system.store(nullptr, std::memory_order_release);
    return;
  }
  g_selfCost.Tick(
      messages->Rules(), Clock(), &OwnsDamageable,
      [](std::uint32_t damageable) {
        const nevr_combat::overcharge::SelfCostStep step = nevr_combat::binding_self_cost::Step(damageable);
        if (step == nevr_combat::overcharge::SelfCostStep::kFaulted) {
          Log(EchoVR::LogLevel::Warning,
              "[NEVR.COMBAT] overcharge cost stopped damageable=%u reason=step_faulted (the read of the user's row or the apply faulted, or the guard "
              "or the stock apply is not installed; the cost ends for this use and a later use starts it again)",
              static_cast<unsigned>(damageable));
        }
        return step;
      },
      [](std::uint32_t damageable, std::uint64_t endMs) {
        Log(EchoVR::LogLevel::Info,
            "[NEVR.COMBAT] overcharge cost started damageable=%u amount=%.1f tick_ms=%llu ends_ms=%llu lethal=%s (the user takes the amount every tick "
            "while the use lasts, and never the last point of health)",
            static_cast<unsigned>(damageable), static_cast<double>(nevr_combat::overcharge::kSelfDamagePerTick),
            static_cast<unsigned long long>(nevr_combat::overcharge::kSelfDamageTickMs), static_cast<unsigned long long>(endMs),
            nevr_combat::overcharge::kSelfDamageLethal ? "true" : "false");
      },
      [](std::uint32_t damageable, nevr_combat::overcharge::SelfCostRefusal why) {
        const bool notOwned = why == nevr_combat::overcharge::SelfCostRefusal::kNotOwned;
        if ((notOwned ? g_selfCostNotOwnedLogged : g_selfCostRefusedLogged).exchange(true, std::memory_order_relaxed)) return;
        if (notOwned) {
          Log(EchoVR::LogLevel::Warning,
              "[NEVR.COMBAT] overcharge cost not taken damageable=%u reason=owner_unverified (the server cannot show that the sender of the use owns "
              "that damageable, so no cost is taken from it; later ones are not logged)",
              static_cast<unsigned>(damageable));
        } else {
          Log(EchoVR::LogLevel::Warning,
              "[NEVR.COMBAT] overcharge cost not started damageable=%u reason=no_free_slot slots=%zu (this user pays no cost; later ones are not logged)",
              static_cast<unsigned>(damageable), nevr_combat::overcharge::kSelfCostSlots);
        }
      });
}

// The lines of a declined marker (a use or link whose value rounds out of its band): never a buff and never a heal, counted, and written by
// the rule's DeclinedCount (heal_marker.h) as EchoCombat's Hooked_Heal wrote them. Rule 4: the amount and the damageable are numbers.
void ReportDeclined(const nevr_combat::overcharge::DeclinedReport& report, float amount, std::uint32_t damageable) {
  if (report.first) {
    Log(EchoVR::LogLevel::Info,
        "[NEVR.COMBAT] declined marker route first call thread=%lu (the thread the heal route runs on; the count and the flush are guarded by one lock)",
        static_cast<unsigned long>(GetCurrentThreadId()));
  }
  switch (report.line) {
    case nevr_combat::overcharge::DeclinedLine::kEach:
      Log(EchoVR::LogLevel::Warning,
          "[NEVR.COMBAT] marker declined damageable=%u amount=%.2f count=%u (its value rounds out of its band: no buff, and not a heal)",
          static_cast<unsigned>(damageable), static_cast<double>(amount), static_cast<unsigned>(report.count));
      break;
    case nevr_combat::overcharge::DeclinedLine::kFirstRest:
      Log(EchoVR::LogLevel::Warning,
          "[NEVR.COMBAT] declined markers count=%u so far (later ones are counted, not logged, and the count follows at most every 10 s)",
          static_cast<unsigned>(report.count));
      break;
    case nevr_combat::overcharge::DeclinedLine::kSummary:
      Log(EchoVR::LogLevel::Warning,
          "[NEVR.COMBAT] declined markers count=%u so far (the ones since the last line are counted, not logged)",
          static_cast<unsigned>(report.count));
      break;
    case nevr_combat::overcharge::DeclinedLine::kNone:
      break;
  }
}

// The flush: the count no line covered, once no decline has come for the quiet period.
void ReportDeclinedFlushed(std::uint32_t count) {
  Log(EchoVR::LogLevel::Warning,
      "[NEVR.COMBAT] declined markers count=%u in all (the ones since the last line are counted, not logged, and none has come for 10 s)",
      static_cast<unsigned>(count));
}

// The edge refused a message type for good: OVERCHARGE is off, no use is held from now on, and a use held now is released with its log.
void RefuseUses() {
  std::lock_guard<std::mutex> guard(g_useLock);
  g_useWaitLogged = false;
  if (g_heldUse.Refuse()) {
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.COMBAT] overcharge use dropped reason=refused (a use was still held when the edge refused a message type, and was not sent)");
  }
}

// The combat edge was released (it shut down): a use still held is dropped and logged. It runs on the game-loop thread, from the first
// frame after the release, since the frame is the only place that runs.
void DropHeldUse() {
  std::lock_guard<std::mutex> guard(g_useLock);
  g_useWaitLogged = false;
  // The release closes the use path for good, as a refusal does: no use is held after it, and a later use is logged as closed.
  if (g_heldUse.Refuse()) {
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.COMBAT] overcharge use dropped reason=edge_released (a use was still held when the combat edge shut down, and was not sent)");
  }
}

}  // namespace

bool Start(bool isServer, std::uintptr_t imageBase) {
  // The heal route's seam is set before its hook can attach (heal_server.cpp RouteMarker). A server takes no marker there: the use comes to
  // it as the OVERCHARGE message. A client sends its use as that message.
  nevr_combat::binding_heal_server::SetMarkerRoute(&SendUseToAuthority, &Clock, isServer);
  // The cost's one decision point: the owner's switch (self_cost.h kSelfCostShips) and the role, through the one helper that reads both, so
  // flipping the switch enables or disables the whole cost path and nothing else changes. With it off, TickSelfCost returns before any cost work.
  g_selfCostServer = nevr_combat::overcharge::SelfCostEnabledFor(nevr_combat::overcharge::kSelfCostShips, isServer);
  nevr_combat::binding_heal_server::SetDeclinedSinks(&ReportDeclined, &ReportDeclinedFlushed);
  g_declinedSinks = true;
  // The shooter lookup's edges are set before the apply pass-through attaches, and the damage hook attaches after both (its first hit must
  // see the lookup). Cat's Install gates the apply path and the lookup to the server (EchoCombat's Install, `if (g_server && ...)`).
  bool shooterLookup = false;
  bool apply = false;
  if (isServer) {
    shooterLookup = nevr_combat::binding_process_damage_pass::InstallShooterLookup(imageBase);
    apply = nevr_combat::binding_apply_damage_pass::InstallApplyDamageAndNotify(imageBase);
  }
  // The heal entry is the damageable subsystem's (ADR 0039 decision 5): it installs whenever a consumer is enabled, whether or not the damage
  // hook installed, because its ordinary path (the reconstructed HealServer body) does not depend on OVERCHARGE's damage rules. OVERCHARGE
  // supplies the marker input through SetMarkerRoute above. A refused damage install leaves OVERCHARGE unwired (g_wanted is false) and turns
  // the marker input off (SetMarkerInput below), so the entry runs only the ordinary path. A refused heal install after a good damage install
  // leaves the damage hook, which runs the stock function (no rules are wired, since g_wanted is false).
  const bool damage = nevr_combat::binding_process_damage_pass::InstallProcessDamageServer(imageBase);
  nevr_combat::binding_heal_server::SetMarkerInput(damage);
  const bool heal = nevr_combat::binding_heal_server_install::InstallHealServer(imageBase);
  // The damageable subsystem's other binding: the game's heal bubble update is replaced by the reconstructed body, whose radius test calls
  // the OVERCHARGE link cone. It installs whenever the OVERCHARGE group starts, on either role; a refusal (prologue, the stacking switch's
  // word, the attach) logs its reason and leaves the stock update running.
  const bool cone = nevr_combat::binding_update_active_heal_bubble_install::InstallUpdateActiveHealBubble(imageBase);
  g_wanted = heal && damage;
  if (g_wanted) {
    Log(EchoVR::LogLevel::Info,
        "[NEVR.COMBAT] overcharge hooks installed server=%s heal=%s damage=%s apply=%s shooter_lookup=%s cone=%s (heal is the damageable subsystem's entry; damage and apply run the stock function with OVERCHARGE's input)",
        OnOff(isServer), OnOff(heal), OnOff(damage), isServer ? OnOff(apply) : "server_only", isServer ? OnOff(shooterLookup) : "server_only",
        OnOff(cone));
  } else {
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.COMBAT] overcharge not started server=%s heal=%s damage=%s cone=%s (the OVERCHARGE rules are not wired; ordinary damage runs the "
        "stock function and ordinary heals run the %s function)",
        OnOff(isServer), OnOff(heal), OnOff(damage), OnOff(cone),
        heal && nevr_combat::binding_heal_server::BodyEnabled() ? "reconstructed" : "stock");
  }
  return g_wanted;
}

void OnFrame() {
  // The flush runs whenever the declined sinks are set, above the wiring's early returns: after a refusal or an edge release the marker input is
  // still on, and the count of the last declines is still owed its line. EchoCombat flushed from the heal bubble update, which runs every frame
  // on both roles; this tick does the same on the game's frame without a hook on that function.
  if (g_declinedSinks) nevr_combat::binding_heal_server::FlushDeclinedMarkers();
  // The heals the body queued on the game's deferred method queue and the queue stand-in dropped (the binding's debt row): a rise is the
  // live sighting that decides the debt's end condition.
  const std::uint64_t queuedDrops = nevr_combat::binding_update_active_heal_bubble::TakeDeferredDrops();
  if (queuedDrops != 0) {
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.COMBAT] heal queued off the main thread dropped count=%llu (the body reached the game's deferred-queue path, whose PC layout "
        "is not wired; the heal was lost)",
        static_cast<unsigned long long>(queuedDrops));
  }
  if (!g_wanted) return;
  nevr_combat::overcharge::Messages<nevr_combat::WindowsHost>* messages = nevr_combat_edge::Overcharge();
  if (g_wired && messages == nullptr) {
    // The edge was released: nothing more is wired, and a use still held is dropped with its log.
    DropHeldUse();
    g_wired = false;
    g_wanted = false;
    return;
  }
  if (!g_wired) {
    // The edge's first frame has created its host, so the registration can be asked for now. A type the broadcaster cannot take yet is
    // kRegistered too: the host's own tick asks again each frame (combat_host_windows.h, Tick).
    const nevr_combat_edge::OverchargeInstall installed = nevr_combat_edge::InstallOvercharge(true);
    const bool registered = installed == nevr_combat_edge::OverchargeInstall::kRegistered ||
                            installed == nevr_combat_edge::OverchargeInstall::kAlreadyInstalled;
    const bool refused = installed == nevr_combat_edge::OverchargeInstall::kRefused;
    switch (nevr_combat::overcharge::WireStepFor(registered, refused)) {
      case nevr_combat::overcharge::WireStep::kRefuse:
        g_wanted = false;
        RefuseUses();
        Log(EchoVR::LogLevel::Warning,
            "[NEVR.COMBAT] overcharge not wired reason=refused (the edge refused a message type; the stock functions run)");
        return;
      case nevr_combat::overcharge::WireStep::kWait:
        return;  // kNoEdge: the edge has no host yet; asked again next frame
      case nevr_combat::overcharge::WireStep::kWire:
        break;
    }
    messages = nevr_combat_edge::Overcharge();
    if (messages == nullptr) return;
    nevr_combat::binding_process_damage_pass::g_now_ms = &Clock;
    nevr_combat::binding_process_damage_pass::g_rules = &messages->Rules();
    g_wired = true;
    // The link cone's route: the body's cone seam sends through these, with this client's use (heal entry). The body itself installs only
    // after its gate has passed; SetConeRoute is harmless while it is inert.
    nevr_combat::binding_update_active_heal_bubble::SetConeRoute(&SendConeLink, &SendConeUnlink, nevr_combat::binding_heal_server::ClientUseState());
    Log(EchoVR::LogLevel::Info, "[NEVR.COMBAT] overcharge wired: the damage path reads the rules, the messages are registered, and the link cone's route is set");
  }
  if (messages != nullptr) messages->Tick();
  SendHeldUse(messages);
  TickSelfCost(messages);
}

}  // namespace overcharge_cutover

// ---- the item-use relay: the start (combat.h, item_use_cutover) ------------------------------------------------------------------------

namespace item_use_cutover {

namespace {

// Set by Start; cleared once the edge is released. The game-loop thread is the only reader and writer after Start, which runs at boot
// before the first frame that reads them.
bool g_armed = false;
bool g_server = false;
// Set once Install has run on the edge's host: the relay exists, and its listeners (the ones the host took) point at it.
bool g_installed = false;

const char* RoleWord(bool server) { return server ? "server" : "client"; }

}  // namespace

bool Start(bool wanted, bool isServer) {
  g_armed = wanted;
  g_server = isServer;
  if (wanted) {
    Log(EchoVR::LogLevel::Info,
        "[NEVR.COMBAT] item_use relay armed role=%s (the UMBRAL VEIL, POINT, TRANSLOCATOR and OVERCHARGE tokens travel as the typed "
        "item-use messages on the game's broadcaster; the relay installs on the first frame that has the combat edge)",
        RoleWord(isServer));
  }
  return wanted;
}

void OnFrame() {
  if (!g_armed) return;
  nevr_combat::WindowsHost* host = nevr_combat_edge::Host();
  if (g_installed && host == nullptr) {
    // The edge was released: its Release removed the combat listeners before the host, so nothing points at the relay any more and it
    // can go. It is not installed again (the edge creates no host after its Shutdown).
    nevr_item_use_relay::Shutdown();
    g_installed = false;
    g_armed = false;
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.COMBAT] item_use relay released role=%s (the combat edge shut down: no item-use token is sent or taken from now on)",
        RoleWord(g_server));
    return;
  }
  if (!g_installed) {
    if (host == nullptr) return;  // the edge has no host yet: asked again next frame
    nevr_item_use_relay::Inputs inputs;
    inputs.matchPeers = &nevr_peer_message::MatchPeers;
    const nevr_combat::HostStatus status = nevr_item_use_relay::Install(*host, g_server, inputs);
    // Installed whatever the status: a type the host took has its listener pointing at the relay, so the relay stays for the process.
    // A type the host refused for good is named in the edge's own Warning, and the relay's `item_use relay installed` record counts it.
    g_installed = true;
    if (status == nevr_combat::HostStatus::kOk) {
      Log(EchoVR::LogLevel::Info,
          "[NEVR.COMBAT] item_use relay wired role=%s status=ok (the five item-use types are bound or waiting for the broadcaster)",
          RoleWord(g_server));
    } else {
      Log(EchoVR::LogLevel::Warning,
          "[NEVR.COMBAT] item_use relay wired role=%s status=%s (the host refused at least one item-use type for good: that "
          "type's tokens do not travel; the types it took still do)",
          RoleWord(g_server), nevr_combat::item_use::StatusToken(status));
    }
  }
  nevr_item_use_relay::OnFrame();
}

}  // namespace item_use_cutover

}  // namespace nevr_combat
