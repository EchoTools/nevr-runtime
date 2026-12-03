// equip_init_rules_test.cpp: the EquipInit observer's pins and decisions (src/combat/equipment/equip_init_rules.h), on a fake
// image that holds the real prologue at its real RVA. Each case names the decision it proves. The pinned bytes are compared
// with an independent decode written here, not with the header. The binding that installs the detour is equip_init_test.cpp.

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <gtest/gtest.h>

#include "combat/equipment/equip_init_rules.h"
#include "combat/equipment/equip_init_targets.h"
#include "runtime/patch/equipment_refire_rules.h"

namespace {

using nevr_combat_equipment::equip_init::Args;
using nevr_combat_equipment::equip_init::CheckPrologue;
using nevr_combat_equipment::equip_init::Fact;
using nevr_combat_equipment::equip_init::HexBytes;
using nevr_combat_equipment::equip_init::AfterInit;
using nevr_combat_equipment::equip_init::IsLocalPlayer;
using nevr_combat_equipment::equip_init::IsLocalSlotSet;
using nevr_combat_equipment::equip_init::LocalEquipment;
using nevr_combat_equipment::equip_init::LocalTacModAfterInit;
using nevr_combat_equipment::equip_init::LocalTacModFromSlotSet;
using nevr_combat_equipment::equip_init::ObserveCall;
using nevr_combat_equipment::equip_init::Prologue;
using nevr_combat_equipment::equip_init::kNoDifference;
using nevr_combat_equipment::kEquipInitPrologue;
using nevr_combat_equipment::kEquipInitPrologueSize;
using nevr_combat_equipment::kEquipInitRva;
using nevr_combat_equipment::kEquipInitVa;
using nevr_combat_equipment::kImageBase;
using nevr_combat_equipment::equip_init::SelectionAfterInit;
using nevr_combat_equipment::equip_init::InitVerdict;
using nevr_combat_equipment::equip_init::OnObservedInit;
using nevr_combat_equipment::equip_init::ReadSetterCall;
using nevr_combat_equipment::equip_init::SetterVerdict;
using nevr_combat_equipment::equip_init::kRecordTacModOffset;
using nevr_combat_equipment::kNoPlayerIndex;

// The image the fake holds: the prologue at its RVA, and this many bytes of zeros after it, so a byte past the pins exists.
constexpr std::size_t kFakeTailBytes = 0x100;
constexpr std::size_t kFakeImageSize = kEquipInitRva + kFakeTailBytes;
constexpr std::uint64_t kExpectedVa = 0x140CF5E60;   // FACT: ReVault's VA of FUN_140cf5e60
constexpr std::uint64_t kExpectedRva = 0xCF5E60;
constexpr std::size_t kBitsPerByte = 8;
constexpr std::size_t kByteValues = 256;
constexpr std::size_t kHexDigitsPerByte = 2;
constexpr std::size_t kNibbleBits = 4;
constexpr std::uint8_t kFlipAll = 0xFF;
constexpr std::uint8_t kFlipBitZero = 0x01;
constexpr std::uint8_t kPushRbpByte = 0x55;
constexpr std::uint8_t kPushR12LowByte = 0x54;
constexpr std::uint8_t kLowNibbleMask = 0x0F;
constexpr std::uint8_t kHighNibbleMask = 0xF0;
constexpr std::uint8_t kNibbleValue = 0x0A;
constexpr std::uint8_t kNibbleShiftedValue = 0xA0;
constexpr std::size_t kLastPinnedByte = kEquipInitPrologueSize - 1;
constexpr std::size_t kByteNotPinned = kEquipInitPrologueSize;
constexpr std::size_t kByteOfFirstDifference = 3;
constexpr std::size_t kByteOfRefusedCase = 5;
constexpr std::size_t kInstructionCount = 11;
constexpr std::size_t kIndexBits = 16;
constexpr std::uint32_t kIndexHighBit = 0x10000;   // the one bit above the 16-bit index field
constexpr std::uint32_t kNoPlayerRecord = 0xFFFF;
constexpr std::uint32_t kLastPlayerIndex = 0xFFFE;
constexpr std::uint32_t kJunkHighWord = 0xABCD0000;
constexpr std::uint64_t kCsArg = 0x1000000000000A0;
constexpr std::uint64_t kEntryArg = 0x2000000000000B0;
constexpr std::uint64_t kDataArg = 0x3000000000000C0;
constexpr std::uint32_t kIndexArg = 0x0000002A;
constexpr std::uint32_t kOtherPlayerIndex = kIndexArg + 1;
constexpr std::uint64_t kResultArg = 0x4000000000000D0;
constexpr std::uint64_t kRefValue = 0x5000000000000E0;
constexpr std::uint32_t kRecordIndexRead = 0x0000002A;
constexpr std::size_t kObserverSteps = 3;
constexpr std::size_t kSinkStep = 2;  // the third step: the sink
constexpr std::size_t kOneCall = 1;
constexpr std::size_t kOneFact = 1;
constexpr std::size_t kNoCall = 0;
constexpr std::size_t kTwoBytes = 2;                 // the nibble cases hex two bytes each
constexpr std::uint64_t kFakeVa = 0x7FF612345E60;     // a va the line is handed (not the game's): the line writes what it is given
constexpr std::uint64_t kOtherCs = 0x6000000000000F0;  // a second equipment system, distinct from kCsArg

// The fake image: the real prologue at its RVA, zeros elsewhere.
std::vector<std::uint8_t> MakeImage() {
  std::vector<std::uint8_t> image(kFakeImageSize, 0);
  std::memcpy(image.data() + kEquipInitRva, kEquipInitPrologue.data(), kEquipInitPrologueSize);
  return image;
}

Prologue ReadPrologue(const std::vector<std::uint8_t>& image) {
  Prologue out{};
  std::memcpy(out.data(), image.data() + kEquipInitRva, kEquipInitPrologueSize);
  return out;
}

// The pinned bytes, decoded independently of the header: each instruction with its own bytes, from ReVault's listing.
TEST(EquipInitPins, PinnedBytesAreTheDecodedInstructionsOfTheListing) {
  const std::vector<std::vector<std::uint8_t>> instructions = {
      {0x48, 0x89, 0x4C, 0x24, 0x08},  // MOV [RSP+8],RCX
      {0x55},                          // PUSH RBP
      {0x53},                          // PUSH RBX
      {0x56},                          // PUSH RSI
      {0x57},                          // PUSH RDI
      {0x41, 0x54},                    // PUSH R12
      {0x41, 0x55},                    // PUSH R13
      {0x41, 0x56},                    // PUSH R14
      {0x41, 0x57},                    // PUSH R15
      {0x48, 0x8B, 0xEC},              // MOV RBP,RSP
      {0x48, 0x83, 0xEC, 0x58},        // SUB RSP,0x58
  };
  ASSERT_EQ(instructions.size(), kInstructionCount);
  std::vector<std::uint8_t> decoded;
  for (const auto& instruction : instructions) decoded.insert(decoded.end(), instruction.begin(), instruction.end());
  ASSERT_EQ(decoded.size(), kEquipInitPrologueSize);
  for (std::size_t i = 0; i < kEquipInitPrologueSize; ++i) {
    EXPECT_EQ(decoded[i], kEquipInitPrologue[i]) << "pinned byte " << i << " differs from the listing";
  }
}

// Each instruction starts where the listing puts it: the start of each is the sum of the lengths before it. The listing's
// offsets are 0x00, 0x05, 0x06 ... 0x14, and the last instruction ends at 0x18 (kEquipInitPrologueSize).
TEST(EquipInitPins, InstructionBoundariesAreTheListingsBoundaries) {
  constexpr std::array<std::size_t, kInstructionCount> kLengths = {5, 1, 1, 1, 1, 2, 2, 2, 2, 3, 4};
  constexpr std::array<std::size_t, kInstructionCount> kStarts = {0x00, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0B, 0x0D, 0x0F, 0x11, 0x14};
  std::size_t offset = 0;
  for (std::size_t i = 0; i < kInstructionCount; ++i) {
    EXPECT_EQ(offset, kStarts[i]) << "instruction " << i;
    offset += kLengths[i];
  }
  EXPECT_EQ(offset, kEquipInitPrologueSize);
}

TEST(EquipInitPins, VaIsTheImageBasePlusTheRva) {
  EXPECT_EQ(kEquipInitVa, kExpectedVa);
  EXPECT_EQ(kEquipInitRva, kExpectedRva);
  EXPECT_EQ(kImageBase + kEquipInitRva, kExpectedVa);
}

TEST(EquipInitCheck, MatchingImageIsMatched) {
  const auto image = MakeImage();
  const auto verdict = CheckPrologue(ReadPrologue(image));
  EXPECT_TRUE(verdict.matched);
  EXPECT_EQ(verdict.firstDifference, kNoDifference);
}

// Exhaustive: every pinned byte, and every bit of it, is compared; the first difference is that byte.
TEST(EquipInitCheck, EveryPinnedByteAndEveryBitRefusesAtItsOwnPosition) {
  for (std::size_t byte = 0; byte < kEquipInitPrologueSize; ++byte) {
    for (std::size_t bit = 0; bit < kBitsPerByte; ++bit) {
      SCOPED_TRACE("byte " + std::to_string(byte) + " bit " + std::to_string(bit));
      auto image = MakeImage();
      image[kEquipInitRva + byte] = static_cast<std::uint8_t>(image[kEquipInitRva + byte] ^ (1u << bit));
      const auto verdict = CheckPrologue(ReadPrologue(image));
      EXPECT_FALSE(verdict.matched);
      EXPECT_EQ(verdict.firstDifference, byte);
    }
  }
}

TEST(EquipInitCheck, FirstDifferenceIsTheFirstOfSeveralChangedBytes) {
  auto image = MakeImage();
  image[kEquipInitRva + kLastPinnedByte] = static_cast<std::uint8_t>(image[kEquipInitRva + kLastPinnedByte] ^ kFlipAll);
  image[kEquipInitRva + kByteOfFirstDifference] =
      static_cast<std::uint8_t>(image[kEquipInitRva + kByteOfFirstDifference] ^ kFlipAll);
  const auto verdict = CheckPrologue(ReadPrologue(image));
  EXPECT_FALSE(verdict.matched);
  EXPECT_EQ(verdict.firstDifference, kByteOfFirstDifference);
}

// The byte just past the pins is not pinned: a change there keeps the match.
TEST(EquipInitCheck, ByteJustPastThePrologueIsNotPinned) {
  auto image = MakeImage();
  image[kEquipInitRva + kByteNotPinned] = static_cast<std::uint8_t>(image[kEquipInitRva + kByteNotPinned] ^ kFlipAll);
  EXPECT_TRUE(CheckPrologue(ReadPrologue(image)).matched);
}

// Rule 6: the refused line names the VA and RVA, the expected and actual bytes in hex, the first difference and the
// consequence. The expected text is written out here, byte by byte, not built with the HexBytes under test.
TEST(EquipInitLog, RefusedLineIsTheRule6LineWithItsFields) {
  auto image = MakeImage();
  image[kEquipInitRva + kByteOfRefusedCase] = static_cast<std::uint8_t>(kPushRbpByte ^ kFlipBitZero);
  const Prologue actual = ReadPrologue(image);
  const auto verdict = CheckPrologue(actual);
  ASSERT_EQ(actual[kByteOfRefusedCase], kPushR12LowByte);
  EXPECT_EQ(nevr_combat_equipment::equip_init::RefusedLine(kFakeVa, actual, verdict),
            "[NEVR.COMBAT] hook refused module=equip_init name=EquipInit va=0x7ff612345e60 rva=0xcf5e60"
            " expected=48894c2408555356574154415541564157488bec4883ec58"
            " actual=48894c2408545356574154415541564157488bec4883ec58"
            " first_difference=5 reason=prologue_mismatch consequence=\"combat does not see equipment init on this run\"");
}

// The refusals after a match (the runtime owns the bytes, or the hook manager refused) name their reason, and their status
// when there is one.
TEST(EquipInitLog, RefusedLineWithAReasonNamesItAndItsStatus) {
  EXPECT_EQ(nevr_combat_equipment::equip_init::RefusedLine(kExpectedVa, "overlap", nullptr),
            "[NEVR.COMBAT] hook refused module=equip_init name=EquipInit va=0x140cf5e60 rva=0xcf5e60 reason=overlap"
            " consequence=\"combat does not see equipment init on this run\"");
  EXPECT_EQ(nevr_combat_equipment::equip_init::RefusedLine(kExpectedVa, "detour_failed", "MH_ERROR_NOT_EXECUTABLE"),
            "[NEVR.COMBAT] hook refused module=equip_init name=EquipInit va=0x140cf5e60 rva=0xcf5e60 reason=detour_failed"
            " status=MH_ERROR_NOT_EXECUTABLE consequence=\"combat does not see equipment init on this run\"");
}

TEST(EquipInitLog, AppliedLineIsTheExactLine) {
  EXPECT_EQ(nevr_combat_equipment::equip_init::AppliedLine(kExpectedVa),
            "[NEVR.COMBAT] hook applied module=equip_init name=EquipInit va=0x140cf5e60 rva=0xcf5e60");
  EXPECT_EQ(nevr_combat_equipment::equip_init::AppliedLine(kFakeVa),
            "[NEVR.COMBAT] hook applied module=equip_init name=EquipInit va=0x7ff612345e60 rva=0xcf5e60");
}

// Exhaustive over byte values: every value is two lowercase digits, and the high and low nibble are not swapped.
TEST(EquipInitLog, HexBytesWritesEveryByteValueAsTwoDigits) {
  constexpr std::string_view kDigits = "0123456789abcdef";
  for (std::size_t value = 0; value < kByteValues; ++value) {
    SCOPED_TRACE("value " + std::to_string(value));
    const std::array<std::uint8_t, 1> one = {static_cast<std::uint8_t>(value)};
    const std::string text = HexBytes(one);
    ASSERT_EQ(text.size(), kHexDigitsPerByte);
    EXPECT_EQ(text[0], kDigits[value >> kNibbleBits]);
    EXPECT_EQ(text[1], kDigits[value & kLowNibbleMask]);
  }
}

TEST(EquipInitLog, HexBytesDoesNotSwapNibbles) {
  const std::array<std::uint8_t, kTwoBytes> bytes = {kLowNibbleMask, kHighNibbleMask};
  EXPECT_EQ(HexBytes(bytes), "0ff0");
  const std::array<std::uint8_t, kTwoBytes> nibbles = {kNibbleValue, kNibbleShiftedValue};
  EXPECT_EQ(HexBytes(nibbles), "0aa0");
}

// Exhaustive over the 16 bits of the index field: a record with that bit set is the local player for the same bit,
// whatever the high word holds, and for no other single bit.
TEST(EquipInitLocal, ExactlyTheSameLowWordIsTheLocalPlayerForEveryBit) {
  for (std::size_t bit = 0; bit < kIndexBits; ++bit) {
    SCOPED_TRACE("bit " + std::to_string(bit));
    const std::uint32_t mine = 1u << bit;
    EXPECT_TRUE(IsLocalPlayer(mine, mine));
    EXPECT_TRUE(IsLocalPlayer(kJunkHighWord | mine, mine)) << "the record's high word is compared";
    EXPECT_TRUE(IsLocalPlayer(mine, mine | kIndexHighBit)) << "the call's high word is compared";
    for (std::size_t other = 0; other < kIndexBits; ++other) {
      if (other == bit) continue;
      EXPECT_FALSE(IsLocalPlayer(mine, 1u << other)) << "another single-bit index matched";
    }
  }
}

TEST(EquipInitLocal, NoPlayerRecordIsNeverTheLocalPlayer) {
  EXPECT_FALSE(IsLocalPlayer(kNoPlayerRecord, kNoPlayerRecord));
  EXPECT_FALSE(IsLocalPlayer(kJunkHighWord | kNoPlayerRecord, kNoPlayerRecord));
  EXPECT_FALSE(IsLocalPlayer(kNoPlayerRecord, kNoPlayerIndex));
}

TEST(EquipInitLocal, TheIndexJustBelowNoPlayerIsAPlayer) {
  EXPECT_TRUE(IsLocalPlayer(kLastPlayerIndex, kLastPlayerIndex));
  EXPECT_FALSE(IsLocalPlayer(kLastPlayerIndex, kNoPlayerRecord));
}

// Fakes: each records the arguments it got and the address of the object it was called on, in its own variables.
struct FakeOriginal {
  std::uint64_t result = 0;
  const FakeOriginal* seenThis = nullptr;
  Args seenArgs{};
  std::size_t calls = 0;
  std::vector<std::string>* order = nullptr;
  std::uint64_t operator()(const Args& args) {
    seenThis = this;
    seenArgs = args;
    ++calls;
    order->push_back("original");
    return result;
  }
};

struct FakeReader {
  std::uint32_t value = 0;
  std::uint64_t seenCs = 0;
  std::size_t calls = 0;
  std::vector<std::string>* order = nullptr;
  std::uint32_t operator()(std::uint64_t cs) {
    seenCs = cs;
    ++calls;
    if (order != nullptr) order->push_back("read");
    return value;
  }
};

std::vector<Fact> g_facts;
std::vector<std::string>* g_sinkOrder = nullptr;
void RecordFact(const Fact& fact) noexcept {
  g_facts.push_back(fact);
  if (g_sinkOrder != nullptr) g_sinkOrder->push_back("sink");
}

Args MakeArgs(std::uint64_t* ref) { return Args{kCsArg, kEntryArg, kDataArg, ref, kIndexArg}; }

// The observer calls the original first, reads the record's index after it, then hands the sink one fact.
TEST(EquipInitObserver, OriginalRunsFirstThenTheReadThenTheSink) {
  g_facts.clear();
  std::vector<std::string> order;
  g_sinkOrder = &order;
  FakeOriginal original;
  original.result = kResultArg;
  original.order = &order;
  FakeReader reader;
  reader.value = kRecordIndexRead;
  reader.order = &order;
  std::uint64_t ref = kRefValue;
  ObserveCall(MakeArgs(&ref), original, reader, &RecordFact);
  g_sinkOrder = nullptr;
  ASSERT_EQ(order.size(), kObserverSteps);
  EXPECT_EQ(order[0], "original");
  EXPECT_EQ(order[1], "read");
  EXPECT_EQ(order[kSinkStep], "sink");
}

// The original gets the call's five arguments unchanged, and the object it ran on is the fake's own.
TEST(EquipInitObserver, OriginalGetsTheArgumentsUnchanged) {
  std::vector<std::string> order;
  FakeOriginal original;
  original.result = kResultArg;
  original.order = &order;
  FakeReader reader;
  reader.value = kRecordIndexRead;
  reader.order = &order;
  std::uint64_t ref = kRefValue;
  ObserveCall(MakeArgs(&ref), original, reader, nullptr);
  EXPECT_EQ(original.calls, kOneCall);
  EXPECT_EQ(original.seenArgs.cs, kCsArg);
  EXPECT_EQ(original.seenArgs.entry, kEntryArg);
  EXPECT_EQ(original.seenArgs.data, kDataArg);
  EXPECT_EQ(original.seenArgs.ref, &ref);
  EXPECT_EQ(original.seenArgs.index, kIndexArg);
  EXPECT_EQ(original.seenThis, &original);
  EXPECT_EQ(reader.seenCs, kCsArg) << "the record is read from the component the call was given";
}

// The fact carries the component, the index the call was given, the original's result, and the local flag computed after
// the original returned.
TEST(EquipInitObserver, FactCarriesTheCallAndTheOriginalsResult) {
  g_facts.clear();
  std::vector<std::string> order;
  FakeOriginal original;
  original.result = kResultArg;
  original.order = &order;
  FakeReader reader;
  reader.value = kRecordIndexRead;
  reader.order = &order;
  std::uint64_t ref = kRefValue;
  const std::uint64_t result = ObserveCall(MakeArgs(&ref), original, reader, &RecordFact);
  EXPECT_EQ(result, kResultArg);
  ASSERT_EQ(g_facts.size(), kOneFact);
  EXPECT_EQ(g_facts[0].cs, kCsArg);
  EXPECT_EQ(g_facts[0].index, kIndexArg);
  EXPECT_EQ(g_facts[0].result, kResultArg);
  EXPECT_TRUE(g_facts[0].localPlayer) << "the record holds the call's index: this machine's own player";
}

TEST(EquipInitObserver, FactIsNotLocalWhenTheRecordHoldsAnotherPlayer) {
  g_facts.clear();
  std::vector<std::string> order;
  FakeOriginal original;
  original.result = kResultArg;
  original.order = &order;
  FakeReader reader;
  reader.value = kOtherPlayerIndex;
  reader.order = &order;
  std::uint64_t ref = kRefValue;
  ObserveCall(MakeArgs(&ref), original, reader, &RecordFact);
  ASSERT_EQ(g_facts.size(), kOneFact);
  EXPECT_FALSE(g_facts[0].localPlayer);
}

// A null sink hands nothing and still returns the original's result.
TEST(EquipInitObserver, NullSinkStillReturnsTheResult) {
  g_facts.clear();
  std::vector<std::string> order;
  FakeOriginal original;
  original.result = kResultArg;
  original.order = &order;
  FakeReader reader;
  reader.value = kRecordIndexRead;
  reader.order = &order;
  std::uint64_t ref = kRefValue;
  EXPECT_EQ(ObserveCall(MakeArgs(&ref), original, reader, nullptr), kResultArg);
  EXPECT_TRUE(g_facts.empty());
}

// A null component is never read through (the pick's local-entry read refuses it): the original still runs, the reader is not
// called, the fact says no local player, and the result comes back.
TEST(EquipInitObserver, NullComponentIsNotReadAndIsNotTheLocalPlayer) {
  g_facts.clear();
  std::vector<std::string> order;
  FakeOriginal original;
  original.result = kResultArg;
  original.order = &order;
  FakeReader reader;
  reader.value = kIndexArg;  // what a read would answer: the call's own index, so a read would say "local"
  reader.order = &order;
  std::uint64_t ref = kRefValue;
  Args args = MakeArgs(&ref);
  args.cs = 0;
  EXPECT_EQ(ObserveCall(args, original, reader, &RecordFact), kResultArg);
  EXPECT_EQ(original.calls, kOneCall);
  EXPECT_EQ(reader.calls, kNoCall) << "the null component was read through";
  ASSERT_EQ(g_facts.size(), kOneFact);
  EXPECT_EQ(g_facts[0].cs, 0u);
  EXPECT_FALSE(g_facts[0].localPlayer);
}

// The reader is called once per call on a non-null component.
TEST(EquipInitObserver, ANonNullComponentIsReadOnce) {
  std::vector<std::string> order;
  FakeOriginal original;
  original.order = &order;
  FakeReader reader;
  std::uint64_t ref = kRefValue;
  ObserveCall(MakeArgs(&ref), original, reader, nullptr);
  EXPECT_EQ(reader.calls, kOneCall);
}

Fact LocalFact(std::uint64_t cs, bool local) { return Fact{cs, kIndexArg, kResultArg, local}; }

// AfterInit keeps the system of the last call that filled this machine's own player, and nothing else.
TEST(EquipInitLocalEquipment, ALocalFactNamesTheSystem) {
  const LocalEquipment none{};
  EXPECT_EQ(none.cs, 0u);
  EXPECT_EQ(AfterInit(none, LocalFact(kCsArg, true)).cs, kCsArg);
}

TEST(EquipInitLocalEquipment, AnotherPlayersFactKeepsTheLastSystem) {
  const LocalEquipment kept = AfterInit(LocalEquipment{}, LocalFact(kCsArg, true));
  EXPECT_EQ(AfterInit(kept, LocalFact(kOtherCs, false)).cs, kCsArg);
  EXPECT_EQ(AfterInit(LocalEquipment{}, LocalFact(kOtherCs, false)).cs, 0u);
}

TEST(EquipInitLocalEquipment, ALaterLocalFactReplacesTheSystem) {
  const LocalEquipment kept = AfterInit(LocalEquipment{}, LocalFact(kCsArg, true));
  EXPECT_EQ(AfterInit(kept, LocalFact(kOtherCs, true)).cs, kOtherCs);
}

// The slot-setter filter's local test (runtime/combat/tac_pick.cpp SlotFilter's `local`).
TEST(EquipInitSlotFilter, TheKeptSystemWithTheLocalIndexIsTheLocalPick) {
  FakeReader reader;
  reader.value = kIndexArg;
  EXPECT_TRUE(IsLocalSlotSet(LocalEquipment{kCsArg}, kCsArg, kIndexArg, reader));
  EXPECT_EQ(reader.seenCs, kCsArg) << "the index is read from the component the setter ran on";
  EXPECT_EQ(reader.calls, kOneCall);
}

TEST(EquipInitSlotFilter, AnotherSystemIsNotReadAndIsNotTheLocalPick) {
  FakeReader reader;
  reader.value = kIndexArg;
  EXPECT_FALSE(IsLocalSlotSet(LocalEquipment{kCsArg}, kOtherCs, kIndexArg, reader));
  EXPECT_EQ(reader.calls, kNoCall);
}

TEST(EquipInitSlotFilter, ANullComponentIsNotReadEvenWithNoSystemKept) {
  FakeReader reader;
  reader.value = kIndexArg;
  EXPECT_FALSE(IsLocalSlotSet(LocalEquipment{}, 0, kIndexArg, reader));
  EXPECT_EQ(reader.calls, kNoCall);
}

TEST(EquipInitSlotFilter, AnotherPlayersHandleIsNotTheLocalPick) {
  FakeReader reader;
  reader.value = kIndexArg;
  EXPECT_FALSE(IsLocalSlotSet(LocalEquipment{kCsArg}, kCsArg, kOtherPlayerIndex, reader));
}

TEST(EquipInitSlotFilter, ARecordWithNoPlayerIsNobodysPick) {
  FakeReader reader;
  reader.value = kNoPlayerRecord;
  EXPECT_FALSE(IsLocalSlotSet(LocalEquipment{kCsArg}, kCsArg, kNoPlayerRecord, reader));
}

TEST(EquipInitSlotFilter, TheHandleIsComparedInItsLowWord) {
  FakeReader reader;
  reader.value = kJunkHighWord | kIndexArg;
  EXPECT_TRUE(IsLocalSlotSet(LocalEquipment{kCsArg}, kCsArg, kIndexArg | kIndexHighBit, reader));
}

// The tac mod the local player selected, read through the release's record reader (nevr_equipment_refire::RecordValue, which
// DenseIndex bounds-checks), not a copy of it (one implementation). The fake component is bytes at addresses: the index table
// pointer at cs+0xC8, the record count (u16) at cs+0xF2, the records pointer at cs+0xF8; the index table's entry for the
// handle (u16 dense index, u16 generation); and the tac mod slot of the dense record. Every read counts, and an unmapped
// address fails the read, so a case sees what the release's code reads.
constexpr std::uintptr_t kFmCs = 0x700000000;
constexpr std::uintptr_t kFmTable = 0x800000000;
constexpr std::uintptr_t kFmRecords = 0x900000000;
constexpr std::uintptr_t kFmIndexTableOffset = 0xC8;  // the component's index table pointer (the release's kIndexTableOffset)
constexpr std::uintptr_t kFmCountOffset = 0xF2;       // the record count, u16 (the release's kCountOffset)
constexpr std::uintptr_t kFmRecordsOffset = 0xF8;     // the records pointer (the release's kRecordsOffset)
constexpr std::uintptr_t kFmEntryStride = 4;          // one index-table entry: u16 dense index, u16 generation
constexpr std::uintptr_t kFmRecordStride = 0x58;      // the release's kRecordStride
constexpr std::uintptr_t kFmTacModOffset = 0x20;      // the tac mod slot of a record (the release's kRecordValueOffset[1])
constexpr std::uint32_t kFmHandleIndex = 5;           // the handle's low word: the sparse index the case looks up
constexpr std::uint16_t kFmGeneration = 0;            // the table's generation for that index
constexpr std::uint16_t kFmDense = 3;                 // the dense record the table names
constexpr std::uint16_t kFmCount = 4;                 // records in use: kFmDense is below it
constexpr std::uint32_t kFmStaleGeneration = 1 << 16; // the handle's high word, a generation the table does not hold
constexpr std::uint64_t kFmTacMod = 0x0123456789ABCDEF;
constexpr std::uint64_t kFmNone = 0;                  // a tac mod slot holding nothing
constexpr std::uint64_t kFmTacModNonZeroPick = 0x0FEDCBA987654321;

// A fake memory: little-endian bytes by address, and a count of every read.
struct FakeMemory {
  std::map<std::uintptr_t, std::uint8_t> bytes;
  std::size_t reads = 0;
  std::uintptr_t lastAddress = 0;

