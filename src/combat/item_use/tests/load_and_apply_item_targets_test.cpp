// Tests for combat/item_use/load_and_apply_item_targets.h: the table holds what was read from echovr.exe (the bytes, the decoded
// instructions and the offsets the header's comment names), each recorded call reaches its callee by its own rel32, and the extent
// and the layouts are the ones read. The SDK's EquipChassisCheck address is a second home for one of the table's numbers, compared
// here by its literal value from sdk/include/nevr/pc/address_registry.h.
#include "combat/item_use/load_and_apply_item_targets.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

namespace iu = nevr_combat_item_use;

namespace {

// Widths of the instructions and fields the tests add up.
constexpr std::size_t kPrologueLength = 16;
constexpr std::size_t kMovRaxRspBytes = 3;
constexpr std::size_t kStoreHomeBytes = 4;
constexpr std::size_t kStoreEdxBytes = 3;
constexpr std::size_t kStoreRcxBytes = 4;
constexpr std::size_t kStoreRcxCutBytes = 2;
constexpr std::size_t kLastByteIndexFromEnd = 1;
constexpr std::size_t kU16Bytes = 2;
constexpr std::size_t kU32Bytes = 4;
constexpr std::size_t kU64Bytes = 8;
constexpr std::size_t kF32Bytes = 4;
constexpr std::size_t kCallerSiteCount = 6;
constexpr std::size_t kInnerCallSiteCount = 6;

// The six direct callers' function starts (ReVault names in the header, section 4), and the two literals the body's log lines read.
constexpr std::uint64_t kExpectedApplyLoadoutItems = 0x140154c00;
constexpr std::uint64_t kExpectedCallerCab3b0 = 0x140cab3b0;
constexpr std::uint64_t kExpectedCallerA190 = 0x140d0a190;
constexpr std::uint64_t kExpectedCallerA900 = 0x140d0a900;
constexpr std::uint64_t kExpectedCallerD150 = 0x140d0d150;
constexpr std::uint64_t kExpectedCaller23dc0 = 0x140d23dc0;
constexpr std::uint64_t kExpectedLiteralLoadAndApply = 0x141cb3448;
constexpr std::uint64_t kExpectedLiteralUnknownSlot = 0x1416e0b88;

// The first sixteen bytes as read: MOV RAX,RSP / MOV [RAX+0x20],R9 / MOV [RAX+0x18],R8 / MOV [RAX+0x10],EDX / MOV [RAX+8],RCX, cut
// after its first two bytes (48 89).
constexpr std::array<std::uint8_t, kMovRaxRspBytes> kMovRaxRsp = {0x48, 0x8b, 0xc4};
constexpr std::array<std::uint8_t, kStoreHomeBytes> kStoreR9Home = {0x4c, 0x89, 0x48, 0x20};
constexpr std::array<std::uint8_t, kStoreHomeBytes> kStoreR8Home = {0x4c, 0x89, 0x40, 0x18};
constexpr std::array<std::uint8_t, kStoreEdxBytes> kStoreEdxHome = {0x89, 0x50, 0x10};
constexpr std::array<std::uint8_t, kStoreRcxCutBytes> kStoreRcxHomeCut = {0x48, 0x89};
constexpr std::size_t kStoreR9Offset = kMovRaxRspBytes;
constexpr std::size_t kStoreR8Offset = kStoreR9Offset + kStoreHomeBytes;
constexpr std::size_t kStoreEdxOffset = kStoreR8Offset + kStoreHomeBytes;
constexpr std::size_t kStoreRcxOffset = kStoreEdxOffset + kStoreEdxBytes;
constexpr std::size_t kWholeInstructionsEnd = kStoreRcxOffset + kStoreRcxBytes;
constexpr std::uint8_t kHomeSlotR9Displacement = 0x20;
constexpr std::uint8_t kHomeSlotR8Displacement = 0x18;
constexpr std::uint8_t kHomeSlotEdxDisplacement = 0x10;
constexpr std::uint64_t kExpectedPushRbpVa = 0x140d0d182;

// The epilogue as read: ADD RSP / POP R15 / R14 / R13 / R12 / RDI / RSI / RBX / RBP / RET. Its last seven bytes are past ReVault's size.
constexpr std::array<std::uint8_t, 7> kEpilogueTail = {0x41, 0x5c, 0x5f, 0x5e, 0x5b, 0x5d, 0xc3};
constexpr std::size_t kEpilogueTailLength = 7;
constexpr std::size_t kRetInstructionLength = 1;
constexpr std::uint8_t kRetOpcode = 0xc3;
constexpr std::uint64_t kExpectedRetVa = 0x140d0dbc6;
constexpr std::uint32_t kExpectedExtentBytes = 2647;
constexpr std::uint32_t kReVaultSizeField = 2640;

// The SDK's EquipChassisCheck (sdk/include/nevr/pc/address_registry.h:174) and the JZ it names.
constexpr std::uint64_t kSdkEquipChassisCheckVa = 0x140D0D1FB;
constexpr std::uint8_t kJzRel8Opcode = 0x74;
constexpr std::size_t kJzLength = 2;
constexpr std::int32_t kExpectedEquipChassisRel8 = 0x58;
constexpr std::uint64_t kExpectedEquipChassisSkipTarget = 0x140d0d255;

// The TaggedSymbol read: the hash word is the aligned eight bytes below the literal (AND RDX,-8); the literal sits seven bytes in.
constexpr std::uint64_t kTagMask = 7;
constexpr std::uint64_t kExpectedHashWordAligned = 0x141cb3420;
constexpr std::uint64_t kExpectedNetStandardChassisLiteral = 0x141cb3427;

// Offsets read from the instructions the header names.
constexpr std::size_t kExpectedThisSpace = 0x80;
constexpr std::size_t kExpectedThisOwner = 0xb8;
constexpr std::size_t kExpectedThisResource = 0xc0;
constexpr std::size_t kExpectedThisHandleTable = 0xd0;
constexpr std::size_t kExpectedThisPool = 0x100;
constexpr std::size_t kExpectedSpaceClock = 0x10;
constexpr std::size_t kExpectedSpaceFlags = 0xc40;
constexpr std::size_t kExpectedClockMicroseconds = 0x28;
constexpr std::size_t kExpectedRecordStride = 0x1c0;
constexpr std::size_t kExpectedRecordDataRow = 0x40;
constexpr std::size_t kExpectedRecordBracerA = 0x70;
constexpr std::size_t kExpectedRecordBracerB = 0x80;
constexpr std::size_t kExpectedRecordLoader = 0xe8;
constexpr std::size_t kExpectedRecordSlots = 0x170;
constexpr std::size_t kExpectedSlotStride = 0x30;
constexpr std::size_t kExpectedSlotFlags = 0x8;
constexpr std::size_t kExpectedSlotBodyType = 0xc;
constexpr std::size_t kExpectedSlotCurrent = 0x10;
constexpr std::size_t kExpectedSlotPrevious = 0x18;
constexpr std::size_t kExpectedSlotPending = 0x20;
constexpr std::size_t kExpectedSlotDelay = 0x28;
constexpr std::size_t kExpectedSlotStartTime = 0x2c;
constexpr std::uint32_t kExpectedFlagLoading = 0x1;
constexpr std::uint32_t kExpectedFlagWaiting = 0x2;
constexpr std::uint32_t kExpectedFlagInstant = 0x8;
constexpr std::uint32_t kExpectedFlagInstantClear = 0xc;
constexpr std::size_t kExpectedRewardEntryStride = 0x298;
constexpr std::size_t kExpectedRewardType = 0x68;
constexpr std::size_t kExpectedRewardBaseMaterial = 0x140;
constexpr std::size_t kExpectedRewardTextures = 0x1b0;
constexpr std::size_t kExpectedRewardTextureCount = 0x1e0;
constexpr std::size_t kExpectedDataRowStride = 0x80;
constexpr std::size_t kExpectedDataDelay = 0x44;

// The slot symbol globals the slot compares read (FACT: their addresses in the instructions).
constexpr std::uint64_t kExpectedSymbolChassis = 0x1420d37d8;
constexpr std::uint64_t kExpectedSymbolBracer = 0x1420d3678;
constexpr std::uint64_t kExpectedSymbolBooster = 0x1420d3530;

// The slot-row relations: a field starts where the one before it ends.
constexpr std::size_t kSlotBodyTypePadBytes = 2;

template <std::size_t N>
bool SameBytes(const std::array<std::uint8_t, N>& expected, std::size_t at) {
  return std::equal(expected.begin(), expected.end(), iu::kLoadAndApplyItemPrologue.begin() + static_cast<std::ptrdiff_t>(at));
}

}  // namespace

