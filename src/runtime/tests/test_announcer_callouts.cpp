// The announcer callouts' PC binding (src/runtime/combat/bindings/announcer_callouts.cpp, #2242) installed through the real script
// hook table under MinHook, on a fake announcer image: the content-set gate that registers the rows, the three rows on their entries,
// each detour bound to its entry and each original to its own trampoline, a changed pin refusing the whole script, and the script
// free clearing the override and taking the hooks out. The stock script is not loaded. What the detours do on a fake script and a
// fake output state, and the rows' pins, are tested natively by src/combat/announcer/tests/announcer_callouts_binding_test.cpp.

#include <winsock2.h>  // before windows.h, which the binding's includes bring in

#include "runtime/combat/bindings/announcer_callouts.cpp"

#include <gtest/gtest.h>

#include <windows.h>

#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include <MinHook.h>

#include "core/hooking.h"
#include "core/logging.h"
#include "runtime/hook/hook_guard.h"
#include "runtime/hook/script_hooks.h"

namespace bann = nevr_combat::binding_announcer_callouts;
namespace ac = nevr_combat::announcer_callouts;
namespace sh = nevr_script_hooks;

namespace {

constexpr std::size_t kTestFakeImageSize = 0x6000;
constexpr std::uint32_t kImageHandlerRva = bann::kHandlerRva;
constexpr std::uint32_t kImageQueryRva = bann::kEventsQueryRva;
constexpr std::uint32_t kImageReadRva = bann::kReadContextRva;
constexpr std::size_t kJumpRelativeLength = 5;         // E9 rel32
constexpr std::uint8_t kJumpRelativeOpcode = 0xE9;
constexpr std::uint8_t kJumpIndirectOpcode0 = 0xFF;
constexpr std::uint8_t kJumpIndirectOpcode1 = 0x25;
constexpr std::size_t kJumpAbsoluteTargetAt = 6;
constexpr std::size_t kCorruptPinIndex = 0;
constexpr std::uint8_t kCorruptPinMask = 0xFF;  // flips every bit of the pinned byte
constexpr std::uint8_t kFakeImageFill = 0xCC;   // int3: bytes no row's pin matches
constexpr std::uint32_t kCombatLabelIndex = 1;  // labels[0] is lobby_posters, labels[1] is combat_content
constexpr std::uint64_t kOtherRecordType = 0x1111;
constexpr std::uint64_t kOtherRecordName = 0x2222;
constexpr std::uint32_t kTestRecordSize = 16;
constexpr std::uint32_t kTestChunkBytes = 64;
constexpr std::int64_t kTestPackageHandle = 0;
constexpr std::uint32_t kSentinelOverride = 0x4242u;
constexpr int kMaxBackJumpScan = 64;     // bytes of a trampoline searched for its jump back
constexpr int kMaxCopiedPrologue = 32;   // the most a trampoline copies from an entry before it jumps back
constexpr bool kBootSet = true;
constexpr bool kFetchedSet = false;

// The stock bytes at the three entries, copied from the stock file (see the binding's header comment): the test's own copy, so a
// wrong pin in the binding is not compared with itself.
constexpr std::uint8_t kStockHandlerBytes[] = {0x48, 0x89, 0x5c, 0x24, 0x08, 0x57, 0x48, 0x83, 0xec, 0x20, 0x48, 0xb8,
                                               0x95, 0x83, 0xe7, 0xf5};
constexpr std::uint8_t kStockQueryBytes[] = {0x48, 0xb8, 0x0d, 0x13, 0x2d, 0x1f, 0x2b, 0xc2, 0xd2, 0x41, 0x48, 0x3b,
                                             0xc8, 0x75, 0x17, 0x48, 0x8d, 0x05, 0xba, 0x6d, 0x00, 0x00, 0x48, 0x89,
                                             0x02, 0x41, 0xc7, 0x00, 0x14, 0x00, 0x00, 0x00};
constexpr std::uint8_t kStockReadBytes[] = {0x48, 0x89, 0x5c, 0x24, 0x08, 0x57, 0x48, 0x83, 0xec, 0x20, 0x48, 0x83,
                                            0x7a, 0x18, 0x00, 0x48};

template <typename T>
T ReadAt(const std::uint8_t* at) {
  T v{};
  std::memcpy(&v, at, sizeof v);
  return v;
}

// The one log sink the tests read (the boot sink Log() writes to in the test binary).
std::vector<std::string> g_logged;
void CaptureLog(EchoVR::LogLevel, const CHAR* message) { g_logged.push_back(message); }
int Count(const std::string& needle) {
  int n = 0;
  for (const std::string& line : g_logged) n += line.find(needle) != std::string::npos ? 1 : 0;
  return n;
}

// The jump the table wrote at a hooked entry: its target, or 0 when the entry holds no jump.
std::uintptr_t JumpTarget(const std::uint8_t* at) {
  if (at[0] == kJumpRelativeOpcode) {
    std::int32_t rel = 0;
    std::memcpy(&rel, at + 1, sizeof rel);
    return reinterpret_cast<std::uintptr_t>(at + kJumpRelativeLength) + static_cast<std::intptr_t>(rel);
  }
  if (at[0] == kJumpIndirectOpcode0 && at[1] == kJumpIndirectOpcode1) {
    return ReadAt<std::uintptr_t>(at + kJumpAbsoluteTargetAt);
  }
  return 0;
}

// Where an entry finally lands: MinHook writes a relative jump to a relay in reach, and the relay jumps to the detour.
constexpr int kMaxJumpHops = 2;
std::uintptr_t FinalTarget(const std::uint8_t* at) {
  std::uintptr_t target = reinterpret_cast<std::uintptr_t>(at);
  for (int hop = 0; hop < kMaxJumpHops; ++hop) {
    const std::uintptr_t next = JumpTarget(reinterpret_cast<const std::uint8_t*>(target));
    if (next == 0) break;
    target = next;
  }
  return target;
}

// The label names a published set carries, and a shadow whose one record is the bank (tagged with `user`) or another resource.
const std::vector<std::string> kLabels = {"lobby_posters", ac::kRecordsLabel};

std::unique_ptr<nevr_shadow::Shadow> MakeShadow(bool bank, std::uint32_t user) {
  nevr_shadow::Input input;
  nevr_shadow::Record rec;
  rec.type = bank ? ac::kBankType : kOtherRecordType;
  rec.name = bank ? ac::kBankName : kOtherRecordName;
  rec.size = kTestRecordSize;
  rec.user = user;
  input.records.push_back(rec);
  nevr_shadow::Chunk chunk;
  chunk.decompressed = kTestChunkBytes;
  input.chunks.push_back(chunk);
  input.handles.push_back(kTestPackageHandle);
  std::unique_ptr<nevr_shadow::Shadow> shadow;
  EXPECT_EQ(nevr_shadow::Shadow::Build(input, &shadow), nevr_shadow::Status::kOk);
  return shadow;
}

// Where a trampoline jumps back to: the first jump in its leading bytes that lands within `window` bytes after `entry`.
std::uintptr_t BackJumpInto(const void* trampoline, const std::uint8_t* entry, int window) {
  const auto* bytes = static_cast<const std::uint8_t*>(trampoline);
  for (int i = 0; i < kMaxBackJumpScan; ++i) {
    const std::uintptr_t to = JumpTarget(bytes + i);
    const auto lo = reinterpret_cast<std::uintptr_t>(entry);
    if (to > lo && to <= lo + static_cast<std::uintptr_t>(window)) return to;
  }
  return 0;
}

// The binding as a process starts it: nothing registered, nothing said, no override, no originals.
void ResetBinding() {
  bann::g_registered = false;
  bann::g_deferred = false;
  bann::g_handler = nullptr;
  bann::g_query = nullptr;
  bann::g_read = nullptr;
  bann::g_override.store(0, std::memory_order_relaxed);
}

}  // namespace

