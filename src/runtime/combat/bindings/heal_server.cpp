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
// The entry runs the reconstructed body for every amount. It routed OVERCHARGE's heal markers once; that route is deleted with Cat
// defect 4 (nothing in this tree produced a marker: reports/overcharge-use-source.md).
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

// This client's OVERCHARGE use, which a link marker would read and the cone reads today. Nothing fills it since the marker route was
// deleted with defect 4: the use's Cat-free producer is not wired (reports/overcharge-use-source.md), so the cone sees "no use" and
// links nothing. The state stays because the cone's route takes it (combat.cpp, SetConeRoute) and the producer will fill it.
nevr_combat::overcharge::ClientUse g_client_use{};

nevr_combat::overcharge::ClientUse* ClientUseState() { return &g_client_use; }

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
// No heal in this game is near a million: the largest is a player's health plus armour. The EchoCombat content set's POWER BOOST script
// heals its user with an amount of that size (his marker, fix_buff.py marker_stub) as a signal for his plugin; ours reads the use from
// the game's counter instead (combat.cpp NoticeLocalUse). Run as a heal, such an amount fills health and armour on every use, so it is
// dropped here and counted (TakeLargeHealDrops). A NaN fails the compare and is dropped with it. Not a decode of his marker: nothing
// reads its value.
constexpr float kLargestPossibleHeal = 1000000.0f;
std::atomic<std::uint64_t> g_largeHealDrops{0};

std::uint64_t TakeLargeHealDrops() { return g_largeHealDrops.exchange(0, std::memory_order_acq_rel); }

void HealServerEntry(void* self, std::uint32_t id, float amount, std::uint64_t a4, std::uint64_t a5) {
  if (!(amount < kLargestPossibleHeal)) {
    g_largeHealDrops.fetch_add(1, std::memory_order_relaxed);
    return;
  }
  if (BodyEnabled()) {
    Heal(reinterpret_cast<char**>(self), id, amount, static_cast<std::uint32_t>(a4));
    return;
  }
  g_stock_heal(self, id, amount, a4, a5);
}

}  // namespace nevr_combat::binding_heal_server