TEST(LoadAndApplyItemTargets, PrologueSixteenBytesAreTheDecodedInstructions) {
  EXPECT_EQ(iu::kPrologueBytes, kPrologueLength);
  EXPECT_TRUE(SameBytes(kMovRaxRsp, 0));
  EXPECT_TRUE(SameBytes(kStoreR9Home, kStoreR9Offset));
  EXPECT_TRUE(SameBytes(kStoreR8Home, kStoreR8Offset));
  EXPECT_TRUE(SameBytes(kStoreEdxHome, kStoreEdxOffset));
  EXPECT_TRUE(SameBytes(kStoreRcxHomeCut, kStoreRcxOffset));
  EXPECT_EQ(kStoreRcxOffset + kStoreRcxHomeCut.size(), iu::kPrologueBytes);
  EXPECT_EQ(iu::kLoadAndApplyItemPrologue[kStoreR9Offset + kStoreHomeBytes - kLastByteIndexFromEnd], kHomeSlotR9Displacement);
  EXPECT_EQ(iu::kLoadAndApplyItemPrologue[kStoreR8Offset + kStoreHomeBytes - kLastByteIndexFromEnd], kHomeSlotR8Displacement);
  EXPECT_EQ(iu::kLoadAndApplyItemPrologue[kStoreEdxOffset + kStoreEdxBytes - kLastByteIndexFromEnd], kHomeSlotEdxDisplacement);
}