// The rows through the script hook table, on a fake image: the stock bytes at the three entries, the table's own install.
class AnnouncerInstalled : public ::testing::Test {
 protected:
  void SetUp() override {
    ASSERT_TRUE(nevr_hooking::Initialize());
    nevr_hook_guard::ResetForTest();
    ResetBinding();
    sh::ResetForTest();
    g_logged.clear();
    SetBootLogSink(&CaptureLog);
    base_ = static_cast<std::uint8_t*>(VirtualAlloc(nullptr, kTestFakeImageSize, MEM_RESERVE | MEM_COMMIT,
                                                    PAGE_EXECUTE_READWRITE));
    ASSERT_NE(base_, nullptr);
    std::memset(base_, kFakeImageFill, kTestFakeImageSize);
    std::memcpy(base_ + kImageHandlerRva, kStockHandlerBytes, sizeof kStockHandlerBytes);
    std::memcpy(base_ + kImageQueryRva, kStockQueryBytes, sizeof kStockQueryBytes);
    std::memcpy(base_ + kImageReadRva, kStockReadBytes, sizeof kStockReadBytes);
  }
  void TearDown() override {
    MH_RemoveHook(base_ + kImageHandlerRva);
    MH_RemoveHook(base_ + kImageQueryRva);
    MH_RemoveHook(base_ + kImageReadRva);
    VirtualFree(base_, 0, MEM_RELEASE);
    sh::ResetForTest();
    ResetBinding();
    SetBootLogSink(nullptr);
  }
  // The boot set holds the bank; shadows are kept for the test's life.
  void MountWithRecords() {
    shadows_.push_back(MakeShadow(true, kCombatLabelIndex));
    bann::OnPublished(shadows_.back().get(), kLabels, kBootSet);
  }
  std::vector<std::unique_ptr<nevr_shadow::Shadow>> shadows_;
  std::uint8_t* base_ = nullptr;
};

