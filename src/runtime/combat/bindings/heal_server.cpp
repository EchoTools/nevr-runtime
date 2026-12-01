// The PC binding of HealServer (echovr.exe VA 0x140CECC40, RVA 0xCECC40; docs/adr/0050-combat-message-schema.md section 10;
// docs/adr/0039-one-owner-per-game-behaviour.md decision 5). The damageable subsystem's entry for the function: the OVERCHARGE cutover
// installs it (combat.cpp Start, through heal_server_install.cpp).
//
// The body is src/combat/overcharge/heal_server.cpp, kept byte for byte. This file includes it inside a namespace of its own and defines the
// calls the body makes on PC. Each forwards to a PC function in g_pc, which EnableBody fills once the install has checked the prologue of every
// function the body calls (heal_server_targets.h kHealCallees, read from echovr.exe); until then, and when any check fails, the entry runs the
// stock function. The body's one data word, g_InvalidHandle, takes the live value the install reads at heal_server_targets.h
// kHealInvalidHandleRva. The pin of the hooked function (VA and prologue) is src/combat/overcharge/heal_server_targets.h.
//
// The entry routes OVERCHARGE's markers to their input (RouteMarker) and runs the body for every other amount.
//
// Proof basis: HealServer is proven. Its code is the same on PC and Quest apart from its addresses (the body's header, heal_server.cpp:3), so
// the one body serves both and no second equivalence check is made for PC. What this binding establishes for PC is the part the body leaves
// to its edge: the five functions the body calls and the invalid-handle word, read from echovr.exe (heal_server_targets.h kHealCallees,
// kHealInvalidHandleRva) and checked at install.
//
// Debt (placement). Rule departed from: ADR 0039 decision 5 and finding O3 (the body, its targets and its tests live with the subsystem that
// implements the function, not under an optional consumer). Why: the body, heal_server_targets.h and heal_server_test.cpp /
// heal_server_binding_test.cpp are under src/combat/overcharge/ and this unit does not move them. Owner: nevr-pm. What ends it: the files
// move to a damageable-subsystem directory under src/combat/.
//
// This file includes no Windows header: the body must not see windows.h (ADR 0050 section 10).
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <optional>

#include "combat/overcharge/heal_marker.h"
#include "combat/overcharge/heal_server_targets.h"
#include "runtime/combat/bindings/heal_server_entry.h"