  template <typename T>
  void Put(std::uintptr_t address, T value) {
    std::uint8_t buffer[sizeof(T)];
    std::memcpy(buffer, &value, sizeof(T));
    for (std::size_t i = 0; i < sizeof(T); ++i) bytes[address + i] = buffer[i];
  }
  bool Read(std::uintptr_t address, void* out, std::size_t size) {
    ++reads;
    lastAddress = address;
    for (std::size_t i = 0; i < size; ++i) {
      if (bytes.find(address + i) == bytes.end()) return false;
    }
    auto* dst = static_cast<std::uint8_t*>(out);
    for (std::size_t i = 0; i < size; ++i) dst[i] = bytes[address + i];
    return true;
  }
};

// The component the release's reader sees: one record, its handle's table entry, and the three pointers and the count.
FakeMemory MakeComponent(std::uint64_t tacMod = kFmTacMod, std::uint16_t dense = kFmDense,
                         std::uint16_t generation = kFmGeneration) {
  FakeMemory m;
  m.Put<std::uint64_t>(kFmCs + kFmIndexTableOffset, kFmTable);
  m.Put<std::uint16_t>(kFmCs + kFmCountOffset, kFmCount);
  m.Put<std::uint64_t>(kFmCs + kFmRecordsOffset, kFmRecords);
  m.Put<std::uint16_t>(kFmTable + kFmHandleIndex * kFmEntryStride, dense);
  m.Put<std::uint16_t>(kFmTable + kFmHandleIndex * kFmEntryStride + 2, generation);
  m.Put<std::uint64_t>(kFmRecords + dense * kFmRecordStride + kFmTacModOffset, tacMod);
  return m;
}

auto ReaderOf(FakeMemory& m) {
  return [&m](std::uintptr_t address, void* out, std::size_t size) { return m.Read(address, out, size); };
}

// After EquipInit the local player's tac mod is the selection: the value of the tac mod slot of the record the handle names.
TEST(EquipInitTacMod, TheLocalRecordsTacModSlotIsTheSelection) {
  FakeMemory fake = MakeComponent();
  const std::optional<std::uint64_t> picked =
      LocalTacModAfterInit(Fact{kFmCs, kFmHandleIndex, kResultArg, true}, ReaderOf(fake));
  ASSERT_TRUE(picked.has_value());
  EXPECT_EQ(*picked, kFmTacMod);
  EXPECT_EQ(fake.lastAddress, kFmRecords + kFmDense * kFmRecordStride + kFmTacModOffset)
      << "the last read is the tac mod slot of the dense record";
}

// Another player's call names no selection, and nothing is read.
TEST(EquipInitTacMod, AnotherPlayersCallIsNoSelectionAndNothingIsRead) {
  FakeMemory fake = MakeComponent();
  EXPECT_FALSE(LocalTacModAfterInit(Fact{kFmCs, kFmHandleIndex, kResultArg, false}, ReaderOf(fake)).has_value());
  EXPECT_EQ(fake.reads, kNoCall);
}

// A handle whose generation the table does not hold still names the record its sparse index names: the game's setters and handlers
// read the index entry's dense word and nothing else, so the record the game wrote is this one (equipment_refire_rules.h, DenseIndex).
TEST(EquipInitTacMod, AStaleGenerationSelectsTheRecordTheGameReads) {
  FakeMemory fake = MakeComponent();
  const std::optional<std::uint64_t> picked =
      LocalTacModAfterInit(Fact{kFmCs, kFmHandleIndex | kFmStaleGeneration, kResultArg, true}, ReaderOf(fake));
  ASSERT_TRUE(picked.has_value());
  EXPECT_EQ(*picked, kFmTacMod);
}

// A handle whose high word is a nonzero generation still names the record its low word names: the reader takes the low word only, as
// the game's setters and handlers do. This is a baseline for the selection, and it passes whatever the high word is. Whether EquipInit's
// fifth argument carries a generation is NOT ESTABLISHED (see equip_init_targets.h).
TEST(EquipInitTacMod, ANonZeroHighWordSelectsTheRecordItsLowWordNames) {
  constexpr std::uint16_t kLiveGeneration = 3;
  FakeMemory fake = MakeComponent(kFmTacMod, kFmDense, kLiveGeneration);
  const std::uint32_t handle = kFmHandleIndex | (static_cast<std::uint32_t>(kLiveGeneration) << 16);
  const std::optional<std::uint64_t> picked = LocalTacModAfterInit(Fact{kFmCs, handle, kResultArg, true}, ReaderOf(fake));
  ASSERT_TRUE(picked.has_value());
  EXPECT_EQ(*picked, kFmTacMod);
}

// A dense index at or past the record count names no record (the release's DenseIndex refuses it).
TEST(EquipInitTacMod, ADenseIndexPastTheCountIsNoSelection) {
  FakeMemory fake = MakeComponent(kFmTacMod, kFmCount);
  EXPECT_FALSE(LocalTacModAfterInit(Fact{kFmCs, kFmHandleIndex, kResultArg, true}, ReaderOf(fake)).has_value());
}

// A tac mod slot holding nothing is a selection of none: present, and 0.
TEST(EquipInitTacMod, ALocalRecordWithNoTacModSelectsNone) {
  FakeMemory fake = MakeComponent(kFmNone);
  const std::optional<std::uint64_t> picked = LocalTacModAfterInit(Fact{kFmCs, kFmHandleIndex, kResultArg, true}, ReaderOf(fake));
  ASSERT_TRUE(picked.has_value());
  EXPECT_EQ(*picked, kFmNone);
}

// The release's pins are the numbers this file and the targets header write out: the layout the cases above depend on.
TEST(EquipInitTacMod, TheReleasesPinsAreTheLayoutThisFileWritesOut) {
  EXPECT_EQ(kFmIndexTableOffset, nevr_equipment_refire::kIndexTableOffset);
  EXPECT_EQ(kFmCountOffset, nevr_equipment_refire::kCountOffset);
  EXPECT_EQ(kFmRecordsOffset, nevr_equipment_refire::kRecordsOffset);
  EXPECT_EQ(kFmRecordStride, nevr_equipment_refire::kRecordStride);
  EXPECT_EQ(kFmTacModOffset, nevr_equipment_refire::kRecordValueOffset[static_cast<std::size_t>(nevr_equipment_refire::Slot::kTacMod)]);
  EXPECT_EQ(static_cast<std::size_t>(nevr_equipment_refire::Slot::kTacMod), 1u);
}

// A tac mod slot setter on the kept system, with the local player's handle, is this machine's pick after a change.
TEST(EquipInitTacMod, ALocalTacModSetterIsThePick) {
  const LocalEquipment kept = AfterInit(LocalEquipment{}, LocalFact(kCsArg, true));
  FakeReader reader;
  reader.value = kIndexArg;
  const std::optional<std::uint64_t> picked =
      LocalTacModFromSlotSet(kept, nevr_equipment_refire::Slot::kTacMod, kCsArg, kIndexArg, kFmTacModNonZeroPick, reader);
  ASSERT_TRUE(picked.has_value());
  EXPECT_EQ(*picked, kFmTacModNonZeroPick);
}

// The weapon and ordnance setters are never the tac mod pick, even on the local player.
TEST(EquipInitTacMod, ASetterOfAnotherSlotIsNoTacModPick) {
  const LocalEquipment kept = AfterInit(LocalEquipment{}, LocalFact(kCsArg, true));
  FakeReader reader;
  reader.value = kIndexArg;
  EXPECT_FALSE(LocalTacModFromSlotSet(kept, nevr_equipment_refire::Slot::kWeapon, kCsArg, kIndexArg, kFmTacMod, reader).has_value());
  EXPECT_FALSE(
      LocalTacModFromSlotSet(kept, nevr_equipment_refire::Slot::kOrdnance, kCsArg, kIndexArg, kFmTacMod, reader).has_value());
}

// A tac mod setter on another system, or for another player, is not this machine's pick.
TEST(EquipInitTacMod, ASetterOnAnotherSystemOrForAnotherPlayerIsNoPick) {
  const LocalEquipment kept = AfterInit(LocalEquipment{}, LocalFact(kCsArg, true));
  FakeReader reader;
  reader.value = kIndexArg;
  EXPECT_FALSE(
      LocalTacModFromSlotSet(kept, nevr_equipment_refire::Slot::kTacMod, kOtherCs, kIndexArg, kFmTacMod, reader).has_value());
  EXPECT_EQ(reader.calls, kNoCall) << "a setter on another system is not read";
  EXPECT_FALSE(
      LocalTacModFromSlotSet(kept, nevr_equipment_refire::Slot::kTacMod, kCsArg, kOtherPlayerIndex, kFmTacMod, reader).has_value());
}

// A setter to 0 on the local player clears the selection: a present value of none, not an absent pick.
TEST(EquipInitTacMod, ANoneSetterOnTheLocalPlayerIsASelectionOfNone) {
  const LocalEquipment kept = AfterInit(LocalEquipment{}, LocalFact(kCsArg, true));
  FakeReader reader;
  reader.value = kIndexArg;
  const std::optional<std::uint64_t> picked =
      LocalTacModFromSlotSet(kept, nevr_equipment_refire::Slot::kTacMod, kCsArg, kIndexArg, kFmNone, reader);
  ASSERT_TRUE(picked.has_value());
  EXPECT_EQ(*picked, kFmNone);
}

// With no system kept (no local EquipInit fact seen yet), no setter is the local pick, and nothing is read.
TEST(EquipInitTacMod, NoKeptSystemMeansNoSetterIsThePick) {
  FakeReader reader;
  reader.value = kIndexArg;
  EXPECT_FALSE(
      LocalTacModFromSlotSet(LocalEquipment{}, nevr_equipment_refire::Slot::kTacMod, kCsArg, kIndexArg, kFmTacMod, reader).has_value());
  EXPECT_EQ(reader.calls, kNoCall);
}

// The selection EquipInit loaded (brief 18, P2): the local record's tac mod slot, read after the call. The selection comes
// from the record's value and the fact alone; no log line is an input, so a profile line that names another tac mod cannot
// change it. The symbol is smoke's CSymbol64 (src/runtime/patch/ec_rules.h kSymSmoke), named here for the reader.
constexpr std::uint64_t kSmokeSymbol = 0xe32dc7c9d4804fb5ULL;
constexpr std::uint64_t kNoResult = 0;
constexpr std::uint64_t kEmptySlot = 0;
constexpr std::size_t kPinnedTacModOffset = 0x20;  // equipment_refire_rules.h kRecordValueOffset[1] (the tac mod slot)

TEST(EquipInitSelection, TheLocalRecordsTacModSlotIsTheSelection) {
  const Fact local{kCsArg, kIndexArg, kNoResult, true};
  EXPECT_EQ(SelectionAfterInit(local, kSmokeSymbol), kSmokeSymbol);
}

TEST(EquipInitSelection, AnotherPlayersRecordIsNoSelection) {
  const Fact other{kCsArg, kOtherPlayerIndex, kNoResult, false};
  EXPECT_EQ(SelectionAfterInit(other, kSmokeSymbol), kEmptySlot);
}

TEST(EquipInitSelection, AnEmptyTacModSlotIsNoSelection) {
  const Fact local{kCsArg, kIndexArg, kNoResult, true};
  EXPECT_EQ(SelectionAfterInit(local, kEmptySlot), kEmptySlot);
}

TEST(EquipInitSelection, TheTacModSlotIsTheRecordsPlus0x20) {
  EXPECT_EQ(kRecordTacModOffset, kPinnedTacModOffset);
}

// The slot-setter filter's verdict (src/runtime/combat/tac_pick.cpp runs it for every setter call): the local test, read once,
// and the pick, which only a local call of the tac mod setter makes. Every slot is covered, each with its own expected verdict.
constexpr std::uint64_t kSetterItem = 0x0BADC0FFEE15600DULL;  // the item the setter is called with
constexpr std::size_t kSlotsCovered = nevr_equipment_refire::kSlotCount;

TEST(EquipInitSetterCall, OnlyTheLocalTacModSetterPicksAndEveryLocalSlotIsLocal) {
  for (std::size_t k = 0; k < kSlotsCovered; ++k) {
    SCOPED_TRACE(k);
    const auto slot = static_cast<nevr_equipment_refire::Slot>(k);
    FakeReader reader;
    reader.value = kIndexArg;
    const SetterVerdict v = ReadSetterCall(LocalEquipment{kCsArg}, slot, kCsArg, kIndexArg, kSetterItem, reader);
    EXPECT_TRUE(v.local) << "a setter on the kept system with the local index sets this machine's own player";
    EXPECT_EQ(reader.calls, kOneCall) << "the component is read once";
    EXPECT_EQ(reader.seenCs, kCsArg);
    if (slot == nevr_equipment_refire::Slot::kTacMod) {
      ASSERT_TRUE(v.pick.has_value());
      EXPECT_EQ(*v.pick, kSetterItem) << "the pick is the item the setter was called with";
    } else {
      EXPECT_FALSE(v.pick.has_value()) << "a weapon or ordnance setter picks no tac mod";
    }
  }
}

TEST(EquipInitSetterCall, AnotherSystemIsNotLocalPicksNothingAndIsNotRead) {
  FakeReader reader;
  reader.value = kIndexArg;
  const SetterVerdict v =
      ReadSetterCall(LocalEquipment{kCsArg}, nevr_equipment_refire::Slot::kTacMod, kOtherCs, kIndexArg, kSetterItem, reader);
  EXPECT_FALSE(v.local);
  EXPECT_FALSE(v.pick.has_value());
  EXPECT_EQ(reader.calls, kNoCall);
}

TEST(EquipInitSetterCall, AnotherPlayersHandleIsNotLocalAndPicksNothing) {
  FakeReader reader;
  reader.value = kIndexArg;
  const SetterVerdict v = ReadSetterCall(LocalEquipment{kCsArg}, nevr_equipment_refire::Slot::kTacMod, kCsArg, kOtherPlayerIndex,
                                         kSetterItem, reader);
  EXPECT_FALSE(v.local);
  EXPECT_FALSE(v.pick.has_value());
}

TEST(EquipInitSetterCall, NoKeptSystemMeansNoSetterIsLocal) {
  FakeReader reader;
  reader.value = kIndexArg;
  const SetterVerdict v =
      ReadSetterCall(LocalEquipment{}, nevr_equipment_refire::Slot::kTacMod, kCsArg, kIndexArg, kSetterItem, reader);
  EXPECT_FALSE(v.local);
  EXPECT_FALSE(v.pick.has_value());
}

// What the observer does with one EquipInit call, given the local entry the edge read (found, its index, its tac mod slot).
constexpr std::uint64_t kEntryTacMod = 0xC8C33E4832761FBCULL;  // Repair Matrix's CSymbol64 (veilnet.cpp TacMod), named for the reader

TEST(EquipInitObservedInit, TheLocalEntryOfTheCallsIndexKeepsItsSystemAndSelectsItsTacMod) {
  const InitVerdict v =
      OnObservedInit(LocalEquipment{kOtherCs}, Fact{kCsArg, kIndexArg, kResultArg, false}, true, kIndexArg, kEntryTacMod);
  EXPECT_TRUE(v.own);
  EXPECT_EQ(v.state.cs, kCsArg) << "the call's component becomes the kept system";
  EXPECT_EQ(v.selection, kEntryTacMod) << "the selection is the entry's tac mod slot";
}

TEST(EquipInitObservedInit, NoLocalEntryChangesNothingAndSelectsNothing) {
  const InitVerdict v =
      OnObservedInit(LocalEquipment{kOtherCs}, Fact{kCsArg, kIndexArg, kResultArg, true}, false, kIndexArg, kEntryTacMod);
  EXPECT_FALSE(v.own);
  EXPECT_EQ(v.state.cs, kOtherCs) << "the kept system stays";
  EXPECT_EQ(v.selection, kEmptySlot);
}

TEST(EquipInitObservedInit, AnEntryOfAnotherIndexChangesNothingAndSelectsNothing) {
  const InitVerdict v = OnObservedInit(LocalEquipment{kOtherCs}, Fact{kCsArg, kOtherPlayerIndex, kResultArg, true}, true, kIndexArg,
                                       kEntryTacMod);
  EXPECT_FALSE(v.own);
  EXPECT_EQ(v.state.cs, kOtherCs);
  EXPECT_EQ(v.selection, kEmptySlot);
}

TEST(EquipInitObservedInit, TheCallsIndexIsComparedInItsLowWord) {
  const InitVerdict v = OnObservedInit(LocalEquipment{}, Fact{kCsArg, kJunkHighWord | kIndexArg, kResultArg, false}, true, kIndexArg,
                                       kEntryTacMod);
  EXPECT_TRUE(v.own);
  EXPECT_EQ(v.state.cs, kCsArg);
}

TEST(EquipInitObservedInit, AnOwnEntryWithAnEmptyTacModSlotKeepsTheSystemAndSelectsNone) {
  const InitVerdict v =
      OnObservedInit(LocalEquipment{kOtherCs}, Fact{kCsArg, kIndexArg, kResultArg, false}, true, kIndexArg, kEmptySlot);
  EXPECT_TRUE(v.own);
  EXPECT_EQ(v.state.cs, kCsArg);
  EXPECT_EQ(v.selection, kEmptySlot);
}

}  // namespace
