// Host test for the observe build's input sampler (#2875, seam B1; quest/sentinel/observe_sampler.h). What it pins:
//   Reads          every read stays inside its window (an offset one byte past either end is refused).
//   TornRead       a sample is stable only when the flag and the status word did not change; every single bit is tested.
//   Decode         the pose record's status, orientation and position, the input block's buttons and four analog values, each
//                  at its own offset with its own constant; the game-facing transform negates x and z.
//   Identity       the five pinned words: a wrong (or unreadable) word is named alone, the others still read as pinned.
//   Change         a float is logged on its first value, not for a difference of exactly its epsilon, and each float follows its own
//                  last logged value (none is skipped because another changed first); an integer is logged on any change.
//   Devices        an unbound device writes nothing, slot 31 is never written, a slot is logged only when it changed by more than
//                  the game's own threshold.
//   Budgets        the hand budget writes its lines and counts the rest; the count comes with the line that closes the window, and the
//                  window ends exactly at its length; the torn count is reported once a window has run.
//   Lines          every line parses as one JSON object, and the start line names its variant, identity, caps and offsets.
//   Install        a variant that is not observe installs nothing and looks at no library; a library that is not loaded, or whose
//                  build ID cannot be read, is refused with one Warning line.
//
// Built and run by `just test-quest-hooks`, with exceptions (the JSON parse), like observe_log_test.cpp. Plain main and QCHECK, as the
// other Quest host tests (quest/tests/test_check.h). Each case prints PASS or FAIL with its name; a case that throws is a FAIL with the
// exception's text. Every number other than 0 and 1 is a named constant (AGENTS.md "No magic numbers").

#include "quest/sentinel/observe_sampler.h"

#include <cmath>
#include <time.h>
#include <elf.h>
#include <sys/mman.h>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <exception>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "quest/sentinel/build_variant.h"
#include "quest/sentinel/got_hook.h"
#include "quest/sentinel/libr15_identity.h"
#include "quest/tests/test_check.h"

// The two liblog calls sentinel_log.cpp makes (its Emit is the production sink; this test replaces the sink). Stand-ins that only
// satisfy the link, as libr15_attach_step_test.cpp and crash_report_quest_test.cpp do.
extern "C" int __android_log_write(int, const char*, const char*) { return 1; }
extern "C" int __android_log_print(int, const char*, const char*, ...) { return 1; }

namespace {

namespace os = nevr_quest::observe_sampler;
namespace bv = nevr_quest::build_variant;
using Json = nlohmann::json;

// ---- fixture constants -------------------------------------------------------------------------------------------------------------------------
constexpr std::uint64_t kBase = 0x7000000000ULL;      // B, the fake load base of the identity fixture
constexpr std::uint64_t kNow = 1000;                   // the first pass's time, monotonic milliseconds
constexpr std::uint64_t kLaterMs = kNow + os::kSampleIntervalMs;
constexpr std::uint64_t kTwoIntervalsMs = 2 * os::kSampleIntervalMs;
constexpr std::uint64_t kSmallOrigin = 0x1000;         // a 16-byte window for the range test
constexpr std::size_t kSmallWindowBytes = 16;
constexpr std::size_t kWordBytes = 4;
constexpr std::size_t kWordsPerTable = 3;
constexpr std::size_t kTableBytes = kWordsPerTable * sizeof(std::uint64_t);
constexpr std::size_t kU64Bytes = sizeof(std::uint64_t);
constexpr std::size_t kBitCount = 32;
constexpr std::size_t kIndexX = 0;
constexpr std::size_t kIndexY = 1;
constexpr std::size_t kIndexZ = 2;
constexpr std::size_t kIndexW = 3;
constexpr std::size_t kStickX = 0;
constexpr std::size_t kStickY = 1;
constexpr std::size_t kHandZero = 0;
constexpr std::size_t kHandOne = 1;
constexpr std::size_t kLinesOfOneHand = 1;
constexpr std::size_t kLinesOfTwoHands = 2;
constexpr std::size_t kBoundDevices = 2;
constexpr std::size_t kSlotsLogged = os::kSlotCount - 1;  // every slot but kUnusedSlot
constexpr std::size_t kChangedSlot = 5;
constexpr std::size_t kNeighbourSlot = 6;
constexpr std::size_t kDeviceZero = 0;
constexpr std::size_t kDeviceOne = 1;
constexpr std::size_t kDeviceTwo = 2;
constexpr std::size_t kDeviceSetSize = os::kDeviceSetBytes;
constexpr std::size_t kFingerprintRow0 = 0;
constexpr std::size_t kFingerprintRow1 = 1;
constexpr std::size_t kFingerprintRow2 = 2;
constexpr std::size_t kFingerprintRow3 = 3;
constexpr std::size_t kFingerprintRow4 = 4;
constexpr std::uint32_t kSentinelWord = 0xdeadbeefU;
constexpr std::uint32_t kAllBits = 0xffffffffU;
constexpr std::uint32_t kOneBit = 1U;
constexpr std::uint32_t kStatusWord = 0x12345678U;
constexpr std::uint32_t kLeftStatus = 0x3U;
constexpr std::int32_t kLeftDeviceId = 7;
constexpr std::uint32_t kLeftButtons = 0x1U;
constexpr std::uint32_t kLeftAllButtons = 0x107U;    // three bits, not one
constexpr float kLeftPosX = 0.5f;
constexpr float kLeftPosY = 0.25f;
constexpr float kLeftPosZ = 0.125f;
constexpr float kLeftIndex = 0.5f;
constexpr float kLeftGrip = 0.25f;
constexpr float kLeftStickX = -0.5f;
constexpr float kLeftStickY = 0.75f;
constexpr float kRightPosX = 0.625f;
constexpr float kRightPosY = 0.125f;
constexpr float kRightPosZ = 0.875f;
constexpr float kRightIndex = 0.875f;
constexpr float kRightGrip = 0.0625f;
constexpr float kRightStickX = 0.125f;
constexpr float kRightStickY = -0.625f;
constexpr std::int32_t kRightDeviceId = 9;
constexpr std::uint32_t kRightButtons = 0x2U;
constexpr float kEpsilonProbe = 0x1p-12f;           // above kPoseEpsilon, below kAnalogEpsilon
constexpr std::size_t kFailedRows = 2;
constexpr std::uint64_t kPlainRowValue = 0x1234;
constexpr std::uint64_t kNullPointer = 0;
constexpr std::size_t kMappingBytes = 0x37d3000;    // the stock image's writable end, page-rounded: every window lies inside
constexpr std::size_t kPageBytes = 0x1000;
constexpr std::uint64_t kDeviceSetVaddr = 0x3000000;  // a place in the mapping no window uses
constexpr std::uint64_t kNoteVaddr = 0x100;
constexpr std::size_t kNoteNameBytes = 4;           // "GNU" and its NUL
constexpr std::size_t kBuildIdDescBytes = 20;       // a SHA-1 build ID
constexpr std::size_t kPhdrCount = 2;
constexpr std::size_t kPhdrLoad = 0;
constexpr std::size_t kPhdrNote = 1;
constexpr std::size_t kHexDigitsPerByte = 2;
constexpr unsigned kHexLetterOffset = 10;           // 'a' is ten
constexpr unsigned kNibbleBits = 4;
constexpr std::uint8_t kFlippedByte = 0x5aU;
constexpr std::uint32_t kWrongWord = 0x1234U;
constexpr std::size_t kMcMoveSteps = os::kMcLinesPerWindow + 2;  // device changes: the MC budget's window plus two
constexpr std::uint64_t kMillisPerSecondForTest = 1000;
constexpr std::size_t kWindowCount = 5;
constexpr std::uint64_t kNanosPerMilliForTest = 1000000;
constexpr float kRecordQuatX = 0.125f;
constexpr float kRecordQuatY = 0.25f;
constexpr float kRecordQuatZ = 0.5f;
constexpr float kRecordQuatW = 0.75f;
constexpr float kRecordPosX = 1.5f;
constexpr float kRecordPosY = 2.5f;
constexpr float kRecordPosZ = 3.5f;
constexpr float kBlockIndex = 0.375f;
constexpr float kBlockGrip = 0.625f;
constexpr float kBlockStickX = -0.25f;
constexpr float kBlockStickY = 0.5f;
constexpr float kNormedUp = 1.005f;                  // inside the norm tolerance
constexpr float kNormedOut = 1.02f;                  // outside it, above one
constexpr float kNormedLow = 0.9f;                   // outside it, below one
constexpr float kMoveStepPos = 0x1p-10f;             // a change well over kPoseEpsilon, exact in float
constexpr std::size_t kMoveSteps = 1202;             // passes: the hand budget plus hand 1's first value, and two over
constexpr std::uint64_t kSuppressedExpected = kMoveSteps + kLinesOfOneHand - os::kHandLinesPerWindow;
constexpr std::uint64_t kTornPasses = 2;             // torn samples in the torn test
constexpr std::uint64_t kOneLine = 1;
constexpr std::uint64_t kNoLines = 0;
constexpr std::int64_t kBoundKey = 0;
constexpr std::int64_t kOtherBoundKey = 1;
constexpr std::int64_t kHeldKey = 2;
constexpr float kSlotBase = 0.25f;
constexpr double kSlotStepUnits = 2.0;               // a change of two thresholds: logged
constexpr double kPoseStepUnits = 2.0;               // a change of two epsilons: logged
constexpr const char* kVariantName = "observe";
constexpr const char* kVersion = "5.17.0";
constexpr const char* kCommit = "0123abcd";
constexpr const char* kIdentity = "NEVR-BUILD 5.17.0 0123abcd";

// ---- image fixture ------------------------------------------------------------------------------------------------------------------------------

struct HandValues {
  std::int32_t tracked = 0;
  std::int32_t connected = 0;
  std::int32_t valid = 0;
  std::int32_t deviceId = 0;
  std::uint32_t status = 0;
  float quat[os::kQuatComponents] = {};
  float pos[os::kPosComponents] = {};
  std::uint32_t buttons = 0;
  float index = 0.0f;
  float grip = 0.0f;
  float stickX = 0.0f;
  float stickY = 0.0f;
};

HandValues LeftHand() {
  HandValues v;
  v.tracked = 1;
  v.connected = 1;
  v.valid = 1;
  v.deviceId = kLeftDeviceId;
  v.status = kLeftStatus;
  v.quat[kIndexW] = 1.0f;
  v.pos[kIndexX] = kLeftPosX;
  v.pos[kIndexY] = kLeftPosY;
  v.pos[kIndexZ] = kLeftPosZ;
  v.buttons = kLeftButtons;
  v.index = kLeftIndex;
  v.grip = kLeftGrip;
  v.stickX = kLeftStickX;
  v.stickY = kLeftStickY;
  return v;
}

HandValues RightHand() {
  HandValues v;
  v.tracked = 1;
  v.connected = 1;
  v.valid = 1;
  v.deviceId = kRightDeviceId;
  v.status = kLeftStatus;
  v.quat[kIndexW] = 1.0f;
  v.pos[kIndexX] = kRightPosX;
  v.pos[kIndexY] = kRightPosY;
  v.pos[kIndexZ] = kRightPosZ;
  v.buttons = kRightButtons;
  v.index = kRightIndex;
  v.grip = kRightGrip;
  v.stickX = kRightStickX;
  v.stickY = kRightStickY;
  return v;
}

// Writes one hand's words at their ELF addresses through `put(vaddr, value, width)`.
template <typename Put>
void WriteHandWith(Put put, std::size_t hand, const HandValues& v) {
  const std::int32_t tracked = v.tracked;
  const std::int32_t connected = v.connected;
  const std::int32_t valid = v.valid;
  const std::int32_t deviceId = v.deviceId;
  const std::uint64_t perHand = kWordBytes * static_cast<std::uint64_t>(hand);
  put(os::kTrackedVaddr + perHand, &tracked, kWordBytes);
  put(os::kConnectedVaddr + perHand, &connected, kWordBytes);
  put(os::kValidVaddr + perHand, &valid, kWordBytes);
  put(os::kDeviceIdVaddr + perHand, &deviceId, kWordBytes);
  const std::uint64_t record = os::kPoseVaddr + os::kPoseStride * static_cast<std::uint64_t>(hand);
  put(record + os::kPoseStatusOffset, &v.status, kWordBytes);
  put(record + os::kPoseQuatOffset, v.quat, sizeof v.quat);
  put(record + os::kPosePosOffset, v.pos, sizeof v.pos);
  const std::uint64_t block = os::kInputBlockVaddr + os::kBlockStride * static_cast<std::uint64_t>(hand);
  put(block + os::kBlockButtonsOffset, &v.buttons, kWordBytes);
  put(block + os::kBlockIndexOffset, &v.index, kWordBytes);
  put(block + os::kBlockGripOffset, &v.grip, kWordBytes);
  put(block + os::kBlockStickXOffset, &v.stickX, kWordBytes);
  put(block + os::kBlockStickYOffset, &v.stickY, kWordBytes);
}

struct ImageFixture {
  std::uint8_t bytes[os::kImageWindowBytes] = {};

