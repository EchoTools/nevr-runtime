// The PC binding of HealServer (echovr.exe VA 0x140CECC40, RVA 0xCECC40; docs/adr/0050-combat-message-schema.md section 10;
// docs/adr/0038-hot-path-rule.md, the wrapper form). Installed only by the OVERCHARGE cutover (combat.cpp Start, through heal_server_install.cpp).
//
// The body is src/combat/overcharge/heal_server.cpp, kept byte for byte. This file includes it inside a namespace of its own,
// defines the calls the body makes on PC (each forwards to a PC function set in g_pc by the cutover seam, and does nothing while
// g_pc holds null), and gives the body's one data word, g_InvalidHandle, its value. The pin (VA and prologue) is
// src/combat/overcharge/heal_server_targets.h.
//
// Debt (the body is unproven). Rule departed from: ADR 0050 section 10 (an unproven reconstruction is not kept). Why: the body
// is unproven on the B008 terms (a full read against the disassembly plus a host test per decision; its header, heal_server.cpp:3; B008 rows 7l, 7v). Owner: nevr-giveyouup reads; nevr-runtime-two tests and binds. What ends it: an x86
// checker grades the body ACCEPT (B008 7l). The binding debt is B008 row 7v: 0x140CECC40 is one of the four unbound bodies.
// The body's inputs are part of the same debt: the PC addresses its comments name (heal_server.cpp:16-21, 23) were not read by
// this seam, and the value of g_InvalidHandle (PC 0x141FFCEA0) was not read from the binary (kInvalidHandleValue below).
//
// Second owner, not decided here: PowerBoost hooks the same VA (src/runtime/combat/powerboost.cpp:107, :2659, Real_Heal). The
// pass-through below routes the markers and calls the stock HealServer for every other amount, so this binding and PowerBoost's
// Real_Heal hook must not both install: the cutover seam must settle which owner installs (ADR 0039).
//
// This file includes no Windows header: the body must not see windows.h (ADR 0050 section 10).
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <optional>

#include "combat/overcharge/heal_marker.h"
#include "combat/overcharge/heal_server_targets.h"
#include "runtime/combat/bindings/heal_server_entry.h"

namespace binding_heal_server {

// The PC functions the body calls, set by the cutover seam; null until then. Each member names the address the body's comment
// gives for it (the address is unread: see the debt above).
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
inline nevr_combat::overcharge::DeclinedCount g_declined{};
inline std::mutex g_marker_lock;

// The cutover's seam (heal_server_entry.h SetMarkerRoute): the sinks and the server flag, set before the hook attaches.
void SetMarkerRoute(void (*sendUse)(const nevr_combat::overcharge::OverchargeUse& use), std::uint64_t (*nowMs)(), bool server) {
  std::lock_guard<std::mutex> guard(g_marker_lock);
  g_markers.send_use = sendUse;
  g_markers.now_ms = nowMs;
  g_server = server;
}

// EC's FlushDeclined, for the heal bubble update to call on both roles.
inline void FlushDeclinedMarkers() {
  std::lock_guard<std::mutex> guard(g_marker_lock);
  const std::uint64_t now = g_markers.now_ms != nullptr ? g_markers.now_ms() : 0;
  const std::optional<std::uint32_t> count = g_declined.Flush(now);
  if (count.has_value() && g_markers.report_flushed != nullptr) g_markers.report_flushed(*count);
}

// Routes a marker (heal_marker.h): true when the amount was a marker, which this route handled. A marker is never a heal.
inline bool RouteMarker(void* self, std::uint32_t id, float amount) {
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

// The pass-through detour the install attaches (option B): a marker is routed and never reaches the stock function; every other amount
// goes to g_stock_heal with its arguments unchanged, so the stock HealServer runs for everything that is not POWER BOOST's. This is
// EchoCombat's Hooked_Heal (plugin/powerboost.cpp), which routes the markers before Real_Heal.
void HealServerPassThroughEntry(void* self, std::uint32_t id, float amount, std::uint64_t a4, std::uint64_t a5) {
  if (RouteMarker(self, id, amount)) return;
  g_stock_heal(self, id, amount, a4, a5);
}

}  // namespace binding_heal_server