TEST_F(AnnouncerInstalled, ALabelWithoutTheBankRecordRegistersNothing) {
  shadows_.push_back(MakeShadow(false, kCombatLabelIndex));
  bann::OnPublished(shadows_.back().get(), kLabels, kBootSet);
  EXPECT_FALSE(bann::g_registered.load());
  EXPECT_FALSE(bann::g_deferred.load());
  sh::OnLoaded(bann::kScript, base_);
  EXPECT_EQ(sh::HookedModules(), 0u);
  EXPECT_EQ(JumpTarget(base_ + kImageHandlerRva), 0u);
}

TEST_F(AnnouncerInstalled, TheBankOnlyInAFetchedSetRegistersNothingAndSaysWhen) {
  shadows_.push_back(MakeShadow(true, kCombatLabelIndex));
  bann::OnPublished(shadows_.back().get(), kLabels, kFetchedSet);
  bann::OnPublished(shadows_.back().get(), kLabels, kFetchedSet);
  EXPECT_FALSE(bann::g_registered.load());
  EXPECT_TRUE(bann::g_deferred.load());
  EXPECT_EQ(Count("announcer callouts deferred reason=bank_arrived_after_boot"), 1) << "one line, not one a set";
  EXPECT_NE(Count("start at the next launch"), 0);
  sh::OnLoaded(bann::kScript, base_);
  EXPECT_EQ(sh::HookedModules(), 0u);
  EXPECT_EQ(JumpTarget(base_ + kImageHandlerRva), 0u);
}

TEST_F(AnnouncerInstalled, TheBankInTheBootSetRegistersAndALaterFetchedSetSaysNothing) {
  MountWithRecords();
  EXPECT_TRUE(bann::g_registered.load());
  bann::OnPublished(shadows_.back().get(), kLabels, kFetchedSet);
  EXPECT_FALSE(bann::g_deferred.load());
  EXPECT_EQ(Count("announcer callouts deferred"), 0);
}

