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
using nevr_combat_equipment::kEquipRecordTacModOffset;
using nevr_combat_equipment::kEquipTacModSlot;
using nevr_combat_equipment::kEquipCsEntriesOffset;
using nevr_combat_equipment::kEquipCsEntryStride;
using nevr_combat_equipment::kEquipCsMapEntryStride;
using nevr_combat_equipment::kEquipCsMapOffset;
using nevr_combat_equipment::equip_init::RecordAddressOf;
using nevr_combat_equipment::equip_init::SelectionAfterInit;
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

// A null component is never read through (veilnet.cpp's LocalEntry refuses it): the original still runs, the reader is not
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

// The slot-setter filter's local test (veilnet.cpp FilterSlot's `local`).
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

// The tac mod the local player selected, from equipment state (ADR 0051 rule 1), not from a log line. The fake record holds
// one symbol per slot, each distinct, so a read of a neighbouring slot returns a symbol the case does not expect.
constexpr std::uint64_t kFakeRecordAddr = 0x5A0000000;
constexpr std::uint64_t kFakeWeaponSlot = 0x18;    // the weapon slot (veilnet.cpp kSlotOffset[0])
constexpr std::uint64_t kFakeTacModSlot = 0x20;    // the tac mod slot (veilnet.cpp kSlotOffset[1])
constexpr std::uint64_t kFakeOrdnanceSlot = 0x28;  // the ordnance slot (veilnet.cpp kSlotOffset[2])
constexpr std::uint64_t kFakeWeaponSym = 0x1111111111111111;
constexpr std::uint64_t kFakeTacModSym = 0x0123456789ABCDEF;
constexpr std::uint64_t kFakeOrdnanceSym = 0x2222222222222222;
constexpr std::uint64_t kUnmappedWord = 0xBADBADBADBADBAD;
constexpr std::uint64_t kNoneSym = 0;   // the symbol of "no tac mod": a slot set to 0
constexpr int kSlotWeapon = 0;
constexpr int kSlotOrdnance = 2;

// A fake record: its lookup and its words, counted, so a case says what was read and from which address.
struct FakeRecord {
  std::uint64_t record = kFakeRecordAddr;
  std::uint64_t tacMod = kFakeTacModSym;
  std::uint64_t weapon = kFakeWeaponSym;
  std::uint64_t ordnance = kFakeOrdnanceSym;
  std::size_t lookups = 0;
  std::size_t reads = 0;
  std::uint64_t lastRead = 0;
  std::uint64_t seenCs = 0;
  std::uint32_t seenIndex = 0;

  std::uint64_t Lookup(std::uint64_t cs, std::uint32_t index) {
    ++lookups;
    seenCs = cs;
    seenIndex = index;
    return record;
  }
  std::uint64_t Read(std::uint64_t address) {
    ++reads;
    lastRead = address;
    if (address == record + kFakeWeaponSlot) return weapon;
    if (address == record + kFakeTacModSlot) return tacMod;
    if (address == record + kFakeOrdnanceSlot) return ordnance;
    return kUnmappedWord;
  }
};

auto LookupIn(FakeRecord& fake) {
  return [&fake](std::uint64_t cs, std::uint32_t index) { return fake.Lookup(cs, index); };
}
auto ReadIn(FakeRecord& fake) {
  return [&fake](std::uint64_t address) { return fake.Read(address); };
}

// After EquipInit the local player's tac mod slot is the selection: the one read is that slot of the record the lookup gives.
TEST(EquipInitTacMod, TheLocalRecordsTacModSlotIsTheSelection) {
  FakeRecord fake;
  const std::optional<std::uint64_t> picked = LocalTacModAfterInit(LocalFact(kCsArg, true), LookupIn(fake), ReadIn(fake));
  ASSERT_TRUE(picked.has_value());
  EXPECT_EQ(*picked, kFakeTacModSym);
  EXPECT_EQ(fake.reads, kOneCall);
  EXPECT_EQ(fake.lastRead, kFakeRecordAddr + kFakeTacModSlot) << "the read is the tac mod slot, not a neighbour";
  EXPECT_EQ(fake.seenCs, kCsArg);
  EXPECT_EQ(fake.seenIndex, kIndexArg);
}

