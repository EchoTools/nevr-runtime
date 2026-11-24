// Tests for combat/item_use/ability_activate_targets.h: the header's pins are compared with the same values decoded here from the
// instruction bytes (copied from the objdump listing of echovr.exe, not from the header), so a pin that drifts from its instruction
// fails. Every value that runtime/compat/peer_message_targets.h also records is compared with the peer header's field, one case per
// value, so the two homes of one fact cannot part.
#include "combat/item_use/ability_activate_targets.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

#include "runtime/compat/peer_message_targets.h"

namespace aa = nevr_combat_item_use::ability_activate;
namespace peer = nevr_peer_message;

namespace {

using Bytes = std::vector<std::uint8_t>;

// Widths and positions inside the instructions the tests decode.
constexpr std::size_t kBitsPerByte = 8;
constexpr std::size_t kU32Width = 4;
constexpr std::size_t kRoleBits = 8;
constexpr std::size_t kCallLength = 5;
constexpr std::size_t kRel32At = 1;
constexpr std::size_t kImm8At = 3;          // the imm8 or disp8 of the 4-byte and 5-byte forms, index 3
constexpr std::size_t kShrGenImmAt = 2;     // SHR EDX,imm8: the immediate is the third byte
constexpr std::size_t kSibAt = 4;           // the SIB of the forms with a disp32 and an index
constexpr std::size_t kDisp32At = 5;        // the disp32 after a SIB byte
constexpr std::size_t kDisp32StoreAt = 3;   // MOV [RCX+RBX+disp32],DL: no prefix, disp32 after the SIB
constexpr std::size_t kRexModRmDisp32At = 3;  // REX.W + opcode + ModRM, then the disp32 (MOV RAX,[RCX+0x2da0])
constexpr std::size_t kSizeImmAt = 5;       // MOV qword ptr [RSP+0x20],imm32: the imm32 is the sixth byte
constexpr std::size_t kCmpCxImmAt = 3;
constexpr std::size_t kCmpActiveImmAt = 4;
constexpr std::size_t kLoadHandleModRmAt = 2;   // REX.B + opcode + ModRM (MOV ECX,[R9])
constexpr std::size_t kPlainModRmAt = 1;        // opcode + ModRM (MOV EAX,[RBX])
constexpr std::size_t kLeaRspDisp8At = 4;       // REX.W + opcode + ModRM + SIB, then the disp8 (LEA RDX,[RSP+0x50])
constexpr std::size_t kLeaRipLength = 7;        // REX.W + opcode + ModRM + rel32 (LEA RCX,[RIP+rel32])
constexpr std::size_t kLeaRipRel32At = 3;
constexpr std::uint8_t kModNoDisp = 0;
constexpr unsigned kModShift = 6;
constexpr std::uint8_t kScaleOfFour = 2;        // SIB scale field for a scale of four
constexpr std::uint8_t kServerRoleBit = 2;      // the role bit the receiver forwards on (the test's own statement)
constexpr std::uint8_t kCallOpcode = 0xe8;
constexpr std::uint8_t kRexW = 0x48;            // the first byte of MOV RAX,[RCX+0x18] at kEnterVa + 15
constexpr std::uint8_t kRexB = 0x41;            // PUSH R14 is 41 56
constexpr std::uint8_t kPushR14Opcode = 0x56;
constexpr std::size_t kSenderNextRexAt = 0;
constexpr std::size_t kSenderNextOpcodeAt = 1;
constexpr std::size_t kSizeHelperCallCount = 3;
constexpr std::size_t kSmsgReadCount = 2;

// Values read in the listing that the peer header does not hold (a second, independent spelling of each).
constexpr std::size_t kReceiverWholeBytes = 17;
constexpr std::size_t kEnterWholeBytes = 15;
constexpr std::uint64_t kExpectedReceiverRetVa = 0x140150fef;
constexpr std::uint32_t kExpectedReceiverSize = 160;
constexpr std::uint64_t kExpectedSenderNextVa = 0x14012a020;
constexpr std::uint64_t kExpectedSenderRetVa = 0x14012a309;
constexpr std::uint64_t kExpectedSizeHelperRetVa = 0x140129fba;
constexpr std::uint64_t kExpectedSizeImmVa = 0x140129f85;
constexpr std::size_t kExpectedActivateWordBytes = 4;
constexpr std::size_t kExpectedActiveOffset = 4;
constexpr std::uint32_t kExpectedGenerationShift = 16;
constexpr std::size_t kExpectedIndexTable = 0x138;
constexpr std::size_t kExpectedGenerationTable = 0x13a;
constexpr std::size_t kExpectedPlayerStateStride = 0x74;
constexpr std::size_t kExpectedActiveByteDisp = 0x63feb;
constexpr std::size_t kExpectedRoleFlagsPtr = 0x2da0;
constexpr std::uint32_t kQuestReceiverSizeRead = 184;  // st_size of the store libr15.so's AbilityActivateCB

std::uint64_t Le(const Bytes& b, std::size_t at, std::size_t width) {
  std::uint64_t v = 0;
  for (std::size_t i = 0; i < width; ++i) v |= static_cast<std::uint64_t>(b[at + i]) << (kBitsPerByte * i);
  return v;
}
std::int64_t LeSigned32(const Bytes& b, std::size_t at) {
  return static_cast<std::int32_t>(static_cast<std::uint32_t>(Le(b, at, kU32Width)));
}
// The target of an E8 rel32 call placed at va.
std::uint64_t CallTarget(const Bytes& call, std::uint64_t va) {
  return static_cast<std::uint64_t>(static_cast<std::int64_t>(va + kCallLength) + LeSigned32(call, kRel32At));
}
Bytes Concat(const std::vector<Bytes>& groups) {
  Bytes out;
  for (const Bytes& g : groups) out.insert(out.end(), g.begin(), g.end());
  return out;
}
template <std::size_t N>
bool SameLengths(const std::vector<Bytes>& groups, const std::array<std::size_t, N>& lengths) {
  if (groups.size() != N) return false;
  for (std::size_t i = 0; i < N; ++i) {
    if (groups[i].size() != lengths[i]) return false;
  }
  return true;
}
template <std::size_t N>
bool Equal(const std::array<std::uint8_t, N>& a, const Bytes& b) {
  return b.size() == N && std::equal(a.begin(), a.end(), b.begin());
}
// True when the first M bytes of whole are part (constexpr: the static_asserts below use it).
template <std::size_t N, std::size_t M>
constexpr bool PrefixMatches(const std::array<std::uint8_t, N>& whole, const std::array<std::uint8_t, M>& part) {
  static_assert(M <= N, "a part is a prefix of the whole");
  for (std::size_t i = 0; i < M; ++i) {
    if (whole[i] != part[i]) return false;
  }
  return true;
}

// The receiver's instructions, one group per instruction (the listing of 0x140150f50).
const std::vector<Bytes> kReceiverGroups = {
    {0x48, 0x89, 0x5c, 0x24, 0x08},
    {0x57},
    {0x48, 0x83, 0xec, 0x30},
    {0x48, 0x8b, 0x81, 0xa0, 0x2d, 0x00, 0x00},
};
const std::vector<Bytes> kSenderGroups = {
    {0x48, 0x8b, 0xc4},
    {0x48, 0x89, 0x58, 0x08},
    {0x48, 0x89, 0x68, 0x10},
    {0x48, 0x89, 0x70, 0x18},
    {0x57},
};
const std::vector<Bytes> kEnterGroups = {
    {0x48, 0x89, 0x5c, 0x24, 0x10},
    {0x48, 0x89, 0x74, 0x24, 0x20},
    {0x57},
    {0x48, 0x83, 0xec, 0x30},
};

// Single instructions the header's fields come from (the bytes of each read in the listing).
const Bytes kLoadHandle = {0x41, 0x8b, 0x09};                                  // MOV ECX,[R9] at 0x140150fa4
const Bytes kCmpActive = {0x41, 0x83, 0x79, 0x04, 0x00};                       // CMP dword [R9+4],0 at 0x140150fcf
const Bytes kLoadPayloadPtr = {0x4c, 0x8b, 0x4f, 0x10};                        // MOV R9,[RDI+0x10] at 0x140150f9b
const Bytes kLoadPayloadPtrForward = {0x48, 0x8b, 0x52, 0x10};                 // MOV RDX,[RDX+0x10] at 0x140150f85
const Bytes kLoadRolePtr = {0x48, 0x8b, 0x81, 0xa0, 0x2d, 0x00, 0x00};         // MOV RAX,[RCX+0x2da0] at 0x140150f5a
const Bytes kShrRole = {0x41, 0xc0, 0xe8, 0x02};                               // SHR R8B,2 at 0x140150f6a
const Bytes kTestRole = {0x41, 0xf6, 0xc0, 0x01};                              // TEST R8B,1 at 0x140150f6e
const Bytes kCmpSlot = {0x66, 0x83, 0xf9, 0x10};                               // CMP CX,0x10 at 0x140150fa7
const Bytes kShrGeneration = {0xc1, 0xea, 0x10};                               // SHR EDX,0x10 at 0x140150faf
const Bytes kCmpGeneration = {0x66, 0x42, 0x39, 0x94, 0x83, 0x3a, 0x01, 0x00, 0x00};  // CMP [RBX+R8*4+0x13a],DX
const Bytes kLoadIndex = {0x42, 0x0f, 0xb7, 0x84, 0x83, 0x38, 0x01, 0x00, 0x00};      // MOVZX EAX,[RBX+R8*4+0x138]
const Bytes kImulStride = {0x48, 0x6b, 0xc8, 0x74};                            // IMUL RCX,RAX,0x74 at 0x140150fda
const Bytes kStoreActive = {0x88, 0x94, 0x19, 0xeb, 0x3f, 0x06, 0x00};         // MOV [RCX+RBX+0x63feb],DL at 0x140150fde
const Bytes kSizeImm = {0x48, 0xc7, 0x44, 0x24, 0x20, 0x08, 0x00, 0x00, 0x00};  // MOV qword [RSP+0x20],8 at 0x140129f85
const Bytes kForwardCall = {0xe8, 0x75, 0x90, 0xfd, 0xff};                     // CALL 0x14012a010 at 0x140150f96

// The sender's three calls of the size helper, in the order of kSizeHelperCallVas (0x14012a0e3, 0x14012a1f3, 0x14012a2d7).
const std::array<Bytes, kSizeHelperCallCount> kSizeHelperCalls = {
    Bytes{0xe8, 0x18, 0xfe, 0xff, 0xff},
    Bytes{0xe8, 0x08, 0xfd, 0xff, 0xff},
    Bytes{0xe8, 0x24, 0xfc, 0xff, 0xff},
};
const Bytes kHelperSendCall = {0xe8, 0x4d, 0xfb, 0xe5, 0x00};                  // CALL 0x140f89af0 at 0x140129f9e
const Bytes kSymbolNameLea = {0x48, 0x8d, 0x0d, 0xe6, 0xbc, 0x5a, 0x01};       // LEA RCX,[RIP+0x15abce6] at 0x140129fd4
// The .rdata bytes at 0x1416d5cc0, up to and including the NUL.
const Bytes kSymbolNameRdata = {0x53, 0x52, 0x31, 0x35, 0x4e, 0x65, 0x74, 0x41, 0x62, 0x69, 0x6c, 0x69,
                                0x74, 0x79, 0x41, 0x63, 0x74, 0x69, 0x76, 0x61, 0x74, 0x65, 0x00};

// Enter's reads of the node data and its writes of the message (section 2 of the header).
const Bytes kLoadNodeData = {0x48, 0x8b, 0x99, 0xb0, 0x00, 0x00, 0x00};        // MOV RBX,[RCX+0xb0] at 0x140dd8f56
const Bytes kLoadNodeHandle = {0x8b, 0x03};                                     // MOV EAX,[RBX] at 0x140dd901e
const Bytes kStoreHandleWord = {0x89, 0x44, 0x24, 0x50};                        // MOV [RSP+0x50],EAX at 0x140dd9039
const Bytes kLoadActivated = {0x0f, 0xb6, 0x43, 0x06};                          // MOVZX EAX,byte [RBX+6] at 0x140dd903d
const Bytes kStoreActiveWord = {0x89, 0x44, 0x24, 0x54};                        // MOV [RSP+0x54],EAX at 0x140dd9048
const Bytes kPassMessage = {0x48, 0x8d, 0x54, 0x24, 0x50};                      // LEA RDX,[RSP+0x50] at 0x140dd9056
const Bytes kEnterSendCall = {0xe8, 0x9f, 0x0f, 0x35, 0xff};                    // CALL 0x14012a010 at 0x140dd906c

// The disp8 and the imm8 the single instructions carry.
std::int64_t Disp8Of(const Bytes& insn) { return insn[kImm8At]; }

}  // namespace

