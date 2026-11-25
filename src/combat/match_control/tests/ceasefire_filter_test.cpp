// NEVR-NATIVE-UNIT-EXCLUDED: needs the PC binding of DispatchComponentEvent (ceasefire_filter.cpp, <windows.h>, MinHook and the runtime hook manager) on a fake image, so the host compile stops at the missing winsock2.h
// ceasefire_filter_test.cpp: the PAUSE cease-fire filter's binding (src/combat/match_control/ceasefire_filter.cpp), installed through the
// runtime's hook manager (PatchDetour, the write gate, HookGuard) under MinHook into a fake game image, the model
// src/combat/equipment/tests/equip_init_test.cpp: DispatchComponentEvent sits at its real RVA with its real 8 prologue bytes, followed
// by code that undoes the prologue and jumps to a C++ stand-in that records the call.
//
// NOT shown here: that echovr.exe has these bytes on a live process, and the call frequency of the function (ceasefire_filter_targets.h,
// ceasefire_filter.h "HOT OR NOT"). The binding is installed by nothing in the runtime (ceasefire_filter.h, INERT).

#include <gtest/gtest.h>

#include <winsock2.h>
#include <windows.h>

#include <MinHook.h>

#include <array>
#include <cinttypes>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "combat/match_control/ceasefire_filter.h"
#include "combat/match_control/ceasefire_filter_rules.h"
#include "combat/match_control/ceasefire_filter_targets.h"
#include "core/hooking.h"
#include "core/logging.h"
#include "runtime/combat/rules_state.h"
#include "runtime/hook/hook_guard.h"

