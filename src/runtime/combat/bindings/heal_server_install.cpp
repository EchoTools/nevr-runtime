// The install of the damageable subsystem's HealServer entry: markers go to their input and every other heal runs the reconstructed body, or
// the stock function when a callee check failed. It first checks and resolves the functions the body calls, then checks the pinned prologue at the checked game
// address (nevr::ResolveVA_Checked, nevr::ValidatePrologue), then attaches nevr_combat::binding_heal_server::HealServerEntry through the one
// hook manager (PatchDetour: HookGuard records the target, and a failed attach is a Warning there). The order is
// nevr_combat::binding_heal_server::InstallPassThrough's. This is the one file of the HealServer binding that includes a Windows header (through the
// hook manager); the binding and its body stay free of it. Inert until the cutover calls InstallHealServer.
//
// Ported from he_is_the_cat's plugin/powerboost.cpp (heisthecat31/EchoCombat, c3ff4b54): its Hooked_Heal hook, which the former
// powerboost.cpp of this repo installed with DetourAttach after the same prologue check; nothing installs that hook now.
#include <winsock2.h>
#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>

#include "core/logging.h"
#include "nevr/pc/nevr_common.h"
#include "runtime/combat/bindings/heal_server_entry.h"
#include "runtime/hook/patching.h"
#include "runtime/lifecycle/readable_memory.h"

namespace nevr_combat::binding_heal_server_install {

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
    firstDifference = std::to_string(nevr_combat::binding_heal_server::FirstPrologueDifference(live));
  }
  Log(EchoVR::LogLevel::Warning,
      "[NEVR.PATCH] hook failed name=%s va=%p pin_va=0x%llX expected=%s actual=%s first_diff=%s check=prologue (the HealServer "
      "pass-through is not installed; the stock HealServer runs)",
      nevr_combat::binding_heal_server::kHealHookName, at, static_cast<unsigned long long>(nevr_combat_overcharge::kHealServerVa), expected.c_str(),
      actual.c_str(), firstDifference.c_str());
}

// Rule 6 line for a callee whose address did not resolve or whose bytes are not the pinned ones: the name, the pinned VA, the expected
// and the actual prologue.
void ReportCalleeRefusal(const nevr_combat_overcharge::HealCalleePin& pin, void* at) {
  const std::string expected = Hex(pin.prologue.data(), pin.prologue.size());
  const std::string actual = at != nullptr ? Hex(static_cast<const std::uint8_t*>(at), pin.prologue.size()) : std::string("unresolved");
  Log(EchoVR::LogLevel::Warning,
      "[NEVR.PATCH] hook failed name=\"HealServer callee %s\" va=%p pin_va=0x%llX expected=%s actual=%s check=prologue (the reconstructed "
      "HealServer body is not enabled; ordinary heals run the stock HealServer)",
      pin.name, at, static_cast<unsigned long long>(nevr_combat_overcharge::kHealServerImageBase + pin.rva), expected.c_str(),
      actual.c_str());
}

// Resolves the five functions the body calls and reads its data word. Every callee's pinned prologue is compared before its address is
// kept; one that does not match leaves the body off (the stock function keeps running ordinary heals) and is named at Warning.
bool EnableReconstructedBody(std::uintptr_t imageBase) {
  void* resolved[nevr_combat_overcharge::kHealCalleeCount] = {};
  bool ok = true;
  for (std::size_t i = 0; i < nevr_combat_overcharge::kHealCalleeCount; ++i) {
    const nevr_combat_overcharge::HealCalleePin& pin = nevr_combat_overcharge::kHealCallees[i];
    void* at = nevr::ResolveVA_Checked(imageBase, nevr_combat_overcharge::kHealServerImageBase + pin.rva);
    if (at == nullptr || !nevr::ValidatePrologue(at, pin.prologue.data(), pin.prologue.size())) {
      ReportCalleeRefusal(pin, at);
      ok = false;
      continue;
    }
    resolved[i] = at;
  }
  const std::uint64_t wordVa = nevr_combat_overcharge::kHealServerImageBase + nevr_combat_overcharge::kHealInvalidHandleRva;
  const void* const word = nevr::ResolveVA_Checked(imageBase, wordVa);
  if (word == nullptr) {
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.PATCH] heal body not enabled reason=invalid_handle_word_unresolved va=0x%llX (ordinary heals run the stock HealServer)",
        static_cast<unsigned long long>(wordVa));
    return false;
  }
  if (!ok) return false;
  nevr_combat::binding_heal_server::HealCallees callees{};
  callees.update_weapon_system = resolved[0];
  callees.is_player_unassigned_weapon_state = resolved[1];
  callees.compare_sync_fields = resolved[2];
  callees.resolve_handle = resolved[3];
  callees.send_message = resolved[4];
  std::memcpy(&callees.invalid_handle, word, sizeof callees.invalid_handle);
  nevr_combat::binding_heal_server::EnableBody(callees);
  Log(EchoVR::LogLevel::Debug,
      "[NEVR.COMBAT] heal body callees resolved invalid_handle=0x%08x callees=%zu (the entry runs the body once it attaches)",
      static_cast<unsigned>(callees.invalid_handle), nevr_combat_overcharge::kHealCalleeCount);
  return true;
}

}  // namespace