TEST(LoadAndApplyItemTargets, InstructionBoundaryIsTheEndOfTheRcxHomeStore) {
  EXPECT_EQ(iu::kInstructionBoundary, kWholeInstructionsEnd);
  EXPECT_GT(iu::kInstructionBoundary, iu::kPrologueBytes);
  EXPECT_EQ(iu::kInstructionBoundaryVa, kExpectedPushRbpVa);
  EXPECT_EQ(iu::kInstructionBoundaryVa, iu::kLoadAndApplyItem + iu::kInstructionBoundary);
}

TEST(LoadAndApplyItemTargets, ExtentIsTheStoredSizePlusTheEpilogueAndEndsAtTheRet) {
  EXPECT_EQ(iu::kReVaultSizeField, kReVaultSizeField);
  EXPECT_EQ(iu::kEpilogueBytes, kEpilogueTailLength);
  EXPECT_EQ(iu::kLoadAndApplyItemSize, kReVaultSizeField + kEpilogueTailLength);
  EXPECT_EQ(iu::kLoadAndApplyItemSize, kExpectedExtentBytes);
  EXPECT_EQ(iu::kLoadAndApplyItem + iu::kLoadAndApplyItemSize - kRetInstructionLength, kExpectedRetVa);
  EXPECT_EQ(iu::kEpilogueTail[kEpilogueTailLength - kRetInstructionLength], kRetOpcode);
  EXPECT_TRUE(std::equal(kEpilogueTail.begin(), kEpilogueTail.end(), iu::kEpilogueTail.begin()));
  EXPECT_EQ(iu::kLoadAndApplyItem + kReVaultSizeField, kExpectedRetVa + kRetInstructionLength - kEpilogueTailLength);
  EXPECT_TRUE(iu::InsideLoadAndApplyItem(iu::kLoadAndApplyItem));
  EXPECT_TRUE(iu::InsideLoadAndApplyItem(kExpectedRetVa));
  EXPECT_FALSE(iu::InsideLoadAndApplyItem(kExpectedRetVa + kRetInstructionLength));
  EXPECT_FALSE(iu::InsideLoadAndApplyItem(iu::kLoadAndApplyItem - kRetInstructionLength));
}