// The receiver's first sixteen bytes are the peer header's callback prologue, and the sender's sixteen are its send prologue.
static_assert(PrefixMatches(aa::kReceiverPrologue, peer::kPcAbilityActivateCallbackPrologue),
              "S57: the receiver's first sixteen bytes are kPcAbilityActivateCallbackPrologue (peer_message_targets.h)");
static_assert(PrefixMatches(aa::kSenderPrologue, peer::kPcAbilityActivateSendPrologue),
              "S57: the sender's sixteen bytes are kPcAbilityActivateSendPrologue (peer_message_targets.h)");

TEST(AbilityActivateTargets, ReceiverPrologueIsSeventeenWholeInstructions) {
  EXPECT_EQ(Concat(kReceiverGroups), Bytes(aa::kReceiverPrologue.begin(), aa::kReceiverPrologue.end()));
  EXPECT_TRUE(SameLengths(kReceiverGroups, aa::kReceiverInstructionLengths));
  EXPECT_EQ(aa::kReceiverBoundary, kReceiverWholeBytes);
}

TEST(AbilityActivateTargets, ReceiverPrologueStartsWithThePeerHeaderBytes) {
  const auto peerLength = static_cast<std::ptrdiff_t>(peer::kPcAbilityActivateCallbackPrologue.size());
  EXPECT_TRUE(Equal(peer::kPcAbilityActivateCallbackPrologue,
                    Bytes(aa::kReceiverPrologue.begin(), aa::kReceiverPrologue.begin() + peerLength)));
}

