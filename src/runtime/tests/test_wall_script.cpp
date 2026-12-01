// #2242 (H-WALL-a, H-WALL-b): the barrier wall's veil and point decisions, its renew rule and the checked global-length patch
// (runtime/combat/wall_script.h). The decisions are pure, so
// the tests drive it on buffers: the veil token block (count, expiry, shown, barriers), the wall's cell (one dword: the
// decision in its low byte, the renew clock above it) and the checked global-length patch at 0x5CC0. The patch runs on a
// fake script image that holds the stock bytes; nothing is executed and no game image is read.
//
// NOT shown by these tests: a wall that takes a veil token on screen (the show byte's store, 0x6D78, is debt row 2 of
// wall_script.h), the renew rule's effect in a match (debt row 6), and the veil token's +10 / +14 counts seen by VeilNet
// on another machine. No live run was made.

#include <winsock2.h>

#include <gtest/gtest.h>

#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

#include "core/logging.h"
#include "runtime/combat/wall_script.h"
#include "runtime/combat/wall_script_nodes.h"
#include "runtime/patch/ecfx_rules.h"

namespace wall = nevr_combat::wall_script;
namespace checked = nevr_checked_patch;

namespace {

// Values pinned here, each cited to the file that holds it. A change to one of them fails a test, not a run.
constexpr std::uint64_t kExpectedScript = 0xac4e9374a146d3a4ULL;  // the wall script, ac4e9374a146d3a4.dll (symcache_data.cpp:57032)
constexpr std::uint32_t kExpectedVeilTokenRva = 0x2104CC0;        // the EC page's veil token block (ec_rules.h kVeilTok)
constexpr std::uint32_t kExpectedGlobalLenFnRva = 0x5CC0;         // script_get_global_data_len (veil_fx.py:140)
constexpr std::uint32_t kExpectedRenewAfterUnits = 76;            // 8 s in 2^20 x 100 ns units (veil_fx.py:802)
constexpr std::uint32_t kExpectedRenewAfterPhysUnits = 133;       // 14 s in the same units (veil_fx.py:807)
constexpr std::uint64_t kUnitTicks = 1ULL << 20;                  // one renew unit, in 100 ns ticks
constexpr std::uint32_t kPointStateOffset = 0x15C;                // POINT_STATE = GLOBAL_LEN + 4 (veil_fx.py:576): H-WALL-b's cell
constexpr std::uint32_t kStockGlobalLen = 0x158;                  // `mov eax, 158h` (veil_fx.py:136)
constexpr std::uint32_t kWriteErrorCode = 5;                      // the Win32 error the failing fake writers report
constexpr std::size_t kImageBytes = 0x6000;
constexpr std::size_t kRecordCap = 512;

// A fake veil token block: the four fields the decision reads or writes, at the offsets the module names.
struct FakeToken {
  alignas(8) std::uint8_t bytes[0x20] = {};
  std::int32_t& Count() { return *reinterpret_cast<std::int32_t*>(bytes + wall::kTokenCount); }
  std::uint64_t& Expiry() { return *reinterpret_cast<std::uint64_t*>(bytes + wall::kTokenExpiry); }
  std::int32_t& Shown() { return *reinterpret_cast<std::int32_t*>(bytes + wall::kTokenShown); }
  std::int32_t& Barriers() { return *reinterpret_cast<std::int32_t*>(bytes + wall::kTokenBarriers); }
};

// A held token: `count` tokens, expiring at `expiry`.
FakeToken HeldToken(std::int32_t count, std::uint64_t expiry) {
  FakeToken t;
  t.Count() = count;
  t.Expiry() = expiry;
  return t;
}

constexpr std::uint64_t kNow = 1000 * kUnitTicks;

// The patch's writers. A failing writer notes its error in g_errors the way a production writer does (checked_patch.h),
// and the test reads it back through LastWriteError, the WriteErrorFn the patch takes.
nevr_checked_patch::WriteErrors g_errors;
std::size_t g_writes = 0;
std::uint32_t LastWriteError() { return g_errors.last; }
bool CountingWrite(void* dest, const void* src, std::size_t n) {
  ++g_writes;
  std::memcpy(dest, src, n);
  return true;
}
bool SilentFailingWrite(void*, const void*, std::size_t) {
  ++g_writes;
  return g_errors.Note(false, kWriteErrorCode);  // the writer refuses and writes nothing
}
bool WriteThenFail(void* dest, const void* src, std::size_t n) {
  ++g_writes;
  std::memcpy(dest, src, n);  // the bytes go in, and the writer reports a failure anyway
  return g_errors.Note(false, kWriteErrorCode);
}

// A fake script image: the stock get_global_data_len function at its RVA, 6 bytes: mov eax,158h; ret.
const std::uint8_t kStockGlobalLenBytes[6] = {0xb8, 0x58, 0x01, 0x00, 0x00, 0xc3};
const std::uint8_t kPatchedGlobalLenBytes[6] = {0xb8, 0x60, 0x01, 0x00, 0x00, 0xc3};
std::uint8_t* FakeImageFn(std::uint8_t* image) { return image + kExpectedGlobalLenFnRva; }
void PlaceStockGlobalLen(std::uint8_t* image) { std::memcpy(FakeImageFn(image), kStockGlobalLenBytes, sizeof kStockGlobalLenBytes); }

std::uintptr_t FakeVa(std::uint8_t* image) { return reinterpret_cast<std::uintptr_t>(FakeImageFn(image)); }

// The record of an outcome, as text (the same line PatchGlobalLen logs).
std::string RecordOf(std::uintptr_t va, const wall::GlobalLenOutcome& outcome) {
  char line[kRecordCap];
  wall::FormatGlobalLenRecord(line, sizeof line, va, outcome);
  return std::string(line);
}

}  // namespace

// --- the pins -------------------------------------------------------------------------------------------------------------

TEST(WallScriptPins, ScriptAndSitesMatchTheRecords) {
  EXPECT_EQ(wall::kScript, kExpectedScript);
  EXPECT_EQ(wall::kVeilTokenRva, kExpectedVeilTokenRva);
  EXPECT_EQ(wall::kGlobalLenFnRva, kExpectedGlobalLenFnRva);
}

TEST(WallScriptPins, RenewUnitsAreTheSecondsRoundedDown) {
  EXPECT_EQ(wall::kRenewAfterUnits, kExpectedRenewAfterUnits);
  EXPECT_EQ(wall::kRenewAfterPhysUnits, kExpectedRenewAfterPhysUnits);
}

TEST(WallScriptPins, TheCellIsOneDwordInThePatchedBlockAndPointsCellIsNotInIt) {
  // The patch adds 8 bytes to the stock block (+158h..+15Fh). The wall's cell is the dword at +158h and nothing else; POINT's
  // state is at +15Ch (H-WALL-b), so the cell must end before it.
  EXPECT_EQ(wall::kCellOffset, kStockGlobalLen);
  EXPECT_EQ(wall::kGlobalLenWithDecision, kStockGlobalLen + 8);
  EXPECT_LE(wall::kCellOffset + sizeof(std::uint32_t), kPointStateOffset);
}

// --- the cell: one dword, the decision in its low byte, the renew clock above it --------------------------------------

TEST(WallScriptCell, TheDecisionIsTheLowByte) {
  const std::uint32_t cell = wall::WithDecision(0, wall::Decision::kBarrier);
  EXPECT_EQ(cell, 2u);
  EXPECT_EQ(wall::CellDecision(cell), wall::Decision::kBarrier);
}

TEST(WallScriptCell, AByteThatIsNoDecisionReadsAsUndecided) {
  // Only the low byte is the decision: a clock in the upper bits does not change it, and any other low byte is undecided.
  EXPECT_EQ(wall::CellDecision(0x12345604u), wall::Decision::kUndecided);
  EXPECT_EQ(wall::CellDecision(0x00000201u), wall::Decision::kVeil);
}

TEST(WallScriptCell, ARenewClockWriteKeepsTheDecisionByte) {
  std::uint32_t cell = wall::WithDecision(0, wall::Decision::kVeil);
  wall::NewLife(cell, kNow, wall::kRenewAfterUnits);
  EXPECT_EQ(wall::CellDecision(cell), wall::Decision::kVeil);
  EXPECT_EQ(wall::CellClock(cell), static_cast<std::uint32_t>(kNow >> wall::kTimeShift));
}

// --- the veil token: "token -> veil; +10 / +14" --------------------------------------------------------------------------

TEST(WallScriptVeil, HeldTokenTurnsAnUndecidedWallIntoAVeilAndCountsPlusTen) {
  FakeToken token = HeldToken(2, kNow + 1000);
  std::uint32_t cell = 0;
  EXPECT_EQ(wall::Decide(token.bytes, cell, kNow, /*decideForGood=*/false), wall::Verdict::kVeil);
  EXPECT_EQ(wall::CellDecision(cell), wall::Decision::kVeil);
  EXPECT_EQ(token.Count(), 1);  // one token taken
  EXPECT_EQ(token.Shown(), 1);  // +10: the veil counter
  EXPECT_EQ(token.Barriers(), 0);
}

