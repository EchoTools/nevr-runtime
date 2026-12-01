#include "runtime/patch/input_filter_hook.h"

#include <winsock2.h>
#include <windows.h>

#include <cstdio>

#include "core/hooking.h"
#include "core/logging.h"
#include "nevr/pc/nevr_common.h"
#include "runtime/hook/patching.h"
#include "runtime/lifecycle/readable_memory.h"
#include "runtime/patch/input_filter_targets.h"

namespace nevr_input::hook {
namespace {

using WrapperFn = int(__fastcall*)(void* session, unsigned controllerTypes, OvrInputState* state);

constexpr const char* kHookName = "ovr_GetInputState wrapper (echovr.exe fcn.141366220)";  // HookGuard's name for the detour
constexpr std::size_t kHexDigitsPerByte = 2;
constexpr std::size_t kHexTextBytes = targets::kPrologueBytes * kHexDigitsPerByte + 1;  // the digits and the NUL
constexpr std::size_t kHexFieldBytes = 3;  // "%02x" writes two digits and the NUL that snprintf needs past them
constexpr const char* kUnreadable = "unreadable";

SRWLOCK g_lock = SRWLOCK_INIT;            // the filters, the install and the removal; the detour takes it shared
void* g_target = nullptr;                 // the wrapper's address while the detour is in place
// The trampoline while the detour is in place, else the game's wrapper. PatchDetour publishes the trampoline here before it
// enables the detour, so the first call through the detour already finds it.
WrapperFn g_wrapper = nullptr;
InputFilterList g_filters;                // guarded by g_lock
// True on a thread while it runs the filters with g_lock held shared: a call that takes g_lock exclusive refuses there.
thread_local bool t_inFilters = false;
// 1 once a filter's throw has been logged: the Warning is once per process, because the detour runs every frame.
volatile LONG g_throwReported = 0;

// The first throw of the process, in one Warning. Later throws are counted by nothing and logged by nothing.
void ReportThrow(const ApplyResult& applied) {
  if (InterlockedExchange(&g_throwReported, 1) != 0) return;
  Log(EchoVR::LogLevel::Warning,
      "[NEVR.PATCH] input filter threw index=%zu threw=%zu ran=%zu consequence=that filter's change to this call's input "
      "state may be partial; the other filters ran and the game got its wrapper's result unchanged; a later throw is not "
      "logged again",
      applied.firstThrowIndex, applied.threw, applied.ran);
}

// True, after one Warning, when this thread is running the filters: `call` would wait forever for the lock it holds.
bool RefusedInsideFilter(const char* call) {
  if (!t_inFilters) return false;
  Log(EchoVR::LogLevel::Warning,
      "[NEVR.PATCH] input filter call refused call=%s reason=inside_filter consequence=the call does nothing; it would wait "
      "forever for the lock the running filter's call holds",
      call);
  return true;
}

int __fastcall Hooked(void* session, unsigned controllerTypes, OvrInputState* state) {
  const int result = g_wrapper(session, controllerTypes, state);
  if (ShouldFilter(result, state)) {
    AcquireSRWLockShared(&g_lock);
    t_inFilters = true;
    const ApplyResult applied = g_filters.Apply(*state);
    t_inFilters = false;
    ReleaseSRWLockShared(&g_lock);
    if (applied.threw > 0) ReportThrow(applied);
  }
  return result;
}

void HexBytes(const std::uint8_t* bytes, std::size_t n, char* out, std::size_t size) {
  std::size_t at = 0;
  for (std::size_t i = 0; i < n && at + kHexFieldBytes <= size; ++i) {
    at += static_cast<std::size_t>(std::snprintf(out + at, size - at, "%02x", bytes[i]));
  }
  if (at < size) out[at] = '\0';
}

// Called with g_lock held. True when the detour is in place afterwards.
bool InstallLocked(std::uintptr_t gameBase) {
  if (g_target != nullptr) return true;
  void* const target = nevr::ResolveVA_Checked(gameBase, targets::kOvrGetInputStateVa);
  if (target == nullptr) {
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.PATCH] input filter hook not installed name=%s va=0x%llX reason=unmapped consequence=the input filters are not "
        "applied; the rules that read the input state stay off",
        kHookName, static_cast<unsigned long long>(targets::kOvrGetInputStateVa));
    return false;
  }
  if (!nevr::ValidatePrologue(target, targets::kOvrGetInputStatePrologue.data(), targets::kPrologueBytes)) {
    const auto* const actual = static_cast<const std::uint8_t*>(target);
    char expected[kHexTextBytes];
    char have[kHexTextBytes] = "";
    std::size_t differs = 0;
    HexBytes(targets::kOvrGetInputStatePrologue.data(), targets::kPrologueBytes, expected, sizeof expected);
    if (nevr_crash_recovery::IsReadableMemory(actual, targets::kPrologueBytes)) {
      while (differs < targets::kPrologueBytes && actual[differs] == targets::kOvrGetInputStatePrologue[differs]) ++differs;
      HexBytes(actual, targets::kPrologueBytes, have, sizeof have);
    } else {
      std::snprintf(have, sizeof have, "%s", kUnreadable);
    }
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.PATCH] input filter hook not installed name=%s va=0x%llX reason=prologue_mismatch first_difference=%zu "
        "expected=%s actual=%s consequence=the input filters are not applied; the rules that read the input state stay off "
        "(not the supported echovr.exe build, or something else wrote there)",
        kHookName, static_cast<unsigned long long>(targets::kOvrGetInputStateVa), differs, expected, have);
    return false;
  }
  auto* const wrapper = reinterpret_cast<WrapperFn>(target);
  g_wrapper = wrapper;
  // On a failure PatchDetour leaves g_wrapper as it was (AttachPublished puts the prior pointer back) and logs the stage (N126).
  if (!PatchDetour(&g_wrapper, reinterpret_cast<PVOID>(&Hooked), kHookName)) {
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.PATCH] input filter hook not installed name=%s va=0x%llX reason=%s consequence=the input filters are not "
        "applied; the rules that read the input state stay off",
        kHookName, static_cast<unsigned long long>(targets::kOvrGetInputStateVa), nevr_hooking::LastAttachError());
    return false;
  }
  g_target = target;
  Log(EchoVR::LogLevel::Info,
      "[NEVR.PATCH] input filter hook installed va=0x%llX consequence=each successful ovr_GetInputState call runs the "
      "registered input filters, in order, before the game reads its state",
      static_cast<unsigned long long>(targets::kOvrGetInputStateVa));
  return true;
}