TEST(AbilityActivateTargets, SenderPrologueIsSixteenWholeInstructions) {
  EXPECT_EQ(Concat(kSenderGroups), Bytes(aa::kSenderPrologue.begin(), aa::kSenderPrologue.end()));
  EXPECT_TRUE(SameLengths(kSenderGroups, aa::kSenderInstructionLengths));
  EXPECT_TRUE(Equal(peer::kPcAbilityActivateSendPrologue, Bytes(aa::kSenderPrologue.begin(), aa::kSenderPrologue.end())));
}

TEST(AbilityActivateTargets, SenderPrologueEndsOnAnInstructionBoundary) {
  EXPECT_EQ(aa::kSenderBoundary, aa::kSenderPrologue.size());
  EXPECT_EQ(aa::kSenderNextVa, kExpectedSenderNextVa);
  EXPECT_EQ(aa::kSenderNextBytes[kSenderNextRexAt], kRexB);
  EXPECT_EQ(aa::kSenderNextBytes[kSenderNextOpcodeAt], kPushR14Opcode);
}

TEST(AbilityActivateTargets, EnterPrologueIsFifteenWholeInstructions) {
  EXPECT_EQ(Concat(kEnterGroups), Bytes(aa::kEnterPrologue.begin(), aa::kEnterPrologue.end()));
  EXPECT_TRUE(SameLengths(kEnterGroups, aa::kEnterInstructionLengths));
  EXPECT_EQ(aa::kEnterBoundary, kEnterWholeBytes);
}