TEST(LoadAndApplyItemTargets, EveryCallerSiteDecodesToTheFunction) {
  for (const iu::CallSite& site : iu::kCallerSites) {
    EXPECT_TRUE(iu::CallDecodes(site)) << std::hex << site.va;
    EXPECT_EQ(site.callee, iu::kLoadAndApplyItem);
    EXPECT_FALSE(iu::InsideLoadAndApplyItem(site.va)) << std::hex << site.va;
    EXPECT_NE(site.caller, iu::kLoadAndApplyItem);
  }
  EXPECT_EQ(iu::kCallerSites.size(), kCallerSiteCount);
}

TEST(LoadAndApplyItemTargets, EveryInnerCallDecodesToItsCalleeAndSitsInside) {
  for (const iu::CallSite& site : iu::kInnerCallSites) {
    EXPECT_TRUE(iu::CallDecodes(site)) << std::hex << site.va;
    EXPECT_TRUE(iu::InsideLoadAndApplyItem(site.va)) << std::hex << site.va;
  }
  EXPECT_EQ(iu::kInnerCallSites.size(), kInnerCallSiteCount);
}

TEST(LoadAndApplyItemTargets, InnerCallsAreInTheOrderTheBodyMakesThem) {
  EXPECT_LT(iu::kFlagCallSite.va, iu::kFindItemCallSite.va);
  EXPECT_LT(iu::kFindItemCallSite.va, iu::kFindSlotCallSite.va);
  EXPECT_LT(iu::kFindSlotCallSite.va, iu::kLoadAndApplyLogSite.va);
  EXPECT_LT(iu::kLoadAndApplyLogSite.va, iu::kLocalUserCallSite.va);
  EXPECT_LT(iu::kLocalUserCallSite.va, iu::kRewardFirstPersonCallSite.va);
}

TEST(LoadAndApplyItemTargets, ObjectAndRecordOffsetsAreTheOnesRead) {
  EXPECT_EQ(iu::kThisSpace, kExpectedThisSpace);
  EXPECT_EQ(iu::kThisOwner, kExpectedThisOwner);
  EXPECT_EQ(iu::kThisResource, kExpectedThisResource);
  EXPECT_EQ(iu::kThisHandleTable, kExpectedThisHandleTable);
  EXPECT_EQ(iu::kThisPool, kExpectedThisPool);
  EXPECT_EQ(iu::kSpaceClock, kExpectedSpaceClock);
  EXPECT_EQ(iu::kSpaceFlags, kExpectedSpaceFlags);
  EXPECT_EQ(iu::kClockMicroseconds, kExpectedClockMicroseconds);
  EXPECT_EQ(iu::kRecordStride, kExpectedRecordStride);
  EXPECT_EQ(iu::kRecordDataRow, kExpectedRecordDataRow);
  EXPECT_EQ(iu::kRecordBracerA, kExpectedRecordBracerA);
  EXPECT_EQ(iu::kRecordBracerB, kExpectedRecordBracerB);
  EXPECT_EQ(iu::kRecordLoader, kExpectedRecordLoader);
  EXPECT_EQ(iu::kRecordSlots, kExpectedRecordSlots);
  EXPECT_LT(iu::kRecordLoader, iu::kRecordSlots);
  EXPECT_LT(iu::kRecordSlots, iu::kRecordStride);
  EXPECT_LT(iu::kRecordBracerA, iu::kRecordBracerB);
}