TEST(WallScriptVeil, ExpiredTokenIsNotTakenAndDecideForGoodMakesABarrierCountingPlusFourteen) {
  FakeToken token = HeldToken(2, kNow - 1);  // expired one tick ago
  std::uint32_t cell = 0;
  EXPECT_EQ(wall::Decide(token.bytes, cell, kNow, /*decideForGood=*/true), wall::Verdict::kBarrier);
  EXPECT_EQ(wall::CellDecision(cell), wall::Decision::kBarrier);
  EXPECT_EQ(token.Count(), 2);  // nothing taken
  EXPECT_EQ(token.Shown(), 0);
  EXPECT_EQ(token.Barriers(), 1);  // +14: the barrier counter
}

TEST(WallScriptVeil, ALookWithoutATokenLeavesTheWallUndecided) {
  FakeToken token = HeldToken(0, kNow + 1000);
  std::uint32_t cell = 0;
  EXPECT_EQ(wall::Decide(token.bytes, cell, kNow, /*decideForGood=*/false), wall::Verdict::kUndecided);
  EXPECT_EQ(wall::CellDecision(cell), wall::Decision::kUndecided);
  EXPECT_EQ(token.Shown(), 0);
  EXPECT_EQ(token.Barriers(), 0);
}

TEST(WallScriptVeil, ATokenAtItsExpiryTickIsNotHeld) {
  FakeToken token = HeldToken(1, kNow);  // now == expiry: the token is no longer held
  std::uint32_t cell = 0;
  EXPECT_EQ(wall::Decide(token.bytes, cell, kNow, /*decideForGood=*/false), wall::Verdict::kUndecided);
  EXPECT_EQ(token.Count(), 1);
}

TEST(WallScriptVeil, ADecidedWallKeepsItsDecisionAndTakesNoSecondToken) {
  FakeToken token = HeldToken(3, kNow + 1000);
  std::uint32_t cell = wall::WithDecision(0, wall::Decision::kVeil);
  EXPECT_EQ(wall::Decide(token.bytes, cell, kNow, /*decideForGood=*/false), wall::Verdict::kVeil);
  EXPECT_EQ(token.Count(), 3);  // a wall takes at most one token
  EXPECT_EQ(token.Shown(), 0);

  cell = wall::WithDecision(0, wall::Decision::kBarrier);
  EXPECT_EQ(wall::Decide(token.bytes, cell, kNow, /*decideForGood=*/false), wall::Verdict::kBarrier);
  EXPECT_EQ(token.Count(), 3);
}

// --- the renew rule ---------------------------------------------------------------------------------------------------

TEST(WallScriptRenew, ARunWithinRenewAfterKeepsTheWallsLife) {
  std::uint32_t cell = 0;
  EXPECT_TRUE(wall::NewLife(cell, kNow, wall::kRenewAfterUnits));  // first ever run: a new life
  // One unit short of RENEW_AFTER since the last run: still the same life.
  EXPECT_FALSE(wall::NewLife(cell, kNow + (wall::kRenewAfterUnits - 1) * kUnitTicks, wall::kRenewAfterUnits));
}

TEST(WallScriptRenew, ARunAfterRenewAfterStartsANewLife) {
  std::uint32_t cell = 0;
  wall::NewLife(cell, kNow, wall::kRenewAfterUnits);
  EXPECT_TRUE(wall::NewLife(cell, kNow + wall::kRenewAfterUnits * kUnitTicks, wall::kRenewAfterUnits));
  // The clock moved to the new run: the next run one unit later is the same life.
  EXPECT_FALSE(wall::NewLife(cell, kNow + (wall::kRenewAfterUnits + 1) * kUnitTicks, wall::kRenewAfterUnits));
}

TEST(WallScriptRenew, ANewLifeClearsTheDecision) {
  std::uint32_t cell = wall::WithDecision(0, wall::Decision::kVeil);
  EXPECT_TRUE(wall::RenewOnEntry(cell, /*aborting=*/false, kNow, wall::kRenewAfterUnits));
  EXPECT_EQ(wall::CellDecision(cell), wall::Decision::kUndecided);
}

TEST(WallScriptRenew, ALifeThatContinuesKeepsTheDecision) {
  std::uint32_t cell = wall::WithDecision(0, wall::Decision::kBarrier);
  EXPECT_TRUE(wall::RenewOnEntry(cell, /*aborting=*/false, kNow, wall::kRenewAfterUnits));  // first run: a new life
  cell = wall::WithDecision(cell, wall::Decision::kBarrier);
  EXPECT_FALSE(wall::RenewOnEntry(cell, /*aborting=*/false, kNow + kUnitTicks, wall::kRenewAfterUnits));
  EXPECT_EQ(wall::CellDecision(cell), wall::Decision::kBarrier);
}

TEST(WallScriptRenew, AnAbortingNodeTouchesNeitherTheClockNorTheDecision) {
  std::uint32_t cell = wall::WithDecision(7u << 8, wall::Decision::kBarrier);
  const std::uint32_t before = cell;
  EXPECT_FALSE(wall::RenewOnEntry(cell, /*aborting=*/true, kNow, wall::kRenewAfterUnits));
  EXPECT_EQ(cell, before);
}

TEST(WallScriptRenew, TheClockWrapsAtTwentyFourBits) {
  // The clock keeps 24 bits of the 2^20 units: a run 3 units after the wrap is 3 units after the last run, not 2^24 - x.
  const std::uint64_t wrapUnits = 1ULL << 24;
  std::uint32_t cell = 0;
  wall::NewLife(cell, (wrapUnits - 2) * kUnitTicks, wall::kRenewAfterUnits);
  EXPECT_FALSE(wall::NewLife(cell, (wrapUnits + 1) * kUnitTicks, wall::kRenewAfterUnits));
}

// --- the checked patch: the global data length at 0x5CC0 --------------------------------------------------------------

TEST(WallScriptPatch, StockBytesAreCheckedThenTheLengthGrowsByEight) {
  std::uint8_t image[kImageBytes];
  std::memset(image, 0, sizeof image);
  PlaceStockGlobalLen(image);
  g_writes = 0;
  const checked::Result r = wall::PatchGlobalLen(FakeImageFn(image), FakeVa(image), CountingWrite, LastWriteError);
  EXPECT_EQ(r, checked::Result::Applied);
  EXPECT_EQ(g_writes, 1u);
  EXPECT_EQ(std::memcmp(FakeImageFn(image), kPatchedGlobalLenBytes, sizeof kPatchedGlobalLenBytes), 0);
}

TEST(WallScriptPatch, AnAlreadyPatchedSiteIsLeftAlone) {
  std::uint8_t image[kImageBytes];
  std::memset(image, 0, sizeof image);
  PlaceStockGlobalLen(image);
  wall::PatchGlobalLen(FakeImageFn(image), FakeVa(image), CountingWrite, LastWriteError);
  g_writes = 0;
  EXPECT_EQ(wall::PatchGlobalLen(FakeImageFn(image), FakeVa(image), CountingWrite, LastWriteError),
            checked::Result::AlreadyApplied);
  EXPECT_EQ(g_writes, 0u);
}

TEST(WallScriptPatch, AChangedByteRefusesAndWritesNothing) {
  std::uint8_t image[kImageBytes];
  std::memset(image, 0, sizeof image);
  PlaceStockGlobalLen(image);
  FakeImageFn(image)[1] = 0x59;  // a different build: the immediate is not 158h
  std::uint8_t before[6];
  std::memcpy(before, FakeImageFn(image), sizeof before);
  g_writes = 0;
  EXPECT_EQ(wall::PatchGlobalLen(FakeImageFn(image), FakeVa(image), CountingWrite, LastWriteError), checked::Result::Mismatch);
  EXPECT_EQ(g_writes, 0u);
  EXPECT_EQ(std::memcmp(FakeImageFn(image), before, sizeof before), 0);
}

TEST(WallScriptPatch, AWriterThatRefusesIsReportedAsWriteFailed) {
  std::uint8_t image[kImageBytes];
  std::memset(image, 0, sizeof image);
  PlaceStockGlobalLen(image);
  g_errors = {};
  g_writes = 0;
  EXPECT_EQ(wall::PatchGlobalLen(FakeImageFn(image), FakeVa(image), SilentFailingWrite, LastWriteError),
            checked::Result::WriteFailed);
  EXPECT_EQ(g_writes, 1u);
}

// --- the Rule 6 / Rule 10 record of a refused or unconfirmed patch (docs/reference/logs/nevr-combat.md) -----------------------

TEST(WallScriptRecord, AWrittenWithErrorNamesTheWriterError) {
  std::uint8_t image[kImageBytes];
  std::memset(image, 0, sizeof image);
  PlaceStockGlobalLen(image);
  g_errors = {};
  const wall::GlobalLenOutcome outcome = wall::ApplyGlobalLen(FakeImageFn(image), WriteThenFail, LastWriteError);
  EXPECT_EQ(outcome.result, checked::Result::WrittenWithError);
  EXPECT_EQ(outcome.writeError, kWriteErrorCode);
  const std::string line = RecordOf(FakeVa(image), outcome);
  EXPECT_NE(line.find("[NEVR.COMBAT] wall script patch not applied name=wall_global_len va=0x"), std::string::npos) << line;
  EXPECT_NE(line.find(" result=written_with_error write_error=5 "), std::string::npos) << line;
}

