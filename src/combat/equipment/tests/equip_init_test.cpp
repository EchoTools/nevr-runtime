// NEVR-NATIVE-UNIT-EXCLUDED: needs the PC binding of EquipInit (equip_init.cpp, <windows.h>, MinHook and the runtime's hook manager) on a fake image, so the host compile stops at the missing windows.h
// equip_init_test.cpp: the EquipInit observer's binding (src/combat/equipment/equip_init.cpp), installed through the runtime's
// hook manager (PatchDetour, the write gate, HookGuard) under MinHook into a fake game image, the model
// src/runtime/tests/test_combat_bullet_spawn.cpp: EquipInit sits at its real RVA with its real 24 prologue bytes, followed by
// code that undoes the prologue and jumps to a C++ stand-in that records the call and writes the local player's index into the
// component, as the game's function does.
//
// NOT shown here: that echovr.exe has these bytes on a live process, and the call frequency (equip_init_targets.h). The
// binding is installed by nothing in the runtime (equip_init.h, INERT).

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

#include "combat/equipment/equip_init.h"
#include "combat/equipment/equip_init_rules.h"
#include "combat/equipment/equip_init_targets.h"
#include "core/hooking.h"
#include "core/logging.h"
#include "runtime/hook/hook_guard.h"

namespace {

namespace ei = nevr_combat_equipment::equip_init;
using nevr_combat_equipment::kEquipInitLocalIndexOffset;
using nevr_combat_equipment::kEquipInitPrologue;
using nevr_combat_equipment::kEquipInitPrologueSize;
using nevr_combat_equipment::kEquipInitRva;
using nevr_combat_equipment::kNoPlayerIndex;

constexpr std::size_t kImageTailBytes = 0x1000;
constexpr std::size_t kImageBytes = kEquipInitRva + kImageTailBytes;

// The prologue's undo: ADD RSP,0x58; POP R15,R14,R13,R12,RDI,RSI,RBX,RBP (RCX was only stored, RBP is popped back). Then
// `movabs rax, imm64; jmp rax` to the stand-in, with the stack arguments where the caller put them.
constexpr auto kUndo = std::to_array<std::uint8_t>({0x48, 0x83, 0xC4, 0x58, 0x41, 0x5F, 0x41, 0x5E,
                                                0x41, 0x5D, 0x41, 0x5C, 0x5F, 0x5E, 0x5B, 0x5D});
constexpr auto kMovabsRax = std::to_array<std::uint8_t>({0x48, 0xB8});
constexpr auto kJmpRax = std::to_array<std::uint8_t>({0xFF, 0xE0});
constexpr std::size_t kPointerBytes = 8;
constexpr std::size_t kBitsPerByte = 8;
constexpr std::uintptr_t kByteMask = 0xFF;
constexpr std::size_t kAddressTextBytes = 32;  // "0x" and 16 hex digits fit

// The component the fake receives: big enough to hold the index field.
constexpr std::size_t kComponentBytes = kEquipInitLocalIndexOffset + 0x10;

// Distinct values for each argument, the game's result, and the indices.
constexpr std::uint64_t kEntryArg = 0x2000000000000B0;
constexpr std::uint64_t kDataArg = 0x3000000000000C0;
constexpr std::uint64_t kRefValue = 0x5000000000000E0;
constexpr std::uint32_t kLocalIndex = 0x2A;
constexpr std::uint32_t kOtherIndex = 0x2B;
constexpr std::uint64_t kGameResult = 0x4000000000000D0;
constexpr std::size_t kChangedByte = 3;
constexpr std::uint8_t kChangedValue = 0x25;  // the byte was 0x24 (MOV [RSP+8],RCX's SIB)
constexpr std::size_t kOneCall = 1;
constexpr std::size_t kNoCall = 0;
constexpr int kOneLine = 1;
constexpr int kSurvived = 7;   // the exit test's child: the install returned false without a fault
constexpr int kInstalled = 9;  // the exit test's child: the install wrongly succeeded

using EquipInitFn = std::uint64_t (*)(std::uint64_t, std::uint64_t, std::uint64_t, std::uint64_t*, std::uint32_t);

// The stand-in's record of the call it got, in its own variables.
struct GameCall {
  std::uint64_t cs = 0;
  std::uint64_t entry = 0;
  std::uint64_t data = 0;
  std::uint64_t* ref = nullptr;
  std::uint32_t index = 0;
};
std::vector<std::string> g_order;
GameCall g_game{};
std::size_t g_gameCalls = 0;
bool g_writeIndex = false;            // the game writes the call's index at cs+0x130 (the record is this machine's player)
std::uint32_t g_indexToWrite = 0;

std::uint64_t FakeEquipInit(std::uint64_t cs, std::uint64_t entry, std::uint64_t data, std::uint64_t* ref,
                            std::uint32_t index) {
  g_order.push_back("game");
  g_game = GameCall{cs, entry, data, ref, index};
  ++g_gameCalls;
  if (g_writeIndex && cs != 0) {
    *reinterpret_cast<std::uint32_t*>(cs + kEquipInitLocalIndexOffset) = g_indexToWrite;
  }
  return kGameResult;
}

std::vector<ei::Fact> g_facts;
void Sink(const ei::Fact& fact) noexcept {
  g_order.push_back("fact");
  g_facts.push_back(fact);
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

// Fills `at` with the prologue, its undo, and the jump to FakeEquipInit.
void WriteStub(std::uint8_t* at) {
  std::vector<std::uint8_t> stub(kEquipInitPrologue.begin(), kEquipInitPrologue.end());
  stub.insert(stub.end(), kUndo.begin(), kUndo.end());
  stub.insert(stub.end(), kMovabsRax.begin(), kMovabsRax.end());
  const auto fake = reinterpret_cast<std::uintptr_t>(&FakeEquipInit);
  for (std::size_t i = 0; i < kPointerBytes; ++i) stub.push_back(static_cast<std::uint8_t>((fake >> (kBitsPerByte * i)) & kByteMask));
  stub.insert(stub.end(), kJmpRax.begin(), kJmpRax.end());
  std::memcpy(at, stub.data(), stub.size());
}

class EquipInitBinding : public ::testing::Test {
 protected:
  void SetUp() override {
    ASSERT_TRUE(Hooking::Initialize());
    nevr_hook_guard::ResetForTest();
    g_order.clear();
    g_logged.clear();
    g_facts.clear();
    g_game = GameCall{};
    g_gameCalls = 0;
    g_writeIndex = false;
    g_indexToWrite = 0;
    component_.fill(0);
    SetIndex(kNoPlayerIndex);
    SetBootLogSink(&CaptureLog);
    image_ = static_cast<std::uint8_t*>(VirtualAlloc(nullptr, kImageBytes, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
    ASSERT_NE(image_, nullptr) << "VirtualAlloc error=" << GetLastError();
    WriteStub(Target());
  }

  void TearDown() override {
    ei::Remove();
    if (image_ != nullptr) {
      MH_RemoveHook(Target());
      VirtualFree(image_, 0, MEM_RELEASE);
    }
    image_ = nullptr;
    nevr_hook_guard::ResetForTest();
    SetBootLogSink(nullptr);
  }

  std::uintptr_t Base() const { return reinterpret_cast<std::uintptr_t>(image_); }
  std::uint8_t* Target() const { return image_ + kEquipInitRva; }
  std::uint64_t Cs() { return reinterpret_cast<std::uintptr_t>(component_.data()); }
  void SetIndex(std::uint32_t index) { std::memcpy(component_.data() + kEquipInitLocalIndexOffset, &index, sizeof index); }

  // One call of EquipInit the way the game's dispatcher makes it: through the function's address.
  std::uint64_t Call(std::uint64_t cs, std::uint32_t index) {
    return reinterpret_cast<EquipInitFn>(Target())(cs, kEntryArg, kDataArg, &ref_, index);
  }

  std::uint8_t* image_ = nullptr;
  alignas(std::uint64_t) std::array<std::uint8_t, kComponentBytes> component_{};
  std::uint64_t ref_ = kRefValue;
};

// Match: the hook installs, logs the applied line, a call through the image reaches the detour, the detour calls the game's
// function with the call's arguments, reads the index the game wrote, and hands the fact with the game's result.
TEST_F(EquipInitBinding, AnInstalledHookCallsThroughAndHandsTheFact) {
  ASSERT_TRUE(ei::Install(Base(), &Sink));
  EXPECT_TRUE(ei::Installed());
  const auto* applied = Find("hook applied");
  ASSERT_NE(applied, nullptr);
  EXPECT_EQ(applied->first, EchoVR::LogLevel::Info);
  EXPECT_EQ(applied->second,
            "[NEVR.COMBAT] hook applied module=equip_init name=EquipInit va=" + HexAddress(Target()) + " rva=0xcf5e60");
  EXPECT_NE(std::memcmp(Target(), kEquipInitPrologue.data(), kEquipInitPrologueSize), 0) << "the detour's jump is in place";

  g_writeIndex = true;
  g_indexToWrite = kLocalIndex;
  EXPECT_EQ(Call(Cs(), kLocalIndex), kGameResult);
  EXPECT_EQ(g_gameCalls, kOneCall);
  EXPECT_EQ(g_game.cs, Cs());
  EXPECT_EQ(g_game.entry, kEntryArg);
  EXPECT_EQ(g_game.data, kDataArg);
  EXPECT_EQ(g_game.ref, &ref_);
  EXPECT_EQ(g_game.index, kLocalIndex);
  EXPECT_EQ(g_order, (std::vector<std::string>{"game", "fact"}));
  ASSERT_EQ(g_facts.size(), kOneCall);
  EXPECT_EQ(g_facts[0].cs, Cs());
  EXPECT_EQ(g_facts[0].index, kLocalIndex);
  EXPECT_EQ(g_facts[0].result, kGameResult);
  EXPECT_TRUE(g_facts[0].localPlayer) << "the index is read after the game wrote it";
}

// A record the game fills for another player is not this machine's.
TEST_F(EquipInitBinding, AnotherPlayersRecordIsNotTheLocalPlayer) {
  ASSERT_TRUE(ei::Install(Base(), &Sink));
  g_writeIndex = true;
  g_indexToWrite = kLocalIndex;
  Call(Cs(), kOtherIndex);
  ASSERT_EQ(g_facts.size(), kOneCall);
  EXPECT_EQ(g_facts[0].index, kOtherIndex);
  EXPECT_FALSE(g_facts[0].localPlayer);
}

// A null component goes to the game unread and its fact says no local player.
TEST_F(EquipInitBinding, ANullComponentIsCalledThroughAndNotRead) {
  ASSERT_TRUE(ei::Install(Base(), &Sink));
  EXPECT_EQ(Call(0, kLocalIndex), kGameResult);
  EXPECT_EQ(g_gameCalls, kOneCall);
  ASSERT_EQ(g_facts.size(), kOneCall);
  EXPECT_EQ(g_facts[0].cs, 0u);
  EXPECT_FALSE(g_facts[0].localPlayer);
}

// Rule off: with no sink the detour only calls through, and its result is the game's.
TEST_F(EquipInitBinding, WithNoSinkTheDetourOnlyCallsThrough) {
  ASSERT_TRUE(ei::Install(Base(), nullptr));
  EXPECT_EQ(Call(Cs(), kLocalIndex), kGameResult);
  EXPECT_EQ(g_gameCalls, kOneCall);
  EXPECT_TRUE(g_facts.empty());
}

// A second install while the detour is in place changes nothing: one applied line, still installed.
TEST_F(EquipInitBinding, ASecondInstallChangesNothing) {
  ASSERT_TRUE(ei::Install(Base(), &Sink));
  EXPECT_TRUE(ei::Install(Base(), &Sink));
  EXPECT_EQ(Count("hook applied"), kOneLine);
  EXPECT_EQ(Count("hook refused"), 0);
  Call(Cs(), kLocalIndex);
  EXPECT_EQ(g_facts.size(), kOneCall) << "one detour, one fact";
}

// Mismatch: one prologue byte changed. Nothing is installed, the image is unchanged, and the Warning carries the exact hex.
TEST_F(EquipInitBinding, AChangedPrologueInstallsNothingAndSaysWhy) {
  Target()[kChangedByte] = kChangedValue;
  std::array<std::uint8_t, kEquipInitPrologueSize> before{};
  std::memcpy(before.data(), Target(), kEquipInitPrologueSize);
  EXPECT_FALSE(ei::Install(Base(), &Sink));
  EXPECT_FALSE(ei::Installed());
  const auto* line = Find("hook refused");
  ASSERT_NE(line, nullptr);
  EXPECT_EQ(line->first, EchoVR::LogLevel::Warning);
  EXPECT_EQ(line->second, "[NEVR.COMBAT] hook refused module=equip_init name=EquipInit va=" + HexAddress(Target()) +
                              " rva=0xcf5e60 expected=48894c2408555356574154415541564157488bec4883ec58"
                              " actual=48894c2508555356574154415541564157488bec4883ec58 first_difference=3"
                              " reason=prologue_mismatch consequence=\"combat does not see equipment init on this run\"");
  EXPECT_EQ(std::memcmp(Target(), before.data(), kEquipInitPrologueSize), 0) << "nothing was written";
  EXPECT_EQ(Count("hook applied"), 0);
  Call(Cs(), kLocalIndex);
  EXPECT_EQ(g_gameCalls, kOneCall);
  EXPECT_TRUE(g_facts.empty()) << "no detour ran";
}

// Overlap: the runtime already hooked these bytes (VeilNet's detour, today). The write gate refuses, nothing is written.
TEST_F(EquipInitBinding, ARangeTheRuntimeAlreadyOwnsInstallsNothing) {
  nevr_hook_guard::Record(Target(), "VeilNetEquipInit");
  EXPECT_FALSE(ei::Install(Base(), &Sink));
  EXPECT_FALSE(ei::Installed());
  EXPECT_EQ(Count("overlap refused what=EquipInit "), kOneLine);
  const auto* line = Find("hook refused");
  ASSERT_NE(line, nullptr);
  EXPECT_EQ(line->first, EchoVR::LogLevel::Warning);
  EXPECT_EQ(line->second, "[NEVR.COMBAT] hook refused module=equip_init name=EquipInit va=" + HexAddress(Target()) +
                              " rva=0xcf5e60 reason=overlap consequence=\"combat does not see equipment init on this run\"");
  EXPECT_EQ(std::memcmp(Target(), kEquipInitPrologue.data(), kEquipInitPrologueSize), 0) << "nothing was written";
}

// The hook manager refuses a target that is not executable: nothing is installed and the stage is named.
TEST_F(EquipInitBinding, ADetourTheManagerRefusesInstallsNothing) {
  DWORD old = 0;
  ASSERT_TRUE(VirtualProtect(image_, kImageBytes, PAGE_READWRITE, &old));
  EXPECT_FALSE(ei::Install(Base(), &Sink));
  EXPECT_FALSE(ei::Installed());
  const auto* line = Find("hook refused");
  ASSERT_NE(line, nullptr);
  EXPECT_EQ(line->first, EchoVR::LogLevel::Warning);
  EXPECT_EQ(line->second, "[NEVR.COMBAT] hook refused module=equip_init name=EquipInit va=" + HexAddress(Target()) +
                              " rva=0xcf5e60 reason=detour_failed status=MH_ERROR_NOT_EXECUTABLE consequence=\"combat does not"
                              " see equipment init on this run\"");
  EXPECT_EQ(std::memcmp(Target(), kEquipInitPrologue.data(), kEquipInitPrologueSize), 0) << "nothing was written";
  nevr_hook_guard::Overlap hit{};
  EXPECT_FALSE(nevr_hook_guard::FindOverlap(Target(), kEquipInitPrologueSize, &hit)) << "HookGuard recorded no detour";
  ASSERT_TRUE(VirtualProtect(image_, kImageBytes, old, &old));
}

// An address the process has not committed is not read: nothing is installed and the line says why.
TEST_F(EquipInitBinding, AnUncommittedAddressIsNotReadAndInstallsNothing) {
  auto* reserved = static_cast<std::uint8_t*>(VirtualAlloc(nullptr, kImageBytes, MEM_RESERVE, PAGE_NOACCESS));
  ASSERT_NE(reserved, nullptr) << "VirtualAlloc error=" << GetLastError();
  EXPECT_FALSE(ei::Install(reinterpret_cast<std::uintptr_t>(reserved), &Sink));
  EXPECT_FALSE(ei::Installed());
  const auto* line = Find("hook refused");
  ASSERT_NE(line, nullptr);
  EXPECT_EQ(line->first, EchoVR::LogLevel::Warning);
  EXPECT_EQ(line->second, "[NEVR.COMBAT] hook refused module=equip_init name=EquipInit va=" +
                              HexAddress(reserved + kEquipInitRva) +
                              " rva=0xcf5e60 reason=unresolved consequence=\"combat does not see equipment init on this run\"");
  VirtualFree(reserved, 0, MEM_RELEASE);
}

// The same install in a child process, so a binding that reads the uncommitted address (or the null pointer the resolver
// gives for it) fails this named case instead of ending the test program: the child exits with kSurvived only when the
// install returned without a fault.
TEST(EquipInitBindingDeathTest, AnUncommittedAddressDoesNotFault) {
  GTEST_FLAG_SET(death_test_style, "threadsafe");
  EXPECT_EXIT(
      {
        Hooking::Initialize();
        auto* reserved = static_cast<std::uint8_t*>(VirtualAlloc(nullptr, kImageBytes, MEM_RESERVE, PAGE_NOACCESS));
        const bool installed = reserved != nullptr && ei::Install(reinterpret_cast<std::uintptr_t>(reserved), &Sink);
        std::exit(installed ? kInstalled : kSurvived);
      },
      ::testing::ExitedWithCode(kSurvived), "");
}

// Removal puts the game's bytes back, forgets the HookGuard record, logs the status, and calls no longer reach the detour.
TEST_F(EquipInitBinding, RemovingPutsTheGameBytesBack) {
  ASSERT_TRUE(ei::Install(Base(), &Sink));
  ASSERT_TRUE(ei::Remove());
  EXPECT_FALSE(ei::Installed());
  // Fatal: with the detour still in place a call below would recurse through a detour whose original is the hooked address.
  ASSERT_EQ(std::memcmp(Target(), kEquipInitPrologue.data(), kEquipInitPrologueSize), 0) << "the game's bytes are back";
  const auto* line = Find("hook removed");
  ASSERT_NE(line, nullptr);
  EXPECT_EQ(line->first, EchoVR::LogLevel::Info);
  EXPECT_EQ(line->second, "[NEVR.COMBAT] hook removed module=equip_init name=EquipInit va=" + HexAddress(Target()) +
                              " rva=0xcf5e60 status=MH_OK");
  nevr_hook_guard::Overlap hit{};
  EXPECT_FALSE(nevr_hook_guard::FindOverlap(Target(), kEquipInitPrologueSize, &hit)) << "HookGuard forgot the address";
  Call(Cs(), kLocalIndex);
  EXPECT_EQ(g_gameCalls, kOneCall);
  EXPECT_TRUE(g_facts.empty());
  EXPECT_EQ(g_facts.size(), kNoCall);
}

}  // namespace
