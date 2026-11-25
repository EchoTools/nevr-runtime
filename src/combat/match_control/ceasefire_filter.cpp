#include "combat/match_control/ceasefire_filter.h"

#include <winsock2.h>
#include <windows.h>

#include <atomic>
#include <cstring>
#include <string>

#include "combat/match_control/ceasefire_filter_rules.h"
#include "core/logging.h"
#include "nevr/pc/nevr_common.h"
#include "runtime/combat/rules_state.h"
#include "runtime/combat/write_gate.h"
#include "runtime/hook/patching.h"

namespace nevr_combat::match_control::ceasefire_filter {
namespace {

// The game's signature, as veilnet.cpp's dispatch_component_fn gives it: (gameSpace, eventSymbol, link, param, flags).
using DispatchFn = void(__fastcall*)(std::uint64_t, std::uint64_t, std::uint64_t, std::uint64_t, std::uint32_t);

SRWLOCK g_lock = SRWLOCK_INIT;  // guards g_target and the install / removal
void* g_target = nullptr;       // the hooked address while the detour is in place
// The trampoline while the detour is in place. PatchDetour publishes it before it enables the detour (core/hook_lifecycle.h), so the
// first call through the detour already finds it.
DispatchFn g_real = nullptr;
std::atomic<volatile std::uint8_t*> g_mailbox{nullptr};
std::atomic<std::uint64_t> g_dropped{0};

void __fastcall Detour(std::uint64_t space, std::uint64_t event, std::uint64_t link, std::uint64_t param, std::uint32_t flags) {
  const nevr_combat::rules::RulesState rules(g_mailbox.load(std::memory_order_acquire));
  const auto paused = static_cast<PauseState>(static_cast<std::uint8_t>(rules.Paused()));
  const Drop which = Decide(event, paused, OwnRaiseActive());
  if (which != Drop::kNone) {
    g_dropped.fetch_add(1, std::memory_order_relaxed);
    Log(EchoVR::LogLevel::Debug, "%s", DropLine(which, paused).c_str());
    return;
  }
  g_real(space, event, link, param, flags);
}

std::uint64_t AsVa(const void* p) { return reinterpret_cast<std::uintptr_t>(p); }

void Warn(const std::string& line) { Log(EchoVR::LogLevel::Warning, "%s", line.c_str()); }

}  // namespace

bool Install(std::uintptr_t gameBase, volatile std::uint8_t* mailbox) {
  AcquireSRWLockExclusive(&g_lock);
  if (g_target != nullptr) {
    ReleaseSRWLockExclusive(&g_lock);
    return true;
  }
  void* const target = nevr::ResolveVA_Checked(gameBase, kDispatchVa);
  if (target == nullptr) {
    Warn(RefusedLine(gameBase + kDispatchRva, "unresolved", nullptr));
    ReleaseSRWLockExclusive(&g_lock);
    return false;
  }
  if (!nevr::ValidatePrologue(target, kPrologue.data(), kPrologueSize)) {
    Prologue actual{};
    std::memcpy(actual.data(), target, kPrologueSize);
    Warn(RefusedLine(AsVa(target), actual, CheckPrologue(actual)));
    ReleaseSRWLockExclusive(&g_lock);
    return false;
  }
  // GateWrite logs the runtime's range it met; the line below says what this component loses.
  if (!nevr_combat::GateWrite(target, kPrologueSize, kHookName)) {
    Warn(RefusedLine(AsVa(target), "overlap", nullptr));
    ReleaseSRWLockExclusive(&g_lock);
    return false;
  }
  g_mailbox.store(mailbox, std::memory_order_release);
  g_dropped.store(0, std::memory_order_relaxed);
  g_real = reinterpret_cast<DispatchFn>(target);
  if (!PatchDetour(&g_real, reinterpret_cast<PVOID>(&Detour), kHookName)) {  // PatchDetour logs the failed stage (N126)
    g_real = nullptr;
    g_mailbox.store(nullptr, std::memory_order_release);
    Warn(RefusedLine(AsVa(target), "detour_failed", Hooking::LastAttachError()));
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
         " consequence=\"the detour stays in place and keeps filtering\"");
    ReleaseSRWLockExclusive(&g_lock);
    return false;
  }
  Log(EchoVR::LogLevel::Info, "%s status=%s", Head("hook removed", AsVa(g_target)).c_str(), MH_StatusToString(status));
  Log(EchoVR::LogLevel::Info, "%s", SummaryLine(g_dropped.load(std::memory_order_relaxed)).c_str());
  // The game's bytes are back: a call that reads g_real after this store reaches the game's own function, never a freed trampoline
  // through a null pointer. (A thread already inside Detour before PatchRetire freed the trampoline is not covered: nothing removes
  // this detour while the game runs; the cutover seam that installs it owns that window.)
  g_real = reinterpret_cast<DispatchFn>(g_target);
  g_mailbox.store(nullptr, std::memory_order_release);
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

std::uint64_t DropCount() { return g_dropped.load(std::memory_order_relaxed); }

void LogSummary() { Log(EchoVR::LogLevel::Info, "%s", SummaryLine(DropCount()).c_str()); }

}  // namespace nevr_combat::match_control::ceasefire_filter