TEST(WallScriptRecord, ActualIsTheBytesFoundBeforeTheWrite) {
  // WriteThenFail puts the patched bytes in and then reports an error: the record's `actual` must be the stock bytes the
  // site held before the write, not the patched bytes the site holds afterwards.
  std::uint8_t image[kImageBytes];
  std::memset(image, 0, sizeof image);
  PlaceStockGlobalLen(image);
  g_errors = {};
  const wall::GlobalLenOutcome outcome = wall::ApplyGlobalLen(FakeImageFn(image), WriteThenFail, LastWriteError);
  EXPECT_EQ(std::memcmp(outcome.found, kStockGlobalLenBytes, sizeof kStockGlobalLenBytes), 0);
  EXPECT_NE(RecordOf(FakeVa(image), outcome).find("actual=b858010000c3"), std::string::npos);
}

TEST(WallScriptRecord, AWriteFailedRecordNamesTheWriterError) {
  std::uint8_t image[kImageBytes];
  std::memset(image, 0, sizeof image);
  PlaceStockGlobalLen(image);
  g_errors = {};
  const wall::GlobalLenOutcome outcome = wall::ApplyGlobalLen(FakeImageFn(image), SilentFailingWrite, LastWriteError);
  EXPECT_EQ(outcome.result, checked::Result::WriteFailed);
  const std::string line = RecordOf(FakeVa(image), outcome);
  EXPECT_NE(line.find(" result=write_failed write_error=5 "), std::string::npos) << line;
  EXPECT_NE(line.find("consequence="), std::string::npos) << line;
}

TEST(WallScriptRecord, AMismatchRecordHasNoWriteError) {
  std::uint8_t image[kImageBytes];
  std::memset(image, 0, sizeof image);
  PlaceStockGlobalLen(image);
  FakeImageFn(image)[1] = 0x59;
  g_errors = {};
  const wall::GlobalLenOutcome outcome = wall::ApplyGlobalLen(FakeImageFn(image), CountingWrite, LastWriteError);
  EXPECT_EQ(outcome.result, checked::Result::Mismatch);
  const std::string line = RecordOf(FakeVa(image), outcome);
  EXPECT_NE(line.find("actual=b859010000c3"), std::string::npos) << line;
  EXPECT_EQ(line.find("write_error"), std::string::npos) << line;
}

// --- the Log() line PatchGlobalLen writes (Rule 6 / Rule 10), read through the boot log sink --------------------------

namespace {

std::vector<std::string> g_logged;
std::vector<EchoVR::LogLevel> g_levels;
void CaptureLog(EchoVR::LogLevel level, const CHAR* message) {
  g_logged.emplace_back(message);
  g_levels.push_back(level);
}

// Captures every Log() line of the test, and detaches the sink when the test ends.
struct CaptureScope {
  CaptureScope() {
    g_logged.clear();
    g_levels.clear();
    SetBootLogSink(&CaptureLog);
  }
  ~CaptureScope() { SetBootLogSink(nullptr); }
};

}  // namespace

TEST(WallScriptLog, AnAppliedPatchWritesNoLine) {
  CaptureScope capture;
  std::uint8_t image[kImageBytes];
  std::memset(image, 0, sizeof image);
  PlaceStockGlobalLen(image);
  g_errors = {};
  EXPECT_EQ(wall::PatchGlobalLen(FakeImageFn(image), FakeVa(image), CountingWrite, LastWriteError), checked::Result::Applied);
  EXPECT_TRUE(g_logged.empty());
}

TEST(WallScriptLog, AMismatchWritesOneWarningWithTheBytesFoundAndNoWriteError) {
  CaptureScope capture;
  std::uint8_t image[kImageBytes];
  std::memset(image, 0, sizeof image);
  PlaceStockGlobalLen(image);
  FakeImageFn(image)[1] = 0x59;
  g_errors = {};
  EXPECT_EQ(wall::PatchGlobalLen(FakeImageFn(image), FakeVa(image), CountingWrite, LastWriteError), checked::Result::Mismatch);
  ASSERT_EQ(g_logged.size(), 1u);
  EXPECT_NE(g_logged[0].find("[NEVR.COMBAT] wall script patch not applied"), std::string::npos) << g_logged[0];
  EXPECT_NE(g_logged[0].find("actual=b859010000c3"), std::string::npos) << g_logged[0];
  EXPECT_EQ(g_logged[0].find("write_error"), std::string::npos) << g_logged[0];
}

TEST(WallScriptLog, AFailedWriteNamesTheWriterErrorInTheLine) {
  CaptureScope capture;
  std::uint8_t image[kImageBytes];
  std::memset(image, 0, sizeof image);
  PlaceStockGlobalLen(image);
  g_errors = {};
  EXPECT_EQ(wall::PatchGlobalLen(FakeImageFn(image), FakeVa(image), SilentFailingWrite, LastWriteError),
            checked::Result::WriteFailed);
  ASSERT_EQ(g_logged.size(), 1u);
  EXPECT_NE(g_logged[0].find(" result=write_failed write_error=5 "), std::string::npos) << g_logged[0];
  EXPECT_NE(g_logged[0].find("consequence="), std::string::npos) << g_logged[0];
}

// --- H-WALL-b (#2242): the point token, the mute, POINT's state, the FX queue writer and the registration record -----------
// Values pinned from the records (veil_fx.py, ec_rules.h, he_is_the_cat's dronefix.cpp): each is a test, not a run.

namespace ecfx = nevr_ecfx;

namespace {

constexpr std::uint32_t kExpectedPointTokenRva = 0x2104CE0;     // the EC page's point token block (ec_rules.h kPointTok)
constexpr std::uint32_t kExpectedFxQueueRva = 0x2104DA0;        // FX_QUEUE_RVA (veil_fx.py:656; his dronefix.cpp)
constexpr std::uint32_t kExpectedFxDeferRva = 0x2104E20;        // FX_DEFER_RVA (veil_fx.py:658; his dronefix.cpp)
constexpr std::uint32_t kExpectedPointFiredRva = 0x2104D44;     // POINT_FIRED_RVA (veil_fx.py:561)
constexpr std::uint32_t kExpectedPointStateOffset = 0x15C;      // POINT_STATE = GLOBAL_LEN + 4 (veil_fx.py:576)
constexpr std::uint64_t kEntryA = 0x180001000ULL;               // a 16-aligned entry: the drain takes the kind from its low bits
constexpr std::uint64_t kEntryB = 0x180002230ULL;               // another 16-aligned entry
constexpr std::uint64_t kMisalignedEntry = 0x180001008ULL;      // low nibble 8: the kind would read as another kind
constexpr std::uint64_t kCtxA = 0x700000001000ULL;              // a wall's node: any non-zero value
constexpr std::uint64_t kCtxB = 0x700000002000ULL;
constexpr std::uint32_t kPointDelay = 1000000;                  // 0.1 s in 100 ns ticks; a multiple of 4 (see the charge test)
constexpr std::uint64_t kWrapNow = 0x100000100ULL;              // low dword 0x100, after the wrap of the low dword
constexpr std::uint32_t kWrapStart = 0xFFFFFF00U;               // the charge-up started just before the wrap
constexpr std::uint32_t kWrapElapsed = 0x200;                   // kWrapNow - kWrapStart, in 100 ns ticks
constexpr int kKindCount = 4;                                   // charge, burst, boom, sound
constexpr std::uint64_t kSlotCount = ecfx::kSlots;

// A fake FX queue: the six { node, word } slots of the EC page, all free.
struct FakeQueue {
  std::uint64_t words[2 * ecfx::kSlots] = {};
  bool AllFree() const {
    for (std::uint64_t w : words) {
      if (w != 0) return false;
    }
    return true;
  }
};

// One entry the drain ran.
struct Ran {
  std::uint64_t ctx;
  std::uint64_t fn;
  int kind;
};

// The wall a sound's node belongs to: the drain reads it from the node (nevr_ecfx::Env::wallOf). The test's node is its own wall.
std::uint64_t WallOfNode(std::uint64_t ctx) { return ctx; }

// Runs one shipping drain over `queue` and returns the entries it ran.
std::vector<Ran> Drain(std::uint64_t* queue) {
  ecfx::Drain drain;
  ecfx::Env env;
  env.wallOf = &WallOfNode;
  ecfx::Counts counts;
  std::vector<Ran> ran;
  drain.Plan(queue, env, /*nowMs=*/100, [&ran](const ecfx::Run& r) { ran.push_back(Ran{r.ctx, r.fn, r.kind}); }, &counts);
  return ran;
}

}  // namespace

TEST(WallScriptPins, PointTokenAndFxQueueAreTheRecordsOffsets) {
  EXPECT_EQ(wall::kPointTokenRva, kExpectedPointTokenRva);
  EXPECT_EQ(wall::kFxQueueRva, kExpectedFxQueueRva);
  EXPECT_EQ(wall::kFxDeferRva, kExpectedFxDeferRva);
  EXPECT_EQ(wall::kPointFiredRva, kExpectedPointFiredRva);
  EXPECT_EQ(wall::kPointStateOffset, kExpectedPointStateOffset);
  EXPECT_EQ(kSlotCount, 6u);
}

TEST(WallScriptCell, PointIsItsOwnDecisionAndKeepsTheClock) {
  constexpr std::uint32_t kClock = 7;
  const std::uint32_t cell = wall::WithDecision(kClock << 8, wall::Decision::kPoint);
  EXPECT_EQ(wall::CellDecision(cell), wall::Decision::kPoint);
  EXPECT_EQ(wall::CellClock(cell), kClock);
}