bool InstallHealServer(std::uintptr_t imageBase) {
  std::lock_guard<std::mutex> guard(g_installLock);
  if (g_installed) return true;  // one attach per process: a second call is not a mismatch, and nothing is written again
  // The body is enabled before the hook attaches, so the first heal the detour sees already runs it; a refusal leaves the stock path.
  EnableReconstructedBody(imageBase);
  const bool ok = nevr_combat::binding_heal_server::InstallPassThrough(
      [imageBase]() -> void* { return nevr::ResolveVA_Checked(imageBase, nevr_combat_overcharge::kHealServerVa); },
      [](void* at) -> bool {
        return nevr::ValidatePrologue(at, nevr_combat_overcharge::kHealServerPrologue.data(),
                                      nevr_combat_overcharge::kHealServerPrologueBytes);
      },
      [](nevr_combat::binding_heal_server::StockHealFn* slot, const char* name) -> bool {
        return PatchDetour(slot, reinterpret_cast<PVOID>(&nevr_combat::binding_heal_server::HealServerEntry), name) != FALSE;
      },
      [](void* at) { ReportRefusal(at); });
  if (ok) {
    g_installed = true;
    Log(EchoVR::LogLevel::Info,
        "[NEVR.COMBAT] heal entry installed va=0x%llX body=%s (markers are routed first; every other heal runs the %s HealServer)",
        static_cast<unsigned long long>(nevr_combat_overcharge::kHealServerVa), nevr_combat::binding_heal_server::BodyEnabled() ? "on" : "off",
        nevr_combat::binding_heal_server::BodyEnabled() ? "reconstructed" : "stock");
  }
  return ok;
}

}  // namespace nevr_combat::binding_heal_server_install