TEST_F(AnnouncerInstalled, MountingTheRecordsInstallsTheThreeRowsOnTheirEntries) {
  MountWithRecords();
  EXPECT_TRUE(bann::g_registered.load());
  sh::OnLoaded(bann::kScript, base_);
  EXPECT_EQ(sh::HookedModules(), 1u);
  EXPECT_EQ(Count("script hooks installed script=7c10e713aec2f12b"), 1);
  EXPECT_EQ(Count("hooks=" + std::to_string(bann::kHookRows) + " slots=0 pins=0"), 1);
  EXPECT_EQ(Count("announcer callouts registered script=7c10e713aec2f12b hooks=" + std::to_string(bann::kHookRows)), 1);
  // each entry jumps to its own detour
  EXPECT_EQ(FinalTarget(base_ + kImageHandlerRva), reinterpret_cast<std::uintptr_t>(&bann::HandlerDetour));
  EXPECT_EQ(FinalTarget(base_ + kImageQueryRva), reinterpret_cast<std::uintptr_t>(&bann::QueryDetour));
  EXPECT_EQ(FinalTarget(base_ + kImageReadRva), reinterpret_cast<std::uintptr_t>(&bann::ReadDetour));
  // each detour calls its own stock function: each original is the trampoline of its own entry, which jumps back to just
  // after that entry, so two originals crossed between rows fail
  const void* handler = reinterpret_cast<const void*>(bann::g_handler);
  const void* query = reinterpret_cast<const void*>(bann::g_query);
  const void* read = reinterpret_cast<const void*>(bann::g_read);
  EXPECT_NE(BackJumpInto(handler, base_ + kImageHandlerRva, kMaxCopiedPrologue), 0u);
  EXPECT_NE(BackJumpInto(query, base_ + kImageQueryRva, kMaxCopiedPrologue), 0u);
  EXPECT_NE(BackJumpInto(read, base_ + kImageReadRva, kMaxCopiedPrologue), 0u);
  EXPECT_EQ(BackJumpInto(handler, base_ + kImageReadRva, kMaxCopiedPrologue), 0u);
  EXPECT_EQ(BackJumpInto(read, base_ + kImageHandlerRva, kMaxCopiedPrologue), 0u);
  EXPECT_EQ(BackJumpInto(query, base_ + kImageHandlerRva, kMaxCopiedPrologue), 0u);
}

TEST_F(AnnouncerInstalled, NothingIsBoundBeforeTheScriptLoads) {
  MountWithRecords();
  EXPECT_EQ(bann::g_handler, nullptr);
  EXPECT_EQ(bann::g_query, nullptr);
  EXPECT_EQ(bann::g_read, nullptr);
}

TEST_F(AnnouncerInstalled, RegisteringTwiceAddsTheRowsOnce) {
  MountWithRecords();
  MountWithRecords();
  bann::Register();
  sh::OnLoaded(bann::kScript, base_);
  EXPECT_EQ(Count("script hooks installed script=7c10e713aec2f12b"), 1);
  EXPECT_EQ(Count("announcer callouts registered"), 1);
}

TEST_F(AnnouncerInstalled, AChangedPinRefusesTheWholeScript) {
  base_[kImageReadRva + kCorruptPinIndex] ^= kCorruptPinMask;
  MountWithRecords();
  sh::OnLoaded(bann::kScript, base_);
  EXPECT_EQ(sh::HookedModules(), 0u);
  EXPECT_EQ(Count("script hooks refused script=7c10e713aec2f12b"), 1);
  EXPECT_EQ(JumpTarget(base_ + kImageHandlerRva), 0u);
}

TEST_F(AnnouncerInstalled, TheScriptFreeClearsTheOverrideAndTakesTheHooksOut) {
  MountWithRecords();
  sh::OnLoaded(bann::kScript, base_);
  bann::g_override.store(kSentinelOverride);
  sh::OnUnloading(bann::kScript, base_);
  EXPECT_EQ(bann::g_override.load(), 0u);
  EXPECT_EQ(sh::HookedModules(), 0u);
  EXPECT_EQ(Count("script hooks removed script=7c10e713aec2f12b"), 1);
}