// Another player's call names no selection: nothing is looked up and nothing is read.
TEST(EquipInitTacMod, AnotherPlayersCallIsNoSelectionAndNothingIsRead) {
  FakeRecord fake;
  EXPECT_FALSE(LocalTacModAfterInit(LocalFact(kCsArg, false), LookupIn(fake), ReadIn(fake)).has_value());
  EXPECT_EQ(fake.lookups, kNoCall);
  EXPECT_EQ(fake.reads, kNoCall);
}

// A local call whose lookup gives no record is no selection, and nothing is read through the null record.
TEST(EquipInitTacMod, ANullRecordIsNoSelectionAndNothingIsRead) {
  FakeRecord fake;
  fake.record = 0;
  EXPECT_FALSE(LocalTacModAfterInit(LocalFact(kCsArg, true), LookupIn(fake), ReadIn(fake)).has_value());
  EXPECT_EQ(fake.lookups, kOneCall);
  EXPECT_EQ(fake.reads, kNoCall);
}

// A local record whose tac mod slot is 0 selects none: the value is present and 0, not absent.
TEST(EquipInitTacMod, ALocalRecordWithNoTacModSelectsNone) {
  FakeRecord fake;
  fake.tacMod = kNoneSym;
  const std::optional<std::uint64_t> picked = LocalTacModAfterInit(LocalFact(kCsArg, true), LookupIn(fake), ReadIn(fake));
  ASSERT_TRUE(picked.has_value());
  EXPECT_EQ(*picked, kNoneSym);
}

// The pins agree with the layout this file writes out: the tac mod slot's offset and the tac mod setter's slot index.
// The seam's tac-mod offset is the release's record offset (kRecordTacModOffset, equipment_refire_rules.h); one number, two homes.
TEST(EquipInitTacMod, TheTacModOffsetIsTheReleasesRecordOffset) {
  EXPECT_EQ(kEquipRecordTacModOffset, kRecordTacModOffset);
}

TEST(EquipInitTacMod, ThePinsAreTheTacModSlotAndItsSetter) {
  EXPECT_EQ(kEquipRecordTacModOffset, kFakeTacModSlot);
  EXPECT_EQ(kEquipTacModSlot, 1);
}

// A tac mod slot setter on the kept system, with the local player's handle, is this machine's pick after a change.
TEST(EquipInitTacMod, ALocalTacModSetterIsThePick) {
  const LocalEquipment kept = AfterInit(LocalEquipment{}, LocalFact(kCsArg, true));
  FakeReader reader;
  reader.value = kIndexArg;
  const std::optional<std::uint64_t> picked =
      LocalTacModFromSlotSet(kept, kEquipTacModSlot, kCsArg, kIndexArg, kFakeTacModSym, reader);
  ASSERT_TRUE(picked.has_value());
  EXPECT_EQ(*picked, kFakeTacModSym);
}

// The weapon and ordnance setters are never the tac mod pick, even on the local player.
TEST(EquipInitTacMod, ASetterOfAnotherSlotIsNoTacModPick) {
  const LocalEquipment kept = AfterInit(LocalEquipment{}, LocalFact(kCsArg, true));
  FakeReader reader;
  reader.value = kIndexArg;
  EXPECT_FALSE(LocalTacModFromSlotSet(kept, kSlotWeapon, kCsArg, kIndexArg, kFakeWeaponSym, reader).has_value());
  EXPECT_FALSE(LocalTacModFromSlotSet(kept, kSlotOrdnance, kCsArg, kIndexArg, kFakeOrdnanceSym, reader).has_value());
}

// A tac mod setter on another system, or for another player, is not this machine's pick.
TEST(EquipInitTacMod, ASetterOnAnotherSystemOrForAnotherPlayerIsNoPick) {
  const LocalEquipment kept = AfterInit(LocalEquipment{}, LocalFact(kCsArg, true));
  FakeReader reader;
  reader.value = kIndexArg;
  EXPECT_FALSE(LocalTacModFromSlotSet(kept, kEquipTacModSlot, kOtherCs, kIndexArg, kFakeTacModSym, reader).has_value());
  EXPECT_EQ(reader.calls, kNoCall) << "a setter on another system is not read";
  EXPECT_FALSE(LocalTacModFromSlotSet(kept, kEquipTacModSlot, kCsArg, kOtherPlayerIndex, kFakeTacModSym, reader).has_value());
}