// Called with g_lock held. True when the detour is gone afterwards.
bool UninstallLocked() {
  if (g_target == nullptr) return true;
  const MH_STATUS status = PatchRetire(g_target);
  if (status != MH_OK && status != MH_ERROR_NOT_CREATED) {
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.PATCH] input filter hook removal failed va=0x%llX status=%s (the detour stays in place and runs the filters)",
        static_cast<unsigned long long>(targets::kOvrGetInputStateVa), MH_StatusToString(status));
    return false;
  }
  // The game's bytes are back, so a call that reads g_wrapper after this store reaches the game's own wrapper. A call already
  // inside Hooked when PatchRetire frees the trampoline is not covered here: Uninstall is for boot and tests, not for a
  // running game's frames.
  g_wrapper = reinterpret_cast<WrapperFn>(g_target);
  g_target = nullptr;
  Log(EchoVR::LogLevel::Info, "[NEVR.PATCH] input filter hook removed va=0x%llX (the game's wrapper runs unfiltered)",
      static_cast<unsigned long long>(targets::kOvrGetInputStateVa));
  return true;
}

}  // namespace

bool Install(std::uintptr_t gameBase) {
  if (RefusedInsideFilter("Install")) return false;
  AcquireSRWLockExclusive(&g_lock);
  const bool installed = InstallLocked(gameBase);
  ReleaseSRWLockExclusive(&g_lock);
  return installed;
}

bool Uninstall() {
  if (RefusedInsideFilter("Uninstall")) return false;
  AcquireSRWLockExclusive(&g_lock);
  const bool removed = UninstallLocked();
  ReleaseSRWLockExclusive(&g_lock);
  return removed;
}

bool Installed() {
  AcquireSRWLockShared(&g_lock);
  const bool installed = g_target != nullptr;
  ReleaseSRWLockShared(&g_lock);
  return installed;
}

unsigned RegisterFilter(InputFilter filter) {
  if (RefusedInsideFilter("RegisterFilter")) return kNoFilterId;
  AcquireSRWLockExclusive(&g_lock);
  const unsigned id = g_filters.Register(filter);
  const std::size_t count = g_filters.Count();
  ReleaseSRWLockExclusive(&g_lock);
  if (id == kNoFilterId) {
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.PATCH] input filter refused reason=%s filters=%zu consequence=the filter does not run on the input state",
        filter == nullptr ? "null" : "full", count);
  } else {
    Log(EchoVR::LogLevel::Debug, "[NEVR.PATCH] input filter registered id=%u filters=%zu", id, count);
  }
  return id;
}

bool UnregisterFilter(unsigned id) {
  if (RefusedInsideFilter("UnregisterFilter")) return false;
  AcquireSRWLockExclusive(&g_lock);
  const bool removed = g_filters.Unregister(id);
  const std::size_t count = g_filters.Count();
  ReleaseSRWLockExclusive(&g_lock);
  if (removed) Log(EchoVR::LogLevel::Debug, "[NEVR.PATCH] input filter unregistered id=%u filters=%zu", id, count);
  return removed;
}

std::size_t FilterCount() {
  AcquireSRWLockShared(&g_lock);
  const std::size_t count = g_filters.Count();
  ReleaseSRWLockShared(&g_lock);
  return count;
}

#ifdef NEVR_TEST_HOOKS
void ResetThrowReportForTest() { InterlockedExchange(&g_throwReported, 0); }
#endif

}  // namespace nevr_input::hook