  os::Window Window() { return os::Window{bytes, os::kImageWindowOrigin, os::kImageWindowBytes}; }
  void Put(std::uint64_t vaddr, const void* value, std::size_t width) {
    std::memcpy(bytes + (vaddr - os::kImageWindowOrigin), value, width);
  }
  void WriteHand(std::size_t hand, const HandValues& v) {
    WriteHandWith([this](std::uint64_t vaddr, const void* value, std::size_t width) { Put(vaddr, value, width); }, hand, v);
  }
};

// Captured lines: each with its level, in order.
struct Captured {
  std::string line;
  nevr_quest::LogLevel level;
};
std::vector<Captured> g_lines;

void Capture(const std::string& line, nevr_quest::LogLevel level) { g_lines.push_back(Captured{line, level}); }

std::size_t CountEvent(const char* event) {
  std::size_t count = 0;
  for (const Captured& c : g_lines) {
    if (Json::parse(c.line).at("event") == event) ++count;
  }
  return count;
}

Json NthEvent(const char* event, std::size_t n) {
  std::size_t seen = 0;
  for (const Captured& c : g_lines) {
    Json line = Json::parse(c.line);
    if (line.at("event") != event) continue;
    if (seen == n) return line;
    ++seen;
  }
  return Json();
}

Json FirstEvent(const char* event) { return NthEvent(event, 0); }

std::uint64_t MonotonicMsForTest() {
  timespec now{};
  clock_gettime(CLOCK_MONOTONIC, &now);
  return static_cast<std::uint64_t>(now.tv_sec) * kMillisPerSecondForTest +
         static_cast<std::uint64_t>(now.tv_nsec) / kNanosPerMilliForTest;
}

// Every float a test compares is exact (a dyadic fraction or a value written unchanged), so an equality test is the check.
bool Same(double a, double b) { return a == b; }

// ---- reads ------------------------------------------------------------------------------------------------------------------------------------------

void ReadsStayInsideTheirWindow() {
  std::uint8_t bytes[kSmallWindowBytes] = {};
  const os::Window window{bytes, kSmallOrigin, kSmallWindowBytes};
  // From one byte below the first word to the window's end: a read is accepted exactly when its four bytes are inside.
  for (std::uint64_t v = kSmallOrigin - 1; v <= kSmallOrigin + kSmallWindowBytes; ++v) {
    const bool inside = v >= kSmallOrigin && v + kWordBytes <= kSmallOrigin + kSmallWindowBytes;
    std::uint32_t out = kSentinelWord;
    const bool got = os::ReadU32(window, v, &out);
    if (got != inside) std::fprintf(stderr, "read at 0x%llx: got %d, expected %d\n", static_cast<unsigned long long>(v), got, inside);
    QCHECK(got == inside);
    if (!inside) QCHECK(out == kSentinelWord);
  }
}

void ReadsOfEachWidthAreRangeChecked() {
  std::uint8_t bytes[kSmallWindowBytes] = {};
  const os::Window window{bytes, kSmallOrigin, kSmallWindowBytes};
  const std::uint64_t lastU64 = kSmallOrigin + kSmallWindowBytes - kU64Bytes;
  std::uint64_t out64 = 0;
  QCHECK(os::ReadU64(window, lastU64, &out64));
  QCHECK(!os::ReadU64(window, lastU64 + kOneLine, &out64));
  const std::uint64_t lastWord = kSmallOrigin + kSmallWindowBytes - kWordBytes;
  float out32 = 0.0f;
  QCHECK(os::ReadF32(window, lastWord, &out32));
  QCHECK(!os::ReadF32(window, lastWord + kOneLine, &out32));
  std::int64_t outI64 = 0;
  QCHECK(!os::ReadI64(window, kSmallOrigin - kOneLine, &outI64));
}

// ---- torn read ----------------------------------------------------------------------------------------------------------------------------------------

void TornReadGuardKeepsOnlyStableSamples() {
  os::RawHand raw;
  raw.trackedBefore = 1;
  raw.trackedAfter = 1;
  raw.statusBefore = kLeftStatus;
  raw.statusAfter = kLeftStatus;
  QCHECK(os::TornReadStable(raw));
  for (std::size_t bit = 0; bit < kBitCount; ++bit) {
    const std::uint32_t mask = kOneBit << bit;
    os::RawHand flag = raw;
    flag.trackedAfter = static_cast<std::int32_t>(static_cast<std::uint32_t>(raw.trackedBefore) ^ mask);
    if (os::TornReadStable(flag)) std::fprintf(stderr, "flag bit %zu changed, sample kept\n", bit);
    QCHECK(!os::TornReadStable(flag));
    os::RawHand status = raw;
    status.statusAfter = raw.statusBefore ^ mask;
    if (os::TornReadStable(status)) std::fprintf(stderr, "status bit %zu changed, sample kept\n", bit);
    QCHECK(!os::TornReadStable(status));
  }
  os::RawHand both = raw;
  both.trackedAfter = 0;
  both.statusAfter = kAllBits;
  QCHECK(!os::TornReadStable(both));
}

// ---- decode -----------------------------------------------------------------------------------------------------------------------------------------

void WriteRecord(os::RawHand* raw, std::uint32_t status, const float quat[os::kQuatComponents], const float pos[os::kPosComponents]) {
  std::memcpy(raw->record + os::kPoseStatusOffset, &status, kWordBytes);
  std::memcpy(raw->record + os::kPoseQuatOffset, quat, os::kQuatComponents * kWordBytes);
  std::memcpy(raw->record + os::kPosePosOffset, pos, os::kPosComponents * kWordBytes);
}

void WriteBlock(os::RawHand* raw, std::uint32_t buttons, float index, float grip, float stickX, float stickY) {
  std::memcpy(raw->block + os::kBlockButtonsOffset, &buttons, kWordBytes);
  std::memcpy(raw->block + os::kBlockIndexOffset, &index, kWordBytes);
  std::memcpy(raw->block + os::kBlockGripOffset, &grip, kWordBytes);
  std::memcpy(raw->block + os::kBlockStickXOffset, &stickX, kWordBytes);
  std::memcpy(raw->block + os::kBlockStickYOffset, &stickY, kWordBytes);
}

void PoseRecordDecodesEveryField() {
  const float quat[os::kQuatComponents] = {kRecordQuatX, kRecordQuatY, kRecordQuatZ, kRecordQuatW};
  const float pos[os::kPosComponents] = {kRecordPosX, kRecordPosY, kRecordPosZ};
  os::RawHand raw;
  raw.trackedBefore = 1;
  raw.trackedAfter = 1;
  raw.statusBefore = kStatusWord;
  raw.statusAfter = kStatusWord;
  WriteRecord(&raw, kStatusWord, quat, pos);
  const os::HandSample s = os::DecodeHand(raw);
  QCHECK(s.status == kStatusWord);
  QCHECK(s.tracked == 1);
  for (std::size_t i = 0; i < os::kQuatComponents; ++i) QCHECK(Same(s.quat[i], quat[i]));
  for (std::size_t i = 0; i < os::kPosComponents; ++i) QCHECK(Same(s.pos[i], pos[i]));
}

void EveryStatusBitIsDecoded() {
  const float quat[os::kQuatComponents] = {};
  const float pos[os::kPosComponents] = {};
  for (std::size_t bit = 0; bit < kBitCount; ++bit) {
    const std::uint32_t word = kOneBit << bit;
    os::RawHand raw;
    raw.trackedBefore = 1;
    raw.trackedAfter = 1;
    raw.statusBefore = word;
    raw.statusAfter = word;
    WriteRecord(&raw, word, quat, pos);
    const os::HandSample s = os::DecodeHand(raw);
    if (s.status != word) std::fprintf(stderr, "status bit %zu decoded as 0x%x\n", bit, s.status);
    QCHECK(s.status == word);
  }
}

void InputBlockDecodesItsFieldsAtTheirOffsets() {
  const float quat[os::kQuatComponents] = {};
  const float pos[os::kPosComponents] = {};
  os::RawHand raw;
  raw.trackedBefore = 1;
  raw.trackedAfter = 1;
  WriteRecord(&raw, 0, quat, pos);
  WriteBlock(&raw, kLeftAllButtons, kBlockIndex, kBlockGrip, kBlockStickX, kBlockStickY);
  const os::HandSample s = os::DecodeHand(raw);
  QCHECK(s.buttons == kLeftAllButtons);
  QCHECK(Same(s.index, kBlockIndex));
  QCHECK(Same(s.grip, kBlockGrip));
  QCHECK(Same(s.stickX, kBlockStickX));
  QCHECK(Same(s.stickY, kBlockStickY));
  // The layout's own ends: the last block field ends at the block's read, and the record's position ends at the record's read.
  QCHECK(os::kBlockStickYOffset + kWordBytes == os::kBlockReadBytes);
  QCHECK(os::kPosePosOffset + os::kPosComponents * kWordBytes == os::kPoseReadBytes);
}

void EveryButtonBitIsDecoded() {
  const float quat[os::kQuatComponents] = {};
  const float pos[os::kPosComponents] = {};
  for (std::size_t bit = 0; bit < kBitCount; ++bit) {
    const std::uint32_t word = kOneBit << bit;
    os::RawHand raw;
    raw.trackedBefore = 1;
    raw.trackedAfter = 1;
    WriteRecord(&raw, 0, quat, pos);
    WriteBlock(&raw, word, 0.0f, 0.0f, 0.0f, 0.0f);
    const os::HandSample s = os::DecodeHand(raw);
    if (s.buttons != word) std::fprintf(stderr, "button bit %zu decoded as 0x%x\n", bit, s.buttons);
    QCHECK(s.buttons == word);
  }
}

void GameFacingNegatesXAndZ() {
  os::HandSample s;
  s.quat[kIndexX] = kRecordQuatX;
  s.quat[kIndexY] = kRecordQuatY;
  s.quat[kIndexZ] = kRecordQuatZ;
  s.quat[kIndexW] = kRecordQuatW;
  s.pos[kIndexX] = kRecordPosX;
  s.pos[kIndexY] = kRecordPosY;
  s.pos[kIndexZ] = kRecordPosZ;
  float pos[os::kPosComponents] = {};
  float quat[os::kQuatComponents] = {};
  os::GameFacing(s, pos, quat);
  QCHECK(Same(pos[kIndexX], -kRecordPosX));
  QCHECK(Same(pos[kIndexY], kRecordPosY));
  QCHECK(Same(pos[kIndexZ], -kRecordPosZ));
  QCHECK(Same(quat[kIndexX], -kRecordQuatX));
  QCHECK(Same(quat[kIndexY], kRecordQuatY));
  QCHECK(Same(quat[kIndexZ], -kRecordQuatZ));
  QCHECK(Same(quat[kIndexW], kRecordQuatW));
}

void QuatNormOkAcceptsTheToleranceAndNoMore() {
  const float unit[os::kQuatComponents] = {0.0f, 0.0f, 0.0f, 1.0f};
  QCHECK(os::QuatNormOk(unit));
  const float up[os::kQuatComponents] = {kNormedUp, 0.0f, 0.0f, 0.0f};
  QCHECK(os::QuatNormOk(up));
  const float out[os::kQuatComponents] = {kNormedOut, 0.0f, 0.0f, 0.0f};
  QCHECK(!os::QuatNormOk(out));
  const float low[os::kQuatComponents] = {kNormedLow, 0.0f, 0.0f, 0.0f};
  QCHECK(!os::QuatNormOk(low));
  const float zero[os::kQuatComponents] = {0.0f, 0.0f, 0.0f, 0.0f};
  QCHECK(!os::QuatNormOk(zero));
}

// ---- identity words -------------------------------------------------------------------------------------------------------------------------------------

struct IdentityFixture {
  std::uint8_t codeA[kWordBytes] = {};
  std::uint8_t codeB[kWordBytes] = {};
  std::uint8_t table[kTableBytes] = {};

