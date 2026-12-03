// The install of ApplyDamageAndNotify's pass-through (option B: the stock apply runs with the hit's context recorded on this thread). It checks
// the 13 pinned prologue bytes at the checked game address (nevr::ResolveVA_Checked, nevr::ValidatePrologue), then attaches the entry through
// the hook manager (PatchDetour: HookGuard records the target, and a failed attach is a Warning there). The order is the shared one in
// pass_through_slot.h. This is the one file of the apply pass-through that includes a Windows header. Inert until the cutover calls the
// install. The 13 pinned bytes are the prologue of ApplyDamageAndNotify at echovr.exe 0x140CC10B0 (0x140CC10B0 to 0x140CC10BC), read in
// the disassembly.
#include <winsock2.h>
#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <mutex>
#include <string>

#include "core/logging.h"
#include "nevr/pc/nevr_common.h"
#include "runtime/combat/bindings/apply_damage_pass_entry.h"
#include "runtime/combat/bindings/pass_through_slot.h"
#include "runtime/hook/patching.h"

namespace nevr_combat::binding_apply_damage_pass {

namespace {

// Two hex digits and the NUL of one byte's text.
constexpr std::size_t kHexTextBytes = 3;

// The install runs under this lock, so a second call from another thread waits, then returns true with nothing written again.
std::mutex g_installLock;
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
void ReportRefusal(void* at) {
  constexpr std::size_t kBytes = nevr_combat_overcharge::kApplyPrologueBytes;
  const std::string expected = Hex(nevr_combat_overcharge::kApplyDamageAndNotifyPrologue.data(), kBytes);
  std::string actual = "unresolved";
  std::string firstDifference = "none";
  if (at != nullptr) {
    const auto* live = static_cast<const std::uint8_t*>(at);
    actual = Hex(live, kBytes);
    firstDifference = std::to_string(FirstApplyPrologueDifference(live));
  }
  Log(EchoVR::LogLevel::Warning,
      "[NEVR.PATCH] hook failed name=%s va=%p pin_va=0x%llX expected=%s actual=%s first_diff=%s check=prologue (the ApplyDamageAndNotify "
      "pass-through is not installed; the stock function runs)",
      kApplyHookName, at, static_cast<unsigned long long>(nevr_combat_overcharge::kApplyDamageAndNotify), expected.c_str(), actual.c_str(),
      firstDifference.c_str());
}

}  // namespace

bool InstallApplyDamageAndNotify(std::uintptr_t imageBase) {
  std::lock_guard<std::mutex> guard(g_installLock);
  if (g_installed) return true;  // one attach per process: a second call is not a mismatch, and nothing is written again
  const bool ok = nevr_combat::binding_pass_through::InstallPassThroughSlot(
      g_stock_apply,
      [imageBase]() -> void* { return nevr::ResolveVA_Checked(imageBase, nevr_combat_overcharge::kApplyDamageAndNotify); },
      [](void* at) -> bool {
        return nevr::ValidatePrologue(at, nevr_combat_overcharge::kApplyDamageAndNotifyPrologue.data(),
                                      nevr_combat_overcharge::kApplyPrologueBytes);
      },
      [](StockApplyFn* slot, const char* name) -> bool {
        return PatchDetour(slot, reinterpret_cast<PVOID>(&ApplyDamageAndNotifyPassThroughEntry), name) != FALSE;
      },
      [](void* at) { ReportRefusal(at); }, kApplyHookName);
  if (ok) {
    g_installed = true;
    Log(EchoVR::LogLevel::Info,
        "[NEVR.COMBAT] apply pass-through installed va=0x%llX "
        "(the hit's shooter, the a8 key and the a7 table selector are recorded for the stock call)",
        static_cast<unsigned long long>(nevr_combat_overcharge::kApplyDamageAndNotify));
  }
  return ok;
}

}  // namespace nevr_combat::binding_apply_damage_pass