TEST(AbilityActivateTargets, EnterPrologueEndsOnAnInstructionBoundary) {
  EXPECT_EQ(aa::kEnterNextByte, kRexW);  // the MOV RAX,[RCX+0x18] at kEnterVa + 15 begins with REX.W
}

TEST(AbilityActivateTargets, ReceiverVaAndExtentEndAtItsRet) {
  EXPECT_EQ(aa::kReceiverVa + aa::kReceiverSize - 1, aa::kReceiverRet);
  EXPECT_EQ(aa::kReceiverRet, kExpectedReceiverRetVa);
  EXPECT_EQ(aa::kReceiverSize, kExpectedReceiverSize);
}

// One case per value the peer header also records (runtime/compat/peer_message_targets.h, kPcTargets and kQuestTargets).
TEST(AbilityActivateTargets, ReceiverVaIsThePeerHeaderCallback) {
  EXPECT_EQ(aa::kReceiverVa, peer::kPcTargets.abilityActivateCallback);
}

TEST(AbilityActivateTargets, SenderVaIsThePeerHeaderSend) {
  EXPECT_EQ(aa::kSenderVa, peer::kPcTargets.abilityActivateSend);
}

TEST(AbilityActivateTargets, EnterVaIsThePeerHeaderCooldownNodeEnter) {
  EXPECT_EQ(aa::kEnterVa, peer::kPcTargets.cooldownNodeEnter);
}