// --- the point token: a point wall takes it first; +10 of POINT's own block --------------------------------------------

TEST(WallScriptPoint, AHeldPointTokenIsTakenFirstAndCountsPlusTenOfItsBlock) {
  FakeToken point = HeldToken(1, kNow + 1000);
  FakeToken veil = HeldToken(1, kNow + 1000);
  std::uint32_t cell = 0;
  EXPECT_EQ(wall::DecideWithPoint(point.bytes, veil.bytes, cell, kNow, /*decideForGood=*/false), wall::Verdict::kPoint);
  EXPECT_EQ(wall::CellDecision(cell), wall::Decision::kPoint);
  EXPECT_EQ(point.Count(), 0);
  EXPECT_EQ(point.Shown(), 1);  // +10 of POINT's block: a wall that went off as POINT
  EXPECT_EQ(veil.Count(), 1);   // the veil's token is not touched
  EXPECT_EQ(veil.Shown(), 0);
}

TEST(WallScriptPoint, WithNoPointTokenTheVeilTokenIsTaken) {
  FakeToken point = HeldToken(0, kNow + 1000);
  FakeToken veil = HeldToken(1, kNow + 1000);
  std::uint32_t cell = 0;
  EXPECT_EQ(wall::DecideWithPoint(point.bytes, veil.bytes, cell, kNow, /*decideForGood=*/false), wall::Verdict::kVeil);
  EXPECT_EQ(wall::CellDecision(cell), wall::Decision::kVeil);
  EXPECT_EQ(veil.Count(), 0);
  EXPECT_EQ(veil.Shown(), 1);
  EXPECT_EQ(point.Shown(), 0);
}

TEST(WallScriptPoint, ADecidedWallKeepsItsVeilAndTakesNoPointToken) {
  // A decided wall takes nothing: a held point token stays held for the next undecided wall.
  FakeToken point = HeldToken(1, kNow + 1000);
  FakeToken veil = HeldToken(1, kNow + 1000);
  std::uint32_t cell = wall::WithDecision(0, wall::Decision::kVeil);
  EXPECT_EQ(wall::DecideWithPoint(point.bytes, veil.bytes, cell, kNow, /*decideForGood=*/true), wall::Verdict::kVeil);
  EXPECT_EQ(wall::CellDecision(cell), wall::Decision::kVeil);
  EXPECT_EQ(point.Count(), 1);
  EXPECT_EQ(point.Shown(), 0);
  EXPECT_EQ(veil.Count(), 1);
}

TEST(WallScriptPoint, AnExpiredPointTokenIsNotTakenAndTheBarrierCountIsTheVeilsPlusFourteen) {
  FakeToken point = HeldToken(1, kNow - 1);  // expired one tick ago
  FakeToken veil = HeldToken(0, kNow + 1000);
  std::uint32_t cell = 0;
  EXPECT_EQ(wall::DecideWithPoint(point.bytes, veil.bytes, cell, kNow, /*decideForGood=*/true), wall::Verdict::kBarrier);
  EXPECT_EQ(point.Count(), 1);
  EXPECT_EQ(point.Shown(), 0);
  EXPECT_EQ(point.Barriers(), 0);
  EXPECT_EQ(veil.Barriers(), 1);  // +14 is the veil block's, for a barrier, as in Decide
}

TEST(WallScriptPoint, ALookWithNoTokenLeavesThePointWallUndecided) {
  FakeToken point = HeldToken(0, kNow + 1000);
  FakeToken veil = HeldToken(0, kNow + 1000);
  std::uint32_t cell = 0;
  EXPECT_EQ(wall::DecideWithPoint(point.bytes, veil.bytes, cell, kNow, /*decideForGood=*/false), wall::Verdict::kUndecided);
  EXPECT_EQ(wall::CellDecision(cell), wall::Decision::kUndecided);
  EXPECT_EQ(point.Shown(), 0);
  EXPECT_EQ(veil.Barriers(), 0);
}

TEST(WallScriptPoint, ADecidedWallKeepsItsDecisionAndTakesNoToken) {
  FakeToken point = HeldToken(1, kNow + 1000);
  FakeToken veil = HeldToken(1, kNow + 1000);
  std::uint32_t cell = wall::WithDecision(0, wall::Decision::kVeil);
  EXPECT_EQ(wall::DecideWithPoint(point.bytes, veil.bytes, cell, kNow, /*decideForGood=*/false), wall::Verdict::kVeil);
  EXPECT_EQ(point.Count(), 1);  // a veil wall does not take a point token
  EXPECT_EQ(veil.Count(), 1);
  cell = wall::WithDecision(0, wall::Decision::kPoint);
  EXPECT_EQ(wall::DecideWithPoint(point.bytes, veil.bytes, cell, kNow, /*decideForGood=*/false), wall::Verdict::kPoint);
  EXPECT_EQ(point.Count(), 1);  // a point wall takes at most one token
  EXPECT_EQ(veil.Count(), 1);
}

// --- the mute: a veil or point wall's own sounds are silent, a barrier's or undecided wall's pass through (veil_fx.py:614-622) ---

TEST(WallScriptMute, AVeilAndAPointWallsOwnSoundIsMutedAndABarrierOrUndecidedOneIsNot) {
  EXPECT_TRUE(wall::MutesSound(wall::Decision::kVeil));
  EXPECT_TRUE(wall::MutesSound(wall::Decision::kPoint));
  EXPECT_FALSE(wall::MutesSound(wall::Decision::kBarrier));
  EXPECT_FALSE(wall::MutesSound(wall::Decision::kUndecided));
}

// --- POINT's state dword at +15Ch: 0 not started, 1 gone off, else the charge-up's start stamp ------------------------

TEST(WallScriptPointState, AStartStampIsNeverTheNotStartedOrGoneOffState) {
  for (std::uint64_t now : {0ULL, 1ULL, 2ULL, 3ULL, kNow, ~0ULL}) {
    const std::uint32_t stamp = wall::PointStartStamp(now);
    EXPECT_NE(stamp, wall::kPointNotStarted) << now;
    EXPECT_NE(stamp, wall::kPointGoneOff) << now;
  }
}

TEST(WallScriptPointState, AChargeStartedAtALowDwordOfZeroIsStillCharging) {
  // veil_fx.py stamps `now | 1`, which at a low dword of 0 or 1 reads as gone off (1). The port's stamp never does.
  const std::uint32_t state = wall::PointStartStamp(0);
  EXPECT_TRUE(wall::PointIsCharging(state));
  EXPECT_NE(state, wall::kPointGoneOff);
}

TEST(WallScriptPointState, NotStartedAndGoneOffAreNotCharging) {
  EXPECT_FALSE(wall::PointIsCharging(wall::kPointNotStarted));
  EXPECT_FALSE(wall::PointIsCharging(wall::kPointGoneOff));
  EXPECT_TRUE(wall::PointIsCharging(wall::PointStartStamp(kNow)));
  EXPECT_FALSE(wall::PointChargeDone(wall::kPointGoneOff, kNow + kPointDelay, kPointDelay));
}

TEST(WallScriptPointState, TheChargeIsDoneAtItsDelayAndNotBefore) {
  // kNow's low 20 bits are 0, so the stamp is exact; kPointDelay is a multiple of 4, so bit 1 of each later time is clear.
  const std::uint32_t state = wall::PointStartStamp(kNow);
  EXPECT_FALSE(wall::PointChargeDone(state, kNow + kPointDelay - 1, kPointDelay));
  EXPECT_TRUE(wall::PointChargeDone(state, kNow + kPointDelay, kPointDelay));
}

TEST(WallScriptPointState, TheElapsedTimeIsKeptAcrossTheWrapOfTheLowDword) {
  const std::uint32_t state = wall::PointStartStamp(kWrapStart);
  EXPECT_EQ(wall::PointElapsed(state, kWrapNow), kWrapElapsed);
  EXPECT_TRUE(wall::PointChargeDone(state, kWrapNow, kWrapElapsed));
  EXPECT_FALSE(wall::PointChargeDone(state, kWrapNow, kWrapElapsed + 1));
}

// --- the FX queue: the wall writes an entry, the shipping drain (nevr_ecfx::Drain) runs it -------------------------------

TEST(WallScriptFx, AQueuedEffectIsRunOnceByTheShippingDrainAndItsSlotIsFreed) {
  FakeQueue queue;
  ASSERT_EQ(wall::EnqueueWallFx(queue.words, kCtxA, kEntryA, ecfx::kBurst), wall::EnqueueResult::kQueued);
  EXPECT_EQ(queue.words[0], kCtxA);
  EXPECT_EQ(queue.words[1], kEntryA | static_cast<std::uint64_t>(ecfx::kBurst));
  const std::vector<Ran> ran = Drain(queue.words);
  ASSERT_EQ(ran.size(), 1u);
  EXPECT_EQ(ran[0].ctx, kCtxA);
  EXPECT_EQ(ran[0].fn, kEntryA);
  EXPECT_EQ(ran[0].kind, ecfx::kBurst);
  EXPECT_TRUE(queue.AllFree());
}