// A setter to 0 on the local player clears the selection: a present value of none, not an absent pick.
TEST(EquipInitTacMod, ANoneSetterOnTheLocalPlayerIsASelectionOfNone) {
  const LocalEquipment kept = AfterInit(LocalEquipment{}, LocalFact(kCsArg, true));
  FakeReader reader;
  reader.value = kIndexArg;
  const std::optional<std::uint64_t> picked = LocalTacModFromSlotSet(kept, kEquipTacModSlot, kCsArg, kIndexArg, kNoneSym, reader);
  ASSERT_TRUE(picked.has_value());
  EXPECT_EQ(*picked, kNoneSym);
}

// With no system kept (no local EquipInit fact seen yet), no setter is the local pick, and nothing is read.
TEST(EquipInitTacMod, NoKeptSystemMeansNoSetterIsThePick) {
  FakeReader reader;
  reader.value = kIndexArg;
  EXPECT_FALSE(
      LocalTacModFromSlotSet(LocalEquipment{}, kEquipTacModSlot, kCsArg, kIndexArg, kFakeTacModSym, reader).has_value());
  EXPECT_EQ(reader.calls, kNoCall);
}

// The record locator (RecordAddressOf): the u16 map at cs+0xC8 (a pointer), the entries at cs+0xF8 (a pointer), 4 bytes per map
// entry, 0x58 bytes per record (veilnet.cpp LocalEntry; nevr-pm's reads of 0x140d43f0f and 0x140c78f1d, relayed). The test's own
// numbers below are written out, not taken from the header. A decoy word sits at cs+0x80, where the refuted locator read.
constexpr std::uint64_t kLocMapOffset = 0xC8;
constexpr std::uint64_t kLocEntriesOffset = 0xF8;
constexpr std::uint64_t kLocMapStride = 4;
constexpr std::uint64_t kLocStride = 0x58;
constexpr std::uint64_t kLocDecoyOffset = 0x80;
constexpr std::uint64_t kLocDecoyWord = 0xDECDECDECDEC;
constexpr std::uint64_t kLocCs = 0x700000000;
constexpr std::uint64_t kLocMapPtr = 0x800000000;
constexpr std::uint64_t kLocEntriesPtr = 0x900000000;
constexpr std::uint32_t kLocIndexA = 5;
constexpr std::uint64_t kLocRecordA = 3;   // the entry the map names for kLocIndexA
constexpr std::uint64_t kLocZeroCs = 0;

// A fake component: its words and halves by address, and every address read, in order.
struct FakeComponent {
  std::map<std::uint64_t, std::uint64_t> words;
  std::map<std::uint64_t, std::uint16_t> halves;
  std::vector<std::uint64_t> addresses;

  std::uint64_t Read64(std::uint64_t address) {
    addresses.push_back(address);
    const auto it = words.find(address);
    return it == words.end() ? 0 : it->second;
  }
  std::uint16_t Read16(std::uint64_t address) {
    addresses.push_back(address);
    const auto it = halves.find(address);
    return it == halves.end() ? 0 : it->second;
  }
};

FakeComponent MakeComponent() {
  FakeComponent fake;
  fake.words[kLocCs + kLocMapOffset] = kLocMapPtr;
  fake.words[kLocCs + kLocEntriesOffset] = kLocEntriesPtr;
  fake.words[kLocCs + kLocDecoyOffset] = kLocDecoyWord;
  fake.halves[kLocMapPtr + kLocIndexA * kLocMapStride] = static_cast<std::uint16_t>(kLocRecordA);
  return fake;
}

auto Read64Of(FakeComponent& fake) {
  return [&fake](std::uint64_t address) { return fake.Read64(address); };
}
auto Read16Of(FakeComponent& fake) {
  return [&fake](std::uint64_t address) { return fake.Read16(address); };
}

// The record a local index names is the entry the map gives that index, in the entries the component holds.
TEST(EquipInitRecordLocator, TheRecordIsTheEntryTheMapNamesForTheIndex) {
  FakeComponent fake = MakeComponent();
  EXPECT_EQ(RecordAddressOf(kLocCs, kLocIndexA, Read64Of(fake), Read16Of(fake)), kLocEntriesPtr + kLocRecordA * kLocStride);
}

// The map is read at cs+0xC8, the entries at cs+0xF8, then the map's entry; the word at cs+0x80 is never read.
TEST(EquipInitRecordLocator, TheMapAndEntriesAreReadAtTheirOffsetsAndNotTheDecoy) {
  FakeComponent fake = MakeComponent();
  RecordAddressOf(kLocCs, kLocIndexA, Read64Of(fake), Read16Of(fake));
  const std::vector<std::uint64_t> expected = {kLocCs + kLocMapOffset, kLocCs + kLocEntriesOffset,
                                               kLocMapPtr + kLocIndexA * kLocMapStride};
  EXPECT_EQ(fake.addresses, expected);
}

