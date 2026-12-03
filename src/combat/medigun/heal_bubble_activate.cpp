#include "combat/medigun/heal_bubble_activate.h"

#include <winsock2.h>
#include <windows.h>

#include <atomic>
#include <cstring>
#include <string>

#include "core/logging.h"
#include "nevr/pc/nevr_common.h"
#include "runtime/combat/fault_contain.h"
#include "runtime/combat/write_gate.h"
#include "runtime/hook/patching.h"

namespace nevr_combat_medigun::heal_bubble_activate {
namespace {

// The game's signature: CR15NetHealBubbleCS::ActivateHealBubble(this, handle), Win64 RCX and EDX (the prologue stores EDX at [RSP+0x10]).
using ActivateFn = void(__fastcall*)(std::uint64_t, std::uint32_t);
using LocalIndexFn = std::uint32_t (*)() noexcept;

SRWLOCK g_lock = SRWLOCK_INIT;  // guards g_target and the install / removal
void* g_target = nullptr;       // the hooked address while the detour is in place
// The trampoline while the detour is in place. PatchDetour publishes it before it enables the detour (core/hook_lifecycle.h).
ActivateFn g_real = nullptr;
std::atomic<UseSink> g_sink{nullptr};
std::atomic<LocalIndexFn> g_localIndex{nullptr};

// A read that cannot fault the game: a stale handle or a freed system is "unreadable", never a crash.
struct ContainedRead {
  bool operator()(std::uint64_t address, void* out, std::size_t size) const {
    return nevr_combat::contain::Contained([&] { std::memcpy(out, reinterpret_cast<const void*>(address), size); });
  }
};

void __fastcall Detour(std::uint64_t cs, std::uint32_t handle) {
  ContainedRead read;
  ObserveCall(
      cs, handle, [&] { g_real(cs, handle); }, read,
      [] {
        const LocalIndexFn fn = g_localIndex.load(std::memory_order_acquire);
        return fn != nullptr ? fn() : kNoPlayerIndex;
      },
      g_sink.load(std::memory_order_acquire));
}

std::uint64_t AsVa(const void* p) { return reinterpret_cast<std::uintptr_t>(p); }

void Warn(const std::string& line) { Log(EchoVR::LogLevel::Warning, "%s", line.c_str()); }

}  // namespace

bool Install(std::uintptr_t gameBase, UseSink sink, std::uint32_t (*localIndex)() noexcept) {
  AcquireSRWLockExclusive(&g_lock);
  if (g_target != nullptr) {
    ReleaseSRWLockExclusive(&g_lock);
    return true;
  }
  void* const target = nevr::ResolveVA_Checked(gameBase, kHealBubbleActivateVa);
  if (target == nullptr) {
    Warn(RefusedLine(gameBase + kHealBubbleActivateRva, "unresolved", nullptr));
    ReleaseSRWLockExclusive(&g_lock);
    return false;
  }
  if (!nevr::ValidatePrologue(target, kHealBubbleActivatePrologue.data(), kHealBubbleActivatePrologueSize)) {
    Prologue actual{};
    std::memcpy(actual.data(), target, kHealBubbleActivatePrologueSize);
    Warn(RefusedLine(AsVa(target), actual, CheckPrologue(actual)));
    ReleaseSRWLockExclusive(&g_lock);
    return false;
  }
  // GateWrite logs the runtime's range it met; the line below says what this component loses.
  if (!nevr_combat::GateWrite(target, kHealBubbleActivatePrologueSize, kHookName)) {
    Warn(RefusedLine(AsVa(target), "overlap", nullptr));
    ReleaseSRWLockExclusive(&g_lock);
    return false;
  }
  g_sink.store(sink, std::memory_order_release);
  g_localIndex.store(localIndex, std::memory_order_release);
  g_real = reinterpret_cast<ActivateFn>(target);
  if (!PatchDetour(&g_real, reinterpret_cast<PVOID>(&Detour), kHookName)) {  // PatchDetour logs the failed stage (N126)
    g_real = nullptr;
    g_sink.store(nullptr, std::memory_order_release);
    g_localIndex.store(nullptr, std::memory_order_release);
    Warn(RefusedLine(AsVa(target), "detour_failed", nevr_hooking::LastAttachError()));
    ReleaseSRWLockExclusive(&g_lock);
    return false;
  }
  g_target = target;
  Log(EchoVR::LogLevel::Info, "%s", AppliedLine(AsVa(target)).c_str());
  ReleaseSRWLockExclusive(&g_lock);
  return true;
}

bool Remove() {
  AcquireSRWLockExclusive(&g_lock);
  if (g_target == nullptr) {
    ReleaseSRWLockExclusive(&g_lock);
    return true;
  }
  const MH_STATUS status = PatchRetire(g_target);
  if (status != MH_OK && status != MH_ERROR_NOT_CREATED) {
    Warn(Head("hook not removed", AsVa(g_target)) + " status=" + MH_StatusToString(status) +
         " consequence=\"the detour stays in place and keeps observing\"");
    ReleaseSRWLockExclusive(&g_lock);
    return false;
  }
  Log(EchoVR::LogLevel::Info, "%s status=%s", Head("hook removed", AsVa(g_target)).c_str(), MH_StatusToString(status));
  g_sink.store(nullptr, std::memory_order_release);
  g_real = reinterpret_cast<ActivateFn>(g_target);
  g_target = nullptr;
  ReleaseSRWLockExclusive(&g_lock);
  return true;
}

bool Installed() {
  AcquireSRWLockShared(&g_lock);
  const bool on = g_target != nullptr;
  ReleaseSRWLockShared(&g_lock);
  return on;
}

}  // namespace nevr_combat_medigun::heal_bubble_activate