TEST(WallScriptFx, EveryKindIsStoredInTheLowTwoBitsAndRunAsItsKind) {
  for (int kind = 0; kind < kKindCount; ++kind) {
    FakeQueue queue;
    ASSERT_EQ(wall::EnqueueWallFx(queue.words, kCtxB, kEntryB, kind), wall::EnqueueResult::kQueued) << kind;
    EXPECT_EQ(queue.words[1], kEntryB | static_cast<std::uint64_t>(kind)) << kind;
    const std::vector<Ran> ran = Drain(queue.words);
    if (kind == ecfx::kBoom) {
      // The drain frees a boom unrun (the stun boom is left to the server, nevr_ecfx::Drain::Plan): its slot is still freed.
      EXPECT_TRUE(ran.empty());
      EXPECT_TRUE(queue.AllFree());
      continue;
    }
    ASSERT_EQ(ran.size(), 1u) << kind;
    EXPECT_EQ(ran[0].kind, kind);
    EXPECT_EQ(ran[0].fn, kEntryB);
  }
}

TEST(WallScriptFx, AMisalignedEntryIsRefusedAndNothingIsQueued) {
  FakeQueue queue;
  EXPECT_EQ(wall::EnqueueWallFx(queue.words, kCtxA, kMisalignedEntry, ecfx::kBurst), wall::EnqueueResult::kMisaligned);
  EXPECT_TRUE(queue.AllFree());
  EXPECT_TRUE(Drain(queue.words).empty());
}

TEST(WallScriptFx, AZeroEntryAndAZeroNodeAreRefusedAndNothingIsQueued) {
  FakeQueue queue;
  EXPECT_EQ(wall::EnqueueWallFx(queue.words, kCtxA, 0, ecfx::kCharge), wall::EnqueueResult::kNoEntry);
  EXPECT_EQ(wall::EnqueueWallFx(queue.words, 0, kEntryA, ecfx::kCharge), wall::EnqueueResult::kNoNode);
  EXPECT_TRUE(queue.AllFree());
}

TEST(WallScriptFx, AKindOutsideTheFourIsRefused) {
  FakeQueue queue;
  EXPECT_EQ(wall::EnqueueWallFx(queue.words, kCtxA, kEntryA, kKindCount), wall::EnqueueResult::kBadKind);
  EXPECT_EQ(wall::EnqueueWallFx(queue.words, kCtxA, kEntryA, -1), wall::EnqueueResult::kBadKind);
  EXPECT_TRUE(queue.AllFree());
}

TEST(WallScriptFx, ASeventhEffectFindsTheQueueFullAndIsDropped) {
  FakeQueue queue;
  for (int i = 0; i < ecfx::kSlots; ++i) {
    ASSERT_EQ(wall::EnqueueWallFx(queue.words, kCtxA + static_cast<std::uint64_t>(i), kEntryA, ecfx::kBoom),
              wall::EnqueueResult::kQueued)
        << i;
  }
  std::uint64_t before[2 * ecfx::kSlots];
  std::memcpy(before, queue.words, sizeof before);
  EXPECT_EQ(wall::EnqueueWallFx(queue.words, kCtxB, kEntryB, ecfx::kSound), wall::EnqueueResult::kFull);
  for (int i = 0; i < 2 * ecfx::kSlots; ++i) EXPECT_EQ(queue.words[i], before[i]) << i;
}

// --- the stock wall node bodies (runtime/combat/wall_script_nodes.h), host-tested on fakes -------------------------------
//
// Each fake keeps its own record in its own variables: the arguments it was given and the pin block, pin id and out
// pointer of each call (a shared variable would hide a mutant, trap 23c). The order of calls is one shared log, because
// the order is the claim. Nothing here reads the game's slots: every call target is a fake this file writes.

namespace nodes = nevr_combat::wall_script_nodes;

namespace {

constexpr std::int64_t kPendingOne = 1;                                        // D1 taken: a pending node
constexpr std::int64_t kPendingZero = 0;                                       // D1 boundary: not taken
constexpr std::int64_t kPendingMostNegative = std::numeric_limits<std::int64_t>::min();  // signed compare
constexpr std::int64_t kPullZero = 0;                                          // D2 boundary: not negative
constexpr std::int64_t kPullPositive = 5;                                      // D2 not taken
constexpr std::int64_t kPullNegative = -1;                                     // D2 taken
constexpr std::int64_t kPullFirst = 42;                                        // the Pull that ends a pending run
constexpr std::int64_t kPullSecond = 7;                                        // the second Pull of a read path
constexpr std::int64_t kPullSecondMostNegative = std::numeric_limits<std::int64_t>::min();
constexpr std::uint32_t kTestPinActor = 0xA1A10001u;                           // pin ids: distinct, so a swap shows
constexpr std::uint32_t kTestPinModel = 0xB2B20002u;
constexpr std::uint32_t kTestPinShow = 0xC3C30003u;
constexpr std::uint32_t kTestPinGamespace = 0xD4D40004u;
constexpr std::uint32_t kTestPinType = 0xE5E50005u;
constexpr std::uint32_t kTestPinComponent = 0xF6F60006u;
constexpr std::uint32_t kTestPinEnable = 0x17170007u;
constexpr std::uint64_t kTestSelfActor = 0x1122334455667788ULL;               // the actor's id, read through the chain
constexpr std::uint64_t kStockShowModelDefault = 0x38EE951A26FB816AULL;      // the stock store (listing 0x180006D62)
constexpr std::uint64_t kStockEnableTypeDefault = 0x5B8CC538E22AD937ULL;     // the stock store (listing 0x1800071CD)
constexpr std::int64_t kStockUnset = -1;                                       // the stock -1 stores
constexpr std::uint32_t kStockUnsetDword = 0xFFFFFFFFu;                        // the stock actor.index default
constexpr std::uint32_t kStockGenerationDefault = 0xFFFFu;                     // the stock actor.generation default
constexpr std::uint8_t kStockShowOn = 1;                                       // the stock show byte (listing 0x180006D78)
constexpr std::uint8_t kEnableOn = 1;
constexpr std::size_t kTwoPullCalls = 2;                                       // a read path calls Pull twice                                          // the stock enable byte (listing 0x1800071E9)

struct ReadRecord {
  std::size_t calls = 0;
  const void* pinBlock = nullptr;
  std::uint32_t pinId = 0;
  const void* out = nullptr;
  std::vector<std::uint8_t> bytesAtCall;  // the out buffer as the fake found it when called
  void Record(void* block, std::uint32_t id, void* dest, std::size_t size) {
    ++calls;
    pinBlock = block;
    pinId = id;
    out = dest;
    const auto* bytes = static_cast<const std::uint8_t*>(dest);
    bytesAtCall.assign(bytes, bytes + size);
  }
};

struct PullRecord {
  std::vector<std::int64_t> returns;  // one value per call, in order; the last one repeats
  std::size_t calls = 0;
  const void* ctx = nullptr;
  std::int32_t edx = -1;
  std::vector<const void*> ctxSeen;   // every call, in order (a mutant on the first call shows here)
  std::vector<std::int32_t> edxSeen;  // every call, in order
  std::int64_t Answer(const void* context, std::int32_t zero) {
    ctx = context;
    edx = zero;
    ctxSeen.push_back(context);
    edxSeen.push_back(zero);
    const std::size_t i = calls < returns.size() ? calls : returns.size() - 1;
    ++calls;
    return returns[i];
  }
};

std::vector<std::string> g_wallOrder;
PullRecord g_showPull;
ReadRecord g_showReadActor;
ReadRecord g_showReadModel;
ReadRecord g_showReadShow;
PullRecord g_enablePull;
ReadRecord g_enableReadActor;
ReadRecord g_enableReadGamespace;
ReadRecord g_enableReadType;
ReadRecord g_enableReadComponent;
ReadRecord g_enableReadEnable;

std::int64_t ShowPullThunk(nodes::ShowNodeContext* ctx, std::int32_t edx) {
  g_wallOrder.push_back("showPull");
  return g_showPull.Answer(ctx, edx);
}
void ShowReadActorThunk(void* block, std::uint32_t id, void* out) {
  g_wallOrder.push_back("showReadActor");
  g_showReadActor.Record(block, id, out, sizeof(nodes::ActorPin));
}
void ShowReadModelThunk(void* block, std::uint32_t id, void* out) {
  g_wallOrder.push_back("showReadModel");
  g_showReadModel.Record(block, id, out, sizeof(std::uint64_t));
}
void ShowReadShowThunk(void* block, std::uint32_t id, void* out) {
  g_wallOrder.push_back("showReadShow");
  g_showReadShow.Record(block, id, out, sizeof(std::uint8_t));
}

std::int64_t EnablePullThunk(nodes::EnableNodeContext* ctx, std::int32_t edx) {
  g_wallOrder.push_back("enablePull");
  return g_enablePull.Answer(ctx, edx);
}
void EnableReadActorThunk(void* block, std::uint32_t id, void* out) {
  g_wallOrder.push_back("enableReadActor");
  g_enableReadActor.Record(block, id, out, sizeof(std::uint64_t));
}
void EnableReadGamespaceThunk(void* block, std::uint32_t id, void* out) {
  g_wallOrder.push_back("enableReadGamespace");
  g_enableReadGamespace.Record(block, id, out, sizeof(std::uint64_t));
}
void EnableReadTypeThunk(void* block, std::uint32_t id, void* out) {
  g_wallOrder.push_back("enableReadType");
  g_enableReadType.Record(block, id, out, sizeof(std::uint64_t));
}
void EnableReadComponentThunk(void* block, std::uint32_t id, void* out) {
  g_wallOrder.push_back("enableReadComponent");
  g_enableReadComponent.Record(block, id, out, sizeof(std::uint64_t));
}
void EnableReadEnableThunk(void* block, std::uint32_t id, void* out) {
  g_wallOrder.push_back("enableReadEnable");
  g_enableReadEnable.Record(block, id, out, sizeof(std::uint8_t));
}

void ResetWallNodeFakes() {
  g_wallOrder.clear();
  g_showPull = PullRecord{};
  g_showReadActor = ReadRecord{};
  g_showReadModel = ReadRecord{};
  g_showReadShow = ReadRecord{};
  g_enablePull = PullRecord{};
  g_enableReadActor = ReadRecord{};
  g_enableReadGamespace = ReadRecord{};
  g_enableReadType = ReadRecord{};
  g_enableReadComponent = ReadRecord{};
  g_enableReadEnable = ReadRecord{};
}

nodes::ShowNodeSlots ShowSlots() {
  nodes::ShowNodeSlots slots{};
  slots.pull = &ShowPullThunk;
  slots.readActor = &ShowReadActorThunk;
  slots.readModel = &ShowReadModelThunk;
  slots.readShow = &ShowReadShowThunk;
  slots.pinActor = kTestPinActor;
  slots.pinModel = kTestPinModel;
  slots.pinShow = kTestPinShow;
  return slots;
}

nodes::EnableNodeSlots EnableSlots() {
  nodes::EnableNodeSlots slots{};
  slots.pull = &EnablePullThunk;
  slots.readActor = &EnableReadActorThunk;
  slots.readGamespace = &EnableReadGamespaceThunk;
  slots.readType = &EnableReadTypeThunk;
  slots.readComponent = &EnableReadComponentThunk;
  slots.readEnable = &EnableReadEnableThunk;
  slots.pinActor = kTestPinActor;
  slots.pinGamespace = kTestPinGamespace;
  slots.pinType = kTestPinType;
  slots.pinComponent = kTestPinComponent;
  slots.pinEnable = kTestPinEnable;
  return slots;
}

const std::vector<std::string> kShowReadsThenPull = {"showReadActor", "showReadModel", "showReadShow", "showPull"};
const std::vector<std::string> kEnableReadsThenPull = {"enableReadActor", "enableReadGamespace", "enableReadType",
                                                       "enableReadComponent", "enableReadEnable", "enablePull"};

}  // namespace

