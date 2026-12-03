#include "runtime/combat/combat.h"

#include <winsock2.h>
#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <deque>
#include <atomic>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "core/logging.h"
#include "core/combat_balance/balance_values_gunpatch.h"
#include "core/combat_balance/balance_values.h"
#include "runtime/combat/settings_read.h"
#include "runtime/combat/fault_contain.h"
#include "runtime/combat/combat_wiring.h"
#include "runtime/combat/combat_settings.h"
#include "runtime/combat/bindings/drone_script_surface.h"
#include "runtime/combat/drone.h"
#include "combat/drone/drone_follow_targets.h"
#include "runtime/combat/equip_cell.h"
#include "runtime/combat/item_use_relay.h"
#include "combat/item_use/item_use.h"
#include "combat/overcharge/overcharge.h"
#include "runtime/combat/bindings/apply_damage_pass_entry.h"
#include "runtime/combat/bindings/damageable_enable_pass_entry.h"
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
#include "runtime/combat/rules_state.h"
#include "runtime/combat/script_guard.h"
#include "runtime/combat/bindings/station_cells_entry.h"
#include "runtime/combat/tac_pick.h"
#include "runtime/patch/ec_rules.h"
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
// The barrier copies' PC binding (src/runtime/combat/bindings/barrier_copies.cpp): the four priming ShowModel node rows of UMBRAL VEIL's and
// NEUTRON's barrier copies (ADR 0050 section 10; a binding has no header).
namespace nevr_combat::binding_barrier_copies {
void Register();
}  // namespace nevr_combat::binding_barrier_copies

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

