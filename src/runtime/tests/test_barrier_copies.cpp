// #2242 (H-BARR): the barrier copies' value sites and the send's use-counter row (runtime/combat/barrier_copies.h), through
// the script hook table (runtime/hook/script_hooks.h) on a fake copy image. The image is one RWX allocation holding the
// stock bytes at each site, so OnLoaded runs the production path: the rows are checked, then the hook is installed through
// PatchDetour and the bytes are written by Apply and ProcessMemcpy.
//
// NOT shown by these tests: that the shipped copy's bytes are the ones the constants name (the copies are made on the
// device from the player's stock barrier, and no game bytes are in the repo), that the send's counter reaches VeilNet's
// watcher in a running game (no live run), and the body's own abort paths (the body is not in this tree; barrier_copies.h).

#include <gtest/gtest.h>

#include <winsock2.h>
#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "core/hooking.h"
#include "core/logging.h"
#include "runtime/combat/barrier_copies.h"
#include "runtime/hook/script_hooks.h"
#include "runtime/patch/ec_rules.h"

namespace {

namespace bc = nevr_combat::barrier_copies;
namespace sh = nevr_script_hooks;

std::vector<std::string> g_logged;
std::vector<EchoVR::LogLevel> g_levels;
void CaptureLog(EchoVR::LogLevel level, const CHAR* message) {
  g_levels.push_back(level);
  g_logged.push_back(message);
}
int Count(const char* needle, EchoVR::LogLevel level) {
  int n = 0;
  for (std::size_t i = 0; i < g_logged.size(); ++i) {
    if (g_levels[i] == level && g_logged[i].find(needle) != std::string::npos) ++n;
  }
  return n;
}

constexpr std::uint64_t kStockBarrier = 0xb87ba2039b049d5eULL;  // the energy barrier: never patched
constexpr std::size_t kImageSize = 0x8000;                      // the copy's sites run to 0x74F8

// The stock bytes at the three sites (veil_fx.py:452, :109) and the bytes a changed site holds.
constexpr std::uint8_t kParamStock[8] = {0x48, 0xc7, 0x45, 0xd7, 0xff, 0xff, 0xff, 0xff};
constexpr std::uint8_t kShowOnBytes[5] = {0xc6, 0x44, 0x24, 0x48, 0x01};
constexpr std::uint8_t kShowOffBytes[5] = {0xc6, 0x44, 0x24, 0x48, 0x00};
constexpr std::uint8_t kChangedShow[5] = {0xc6, 0x44, 0x24, 0x48, 0x02};
// The param symbol after the marker is written: the UMBRAL VEIL's "SMOK" and NEUTRON's "POIN", little-endian.
constexpr std::uint8_t kParamSmokeBytes[8] = {0x48, 0xc7, 0x45, 0xd7, 0x4b, 0x4f, 0x4d, 0x53};
constexpr std::uint8_t kParamPointBytes[8] = {0x48, 0xc7, 0x45, 0xd7, 0x50, 0x4f, 0x49, 0x4e};
// The send's first 18 bytes in the shipped stock DLL (0x1800022A0..0x1800022B1, sha256 c24170ec...). A separate home
// for the same bytes as barrier_copies.h kSendBytes: the test below ties the two.
constexpr std::uint8_t kCalleeStock[18] = {0x48, 0x89, 0x5c, 0x24, 0x08, 0x57, 0x48, 0x83, 0xec, 0x20,
                                           0x48, 0x83, 0x7a, 0x18, 0x00, 0x48, 0x8b, 0xda};
// The send's address in the shipped DLL: a literal here, not bc::kSendRva, so a moved row cannot move the fake with it.
constexpr std::uint32_t kCalleeRvaInDll = 0x22A0;

// A copy image: committed, executable and writable, with the stock bytes at each site.
class FakeCopy {
 public:
  FakeCopy() {
    base_ = static_cast<std::uint8_t*>(VirtualAlloc(nullptr, kImageSize, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
    std::memcpy(base_ + bc::kParamSymbolRva, kParamStock, sizeof kParamStock);
    std::memcpy(base_ + bc::kPrimingShowRvaA, kShowOnBytes, sizeof kShowOnBytes);
    std::memcpy(base_ + bc::kPrimingShowRvaB, kShowOnBytes, sizeof kShowOnBytes);
    std::memcpy(base_ + kCalleeRvaInDll, kCalleeStock, sizeof kCalleeStock);
  }
  ~FakeCopy() { VirtualFree(base_, 0, MEM_RELEASE); }
  std::uint8_t* base() const { return base_; }
  std::uint8_t* At(std::uint32_t rva) const { return base_ + rva; }

 private:
  std::uint8_t* base_ = nullptr;
};

class BarrierCopies : public ::testing::Test {
 protected:
  void SetUp() override {
    sh::ResetForTest();
    bc::ResetForTest();
    g_logged.clear();
    g_levels.clear();
    SetBootLogSink(&CaptureLog);
    ASSERT_TRUE(Hooking::Initialize());  // MinHook: the send's row installs through PatchDetour
    bc::Register();
  }
  void TearDown() override {
    sh::ResetForTest();
    bc::ResetForTest();
    SetBootLogSink(nullptr);
  }
};

TEST_F(BarrierCopies, RegistersOnceAndLogsTheRegistrationOnce) {
  bc::Register();  // a second call does nothing
  EXPECT_EQ(Count("barrier copies fix registered", EchoVR::LogLevel::Info), 1);
  EXPECT_EQ(Count("hooks=2 patches=6", EchoVR::LogLevel::Info), 1);
}

TEST_F(BarrierCopies, TheUseCountersAreTheVeilAndPointCellsInTheGameExecutable) {
  // Register points each send's counter at its own cell: the image base plus the row's counter RVA (0x2104F00 and 0x2104F80).
  const auto exe = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
  EXPECT_EQ(reinterpret_cast<std::uintptr_t>(bc::UseCounterForTest()), exe + bc::kVeilUseRva);
  EXPECT_EQ(reinterpret_cast<std::uintptr_t>(bc::PointUseCounterForTest()), exe + bc::kPointUseRva);
  EXPECT_NE(bc::kPointUseRva, bc::kVeilUseRva);
}

TEST_F(BarrierCopies, UmbralVeilCopyLoadsWithItsMarkerAndNoPrimingHologram) {
  FakeCopy copy;
  sh::OnLoaded(bc::kSmokeScript, copy.base());
  // "SMOK" (0x534D4F4B) as the little-endian imm32 after `mov qword [rbp-29h], imm32` (veil_fx.py:450-452).
  EXPECT_EQ(std::memcmp(copy.At(bc::kParamSymbolRva), kParamSmokeBytes, sizeof kParamSmokeBytes), 0);
  EXPECT_EQ(std::memcmp(copy.At(bc::kPrimingShowRvaA), kShowOffBytes, sizeof kShowOffBytes), 0);
  EXPECT_EQ(std::memcmp(copy.At(bc::kPrimingShowRvaB), kShowOffBytes, sizeof kShowOffBytes), 0);
  EXPECT_EQ(Count("script hooks installed", EchoVR::LogLevel::Info), 1);
  EXPECT_EQ(Count("patches=3", EchoVR::LogLevel::Info), 1);
  sh::OnUnloading(bc::kSmokeScript, copy.base());
}

TEST_F(BarrierCopies, NeutronCopyLoadsWithThePointMarker) {
  FakeCopy copy;
  sh::OnLoaded(bc::kPointScript, copy.base());
  // "POIN" (0x4E494F50), veil_fx.py:519.
  EXPECT_EQ(std::memcmp(copy.At(bc::kParamSymbolRva), kParamPointBytes, sizeof kParamPointBytes), 0);
  EXPECT_EQ(std::memcmp(copy.At(bc::kPrimingShowRvaA), kShowOffBytes, sizeof kShowOffBytes), 0);
  EXPECT_EQ(std::memcmp(copy.At(bc::kPrimingShowRvaB), kShowOffBytes, sizeof kShowOffBytes), 0);
  sh::OnUnloading(bc::kPointScript, copy.base());
}

TEST_F(BarrierCopies, TheStockBarrierIsNotPatched) {
  FakeCopy copy;
  sh::OnLoaded(kStockBarrier, copy.base());
  EXPECT_EQ(std::memcmp(copy.At(bc::kParamSymbolRva), kParamStock, sizeof kParamStock), 0);
  EXPECT_EQ(std::memcmp(copy.At(bc::kPrimingShowRvaA), kShowOnBytes, sizeof kShowOnBytes), 0);
  EXPECT_EQ(std::memcmp(copy.At(bc::kPrimingShowRvaB), kShowOnBytes, sizeof kShowOnBytes), 0);
  EXPECT_EQ(Count("patch not installed", EchoVR::LogLevel::Warning), 0);
  sh::OnUnloading(kStockBarrier, copy.base());
}

TEST_F(BarrierCopies, AChangedSiteRefusesEveryPatchAndWritesNothing) {
  FakeCopy copy;
  // One byte of the second priming site differs from what the patch was written against.
  std::memcpy(copy.At(bc::kPrimingShowRvaB), kChangedShow, sizeof kChangedShow);
  sh::OnLoaded(bc::kSmokeScript, copy.base());

  // Nothing is written: the marker and the first priming site keep their stock bytes, and the second keeps its own.
  EXPECT_EQ(std::memcmp(copy.At(bc::kParamSymbolRva), kParamStock, sizeof kParamStock), 0);
  EXPECT_EQ(std::memcmp(copy.At(bc::kPrimingShowRvaA), kShowOnBytes, sizeof kShowOnBytes), 0);
  EXPECT_EQ(std::memcmp(copy.At(bc::kPrimingShowRvaB), kChangedShow, sizeof kChangedShow), 0);

  // Rule 6: the refused site is named with its address and the bytes expected and found.
  ASSERT_EQ(Count("patch not installed", EchoVR::LogLevel::Warning), 1);
  EXPECT_EQ(Count("script hooks refused", EchoVR::LogLevel::Warning), 1);
  bool named = false;
  for (const std::string& line : g_logged) {
    if (line.find("patch not installed") == std::string::npos) continue;
    named = line.find("name=\"BARRIER COPY: UMBRAL VEIL priming hologram off (ShowModel at 0x74F8)\"") != std::string::npos &&
            line.find("expected=c644244801") != std::string::npos && line.find("actual=c644244802") != std::string::npos &&
            line.find("va=") != std::string::npos;
  }
  EXPECT_TRUE(named);
  EXPECT_EQ(Count("script hooks installed", EchoVR::LogLevel::Info), 0);
  sh::OnUnloading(bc::kSmokeScript, copy.base());
}

TEST_F(BarrierCopies, UmbralVeilCopyHooksTheSendOnItsOwnLoadAndCountsIt) {
  FakeCopy copy;
  sh::OnLoaded(bc::kSmokeScript, copy.base());
  // The row installed: MinHook has written its jump over the send's prologue, so the stock bytes are gone there.
  EXPECT_NE(std::memcmp(copy.At(kCalleeRvaInDll), kCalleeStock, sizeof kCalleeStock), 0);
  // One hook and no slot or pin, with the three patches (the table's one installed line for the copy).
  EXPECT_EQ(Count("hooks=1 slots=0 pins=0 patches=3", EchoVR::LogLevel::Info), 1);
  sh::OnUnloading(bc::kSmokeScript, copy.base());
  // The send is put back when the copy is freed: its stock bytes return.
  EXPECT_EQ(std::memcmp(copy.At(kCalleeRvaInDll), kCalleeStock, sizeof kCalleeStock), 0);
}

TEST_F(BarrierCopies, AChangedSendRefusesTheCountAndTheCopyRunsStock) {
  FakeCopy copy;
  copy.At(kCalleeRvaInDll)[0] = 0x49;  // the first byte of the send differs from the shipped DLL's
  sh::OnLoaded(bc::kSmokeScript, copy.base());

  // Rule 6: the send's row is named with its address, and the copy's other rows are refused with it.
  EXPECT_EQ(Count("hook not installed", EchoVR::LogLevel::Warning), 1);
  EXPECT_EQ(Count("script hooks refused", EchoVR::LogLevel::Warning), 1);
  EXPECT_EQ(copy.At(kCalleeRvaInDll)[0], 0x49);  // nothing is written at the send
  EXPECT_EQ(std::memcmp(copy.At(bc::kParamSymbolRva), kParamStock, sizeof kParamStock), 0);
  sh::OnUnloading(bc::kSmokeScript, copy.base());
}

TEST_F(BarrierCopies, TheStockBarrierSendIsNotHooked) {
  // Guards the row's key: the energy barrier (the stock script) runs the same send with no marker, and no veil counts there.
  FakeCopy copy;
  sh::OnLoaded(kStockBarrier, copy.base());
  EXPECT_EQ(std::memcmp(copy.At(kCalleeRvaInDll), kCalleeStock, sizeof kCalleeStock), 0);
  sh::OnUnloading(kStockBarrier, copy.base());
}

TEST_F(BarrierCopies, TheSendRowBytesAreTheShippedDllsBytes) {
  // One number, two homes: the header's kSendBytes and the test's kCalleeStock are the same 18 bytes.
  EXPECT_EQ(std::memcmp(bc::kSendBytes, kCalleeStock, sizeof kCalleeStock), 0);
  EXPECT_EQ(bc::kSendRva, 0x22A0u);
}

TEST_F(BarrierCopies, TheNeutronCopyHooksTheSendOnItsOwnLoadAndCountsInThePointCell) {
  // #2870: the item-use relay reads the point use counter too, so the NEUTRON copy's send is counted in it, on its own load.
  FakeCopy copy;
  sh::OnLoaded(bc::kPointScript, copy.base());
  EXPECT_NE(std::memcmp(copy.At(kCalleeRvaInDll), kCalleeStock, sizeof kCalleeStock), 0);
  EXPECT_EQ(Count("hooks=1 slots=0 pins=0 patches=3", EchoVR::LogLevel::Info), 1);
  sh::OnUnloading(bc::kPointScript, copy.base());
  EXPECT_EQ(std::memcmp(copy.At(kCalleeRvaInDll), kCalleeStock, sizeof kCalleeStock), 0);
}

void* g_seen_block = nullptr;
void* g_seen_node = nullptr;
int g_send_calls = 0;
std::int64_t g_send_result = 0;
// The counter the fake reads when it is called (the test sets it): the count a send sees is the count after the bump.
volatile std::int32_t* g_fake_counter = nullptr;
std::int32_t g_count_seen = -1;
std::int64_t FakeSend(void* block, void* node) {
  g_seen_block = block;
  g_seen_node = node;
  g_count_seen = (g_fake_counter != nullptr) ? *g_fake_counter : -1;
  ++g_send_calls;
  return g_send_result;
}

TEST(VeilUseCounter, OneVeilUseBumpsTheCountExactlyOnce) {
  std::int32_t count = 41;  // not 0: an increment reads as one more, not as a first use
  alignas(8) std::uint8_t block[0x50] = {};
  alignas(8) std::uint8_t node[0x80] = {};
  g_send_calls = 0;
  g_send_result = 0;
  g_fake_counter = &count;
  g_count_seen = -1;
  bc::CountedSend(&count, &FakeSend, block, node);
  EXPECT_EQ(count, 42);
  EXPECT_EQ(g_send_calls, 1);
  // The bump is made before the send is called (the watcher sees the use as the send starts).
  EXPECT_EQ(g_count_seen, 42);
  g_fake_counter = nullptr;
}

TEST(VeilUseCounter, TwoVeilUsesBumpTheCountTwice) {
  std::int32_t count = 0;
  alignas(8) std::uint8_t block[0x50] = {};
  alignas(8) std::uint8_t node[0x80] = {};
  g_send_calls = 0;
  g_send_result = 0;
  bc::CountedSend(&count, &FakeSend, block, node);
  bc::CountedSend(&count, &FakeSend, block, node);
  EXPECT_EQ(count, 2);
  EXPECT_EQ(g_send_calls, 2);
}

TEST(VeilUseCounter, TheBlockAndNodeReachTheSendAndItsResultComesBack) {
  // D6' and D6'' of the body's NOTES, at the send: the block and the node pass through unchanged, and the send's
  // return (0x1234, and -5) is returned unchanged. The fake records its own arguments.
  std::int32_t count = 0;
  alignas(8) std::uint8_t block[0x50] = {};
  alignas(8) std::uint8_t node[0x80] = {};
  g_seen_block = nullptr;
  g_seen_node = nullptr;
  g_send_result = 0x1234;
  EXPECT_EQ(bc::CountedSend(&count, &FakeSend, block, node), 0x1234);
  EXPECT_EQ(g_seen_block, static_cast<void*>(block));
  EXPECT_EQ(g_seen_node, static_cast<void*>(node));
  g_send_result = -5;
  EXPECT_EQ(bc::CountedSend(&count, &FakeSend, block, node), -5);
}

TEST(VeilUseCounter, TheCountersAreTheCellsTheItemUseRelayReads) {
  // The EC page's use counters (veilnet.cpp USE_COUNTER_RVA = 0x2104f00, POINT_COUNTER_RVA = 0x2104f80, their
  // static_asserts): one home is ec_rules.h, and the item-use relay reads the same two cells.
  EXPECT_EQ(bc::kVeilUseRva, 0x2104F00u);
  EXPECT_EQ(bc::kVeilUseRva, nevr_ec::kPageRva + nevr_ec::kVeilUse);
  EXPECT_EQ(bc::kPointUseRva, 0x2104F80u);
  EXPECT_EQ(bc::kPointUseRva, nevr_ec::kPageRva + nevr_ec::kPointUse);
}

TEST(VeilUseCounter, TheInstalledSendHookCountsOnceAndForwardsTheArguments) {
  // The detour itself (the row's detour, run with a fake counter and a fake send in place of the game's).
  std::int32_t count = 7;
  alignas(8) std::uint8_t block[0x50] = {};
  alignas(8) std::uint8_t node[0x80] = {};
  g_send_calls = 0;
  g_send_result = 0x55;
  g_seen_block = nullptr;
  g_seen_node = nullptr;
  g_fake_counter = &count;
  g_count_seen = -1;
  EXPECT_EQ(bc::CallUseHookForTest(&count, &FakeSend, block, node), 0x55);
  g_fake_counter = nullptr;
  EXPECT_EQ(count, 8);
  EXPECT_EQ(g_count_seen, 8);
  EXPECT_EQ(g_send_calls, 1);
  EXPECT_EQ(g_seen_block, static_cast<void*>(block));
  EXPECT_EQ(g_seen_node, static_cast<void*>(node));
}

TEST(PointUseCounter, TheNeutronSendHookBumpsThePointCellAndNotTheVeilCell) {
  // The NEUTRON detour: its own counter goes up, and the veil counter the other row bumps is untouched.
  std::int32_t point = 3;
  std::int32_t veil = 30;
  alignas(8) std::uint8_t block[0x50] = {};
  alignas(8) std::uint8_t node[0x80] = {};
  g_send_calls = 0;
  g_send_result = 0x77;
  g_seen_block = nullptr;
  g_seen_node = nullptr;
  g_fake_counter = &point;
  g_count_seen = -1;
  EXPECT_EQ(bc::CallPointUseHookForTest(&point, &FakeSend, block, node), 0x77);
  g_fake_counter = nullptr;
  EXPECT_EQ(point, 4);
  EXPECT_EQ(g_count_seen, 4);
  EXPECT_EQ(g_send_calls, 1);
  EXPECT_EQ(g_seen_block, static_cast<void*>(block));
  EXPECT_EQ(g_seen_node, static_cast<void*>(node));
  EXPECT_EQ(veil, 30);
}

}  // namespace
