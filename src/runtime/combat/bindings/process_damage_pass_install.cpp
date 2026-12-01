// The install of ProcessDamageServer's pass-through (option B: a wrapper; the stock function runs for every damage call, and the OVERCHARGE
// adjustment changes only the damage of a call with an open window, a boosted shooter or a held target). It checks the pinned 16 prologue
// bytes at the checked game address (nevr::ResolveVA_Checked, nevr::ValidatePrologue), then attaches the entry through the hook manager
// (PatchDetour: HookGuard records the target, and a failed attach is a Warning there). The order is InstallPassThroughInto's. This is the
// one file of the pass-through that includes a Windows header (through the hook manager). Inert until the cutover calls the install.
#include <winsock2.h>
#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <mutex>
#include <string>

#include <array>
#include <cstring>

#include "core/logging.h"
#include "nevr/pc/nevr_common.h"
#include "runtime/combat/bindings/process_damage_pass_entry.h"
#include "runtime/combat/fault_contain.h"
#include "runtime/hook/patching.h"

namespace nevr_combat::binding_process_damage_pass {

namespace {

// Two hex digits and the NUL of one byte's text.
constexpr std::size_t kHexTextBytes = 3;

// The install runs under this lock, so a second call from another thread waits, then returns true with nothing written again.
std::mutex g_installLock;
bool g_installed = false;

// The bytes as two hex digits each: the expected and the actual prologue of a Rule 6 line.
std::string Hex(const std::uint8_t* bytes, std::size_t n) {
  std::string out;
  for (std::size_t i = 0; i < n; ++i) {
    char text[kHexTextBytes] = {};
    std::snprintf(text, sizeof text, "%02x", static_cast<unsigned>(bytes[i]));
    out += text;
  }
  return out;
}

// Rule 6: the resolved address, the pinned VA, the expected prologue, the actual bytes and the first byte that differs. `at` is nullptr when
// the VA did not resolve.
void ReportRefusal(void* at) {
  constexpr std::size_t kBytes = nevr_combat_overcharge::kPrologueBytes;
  const std::string expected = Hex(nevr_combat_overcharge::kProcessDamageServerPrologue.data(), kBytes);
  std::string actual = "unresolved";
  std::string firstDifference = "none";
  if (at != nullptr) {
    const auto* live = static_cast<const std::uint8_t*>(at);
    actual = Hex(live, kBytes);
    firstDifference = std::to_string(FirstPrologueDifference(live));
  }
  Log(EchoVR::LogLevel::Warning,
      "[NEVR.PATCH] hook failed name=%s va=%p pin_va=0x%llX expected=%s actual=%s first_diff=%s check=prologue (the ProcessDamageServer "
      "pass-through is not installed; the stock function runs)",
      kHookName, at, static_cast<unsigned long long>(nevr_combat_overcharge::kProcessDamageServer), expected.c_str(), actual.c_str(),
      firstDifference.c_str());
}

}  // namespace

// ---- the shooter lookup's calls into the game, each under the fault containment of Cat's NEVR_FAULT_TRY (fault_contain.h) --------------------------

namespace {

using RawShooterSlotFn = void* (*)(void* game, std::uint32_t* out, std::uint64_t shooter);
using RawSlotActorFn = std::uint8_t* (*)(const std::uint8_t* game, std::uint8_t* out, std::uint16_t value);
using RawFindHandleFn = std::uint32_t* (*)(void* self, void* out, void* key);

RawShooterSlotFn g_rawShooterSlot = nullptr;
RawSlotActorFn g_rawSlotActor = nullptr;

// The record a slot actor copies is 16 bytes; the buffers are 64, as Cat's SlotDamageable does at c3ff4b54 (plugin/powerboost.cpp) for the same calls.
constexpr std::size_t kLookupBufferBytes = 64;
constexpr std::size_t kActorOffsetInRecord = 8;  // the upper 8 bytes of the record are the actor id (Cat's *(r + 8))
constexpr std::size_t kFindVtableSlotBytes = sizeof(void*);

bool GuardedShooterSlot(void* game, std::uint32_t* out, std::uint64_t shooter) {
  return nevr_combat::contain::Contained([&] { g_rawShooterSlot(game, out, shooter); });
}

bool GuardedSlotActor(const std::uint8_t* game, std::uint16_t value, std::uint64_t* actorOut) {
  alignas(16) std::uint8_t record[kLookupBufferBytes] = {};
  const bool ran = nevr_combat::contain::Contained([&] { g_rawSlotActor(game, record, value); });
  if (!ran) return false;
  std::memcpy(actorOut, record + kActorOffsetInRecord, sizeof *actorOut);
  return true;
}

// The damageable of (actor, symbol) through the damageable system's virtual lookup, at the vtable offset Cat calls (NOT ESTABLISHED for
// this class: the offset is Cat's; the class's vtable is not read here).
bool GuardedFindHandle(void* self, std::uint64_t actor, std::uint64_t symbol, std::uint32_t* out) {
  alignas(16) std::uint8_t buffer[kLookupBufferBytes] = {};
  alignas(16) std::uint64_t key[2] = {actor, symbol};
  bool found = false;
  std::uint32_t value = 0;
  // The read of the returned pointer is inside the containment too: the game's pointer is not trusted outside it.
  const bool ran = nevr_combat::contain::Contained([&] {
    void** vtable = *reinterpret_cast<void***>(self);
    auto find = reinterpret_cast<RawFindHandleFn>(vtable[nevr_combat_overcharge::kDamageableFindVtableOffset / kFindVtableSlotBytes]);
    std::uint32_t* at = find(self, buffer, key);
    if (at != nullptr) {
      value = *at;
      found = true;
    }
  });
  if (!ran || !found) return false;
  *out = value;
  return true;
}

// The guard around one whole lookup (process_damage_pass_entry.h, g_guard_run): fn(ctx) runs under fault containment.
bool GuardedRun(void (*fn)(void*), void* ctx) {
  return nevr_combat::contain::Contained([&] { fn(ctx); });
}

// Rule 6 for a pinned game function whose prologue does not match: the VA, the expected bytes, the actual bytes and the first differing byte.
void ReportPinRefusal(const char* name, std::uint64_t va, const std::uint8_t* pin, std::size_t n, void* at) {
  const std::string expected = Hex(pin, n);
  std::string actual = "unresolved";
  std::string firstDifference = "none";
  // An address that does not resolve is not a mismatch: the reason says which it is.
  const char* reason = "unresolved";
  if (at != nullptr) {
    reason = "prologue_mismatch";
    const auto* live = static_cast<const std::uint8_t*>(at);
    actual = Hex(live, n);
    std::size_t i = 0;
    while (i < n && live[i] == pin[i]) ++i;
    firstDifference = std::to_string(i);
  }
  Log(EchoVR::LogLevel::Warning,
      "[NEVR.PATCH] shooter lookup not installed name=%s va=%p pin_va=0x%llX expected=%s actual=%s first_diff=%s reason=%s "
      "(the shooter bonus is off)",
      name, at, static_cast<unsigned long long>(va), expected.c_str(), actual.c_str(), firstDifference.c_str(), reason);
}

}  // namespace

bool InstallProcessDamageServer(std::uintptr_t imageBase) {
  std::lock_guard<std::mutex> guard(g_installLock);
  if (g_installed) return true;  // one attach per process: a second call is not a mismatch, and nothing is written again
  const bool ok = InstallPassThroughInto(
      [imageBase]() -> void* { return nevr::ResolveVA_Checked(imageBase, nevr_combat_overcharge::kProcessDamageServer); },
      [](void* at) -> bool {
        return nevr::ValidatePrologue(at, nevr_combat_overcharge::kProcessDamageServerPrologue.data(),
                                      nevr_combat_overcharge::kPrologueBytes);
      },
      [](StockProcessDamageFn* slot, const char* name) -> bool {
        return PatchDetour(slot, reinterpret_cast<PVOID>(&ProcessDamageServerPassThroughEntry), name) != FALSE;
      },
      [](void* at) { ReportRefusal(at); });
  if (ok) {
    g_installed = true;
    Log(EchoVR::LogLevel::Info,
        "[NEVR.COMBAT] process damage pass-through installed va=0x%llX (every damage call runs the stock function; OVERCHARGE changes "
        "only the calls it applies to)",
        static_cast<unsigned long long>(nevr_combat_overcharge::kProcessDamageServer));
  }
  return ok;
}

// Sets the shooter lookup's edges (process_damage_pass_entry.h). Each game function is checked against its pinned bytes first (ResolveVA_Checked
// and ValidatePrologue), and the fault handler must be installed; any refusal leaves every edge null, so the shooter bonus is inert. Call it
// before InstallProcessDamageServer, so the first hit the attached hook sees already has its lookup.
bool InstallShooterLookup(std::uintptr_t imageBase) {
  static std::mutex lookupLock;
  static bool lookupInstalled = false;
  std::lock_guard<std::mutex> guard(lookupLock);
  if (lookupInstalled) return true;
  if (!nevr_combat::contain::Install()) {
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.PATCH] shooter lookup not installed reason=fault_handler_refused (the shooter bonus is off; no game call is made)");
    return false;
  }
  void* shooterAt = nevr::ResolveVA_Checked(imageBase, nevr_combat_overcharge::kShooterSlotFn);
  if (shooterAt == nullptr || !nevr::ValidatePrologue(shooterAt, nevr_combat_overcharge::kShooterSlotPrologue.data(),
                                                    nevr_combat_overcharge::kShooterSlotPrologue.size())) {
    ReportPinRefusal("shooter_slot", nevr_combat_overcharge::kShooterSlotFn, nevr_combat_overcharge::kShooterSlotPrologue.data(),
                     nevr_combat_overcharge::kShooterSlotPrologue.size(), shooterAt);
    return false;
  }
  void* actorAt = nevr::ResolveVA_Checked(imageBase, nevr_combat_overcharge::kSlotActorFn);
  if (actorAt == nullptr || !nevr::ValidatePrologue(actorAt, nevr_combat_overcharge::kSlotActorPrologue.data(),
                                                  nevr_combat_overcharge::kSlotActorPrologueBytes)) {
    ReportPinRefusal("slot_actor", nevr_combat_overcharge::kSlotActorFn, nevr_combat_overcharge::kSlotActorPrologue.data(),
                     nevr_combat_overcharge::kSlotActorPrologueBytes, actorAt);
    return false;
  }
  void* symbolAt = nevr::ResolveVA_Checked(imageBase, nevr_combat_overcharge::kPlayerSymbolWord);
  if (symbolAt == nullptr) {
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.PATCH] shooter lookup not installed name=player_symbol va=0x%llX reason=unresolved (the shooter bonus is off)",
        static_cast<unsigned long long>(nevr_combat_overcharge::kPlayerSymbolWord));
    return false;
  }
  g_rawShooterSlot = reinterpret_cast<RawShooterSlotFn>(shooterAt);
  g_rawSlotActor = reinterpret_cast<RawSlotActorFn>(actorAt);
  nevr_combat::binding_process_damage_pass::g_shooter_slot = &GuardedShooterSlot;
  nevr_combat::binding_process_damage_pass::g_slot_actor = &GuardedSlotActor;
  nevr_combat::binding_process_damage_pass::g_find_handle = &GuardedFindHandle;
  nevr_combat::binding_process_damage_pass::g_guard_run = &GuardedRun;
  nevr_combat::binding_process_damage_pass::g_player_symbol = static_cast<const std::uint64_t*>(symbolAt);
  lookupInstalled = true;
  Log(EchoVR::LogLevel::Info, "[NEVR.COMBAT] shooter lookup installed (the boosted shooter's bonus is on for hits in an apply)");
  return true;
}

}  // namespace nevr_combat::binding_process_damage_pass
