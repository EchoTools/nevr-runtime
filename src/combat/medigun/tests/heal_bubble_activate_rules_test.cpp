// heal_bubble_activate_rules_test.cpp: the heal-bubble activation observer's pins and decisions
// (src/combat/medigun/heal_bubble_activate_rules.h) on a fake game image: one flat byte buffer holds a system, its handle map and its
// 0x6c0-byte records at the offsets the pins give, and a reader that copies from it stands in for the game's memory. Each case names the
// decision it proves. The pinned bytes and offsets are compared with an independent decode written here, not with the header. The
// binding that installs the detour is src/combat/medigun/heal_bubble_activate.cpp (Windows only, installed in the game).

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <optional>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "combat/medigun/heal_bubble_activate_rules.h"
#include "combat/medigun/heal_bubble_activate_targets.h"

namespace {

namespace hba = nevr_combat_medigun::heal_bubble_activate;
namespace oc = nevr_combat::overcharge;

// ---- the fake image

constexpr std::uint64_t kBase = 0x100000;       // the address the buffer stands at
constexpr std::size_t kImageBytes = 0x4000;
constexpr std::uint64_t kSystem = kBase;        // the system object
constexpr std::uint64_t kMapAt = kBase + 0x1000;      // its handle map
constexpr std::uint64_t kRecordsAt = kBase + 0x2000;  // its record array
// The offsets as the game's instructions give them (MOV RAX,[RCX+0xc8]; ADD RBP,[RCX+0xf8]; IMUL RBP,RDX,0x6c0).
constexpr std::uint64_t kMapField = 0xc8;
constexpr std::uint64_t kRecordsField = 0xf8;
constexpr std::uint64_t kStride = 0x6c0;
constexpr std::uint64_t kHandleFieldOffset = 0x28, kDurationOffset = 0x34, kRadiusOffset = 0x38;

constexpr std::uint16_t kHandleIndex = 3;     // the handle's index into the map
constexpr std::uint16_t kRecordSlot = 2;      // the map's answer: the slot is not the index
constexpr std::uint32_t kGeneration = 0x0007; // the handle's high word: ignored by the activation
constexpr std::uint32_t kHandle = (kGeneration << 16) | kHandleIndex;
constexpr std::uint16_t kOwnIndex = 41;       // this machine's player
constexpr std::uint16_t kOtherIndex = 42;
constexpr float kPowerBoostRadius = 12.00037f;  // 12 m, a 37 degree cone: fix_buff.py link_tuning
constexpr float kRepairMatrixRadius = 8.0f;
constexpr float kMedigunRadius = 12.00520f;     // angle 520: MEDIGUN's (cone angle + 500)
constexpr float kDuration = 10.0f;

class Image {
 public:
  Image() : bytes_(kImageBytes, 0) {
    Put64(kSystem + kMapField, kMapAt);
    Put64(kSystem + kRecordsField, kRecordsAt);
    Put16(kMapAt + static_cast<std::uint64_t>(kHandleIndex) * 4, kRecordSlot);
    Set(kOwnIndex, kDuration, kPowerBoostRadius);
  }
  void Set(std::uint16_t damageable, float duration, float radius) {
    const std::uint64_t record = kRecordsAt + kRecordSlot * kStride;
    Put16(record + kHandleFieldOffset, damageable);
    PutFloat(record + kDurationOffset, duration);
    PutFloat(record + kRadiusOffset, radius);
  }
  bool operator()(std::uint64_t address, void* out, std::size_t size) {
    ++reads;
    if (address < kBase || address - kBase + size > bytes_.size()) return false;
    std::memcpy(out, bytes_.data() + (address - kBase), size);
    return true;
  }
  std::size_t reads = 0;

