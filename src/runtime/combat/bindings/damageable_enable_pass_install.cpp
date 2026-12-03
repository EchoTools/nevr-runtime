// The install of CR15NetDamageableCS's enable and disable pass-throughs: each checks its 16 pinned prologue bytes at the checked game
// address (nevr::ResolveVA_Checked, nevr::ValidatePrologue), then attaches its entry through the hook manager (PatchDetour: HookGuard
// records the target, and a failed attach is a Warning there). The order of each is the shared one in pass_through_slot.h; the disable
// goes first, and the enable only after it, so a recorded system is always forgotten when the game disables it. This is the one file of
// the pass-throughs that includes a Windows header; the entries (damageable_enable_pass_entry.h) stay free of it.
//
// Test builds only. The one reader of the recorded system is the scenario op `damage` (scenario/damage_op.cpp), which is compiled only
// when NEVR_SCENARIO_CONTROL is on (src/runtime/CMakeLists.txt, the mingw-scenario preset). The binding fragment
// (damageable_enable_pass_install.cmake) must register this file in every build (cmake/NevrRuntimeBindings.cmake refuses a binding .cpp
// that no fragment registers), so the whole file is inside the guard: a release DLL compiles it to nothing and carries no hook, no record
// and none of its log lines.
#ifdef NEVR_SCENARIO_CONTROL

#include <winsock2.h>
#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <mutex>
#include <string>

#include "core/logging.h"
#include "nevr/pc/nevr_common.h"
#include "runtime/combat/bindings/damageable_enable_pass_entry.h"
#include "runtime/combat/bindings/pass_through_slot.h"
#include "runtime/hook/patching.h"

namespace nevr_combat::binding_damageable_enable {

namespace {

namespace pins = nevr_combat_overcharge;

// Two hex digits and the NUL of one byte's text.
constexpr std::size_t kHexTextBytes = 3;

// The install runs under this lock, so a second call from another thread waits, then returns the first call's result with nothing written.
std::mutex g_installLock;
bool g_attempted = false;
bool g_installed = false;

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
void ReportRefusal(const char* name, std::uint64_t pinVa, const pins::Prologue& pin, void* at) {
  const std::string expected = Hex(pin.data(), pins::kPrologueBytes);
  std::string actual = "unresolved";
  std::string firstDifference = "none";
  if (at != nullptr) {
    const auto* live = static_cast<const std::uint8_t*>(at);
    actual = Hex(live, pins::kPrologueBytes);
    firstDifference = std::to_string(FirstPrologueDifference(live, pin));
  }
  Log(EchoVR::LogLevel::Warning,
      "[NEVR.PATCH] hook failed name=%s va=%p pin_va=0x%llX expected=%s actual=%s first_diff=%s check=prologue (the damageable system is "
      "not recorded at enable; the scenario damage op is refused until a real hit has run through the apply pass-through)",
      name, at, static_cast<unsigned long long>(pinVa), expected.c_str(), actual.c_str(), firstDifference.c_str());
}

// One line per new system, not per enable: the count says how often the game enabled one.
void SayNewSystem(std::uint64_t enables) {
  Log(EchoVR::LogLevel::Info,
      "[NEVR.COMBAT] damageable system enabled enables=%llu (this match's damageable system is known before any hit, so the scenario damage "
      "op can run)",
      static_cast<unsigned long long>(enables));
}

}  // namespace

bool InstallDamageableEnable(std::uintptr_t imageBase) {
  std::lock_guard<std::mutex> guard(g_installLock);
  if (g_attempted) return g_installed;  // one attempt per process: nothing is written again
  g_attempted = true;
  const bool disable = nevr_combat::binding_pass_through::InstallPassThroughSlot(
      g_stock_disable,
      [imageBase]() -> void* { return nevr::ResolveVA_Checked(imageBase, pins::kDamageableDisable); },
      [](void* at) -> bool { return nevr::ValidatePrologue(at, pins::kDamageableDisablePrologue.data(), pins::kPrologueBytes); },
      [](StockDisableFn* slot, const char* name) -> bool {
        return PatchDetour(slot, reinterpret_cast<PVOID>(&DamageableDisablePassThroughEntry), name) != FALSE;
      },
      [](void* at) { ReportRefusal(kDisableHookName, pins::kDamageableDisable, pins::kDamageableDisablePrologue, at); }, kDisableHookName);
  if (!disable) return false;  // no enable without the disable: a recorded system would outlive the game's teardown of it
  g_on_new_system = &SayNewSystem;
  const bool enable = nevr_combat::binding_pass_through::InstallPassThroughSlot(
      g_stock_enable,
      [imageBase]() -> void* { return nevr::ResolveVA_Checked(imageBase, pins::kDamageableEnable); },
      [](void* at) -> bool { return nevr::ValidatePrologue(at, pins::kDamageableEnablePrologue.data(), pins::kPrologueBytes); },
      [](StockEnableFn* slot, const char* name) -> bool {
        return PatchDetour(slot, reinterpret_cast<PVOID>(&DamageableEnablePassThroughEntry), name) != FALSE;
      },
      [](void* at) { ReportRefusal(kEnableHookName, pins::kDamageableEnable, pins::kDamageableEnablePrologue, at); }, kEnableHookName);
  if (!enable) return false;  // the disable pass-through stays: it forgets nothing, since nothing is recorded
  g_installed = true;
  Log(EchoVR::LogLevel::Info,
      "[NEVR.COMBAT] damageable enable pass-through installed va=0x%llX disable_va=0x%llX (test build: the damageable system is recorded "
      "when the game enables it and forgotten when it disables it, so the scenario damage op needs no prior hit)",
      static_cast<unsigned long long>(pins::kDamageableEnable), static_cast<unsigned long long>(pins::kDamageableDisable));
  return true;
}

}  // namespace nevr_combat::binding_damageable_enable

#endif  // NEVR_SCENARIO_CONTROL