// --- the show node (FUN_180006D30): decisions D1 (pendingCount <= 0) and D2 (Pull >= 0) ---------------------------------

TEST(WallScriptNodes, ShowNodePendingPositiveSkipsTheFirstPullAndReadsThenPulls) {
  ResetWallNodeFakes();
  nodes::ShowNodeContext ctx{};
  char block = 0;
  ctx.pendingCount = kPendingOne;
  ctx.pinBlock = &block;
  g_showPull.returns = {kPullFirst};
  EXPECT_EQ(nodes::ShowModelNodeEvaluate(&ctx, ShowSlots()), kPullFirst);
  EXPECT_EQ(g_wallOrder, kShowReadsThenPull);
  EXPECT_EQ(g_showPull.calls, 1u);
  EXPECT_EQ(g_showPull.edxSeen, std::vector<std::int32_t>{0});
  EXPECT_EQ(g_showPull.ctx, static_cast<const void*>(&ctx));
  EXPECT_EQ(g_showPull.edx, 0);
}

TEST(WallScriptNodes, ShowNodePendingMostNegativeTakesThePullPathAndReadsNothing) {
  ResetWallNodeFakes();
  nodes::ShowNodeContext ctx{};
  ctx.pendingCount = kPendingMostNegative;
  g_showPull.returns = {kPullZero};
  EXPECT_EQ(nodes::ShowModelNodeEvaluate(&ctx, ShowSlots()), 0);
  EXPECT_EQ(g_wallOrder, std::vector<std::string>{"showPull"});
  EXPECT_EQ(g_showReadActor.calls + g_showReadModel.calls + g_showReadShow.calls, 0u);
}

TEST(WallScriptNodes, ShowNodePendingZeroTakesThePullPathAndReturnsZeroAtTheBoundary) {
  ResetWallNodeFakes();
  nodes::ShowNodeContext ctx{};
  ctx.pendingCount = kPendingZero;
  g_showPull.returns = {kPullZero};
  EXPECT_EQ(nodes::ShowModelNodeEvaluate(&ctx, ShowSlots()), 0);
  EXPECT_EQ(g_wallOrder, std::vector<std::string>{"showPull"});
  EXPECT_EQ(g_showPull.calls, 1u);
}

TEST(WallScriptNodes, ShowNodePullNotNegativeReturnsZeroNotThePullValueAndReadsNothing) {
  ResetWallNodeFakes();
  nodes::ShowNodeContext ctx{};
  ctx.pendingCount = kPendingZero;
  g_showPull.returns = {kPullPositive};
  EXPECT_EQ(nodes::ShowModelNodeEvaluate(&ctx, ShowSlots()), 0);
  EXPECT_EQ(g_wallOrder, std::vector<std::string>{"showPull"});
}

TEST(WallScriptNodes, ShowNodePullNegativeReadsThenReturnsTheSecondPull) {
  ResetWallNodeFakes();
  nodes::ShowNodeContext ctx{};
  char block = 0;
  ctx.pendingCount = kPendingZero;
  ctx.pinBlock = &block;
  g_showPull.returns = {kPullNegative, kPullSecond};
  EXPECT_EQ(nodes::ShowModelNodeEvaluate(&ctx, ShowSlots()), kPullSecond);
  std::vector<std::string> expected = {"showPull"};
  expected.insert(expected.end(), kShowReadsThenPull.begin(), kShowReadsThenPull.end());
  EXPECT_EQ(g_wallOrder, expected);
  EXPECT_EQ(g_showPull.calls, kTwoPullCalls);
  EXPECT_EQ(g_showPull.edx, 0);
  EXPECT_EQ(g_showPull.edxSeen, (std::vector<std::int32_t>{0, 0}));
}

TEST(WallScriptNodes, ShowNodeSecondPullIsReturnedUnchanged) {
  ResetWallNodeFakes();
  nodes::ShowNodeContext ctx{};
  ctx.pendingCount = kPendingZero;
  g_showPull.returns = {kPullNegative, kPullSecondMostNegative};
  EXPECT_EQ(nodes::ShowModelNodeEvaluate(&ctx, ShowSlots()), kPullSecondMostNegative);
}

TEST(WallScriptNodes, ShowNodeReadersGetThePinBlockAndTheirOwnPinId) {
  ResetWallNodeFakes();
  nodes::ShowNodeContext ctx{};
  char block = 0;
  ctx.pendingCount = kPendingOne;
  ctx.pinBlock = &block;
  g_showPull.returns = {kPullFirst};
  (void)nodes::ShowModelNodeEvaluate(&ctx, ShowSlots());
  EXPECT_EQ(g_showReadActor.pinBlock, static_cast<const void*>(&block));
  EXPECT_EQ(g_showReadActor.pinId, kTestPinActor);
  EXPECT_EQ(g_showReadModel.pinBlock, static_cast<const void*>(&block));
  EXPECT_EQ(g_showReadModel.pinId, kTestPinModel);
  EXPECT_EQ(g_showReadShow.pinBlock, static_cast<const void*>(&block));
  EXPECT_EQ(g_showReadShow.pinId, kTestPinShow);
}

TEST(WallScriptNodes, ShowNodeReadersSeeTheStockDefaultsWhenTheyAreCalled) {
  ResetWallNodeFakes();
  nodes::ShowNodeContext ctx{};
  char block = 0;
  ctx.pendingCount = kPendingOne;
  ctx.pinBlock = &block;
  g_showPull.returns = {kPullFirst};
  (void)nodes::ShowModelNodeEvaluate(&ctx, ShowSlots());
  ASSERT_EQ(g_showReadActor.bytesAtCall.size(), sizeof(nodes::ActorPin));
  nodes::ActorPin actor{};
  std::memcpy(&actor, g_showReadActor.bytesAtCall.data(), sizeof actor);
  EXPECT_EQ(actor.id, kStockUnset);
  EXPECT_EQ(actor.index, kStockUnsetDword);
  EXPECT_EQ(actor.generation, kStockGenerationDefault);
  EXPECT_EQ(actor.extra, kStockUnset);
  ASSERT_EQ(g_showReadModel.bytesAtCall.size(), sizeof(std::uint64_t));
  std::uint64_t model = 0;
  std::memcpy(&model, g_showReadModel.bytesAtCall.data(), sizeof model);
  EXPECT_EQ(model, kStockShowModelDefault);
  ASSERT_EQ(g_showReadShow.bytesAtCall.size(), sizeof(std::uint8_t));
  EXPECT_EQ(g_showReadShow.bytesAtCall[0], kStockShowOn);
}

// --- the physics node (FUN_180007190): the actor chain, then decisions D1 and D2 -----------------------------------------

