// The install of HealServer's pass-through (option B: stock healing keeps running for every heal except POWER BOOST's own markers). It checks
// the pinned prologue at the checked game
// address (nevr::ResolveVA_Checked, nevr::ValidatePrologue), then attaches binding_heal_server::HealServerPassThroughEntry through the one
// hook manager (PatchDetour: HookGuard records the target, and a failed attach is a Warning there). The order is
// binding_heal_server::InstallPassThrough's. This is the one file of the HealServer binding that includes a Windows header (through the
// hook manager); the binding and its body stay free of it. Inert until the cutover calls InstallHealServer.
//
// Ported from he_is_the_cat's plugin/powerboost.cpp (heisthecat31/EchoCombat, c3ff4b54): its Hooked_Heal hook, which the former
// powerboost.cpp of this repo installed with DetourAttach after the same prologue check; nothing installs that hook now.
#include <winsock2.h>
#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <mutex>
#include <string>

#include "core/logging.h"
#include "nevr/pc/nevr_common.h"
#include "runtime/combat/bindings/heal_server_entry.h"
#include "runtime/hook/patching.h"

namespace binding_heal_server_install {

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

// Rule 6: the resolved address, the pinned VA, the expected prologue, the actual bytes and the first byte that differs. `at` is nullptr
// when the VA did not resolve.
void ReportRefusal(void* at) {
  constexpr std::size_t kBytes = nevr_combat_overcharge::kHealServerPrologueBytes;
  const std::string expected = Hex(nevr_combat_overcharge::kHealServerPrologue.data(), kBytes);
  std::string actual = "unresolved";
  std::string firstDifference = "none";
  if (at != nullptr) {
    const auto* live = static_cast<const std::uint8_t*>(at);
    actual = Hex(live, kBytes);
    firstDifference = std::to_string(binding_heal_server::FirstPrologueDifference(live));
  }
  Log(EchoVR::LogLevel::Warning,
      "[NEVR.PATCH] hook failed name=%s va=%p pin_va=0x%llX expected=%s actual=%s first_diff=%s check=prologue (the HealServer "
      "pass-through is not installed; the stock HealServer runs)",
      binding_heal_server::kHealHookName, at, static_cast<unsigned long long>(nevr_combat_overcharge::kHealServerVa), expected.c_str(),
      actual.c_str(), firstDifference.c_str());
}

}  // namespace

bool InstallHealServer(std::uintptr_t imageBase) {
  std::lock_guard<std::mutex> guard(g_installLock);
  if (g_installed) return true;  // one attach per process: a second call is not a mismatch, and nothing is written again
  const bool ok = binding_heal_server::InstallPassThrough(
      [imageBase]() -> void* { return nevr::ResolveVA_Checked(imageBase, nevr_combat_overcharge::kHealServerVa); },
      [](void* at) -> bool {
        return nevr::ValidatePrologue(at, nevr_combat_overcharge::kHealServerPrologue.data(),
                                      nevr_combat_overcharge::kHealServerPrologueBytes);
      },
      [](binding_heal_server::StockHealFn* slot, const char* name) -> bool {
        return PatchDetour(slot, reinterpret_cast<PVOID>(&binding_heal_server::HealServerPassThroughEntry), name) != FALSE;
      },
      [](void* at) { ReportRefusal(at); });
  if (ok) {
    g_installed = true;
    Log(EchoVR::LogLevel::Info,
        "[NEVR.COMBAT] heal pass-through installed va=0x%llX (markers are routed; every other heal runs the stock HealServer)",
        static_cast<unsigned long long>(nevr_combat_overcharge::kHealServerVa));
  }
  return ok;
}

}  // namespace binding_heal_server_install
