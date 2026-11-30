// The install of the damageable subsystem's HealServer entry: markers go to their input and every other heal runs the reconstructed body, or
// the stock function when a callee check failed. It first checks and resolves the functions the body calls, then checks the pinned prologue at the checked game
// address (nevr::ResolveVA_Checked, nevr::ValidatePrologue), then attaches binding_heal_server::HealServerEntry through the one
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
#include <cstring>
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
  binding_heal_server::HealCallees callees{};
  callees.update_weapon_system = resolved[0];
  callees.is_player_unassigned_weapon_state = resolved[1];
  callees.compare_sync_fields = resolved[2];
  callees.resolve_handle = resolved[3];
  callees.send_message = resolved[4];
  std::memcpy(&callees.invalid_handle, word, sizeof callees.invalid_handle);
  binding_heal_server::EnableBody(callees);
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
  const bool ok = binding_heal_server::InstallPassThrough(
      [imageBase]() -> void* { return nevr::ResolveVA_Checked(imageBase, nevr_combat_overcharge::kHealServerVa); },
      [](void* at) -> bool {
        return nevr::ValidatePrologue(at, nevr_combat_overcharge::kHealServerPrologue.data(),
                                      nevr_combat_overcharge::kHealServerPrologueBytes);
      },
      [](binding_heal_server::StockHealFn* slot, const char* name) -> bool {
        return PatchDetour(slot, reinterpret_cast<PVOID>(&binding_heal_server::HealServerEntry), name) != FALSE;
      },
      [](void* at) { ReportRefusal(at); });
  if (ok) {
    g_installed = true;
    Log(EchoVR::LogLevel::Info,
        "[NEVR.COMBAT] heal entry installed va=0x%llX body=%s (markers are routed first; every other heal runs the %s HealServer)",
        static_cast<unsigned long long>(nevr_combat_overcharge::kHealServerVa), binding_heal_server::BodyEnabled() ? "on" : "off",
        binding_heal_server::BodyEnabled() ? "reconstructed" : "stock");
  }
  return ok;
}

}  // namespace binding_heal_server_install

// The damageable subsystem's other binding, UpdateActiveHealBubble (update_active_heal_bubble.cpp): the gate first, then the detour.
// This is the cutover seam the binding's file names: the binding holds no Windows header, so the image base, the live bytes and the
// attach live here. Inert until the cutover calls it; it refuses while the gate lists an entry and writes nothing.
namespace binding_update_active_heal_bubble_install {

bool InstallUpdateActiveHealBubble(std::uintptr_t imageBase) {
  const std::uintptr_t va = binding_update_active_heal_bubble::UpdateActiveHealBubbleVa();
  void* const at = nevr::ResolveVA_Checked(imageBase, va);
  if (at == nullptr) {
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.PATCH] hook failed name=CR15NetHealBubbleCS::UpdateActiveHealBubble va=unresolved pin_va=0x%llX check=prologue (the "
        "stock update runs; the combat core's radius test stays the byte patch)",
        static_cast<unsigned long long>(va));
    return false;
  }
  const std::size_t bytes = binding_update_active_heal_bubble::UpdateActiveHealBubblePrologueBytes();
  const std::uint8_t* const live = static_cast<const std::uint8_t*>(at);
  std::size_t firstDifference = bytes;
  const binding_update_active_heal_bubble::InstallGate gate =
      binding_update_active_heal_bubble::CheckInstallGate(live, &firstDifference);
  if (gate == binding_update_active_heal_bubble::InstallGate::kPrologueMismatch) {
    const std::string text = binding_update_active_heal_bubble::PrologueRefusalText(live, firstDifference);
    Log(EchoVR::LogLevel::Warning, "%s", text.c_str());
    return false;
  }
  if (gate == binding_update_active_heal_bubble::InstallGate::kUnestablished) {
    Log(EchoVR::LogLevel::Info,
        "[NEVR.PATCH] the heal bubble body's install gate refuses: %zu unestablished entries remain (the stock update runs; the cone's "
        "byte patch stays)",
        binding_update_active_heal_bubble::UnestablishedCalleeCount());
    return false;
  }
  // kPass needs the detour's attach, which the adapters' commit adds: until then the gate's 11 entries keep this unreachable.
  Log(EchoVR::LogLevel::Warning,
      "[NEVR.PATCH] the heal bubble body's gate passed but the detour attach is not written yet (the stock update runs)");
  return false;
}

}  // namespace binding_update_active_heal_bubble_install