TEST(LoadAndApplyItemTargets, SlotRowLayoutTilesItsStride) {
  EXPECT_EQ(iu::kSlotStride, kExpectedSlotStride);
  EXPECT_EQ(iu::kSlotFlags, kExpectedSlotFlags);
  EXPECT_EQ(iu::kSlotBodyType, kExpectedSlotBodyType);
  EXPECT_EQ(iu::kSlotCurrent, kExpectedSlotCurrent);
  EXPECT_EQ(iu::kSlotPrevious, kExpectedSlotPrevious);
  EXPECT_EQ(iu::kSlotPending, kExpectedSlotPending);
  EXPECT_EQ(iu::kSlotDelay, kExpectedSlotDelay);
  EXPECT_EQ(iu::kSlotStartTime, kExpectedSlotStartTime);
  EXPECT_EQ(iu::kSlotBodyType, iu::kSlotFlags + kU32Bytes);
  EXPECT_EQ(iu::kSlotCurrent, iu::kSlotBodyType + kU16Bytes + kSlotBodyTypePadBytes);
  EXPECT_EQ(iu::kSlotPrevious, iu::kSlotCurrent + kU64Bytes);
  EXPECT_EQ(iu::kSlotPending, iu::kSlotPrevious + kU64Bytes);
  EXPECT_EQ(iu::kSlotDelay, iu::kSlotPending + kU64Bytes);
  EXPECT_EQ(iu::kSlotStartTime, iu::kSlotDelay + kF32Bytes);
  EXPECT_EQ(iu::kSlotStride, iu::kSlotStartTime + kF32Bytes);
}

TEST(LoadAndApplyItemTargets, SlotFlagBitsAreDisjointAndTheInstantMaskCoversInstant) {
  EXPECT_EQ(iu::kSlotFlagLoading, kExpectedFlagLoading);
  EXPECT_EQ(iu::kSlotFlagWaiting, kExpectedFlagWaiting);
  EXPECT_EQ(iu::kSlotFlagInstant, kExpectedFlagInstant);
  EXPECT_EQ(iu::kSlotFlagInstantClear, kExpectedFlagInstantClear);
  EXPECT_EQ(iu::kSlotFlagLoading & iu::kSlotFlagWaiting, 0U);
  EXPECT_EQ(iu::kSlotFlagLoading & iu::kSlotFlagInstant, 0U);
  EXPECT_EQ(iu::kSlotFlagWaiting & iu::kSlotFlagInstant, 0U);
  EXPECT_EQ(iu::kSlotFlagInstantClear & iu::kSlotFlagInstant, iu::kSlotFlagInstant);
  EXPECT_EQ(iu::kSlotFlagInstantClear & iu::kSlotFlagLoading, 0U);
}

TEST(LoadAndApplyItemTargets, RewardEntryAndDataRowOffsetsAreTheOnesRead) {
  EXPECT_EQ(iu::kRewardEntryStride, kExpectedRewardEntryStride);
  EXPECT_EQ(iu::kRewardType, kExpectedRewardType);
  EXPECT_EQ(iu::kRewardBaseMaterial, kExpectedRewardBaseMaterial);
  EXPECT_EQ(iu::kRewardTextures, kExpectedRewardTextures);
  EXPECT_EQ(iu::kRewardTextureCount, kExpectedRewardTextureCount);
  EXPECT_EQ(iu::kDataRowStride, kExpectedDataRowStride);
  EXPECT_EQ(iu::kDataDelay, kExpectedDataDelay);
  EXPECT_LT(iu::kRewardType, iu::kRewardBaseMaterial);
  EXPECT_LT(iu::kRewardBaseMaterial, iu::kRewardTextures);
  EXPECT_LT(iu::kRewardTextures, iu::kRewardTextureCount);
  EXPECT_LT(iu::kRewardTextureCount, iu::kRewardEntryStride);
  EXPECT_LT(iu::kDataDelay, iu::kDataRowStride);
}