  void Fill() {
    const std::uint32_t a = os::kExpectedCodeA;
    const std::uint32_t b = os::kExpectedCodeB;
    const std::uint64_t t0 = kBase + os::kExpectedPoseA;
    const std::uint64_t t1 = kBase + os::kExpectedPoseB;
    const std::uint64_t t2 = kBase + os::kExpectedPoseC;
    std::memcpy(codeA, &a, sizeof a);
    std::memcpy(codeB, &b, sizeof b);
    std::memcpy(table, &t0, kU64Bytes);
    std::memcpy(table + kU64Bytes, &t1, kU64Bytes);
    std::memcpy(table + 2 * kU64Bytes, &t2, kU64Bytes);
  }
  void Read(os::FingerprintRead (&rows)[os::kFingerprintCount], bool codeAReadable = true) {
    const os::Window wa = codeAReadable ? os::Window{codeA, os::kFingerprintCodeA, kWordBytes} : os::Window{};
    const os::Window wb{codeB, os::kFingerprintCodeB, kWordBytes};
    const os::Window wt{table, os::kFingerprintTable, kTableBytes};
    os::ReadFingerprints(wa, wb, wt, kBase, rows);
  }
};

void FingerprintsHoldOnlyWhenEveryPinnedWordMatches() {
  IdentityFixture fx;
  fx.Fill();
  os::FingerprintRead rows[os::kFingerprintCount];
  fx.Read(rows);
  for (std::size_t i = 0; i < os::kFingerprintCount; ++i) {
    if (!rows[i].ok) {
      std::fprintf(stderr, "row %zu (%s) not ok: actual 0x%llx expected 0x%llx\n", i, rows[i].name,
                   static_cast<unsigned long long>(rows[i].actual), static_cast<unsigned long long>(rows[i].expected));
    }
    QCHECK(rows[i].ok);
    QCHECK(rows[i].readable);
  }
  QCHECK(rows[kFingerprintRow2].expected == kBase + os::kExpectedPoseA);
  QCHECK(rows[kFingerprintRow3].expected == kBase + os::kExpectedPoseB);
  QCHECK(rows[kFingerprintRow4].expected == kBase + os::kExpectedPoseC);
  QCHECK(rows[kFingerprintRow0].vaddr == os::kFingerprintCodeA);
  QCHECK(rows[kFingerprintRow1].vaddr == os::kFingerprintCodeB);

  // Each word corrupted alone: that row fails and only that row.
  for (std::size_t wrong = 0; wrong < os::kFingerprintCount; ++wrong) {
    IdentityFixture bad;
    bad.Fill();
    std::uint8_t* at = wrong == kFingerprintRow0   ? bad.codeA
                       : wrong == kFingerprintRow1 ? bad.codeB
                                                   : bad.table + (wrong - kFingerprintRow2) * kU64Bytes;
    at[0] ^= 1U;
    os::FingerprintRead badRows[os::kFingerprintCount];
    bad.Read(badRows);
    for (std::size_t i = 0; i < os::kFingerprintCount; ++i) {
      if (i == wrong) {
        if (badRows[i].ok) std::fprintf(stderr, "corrupted row %zu still ok\n", i);
        QCHECK(!badRows[i].ok);
        QCHECK(badRows[i].actual != badRows[i].expected);
      } else {
        if (!badRows[i].ok) std::fprintf(stderr, "row %zu failed with row %zu corrupted\n", i, wrong);
        QCHECK(badRows[i].ok);
      }
    }
  }
}

void AnUnreadableWordIsNamedAsUnreadable() {
  IdentityFixture fx;
  fx.Fill();
  os::FingerprintRead rows[os::kFingerprintCount];
  fx.Read(rows, /*codeAReadable=*/false);
  QCHECK(!rows[kFingerprintRow0].readable);
  QCHECK(!rows[kFingerprintRow0].ok);
  QCHECK(rows[kFingerprintRow1].readable);
  QCHECK(rows[kFingerprintRow1].ok);
}

// ---- the sampler: changes -----------------------------------------------------------------------------------------------------------------

void SamplerWritesAChangedHandOnceAndNotAgain() {
  g_lines.clear();
  ImageFixture img;
  img.WriteHand(kHandZero, LeftHand());
  img.WriteHand(kHandOne, HandValues{});
  os::Sampler sampler;
  QCHECK(sampler.Pass(img.Window(), nullptr, kNow, Capture) == kLinesOfTwoHands);  // both hands' first values
  QCHECK(sampler.Pass(img.Window(), nullptr, kLaterMs, Capture) == kNoLines);      // nothing changed
  // A difference of exactly kPoseEpsilon is not a change: 0.5 + 2^-13 is exact in float and double.
  HandValues moved = LeftHand();
  moved.pos[kIndexX] = kLeftPosX + static_cast<float>(os::kPoseEpsilon);
  img.WriteHand(kHandZero, moved);
  QCHECK(sampler.Pass(img.Window(), nullptr, kLaterMs + os::kSampleIntervalMs, Capture) == kNoLines);
  // Twice the epsilon is.
  moved.pos[kIndexX] = kLeftPosX + static_cast<float>(kPoseStepUnits * os::kPoseEpsilon);
  img.WriteHand(kHandZero, moved);
  QCHECK(sampler.Pass(img.Window(), nullptr, kLaterMs + kTwoIntervalsMs, Capture) == kLinesOfOneHand);
  QCHECK(CountEvent("observe_hand") == kLinesOfTwoHands + kLinesOfOneHand);
  for (const Captured& c : g_lines) QCHECK(c.level == nevr_quest::LogLevel::kInfo);
}

void EveryFloatFollowsItsOwnLastValue() {
  // Pass 2 changes two floats at once (position x and the index trigger). If a filter after the first changed one were skipped,
  // its last value would stay stale, and pass 3 (which repeats pass 2) would log it again.
  g_lines.clear();
  ImageFixture img;
  HandValues first = LeftHand();
  first.pos[kIndexX] = 0.0f;
  first.index = 0.0f;
  img.WriteHand(kHandZero, first);
  img.WriteHand(kHandOne, HandValues{});
  os::Sampler sampler;
  QCHECK(sampler.Pass(img.Window(), nullptr, kNow, Capture) == kLinesOfTwoHands);
  HandValues second = LeftHand();
  second.pos[kIndexX] = 1.0f;
  second.index = kLeftIndex;
  img.WriteHand(kHandZero, second);
  QCHECK(sampler.Pass(img.Window(), nullptr, kLaterMs, Capture) == kLinesOfOneHand);
  QCHECK(sampler.Pass(img.Window(), nullptr, kLaterMs + os::kSampleIntervalMs, Capture) == kNoLines);
}

void IntegerChangeWritesALineRegardlessOfEpsilon() {
  g_lines.clear();
  ImageFixture img;
  img.WriteHand(kHandZero, LeftHand());
  img.WriteHand(kHandOne, HandValues{});
  os::Sampler sampler;
  QCHECK(sampler.Pass(img.Window(), nullptr, kNow, Capture) == kLinesOfTwoHands);
  HandValues untracked = LeftHand();
  untracked.tracked = 0;
  img.WriteHand(kHandZero, untracked);
  QCHECK(sampler.Pass(img.Window(), nullptr, kLaterMs, Capture) == kLinesOfOneHand);
  const Json line = NthEvent("observe_hand", 2);
  QCHECK(line.at("hand") == "left");
  QCHECK(line.at("tracked") == 0);
}

void TornSampleWritesNothingAndIsReported() {
  g_lines.clear();
  os::Sampler sampler;
  os::RawHand torn;
  torn.trackedBefore = 1;
  torn.trackedAfter = 0;  // the flag changed between its reads
  os::RawHand stable;
  stable.trackedBefore = 0;
  stable.trackedAfter = 0;
  stable.statusBefore = 0;
  stable.statusAfter = 0;
  const os::RawHand hands[os::kHands] = {torn, stable};
  QCHECK(sampler.PassRaw(hands, nullptr, kNow, Capture) == kLinesOfOneHand);  // hand 1's first value only
  QCHECK(sampler.TornSamplesForTest() == kTornPasses - kOneLine);
  QCHECK(sampler.PassRaw(hands, nullptr, kLaterMs, Capture) == kNoLines);
  QCHECK(sampler.TornSamplesForTest() == kTornPasses);
  QCHECK(sampler.Flush(kNow - kOneLine, Capture) == kNoLines);  // a clock that went back reports nothing
  // Not yet a window: nothing reported. A window later: one line with the count, and the count is taken.
  QCHECK(sampler.Flush(kNow + os::kLineWindowMs - kOneLine, Capture) == kNoLines);
  QCHECK(CountEvent("observe_torn") == 0);
  QCHECK(sampler.Flush(kNow + os::kLineWindowMs, Capture) == kLinesOfOneHand);
  const Json line = FirstEvent("observe_torn");
  QCHECK(line.at("count") == kTornPasses);
  QCHECK(line.at("window_ms") == os::kLineWindowMs);
  QCHECK(sampler.TornSamplesForTest() == 0);
}

// ---- the sampler: budgets ------------------------------------------------------------------------------------------------------------------------

void HandBudgetWritesItsLinesAndCountsTheRest() {
  g_lines.clear();
  os::Sampler sampler;
  ImageFixture img;
  img.WriteHand(kHandOne, HandValues{});
  std::size_t written = 0;
  // One line a pass from hand 0 (its position moves by a step each pass), plus hand 1's first value on the first pass.
  for (std::size_t i = 0; i < kMoveSteps; ++i) {
    HandValues v = LeftHand();
    v.pos[kIndexX] = kLeftPosX + static_cast<float>(i) * kMoveStepPos;
    img.WriteHand(kHandZero, v);
    written += sampler.Pass(img.Window(), nullptr, kNow + i, Capture);
  }
  QCHECK(written == os::kHandLinesPerWindow);
  QCHECK(CountEvent("observe_hand") == os::kHandLinesPerWindow);
  // The window opened at kNow: it has not ended one millisecond before its length, and it has when it is exactly that long.
  QCHECK(sampler.Flush(kNow + os::kLineWindowMs - kOneLine, Capture) == kNoLines);
  QCHECK(sampler.Flush(kNow + os::kLineWindowMs, Capture) == kOneLine);
  const Json count = FirstEvent("observe_suppressed");
  QCHECK(count.at("kind") == "hand");
  QCHECK(count.at("count") == kSuppressedExpected);
  QCHECK(count.at("window_ms") == os::kLineWindowMs);
  QCHECK(CountEvent("observe_suppressed") == kOneLine);
}

void AChangeAfterTheWindowCarriesItsCount() {
  g_lines.clear();
  os::Sampler sampler;
  ImageFixture img;
  img.WriteHand(kHandOne, HandValues{});
  for (std::size_t i = 0; i < kMoveSteps; ++i) {
    HandValues v = LeftHand();
    v.pos[kIndexX] = kLeftPosX + static_cast<float>(i) * kMoveStepPos;
    img.WriteHand(kHandZero, v);
    sampler.Pass(img.Window(), nullptr, kNow + i, Capture);
  }
  g_lines.clear();
  HandValues moved = LeftHand();
  moved.pos[kIndexX] = kLeftPosX + static_cast<float>(kMoveSteps) * kMoveStepPos;
  img.WriteHand(kHandZero, moved);
  // The window ended (kLineWindowMs after kNow) and nothing flushed it: this change's line is admitted and carries the count first.
  QCHECK(sampler.Pass(img.Window(), nullptr, kNow + os::kLineWindowMs, Capture) == kLinesOfTwoHands);
  QCHECK(g_lines.size() == kLinesOfTwoHands);
  if (g_lines.size() == kLinesOfTwoHands) {
    const Json count = Json::parse(g_lines[0].line);
    QCHECK(count.at("event") == "observe_suppressed");
    QCHECK(count.at("kind") == "hand");
    QCHECK(count.at("count") == kSuppressedExpected);
    QCHECK(Json::parse(g_lines[1].line).at("event") == "observe_hand");
  }
}

// ---- the sampler: devices -------------------------------------------------------------------------------------------------------------------------

struct DeviceSet {
  std::uint8_t bytes[kDeviceSetSize] = {};
  // Every device starts unbound: zeroed memory would read as key 0, a bound index, and each unused device would log.
  DeviceSet() {
    for (std::size_t k = 0; k < os::kDeviceCount; ++k) SetKey(k, os::kUnboundKey);
  }
  os::Window Window() { return os::Window{bytes, 0, kDeviceSetSize}; }
  void Put(std::size_t device, std::uint64_t offset, const void* value, std::size_t width) {
    const std::uint64_t at = os::kDeviceBase + os::kDeviceStride * static_cast<std::uint64_t>(device) + offset;
    std::memcpy(bytes + at, value, width);
  }
  void SetKey(std::size_t device, std::int64_t key) { Put(device, os::kDeviceKeyOffset, &key, sizeof key); }
  void SetSlot(std::size_t device, std::size_t slot, float value) {
    Put(device, os::kDeviceSlotBase + kWordBytes * static_cast<std::uint64_t>(slot), &value, kWordBytes);
  }
};

void DevicesLogOnlyBoundDevicesAndChangedSlots() {
  g_lines.clear();
  os::Sampler sampler;
  DeviceSet set;
  set.SetKey(kDeviceZero, kBoundKey);
  set.SetKey(kDeviceOne, os::kUnboundKey);
  set.SetKey(kDeviceTwo, kOtherBoundKey);
  for (std::size_t s = 0; s < os::kSlotCount; ++s) {
    const float value = kSlotBase * static_cast<float>(s + 1);
    set.SetSlot(kDeviceZero, s, value);
    set.SetSlot(kDeviceOne, s, value);
    set.SetSlot(kDeviceTwo, s, value);
  }
  const os::Window devices = set.Window();
  const os::RawHand hands[os::kHands] = {};
  // First pass: the two hands' first values, then the two bound devices (every slot but the unused one each); the unbound device
  // logs nothing.
  QCHECK(sampler.PassRaw(hands, &devices, kNow, Capture) == kLinesOfTwoHands + kBoundDevices);
  QCHECK(CountEvent("observe_mc") == kBoundDevices);
  const Json zero = NthEvent("observe_mc", 0);
  QCHECK(zero.at("device") == kDeviceZero);
  QCHECK(zero.at("key") == kBoundKey);
  QCHECK(zero.at("slots").size() == kSlotsLogged);
  QCHECK(zero.at("slots").contains("CVR::LeftAnalogStickX"));  // slot 6 (report section 4)
  QCHECK(Same(zero.at("slots").at("CVR::LeftAnalogStickX").get<double>(), kSlotBase * static_cast<float>(kNeighbourSlot + 1)));
  QCHECK(NthEvent("observe_mc", 1).at("device") == kDeviceTwo);

  // Slot 5 moves by twice the game's threshold, slot 6 by exactly it: only slot 5 is logged.
  set.SetSlot(kDeviceZero, kChangedSlot,
              kSlotBase * static_cast<float>(kChangedSlot + 1) + static_cast<float>(kSlotStepUnits * os::kSlotChangeEpsilon));
  set.SetSlot(kDeviceZero, kNeighbourSlot,
              kSlotBase * static_cast<float>(kNeighbourSlot + 1) + static_cast<float>(os::kSlotChangeEpsilon));
  const os::Window again = set.Window();
  QCHECK(sampler.PassRaw(hands, &again, kLaterMs, Capture) == kLinesOfOneHand);
  const Json moved = NthEvent("observe_mc", 2);
  QCHECK(moved.at("device") == kDeviceZero);
  QCHECK(moved.at("slots").size() == kLinesOfOneHand);
  QCHECK(moved.at("slots").contains("CVR::RightAnalogStickClick"));  // slot 5 (report section 4)

  // A device bound later logs every slot (it has no last value yet), and its key is what made it log.
  set.SetKey(kDeviceOne, kOtherBoundKey);
  const os::Window later = set.Window();
  QCHECK(sampler.PassRaw(hands, &later, kLaterMs + os::kSampleIntervalMs, Capture) == kLinesOfOneHand);
  const Json bound = NthEvent("observe_mc", 3);
  QCHECK(bound.at("device") == kDeviceOne);
  QCHECK(bound.at("key") == kOtherBoundKey);
  QCHECK(bound.at("slots").size() == kSlotsLogged);
}

void McBudgetWritesItsLinesAndCountsTheRest() {
  g_lines.clear();
  os::Sampler sampler;
  DeviceSet set;
  set.SetKey(kDeviceZero, kBoundKey);
  const os::RawHand hands[os::kHands] = {};
  std::size_t written = 0;
  for (std::size_t i = 0; i < kMcMoveSteps; ++i) {
    set.SetSlot(kDeviceZero, kChangedSlot, kSlotBase + static_cast<float>(i) * kMoveStepPos);
    const os::Window devices = set.Window();
    written += sampler.PassRaw(hands, &devices, kNow + i, Capture);
  }
  QCHECK(CountEvent("observe_mc") == os::kMcLinesPerWindow);
  QCHECK(written == os::kMcLinesPerWindow + kLinesOfTwoHands);  // the device budget, and the hands' first values
  QCHECK(sampler.Flush(kNow + os::kLineWindowMs, Capture) == kOneLine);
  const Json count = FirstEvent("observe_suppressed");
  QCHECK(count.at("kind") == "mc");
  QCHECK(count.at("count") == kMcMoveSteps - os::kMcLinesPerWindow);
}

// ---- lines -------------------------------------------------------------------------------------------------------------------------------------------------

void HandLineHasTheFieldsOfItsSample() {
  g_lines.clear();
  os::Sampler sampler;
  ImageFixture img;
  img.WriteHand(kHandZero, LeftHand());
  img.WriteHand(kHandOne, HandValues{});
  QCHECK(sampler.Pass(img.Window(), nullptr, kNow, Capture) == kLinesOfTwoHands);
  const Json line = FirstEvent("observe_hand");
  QCHECK(line.at("hand") == "left");
  QCHECK(line.at("t_ms") == kNow);
  QCHECK(line.at("tracked") == 1);
  QCHECK(line.at("connected") == 1);
  QCHECK(line.at("valid") == 1);
  QCHECK(line.at("devid") == kLeftDeviceId);
  QCHECK(line.at("status") == "0x00000003");
  QCHECK(line.at("quat_ok") == true);
  QCHECK(line.at("pos").size() == os::kPosComponents);
  QCHECK(line.at("rot").size() == os::kQuatComponents);
  QCHECK(Same(line.at("pos")[kIndexX].get<double>(), kLeftPosX));
  QCHECK(Same(line.at("rot")[kIndexW].get<double>(), 1.0));
  QCHECK(Same(line.at("game_pos")[kIndexX].get<double>(), -kLeftPosX));
  QCHECK(Same(line.at("game_pos")[kIndexZ].get<double>(), -kLeftPosZ));
  QCHECK(line.at("buttons") == "0x00000001");
  QCHECK(Same(line.at("index_trigger").get<double>(), kLeftIndex));
  QCHECK(Same(line.at("grip_trigger").get<double>(), kLeftGrip));
  QCHECK(line.at("stick").size() == os::kStickComponents);
  QCHECK(Same(line.at("stick")[kStickX].get<double>(), kLeftStickX));
  QCHECK(Same(line.at("stick")[kStickY].get<double>(), kLeftStickY));
}

void McLineHasItsDeviceKeyAndSlots() {
  g_lines.clear();
  os::Sampler sampler;
  DeviceSet set;
  set.SetKey(kDeviceZero, kHeldKey);
  set.SetSlot(kDeviceZero, kChangedSlot, kSlotBase);
  const os::Window devices = set.Window();
  const os::RawHand hands[os::kHands] = {};
  sampler.PassRaw(hands, &devices, kNow, Capture);
  const Json line = FirstEvent("observe_mc");
  QCHECK(line.at("t_ms") == kNow);
  QCHECK(line.at("device") == kDeviceZero);
  QCHECK(line.at("key") == kHeldKey);
  QCHECK(line.at("slots").is_object());
}

void EveryLineIsOneJsonObjectOnOneLine() {
  g_lines.clear();
  os::Sampler sampler;
  ImageFixture img;
  img.WriteHand(kHandZero, LeftHand());
  img.WriteHand(kHandOne, HandValues{});
  QCHECK(sampler.Pass(img.Window(), nullptr, kNow, Capture) == kLinesOfTwoHands);
  QCHECK(!g_lines.empty());
  for (const Captured& c : g_lines) {
    QCHECK(c.line.find('\n') == std::string::npos);
    const Json parsed = Json::parse(c.line);
    QCHECK(parsed.is_object());
    QCHECK(parsed.contains("event"));
  }
}

void StartLineNamesVariantIdentityCapsAndOffsets() {
  const Json start = Json::parse(os::StartLineText(bv::Variant::kObserve, kVersion, kCommit));
  QCHECK(start.at("event") == "observe_start");
  QCHECK(start.at("variant") == kVariantName);
  QCHECK(start.at("identity") == kIdentity);
  QCHECK(start.at("caps").is_object());
  QCHECK(start.at("sample_interval_ms") == os::kSampleIntervalMs);
  QCHECK(start.at("missed_short_press_limit_ms") == os::kMissedShortPressLimitMs);
  QCHECK(start.at("status") == "inferred");
  const Json offsets = start.at("source_offsets");
  QCHECK(offsets.at("buttons") == "+0x10");
  QCHECK(offsets.at("index_trigger") == "+0x24");
  QCHECK(offsets.at("grip_trigger") == "+0x28");
  QCHECK(offsets.at("stick_x") == "+0x34");
  QCHECK(offsets.at("stick_y") == "+0x38");
}

void FlushWithNothingOpenWritesNothing() {
  g_lines.clear();
  os::Sampler sampler;
  QCHECK(sampler.Flush(kNow, Capture) == kNoLines);
  QCHECK(sampler.Flush(kNow + os::kLineWindowMs, Capture) == kNoLines);
  QCHECK(g_lines.empty());
  // Positive control: a pass opens a window with two lines in it, and that window closing with nothing suppressed adds none.
  ImageFixture img;
  img.WriteHand(kHandZero, LeftHand());
  img.WriteHand(kHandOne, HandValues{});
  QCHECK(sampler.Pass(img.Window(), nullptr, kNow, Capture) == kLinesOfTwoHands);
  QCHECK(sampler.Flush(kNow + os::kLineWindowMs, Capture) == kNoLines);
  QCHECK(g_lines.size() == kLinesOfTwoHands);
}

void AnEmptyImageWritesNoHandLine() {
  g_lines.clear();
  os::Sampler sampler;
  ImageFixture img;
  img.WriteHand(kHandZero, LeftHand());
  img.WriteHand(kHandOne, HandValues{});
  QCHECK(sampler.Pass(img.Window(), nullptr, kNow, Capture) == kLinesOfTwoHands);  // the control: this image does write
  const os::Window empty{nullptr, os::kImageWindowOrigin, 0};
  QCHECK(sampler.Pass(empty, nullptr, kLaterMs, Capture) == kNoLines);
  QCHECK(g_lines.size() == kLinesOfTwoHands);
}

// ---- install ------------------------------------------------------------------------------------------------------------------------------------------------

int g_lookups = 0;

bool CountingLookup(const char*, sentinel::ElfImage*) {
  ++g_lookups;
  return false;
}

bool MissingLibraryLookup(const char*, sentinel::ElfImage*) { return false; }

bool HeaderlessImageLookup(const char*, sentinel::ElfImage* out) {
  out->base = kBase;
  out->phdr = nullptr;
  out->phnum = 0;
  return true;
}

void NonObserveVariantsInstallNothing() {
  const bv::Variant others[] = {bv::Variant::kNone, bv::Variant::kCombat, bv::Variant::kPerfProbe, bv::Variant::kArena};
  for (bv::Variant v : others) {
    g_lines.clear();
    g_lookups = 0;
    QCHECK(!os::InstallAt(&CountingLookup, v, kVersion, kCommit, Capture, false));
    QCHECK(g_lookups == 0);
    QCHECK(g_lines.empty());
  }
  // Positive control: the observe variant does look for the library and writes its start line, so the negatives above are not met by
  // a sampler that never runs.
  g_lines.clear();
  g_lookups = 0;
  QCHECK(!os::InstallAt(&CountingLookup, bv::Variant::kObserve, kVersion, kCommit, Capture, false));
  QCHECK(g_lookups == 1);
  QCHECK(FirstEvent("observe_start").at("variant") == kVariantName);
}

void AMissingLibraryIsRefusedWithAWarning() {
  g_lines.clear();
  QCHECK(!os::InstallAt(&MissingLibraryLookup, bv::Variant::kObserve, kVersion, kCommit, Capture, false));
  QCHECK(FirstEvent("observe_start").at("variant") == kVariantName);
  const Json refused = FirstEvent("observe_sampler");
  QCHECK(refused.at("result") == "refused");
  QCHECK(refused.at("reason") == "module_not_loaded");
  QCHECK(g_lines.back().level == nevr_quest::LogLevel::kWarn);
}

void AnUnreadableBuildIdIsRefusedWithTheExpectedWord() {
  g_lines.clear();
  QCHECK(!os::InstallAt(&HeaderlessImageLookup, bv::Variant::kObserve, kVersion, kCommit, Capture, false));
  const Json refused = FirstEvent("observe_sampler");
  QCHECK(refused.at("result") == "refused");
  QCHECK(refused.at("reason") == "build_id_unreadable");
  QCHECK(refused.at("expected") == sentinel::pinned::LibR15PatchedBuildId());
  QCHECK(g_lines.back().level == nevr_quest::LogLevel::kWarn);
}

// ---- the mapped library: a libr15-shaped image in our own address space (virtual pages, zero until written) --------------------------

// The image's bytes at their ELF addresses, a note carrying the patched build ID, and a device set. A page can be made unreadable
// (PROT_NONE) to test each window's own refusal. Unmapped on destruction.
struct MappedLibrary {
  std::uint8_t* base = nullptr;
  Elf64_Phdr phdr[kPhdrCount] = {};
  sentinel::ElfImage image;
  std::uint8_t* noteDesc = nullptr;