namespace {

namespace cf = nevr_combat::match_control::ceasefire_filter;
using nevr_combat::match_control::PauseState;

constexpr std::size_t kImageTailBytes = 0x1000;
constexpr std::size_t kImageBytes = cf::kDispatchRva + kImageTailBytes;

// The prologue's undo: ADD RSP,0x58 (the MOV only read). Then `movabs rax, imm64; jmp rax` to the stand-in.
constexpr auto kUndo = std::to_array<std::uint8_t>({0x48, 0x83, 0xC4, 0x58});
constexpr auto kMovabsRax = std::to_array<std::uint8_t>({0x48, 0xB8});
constexpr auto kJmpRax = std::to_array<std::uint8_t>({0xFF, 0xE0});
constexpr std::size_t kPointerBytes = 8;
constexpr std::size_t kBitsPerByte = 8;
constexpr std::uintptr_t kByteMask = 0xFF;
constexpr std::size_t kAddressTextBytes = 32;  // "0x" and 16 hex digits fit

// The game space the fake receives: the prologue reads [RCX+0x58], so it is a real object that holds that qword.
constexpr std::size_t kSpaceBytes = 0x80;

// Distinct values for each argument, so a swapped argument fails a case.
constexpr std::uint64_t kOtherEvent = 0xa4c9beeed373373eULL;  // delegate_OnDeath (drone_kill_targets.h)
constexpr std::uint64_t kLinkArg = 0x3000000000000C0;
constexpr std::uint64_t kParamArg = 0x4000000000000D0;
constexpr std::uint32_t kFlagsArg = 0x5A;
constexpr std::size_t kChangedByte = 7;
constexpr std::uint8_t kChangedValue = 0x59;  // the byte was 0x58 (the displacement of MOV RAX,[RCX+0x58]; the stub still runs)
constexpr std::size_t kOneCall = 1;
constexpr std::size_t kNoCall = 0;
constexpr int kOneLine = 1;
constexpr int kSurvived = 7;   // the exit test's child: the install returned false without a fault
constexpr int kInstalled = 9;  // the exit test's child: the install wrongly succeeded
constexpr std::uint64_t kTwoDrops = 2;

using DispatchFn = void (*)(std::uint64_t, std::uint64_t, std::uint64_t, std::uint64_t, std::uint32_t);

// The stand-in's record of the call it got, in its own variables.
struct GameCall {
  std::uint64_t space = 0;
  std::uint64_t event = 0;
  std::uint64_t link = 0;
  std::uint64_t param = 0;
  std::uint32_t flags = 0;
};
GameCall g_game{};
std::size_t g_gameCalls = 0;

void FakeDispatch(std::uint64_t space, std::uint64_t event, std::uint64_t link, std::uint64_t param, std::uint32_t flags) {
  g_game = GameCall{space, event, link, param, flags};
  ++g_gameCalls;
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

std::string HexAddress(const void* p) {
  char buffer[kAddressTextBytes];
  std::snprintf(buffer, sizeof buffer, "0x%" PRIxPTR, reinterpret_cast<std::uintptr_t>(p));
  return buffer;
}

// Fills `at` with the prologue, its undo, and the jump to FakeDispatch.
void WriteStub(std::uint8_t* at) {
  std::vector<std::uint8_t> stub(cf::kPrologue.begin(), cf::kPrologue.end());
  stub.insert(stub.end(), kUndo.begin(), kUndo.end());
  stub.insert(stub.end(), kMovabsRax.begin(), kMovabsRax.end());
  const auto fake = reinterpret_cast<std::uintptr_t>(&FakeDispatch);
  for (std::size_t i = 0; i < kPointerBytes; ++i) stub.push_back(static_cast<std::uint8_t>((fake >> (kBitsPerByte * i)) & kByteMask));
  stub.insert(stub.end(), kJmpRax.begin(), kJmpRax.end());
  std::memcpy(at, stub.data(), stub.size());
}

class CeasefireFilterBinding : public ::testing::Test {
 protected:
  void SetUp() override {
    ASSERT_TRUE(Hooking::Initialize());
    nevr_hook_guard::ResetForTest();
    g_logged.clear();
    g_game = GameCall{};
    g_gameCalls = 0;
    space_.fill(0);
    mailbox_.fill(0);
    SetBootLogSink(&CaptureLog);
    image_ = static_cast<std::uint8_t*>(VirtualAlloc(nullptr, kImageBytes, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
    ASSERT_NE(image_, nullptr) << "VirtualAlloc error=" << GetLastError();
    WriteStub(Target());
  }

  void TearDown() override {
    cf::Remove();
    if (image_ != nullptr) {
      MH_RemoveHook(Target());
      VirtualFree(image_, 0, MEM_RELEASE);
    }
    image_ = nullptr;
    nevr_hook_guard::ResetForTest();
    SetBootLogSink(nullptr);
  }

  std::uintptr_t Base() const { return reinterpret_cast<std::uintptr_t>(image_); }
  std::uint8_t* Target() const { return image_ + cf::kDispatchRva; }
  std::uint64_t Space() { return reinterpret_cast<std::uintptr_t>(space_.data()); }
  volatile std::uint8_t* Mailbox() { return mailbox_.data(); }
  void SetPause(PauseState state) { mailbox_[nevr_combat::rules::kPausedShown] = static_cast<std::uint8_t>(state); }

  // One call of DispatchComponentEvent the way the game's callers make it: through the function's address.
  void Call(std::uint64_t event) { reinterpret_cast<DispatchFn>(Target())(Space(), event, kLinkArg, kParamArg, kFlagsArg); }

  void ExpectReached(std::uint64_t event) {
    EXPECT_EQ(g_gameCalls, kOneCall) << "the game's function ran";
    EXPECT_EQ(g_game.space, Space());
    EXPECT_EQ(g_game.event, event);
    EXPECT_EQ(g_game.link, kLinkArg);
    EXPECT_EQ(g_game.param, kParamArg);
    EXPECT_EQ(g_game.flags, kFlagsArg);
  }

  std::uint8_t* image_ = nullptr;
  alignas(std::uint64_t) std::array<std::uint8_t, kSpaceBytes> space_{};
  std::array<std::uint8_t, nevr_combat::rules::kMailboxSize> mailbox_{};
};

// Match: the hook installs, logs the applied line, and a call through the image reaches the game's function with its arguments.
TEST_F(CeasefireFilterBinding, AnInstalledHookCallsThroughWithEveryArgument) {
  ASSERT_TRUE(cf::Install(Base(), Mailbox()));
  EXPECT_TRUE(cf::Installed());
  const auto* applied = Find("hook applied");
  ASSERT_NE(applied, nullptr);
  EXPECT_EQ(applied->first, EchoVR::LogLevel::Info);
  EXPECT_EQ(applied->second, "[NEVR.COMBAT] hook applied module=ceasefire_filter name=DispatchComponentEvent va=" +
                                 HexAddress(Target()) + " rva=0x510060");
  EXPECT_NE(std::memcmp(Target(), cf::kPrologue.data(), cf::kPrologueSize), 0) << "the detour's jump is in place";
  Call(kOtherEvent);
  ExpectReached(kOtherEvent);
  EXPECT_EQ(cf::DropCount(), 0u);
}

// While PAUSE is shown every other event still reaches the game, untouched.
TEST_F(CeasefireFilterBinding, AnotherEventPassesWhilePaused) {
  ASSERT_TRUE(cf::Install(Base(), Mailbox()));
  SetPause(PauseState::kOn);
  Call(kOtherEvent);
  ExpectReached(kOtherEvent);
  EXPECT_EQ(cf::DropCount(), 0u);
  EXPECT_EQ(Count("component event dropped"), 0);
}

// Each of the three events is held back in each shown state: the game's function is not called, the drop is counted and one Debug line
// names it.
TEST_F(CeasefireFilterBinding, TheThreeEventsAreDroppedWhilePaused) {
  ASSERT_TRUE(cf::Install(Base(), Mailbox()));
  const std::array<std::pair<std::uint64_t, const char*>, 3> events = {{
      {cf::kEventCeaseFireOff, "nevt_to_server_disable_combat_cease_fire"},
      {cf::kEventLocalCeaseFireOff, "evt_disable_combat_local_cease_fire"},
      {cf::kEventLocalCeaseFireToggle, "evt_toggle_combat_local_cease_fire"},
  }};
  std::uint64_t expectedDrops = 0;
  for (const PauseState state : {PauseState::kOn, PauseState::kResuming}) {
    SetPause(state);
    for (const auto& [event, name] : events) {
      SCOPED_TRACE(name);
      g_logged.clear();
      Call(event);
      ++expectedDrops;
      EXPECT_EQ(g_gameCalls, kNoCall);
      EXPECT_EQ(cf::DropCount(), expectedDrops);
      const auto* line = Find("component event dropped");
      ASSERT_NE(line, nullptr);
      EXPECT_EQ(line->first, EchoVR::LogLevel::Debug);
      EXPECT_EQ(line->second, std::string("[NEVR.COMBAT] component event dropped module=ceasefire_filter event=") + name +
                                  " pause=" + std::to_string(static_cast<unsigned>(state)) +
                                  " consequence=\"the pause's cease fire stays on\"");
    }
  }
}

// With PAUSE off the three events reach the game.
TEST_F(CeasefireFilterBinding, TheThreeEventsPassWhilePauseIsOff) {
  ASSERT_TRUE(cf::Install(Base(), Mailbox()));
  for (const std::uint64_t event : {cf::kEventCeaseFireOff, cf::kEventLocalCeaseFireOff, cf::kEventLocalCeaseFireToggle}) {
    g_gameCalls = 0;
    Call(event);
    ExpectReached(event);
  }
  EXPECT_EQ(cf::DropCount(), 0u);
}

// The pause's own raise reaches the game while PAUSE is shown, and only for the life of the scope.
TEST_F(CeasefireFilterBinding, TheOwnRaiseReachesTheGameForTheLifeOfItsScope) {
  ASSERT_TRUE(cf::Install(Base(), Mailbox()));
  SetPause(PauseState::kResuming);
  {
    const cf::OwnRaise raise;
    Call(cf::kEventCeaseFireOff);
    ExpectReached(cf::kEventCeaseFireOff);
  }
  g_gameCalls = 0;
  Call(cf::kEventCeaseFireOff);
  EXPECT_EQ(g_gameCalls, kNoCall) << "the scope ended";
  EXPECT_EQ(cf::DropCount(), 1u);
}

// A null mailbox reads as PAUSE off: nothing is dropped.
TEST_F(CeasefireFilterBinding, ANullMailboxDropsNothing) {
  ASSERT_TRUE(cf::Install(Base(), nullptr));
  Call(cf::kEventCeaseFireOff);
  ExpectReached(cf::kEventCeaseFireOff);
}

// A second install while the detour is in place changes nothing: one applied line, still installed, one filter.
TEST_F(CeasefireFilterBinding, ASecondInstallChangesNothing) {
  ASSERT_TRUE(cf::Install(Base(), Mailbox()));
  EXPECT_TRUE(cf::Install(Base(), Mailbox()));
  EXPECT_EQ(Count("hook applied"), kOneLine);
  EXPECT_EQ(Count("hook refused"), 0);
  SetPause(PauseState::kOn);
  Call(cf::kEventCeaseFireOff);
  EXPECT_EQ(cf::DropCount(), 1u) << "one detour, one drop";
}

// Mismatch: one prologue byte changed. Nothing is installed, the image is unchanged, and the Warning carries the exact hex.
TEST_F(CeasefireFilterBinding, AChangedPrologueInstallsNothingAndSaysWhy) {
  Target()[kChangedByte] = kChangedValue;
  std::array<std::uint8_t, cf::kPrologueSize> before{};
  std::memcpy(before.data(), Target(), cf::kPrologueSize);
  EXPECT_FALSE(cf::Install(Base(), Mailbox()));
  EXPECT_FALSE(cf::Installed());
  const auto* line = Find("hook refused");
  ASSERT_NE(line, nullptr);
  EXPECT_EQ(line->first, EchoVR::LogLevel::Warning);
  EXPECT_EQ(line->second,
            "[NEVR.COMBAT] hook refused module=ceasefire_filter name=DispatchComponentEvent va=" + HexAddress(Target()) +
                " rva=0x510060 expected=4883ec58488b4158 actual=4883ec58488b4159 first_difference=7 reason=prologue_mismatch "
                "consequence=\"nothing stops a component event from lifting the cease fire during PAUSE\"");
  EXPECT_EQ(std::memcmp(Target(), before.data(), cf::kPrologueSize), 0) << "nothing was written";
  EXPECT_EQ(Count("hook applied"), 0);
  SetPause(PauseState::kOn);
  Call(cf::kEventCeaseFireOff);
  EXPECT_EQ(g_gameCalls, kOneCall) << "no detour ran, so nothing was held back";
}

// Overlap: the runtime already hooked these bytes (VeilNet's detour, today). The write gate refuses, nothing is written.
TEST_F(CeasefireFilterBinding, ARangeTheRuntimeAlreadyOwnsInstallsNothing) {
  nevr_hook_guard::Record(Target(), "VeilNetDispatchComponentEvent");
  EXPECT_FALSE(cf::Install(Base(), Mailbox()));
  EXPECT_FALSE(cf::Installed());
  EXPECT_EQ(Count("overlap refused what=DispatchComponentEvent "), kOneLine);
  const auto* line = Find("hook refused");
  ASSERT_NE(line, nullptr);
  EXPECT_EQ(line->first, EchoVR::LogLevel::Warning);
  EXPECT_EQ(line->second, "[NEVR.COMBAT] hook refused module=ceasefire_filter name=DispatchComponentEvent va=" +
                              HexAddress(Target()) +
                              " rva=0x510060 reason=overlap consequence=\"nothing stops a component event from lifting the cease "
                              "fire during PAUSE\"");
  EXPECT_EQ(std::memcmp(Target(), cf::kPrologue.data(), cf::kPrologueSize), 0) << "nothing was written";
}

// The hook manager refuses a target that is not executable: nothing is installed and the stage is named.
TEST_F(CeasefireFilterBinding, ADetourTheManagerRefusesInstallsNothing) {
  DWORD old = 0;
  ASSERT_TRUE(VirtualProtect(image_, kImageBytes, PAGE_READWRITE, &old));
  EXPECT_FALSE(cf::Install(Base(), Mailbox()));
  EXPECT_FALSE(cf::Installed());
  const auto* line = Find("hook refused");
  ASSERT_NE(line, nullptr);
  EXPECT_EQ(line->first, EchoVR::LogLevel::Warning);
  EXPECT_EQ(line->second, "[NEVR.COMBAT] hook refused module=ceasefire_filter name=DispatchComponentEvent va=" +
                              HexAddress(Target()) +
                              " rva=0x510060 reason=detour_failed status=MH_ERROR_NOT_EXECUTABLE consequence=\"nothing stops a "
                              "component event from lifting the cease fire during PAUSE\"");
  EXPECT_EQ(std::memcmp(Target(), cf::kPrologue.data(), cf::kPrologueSize), 0) << "nothing was written";
  nevr_hook_guard::Overlap hit{};
  EXPECT_FALSE(nevr_hook_guard::FindOverlap(Target(), cf::kPrologueSize, &hit)) << "HookGuard recorded no detour";
  ASSERT_TRUE(VirtualProtect(image_, kImageBytes, old, &old));
}

// An address the process has not committed is not read: nothing is installed and the line says why.
TEST_F(CeasefireFilterBinding, AnUncommittedAddressIsNotReadAndInstallsNothing) {
  auto* reserved = static_cast<std::uint8_t*>(VirtualAlloc(nullptr, kImageBytes, MEM_RESERVE, PAGE_NOACCESS));
  ASSERT_NE(reserved, nullptr) << "VirtualAlloc error=" << GetLastError();
  EXPECT_FALSE(cf::Install(reinterpret_cast<std::uintptr_t>(reserved), Mailbox()));
  EXPECT_FALSE(cf::Installed());
  const auto* line = Find("hook refused");
  ASSERT_NE(line, nullptr);
  EXPECT_EQ(line->first, EchoVR::LogLevel::Warning);
  EXPECT_EQ(line->second, "[NEVR.COMBAT] hook refused module=ceasefire_filter name=DispatchComponentEvent va=" +
                              HexAddress(reserved + cf::kDispatchRva) +
                              " rva=0x510060 reason=unresolved consequence=\"nothing stops a component event from lifting the "
                              "cease fire during PAUSE\"");
  VirtualFree(reserved, 0, MEM_RELEASE);
}

// The same install in a child process, so a binding that reads the uncommitted address fails this named case instead of ending the test
// program: the child exits with kSurvived only when the install returned without a fault.
TEST(CeasefireFilterBindingDeathTest, AnUncommittedAddressDoesNotFault) {
  GTEST_FLAG_SET(death_test_style, "threadsafe");
  EXPECT_EXIT(
      {
        Hooking::Initialize();
        auto* reserved = static_cast<std::uint8_t*>(VirtualAlloc(nullptr, kImageBytes, MEM_RESERVE, PAGE_NOACCESS));
        const bool installed = reserved != nullptr && cf::Install(reinterpret_cast<std::uintptr_t>(reserved), nullptr);
        std::exit(installed ? kInstalled : kSurvived);
      },
      ::testing::ExitedWithCode(kSurvived), "");
}

// Removal puts the game's bytes back, forgets the HookGuard record, logs the status and the drop summary, and calls reach the game.
TEST_F(CeasefireFilterBinding, RemovingPutsTheGameBytesBackAndSumsTheDrops) {
  ASSERT_TRUE(cf::Install(Base(), Mailbox()));
  SetPause(PauseState::kOn);
  Call(cf::kEventCeaseFireOff);
  Call(cf::kEventLocalCeaseFireToggle);
  ASSERT_EQ(cf::DropCount(), kTwoDrops);
  ASSERT_TRUE(cf::Remove());
  EXPECT_FALSE(cf::Installed());
  // Fatal: with the detour still in place a call below would recurse through a detour whose original is the hooked address.
  ASSERT_EQ(std::memcmp(Target(), cf::kPrologue.data(), cf::kPrologueSize), 0) << "the game's bytes are back";
  const auto* removed = Find("hook removed");
  ASSERT_NE(removed, nullptr);
  EXPECT_EQ(removed->first, EchoVR::LogLevel::Info);
  EXPECT_EQ(removed->second, "[NEVR.COMBAT] hook removed module=ceasefire_filter name=DispatchComponentEvent va=" +
                                 HexAddress(Target()) + " rva=0x510060 status=MH_OK");
  const auto* summary = Find("component event drops summary");
  ASSERT_NE(summary, nullptr);
  EXPECT_EQ(summary->first, EchoVR::LogLevel::Info);
  EXPECT_EQ(summary->second,
            "[NEVR.COMBAT] component event drops summary module=ceasefire_filter dropped=2 "
            "consequence=\"each was a cease-fire-off event held back while PAUSE was shown\"");
  nevr_hook_guard::Overlap hit{};
  EXPECT_FALSE(nevr_hook_guard::FindOverlap(Target(), cf::kPrologueSize, &hit)) << "HookGuard forgot the address";
  Call(cf::kEventCeaseFireOff);
  EXPECT_EQ(g_gameCalls, kOneCall) << "the game's function runs, nothing is held back";
}

// The summary a caller asks for is one Info line with the count so far.
TEST_F(CeasefireFilterBinding, TheSummaryIsOneInfoLineWithTheCount) {
  ASSERT_TRUE(cf::Install(Base(), Mailbox()));
  SetPause(PauseState::kOn);
  Call(cf::kEventLocalCeaseFireOff);
  g_logged.clear();
  cf::LogSummary();
  ASSERT_EQ(Count("component event drops summary"), kOneLine);
  const auto* summary = Find("component event drops summary");
  ASSERT_NE(summary, nullptr);
  EXPECT_EQ(summary->first, EchoVR::LogLevel::Info);
  EXPECT_NE(summary->second.find("dropped=1 "), std::string::npos);
}

}  // namespace