TEST(WallScriptNodes, EnableNodePendingPositiveSkipsTheFirstPullAndReadsThenPulls) {
  ResetWallNodeFakes();
  nodes::EnableNodeContext ctx{};
  nodes::ActorContext actorCtx{};
  nodes::NodeOwner owner{};
  owner.actorCtx = &actorCtx;
  actorCtx.actorId = kTestSelfActor;
  ctx.owner = &owner;
  char block = 0;
  ctx.pendingCount = kPendingOne;
  ctx.pinBlock = &block;
  g_enablePull.returns = {kPullFirst};
  EXPECT_EQ(nodes::EnableComponentNodeEvaluate(&ctx, EnableSlots()), kPullFirst);
  EXPECT_EQ(g_wallOrder, kEnableReadsThenPull);
  EXPECT_EQ(g_enablePull.calls, 1u);
  EXPECT_EQ(g_enablePull.edxSeen, std::vector<std::int32_t>{0});
  EXPECT_EQ(g_enablePull.ctx, static_cast<const void*>(&ctx));
  EXPECT_EQ(g_enablePull.edx, 0);
}

TEST(WallScriptNodes, EnableNodePendingMostNegativeTakesThePullPathAndReadsNothing) {
  ResetWallNodeFakes();
  nodes::EnableNodeContext ctx{};
  nodes::ActorContext actorCtx{};
  nodes::NodeOwner owner{};
  owner.actorCtx = &actorCtx;
  ctx.owner = &owner;
  ctx.pendingCount = kPendingMostNegative;
  g_enablePull.returns = {kPullZero};
  EXPECT_EQ(nodes::EnableComponentNodeEvaluate(&ctx, EnableSlots()), 0);
  EXPECT_EQ(g_wallOrder, std::vector<std::string>{"enablePull"});
}

TEST(WallScriptNodes, EnableNodePendingZeroTakesThePullPathAndReturnsZeroAtTheBoundary) {
  ResetWallNodeFakes();
  nodes::EnableNodeContext ctx{};
  nodes::ActorContext actorCtx{};
  nodes::NodeOwner owner{};
  owner.actorCtx = &actorCtx;
  ctx.owner = &owner;
  ctx.pendingCount = kPendingZero;
  g_enablePull.returns = {kPullZero};
  EXPECT_EQ(nodes::EnableComponentNodeEvaluate(&ctx, EnableSlots()), 0);
  EXPECT_EQ(g_wallOrder, std::vector<std::string>{"enablePull"});
  EXPECT_EQ(g_enablePull.calls, 1u);
}

TEST(WallScriptNodes, EnableNodePullNotNegativeReturnsZeroNotThePullValueAndReadsNothing) {
  ResetWallNodeFakes();
  nodes::EnableNodeContext ctx{};
  nodes::ActorContext actorCtx{};
  nodes::NodeOwner owner{};
  owner.actorCtx = &actorCtx;
  ctx.owner = &owner;
  ctx.pendingCount = kPendingZero;
  g_enablePull.returns = {kPullPositive};
  EXPECT_EQ(nodes::EnableComponentNodeEvaluate(&ctx, EnableSlots()), 0);
  EXPECT_EQ(g_wallOrder, std::vector<std::string>{"enablePull"});
}

TEST(WallScriptNodes, EnableNodePullNegativeReadsThenReturnsTheSecondPull) {
  ResetWallNodeFakes();
  nodes::EnableNodeContext ctx{};
  nodes::ActorContext actorCtx{};
  nodes::NodeOwner owner{};
  owner.actorCtx = &actorCtx;
  ctx.owner = &owner;
  ctx.pendingCount = kPendingZero;
  g_enablePull.returns = {kPullNegative, kPullSecond};
  EXPECT_EQ(nodes::EnableComponentNodeEvaluate(&ctx, EnableSlots()), kPullSecond);
  std::vector<std::string> expected = {"enablePull"};
  expected.insert(expected.end(), kEnableReadsThenPull.begin(), kEnableReadsThenPull.end());
  EXPECT_EQ(g_wallOrder, expected);
  EXPECT_EQ(g_enablePull.calls, kTwoPullCalls);
  EXPECT_EQ(g_enablePull.edxSeen, (std::vector<std::int32_t>{0, 0}));
}

TEST(WallScriptNodes, EnableNodeSecondPullIsReturnedUnchanged) {
  ResetWallNodeFakes();
  nodes::EnableNodeContext ctx{};
  nodes::ActorContext actorCtx{};
  nodes::NodeOwner owner{};
  owner.actorCtx = &actorCtx;
  ctx.owner = &owner;
  ctx.pendingCount = kPendingZero;
  g_enablePull.returns = {kPullNegative, kPullSecondMostNegative};
  EXPECT_EQ(nodes::EnableComponentNodeEvaluate(&ctx, EnableSlots()), kPullSecondMostNegative);
}

TEST(WallScriptNodes, EnableNodeReadersSeeTheSelfActorAndTheStockDefaults) {
  ResetWallNodeFakes();
  nodes::EnableNodeContext ctx{};
  nodes::ActorContext actorCtx{};
  nodes::NodeOwner owner{};
  owner.actorCtx = &actorCtx;
  actorCtx.actorId = kTestSelfActor;
  ctx.owner = &owner;
  ctx.pendingCount = kPendingOne;
  g_enablePull.returns = {kPullFirst};
  (void)nodes::EnableComponentNodeEvaluate(&ctx, EnableSlots());
  ASSERT_EQ(g_enableReadActor.bytesAtCall.size(), sizeof(std::uint64_t));
  std::uint64_t actor = 0;
  std::memcpy(&actor, g_enableReadActor.bytesAtCall.data(), sizeof actor);
  EXPECT_EQ(actor, kTestSelfActor);
  std::uint64_t gamespace = 0;
  ASSERT_EQ(g_enableReadGamespace.bytesAtCall.size(), sizeof gamespace);
  std::memcpy(&gamespace, g_enableReadGamespace.bytesAtCall.data(), sizeof gamespace);
  EXPECT_EQ(gamespace, static_cast<std::uint64_t>(kStockUnset));
  std::uint64_t type = 0;
  ASSERT_EQ(g_enableReadType.bytesAtCall.size(), sizeof type);
  std::memcpy(&type, g_enableReadType.bytesAtCall.data(), sizeof type);
  EXPECT_EQ(type, kStockEnableTypeDefault);
  std::uint64_t component = 0;
  ASSERT_EQ(g_enableReadComponent.bytesAtCall.size(), sizeof component);
  std::memcpy(&component, g_enableReadComponent.bytesAtCall.data(), sizeof component);
  EXPECT_EQ(component, kStockEnableTypeDefault);
  ASSERT_EQ(g_enableReadEnable.bytesAtCall.size(), sizeof(std::uint8_t));
  EXPECT_EQ(g_enableReadEnable.bytesAtCall[0], kEnableOn);
}

TEST(WallScriptNodes, EnableNodeReadersGetThePinBlockAndTheirOwnPinId) {
  ResetWallNodeFakes();
  nodes::EnableNodeContext ctx{};
  nodes::ActorContext actorCtx{};
  nodes::NodeOwner owner{};
  owner.actorCtx = &actorCtx;
  ctx.owner = &owner;
  char block = 0;
  ctx.pendingCount = kPendingOne;
  ctx.pinBlock = &block;
  g_enablePull.returns = {kPullFirst};
  (void)nodes::EnableComponentNodeEvaluate(&ctx, EnableSlots());
  EXPECT_EQ(g_enableReadActor.pinBlock, static_cast<const void*>(&block));
  EXPECT_EQ(g_enableReadActor.pinId, kTestPinActor);
  EXPECT_EQ(g_enableReadGamespace.pinBlock, static_cast<const void*>(&block));
  EXPECT_EQ(g_enableReadGamespace.pinId, kTestPinGamespace);
  EXPECT_EQ(g_enableReadType.pinBlock, static_cast<const void*>(&block));
  EXPECT_EQ(g_enableReadType.pinId, kTestPinType);
  EXPECT_EQ(g_enableReadComponent.pinBlock, static_cast<const void*>(&block));
  EXPECT_EQ(g_enableReadComponent.pinId, kTestPinComponent);
  EXPECT_EQ(g_enableReadEnable.pinBlock, static_cast<const void*>(&block));
  EXPECT_EQ(g_enableReadEnable.pinId, kTestPinEnable);
}

// The stock node loads ctx->owner->actorCtx->actorId before its branch, so a null link faults on every path, the early
// return included (listing 0x1800071D6..0x1800071DA, before the jg at 0x1800071EE). Death tests: the fault is the claim.

TEST(WallScriptNodesDeathTest, EnableNodeNullOwnerFaultsEvenWhenTheEarlyReturnWouldBeTaken) {
  ResetWallNodeFakes();
  nodes::EnableNodeContext ctx{};
  ctx.owner = nullptr;
  ctx.pendingCount = kPendingZero;
  g_enablePull.returns = {kPullPositive};
  EXPECT_DEATH(nodes::EnableComponentNodeEvaluate(&ctx, EnableSlots()), "");
}

TEST(WallScriptNodesDeathTest, EnableNodeNullActorCtxFaultsEvenWhenTheEarlyReturnWouldBeTaken) {
  ResetWallNodeFakes();
  nodes::EnableNodeContext ctx{};
  nodes::NodeOwner owner{};
  owner.actorCtx = nullptr;
  ctx.owner = &owner;
  ctx.pendingCount = kPendingZero;
  g_enablePull.returns = {kPullPositive};
  EXPECT_DEATH(nodes::EnableComponentNodeEvaluate(&ctx, EnableSlots()), "");
}

