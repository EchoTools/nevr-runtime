// S56b: the one detour on echovr.exe's ovr_GetInputState wrapper (runtime/patch/input_filter_hook.h), under MinHook against a
// fake game image. The image holds the wrapper's 55 real bytes at their real RVA (FINDING-S56a, read from the game's binary),
// and the slot it jumps through at its real RVA, filled with a stand-in for the LibOVR export. The detour, the prologue
// check, PatchDetour and HookGuard are the production code.
//
// NOT shown here: that echovr.exe has these bytes on a live process, or how often the wrapper runs in a run (the frequency is
// owed a live measurement, ADR 0038), or that a filter changes what the game reads.

#include <gtest/gtest.h>

#include <winsock2.h>
#include <windows.h>

#include <MinHook.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "core/hooking.h"
#include "core/logging.h"
#include "nevr/pc/nevr_common.h"
#include "runtime/hook/hook_guard.h"
#include "runtime/patch/input_filter_hook.h"
#include "runtime/patch/input_filter_rules.h"
#include "runtime/patch/input_filter_targets.h"

namespace {

namespace hook = nevr_input::hook;
namespace targets = nevr_input::targets;
using nevr_input::InputFilter;
using nevr_input::kMaxInputFilters;
using nevr_input::kNoFilterId;
using nevr_input::OvrInputState;

// The wrapper's RVA and its slot's RVA, from the pinned VAs and the image base.
constexpr std::uint64_t kThunkRva = targets::kOvrGetInputStateVa - nevr::ECHOVR_DEFAULT_IMAGE_BASE;
constexpr std::uint64_t kSlotRva = targets::kOvrGetInputStateSlotVa - nevr::ECHOVR_DEFAULT_IMAGE_BASE;
// The wrapper's call of its memset (the empty-slot path): CALL 0x1414f4bd0, a stub here that only returns.
constexpr std::uint64_t kMemsetRva = 0x1414f4bd0ULL - nevr::ECHOVR_DEFAULT_IMAGE_BASE;
constexpr std::size_t kImageBytes = kSlotRva + 0x1000;
constexpr std::uint8_t kRetOpcode = 0xC3;
constexpr std::size_t kSlotBytes = sizeof(std::uint64_t);

// The wrapper's bytes as read from the game (revault_read_memory 0x141366220, 55 bytes).
constexpr std::array<std::uint8_t, targets::kOvrGetInputStateBytes> kThunk = {
    0x48, 0x83, 0xec, 0x28, 0x4c, 0x8b, 0x0d, 0xe5, 0x53, 0xd8, 0x00, 0x49, 0x8b, 0xc0, 0x4d, 0x85,
    0xc9, 0x75, 0x1d, 0x48, 0x85, 0xc0, 0x74, 0x0e, 0x33, 0xd2, 0x45, 0x8d, 0x41, 0x78, 0x48, 0x8b,
    0xc8, 0xe8, 0x8a, 0xe9, 0x18, 0x00, 0xb8, 0x14, 0xfc, 0xff, 0xff, 0x48, 0x83, 0xc4, 0x28, 0xc3,
    0x48, 0x83, 0xc4, 0x28, 0x49, 0xff, 0xe1};

// The prologue's byte 9 is the one the mismatch case changes (0xd8 -> 0xd9).
constexpr std::size_t kChangedByte = 9;
constexpr std::uint8_t kChangedValue = 0xd9;
constexpr const char* kExpectedHex = "4883ec284c8b0de553d800498bc04d85";
constexpr const char* kChangedHex = "4883ec284c8b0de553d900498bc04d85";

constexpr float kRawRightTrigger = 0.5f;    // what the stand-in wrapper writes: the value a filter must see
constexpr float kFilterWrote = 0.0f;        // what the test filter writes back
constexpr float kMarkerTrigger = 0.25f;     // what the caller puts in the state: the empty-slot path must leave it alone
constexpr int kSuccess = 0;
constexpr int kEmptySlotResult = static_cast<int>(0xfffffc14u);
constexpr std::uintptr_t kSessionMarker = 0x1420c77a0ULL;   // the caller's session, as the game passes it
constexpr unsigned kControllerMask = 3;                     // LTouch | RTouch, as the game passes it
constexpr int kFilterAMark = 1;                             // what FilterA pushes on g_order
constexpr int kFilterBMark = 2;                             // what FilterB pushes on g_order
constexpr int kNotCalled = -2;                              // a worker's result before the wrapper returned
constexpr DWORD kReentryWaitMs = 5000;  // a refused call returns at once; a deadlocked one never does
constexpr std::size_t kTwo = 2;
// The unreadable case: a page of the image whose last kReadableBytes bytes start the wrapper, with a PAGE_NOACCESS page after
// it. The first kMatchedBytes match the prologue and the next one differs, so ValidatePrologue stops before the boundary and
// never faults, while the 16 bytes the Warning would print run into the page no one can read.
constexpr std::size_t kPageBytes = 0x1000;
constexpr std::size_t kMatchedBytes = 3;
constexpr std::size_t kReadableBytes = kMatchedBytes + 1;
constexpr std::uint8_t kDifferentByte = 0x90;  // not the prologue's byte at kMatchedBytes (0x28)
constexpr unsigned kNoIdYet = ~0u;      // g_reentryId before the re-entrant filter ran

// The stand-in for the LibOVR export. It records its arguments in its own variables and fills the trigger.
void* g_wrapperSession = nullptr;
unsigned g_wrapperType = 0;
OvrInputState* g_wrapperState = nullptr;
int __fastcall FakeOvrGetInputState(void* session, unsigned controllerTypes, OvrInputState* state) {
  g_wrapperSession = session;
  g_wrapperType = controllerTypes;
  g_wrapperState = state;
  state->indexTriggerRaw[1] = kRawRightTrigger;
  return kSuccess;
}

// The filters record what they were given in their own variables, and the order in g_order.
std::vector<int> g_order;
OvrInputState* g_filterSaw = nullptr;
float g_filterRawSaw = 0.0f;
int g_filterRuns = 0;
void FilterA(OvrInputState& state) {
  g_order.push_back(kFilterAMark);
  g_filterSaw = &state;
  g_filterRawSaw = state.indexTriggerRaw[1];
  ++g_filterRuns;
  state.indexTriggerRaw[1] = kFilterWrote;
}
void FilterB(OvrInputState& state) {
  g_order.push_back(kFilterBMark);
  static_cast<void>(state);
}

// A filter that throws a std::exception every time it runs.
int g_throwerRuns = 0;
void Thrower(OvrInputState& state) {
  static_cast<void>(state);
  ++g_throwerRuns;
  throw std::runtime_error("filter failed");
}

// A filter that calls back into the hook from inside the detour, and what that call returned.
enum class Reentry { kRegister, kUnregister, kInstall, kUninstall };
Reentry g_reentry = Reentry::kRegister;
std::uintptr_t g_reentryBase = 0;
unsigned g_reentryTarget = kNoFilterId;
unsigned g_reentryId = kNoIdYet;
bool g_reentryOk = true;
void FilterReenter(OvrInputState& state) {
  static_cast<void>(state);
  switch (g_reentry) {
    case Reentry::kRegister:
      g_reentryId = hook::RegisterFilter(&FilterB);
      break;
    case Reentry::kUnregister:
      g_reentryOk = hook::UnregisterFilter(g_reentryTarget);
      break;
    case Reentry::kInstall:
      g_reentryOk = hook::Install(g_reentryBase);
      break;
    case Reentry::kUninstall:
      g_reentryOk = hook::Uninstall();
      break;
  }
}

std::vector<std::pair<EchoVR::LogLevel, std::string>> g_logged;
void CaptureLog(EchoVR::LogLevel level, const CHAR* message) { g_logged.emplace_back(level, message); }

int Count(const std::string& needle) {
  int n = 0;
  for (const auto& line : g_logged) n += line.second.find(needle) != std::string::npos ? 1 : 0;
  return n;
}

const std::pair<EchoVR::LogLevel, std::string>* Find(const std::string& needle) {
  for (const auto& line : g_logged) {
    if (line.second.find(needle) != std::string::npos) return &line;
  }
  return nullptr;
}

using WrapperFn = int (*)(void* session, unsigned controllerTypes, OvrInputState* state);

// One call of the wrapper on a thread of its own, so a call that deadlocks fails a named expectation on the test's thread.
struct WorkerCall {
  std::uint8_t* thunk;
  OvrInputState state;
  int result;
};
DWORD WINAPI CallOnWorker(LPVOID param) {
  auto* const call = static_cast<WorkerCall*>(param);
  call->result =
      reinterpret_cast<WrapperFn>(call->thunk)(reinterpret_cast<void*>(kSessionMarker), kControllerMask, &call->state);
  return 0;
}

class InputFilterHook : public ::testing::Test {
 protected:
  void SetUp() override {
    ASSERT_TRUE(nevr_hooking::Initialize());
    nevr_hook_guard::ResetForTest();
    g_logged.clear();
    g_order.clear();
    g_wrapperSession = nullptr;
    g_wrapperType = 0;
    g_wrapperState = nullptr;
    g_filterSaw = nullptr;
    g_filterRawSaw = 0.0f;
    g_filterRuns = 0;
    g_throwerRuns = 0;
    g_reentry = Reentry::kRegister;
    g_reentryTarget = kNoFilterId;
    g_reentryId = kNoIdYet;
    g_reentryOk = true;
    hook::ResetThrowReportForTest();
    SetBootLogSink(&CaptureLog);
    image_ = static_cast<std::uint8_t*>(VirtualAlloc(nullptr, kImageBytes, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
    ASSERT_NE(image_, nullptr) << "VirtualAlloc error=" << GetLastError();
    std::memcpy(Thunk(), kThunk.data(), kThunk.size());
    const auto stand_in = static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(&FakeOvrGetInputState));
    std::memcpy(Slot(), &stand_in, kSlotBytes);
    *(image_ + kMemsetRva) = kRetOpcode;
    g_reentryBase = Base();
  }

  void TearDown() override {
    hook::Uninstall();
    for (const unsigned id : ids_) hook::UnregisterFilter(id);
    ids_.clear();
    if (image_ != nullptr) VirtualFree(image_, 0, MEM_RELEASE);
    image_ = nullptr;
    nevr_hook_guard::ResetForTest();
    SetBootLogSink(nullptr);
  }

  std::uintptr_t Base() const { return reinterpret_cast<std::uintptr_t>(image_); }
  std::uint8_t* Thunk() const { return image_ + kThunkRva; }
  std::uint8_t* Slot() const { return image_ + kSlotRva; }

  // A register of a filter, remembered so TearDown removes it from the one list the hook owns.
  unsigned Register(InputFilter filter) {
    const unsigned id = hook::RegisterFilter(filter);
    if (id != kNoFilterId) ids_.push_back(id);
    return id;
  }

  // One call of the game's wrapper, the way the game makes it: through the wrapper's address.
  int CallWrapper(OvrInputState* state) {
    return reinterpret_cast<WrapperFn>(Thunk())(reinterpret_cast<void*>(kSessionMarker), kControllerMask, state);
  }

  // True when the worker's call returned within kReentryWaitMs; false when it is still waiting (a deadlock).
  bool CallOnAWorker(WorkerCall& call) {
    HANDLE thread = CreateThread(nullptr, 0, &CallOnWorker, &call, 0, nullptr);
    if (thread == nullptr) return false;
    const bool finished = WaitForSingleObject(thread, kReentryWaitMs) == WAIT_OBJECT_0;
    if (finished) CloseHandle(thread);
    return finished;
  }

  std::uint8_t* image_ = nullptr;
  std::vector<unsigned> ids_;
};

}  // namespace

TEST_F(InputFilterHook, AMatchingWrapperInstallsTheDetourAndSaysSo) {
  EXPECT_TRUE(hook::Install(Base()));
  EXPECT_TRUE(hook::Installed());
  EXPECT_EQ(Count("[NEVR.PATCH] input filter hook installed va=0x141366220"), 1);
  const auto* line = Find("[NEVR.PATCH] input filter hook installed va=0x141366220");
  ASSERT_NE(line, nullptr);
  EXPECT_EQ(line->first, EchoVR::LogLevel::Info);
  EXPECT_EQ(Count("input filter hook not installed"), 0);
}

TEST_F(InputFilterHook, AFailedAttachInstallsNothingAndSaysWhy) {
  // Another hook already created on the wrapper (not enabled): MinHook refuses a second one, so PatchDetour fails at its
  // create stage with the bytes still the game's.
  void* other = nullptr;
  ASSERT_EQ(MH_CreateHook(Thunk(), reinterpret_cast<LPVOID>(&FakeOvrGetInputState), &other), MH_OK);
  EXPECT_FALSE(hook::Install(Base()));
  EXPECT_FALSE(hook::Installed());
  EXPECT_EQ(std::memcmp(Thunk(), kThunk.data(), kThunk.size()), 0) << "the image was written by a failed attach";
  const std::string text = "input filter hook not installed name=ovr_GetInputState wrapper (echovr.exe fcn.141366220) "
                           "va=0x141366220 reason=MH_ERROR_ALREADY_CREATED consequence=";
  EXPECT_EQ(Count(text), 1);
  const auto* warning = Find(text);
  ASSERT_NE(warning, nullptr);
  EXPECT_EQ(warning->first, EchoVR::LogLevel::Warning);
  EXPECT_EQ(Count("input filter hook installed"), 0);
  ASSERT_EQ(MH_RemoveHook(Thunk()), MH_OK);
  // Nothing of the failed attempt was kept: the next install takes.
  EXPECT_TRUE(hook::Install(Base()));
  EXPECT_TRUE(hook::Installed());
}

TEST_F(InputFilterHook, AChangedPrologueInstallsNothingAndSaysWhy) {
  Thunk()[kChangedByte] = kChangedValue;
  std::array<std::uint8_t, targets::kOvrGetInputStateBytes> changed{};
  std::memcpy(changed.data(), Thunk(), changed.size());

  EXPECT_FALSE(hook::Install(Base()));
  EXPECT_FALSE(hook::Installed());
  EXPECT_EQ(std::memcmp(Thunk(), changed.data(), changed.size()), 0) << "the image was written on a mismatch";
  const auto* warning = Find("input filter hook not installed");
  ASSERT_NE(warning, nullptr);
  EXPECT_EQ(warning->first, EchoVR::LogLevel::Warning);
  EXPECT_EQ(Count("va=0x141366220 reason=prologue_mismatch first_difference=9 expected=" + std::string(kExpectedHex) +
                  " actual=" + std::string(kChangedHex)),
            1);
}

TEST_F(InputFilterHook, APrologueThatRunsIntoAnUnreadablePageInstallsNothingAndSaysUnreadable) {
  // A reserved range whose page holding the wrapper is committed read-write and whose next page is PAGE_NOACCESS; the base
  // is placed so the wrapper starts kReadableBytes before that page.
  const std::size_t span = kImageBytes + kTwo * kPageBytes;
  auto* const region = static_cast<std::uint8_t*>(VirtualAlloc(nullptr, span + kPageBytes, MEM_RESERVE, PAGE_NOACCESS));
  ASSERT_NE(region, nullptr) << "VirtualAlloc error=" << GetLastError();
  const std::uintptr_t start = reinterpret_cast<std::uintptr_t>(region) + kThunkRva + kPageBytes;
  std::uint8_t* const page = reinterpret_cast<std::uint8_t*>(start - start % kPageBytes);
  std::uint8_t* const wrapper = page + kPageBytes - kReadableBytes;
  ASSERT_NE(VirtualAlloc(page, kPageBytes, MEM_COMMIT, PAGE_READWRITE), nullptr) << "commit error=" << GetLastError();
  ASSERT_NE(VirtualAlloc(page + kPageBytes, kPageBytes, MEM_COMMIT, PAGE_NOACCESS), nullptr)
      << "commit error=" << GetLastError();
  ASSERT_NE(kDifferentByte, targets::kOvrGetInputStatePrologue[kMatchedBytes]);
  std::memcpy(wrapper, targets::kOvrGetInputStatePrologue.data(), kMatchedBytes);
  wrapper[kMatchedBytes] = kDifferentByte;
  const std::uintptr_t base = reinterpret_cast<std::uintptr_t>(wrapper) - kThunkRva;

  EXPECT_FALSE(hook::Install(base));
  EXPECT_FALSE(hook::Installed());
  const auto* warning = Find("input filter hook not installed");
  ASSERT_NE(warning, nullptr);
  EXPECT_EQ(warning->first, EchoVR::LogLevel::Warning);
  EXPECT_EQ(Count("va=0x141366220 reason=prologue_mismatch first_difference=0 expected=" + std::string(kExpectedHex) +
                  " actual=unreadable consequence="),
            1);
  VirtualFree(region, 0, MEM_RELEASE);
}

TEST_F(InputFilterHook, AnUnmappedImageInstallsNothingAndSaysWhy) {
  // A reserved range with nothing committed in it: the wrapper's address is not a committed page, so the install stops
  // before any check of the bytes. (Address 0 is not used here: a low address can be committed under Wine.)
  void* reserved = VirtualAlloc(nullptr, kImageBytes, MEM_RESERVE, PAGE_NOACCESS);
  ASSERT_NE(reserved, nullptr) << "VirtualAlloc error=" << GetLastError();
  const auto reserved_base = reinterpret_cast<std::uintptr_t>(reserved);
  EXPECT_FALSE(hook::Install(reserved_base));
  EXPECT_FALSE(hook::Installed());
  EXPECT_EQ(Count("va=0x141366220 reason=unmapped"), 1);
  VirtualFree(reserved, 0, MEM_RELEASE);
}

TEST_F(InputFilterHook, ASecondInstallOfTheSameDetourIsANoOp) {
  EXPECT_TRUE(hook::Install(Base()));
  EXPECT_TRUE(hook::Install(Base()));
  EXPECT_TRUE(hook::Installed());
  EXPECT_EQ(Count("input filter hook installed"), 1);
  EXPECT_EQ(Count("input filter hook not installed"), 0);
}

TEST_F(InputFilterHook, AFilterRunsAfterTheWrapperOnASuccessfulCallAndItsChangeReachesTheCaller) {
  ASSERT_TRUE(hook::Install(Base()));
  ASSERT_NE(Register(&FilterA), kNoFilterId);
  nevr_input::OvrInputState state{};
  const int result = CallWrapper(&state);
  EXPECT_EQ(result, kSuccess);
  EXPECT_EQ(g_wrapperSession, reinterpret_cast<void*>(kSessionMarker));
  EXPECT_EQ(g_wrapperType, kControllerMask);
  EXPECT_EQ(g_wrapperState, &state);
  // The filter saw the wrapper's write, so it ran after the wrapper.
  EXPECT_EQ(g_filterRuns, 1);
  EXPECT_EQ(g_filterSaw, &state);
  EXPECT_EQ(g_filterRawSaw, kRawRightTrigger);
  // The filter's change is in the state the caller holds.
  EXPECT_EQ(state.indexTriggerRaw[1], kFilterWrote);
  EXPECT_EQ(Count("input filter threw"), 0) << "a call where no filter threw reported a throw";
}

TEST_F(InputFilterHook, AThrowingFilterIsLoggedOnceAndTheGameStillGetsItsResult) {
  // The thrower runs first; the filter after it still runs, the caller gets the wrapper's result on both calls, and only
  // the first throw of the process is logged.
  ASSERT_TRUE(hook::Install(Base()));
  ASSERT_NE(Register(&Thrower), kNoFilterId);
  ASSERT_NE(Register(&FilterA), kNoFilterId);
  nevr_input::OvrInputState first{};
  nevr_input::OvrInputState second{};
  int firstResult = kNotCalled;
  int secondResult = kNotCalled;
  EXPECT_NO_THROW(firstResult = CallWrapper(&first));
  EXPECT_NO_THROW(secondResult = CallWrapper(&second));
  EXPECT_EQ(firstResult, kSuccess);
  EXPECT_EQ(secondResult, kSuccess);
  EXPECT_EQ(g_throwerRuns, static_cast<int>(kTwo));
  EXPECT_EQ(g_filterRuns, static_cast<int>(kTwo));
  EXPECT_EQ(first.indexTriggerRaw[1], kFilterWrote);
  EXPECT_EQ(second.indexTriggerRaw[1], kFilterWrote);
  EXPECT_EQ(Count("input filter threw"), 1);
  const std::string text = "[NEVR.PATCH] input filter threw index=0 threw=1 ran=2 consequence=";
  EXPECT_EQ(Count(text), 1);
  const auto* warning = Find(text);
  ASSERT_NE(warning, nullptr);
  EXPECT_EQ(warning->first, EchoVR::LogLevel::Warning);
}

TEST_F(InputFilterHook, ARegisterFromInsideAFilterIsRefusedAndDoesNotWait) {
  ASSERT_TRUE(hook::Install(Base()));
  g_reentry = Reentry::kRegister;
  ASSERT_NE(Register(&FilterReenter), kNoFilterId);
  WorkerCall call{Thunk(), {}, kNotCalled};
  ASSERT_TRUE(CallOnAWorker(call)) << "RegisterFilter inside a filter waited on the lock its own call holds";
  EXPECT_EQ(call.result, kSuccess);
  EXPECT_EQ(g_reentryId, kNoFilterId);
  EXPECT_EQ(hook::FilterCount(), 1u);
  const std::string text = "[NEVR.PATCH] input filter call refused call=RegisterFilter reason=inside_filter consequence=";
  EXPECT_EQ(Count(text), 1);
  const auto* warning = Find(text);
  ASSERT_NE(warning, nullptr);
  EXPECT_EQ(warning->first, EchoVR::LogLevel::Warning);
}

TEST_F(InputFilterHook, AnUnregisterFromInsideAFilterIsRefusedAndDoesNotWait) {
  ASSERT_TRUE(hook::Install(Base()));
  g_reentry = Reentry::kUnregister;
  g_reentryTarget = Register(&FilterA);
  ASSERT_NE(g_reentryTarget, kNoFilterId);
  ASSERT_NE(Register(&FilterReenter), kNoFilterId);
  WorkerCall call{Thunk(), {}, kNotCalled};
  ASSERT_TRUE(CallOnAWorker(call)) << "UnregisterFilter inside a filter waited on the lock its own call holds";
  EXPECT_EQ(call.result, kSuccess);
  EXPECT_FALSE(g_reentryOk);
  EXPECT_EQ(hook::FilterCount(), kTwo);
  EXPECT_EQ(Count("input filter call refused call=UnregisterFilter reason=inside_filter"), 1);
}

TEST_F(InputFilterHook, AnInstallFromInsideAFilterIsRefusedAndDoesNotWait) {
  ASSERT_TRUE(hook::Install(Base()));
  g_reentry = Reentry::kInstall;
  ASSERT_NE(Register(&FilterReenter), kNoFilterId);
  WorkerCall call{Thunk(), {}, kNotCalled};
  ASSERT_TRUE(CallOnAWorker(call)) << "Install inside a filter waited on the lock its own call holds";
  EXPECT_EQ(call.result, kSuccess);
  EXPECT_FALSE(g_reentryOk);
  EXPECT_EQ(Count("input filter call refused call=Install reason=inside_filter"), 1);
}

TEST_F(InputFilterHook, AnUninstallFromInsideAFilterIsRefusedAndDoesNotWait) {
  ASSERT_TRUE(hook::Install(Base()));
  g_reentry = Reentry::kUninstall;
  ASSERT_NE(Register(&FilterReenter), kNoFilterId);
  WorkerCall call{Thunk(), {}, kNotCalled};
  ASSERT_TRUE(CallOnAWorker(call)) << "Uninstall inside a filter waited on the lock its own call holds";
  EXPECT_EQ(call.result, kSuccess);
  EXPECT_FALSE(g_reentryOk);
  EXPECT_TRUE(hook::Installed());
  EXPECT_EQ(Count("input filter call refused call=Uninstall reason=inside_filter"), 1);
}

TEST_F(InputFilterHook, ARegisterAfterAFilteredCallOnTheSameThreadIsNotRefused) {
  // The thread leaves the filters' state when the call returns: the next register on it is an ordinary one.
  ASSERT_TRUE(hook::Install(Base()));
  ASSERT_NE(Register(&FilterA), kNoFilterId);
  nevr_input::OvrInputState state{};
  EXPECT_EQ(CallWrapper(&state), kSuccess);
  EXPECT_NE(Register(&FilterB), kNoFilterId);
  EXPECT_EQ(hook::FilterCount(), kTwo);
  EXPECT_EQ(Count("input filter call refused"), 0);
}

TEST_F(InputFilterHook, AnEmptySlotResultIsPassedThroughUnfiltered) {
  // With the slot empty the wrapper returns 0xfffffc14 and zeroes the state through its memset; the stub memset here leaves the
  // caller's marker in place, so the state the filter would have changed still holds the marker.
  ASSERT_TRUE(hook::Install(Base()));
  ASSERT_NE(Register(&FilterA), kNoFilterId);
  const std::uint64_t empty = 0;
  std::memcpy(Slot(), &empty, kSlotBytes);
  nevr_input::OvrInputState state{};
  state.indexTriggerRaw[1] = kMarkerTrigger;
  const int result = CallWrapper(&state);
  EXPECT_EQ(result, kEmptySlotResult);
  EXPECT_EQ(g_filterRuns, 0) << "a filter ran on a failed call";
  EXPECT_EQ(state.indexTriggerRaw[1], kMarkerTrigger);
}

TEST_F(InputFilterHook, FiltersRunInRegistrationOrderOnOneCall) {
  ASSERT_TRUE(hook::Install(Base()));
  ASSERT_NE(Register(&FilterA), kNoFilterId);
  ASSERT_NE(Register(&FilterB), kNoFilterId);
  nevr_input::OvrInputState state{};
  EXPECT_EQ(CallWrapper(&state), kSuccess);
  EXPECT_EQ(g_order, (std::vector<int>{kFilterAMark, kFilterBMark}));
}

TEST_F(InputFilterHook, AFilterRegisteredBeforeInstallRunsOnTheFirstCall) {
  ASSERT_NE(Register(&FilterA), kNoFilterId);
  ASSERT_TRUE(hook::Install(Base()));
  nevr_input::OvrInputState state{};
  EXPECT_EQ(CallWrapper(&state), kSuccess);
  EXPECT_EQ(g_filterRuns, 1);
}

TEST_F(InputFilterHook, ARefusedRegistrationIsSaidAndAddsNothing) {
  EXPECT_EQ(hook::RegisterFilter(nullptr), kNoFilterId);
  EXPECT_EQ(hook::FilterCount(), 0u);
  EXPECT_EQ(Count("input filter refused reason=null filters=0"), 1);
}

TEST_F(InputFilterHook, AFullListRefusalIsSaidAsFull) {
  for (std::size_t i = 0; i < kMaxInputFilters; ++i) {
    SCOPED_TRACE(i);
    ASSERT_NE(Register(&FilterB), kNoFilterId);
  }
  EXPECT_EQ(hook::RegisterFilter(&FilterB), kNoFilterId);
  EXPECT_EQ(hook::FilterCount(), kMaxInputFilters);
  const std::string text = "input filter refused reason=full filters=" + std::to_string(kMaxInputFilters);
  EXPECT_EQ(Count(text), 1);
  const auto* warning = Find(text);
  ASSERT_NE(warning, nullptr);
  EXPECT_EQ(warning->first, EchoVR::LogLevel::Warning);
}

TEST_F(InputFilterHook, AnUnregisteredFilterSaysItAtDebugAndASecondUnregisterFails) {
  const unsigned first = Register(&FilterA);
  ASSERT_NE(first, kNoFilterId);
  ASSERT_NE(Register(&FilterB), kNoFilterId);
  EXPECT_TRUE(hook::UnregisterFilter(first));
  EXPECT_EQ(hook::FilterCount(), 1u);
  const std::string text = "input filter unregistered id=" + std::to_string(first) + " filters=1";
  EXPECT_EQ(Count(text), 1);
  const auto* line = Find(text);
  ASSERT_NE(line, nullptr);
  EXPECT_EQ(line->first, EchoVR::LogLevel::Debug);
  EXPECT_FALSE(hook::UnregisterFilter(first));
  EXPECT_EQ(Count("input filter unregistered"), 1);
}

TEST_F(InputFilterHook, AFailedRemovalSaysWhyAndANotCreatedHookCountsAsRemoved) {
  // MH_Uninitialize puts the game's bytes back and forgets every hook, so the next MH_RemoveHook fails with
  // MH_ERROR_NOT_INITIALIZED (the removal fails and the detour is still counted), and after MinHook is started again
  // with MH_ERROR_NOT_CREATED (a hook MinHook does not have: counted as removed).
  ASSERT_TRUE(hook::Install(Base()));
  ASSERT_EQ(MH_Uninitialize(), MH_OK);
  EXPECT_FALSE(hook::Uninstall());
  EXPECT_TRUE(hook::Installed());
  const std::string text = "input filter hook removal failed va=0x141366220 status=MH_ERROR_NOT_INITIALIZED";
  EXPECT_EQ(Count(text), 1);
  const auto* warning = Find(text);
  ASSERT_NE(warning, nullptr);
  EXPECT_EQ(warning->first, EchoVR::LogLevel::Warning);
  ASSERT_TRUE(nevr_hooking::Initialize());
  EXPECT_TRUE(hook::Uninstall());
  EXPECT_FALSE(hook::Installed());
  EXPECT_EQ(Count("input filter hook removed"), 1);
}

TEST_F(InputFilterHook, ARegisteredFilterSaysItsIdAndTheCountAtDebug) {
  // The ids keep counting across tests in this process, so the case reads the id it was given.
  const unsigned id = Register(&FilterA);
  ASSERT_NE(id, kNoFilterId);
  const std::string line_text = "input filter registered id=" + std::to_string(id) + " filters=1";
  EXPECT_EQ(Count(line_text), 1);
  const auto* line = Find(line_text);
  ASSERT_NE(line, nullptr);
  EXPECT_EQ(line->first, EchoVR::LogLevel::Debug);
}

TEST_F(InputFilterHook, AUninstallPutsTheGameBytesBackAndAnEmptyUninstallIsFine) {
  ASSERT_TRUE(hook::Install(Base()));
  EXPECT_NE(std::memcmp(Thunk(), kThunk.data(), kThunk.size()), 0) << "the detour did not write the wrapper";
  EXPECT_TRUE(hook::Uninstall());
  EXPECT_FALSE(hook::Installed());
  EXPECT_EQ(std::memcmp(Thunk(), kThunk.data(), kThunk.size()), 0) << "the game's bytes were not restored";
  EXPECT_TRUE(hook::Uninstall());
  EXPECT_EQ(Count("input filter hook removed"), 1);
}