 private:
  void Put16(std::uint64_t a, std::uint16_t v) { std::memcpy(bytes_.data() + (a - kBase), &v, sizeof v); }
  void Put64(std::uint64_t a, std::uint64_t v) { std::memcpy(bytes_.data() + (a - kBase), &v, sizeof v); }
  void PutFloat(std::uint64_t a, float v) { std::memcpy(bytes_.data() + (a - kBase), &v, sizeof v); }
  std::vector<std::uint8_t> bytes_;
};

// ---- the pins

TEST(HealBubbleActivatePins, AddressAndPrologueAreTheOnesRead) {
  EXPECT_EQ(nevr_combat_medigun::kHealBubbleActivateRva, 0xca5710u);
  EXPECT_EQ(nevr_combat_medigun::kHealBubbleActivateVa, 0x140ca5710ull);
  // The bytes at 0x140ca5710 as ReVault's revault_read_memory printed them: six whole instructions, 15 bytes.
  const std::array<std::uint8_t, 15> read = {0x89, 0x54, 0x24, 0x10, 0x53, 0x55, 0x56, 0x41, 0x56, 0x41, 0x57, 0x48, 0x83, 0xec, 0x60};
  EXPECT_EQ(nevr_combat_medigun::kHealBubbleActivatePrologueSize, read.size());
  EXPECT_EQ(nevr_combat_medigun::kHealBubbleActivatePrologue, read);
  EXPECT_TRUE(hba::CheckPrologue(read).matched);
}

TEST(HealBubbleActivatePins, ARecordOffsetIsTheOneTheProvenUpdateReads) {
  EXPECT_EQ(nevr_combat_medigun::kActivateSystemHandleMap, kMapField);
  EXPECT_EQ(nevr_combat_medigun::kActivateSystemRecords, kRecordsField);
  EXPECT_EQ(nevr_combat_medigun::kActivateRecordStride, kStride);
  EXPECT_EQ(nevr_combat_medigun::kActivateRecordDamageableHandle, kHandleFieldOffset);
  EXPECT_EQ(nevr_combat_medigun::kActivateRecordHealDuration, kDurationOffset);
  EXPECT_EQ(nevr_combat_medigun::kActivateRecordHealRadius, kRadiusOffset);
}

TEST(HealBubbleActivatePrologue, AMismatchNamesTheFirstDifferingByteAndBothSides) {
  hba::Prologue actual = nevr_combat_medigun::kHealBubbleActivatePrologue;
  actual[5] = 0x90;
  const hba::PrologueVerdict verdict = hba::CheckPrologue(actual);
  EXPECT_FALSE(verdict.matched);
  EXPECT_EQ(verdict.firstDifference, 5u);
  const std::string line = hba::RefusedLine(0x140ca5710ull, actual, verdict);
  EXPECT_NE(line.find("expected=89542410535556415641574883ec60"), std::string::npos) << line;
  EXPECT_NE(line.find("actual=89542410539056415641574883ec60"), std::string::npos) << line;
  EXPECT_NE(line.find("first_difference=5"), std::string::npos) << line;
  EXPECT_NE(line.find("reason=prologue_mismatch"), std::string::npos) << line;
}

// ---- reading the bubble

TEST(HealBubbleActivateRead, TheHandleGoesThroughTheMapToItsRecord) {
  Image image;
  const std::optional<hba::Bubble> bubble = hba::ReadBubble(image, kSystem, kHandle);
  ASSERT_TRUE(bubble.has_value());
  EXPECT_EQ(bubble->damageableIndex, kOwnIndex);
  EXPECT_FLOAT_EQ(bubble->healDuration, kDuration);
  EXPECT_FLOAT_EQ(bubble->healRadius, kPowerBoostRadius);
  EXPECT_EQ(bubble->handle, kHandle);
}

TEST(HealBubbleActivateRead, ANullSystemOrAFailedReadIsNothing) {
  Image image;
  EXPECT_FALSE(hba::ReadBubble(image, 0, kHandle).has_value());
  EXPECT_EQ(image.reads, 0u);  // a null system is never read through
  EXPECT_FALSE(hba::ReadBubble(image, kBase + kImageBytes + 8, kHandle).has_value());
  // A map entry pointing past the image: the record read fails and nothing is reported.
  Image far;
  const std::uint16_t farHandle = 0x2000;  // the map entry for this index is outside the buffer
  EXPECT_FALSE(hba::ReadBubble(far, kSystem, farHandle).has_value());
}

// ---- the decision

hba::Decision DecideFor(Image& image, std::uint32_t localIndex) {
  return hba::DecideLocalUse(hba::ReadBubble(image, kSystem, kHandle), localIndex);
}

TEST(HealBubbleActivateDecision, ThisPlayersPowerBoostBubbleIsAUseWithTheBubblesOwnDuration) {
  Image image;
  const hba::Decision d = DecideFor(image, kOwnIndex);
  ASSERT_EQ(d.refusal, hba::Refusal::kNone) << hba::RefusalName(d.refusal);
  EXPECT_EQ(d.use.damageable, kOwnIndex);
  EXPECT_EQ(d.use.seconds, 10u);  // the bubble's 10.0 s, not a constant
  EXPECT_EQ(d.use.drPermille, oc::kServerDamageReductionPermille);
  EXPECT_FALSE(d.use.rez);
}

TEST(HealBubbleActivateDecision, AUseIsKeptOverALaterRefusalAndReplacedByAnythingElse) {
  Image image;
  const hba::Decision use = DecideFor(image, kOwnIndex);
  const hba::Decision refused = DecideFor(image, hba::kNoPlayerIndex);
  ASSERT_EQ(use.refusal, hba::Refusal::kNone);
  ASSERT_NE(refused.refusal, hba::Refusal::kNone);
  EXPECT_FALSE(hba::ReplacesStored(use, refused));
  EXPECT_TRUE(hba::ReplacesStored(use, use));
  EXPECT_TRUE(hba::ReplacesStored(refused, use));
  EXPECT_TRUE(hba::ReplacesStored(refused, refused));
}

TEST(HealBubbleActivateDecision, TheSecondsFollowTheBubbleNotAConstant) {
  Image image;
  image.Set(kOwnIndex, 7.0f, kPowerBoostRadius);
  EXPECT_EQ(DecideFor(image, kOwnIndex).use.seconds, 7u);
  image.Set(kOwnIndex, 15.4f, kPowerBoostRadius);
  EXPECT_EQ(DecideFor(image, kOwnIndex).use.seconds, 15u);  // rounded to the nearest second
  image.Set(kOwnIndex, 15.6f, kPowerBoostRadius);
  EXPECT_EQ(DecideFor(image, kOwnIndex).use.seconds, 16u);
}

TEST(HealBubbleActivateDecision, ABubbleThatIsNotPowerBoostsIsNotAUse) {
  Image image;
  image.Set(kOwnIndex, kDuration, kRepairMatrixRadius);  // a whole radius: Repair Matrix
  EXPECT_EQ(DecideFor(image, kOwnIndex).refusal, hba::Refusal::kNotPowerBoost);
  image.Set(kOwnIndex, kDuration, kMedigunRadius);
  EXPECT_EQ(DecideFor(image, kOwnIndex).refusal, hba::Refusal::kNotPowerBoost);
}

TEST(HealBubbleActivateDecision, AnotherPlayersBubbleOrNoLocalPlayerIsNotAUse) {
  Image image;
  image.Set(kOtherIndex, kDuration, kPowerBoostRadius);
  EXPECT_EQ(DecideFor(image, kOwnIndex).refusal, hba::Refusal::kNotLocal);
  EXPECT_EQ(DecideFor(image, hba::kNoPlayerIndex).refusal, hba::Refusal::kNoLocalIndex);
  // The index is compared in its low 16 bits: the high half of the local value is a generation.
  image.Set(kOwnIndex, kDuration, kPowerBoostRadius);
  EXPECT_EQ(DecideFor(image, (7u << 16) | kOwnIndex).refusal, hba::Refusal::kNone);
}

TEST(HealBubbleActivateDecision, ADurationThatIsNotASecondOrMoreIsNotAUse) {
  Image image;
  for (const float bad : {0.0f, 0.4f, -3.0f, std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), 1000.0f}) {
    image.Set(kOwnIndex, bad, kPowerBoostRadius);
    EXPECT_EQ(DecideFor(image, kOwnIndex).refusal, hba::Refusal::kNoDuration) << bad;
  }
  image.Set(kOwnIndex, 999.0f, kPowerBoostRadius);  // the codec's largest
  EXPECT_EQ(DecideFor(image, kOwnIndex).use.seconds, 999u);
}