// The node bodies' offsets and defaults are pinned to the stock listing's values here. The static_asserts in the header
// check the struct layout against the constants, and the constants build the structs, so they agree with each other
// whatever the constants say; only these comparisons tie them to the game (each value is read in wall_script_nodes.h).
TEST(WallScriptNodes, PinsMatchTheStockOffsetsAndDefaults) {
  constexpr std::size_t kStockPendingCount = 0x18;
  constexpr std::size_t kStockPinBlock = 0xB0;
  constexpr std::size_t kStockOwnerActorCtx = 0x68;
  constexpr std::size_t kStockActorId = 0x150;
  constexpr std::size_t kStockShowActor = 0x08;
  constexpr std::size_t kStockShowModel = 0x20;
  constexpr std::size_t kStockShowShow = 0x28;
  constexpr std::size_t kStockEnableActor = 0x08;
  constexpr std::size_t kStockEnableGamespace = 0x10;
  constexpr std::size_t kStockEnableType = 0x18;
  constexpr std::size_t kStockEnableComponent = 0x20;
  constexpr std::size_t kStockEnableEnable = 0x28;
  constexpr std::size_t kStockActorPinBytes = 0x18;
  EXPECT_EQ(nodes::kPendingCountOffset, kStockPendingCount);
  EXPECT_EQ(nodes::kPinBlockOffset, kStockPinBlock);
  EXPECT_EQ(nodes::kOwnerActorCtxOffset, kStockOwnerActorCtx);
  EXPECT_EQ(nodes::kActorIdOffset, kStockActorId);
  EXPECT_EQ(nodes::kShowActorOffset, kStockShowActor);
  EXPECT_EQ(nodes::kShowModelOffset, kStockShowModel);
  EXPECT_EQ(nodes::kShowShowOffset, kStockShowShow);
  EXPECT_EQ(nodes::kEnableActorOffset, kStockEnableActor);
  EXPECT_EQ(nodes::kEnableGamespaceOffset, kStockEnableGamespace);
  EXPECT_EQ(nodes::kEnableTypeOffset, kStockEnableType);
  EXPECT_EQ(nodes::kEnableComponentOffset, kStockEnableComponent);
  EXPECT_EQ(nodes::kEnableEnableOffset, kStockEnableEnable);
  EXPECT_EQ(nodes::kActorPinBytes, kStockActorPinBytes);
  EXPECT_EQ(nodes::kShowModelDefault, kStockShowModelDefault);
  EXPECT_EQ(nodes::kEnableTypeDefault, kStockEnableTypeDefault);
  EXPECT_EQ(nodes::kUnsetQword, kStockUnset);
  EXPECT_EQ(nodes::kUnsetDword, kStockUnsetDword);
  EXPECT_EQ(nodes::kActorGenerationDefault, kStockGenerationDefault);
  EXPECT_EQ(nodes::kShowOn, kStockShowOn);
  EXPECT_EQ(nodes::kEnableOn, kEnableOn);
  EXPECT_EQ(nodes::kEnableOff, 0);
}

// The entry thunk's reader: each call slot and pin id comes out of the loaded image at the RVA wall_script_nodes.h pins. The
// fakes below are distinct values, so a reader that names the wrong slot is caught here rather than in a match.
namespace {
std::int64_t ShowPullMarker(nodes::ShowNodeContext*, std::int32_t) { return 0; }
std::int64_t EnablePullMarker(nodes::EnableNodeContext*, std::int32_t) { return 0; }
void ShowPinMarker(void*, std::uint32_t, void*) {}
void EnablePinMarker(void*, std::uint32_t, void*) {}

void PutPointer(std::vector<std::uint8_t>& image, std::uint32_t rva, const void* pointer) {
  const std::uintptr_t value = reinterpret_cast<std::uintptr_t>(pointer);
  std::memcpy(image.data() + rva, &value, sizeof value);
}
void PutId(std::vector<std::uint8_t>& image, std::uint32_t rva, std::uint32_t id) {
  std::memcpy(image.data() + rva, &id, sizeof id);
}
}  // namespace

TEST(WallScriptNodes, ShowSlotsAreReadFromTheImageAtThePinnedRvAs) {
  constexpr std::size_t kImageBytes = 0x13000;  // covers every RVA the readers name
  std::vector<std::uint8_t> image(kImageBytes, 0);
  PutPointer(image, nodes::kShowPullSlotRva, reinterpret_cast<const void*>(reinterpret_cast<std::uintptr_t>(&ShowPullMarker)));
  PutPointer(image, nodes::kShowReadActorSlotRva, reinterpret_cast<const void*>(reinterpret_cast<std::uintptr_t>(&ShowPinMarker)));
  PutPointer(image, nodes::kShowReadModelSlotRva, reinterpret_cast<const void*>(reinterpret_cast<std::uintptr_t>(&ShowPinMarker)));
  PutPointer(image, nodes::kShowReadShowSlotRva, reinterpret_cast<const void*>(reinterpret_cast<std::uintptr_t>(&ShowPinMarker)));
  PutId(image, nodes::kShowPinActorRva, 11);
  PutId(image, nodes::kShowPinModelRva, 12);
  PutId(image, nodes::kShowPinShowRva, 13);

  const nodes::ShowNodeSlots slots = nodes::ShowSlotsFromImage(image.data());
  EXPECT_EQ(reinterpret_cast<const void*>(slots.pull), reinterpret_cast<const void*>(reinterpret_cast<std::uintptr_t>(&ShowPullMarker)));
  EXPECT_EQ(reinterpret_cast<const void*>(slots.readActor), reinterpret_cast<const void*>(reinterpret_cast<std::uintptr_t>(&ShowPinMarker)));
  EXPECT_EQ(reinterpret_cast<const void*>(slots.readModel), reinterpret_cast<const void*>(reinterpret_cast<std::uintptr_t>(&ShowPinMarker)));
  EXPECT_EQ(reinterpret_cast<const void*>(slots.readShow), reinterpret_cast<const void*>(reinterpret_cast<std::uintptr_t>(&ShowPinMarker)));
  EXPECT_EQ(slots.pinActor, 11u);
  EXPECT_EQ(slots.pinModel, 12u);
  EXPECT_EQ(slots.pinShow, 13u);
}

TEST(WallScriptNodes, EnableSlotsAreReadFromTheImageAtThePinnedRvAs) {
  constexpr std::size_t kImageBytes = 0x13000;
  std::vector<std::uint8_t> image(kImageBytes, 0);
  PutPointer(image, nodes::kEnablePullSlotRva, reinterpret_cast<const void*>(reinterpret_cast<std::uintptr_t>(&EnablePullMarker)));
  PutPointer(image, nodes::kEnableReadActorSlotRva, reinterpret_cast<const void*>(reinterpret_cast<std::uintptr_t>(&EnablePinMarker)));
  PutPointer(image, nodes::kEnableReadGamespaceSlotRva, reinterpret_cast<const void*>(reinterpret_cast<std::uintptr_t>(&EnablePinMarker)));
  PutPointer(image, nodes::kEnableReadTypeSlotRva, reinterpret_cast<const void*>(reinterpret_cast<std::uintptr_t>(&EnablePinMarker)));
  PutPointer(image, nodes::kEnableReadComponentSlotRva, reinterpret_cast<const void*>(reinterpret_cast<std::uintptr_t>(&EnablePinMarker)));
  PutPointer(image, nodes::kEnableReadEnableSlotRva, reinterpret_cast<const void*>(reinterpret_cast<std::uintptr_t>(&EnablePinMarker)));
  PutId(image, nodes::kEnablePinActorRva, 21);
  PutId(image, nodes::kEnablePinGamespaceRva, 22);
  PutId(image, nodes::kEnablePinTypeRva, 23);
  PutId(image, nodes::kEnablePinComponentRva, 24);
  PutId(image, nodes::kEnablePinEnableRva, 25);

  const nodes::EnableNodeSlots slots = nodes::EnableSlotsFromImage(image.data());
  EXPECT_EQ(reinterpret_cast<const void*>(slots.pull), reinterpret_cast<const void*>(reinterpret_cast<std::uintptr_t>(&EnablePullMarker)));
  EXPECT_EQ(reinterpret_cast<const void*>(slots.readActor), reinterpret_cast<const void*>(reinterpret_cast<std::uintptr_t>(&EnablePinMarker)));
  EXPECT_EQ(reinterpret_cast<const void*>(slots.readGamespace), reinterpret_cast<const void*>(reinterpret_cast<std::uintptr_t>(&EnablePinMarker)));
  EXPECT_EQ(reinterpret_cast<const void*>(slots.readType), reinterpret_cast<const void*>(reinterpret_cast<std::uintptr_t>(&EnablePinMarker)));
  EXPECT_EQ(reinterpret_cast<const void*>(slots.readComponent), reinterpret_cast<const void*>(reinterpret_cast<std::uintptr_t>(&EnablePinMarker)));
  EXPECT_EQ(reinterpret_cast<const void*>(slots.readEnable), reinterpret_cast<const void*>(reinterpret_cast<std::uintptr_t>(&EnablePinMarker)));
  EXPECT_EQ(slots.pinActor, 21u);
  EXPECT_EQ(slots.pinGamespace, 22u);
  EXPECT_EQ(slots.pinType, 23u);
  EXPECT_EQ(slots.pinComponent, 24u);
  EXPECT_EQ(slots.pinEnable, 25u);
}