TEST(AbilityActivateTargets, RoleFlagsPointerIsThePeerHeaderNetGameFlags) {
  EXPECT_EQ(aa::kNetGameRoleFlagsPtr, peer::kPcTargets.netGameFlags);
}

TEST(AbilityActivateTargets, PayloadPointerIsThePeerHeaderMsgPayload) {
  EXPECT_EQ(aa::kReceiverPayloadPointer, peer::kPcTargets.msgPayload);
}

TEST(AbilityActivateTargets, IndexTableIsThePeerHeaderSlotIndexTable) {
  EXPECT_EQ(aa::kNetGameIndexTable, peer::kPcTargets.slotIndexTable);
}

TEST(AbilityActivateTargets, QuestReceiverVaIsThePeerHeaderCallback) {
  EXPECT_EQ(aa::kQuestReceiverVa, peer::kQuestTargets.abilityActivateCallback);
}

TEST(AbilityActivateTargets, QuestSenderVaIsThePeerHeaderSend) {
  EXPECT_EQ(aa::kQuestSenderVa, peer::kQuestTargets.abilityActivateSend);
}

TEST(AbilityActivateTargets, QuestEnterVaIsThePeerHeaderCooldownNodeEnter) {
  EXPECT_EQ(aa::kQuestEnterVa, peer::kQuestTargets.cooldownNodeEnter);
}

TEST(AbilityActivateTargets, QuestReceiverSizeIsTheSymbolSize) {
  EXPECT_EQ(aa::kQuestReceiverSize, kQuestReceiverSizeRead);
}

// The size helper (section 1 of the header): who calls it, what it calls, where its size and its name are.
TEST(AbilityActivateTargets, EverySizeHelperCallDecodesToTheHelperInsideTheSender) {
  ASSERT_EQ(aa::kSizeHelperCallVas.size(), kSizeHelperCallCount);
  EXPECT_EQ(aa::kSenderRetVa, kExpectedSenderRetVa);
  for (std::size_t i = 0; i < kSizeHelperCallCount; ++i) {
    SCOPED_TRACE(i);
    const std::uint64_t va = aa::kSizeHelperCallVas[i];
    EXPECT_EQ(kSizeHelperCalls[i][0], kCallOpcode);
    EXPECT_EQ(CallTarget(kSizeHelperCalls[i], va), aa::kSizeHelperVa);
    EXPECT_GT(va, aa::kSenderVa);
    EXPECT_LT(va, aa::kSenderRetVa);
  }
}