// `stateLevel` is the level of the on and off lines: Debug for a group the install's completion line carries (Rule 13), Info for a
// group it does not (the balance group, read when mp_weapon_settings loads: Rule 11, its config decision is logged at Info).
// A value that is not a boolean keeps the default and says so in `source=unrecognised` (combat_settings.h): that line is a Warning
// whatever `stateLevel` is, so an operator's wrong value reaches the Info log (Rule 6; docs/reference/example-config.yaml).
void LogGroup(const GroupSpec& spec, const Setting& wanted, bool started, const char* reason,
              EchoVR::LogLevel stateLevel = EchoVR::LogLevel::Debug) {
  if (wanted.source == Source::kUnrecognised && stateLevel < EchoVR::LogLevel::Warning) stateLevel = EchoVR::LogLevel::Warning;
  if (!wanted.on) {
    Log(stateLevel, "[NEVR.COMBAT] feature off name=\"%s\" key=combat.%s source=%s", spec.name, spec.key,
        SourceName(wanted.source));
  } else if (started) {
    Log(stateLevel, "[NEVR.COMBAT] feature enabled name=\"%s\" key=combat.%s source=%s", spec.name, spec.key,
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
    LogGroup(kGroups[static_cast<std::size_t>(Group::kBalance)], b, b.on, "", EchoVR::LogLevel::Info);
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
      Log(EchoVR::LogLevel::Debug, "[NEVR.COMBAT] feature disabled name=\"%s\" reason=\"%s\" (never on, whatever the config says)",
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

    nevr_combat::contain::Install();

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

    // The drone follow update fix is a stock-game fix: it runs whatever combat.drone says. With combat.drone on, the drone's
    // observers go in first and hand the follow update its per-frame work (drone.h).
    const bool drone = at(Group::kDrone).on && cells;
    const nevr_combat::binding_follow_player_update::FrameWork work = drone ? drone::Start(gameBase, isServer) : nevr_combat::binding_follow_player_update::FrameWork{};
    const bool guard = nevr_combat::binding_follow_player_update::Install(gameBase, isServer, work);
    Log(guard ? EchoVR::LogLevel::Debug : EchoVR::LogLevel::Warning,
        "[NEVR.COMBAT] feature %s name=\"drone follow update\" group=stock-fixes va=0x%llx%s", guard ? "enabled" : "refused",
        static_cast<unsigned long long>(gameBase + nevr_combat_drone::kFollowUpdateRva),
        guard ? " (the orbit target is looked up each frame; the step skips while it is null)" :" reason=hook_not_installed (see the lines above)");
    LogGroup(spec(Group::kDrone), at(Group::kDrone), guard && drone,
             !cells ? cellsRefused : "follow_update_hook_not_installed");
    // #2242: the drone's death explosion, from the stock drone script's dispatcher and two stubs (bindings/drone_script.cpp). It is
    // gated on the condition that installed the drone's own hooks (guard && drone), so it is not installed when they failed.
    if (guard && drone) nevr_combat::binding_drone_script::Register();

    const bool veilWanted = at(Group::kVeil).on && cells;
    // #2876 (B1): the EquipInit tac mod pick is gated by combat.equip_init and combat.veil (the EC page it writes is the combat
    // net's); match control no longer gates it. The binding rides the combat net's start: installed before it, so the pick's slot
    // filter can be installed after. The observer and the slot filter are on together or not at all: when the filter is not
    // installed (refused, or the combat net did not start), the binding is taken back. A dispatch hook that failed leaves the
    // filter in place, so the binding stays, as it did before the move.
    const bool pickWanted = TacPickWanted(s, cells);
    const bool equipReady = !pickWanted || equip_init_bind::Install(gameBase);
    // The EC page's cells are the only net the kept bindings need; the datagram transport is gone (RULES, LOADOUTS, SERIES-10 and
    // PAUSE are cut to v6.21.0, POR).
    const bool veil = veilWanted;
    // The pick's EC page (and the flag that publishes it to the observer's thread) is set after the binding, once the combat
    // net started: a call in the window before the page is set is not observed.
    const bool pick = pickWanted && veil && equipReady && tac_pick::Install(gameBase);
    // The slot filter rides the setters for the pick and for LOADOUTS; it goes in only when the pick's binding is bound (the
    // observer and the filter are on together or not at all).
    const bool slotsWanted = veil && SlotFilterWanted(s, cells);
    const bool slotsReady = !at(Group::kEquipInit).on || equipReady;
    if (slotsWanted && slotsReady) tac_pick::InstallSlots();
    if (pick && !tac_pick::SlotFilterInstalled() && equip_init_bind::Bound()) equip_init_bind::Remove();
    // The script guards read the tac mod records from the player's profile update (equip_cell.h): with combat.veil off
    // nothing records it, so no guard would ever act.
    if (veil) script_guard::Register(reinterpret_cast<volatile std::uint64_t*>(gameBase + kEquipCellRva), isServer);
    // The equipment station's grids follow the cell counts the EC page publishes for the tac mod list (station_cells_rules.h GameCellCounts);
    // with combat.veil off none is published and the station keeps its stock layout.
    if (veil) nevr_combat::binding_station_cells::Register();
    // The item-use relay (runtime/combat/item_use_relay.h, ADR 0050 rows 1 to 5): the UMBRAL VEIL, POINT, TRANSLOCATOR and OVERCHARGE
    // tokens travel as typed messages on the game's broadcaster (ADR 0051 rule 1). It rides combat.veil (D16) and the cells gate, since its
    // use counters and token blocks are in the cells region; it does not need the datagram transport, which carries none of the four types.
    const bool itemUse = item_use_cutover::Start(veilWanted, isServer);
    // The translocator fix (bindings/loc_script.cpp, its rules src/combat/loc/loc_script_rules.h) takes the LOC token the item-use relay
    // adds and bumps the counter the relay reads. Both sit in the cells region GateWrite checked above, and the relay is armed only with
    // cells (veilWanted), so the fix is installed only where that check passed (#2805) and where its network half runs.
    if (itemUse) loc_script_binding::Register();
    // #2242 (H-BARR): the UMBRAL VEIL and NEUTRON barrier copies' priming-hologram node rows (bindings/barrier_copies.cpp). The
    // copies are the barrier copies the tac mod uses, so they are registered where the veil group runs, as the translocator fix is.
    if (veil) nevr_combat::binding_barrier_copies::Register();
    // #2242 (H-WALL-a): the barrier wall script's two node entries (0x6D30, 0x7190) run our reconstructed bodies, and its
    // global data length is patched for the decision cell. Registered where the veil group runs, as the copies are; a wall is
    // created when the script loads.
    if (veil) nevr_combat::binding_wall_script::Register();
    LogGroup(spec(Group::kVeil), at(Group::kVeil), veil, cellsRefused);
    LogGroup(spec(Group::kMatchControl), at(Group::kMatchControl), false, "cut_to_v6.21.0");
  // #2876 (B1): with combat.equip_init off nothing is installed and the stock EquipInit runs. The pick no longer needs
  // combat.match_control. The state is the binding's, after the removal above (the slot filter failed).
  LogGroup(spec(Group::kEquipInit), at(Group::kEquipInit), equip_init_bind::Bound(),
           !at(Group::kVeil).on ? "needs_combat.veil"
           : !cells             ? cellsRefused
                                : "binding_not_installed (see the lines above)");

    const bool overcharge = at(Group::kOvercharge).on && cells && overcharge_cutover::Start(isServer, gameBase);
    // logging.md Rule 11: the settings PowerBoost (and MEDIGUN, when on) just read, by where each came from; the per-key
    // source lines are Debug (plugin_compat.cpp).
    if (overcharge) {
      const nevr_combat::settings_read::SourceCounts sources = nevr_combat::settings_read::Sources();
      Log(EchoVR::LogLevel::Info,
          "[NEVR.COMBAT] PowerBoost settings read config_yaml=%d shipped=%d code=%d (a key config.yaml leaves out takes the "
          "value the release ships; code is a key it does not carry)",
          sources.config, sources.shipped, sources.code);
    }
    LogGroup(spec(Group::kOvercharge), at(Group::kOvercharge), overcharge,
             !cells ? cellsRefused : "heal_damage_hooks_not_installed");
    // The cooldown node observer serves OVERCHARGE, UMBRAL VEIL and POINT: one owner of the node (ADR 0039), installed when any of them runs.
    if (itemUse || overcharge) overcharge_cutover::StartLocalUse(isServer, gameBase);
    // MEDIGUN does not run in this release: the OVERCHARGE path has no MEDIGUN, so the group is reported off whatever its setting says.
    LogGroup(spec(Group::kMedigun), at(Group::kMedigun), false, "not_in_this_release");

    // The set check first: the features this process states, and whether a server with no whole set states none (#2333).
    const bool combatSet = nevr_cargo_pin::ServerHoldsSet();
    std::vector<std::string> features =
        nevr_server_features::CombatFeatures(veil, false, overcharge, combatSet);  // MEDIGUN is not stated: it does not run in this release
    const bool noSet = isServer && nevr_server_features::WithheldForNoSet(veil, combatSet);
    // The install's one INFO line (Rule 3, Rule 13): what started, and what did not. The groups are the four that can change
    // with the config or the cells; MEDIGUN and MATCH_CONTROL are off in every build of this release, so they are not fields (Rule 19).
    std::string offGroups;
    int groupsOn = 0;
    int groupsSeen = 0;
    const auto group = [&offGroups, &groupsOn, &groupsSeen](bool started, const char* name) {
        ++groupsSeen;
        if (started) {
            ++groupsOn;
            return;
        }
        if (!offGroups.empty()) offGroups += ",";
        offGroups += name;
    };
    group(guard && drone, "drone");
    group(veil, "veil");
    group(overcharge, "overcharge");
    group(equip_init_bind::Bound(), "equip_init");
    const std::string statedFeatures = nevr_server_features::Joined(features);
    // debt — smoke-checklist rows I10 and I16 (docs/testing/smoke-checklist.md) read the per-group feature-off and feature-enabled lines at INFO. rule departed —
    // Rule 13 moved that line to DEBUG (a per-group line is narrative); the off list of this line carries the same fact. why — the
    // readers live outside this file. owner — nr-four (the checklist rows). ends — their proof lines move to this line (groups_on, the off list). (The B1
    // scenario's query reads this line already: the docs commit "the combat record and the B1 scenario follow the install's
    // completion line".)
    Log(EchoVR::LogLevel::Info,
        "[NEVR.COMBAT] combat install complete role=%s groups_on=%d groups_off=%d (off: %s) echocombat_stated=%s reason=%s",
        isServer ? "server" : "client", groupsOn, groupsSeen - groupsOn, offGroups.empty() ? "none" : offGroups.c_str(),
        statedFeatures.empty() ? "none" : statedFeatures.c_str(), noSet ? "no_combat_set" : "ok");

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

// This client's own use of a tracked tac mod (POWER BOOST, UMBRAL VEIL, POINT), from the game's ability cooldown node (ADR 0039 decision 5): every ability script ends in
// R15NetAbilityCooldownNode::Enter (0x140dd8f40, combat/item_use/cooldown_node_use_targets.h), which on the machine of the player who used
// the ability sends SR15NetAbilityActivate to the authority peer (the game's log says "Cooldown node activate"). The binding observes it
// (bindings/cooldown_node_use.cpp) and decides (combat/item_use/cooldown_node_use_rules.h DecideLocalUse): a call in the node's send state,
// in its activate mode, with its activated byte set, for this machine's player slot, while this player's tac mod is POWER BOOST's
// ("buff"), UMBRAL VEIL's ("smoke") or POINT's ("point"). A POWER BOOST use's damageable is the local player's damageable handle (the game's slot lookup, not the equipment index), its reduction
// claim is the server's own, and its seconds are the rules' debt constant (the node carries no duration); it is recorded for the cone's link
// (ClientUse) and one typed overcharge_use goes to the authority. A veil or point use goes to the item-use relay (item_use_cutover::NoteLocalUse):
// one local token and one typed item_use request to the authority. The relay's veil, point and overcharge use counters are no longer read: the
// barrier copies' send hook that bumped the first two is not reached in the game (rig run A1 of 3 Dec) and nothing wrote the third. This is the
// one source of the local use: the heal bubble's activation (0x140ca5710) this replaced is entered
// neither on the client nor on the server when the ability fires (rig run 8), and the O counter is written only by Cat's script patch
// (fix_buff.py), which this tree never took.
//
// DEBT (ADR 0051 rule 5), five fields.
//   debt   -- the use's seconds are a constant (cooldown_node_use_rules.h kPowerBoostSeconds), not the ability's own duration, which no
//             node data or echovr string carries; the use's `rez` is false (Cat's REZ_FLAG, ability_properties.buff.do_rez_buff, is not
//             read from the game); and the use's dcs is not set (the apply path that knows the damageable system is hooked on the server
//             only), so the own-damage boost (ClientUse::boostedUntilMs) is not matched to this player; the link and the use window need
//             neither the flag nor the dcs.
//   rule   -- ADR 0050 section 5 (a body's values are the game's, not a claim made up by the sender).
//   why    -- neither the cooldown node nor any other source read in this tree carries the ability's duration or the flag.
//   owner  -- the coordinator (nevr-pm).
//   ends   -- the duration and the flag read from the game (the buff script's settings), or the server taking its own.
constexpr std::uint64_t kLocalUseHoldMs = 2000;             // a use the authority is not ready for is dropped after this

std::uintptr_t g_localImageBase = 0;
bool g_localServer = false;
bool g_localPending = false;
std::uint64_t g_localPendingSince = 0;
nevr_combat::overcharge::OverchargeUse g_localUse{};

// One call of the node that the game made, kept between the game's call (any thread the script runs on) and the next frame that reads
// it. A second call before that frame replaces the first, except that a use the player made is kept over a later refusal (ReplacesStored):
// the ability has a cooldown far longer than a frame, so the later use is the use.
struct NodeCall {
  nevr_combat_item_use::cooldown_node::Node node;
  nevr_combat_item_use::cooldown_node::LocalFacts local;
  nevr_combat_item_use::cooldown_node::Decision decision;
};
std::mutex g_nodeLock;
std::optional<NodeCall> g_nodeCall;

// The binding's sink: runs inside the game's node call, so it only keeps the fact. Nothing unwinds out of it.
void OnNodeCall(const nevr_combat_item_use::cooldown_node::Node& node, const nevr_combat_item_use::cooldown_node::LocalFacts& local,
                const nevr_combat_item_use::cooldown_node::Decision& decision) noexcept {
  std::lock_guard<std::mutex> lock(g_nodeLock);
  if (g_nodeCall && !nevr_combat_item_use::cooldown_node::ReplacesStored(g_nodeCall->decision, decision)) return;
  g_nodeCall = NodeCall{node, local, decision};
}

// Once per frame, game-loop thread: takes the call the sink kept and logs what was decided. A POWER BOOST use is held for SendLocalUse, a veil or
// point use goes to the item-use relay.
void NoticeLocalUse() {
  if (g_localServer) return;
  std::optional<NodeCall> taken;
  {
    std::lock_guard<std::mutex> lock(g_nodeLock);
    taken = std::move(g_nodeCall);
    g_nodeCall.reset();
  }
  if (!taken) return;
  namespace cn = nevr_combat_item_use::cooldown_node;
  const cn::Node& node = taken->node;
  const cn::Decision& decision = taken->decision;
  if (decision.refusal != cn::Refusal::kNone) {
    // A node that is another ability's (the local tac mod is not one the runtime tracks) is the ordinary case; any other refusal is a use that was not sent.
    const bool ordinary = decision.refusal == cn::Refusal::kNotTracked || decision.refusal == cn::Refusal::kNotActive;
    Log(ordinary ? EchoVR::LogLevel::Debug : EchoVR::LogLevel::Warning,
        "[NEVR.COMBAT] tac mod use not sent reason=%s node_handle=0x%08x local_handle=0x%08x mode=%u activated=%u state=%llu tac_mod=0x%llx (%s)",
        cn::RefusalName(decision.refusal), static_cast<unsigned>(node.handle), static_cast<unsigned>(taken->local.slotHandle.value_or(0)),
        static_cast<unsigned>(node.mode), static_cast<unsigned>(node.activated), static_cast<unsigned long long>(node.state),
        static_cast<unsigned long long>(taken->local.tacMod.value_or(0)),
        ordinary ? "the ability that fired is not one the runtime tracks, or the node switched it off"
                 : "the game's cooldown node call could not be turned into this player's use; nothing was sent");
    return;
  }
  if (decision.ability != cn::Ability::kOvercharge) {
    const bool veil = decision.ability == cn::Ability::kVeil;
    const bool taken_by_relay = item_use_cutover::NoteLocalUse(veil ? item_use_cutover::LocalUse::kVeil : item_use_cutover::LocalUse::kPoint);
    Log(taken_by_relay ? EchoVR::LogLevel::Info : EchoVR::LogLevel::Warning,
        "[NEVR.COMBAT] %s local use %s handle=0x%08x tac_mod=0x%llx (the game's cooldown node activation for this player's own %s; %s)",
        veil ? "veil" : "point", taken_by_relay ? "seen" : "not taken", static_cast<unsigned>(node.handle),
        static_cast<unsigned long long>(taken->local.tacMod.value_or(0)), veil ? "UMBRAL VEIL" : "POINT",
        taken_by_relay ? "one local token and one item_use request to the authority"
                       : "the item-use relay is not installed, so no token was added and nothing was sent");
    return;
  }
  if (!g_wanted) {
    Log(EchoVR::LogLevel::Debug, "[NEVR.COMBAT] overcharge local use not taken handle=0x%08x (the OVERCHARGE rules are not wired)",
        static_cast<unsigned>(node.handle));
    return;
  }
  g_localUse = decision.use;
  Log(EchoVR::LogLevel::Info,
      "[NEVR.COMBAT] overcharge local use seen handle=0x%08x damageable=%u seconds=%u (the game's cooldown node activation for this "
      "player's own POWER BOOST; the seconds are the rules' debt constant)",
      static_cast<unsigned>(node.handle), static_cast<unsigned>(g_localUse.damageable), static_cast<unsigned>(g_localUse.seconds));
  nevr_combat::overcharge::RecordClientUse(*nevr_combat::binding_heal_server::ClientUseState(), g_localUse, Clock(), 0);
  g_localPending = true;
  g_localPendingSince = Clock();
}

// Sends the held use from the game-loop thread, once the authority takes it; a use still waiting after kLocalUseHoldMs is dropped.
void SendLocalUse(nevr_combat::overcharge::Messages<nevr_combat::WindowsHost>* messages) {
  if (!g_localPending || messages == nullptr) return;
  const nevr_combat::overcharge::Sent sent = messages->SendUse(g_localUse);
  if (sent.status == nevr_combat::HostStatus::kNotReady) {
    if (Clock() - g_localPendingSince > kLocalUseHoldMs) {
      g_localPending = false;
      Log(EchoVR::LogLevel::Warning,
          "[NEVR.COMBAT] overcharge use dropped reason=expired (the authority connection was not ready for 2 s; the use was not sent)");
    }
    return;
  }
  g_localPending = false;
  Log(sent.Ok() ? EchoVR::LogLevel::Info : EchoVR::LogLevel::Warning,
      "[NEVR.COMBAT] overcharge use %s damageable=%u seconds=%u (the typed overcharge_use to the authority; the link cone reads the use "
      "recorded with it)",
      sent.Ok() ? "sent" : "refused", static_cast<unsigned>(g_localUse.damageable), static_cast<unsigned>(g_localUse.seconds));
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
    // next match notes the new one. The system the enable recorded in a scenario build (binding_damageable_enable::g_enabled_system) is not
    // cleared here: the enable runs as the system comes up, before the match is in game (INFERRED, damageable_enable_pass_entry.h), so
    // clearing it here would undo it; the disable pass-through forgets it when the game disables it.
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

}  // namespace

bool Start(bool isServer, std::uintptr_t imageBase) {
  g_localImageBase = imageBase;
  g_localServer = isServer;
  // The cost's one decision point: the owner's switch (self_cost.h kSelfCostShips) and the role, through the one helper that reads both, so
  // flipping the switch enables or disables the whole cost path and nothing else changes. With it off, TickSelfCost returns before any cost work.
  g_selfCostServer = nevr_combat::overcharge::SelfCostEnabledFor(nevr_combat::overcharge::kSelfCostShips, isServer);
  // The shooter lookup's edges are set before the apply pass-through attaches, and the damage hook attaches after both (its first hit must
  // see the lookup). Cat's Install gates the apply path and the lookup to the server (EchoCombat's Install, `if (g_server && ...)`).
  bool shooterLookup = false;
  bool apply = false;
  if (isServer) {
    shooterLookup = nevr_combat::binding_process_damage_pass::InstallShooterLookup(imageBase);
    apply = nevr_combat::binding_apply_damage_pass::InstallApplyDamageAndNotify(imageBase);
#ifdef NEVR_SCENARIO_CONTROL
    // Test builds only: the damageable system is recorded when the game enables it (and forgotten when it disables it), so the scenario
    // damage op needs no prior hit. Its one reader (scenario/damage_op.cpp) is compiled only under NEVR_SCENARIO_CONTROL and refuses off
    // the server, so a release build and a client get no hook. Its install and refusal each log their own line.
    nevr_combat::binding_damageable_enable::InstallDamageableEnable(imageBase);
#endif
  }
  // The heal entry is the damageable subsystem's (ADR 0039 decision 5): it installs whenever a consumer is enabled, whether or not the damage
  // hook installed, because its ordinary path (the reconstructed HealServer body) does not depend on OVERCHARGE's damage rules. A refused
  // damage install leaves OVERCHARGE unwired (g_wanted is false), so the entry runs only the ordinary path. A refused heal install after a
  // good damage install leaves the damage hook, which runs the stock function (no rules are wired, since g_wanted is false).
  const bool damage = nevr_combat::binding_process_damage_pass::InstallProcessDamageServer(imageBase);
  const bool heal = nevr_combat::binding_heal_server_install::InstallHealServer(imageBase);
  // The damageable subsystem's other binding: the game's heal bubble update is replaced by the reconstructed body, whose radius test calls
  // the OVERCHARGE link cone. It installs whenever the OVERCHARGE group starts, on either role; a refusal (prologue, the stacking switch's
  // word, the attach) logs its reason and leaves the stock update running.
  const bool cone = nevr_combat::binding_update_active_heal_bubble_install::InstallUpdateActiveHealBubble(imageBase);
  g_wanted = heal && damage;
  if (g_wanted) {
    Log(EchoVR::LogLevel::Debug,
        "[NEVR.COMBAT] overcharge hooks installed server=%s heal=%s damage=%s apply=%s shooter_lookup=%s cone=%s (heal is the damageable subsystem's entry; damage and apply run the stock function with OVERCHARGE's input; the cooldown node observer that takes this client's own use logs its own install)",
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

void StartLocalUse(bool isServer, std::uintptr_t imageBase) {
  g_localImageBase = imageBase;
  g_localServer = isServer;
  // The ability's cooldown node is where this client's own use shows (NoticeLocalUse): it runs on the player's machine, so only a client
  // installs it, and a refusal logs its reason and leaves the use unseen (the cone then links nobody, a veil or point token is not added).
  if (isServer) return;
  const bool installed = nevr_combat::cooldown_node_bind::Install(imageBase, &OnNodeCall);
  Log(installed ? EchoVR::LogLevel::Debug : EchoVR::LogLevel::Warning,
      "[NEVR.COMBAT] cooldown node observer %s (a client's own POWER BOOST, UMBRAL VEIL and POINT uses are read from it)",
      installed ? "installed" : "not installed");
  // The use of POWER BOOST names the local player's damageable, the handle a hit on that player carries (issue #2966). The game gives it through
  // the damageable system's slot lookup, so the lookup's edges and the system's enable record are installed here; a refusal logs its own
  // Warning, and the use then reads no_local_damageable and is not sent.
  nevr_combat::binding_process_damage_pass::InstallShooterLookup(imageBase);
  nevr_combat::binding_damageable_enable::InstallDamageableEnable(imageBase);
}

void OnFrame() {
  // The heals the body queued on the game's deferred method queue and the queue stand-in dropped (the binding's debt row): a rise is the
  // live sighting that decides the debt's end condition.
  const std::uint64_t queuedDrops = nevr_combat::binding_update_active_heal_bubble::TakeDeferredDrops();
  if (queuedDrops != 0) {
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.COMBAT] heal queued off the main thread dropped count=%llu (the body reached the game's deferred-queue path, whose PC layout "
        "is not wired; the heal was lost)",
        static_cast<unsigned long long>(queuedDrops));
  }
  // A heal of a million or more is not a heal (his marker from the content set's POWER BOOST script); the entry drops it and says so here.
  if (const std::uint64_t drops = nevr_combat::binding_heal_server::TakeLargeHealDrops(); drops != 0) {
    Log(EchoVR::LogLevel::Info,
        "[NEVR.COMBAT] heal dropped count=%llu reason=amount_not_a_heal (a heal of 1,000,000 or more is the content set's POWER BOOST marker, "
        "not a heal; nothing reads its value, the use comes from the game's ability cooldown node)",
        static_cast<unsigned long long>(drops));
  }
  NoticeLocalUse();
  if (!g_wanted) return;
  nevr_combat::overcharge::Messages<nevr_combat::WindowsHost>* messages = nevr_combat_edge::Overcharge();
  if (g_wired && messages == nullptr) {
    // The edge was released: nothing more is wired.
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
  SendLocalUse(messages);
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

bool NoteLocalUse(LocalUse use) {
  return g_installed && nevr_item_use_relay::NoteLocalUse(use == LocalUse::kVeil ? nevr_combat::item_use::Item::kVeil
                                                                                 : nevr_combat::item_use::Item::kPoint);
}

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