// A null map or a null entries pointer names no record.
TEST(EquipInitRecordLocator, ANullMapOrNullEntriesIsNoRecord) {
  FakeComponent noMap = MakeComponent();
  noMap.words[kLocCs + kLocMapOffset] = 0;
  EXPECT_EQ(RecordAddressOf(kLocCs, kLocIndexA, Read64Of(noMap), Read16Of(noMap)), 0u);
  FakeComponent noEntries = MakeComponent();
  noEntries.words[kLocCs + kLocEntriesOffset] = 0;
  EXPECT_EQ(RecordAddressOf(kLocCs, kLocIndexA, Read64Of(noEntries), Read16Of(noEntries)), 0u);
}

// A null component is no record, even where the words it would read are set.
TEST(EquipInitRecordLocator, ANullComponentIsNoRecordEvenWhereItsWordsAreSet) {
  FakeComponent fake = MakeComponent();
  fake.words[kLocZeroCs + kLocMapOffset] = kLocMapPtr;
  fake.words[kLocZeroCs + kLocEntriesOffset] = kLocEntriesPtr;
  EXPECT_EQ(RecordAddressOf(kLocZeroCs, kLocIndexA, Read64Of(fake), Read16Of(fake)), 0u);
  EXPECT_TRUE(fake.addresses.empty()) << "a null component is not read through";
}

// The no-player index names no record, and nothing is read for it.
TEST(EquipInitRecordLocator, TheNoPlayerIndexIsNoRecordAndNothingIsRead) {
  FakeComponent fake = MakeComponent();
  EXPECT_EQ(RecordAddressOf(kLocCs, kNoPlayerRecord, Read64Of(fake), Read16Of(fake)), 0u);
  EXPECT_TRUE(fake.addresses.empty());
}

// The index is its low word (the 16-bit mask): each of the high bits, set alone with the local index, names the same record.
constexpr std::size_t kLocHighBitFirst = 16;
constexpr std::size_t kLocIndexBits = 32;
TEST(EquipInitRecordLocator, TheIndexIsItsLowWordForEveryHighBit) {
  FakeComponent fake = MakeComponent();
  const std::uint64_t expected = kLocEntriesPtr + kLocRecordA * kLocStride;
  for (std::size_t bit = kLocHighBitFirst; bit < kLocIndexBits; ++bit) {
    SCOPED_TRACE("high bit " + std::to_string(bit));
    const std::uint32_t index = kLocIndexA | (static_cast<std::uint32_t>(1) << bit);
    EXPECT_EQ(RecordAddressOf(kLocCs, index, Read64Of(fake), Read16Of(fake)), expected);
  }
}

// The header's locator pins are the offsets and strides this file writes out.
TEST(EquipInitRecordLocator, ThePinsAreTheLocatorsOffsetsAndStrides) {
  EXPECT_EQ(kEquipCsMapOffset, kLocMapOffset);
  EXPECT_EQ(kEquipCsEntriesOffset, kLocEntriesOffset);
  EXPECT_EQ(kEquipCsMapEntryStride, kLocMapStride);
  EXPECT_EQ(kEquipCsEntryStride, kLocStride);
}

// The chain: the located record's tac mod slot is the selection after EquipInit (the locator feeds LocalTacModAfterInit).
TEST(EquipInitRecordLocator, TheLocalTacModIsReadThroughTheLocatedRecord) {
  FakeComponent fake = MakeComponent();
  const std::uint64_t record = kLocEntriesPtr + kLocRecordA * kLocStride;
  fake.words[record + kFakeTacModSlot] = kFakeTacModSym;
  const Fact fact{kLocCs, kLocIndexA, kResultArg, true};
  const auto recordOf = [&fake](std::uint64_t cs, std::uint32_t index) {
    return RecordAddressOf(cs, index, Read64Of(fake), Read16Of(fake));
  };
  const std::optional<std::uint64_t> picked = LocalTacModAfterInit(fact, recordOf, Read64Of(fake));
  ASSERT_TRUE(picked.has_value());
  EXPECT_EQ(*picked, kFakeTacModSym);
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

}  // namespace