TEST(AbilityActivateTargets, SizeHelperCallsTheBroadcasterSendOfThePeerHeader) {
  EXPECT_EQ(kHelperSendCall[0], kCallOpcode);
  EXPECT_EQ(CallTarget(kHelperSendCall, aa::kSizeHelperSendCallVa), peer::kPcTargets.broadcasterSend);
  EXPECT_GT(aa::kSizeHelperSendCallVa, aa::kSizeHelperVa);
  EXPECT_LT(aa::kSizeHelperSendCallVa, aa::kSizeHelperRetVa);
}

TEST(AbilityActivateTargets, ActivateMessageIsTheEightByteImmediateTheSenderPasses) {
  EXPECT_EQ(Le(kSizeImm, kSizeImmAt, kU32Width), aa::kActivateSizeImm);
  EXPECT_EQ(aa::kActivateSizeImm, aa::kActivateSize);
  EXPECT_EQ(aa::kActivateSizeImmVa, kExpectedSizeImmVa);
}

TEST(AbilityActivateTargets, SizeImmediateLiesInsideTheSizeHelperBeforeItsSend) {
  EXPECT_EQ(aa::kSizeHelperRetVa, kExpectedSizeHelperRetVa);
  EXPECT_GT(aa::kActivateSizeImmVa, aa::kSizeHelperVa);
  EXPECT_LT(aa::kActivateSizeImmVa, aa::kSizeHelperSendCallVa);
}

TEST(AbilityActivateTargets, SymbolNameIsTheRdataStringAndTheHelperSkipsItsS) {
  EXPECT_EQ(std::string_view(reinterpret_cast<const char*>(kSymbolNameRdata.data())), aa::kSymbolName);
  const std::uint64_t leaTarget =
      static_cast<std::uint64_t>(static_cast<std::int64_t>(aa::kSymbolNameLeaVa + kLeaRipLength) +
                                 LeSigned32(kSymbolNameLea, kLeaRipRel32At));
  EXPECT_EQ(leaTarget, aa::kSymbolNameArgVa);
  EXPECT_EQ(aa::kSymbolNameArgVa, aa::kSymbolNameVa + aa::kSymbolNameHashSkip);
  EXPECT_EQ(aa::kSymbolNameHashSkip, std::string_view("S").size());
  // The lazy path that loads the name lies after the helper's RET and before the sender.
  EXPECT_GT(aa::kSymbolNameLeaVa, aa::kSizeHelperRetVa);
  EXPECT_LT(aa::kSymbolNameLeaVa, aa::kSenderVa);
}

// Enter builds the message (section 2 of the header).
TEST(AbilityActivateTargets, EnterReadsTheNodeDataThroughItsPointerField) {
  EXPECT_EQ(LeSigned32(kLoadNodeData, kRexModRmDisp32At), static_cast<std::int64_t>(aa::kNodeDataPointer));
}

TEST(AbilityActivateTargets, EnterReadsTheHandleAtNodeDataZero) {
  EXPECT_EQ(kLoadNodeHandle[kPlainModRmAt] >> kModShift, kModNoDisp);
  EXPECT_EQ(aa::kNodeDataHandleOffset, std::size_t{0});
}

TEST(AbilityActivateTargets, EnterReadsTheActivatedByteAtNodeDataSix) {
  EXPECT_EQ(Disp8Of(kLoadActivated), static_cast<std::int64_t>(aa::kNodeDataActivatedOffset));
}

TEST(AbilityActivateTargets, EnterStoresTheHandleWordAtTheMessageStart) {
  EXPECT_EQ(Disp8Of(kStoreHandleWord), static_cast<std::int64_t>(aa::kEnterMessageStackOffset + aa::kActivateHandleOffset));
}