  MappedLibrary() {
    void* mapped = mmap(nullptr, kMappingBytes, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (mapped == MAP_FAILED) return;
    base = static_cast<std::uint8_t*>(mapped);
    const std::uint32_t a = os::kExpectedCodeA;
    const std::uint32_t b = os::kExpectedCodeB;
    Write(os::kFingerprintCodeA, &a, kWordBytes);
    Write(os::kFingerprintCodeB, &b, kWordBytes);
    const std::uint64_t pointers[kWordsPerTable] = {Address() + os::kExpectedPoseA, Address() + os::kExpectedPoseB,
                                                    Address() + os::kExpectedPoseC};
    for (std::size_t i = 0; i < kWordsPerTable; ++i) Write(os::kFingerprintTable + kU64Bytes * i, &pointers[i], kU64Bytes);
    auto put = [this](std::uint64_t vaddr, const void* value, std::size_t width) { Write(vaddr, value, width); };
    WriteHandWith(put, kHandZero, LeftHand());
    WriteHandWith(put, kHandOne, RightHand());
    SetDeviceSet(kDeviceSetVaddr);
    WriteNote();
    phdr[kPhdrLoad].p_type = PT_LOAD;
    phdr[kPhdrLoad].p_vaddr = 0;
    phdr[kPhdrLoad].p_memsz = kMappingBytes;
    phdr[kPhdrNote].p_type = PT_NOTE;
    phdr[kPhdrNote].p_vaddr = kNoteVaddr;
    phdr[kPhdrNote].p_memsz = sizeof(Elf64_Nhdr) + kNoteNameBytes + kBuildIdDescBytes;
    image.base = Address();
    image.phdr = phdr;
    image.phnum = kPhdrCount;
  }
  ~MappedLibrary() {
    if (base != nullptr) munmap(base, kMappingBytes);
  }
  MappedLibrary(const MappedLibrary&) = delete;
  MappedLibrary& operator=(const MappedLibrary&) = delete;

  std::uintptr_t Address() const { return reinterpret_cast<std::uintptr_t>(base); }
  void Write(std::uint64_t vaddr, const void* value, std::size_t width) { std::memcpy(base + vaddr, value, width); }
  void Protect(std::uint64_t vaddr, int prot) {
    const std::uintptr_t page = (Address() + vaddr) & ~static_cast<std::uintptr_t>(kPageBytes - 1);
    mprotect(reinterpret_cast<void*>(page), kPageBytes, prot);
  }
  void SetPointer(std::uint64_t value) { Write(os::kTPointerVaddr, &value, kU64Bytes); }
  void SetDeviceSet(std::uint64_t at) {
    SetPointer(Address() + at);
    for (std::size_t k = 0; k < os::kDeviceCount; ++k) {
      const std::int64_t key = k == kDeviceZero ? kBoundKey : os::kUnboundKey;
      Write(at + os::kDeviceBase + os::kDeviceStride * k + os::kDeviceKeyOffset, &key, sizeof key);
    }
    for (std::size_t s = 0; s < os::kSlotCount; ++s) {
      const float value = kSlotBase * static_cast<float>(s + 1);
      Write(at + os::kDeviceBase + os::kDeviceSlotBase + kWordBytes * s, &value, kWordBytes);
    }
  }
  void WriteNote() {
    const Elf64_Nhdr header{kNoteNameBytes, kBuildIdDescBytes, NT_GNU_BUILD_ID};
    Write(kNoteVaddr, &header, sizeof header);
    const char name[kNoteNameBytes] = {'G', 'N', 'U', '\0'};
    Write(kNoteVaddr + sizeof header, name, kNoteNameBytes);
    noteDesc = base + kNoteVaddr + sizeof header + kNoteNameBytes;
    const std::string id = sentinel::pinned::LibR15PatchedBuildId();
    for (std::size_t i = 0; i < kBuildIdDescBytes; ++i) {
      noteDesc[i] = static_cast<std::uint8_t>((Digit(id[i * kHexDigitsPerByte]) << kNibbleBits) | Digit(id[i * kHexDigitsPerByte + 1]));
    }
  }
  static unsigned Digit(char c) {
    if (c >= '0' && c <= '9') return static_cast<unsigned>(c - '0');
    return static_cast<unsigned>(c - 'a') + kHexLetterOffset;
  }
};

sentinel::ElfImage g_mapped;
bool MappedLookup(const char*, sentinel::ElfImage* out) {
  *out = g_mapped;
  return true;
}

void InstalledSamplerWritesItsLinesFromTheMappedImage() {
  g_lines.clear();
  MappedLibrary lib;
  QCHECK(lib.base != nullptr);
  if (lib.base == nullptr) return;
  g_mapped = lib.image;
  QCHECK(os::InstallAt(&MappedLookup, bv::Variant::kObserve, kVersion, kCommit, Capture, false));
  QCHECK(FirstEvent("observe_start").at("variant") == kVariantName);
  QCHECK(FirstEvent("observe_sampler").at("result") == "started");
  const std::uint64_t before = MonotonicMsForTest();
  QCHECK(os::PollOnceForTest() == kLinesOfTwoHands + kLinesOfOneHand);  // two hands and the bound device
  const std::uint64_t after = MonotonicMsForTest();
  const Json left = NthEvent("observe_hand", 0);
  QCHECK(left.at("t_ms").get<std::uint64_t>() >= before);
  QCHECK(left.at("t_ms").get<std::uint64_t>() <= after);
  QCHECK(left.at("hand") == "left");
  QCHECK(left.at("status") == "0x00000003");
  QCHECK(Same(left.at("pos")[kIndexX].get<double>(), kLeftPosX));
  const Json right = NthEvent("observe_hand", 1);
  QCHECK(right.at("hand") == "right");
  QCHECK(right.at("devid") == kRightDeviceId);
  QCHECK(right.at("buttons") == "0x00000002");
  QCHECK(Same(right.at("index_trigger").get<double>(), kRightIndex));
  const Json mc = FirstEvent("observe_mc");
  QCHECK(mc.at("device") == kDeviceZero);
  QCHECK(mc.at("key") == kBoundKey);
  QCHECK(Same(mc.at("slots").at("CVR::LeftAnalogStickX").get<double>(), kSlotBase * static_cast<float>(kNeighbourSlot + 1)));
}

void AFingerprintMismatchRefusesTheInstall() {
  g_lines.clear();
  MappedLibrary lib;
  if (lib.base == nullptr) return;
  const std::uint32_t wrong = kWrongWord;
  lib.Write(os::kFingerprintCodeB, &wrong, kWordBytes);
  g_mapped = lib.image;
  QCHECK(!os::InstallAt(&MappedLookup, bv::Variant::kObserve, kVersion, kCommit, Capture, false));
  const Json refused = FirstEvent("observe_sampler");
  QCHECK(refused.at("reason") == "fingerprint");
  QCHECK(refused.at("name") == "code B: the motion-controller store");
  QCHECK(refused.at("va") == "0x0000000002536688");
  QCHECK(refused.at("expected") == "0x00000000b914290b");
  QCHECK(refused.at("actual") == "0x0000000000001234");
  QCHECK(CountEvent("observe_sampler") == kLinesOfOneHand);  // the one failed row; the gate writes no second line
  QCHECK(g_lines.back().level == nevr_quest::LogLevel::kWarn);
}

void AMismatchedBuildIdRefusesTheInstall() {
  g_lines.clear();
  MappedLibrary lib;
  if (lib.base == nullptr) return;
  lib.noteDesc[0] = static_cast<std::uint8_t>(lib.noteDesc[0] ^ kFlippedByte);
  g_mapped = lib.image;
  QCHECK(!os::InstallAt(&MappedLookup, bv::Variant::kObserve, kVersion, kCommit, Capture, false));
  const Json refused = FirstEvent("observe_sampler");
  QCHECK(refused.at("reason") == "build_id_mismatch");
  QCHECK(refused.at("expected") == sentinel::pinned::LibR15PatchedBuildId());
  QCHECK(refused.at("actual").get<std::string>().size() == kBuildIdDescBytes * kHexDigitsPerByte);
  QCHECK(refused.at("actual") != refused.at("expected"));
}

void AWindowThatIsNotReadableRefusesTheInstall() {
  // Each window's own page made unreadable in turn: the install names it as not readable and starts nothing.
  const std::uint64_t pages[] = {os::kImageWindowOrigin, os::kTPointerVaddr, os::kFingerprintCodeA, os::kFingerprintCodeB,
                                 os::kFingerprintTable};
  for (std::uint64_t page : pages) {
    g_lines.clear();
    MappedLibrary lib;
    if (lib.base == nullptr) return;
    lib.Protect(page, PROT_NONE);
    g_mapped = lib.image;
    QCHECK(!os::InstallAt(&MappedLookup, bv::Variant::kObserve, kVersion, kCommit, Capture, false));
    QCHECK(FirstEvent("observe_sampler").at("reason") == "not_readable");
    lib.Protect(page, PROT_READ | PROT_WRITE);
  }
}

void AnUnreadableDeviceSetIsNotReadAndTheHandsStillAre() {
  g_lines.clear();
  MappedLibrary lib;
  if (lib.base == nullptr) return;
  g_mapped = lib.image;
  QCHECK(os::InstallAt(&MappedLookup, bv::Variant::kObserve, kVersion, kCommit, Capture, false));
  lib.Protect(kDeviceSetVaddr, PROT_NONE);
  QCHECK(os::PollOnceForTest() == kLinesOfTwoHands);
  QCHECK(CountEvent("observe_mc") == kNoLines);
  lib.Protect(kDeviceSetVaddr, PROT_READ | PROT_WRITE);
}

void ANullDeviceSetWritesNoMcLines() {
  g_lines.clear();
  MappedLibrary lib;
  if (lib.base == nullptr) return;
  lib.SetPointer(kNullPointer);
  g_mapped = lib.image;
  QCHECK(os::InstallAt(&MappedLookup, bv::Variant::kObserve, kVersion, kCommit, Capture, false));
  QCHECK(os::PollOnceForTest() == kLinesOfTwoHands);
  QCHECK(CountEvent("observe_mc") == kNoLines);
}

void FingerprintReporterWritesOneLinePerFailedRow() {
  g_lines.clear();
  os::FingerprintRead rows[os::kFingerprintCount];
  for (os::FingerprintRead& row : rows) {
    row.name = "pinned";
    row.readable = true;
    row.ok = true;
  }
  QCHECK(os::ReportFingerprints(rows, Capture) == kNoLines);
  QCHECK(g_lines.empty());
  rows[kFingerprintRow1].name = "row one";
  rows[kFingerprintRow1].vaddr = os::kFingerprintCodeB;
  rows[kFingerprintRow1].expected = os::kExpectedCodeB;
  rows[kFingerprintRow1].actual = kPlainRowValue;
  rows[kFingerprintRow1].ok = false;
  rows[kFingerprintRow3].name = "row three";
  rows[kFingerprintRow3].vaddr = os::kFingerprintTable;
  rows[kFingerprintRow3].readable = false;
  rows[kFingerprintRow3].ok = false;
  QCHECK(os::ReportFingerprints(rows, Capture) == kFailedRows);
  QCHECK(g_lines.size() == kFailedRows);
  const Json first = NthEvent("observe_sampler", 0);
  QCHECK(first.at("name") == "row one");
  QCHECK(first.at("expected") == "0x00000000b914290b");
  QCHECK(first.at("actual") == "0x0000000000001234");
  QCHECK(NthEvent("observe_sampler", 1).at("actual") == "unreadable");
  for (const Captured& c : g_lines) QCHECK(c.level == nevr_quest::LogLevel::kWarn);
}

void RightHandReadsItsOwnRecordAndBlock() {
  g_lines.clear();
  os::Sampler sampler;
  ImageFixture img;
  img.WriteHand(kHandZero, HandValues{});
  img.WriteHand(kHandOne, RightHand());
  QCHECK(sampler.Pass(img.Window(), nullptr, kNow, Capture) == kLinesOfTwoHands);
  const Json right = NthEvent("observe_hand", 1);
  QCHECK(right.at("hand") == "right");
  QCHECK(right.at("tracked") == 1);
  QCHECK(right.at("connected") == 1);
  QCHECK(right.at("valid") == 1);
  QCHECK(right.at("devid") == kRightDeviceId);
  QCHECK(Same(right.at("pos")[kIndexX].get<double>(), kRightPosX));
  QCHECK(Same(right.at("pos")[kIndexZ].get<double>(), kRightPosZ));
  QCHECK(right.at("buttons") == "0x00000002");
  QCHECK(Same(right.at("grip_trigger").get<double>(), kRightGrip));
  QCHECK(Same(right.at("stick")[kStickY].get<double>(), kRightStickY));
}

void AnUnreadableHandIsSkippedNotTorn() {
  g_lines.clear();
  os::Sampler sampler;
  os::RawHand hands[os::kHands];
  hands[kHandZero].readable = false;
  hands[kHandZero].trackedBefore = 1;
  hands[kHandZero].trackedAfter = 0;  // would be torn if it were read
  QCHECK(sampler.PassRaw(hands, nullptr, kNow, Capture) == kLinesOfOneHand);
  QCHECK(NthEvent("observe_hand", 0).at("hand") == "right");
  QCHECK(sampler.TornSamplesForTest() == kNoLines);
}

void EpsilonsFollowTheirKind() {
  // A pose float moves by kEpsilonProbe (above its epsilon): logged. An analog float moves by the same amount (below its epsilon): not.
  g_lines.clear();
  os::Sampler sampler;
  ImageFixture img;
  img.WriteHand(kHandZero, LeftHand());
  img.WriteHand(kHandOne, HandValues{});
  QCHECK(sampler.Pass(img.Window(), nullptr, kNow, Capture) == kLinesOfTwoHands);
  HandValues v = LeftHand();
  v.index = kLeftIndex + static_cast<float>(kEpsilonProbe);
  img.WriteHand(kHandZero, v);
  QCHECK(sampler.Pass(img.Window(), nullptr, kLaterMs, Capture) == kNoLines);
  v.pos[kIndexX] = kLeftPosX + static_cast<float>(kEpsilonProbe);
  img.WriteHand(kHandZero, v);
  QCHECK(sampler.Pass(img.Window(), nullptr, kLaterMs + os::kSampleIntervalMs, Capture) == kLinesOfOneHand);
  v.quat[kIndexW] = 1.0f - static_cast<float>(kEpsilonProbe);
  img.WriteHand(kHandZero, v);
  QCHECK(sampler.Pass(img.Window(), nullptr, kLaterMs + kTwoIntervalsMs, Capture) == kLinesOfOneHand);
}

void AKeyChangeLogsABoundDevice() {
  g_lines.clear();
  os::Sampler sampler;
  DeviceSet set;
  set.SetKey(kDeviceZero, kBoundKey);
  set.SetSlot(kDeviceZero, kChangedSlot, kSlotBase);
  const os::Window before = set.Window();
  const os::RawHand hands[os::kHands] = {};
  QCHECK(sampler.PassRaw(hands, &before, kNow, Capture) == kLinesOfTwoHands + kLinesOfOneHand);
  set.SetKey(kDeviceZero, kHeldKey);  // the key alone changes
  const os::Window after = set.Window();
  QCHECK(sampler.PassRaw(hands, &after, kLaterMs, Capture) == kLinesOfOneHand);
  const Json line = NthEvent("observe_mc", 1);
  QCHECK(line.at("key") == kHeldKey);
  QCHECK(line.at("slots").empty());
}

void UnusedSlotIsNeverLogged() {
  g_lines.clear();
  os::Sampler sampler;
  DeviceSet set;
  set.SetKey(kDeviceZero, kBoundKey);
  for (std::size_t s = 0; s < os::kSlotCount; ++s) set.SetSlot(kDeviceZero, s, kSlotBase * static_cast<float>(s + 1));
  const os::Window devices = set.Window();
  const os::RawHand hands[os::kHands] = {};
  sampler.PassRaw(hands, &devices, kNow, Capture);
  const Json slots = NthEvent("observe_mc", 0).at("slots");
  QCHECK(!slots.contains(""));
  QCHECK(slots.contains("CVR::EnterButton"));  // slot 30
  QCHECK(slots.contains("CVR::HomeButton"));   // slot 32: the last one is logged
}

void UnreadableWindowNamesTheWindowThatIsNotReadable() {
  // Each window's page made unreadable in turn: the seam names that window (and only that one), with no read of the page.
  MappedLibrary lib;
  if (lib.base == nullptr) return;
  QCHECK(os::UnreadableWindow(lib.Address()) == nullptr);
  const std::uint64_t pages[kWindowCount] = {os::kImageWindowOrigin, os::kTPointerVaddr, os::kFingerprintCodeA, os::kFingerprintCodeB,
                                             os::kFingerprintTable};
  const char* names[kWindowCount] = {"image", "T pointer", "code A", "code B", "table"};
  for (std::size_t i = 0; i < kWindowCount; ++i) {
    lib.Protect(pages[i], PROT_NONE);
    const char* named = os::UnreadableWindow(lib.Address());
    const bool right = named != nullptr && std::strcmp(named, names[i]) == 0;
    if (!right) std::fprintf(stderr, "window %s not named (got %s)\n", names[i], named == nullptr ? "none" : named);
    QCHECK(right);
    lib.Protect(pages[i], PROT_READ | PROT_WRITE);
  }
}

void AOneSuppressedLineIsCountedToo() {
  // The hand budget's window holds kHandLinesPerWindow lines; one more change in it is refused, and the change that ends the window
  // carries a count of exactly one, not of several.
  g_lines.clear();
  os::Sampler sampler;
  ImageFixture img;
  img.WriteHand(kHandOne, HandValues{});
  std::size_t written = 0;
  for (std::size_t i = 0; i < os::kHandLinesPerWindow; ++i) {
    HandValues v = LeftHand();
    v.pos[kIndexX] = kLeftPosX + static_cast<float>(i) * kMoveStepPos;
    img.WriteHand(kHandZero, v);
    written += sampler.Pass(img.Window(), nullptr, kNow + i, Capture);
  }
  QCHECK(written == os::kHandLinesPerWindow);  // hand 1's first value is the line the budget refuses
  g_lines.clear();
  HandValues moved = LeftHand();
  moved.pos[kIndexX] = kLeftPosX + static_cast<float>(os::kHandLinesPerWindow) * kMoveStepPos;
  img.WriteHand(kHandZero, moved);
  QCHECK(sampler.Pass(img.Window(), nullptr, kNow + os::kLineWindowMs, Capture) == kLinesOfTwoHands);
  if (g_lines.size() == kLinesOfTwoHands) {
    const Json count = Json::parse(g_lines[0].line);
    QCHECK(count.at("event") == "observe_suppressed");
    QCHECK(count.at("count") == kLinesOfOneHand);
    QCHECK(Json::parse(g_lines[1].line).at("event") == "observe_hand");
  }
}

void AReadOnlyImageIsStillReadable() {
  g_lines.clear();
  MappedLibrary lib;
  if (lib.base == nullptr) return;
  lib.Protect(os::kImageWindowOrigin, PROT_READ);
  g_mapped = lib.image;
  QCHECK(os::InstallAt(&MappedLookup, bv::Variant::kObserve, kVersion, kCommit, Capture, false));
  QCHECK(FirstEvent("observe_sampler").at("result") == "started");
  lib.Protect(os::kImageWindowOrigin, PROT_READ | PROT_WRITE);
}

void PollOnceBeforeAnInstallDoesNothing() {
  QCHECK(os::PollOnceForTest() == kNoLines);
  // Positive control: once installed, the same call writes the two hands and the bound device (a poll that never runs passes the line above).
  g_lines.clear();
  MappedLibrary lib;
  if (lib.base == nullptr) return;
  g_mapped = lib.image;
  QCHECK(os::InstallAt(&MappedLookup, bv::Variant::kObserve, kVersion, kCommit, Capture, false));
  QCHECK(os::PollOnceForTest() == kLinesOfTwoHands + kLinesOfOneHand);
}

// ---- runner -------------------------------------------------------------------------------------------------------------------------------------------------

int RunCase(const char* name, void (*body)()) {
  const int before = quest_test::Failures();
  try {
    body();
  } catch (const std::exception& e) {
    std::fprintf(stderr, "%s threw: %s\n", name, e.what());
    ++quest_test::Failures();
  }
  const bool passed = quest_test::Failures() == before;
  std::printf("%s %s\n", passed ? "PASS" : "FAIL", name);
  std::fflush(stdout);
  return passed ? 0 : 1;
}

}  // namespace

int main() {
  int failed = 0;
  failed += RunCase("PollOnceBeforeAnInstallDoesNothing", &PollOnceBeforeAnInstallDoesNothing);
  failed += RunCase("ReadsStayInsideTheirWindow", &ReadsStayInsideTheirWindow);
  failed += RunCase("ReadsOfEachWidthAreRangeChecked", &ReadsOfEachWidthAreRangeChecked);
  failed += RunCase("TornReadGuardKeepsOnlyStableSamples", &TornReadGuardKeepsOnlyStableSamples);
  failed += RunCase("PoseRecordDecodesEveryField", &PoseRecordDecodesEveryField);
  failed += RunCase("EveryStatusBitIsDecoded", &EveryStatusBitIsDecoded);
  failed += RunCase("InputBlockDecodesItsFieldsAtTheirOffsets", &InputBlockDecodesItsFieldsAtTheirOffsets);
  failed += RunCase("EveryButtonBitIsDecoded", &EveryButtonBitIsDecoded);
  failed += RunCase("GameFacingNegatesXAndZ", &GameFacingNegatesXAndZ);
  failed += RunCase("QuatNormOkAcceptsTheToleranceAndNoMore", &QuatNormOkAcceptsTheToleranceAndNoMore);
  failed += RunCase("FingerprintsHoldOnlyWhenEveryPinnedWordMatches", &FingerprintsHoldOnlyWhenEveryPinnedWordMatches);
  failed += RunCase("AnUnreadableWordIsNamedAsUnreadable", &AnUnreadableWordIsNamedAsUnreadable);
  failed += RunCase("SamplerWritesAChangedHandOnceAndNotAgain", &SamplerWritesAChangedHandOnceAndNotAgain);
  failed += RunCase("EveryFloatFollowsItsOwnLastValue", &EveryFloatFollowsItsOwnLastValue);
  failed += RunCase("IntegerChangeWritesALineRegardlessOfEpsilon", &IntegerChangeWritesALineRegardlessOfEpsilon);
  failed += RunCase("TornSampleWritesNothingAndIsReported", &TornSampleWritesNothingAndIsReported);
  failed += RunCase("HandBudgetWritesItsLinesAndCountsTheRest", &HandBudgetWritesItsLinesAndCountsTheRest);
  failed += RunCase("DevicesLogOnlyBoundDevicesAndChangedSlots", &DevicesLogOnlyBoundDevicesAndChangedSlots);
  failed += RunCase("HandLineHasTheFieldsOfItsSample", &HandLineHasTheFieldsOfItsSample);
  failed += RunCase("McLineHasItsDeviceKeyAndSlots", &McLineHasItsDeviceKeyAndSlots);
  failed += RunCase("EveryLineIsOneJsonObjectOnOneLine", &EveryLineIsOneJsonObjectOnOneLine);
  failed += RunCase("StartLineNamesVariantIdentityCapsAndOffsets", &StartLineNamesVariantIdentityCapsAndOffsets);
  failed += RunCase("FlushWithNothingOpenWritesNothing", &FlushWithNothingOpenWritesNothing);
  failed += RunCase("AnEmptyImageWritesNoHandLine", &AnEmptyImageWritesNoHandLine);
  failed += RunCase("NonObserveVariantsInstallNothing", &NonObserveVariantsInstallNothing);
  failed += RunCase("AMissingLibraryIsRefusedWithAWarning", &AMissingLibraryIsRefusedWithAWarning);
  failed += RunCase("AnUnreadableBuildIdIsRefusedWithTheExpectedWord", &AnUnreadableBuildIdIsRefusedWithTheExpectedWord);
  failed += RunCase("InstalledSamplerWritesItsLinesFromTheMappedImage", &InstalledSamplerWritesItsLinesFromTheMappedImage);
  failed += RunCase("AFingerprintMismatchRefusesTheInstall", &AFingerprintMismatchRefusesTheInstall);
  failed += RunCase("AMismatchedBuildIdRefusesTheInstall", &AMismatchedBuildIdRefusesTheInstall);
  failed += RunCase("UnreadableWindowNamesTheWindowThatIsNotReadable", &UnreadableWindowNamesTheWindowThatIsNotReadable);
  failed += RunCase("AWindowThatIsNotReadableRefusesTheInstall", &AWindowThatIsNotReadableRefusesTheInstall);
  failed += RunCase("AnUnreadableDeviceSetIsNotReadAndTheHandsStillAre", &AnUnreadableDeviceSetIsNotReadAndTheHandsStillAre);
  failed += RunCase("ANullDeviceSetWritesNoMcLines", &ANullDeviceSetWritesNoMcLines);
  failed += RunCase("FingerprintReporterWritesOneLinePerFailedRow", &FingerprintReporterWritesOneLinePerFailedRow);
  failed += RunCase("RightHandReadsItsOwnRecordAndBlock", &RightHandReadsItsOwnRecordAndBlock);
  failed += RunCase("AnUnreadableHandIsSkippedNotTorn", &AnUnreadableHandIsSkippedNotTorn);
  failed += RunCase("EpsilonsFollowTheirKind", &EpsilonsFollowTheirKind);
  failed += RunCase("AKeyChangeLogsABoundDevice", &AKeyChangeLogsABoundDevice);
  failed += RunCase("UnusedSlotIsNeverLogged", &UnusedSlotIsNeverLogged);
  failed += RunCase("AChangeAfterTheWindowCarriesItsCount", &AChangeAfterTheWindowCarriesItsCount);
  failed += RunCase("McBudgetWritesItsLinesAndCountsTheRest", &McBudgetWritesItsLinesAndCountsTheRest);
  failed += RunCase("AOneSuppressedLineIsCountedToo", &AOneSuppressedLineIsCountedToo);
  failed += RunCase("AReadOnlyImageIsStillReadable", &AReadOnlyImageIsStillReadable);
  if (failed == 0 && quest_test::Failures() == 0) {
    std::printf("observe_sampler_test: all checks passed\n");
    return 0;
  }
  std::printf("observe_sampler_test: %d case(s) failed\n", failed);
  return 1;
}