TEST(LoadAndApplyItemTargets, TaggedLiteralsAlignToTheirHashWord) {
  EXPECT_EQ(iu::kLiteralNetStandardChassis & ~kTagMask, iu::kLiteralHashWordNetStandardChassis);
  EXPECT_EQ(iu::kLiteralHashWordNetStandardChassis, kExpectedHashWordAligned);
  EXPECT_EQ(iu::kLiteralNetStandardChassis, kExpectedNetStandardChassisLiteral);
  EXPECT_EQ(iu::kLiteralNetStandardChassis - iu::kLiteralHashWordNetStandardChassis, kTagMask);
}

TEST(LoadAndApplyItemTargets, EquipChassisJzIsTheSdkPatchSiteAndItsRel8ReachesTheSkipPath) {
  EXPECT_EQ(iu::kEquipChassisJz, kSdkEquipChassisCheckVa);
  EXPECT_EQ(iu::kEquipChassisJzOpcode, kJzRel8Opcode);
  EXPECT_EQ(iu::kEquipChassisRel8, kExpectedEquipChassisRel8);
  EXPECT_EQ(iu::kEquipChassisJz + kJzLength + static_cast<std::uint64_t>(iu::kEquipChassisRel8), kExpectedEquipChassisSkipTarget);
  EXPECT_TRUE(iu::InsideLoadAndApplyItem(iu::kEquipChassisJz));
}

TEST(LoadAndApplyItemTargets, SymbolGlobalsAreAtTheAddressesTheSlotCompareReads) {
  EXPECT_EQ(iu::kSymbolChassisSlot, kExpectedSymbolChassis);
  EXPECT_EQ(iu::kSymbolBracerSlot, kExpectedSymbolBracer);
  EXPECT_EQ(iu::kSymbolBoosterSlot, kExpectedSymbolBooster);
  EXPECT_NE(iu::kSymbolChassisSlot, iu::kSymbolBracerSlot);
  EXPECT_NE(iu::kSymbolBracerSlot, iu::kSymbolBoosterSlot);
}

TEST(LoadAndApplyItemTargets, CallerFunctionStartsAreTheOnesReadInTheirCallers) {
  EXPECT_EQ(iu::kApplyLoadoutItems, kExpectedApplyLoadoutItems);
  EXPECT_EQ(iu::kCallerCab3b0, kExpectedCallerCab3b0);
  EXPECT_EQ(iu::kCallerA190, kExpectedCallerA190);
  EXPECT_EQ(iu::kCallerA900, kExpectedCallerA900);
  EXPECT_EQ(iu::kCallerD150, kExpectedCallerD150);
  EXPECT_EQ(iu::kCaller23dc0, kExpectedCaller23dc0);
}

TEST(LoadAndApplyItemTargets, LiteralsTheBodyLogsAreTheOnesRead) {
  EXPECT_EQ(iu::kLiteralLoadAndApply, kExpectedLiteralLoadAndApply);
  EXPECT_EQ(iu::kLiteralUnknownSlot, kExpectedLiteralUnknownSlot);
}

TEST(LoadAndApplyItemTargets, GradesAreTheOnesRecorded) {
  for (const iu::CallSite& site : iu::kCallerSites) EXPECT_EQ(site.grade, iu::Grade::kFact);
  EXPECT_EQ(iu::kFlagCallSite.grade, iu::Grade::kInferred);
  EXPECT_EQ(iu::kFindItemCallSite.grade, iu::Grade::kInferred);
  EXPECT_EQ(iu::kFindSlotCallSite.grade, iu::Grade::kInferred);
  EXPECT_EQ(iu::kLoadAndApplyLogSite.grade, iu::Grade::kFact);
  EXPECT_EQ(iu::kLocalUserCallSite.grade, iu::Grade::kInferred);
  EXPECT_EQ(iu::kRewardFirstPersonCallSite.grade, iu::Grade::kFact);
}