TEST(AbilityActivateTargets, EnterStoresTheActiveWordAtTheMessageActiveOffset) {
  EXPECT_EQ(Disp8Of(kStoreActiveWord), static_cast<std::int64_t>(aa::kEnterMessageStackOffset + aa::kActivateActiveOffset));
}

TEST(AbilityActivateTargets, EnterPassesTheMessageItBuilt) {
  EXPECT_EQ(static_cast<std::int64_t>(kPassMessage[kLeaRspDisp8At]), static_cast<std::int64_t>(aa::kEnterMessageStackOffset));
}

TEST(AbilityActivateTargets, EnterSendCallDecodesToTheSender) {
  EXPECT_EQ(kEnterSendCall[0], kCallOpcode);
  EXPECT_EQ(CallTarget(kEnterSendCall, aa::kEnterSendCallVa), aa::kSenderVa);
  EXPECT_GT(aa::kEnterSendCallVa, aa::kEnterVa);
}

TEST(AbilityActivateTargets, HandleAndActiveWordsTileTheMessage) {
  EXPECT_EQ(aa::kActivateHandleOffset, std::size_t{0});
  EXPECT_EQ(aa::kActivateHandleBytes, kExpectedActivateWordBytes);
  EXPECT_EQ(aa::kActivateActiveOffset, kExpectedActiveOffset);
  EXPECT_EQ(aa::kActivateActiveBytes, kExpectedActivateWordBytes);
  EXPECT_EQ(aa::kActivateSpareBytes, std::size_t{0});
}

TEST(AbilityActivateTargets, MessageNamesNoTacMod) {
  EXPECT_FALSE(aa::kActivateNamesTacMod);
  EXPECT_EQ(aa::kActivateSpareBytes, std::size_t{0});
}

TEST(AbilityActivateTargets, ReceiverReadsTheHandleAtZeroWithNoDisplacement) {
  EXPECT_EQ(kLoadHandle[kLoadHandleModRmAt] >> kModShift, kModNoDisp);
  EXPECT_EQ(aa::kActivateHandleOffset, std::size_t{0});
}

TEST(AbilityActivateTargets, ReceiverReadsTheActiveWordAtFourAndComparesItWithZero) {
  EXPECT_EQ(Disp8Of(kCmpActive), static_cast<std::int64_t>(aa::kActivateActiveOffset));
  EXPECT_EQ(kCmpActive[kCmpActiveImmAt], std::uint8_t{0});
}

TEST(AbilityActivateTargets, ReceiverReadsOnlyTheMessagePointerAndItsTwoWords) {
  // Both message-pointer loads read SMsg+0x10 (the first from RDI, the forward from RDX, the SMsg argument).
  EXPECT_EQ(Disp8Of(kLoadPayloadPtr), static_cast<std::int64_t>(aa::kReceiverPayloadPointer));
  EXPECT_EQ(Disp8Of(kLoadPayloadPtrForward), static_cast<std::int64_t>(aa::kReceiverPayloadPointer));
}

TEST(AbilityActivateTargets, ReceiverReadsNoSmsgFieldButThePayloadPointer) {
  // The only SMsg-relative reads are the two pointer loads at +0x10. SMsg+0 is not one of them.
  const std::array<std::size_t, kSmsgReadCount> smsgReads = {static_cast<std::size_t>(Disp8Of(kLoadPayloadPtr)),
                                                             static_cast<std::size_t>(Disp8Of(kLoadPayloadPtrForward))};
  for (const std::size_t read : smsgReads) EXPECT_NE(read, aa::kSmsgSenderPeerOffset);
  EXPECT_EQ(aa::kSmsgSenderPeerOffset, std::size_t{0});
}

TEST(AbilityActivateTargets, SlotLimitIsTheCompareImmediate) {
  EXPECT_EQ(kCmpSlot[kCmpCxImmAt], aa::kReceiverSlotLimit);
}

