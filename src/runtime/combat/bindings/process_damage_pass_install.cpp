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

#include "core/logging.h"
#include "nevr/pc/nevr_common.h"
#include "runtime/combat/bindings/process_damage_pass_entry.h"
#include "runtime/hook/patching.h"

namespace binding_process_damage_pass {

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

}  // namespace binding_process_damage_pass