TEST(HealBubbleActivateDecision, AnUnreadableBubbleIsNotAUse) {
  EXPECT_EQ(hba::DecideLocalUse(std::nullopt, kOwnIndex).refusal, hba::Refusal::kUnreadable);
}

// ---- the observer

TEST(HealBubbleActivateObserve, TheGamesActivationRunsFirstAndTheSinkGetsTheDecisionAfterIt) {
  static std::vector<std::string> order;
  static hba::Decision seen;
  static hba::Bubble seenBubble;
  order.clear();
  Image image;
  hba::UseSink sink = [](const hba::Bubble& bubble, const hba::Decision& decision) noexcept {
    order.push_back("sink");
    seen = decision;
    seenBubble = bubble;
  };
  hba::ObserveCall(
      kSystem, kHandle, [&] { order.push_back("original"); }, image,
      [&] {
        order.push_back("local");
        return static_cast<std::uint32_t>(kOwnIndex);
      },
      sink);
  ASSERT_EQ(order.size(), 3u);
  EXPECT_EQ(order[0], "original");  // the game's activation is never delayed by the observer
  EXPECT_EQ(order[1], "local");     // the local index is read after the activation, as EquipInit's observer reads its record
  EXPECT_EQ(order[2], "sink");
  EXPECT_EQ(seen.refusal, hba::Refusal::kNone);
  EXPECT_EQ(seen.use.seconds, 10u);
  EXPECT_EQ(seenBubble.handle, kHandle);
}

TEST(HealBubbleActivateObserve, ANullSinkStillRunsTheOriginalAndReadsNothing) {
  Image image;
  int calls = 0;
  hba::ObserveCall(
      kSystem, kHandle, [&] { ++calls; }, image, [] { return static_cast<std::uint32_t>(kOwnIndex); }, nullptr);
  EXPECT_EQ(calls, 1);
  EXPECT_EQ(image.reads, 0u);
}

TEST(HealBubbleActivateObserve, ANullSystemStillRunsTheOriginalAndTheSinkSaysUnreadable) {
  static hba::Refusal refusal;
  refusal = hba::Refusal::kNone;
  Image image;
  int calls = 0;
  hba::ObserveCall(
      0, kHandle, [&] { ++calls; }, image, [] { return static_cast<std::uint32_t>(kOwnIndex); },
      [](const hba::Bubble&, const hba::Decision& d) noexcept { refusal = d.refusal; });
  EXPECT_EQ(calls, 1);
  EXPECT_EQ(refusal, hba::Refusal::kUnreadable);
}

}  // namespace