TEST(AbilityActivateTargets, GenerationShiftIsTheShiftImmediate) {
  EXPECT_EQ(kShrGeneration[kShrGenImmAt], aa::kReceiverGenerationShift);
  EXPECT_EQ(aa::kReceiverGenerationShift, kExpectedGenerationShift);
}

TEST(AbilityActivateTargets, HandleTableDisplacementsAreTheInstructions) {
  EXPECT_EQ(LeSigned32(kCmpGeneration, kDisp32At), static_cast<std::int64_t>(aa::kNetGameGenerationTable));
  EXPECT_EQ(LeSigned32(kLoadIndex, kDisp32At), static_cast<std::int64_t>(aa::kNetGameIndexTable));
  EXPECT_EQ(aa::kNetGameIndexTable, kExpectedIndexTable);
  EXPECT_EQ(aa::kNetGameGenerationTable, kExpectedGenerationTable);
}

TEST(AbilityActivateTargets, TableStrideIsTheSibScaleOfFour) {
  EXPECT_EQ(kCmpGeneration[kSibAt], aa::kNetGameTableSib);
  EXPECT_EQ(kLoadIndex[kSibAt], aa::kNetGameTableSib);
  EXPECT_EQ(std::size_t{1} << (aa::kNetGameTableSib >> kModShift), aa::kNetGameTableStride);
  EXPECT_EQ(aa::kNetGameTableSib >> kModShift, kScaleOfFour);
}

TEST(AbilityActivateTargets, PlayerStateStrideIsTheImulImmediate) {
  EXPECT_EQ(kImulStride[kImm8At], aa::kPlayerStateStride);
  EXPECT_EQ(aa::kPlayerStateStride, kExpectedPlayerStateStride);
}

TEST(AbilityActivateTargets, ActiveFlagIsStoredAtTheStrideOffset) {
  EXPECT_EQ(LeSigned32(kStoreActive, kDisp32StoreAt), static_cast<std::int64_t>(aa::kActiveByteDisp));
  EXPECT_EQ(aa::kActiveByteDisp, kExpectedActiveByteDisp);
}

TEST(AbilityActivateTargets, RoleFlagsPointerIsTheNetGameOffset) {
  EXPECT_EQ(LeSigned32(kLoadRolePtr, kRexModRmDisp32At), static_cast<std::int64_t>(aa::kNetGameRoleFlagsPtr));
  EXPECT_EQ(aa::kNetGameRoleFlagsPtr, kExpectedRoleFlagsPtr);
}

TEST(AbilityActivateTargets, ForwardTestsTheRoleWordsBitTwo) {
  EXPECT_EQ(kShrRole[kImm8At], aa::kForwardRoleShift);
  EXPECT_EQ(kTestRole[kImm8At], aa::kForwardRoleTestBit);
  // Each bit of the role byte on its own: the receiver forwards for bit 2 and for no other bit.
  for (std::size_t bit = 0; bit < kRoleBits; ++bit) {
    SCOPED_TRACE(bit);
    const auto role = static_cast<std::uint8_t>(std::uint8_t{1} << bit);
    const bool forwards = ((role >> aa::kForwardRoleShift) & aa::kForwardRoleTestBit) != 0;
    EXPECT_EQ(forwards, bit == kServerRoleBit);
  }
}

TEST(AbilityActivateTargets, ForwardCallIsTheReceiverCallToTheSender) {
  EXPECT_EQ(kForwardCall[0], kCallOpcode);
  const std::int64_t rel32 = LeSigned32(kForwardCall, kRel32At);
  EXPECT_EQ(rel32, aa::kReceiverForwardCallRel32);
  EXPECT_EQ(CallTarget(kForwardCall, aa::kReceiverForwardCallVa), aa::kSenderVa);
  EXPECT_GE(aa::kReceiverForwardCallVa, aa::kReceiverVa);
  EXPECT_LT(aa::kReceiverForwardCallVa, aa::kReceiverVa + aa::kReceiverSize);
}