// The damageable subsystem's other binding, UpdateActiveHealBubble (update_active_heal_bubble.cpp): the gate, the callee resolution, the
// stacking switch's live word, then the detour with the component-virtual adapter on. This is the cutover seam the binding's file names:
// the binding holds no Windows header, so the image base, the live bytes, the resolution of the functions the body calls and the attach live
// here. It replaces the game's own update with the reconstructed body and refuses, writing no hook, on a prologue mismatch, a callee whose
// bytes are not pinned, an unresolved target, a stacking-switch word that is not the body's, or a failed attach.
namespace nevr_combat::binding_update_active_heal_bubble_install {

namespace {

// One attach per process: a second call returns true without reading or writing (the heal entry's rule above), so a repeated Start can
// never turn the adapter off under a live hook.
std::mutex g_coneInstallLock;
bool g_coneInstalled = false;
// The image base the callee resolver below resolves against (a free function has no capture; it is set under the lock, before the call).
std::uintptr_t g_coneImageBase = 0;

void* ResolveInGame(std::uint64_t va) { return nevr::ResolveVA_Checked(g_coneImageBase, va); }

}  // namespace

bool InstallUpdateActiveHealBubble(std::uintptr_t imageBase) {
  std::lock_guard<std::mutex> guard(g_coneInstallLock);
  if (g_coneInstalled) return true;
  g_coneImageBase = imageBase;
  const std::uintptr_t va = nevr_combat::binding_update_active_heal_bubble::UpdateActiveHealBubbleVa();
  void* const at = nevr::ResolveVA_Checked(imageBase, va);
  if (at == nullptr) {
    // Rule 6 text: the pinned VA, the expected prologue, and actual=unresolved (docs/standards/logging.md, Rule 6).
    const std::string text = nevr_combat::binding_update_active_heal_bubble::UnresolvedBodyRefusalText();
    Log(EchoVR::LogLevel::Warning, "%s", text.c_str());
    return false;
  }
  const std::size_t bytes = nevr_combat::binding_update_active_heal_bubble::UpdateActiveHealBubblePrologueBytes();
  const std::uint8_t* const live = static_cast<const std::uint8_t*>(at);
  std::size_t firstDifference = bytes;
  const nevr_combat::binding_update_active_heal_bubble::InstallGate gate =
      nevr_combat::binding_update_active_heal_bubble::CheckInstallGate(live, &firstDifference);
  // The callees the body calls, each resolved and checked against its pinned bytes before it is kept; one that fails leaves the body off
  // (the stock update runs), because a body calling through an address whose bytes were not seen is a crash, not a degraded run.
  const char* failedCallee = nullptr;
  std::uint64_t failedVa = 0;
  // The stacking switch: the body reads it as the file's 0. A live word that differs means the game runs its non-default stacking path,
  // which the body would run as 0, so the install refuses and the stock update keeps running.
  const std::uintptr_t switchVa = nevr_combat::binding_update_active_heal_bubble::StackingSwitchVa();
  std::uint64_t stackingSwitch = 0;
  bool stackingRead = false;
  // The adapter is on before the hook is enabled, so the first detoured call reaches the game's PC component slots; a failed attach turns
  // it off again (PatchDetour reports the failure at Warning, N126). The order itself is the binding's InstallConeInOrder, so the native
  // test drives every refusal without a game.
  void* slot = at;
  const nevr_combat::binding_update_active_heal_bubble::ConeInstallResult result =
      nevr_combat::binding_update_active_heal_bubble::InstallConeInOrder(
          [&gate] { return gate; },
          [&failedCallee, &failedVa] {
            return nevr_combat::binding_update_active_heal_bubble::ResolvePcCallees(&ResolveInGame, &nevr::ValidatePrologue, &failedCallee, &failedVa);
          },
          [imageBase, switchVa, &stackingSwitch, &stackingRead] {
            const void* const switchAt = nevr::ResolveVA_Checked(imageBase, switchVa);
            if (switchAt == nullptr || !nevr_crash_recovery::IsReadableMemory(switchAt, sizeof stackingSwitch)) return false;
            std::memcpy(&stackingSwitch, switchAt, sizeof stackingSwitch);
            stackingRead = true;
            return nevr_combat::binding_update_active_heal_bubble::StackingSwitchAllowsBody(stackingSwitch);
          },
          [](bool on) { nevr_combat::binding_update_active_heal_bubble::SetPcVirtuals(on); },
          [&slot] {
            return PatchDetour(&slot, reinterpret_cast<PVOID>(&nevr_combat::binding_update_active_heal_bubble::UpdateActiveHealBubbleDetour),
                               nevr_combat::binding_update_active_heal_bubble::HookName()) != FALSE;
          });
  switch (result) {
    case nevr_combat::binding_update_active_heal_bubble::ConeInstallResult::kInstalled:
      g_coneInstalled = true;
      Log(EchoVR::LogLevel::Info,
          "[NEVR.COMBAT] heal bubble update replaced va=0x%llX size=%u (the reconstructed body runs, with the OVERCHARGE link cone at its "
          "radius test; the stock update does not run)",
          static_cast<unsigned long long>(va),
          static_cast<unsigned>(nevr_combat::binding_update_active_heal_bubble::UpdateActiveHealBubbleSize()));
      return true;
    case nevr_combat::binding_update_active_heal_bubble::ConeInstallResult::kRefusedPrologue: {
      const std::string text = nevr_combat::binding_update_active_heal_bubble::PrologueRefusalText(live, firstDifference);
      Log(EchoVR::LogLevel::Warning, "%s", text.c_str());
      return false;
    }
    case nevr_combat::binding_update_active_heal_bubble::ConeInstallResult::kRefusedUnestablished:
      // No gate entry is open today (the binding's table is closed), so this branch is the gate's shape for a future entry, not a live path.
      Log(EchoVR::LogLevel::Info,
          "[NEVR.PATCH] the heal bubble body's install gate refuses: %zu unestablished entries remain (the stock update runs; the OVERCHARGE "
          "link cone is not in force)",
          nevr_combat::binding_update_active_heal_bubble::UnestablishedCalleeCount());
      return false;
    case nevr_combat::binding_update_active_heal_bubble::ConeInstallResult::kRefusedCallee: {
      // Rule 6 wants the actual bytes too. The failed pin's address is resolved and read again (the check already read those bytes when
      // it resolved); an address that did not resolve gives no bytes, and the line says actual=unresolved.
      const void* const liveAt = ResolveInGame(failedVa);
      const std::uint8_t* const liveBytes = liveAt != nullptr ? static_cast<const std::uint8_t*>(liveAt) : nullptr;
      const std::string text = nevr_combat::binding_update_active_heal_bubble::CalleePinRefusalText(
          failedCallee, failedVa, liveBytes, nevr_combat::binding_update_active_heal_bubble::CalleePinBytes());
      Log(EchoVR::LogLevel::Warning, "%s", text.c_str());
      return false;
    }
    case nevr_combat::binding_update_active_heal_bubble::ConeInstallResult::kRefusedStackingSwitch:
      if (!stackingRead) {
        Log(EchoVR::LogLevel::Warning,
            "[NEVR.PATCH] heal bubble body not installed reason=stacking_switch_unreadable va=0x%llX (the stacking switch's live word could "
            "not be read, so the body's 0 is not shown to be the game's; the stock update runs)",
            static_cast<unsigned long long>(switchVa));
      } else {
        Log(EchoVR::LogLevel::Warning,
            "[NEVR.PATCH] heal bubble body not installed reason=stacking_switch value=0x%llX (the game runs its non-default stacking path "
            "and the body would run it as 0; the stock update runs)",
            static_cast<unsigned long long>(stackingSwitch));
      }
      return false;
    case nevr_combat::binding_update_active_heal_bubble::ConeInstallResult::kRefusedAttach:
      // PatchDetour reported the failure at Warning (N126); the ordering turned the component-virtual adapter off again.
      return false;
  }
  return false;
}

}  // namespace nevr_combat::binding_update_active_heal_bubble_install