namespace nevr_combat::binding_heal_server {

// The PC functions the body calls, set by the cutover seam; null until then. Each member names the address the body's comment
// gives for it (heal_server_targets.h kHealCallees pins each address and its first 8 bytes, which the install checks).
struct PcFunctions {
  // UpdateWeaponSystem (heal_server.cpp:16, 48), PC 0x140cece70: (self, id) returns the heal multiplier in XMM0.
  float (*update_weapon_system)(void* self, std::uint32_t id);
  // IsPlayerInUnassignedWeaponState (heal_server.cpp:17, 79), PC 0x140d09db0: (self, id) returns non-zero for an unassigned state.
  int (*is_player_unassigned_weapon_state)(void* self, std::uint32_t id);
  // CompareSyncFields (heal_server.cpp:18, 82), PC 0x140d43c70: (self, id).
  void (*compare_sync_fields)(void* self, std::uint32_t id);
  // ResolveHandle (heal_server.cpp:19, 94), PC 0x1401c92d0: (table, out handle, key16).
  void (*resolve_handle)(void* table, std::uint32_t* out_handle, const void* key16);
  // SendMessage (heal_server.cpp:20-21, 109), PC 0x1405100a0: (target, hash, payload, size, mask, flags).
  void (*send_message)(void* target, std::uint64_t hash, const void* payload, std::uint32_t size, std::uint64_t mask,
                       std::uint32_t flags);
};
inline PcFunctions g_pc{};

namespace {
// The handle value the body treats as invalid. Not read from the binary; the body's own test uses this value (heal_server_test.cpp).
constexpr std::uint32_t kInvalidHandleValue = 0xffffffffu;
}  // namespace

#include "combat/overcharge/heal_server.cpp"

// ---- the body's calls, mapped to the PC calls. Each one does nothing while its g_pc entry is null. -------------------------------

float UpdateWeaponSystem(char* self, std::uint32_t id) {
  return g_pc.update_weapon_system != nullptr ? g_pc.update_weapon_system(self, id) : 0.0f;
}

int IsPlayerInUnassignedWeaponState(char* self, std::uint32_t id) {
  return g_pc.is_player_unassigned_weapon_state != nullptr ? g_pc.is_player_unassigned_weapon_state(self, id) : 0;
}

void CompareSyncFields(char* self, std::uint32_t id) {
  if (g_pc.compare_sync_fields != nullptr) {
    g_pc.compare_sync_fields(self, id);
  }
}

// A null resolver leaves the target handle invalid, so the body returns before it sends (heal_server.cpp:100-101).
void ResolveHandle(void* table, std::uint32_t* out_handle, const void* key16) {
  if (g_pc.resolve_handle != nullptr) {
    g_pc.resolve_handle(table, out_handle, key16);
  } else {
    *out_handle = kInvalidHandleValue;
  }
}

void SendMessage(void* target, std::uint64_t hash, const void* payload, std::uint32_t size, std::uint64_t mask,
                 std::uint32_t flags) {
  if (g_pc.send_message != nullptr) {
    g_pc.send_message(target, hash, payload, size, mask, flags);
  }
}

// The body's g_InvalidHandle (heal_server.cpp:22, PC 0x141ffcea0).
std::uint32_t g_InvalidHandle = kInvalidHandleValue;

// ---- the install gate and the detour ----------------------------------------------------------------------------------------------

inline constexpr std::size_t kHealPrologueChecked = nevr_combat_overcharge::kHealServerPrologueBytes;

enum class InstallResult : std::uint8_t { kInstall, kPrologueMismatch };

struct InstallCheck {
  InstallResult result;
  std::size_t first_difference;  // index of the first byte that differs, or kHealPrologueChecked when none
};

// The gate, before any write: `live` is the bytes at the resolved target (at least kHealPrologueChecked of them).
inline InstallCheck CheckInstall(const std::uint8_t* live) {
  std::size_t first = kHealPrologueChecked;
  for (std::size_t i = 0; i < kHealPrologueChecked; ++i) {
    if (live[i] != nevr_combat_overcharge::kHealServerPrologue[i]) {
      first = i;
      break;
    }
  }
  if (first != kHealPrologueChecked) {
    return {InstallResult::kPrologueMismatch, first};
  }
  return {InstallResult::kInstall, first};
}

// ---- the marker route (heal_marker.h): EC's Hooked_Heal in front of the body ------------------------------------------------------------

// What a marker does outside the rule: the send of the client's use, the report of a declined marker and of the count the flush
// writes, and the clock. Each is null until the cutover seam sets it; a null one does nothing, and a null clock reads 0 (no use).
struct MarkerSink {
  void (*send_use)(const nevr_combat::overcharge::OverchargeUse& use);
  void (*report_declined)(const nevr_combat::overcharge::DeclinedReport& report, float amount, std::uint32_t damageable);
  void (*report_flushed)(std::uint32_t count);
  std::uint64_t (*now_ms)();
};
inline MarkerSink g_markers{};
// The host says whether this process is the server (set by the cutover seam). A server takes no marker here (heal_marker.h).
inline bool g_server = false;
inline nevr_combat::overcharge::ClientUse g_client_use{};

// This client's use, which a link marker's dr/seconds/rez come from (heal_marker.h ClientUse); the cone's route reads it.
nevr_combat::overcharge::ClientUse* ClientUseState() { return &g_client_use; }
inline nevr_combat::overcharge::DeclinedCount g_declined{};
inline std::mutex g_marker_lock;

// The cutover's seam (heal_server_entry.h SetMarkerRoute): the sinks and the server flag, set before the hook attaches.
void SetMarkerRoute(void (*sendUse)(const nevr_combat::overcharge::OverchargeUse& use), std::uint64_t (*nowMs)(), bool server) {
  std::lock_guard<std::mutex> guard(g_marker_lock);
  g_markers.send_use = sendUse;
  g_markers.now_ms = nowMs;
  g_server = server;
}

// Whether a consumer takes the markers (OVERCHARGE's input). On by default, as the route was before the ordinary path moved into this entry;
// the cutover turns it off when the damage hook it needs did not install (SetMarkerInput), so a marker is not swallowed with nothing wired.
inline std::atomic<bool> g_marker_input{true};

void SetMarkerInput(bool on) { g_marker_input.store(on, std::memory_order_release); }

// The cutover's seam for the declined markers' lines (heal_server_entry.h): the line of each decline and the flush's count. Set before the hook
// attaches; each is null until then and a null one writes nothing.
void SetDeclinedSinks(void (*reportDeclined)(const nevr_combat::overcharge::DeclinedReport& report, float amount, std::uint32_t damageable),
                      void (*reportFlushed)(std::uint32_t count)) {
  std::lock_guard<std::mutex> guard(g_marker_lock);
  g_markers.report_declined = reportDeclined;
  g_markers.report_flushed = reportFlushed;
}

// EC's FlushDeclined: the count the last written line did not cover, once no decline has come for the quiet period. The cutover calls it from
// its per-frame tick on both roles (EC called it from the heal bubble update, which runs per frame on both).
void FlushDeclinedMarkers() {
  std::lock_guard<std::mutex> guard(g_marker_lock);
  const std::uint64_t now = g_markers.now_ms != nullptr ? g_markers.now_ms() : 0;
  const std::optional<std::uint32_t> count = g_declined.Flush(now);
  if (count.has_value() && g_markers.report_flushed != nullptr) g_markers.report_flushed(*count);
}

// Routes a marker (heal_marker.h): true when the amount was a marker, which this route handled. A marker is never a heal.
inline bool RouteMarker(void* self, std::uint32_t id, float amount) {
  if (!g_marker_input.load(std::memory_order_acquire)) return false;  // no consumer takes markers: the amount is an ordinary heal
  const std::uint32_t damageable = id & nevr_combat::overcharge::kDamageableMask;
  const nevr_combat::overcharge::HealDecision decision = nevr_combat::overcharge::DecideHeal(amount, damageable, g_server);
  if (decision.route == nevr_combat::overcharge::HealRoute::kHeal) return false;
  std::lock_guard<std::mutex> guard(g_marker_lock);
  const std::uint64_t now = g_markers.now_ms != nullptr ? g_markers.now_ms() : 0;
  if (decision.route == nevr_combat::overcharge::HealRoute::kClientUse) {
    nevr_combat::overcharge::RecordClientUse(g_client_use, decision.use, now, reinterpret_cast<std::uintptr_t>(self));
    if (g_markers.send_use != nullptr) g_markers.send_use(decision.use);
    return true;
  }
  if (decision.route == nevr_combat::overcharge::HealRoute::kDeclined) {
    const nevr_combat::overcharge::DeclinedReport report = g_declined.Decline(now);
    if (g_markers.report_declined != nullptr) g_markers.report_declined(report, amount, damageable);
    return true;
  }
  return true;  // kSwallow: a marker that does nothing on this side.
}

// The body's detour, which the native tests call: a marker is routed, and a plain amount runs the body.
inline void HealServerDetour(void* self, std::uint32_t id, float amount, std::uint64_t healer) {
  if (RouteMarker(self, id, amount)) return;
  Heal(reinterpret_cast<char**>(self), id, amount, static_cast<std::uint32_t>(healer));
}

// The stock HealServer's trampoline. The install (heal_server_install.cpp) sets it when it attaches the pass-through; it is null until then.
StockHealFn g_stock_heal = nullptr;

namespace {
// Set by EnableBody before the hook attaches; read on the game's thread by the entry.
std::atomic<bool> g_body_enabled{false};
}  // namespace

void EnableBody(const HealCallees& callees) {
  g_pc.update_weapon_system = reinterpret_cast<decltype(g_pc.update_weapon_system)>(callees.update_weapon_system);
  g_pc.is_player_unassigned_weapon_state =
      reinterpret_cast<decltype(g_pc.is_player_unassigned_weapon_state)>(callees.is_player_unassigned_weapon_state);
  g_pc.compare_sync_fields = reinterpret_cast<decltype(g_pc.compare_sync_fields)>(callees.compare_sync_fields);
  g_pc.resolve_handle = reinterpret_cast<decltype(g_pc.resolve_handle)>(callees.resolve_handle);
  g_pc.send_message = reinterpret_cast<decltype(g_pc.send_message)>(callees.send_message);
  g_InvalidHandle = callees.invalid_handle;
  g_body_enabled.store(true, std::memory_order_release);
}

bool BodyEnabled() { return g_body_enabled.load(std::memory_order_acquire); }

// The entry the install attaches (ADR 0039 decision 5): the damageable subsystem owns HealServer's ordinary path, and a marker is the one
// input OVERCHARGE gives it (EchoCombat's Hooked_Heal, plugin/powerboost.cpp at c3ff4b54, routed the markers before Real_Heal). A marker
// is routed and never reaches the body or the stock function. Every other amount runs the reconstructed body once EnableBody has
// run, with the 32-bit healer handle the stock function takes in R9D; before that it runs the stock function with its arguments unchanged.
void HealServerEntry(void* self, std::uint32_t id, float amount, std::uint64_t a4, std::uint64_t a5) {
  if (RouteMarker(self, id, amount)) return;
  if (BodyEnabled()) {
    Heal(reinterpret_cast<char**>(self), id, amount, static_cast<std::uint32_t>(a4));
    return;
  }
  g_stock_heal(self, id, amount, a4, a5);
}

}  // namespace nevr_combat::binding_heal_server
