// Tests for combat/medigun/heal_bubble_update_targets.h: the PC address and call shape of CR15NetHealBubbleCS::Update are held
// to the bytes they were read from. The header records each value and its grade; this file ties every recorded value to a second
// home: the instruction bytes (the displacement or immediate of each field read), the five-byte E8 rel32 of each call site, the
// tail JMP of the caller, the RIP-relative loads and LEAs, the SIB scales, and the PE exception table's pieces. The expectations
// written here are the values read from echovr.exe; a changed constant in the header fails a named case, and each static_assert
// names its check.
#include "combat/medigun/heal_bubble_update_targets.h"

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <iomanip>
#include <iterator>
#include <sstream>
#include <string>

namespace nm = nevr_combat_medigun;

namespace {

// Expected values, each read from echovr.exe (ReVault project echovr) and held here as the second home of the header's value.
constexpr std::uint64_t kExpectedUpdateVa = 0x140d66310;     // revault_function: FUN_140d66310
constexpr std::uint64_t kExpectedRetVa = 0x140d665d4;        // revault_disassemble: RET
constexpr std::size_t kExpectedSize = 709;                   // revault_function: size
constexpr std::uint8_t kExpectedRetOpcode = 0xc3;            // revault_disassemble: C3 RET
constexpr std::size_t kExpectedStride = 0x6c0;               // IMUL RSI,R15,0x6c0
constexpr std::uint64_t kExpectedRegistrationSite = 0x140d333da;  // LEA RCX,[rip+0x32f2f] in FUN_140d32680
constexpr std::uint64_t kExpectedRegistrar = 0x140d32680;    // FUN_140d32680
constexpr std::size_t kExpectedRegistrarSize = 11033;        // revault_function: size
constexpr std::size_t kExpectedCallCount = 6;                // the six E8 call sites in the body
constexpr std::size_t kExpectedPrologueSize = 16;            // the bytes from 0x140d66310 up to and including the XOR's first byte
constexpr std::array<std::uint8_t, 4> kExpectedOwnerLea = {0x48, 0x8d, 0x14, 0xc0};  // LEA RDX,[RAX+RAX*8] at 0x140d66391
constexpr std::array<std::uint8_t, 4> kExpectedNetActorLea = {0x48, 0x8d, 0x14, 0x49};  // LEA RDX,[RCX+RCX*2] at 0x140d663f8
constexpr std::uint64_t kExpectedHandleIndexNone = 0xffff;   // MOV R13D,0xffff at 0x140d6633f

// Whole-instruction expectations, typed from the ReVault disassembly listing of FUN_140d66310 (revault_disassemble), not copied
// from the header: each array is the instruction's own bytes, REX or prefix through the last displacement or immediate.
constexpr std::array<std::uint8_t, 7> kExpectedRegistrationLea = {0x48, 0x8d, 0x0d, 0x2f, 0x2f, 0x03, 0x00};  // LEA RCX,[rip+0x32f2f] at 0x140d333da
constexpr std::array<std::uint8_t, 7> kExpectedClassNameLea = {0x48, 0x8d, 0x0d, 0x4b, 0x5e, 0xf8, 0x00};    // LEA RCX,[rip+disp32] at 0x140d3341e
constexpr std::array<std::uint8_t, 8> kExpectedDefaultLoad = {0x66, 0x0f, 0x6f, 0x05, 0x6d, 0x76, 0x96, 0x00};  // MOVDQA XMM0,[rip+disp32] at 0x140d6637b
constexpr std::array<std::uint8_t, 7> kExpectedBroadcastLoad = {0x48, 0x8b, 0x1d, 0x2d, 0x97, 0xf6, 0x00};   // MOV RBX,[rip+disp32] at 0x140d6645c
constexpr std::array<std::uint8_t, 5> kExpectedNetActorLoad = {0x48, 0x8b, 0x44, 0xd0, 0x08};                 // MOV RAX,[RAX+RDX*8+8] at 0x140d663fc

// The 41 field-read rows, in the table's order: the VA, the instruction length and the instruction's bytes (zero-padded to 8).
struct ExpectedFieldRow {
  std::uint64_t va;
  std::uint8_t length;
  std::array<std::uint8_t, 8> bytes;
};
constexpr ExpectedFieldRow kExpectedFieldRows[] = {
    {0x140d66329, 8, {0x66, 0x44, 0x3b, 0xa1, 0xf4, 0x00, 0x00, 0x00}},
    {0x140d6633f, 6, {0x41, 0xbd, 0xff, 0xff, 0x00, 0x00, 0x00, 0x00}},
    {0x140d66359, 7, {0x49, 0x69, 0xf7, 0xc0, 0x06, 0x00, 0x00, 0x00}},
    {0x140d66360, 7, {0x48, 0x03, 0xb5, 0xf8, 0x00, 0x00, 0x00, 0x00}},
    {0x140d66367, 7, {0x44, 0x38, 0xa6, 0x60, 0x06, 0x00, 0x00, 0x00}},
    {0x140d66374, 7, {0x0f, 0xb7, 0x86, 0x62, 0x06, 0x00, 0x00, 0x00}},
    {0x140d6638a, 7, {0x4c, 0x8b, 0x8d, 0x80, 0x00, 0x00, 0x00, 0x00}},
    {0x140d66395, 7, {0x48, 0x8b, 0x85, 0xb8, 0x00, 0x00, 0x00, 0x00}},
    {0x140d663ba, 4, {0x49, 0x8b, 0x41, 0x58, 0x00, 0x00, 0x00, 0x00}},
    {0x140d663cc, 4, {0x0f, 0xb7, 0x46, 0x18, 0x00, 0x00, 0x00, 0x00}},
    {0x140d663df, 4, {0x4c, 0x8b, 0x46, 0x10, 0x00, 0x00, 0x00, 0x00}},
    {0x140d663e6, 7, {0x49, 0x8b, 0x80, 0xc8, 0x00, 0x00, 0x00, 0x00}},
    {0x140d663f1, 7, {0x49, 0x8b, 0x80, 0xf8, 0x00, 0x00, 0x00, 0x00}},
    {0x140d663fc, 5, {0x48, 0x8b, 0x44, 0xd0, 0x08, 0x00, 0x00, 0x00}},
    {0x140d66401, 5, {0xf3, 0x0f, 0x10, 0x46, 0x48, 0x00, 0x00, 0x00}},
    {0x140d66406, 5, {0xf3, 0x0f, 0x10, 0x4e, 0x4c, 0x00, 0x00, 0x00}},
    {0x140d66411, 5, {0xf3, 0x0f, 0x10, 0x46, 0x3c, 0x00, 0x00, 0x00}},
    {0x140d6641c, 5, {0xf3, 0x0f, 0x10, 0x46, 0x30, 0x00, 0x00, 0x00}},
    {0x140d66427, 5, {0xf3, 0x0f, 0x10, 0x4e, 0x40, 0x00, 0x00, 0x00}},
    {0x140d66432, 5, {0xf3, 0x0f, 0x10, 0x46, 0x38, 0x00, 0x00, 0x00}},
    {0x140d6643d, 5, {0xf3, 0x0f, 0x10, 0x4e, 0x34, 0x00, 0x00, 0x00}},
    {0x140d66453, 4, {0x49, 0x8b, 0x49, 0x08, 0x00, 0x00, 0x00, 0x00}},
    {0x140d66496, 4, {0x44, 0x39, 0x66, 0x54, 0x00, 0x00, 0x00, 0x00}},
    {0x140d664a0, 7, {0x48, 0x8b, 0x85, 0xd8, 0x00, 0x00, 0x00, 0x00}},
    {0x140d664a7, 7, {0x48, 0x8b, 0x8d, 0xc8, 0x00, 0x00, 0x00, 0x00}},
    {0x140d664da, 4, {0x48, 0x8b, 0x4b, 0x20, 0x00, 0x00, 0x00, 0x00}},
    {0x140d664e6, 3, {0x8b, 0x53, 0x28, 0x00, 0x00, 0x00, 0x00, 0x00}},
    {0x140d664e9, 6, {0xff, 0x90, 0xc8, 0x01, 0x00, 0x00, 0x00, 0x00}},
    {0x140d664fb, 7, {0x48, 0x8b, 0x82, 0xd0, 0x00, 0x00, 0x00, 0x00}},
    {0x140d66506, 7, {0x48, 0x69, 0xc1, 0xb8, 0x00, 0x00, 0x00, 0x00}},
    {0x140d6650d, 7, {0x48, 0x03, 0x82, 0x00, 0x01, 0x00, 0x00, 0x00}},
    {0x140d66514, 4, {0xf6, 0x40, 0x02, 0x04, 0x00, 0x00, 0x00, 0x00}},
    {0x140d66514, 4, {0xf6, 0x40, 0x02, 0x04, 0x00, 0x00, 0x00, 0x00}},
    {0x140d6651d, 7, {0x48, 0x8b, 0x92, 0xc0, 0x00, 0x00, 0x00, 0x00}},
    {0x140d66524, 4, {0x48, 0x6b, 0xc8, 0x38, 0x00, 0x00, 0x00, 0x00}},
    {0x140d6652b, 5, {0xf6, 0x44, 0x08, 0x18, 0x40, 0x00, 0x00, 0x00}},
    {0x140d6652b, 5, {0xf6, 0x44, 0x08, 0x18, 0x40, 0x00, 0x00, 0x00}},
    {0x140d66542, 4, {0x48, 0x8b, 0x41, 0x10, 0x00, 0x00, 0x00, 0x00}},
    {0x140d66550, 5, {0xf3, 0x0f, 0x10, 0x70, 0x3c, 0x00, 0x00, 0x00}},
    {0x140d66569, 5, {0xf3, 0x0f, 0x58, 0x76, 0x50, 0x00, 0x00, 0x00}},
    {0x140d6656e, 4, {0x0f, 0x2f, 0x76, 0x34, 0x00, 0x00, 0x00, 0x00}},
};
constexpr std::size_t kExpectedFieldRowCount = 41;

// Prologue layout (FACT, decoded in the header): MOV RAX,RSP (3) PUSH RBP (1) PUSH R12 (2) PUSH R14 (2) SUB RSP,imm32 (7).
constexpr std::size_t kMovAt = 0;
constexpr std::uint8_t kMovRaxRsp[] = {0x48, 0x8b, 0xc4};
constexpr std::size_t kPushRbpAt = 3;
constexpr std::uint8_t kPushRbp = 0x55;
constexpr std::size_t kPushR12At = 4;
constexpr std::uint8_t kPushR12[] = {0x41, 0x54};
constexpr std::size_t kPushR14At = 6;
constexpr std::uint8_t kPushR14[] = {0x41, 0x56};
constexpr std::size_t kSubRspStart = 8;
constexpr std::size_t kSubRspLength = 7;
constexpr std::uint8_t kSubRspPrefix[] = {0x48, 0x81, 0xec};
constexpr std::size_t kFrameImmAt = 11;
constexpr std::size_t kFrameImmLength = 4;
constexpr std::uint32_t kExpectedFrameSize = 0xa0;
constexpr std::uint8_t kXorRegisterRex = 0x45;               // XOR R12D,R12D starts at the cut

constexpr std::size_t kByteBits = 8;
constexpr std::size_t kRel32Length = 4;                      // a rel32 or a disp32
constexpr std::size_t kCallLength = 5;
constexpr std::size_t kCallRel32At = 1;
constexpr std::uint8_t kCallOpcode = 0xe8;
constexpr std::uint8_t kJmpOpcode = 0xe9;
constexpr std::size_t kJmpLength = 5;
constexpr std::size_t kCallerOffsetInFunction = 0x19;        // kCallerSite - kRegistrarCaller: the JMP's place in the caller
constexpr std::size_t kLeaLength = 7;
constexpr std::size_t kRipDispAt = 3;                        // LEA / MOV RIP-relative: the disp32 starts after REX, opcode, ModRM
constexpr std::size_t kMovdqaLength = 8;
constexpr std::size_t kMovdqaRipDispAt = 4;                  // 66 0F 6F 05 disp32: a prefix byte before the opcode
constexpr std::uint8_t kRexW = 0x48;
constexpr std::uint8_t kLeaOpcode = 0x8d;
constexpr unsigned kScaleShift = 6;                          // a SIB byte's top two bits: scale = 1 << (sib >> 6)
constexpr std::size_t kSibAt = 3;                            // the SIB byte of the 4-byte LEA / MOVZX forms
constexpr std::uint8_t kOwnerSib = 0xc0;                     // LEA RDX,[RAX+RAX*8]
constexpr std::uint8_t kHandleSib = 0x88;                    // MOVZX ECX,word [RAX+RCX*4]
constexpr std::uint8_t kCompactSib = 0x78;                   // MOVZX EDX,word [RAX+R15*2]
constexpr std::uint64_t kOwnerUnitsPerRecord = 9;            // [RAX+RAX*8]: 1 + 8 units of the scale
constexpr std::uint64_t kHandleScaleExpected = 4;
constexpr std::uint64_t kCompactScaleExpected = 2;
constexpr std::uint64_t kNetActorBaseUnits = 1;              // [RCX+RCX*2]: the base is one unit, the index scale is the rest
constexpr std::size_t kPieceCount = 3;
constexpr std::size_t kHandlePairOffset = 8;                 // a handle is a u16 index after a pointer: +8 from the system
constexpr std::size_t kOwnerWordAfterDirty = 2;              // the owner word follows the dirty byte and its pad byte

// The extent as the header states it: the function start and the PE exception table's end, held as one value.
constexpr std::uint64_t kExtentEnd = nm::kImageBase + nm::kPdataEndRva;

// Little-endian read of width bytes at offset at, as the processor reads a displacement or an immediate.
std::uint64_t ReadField(const std::array<std::uint8_t, nm::kMaxInstructionBytes>& bytes, std::size_t at, std::size_t width) {
  std::uint64_t value = 0;
  for (std::size_t i = 0; i < width; ++i) value |= static_cast<std::uint64_t>(bytes[at + i]) << (kByteBits * i);
  return value;
}

// The address a RIP-relative instruction or a rel32 names: the next instruction's address plus the signed disp32 at dispAt.
template <std::size_t N>
std::uint64_t RipTarget(std::uint64_t site, const std::array<std::uint8_t, N>& bytes, std::size_t dispAt, std::size_t length) {
  std::uint32_t u = 0;
  for (std::size_t i = 0; i < kRel32Length; ++i) u |= static_cast<std::uint32_t>(bytes[dispAt + i]) << (kByteBits * i);
  const auto disp = static_cast<std::int32_t>(u);
  return site + length + static_cast<std::uint64_t>(static_cast<std::int64_t>(disp));
}

std::string Hex(std::uint64_t v) {
  std::ostringstream os;
  os << "0x" << std::hex << v;
  return os.str();
}

// The longest instruction the field-read table records: the byte array must be exactly as long as this.
constexpr std::size_t LongestRecordedInstruction() {
  std::size_t longest = 0;
  for (const nm::FieldRead& r : nm::kFieldReads) {
    if (r.length > longest) longest = r.length;
  }
  return longest;
}

}  // namespace

// The relations the constants must hold, checked at compile time. Each message names the check.
static_assert(nm::kHealBubbleUpdateVa - nm::kImageBase == nm::kHealBubbleUpdateRva,
              "R9: the function VA is the image base plus the RVA it was read at");
static_assert(nm::kHealBubbleUpdateSize == nm::kPdataEndRva - nm::kHealBubbleUpdateRva,
              "R9: the stored size is the PDATA end minus the function start");
static_assert(nm::kRetRva == nm::kPdataEndRva - 1, "R9: the RET is the last byte of the PDATA extent");
static_assert(nm::kRetRva > nm::kPdataSplitB && nm::kPdataSplitB > nm::kPdataSplitA && nm::kPdataSplitA > nm::kHealBubbleUpdateRva,
              "R9: the PDATA pieces are in address order inside the function");
static_assert(nm::kPdataSplitA == nm::kSplitJncRva + nm::kSplitJncLength,
              "R9: the PDATA split is the end of the JNC that leaves piece 0 (an instruction boundary)");
static_assert(nm::kSplitJncTargetRva == nm::kPdataSplitB,
              "R9: the JNC that ends piece 0 jumps to the PDATA split between pieces 1 and 2");
static_assert(nm::kPrologueSize == kExpectedPrologueSize,
              "R9: the prologue is 16 bytes, the first 16 at 0x140d66310 (independent of the array's own size)");
static_assert(nm::kPrologueBoundary == kSubRspStart + kSubRspLength,
              "R9: the prologue cut is the end of SUB RSP,imm32 (an instruction boundary)");
static_assert(nm::kPrologueSize > nm::kPrologueBoundary, "R9: the 16 prologue bytes reach past the cut");
static_assert(nm::kCiStride == kExpectedStride, "R9: the bubble record stride is the IMUL immediate the loop uses");
static_assert(nm::kCiDamageableHandle == nm::kCiDamageableSystem + kHandlePairOffset,
              "R9: the damageable handle index follows its system pointer by one pointer");
static_assert(nm::kCiNetActorHandle == nm::kCiNetActorSystem + kHandlePairOffset,
              "R9: the netactor handle index follows its system pointer by one pointer");
static_assert(nm::kCiOwner == nm::kCiParamsDirty + kOwnerWordAfterDirty,
              "R9: the owner word follows the dirty byte and its pad byte");
static_assert(nm::kCallSiteCount == kExpectedCallCount, "R9: the body has six E8 call sites");
static_assert(nm::kMaxInstructionBytes == LongestRecordedInstruction(),
              "R9: the instruction byte array is as long as the longest recorded instruction (the 8-byte CMP at 0x140d66329)");

TEST(HealBubbleUpdateTargets, VaIsTheImageBasePlusTheRvaRead) {
  EXPECT_EQ(nm::kHealBubbleUpdateVa, kExpectedUpdateVa);
  EXPECT_EQ(nm::kRetRva + nm::kImageBase, kExpectedRetVa);
}

TEST(HealBubbleUpdateTargets, PrologueIsTheDecodedFirstSixteenBytes) {
  const auto& b = nm::kPrologueBytes;
  for (std::size_t i = 0; i < sizeof(kMovRaxRsp); ++i) EXPECT_EQ(b[kMovAt + i], kMovRaxRsp[i]) << "MOV RAX,RSP at " << i;
  EXPECT_EQ(b[kPushRbpAt], kPushRbp);
  for (std::size_t i = 0; i < sizeof(kPushR12); ++i) EXPECT_EQ(b[kPushR12At + i], kPushR12[i]) << "PUSH R12 at " << i;
  for (std::size_t i = 0; i < sizeof(kPushR14); ++i) EXPECT_EQ(b[kPushR14At + i], kPushR14[i]) << "PUSH R14 at " << i;
  for (std::size_t i = 0; i < sizeof(kSubRspPrefix); ++i) EXPECT_EQ(b[kSubRspStart + i], kSubRspPrefix[i]) << "SUB RSP at " << i;
  const std::array<std::uint8_t, nm::kMaxInstructionBytes> imm = {b[kFrameImmAt], b[kFrameImmAt + 1], b[kFrameImmAt + 2],
                                                                  b[kFrameImmAt + 3], 0, 0, 0, 0};
  EXPECT_EQ(ReadField(imm, 0, kFrameImmLength), kExpectedFrameSize);
  // The size is checked against the literal the bytes were read to, never against the array's own declared length.
  EXPECT_EQ(nm::kPrologueSize, kExpectedPrologueSize);
  EXPECT_EQ(b.size(), kExpectedPrologueSize);
}

TEST(HealBubbleUpdateTargets, PrologueCutsAtAnInstructionBoundary) {
  // The cut is where SUB RSP,imm32 ends, and the byte there starts XOR R12D: a hook cut here splits no instruction.
  EXPECT_EQ(nm::kPrologueBoundary, kSubRspStart + kSubRspLength);
  EXPECT_EQ(nm::kPrologueBytes[nm::kPrologueBoundary], kXorRegisterRex);
}

TEST(HealBubbleUpdateTargets, ExtentIsThePdataEndAndTheSizeReadFromReVault) {
  EXPECT_EQ(nm::kHealBubbleUpdateVa + nm::kHealBubbleUpdateSize, kExtentEnd);
  EXPECT_EQ(nm::kHealBubbleUpdateSize, kExpectedSize);
}

TEST(HealBubbleUpdateTargets, PdataPiecesTileTheExtent) {
  // The three RUNTIME_FUNCTION pieces read from the exception table: start, split, split, end. Each piece ends where the next begins.
  constexpr std::uint64_t kPieceStarts[kPieceCount] = {nm::kHealBubbleUpdateRva, nm::kPdataSplitA, nm::kPdataSplitB};
  constexpr std::uint64_t kPieceEnds[kPieceCount] = {nm::kPdataSplitA, nm::kPdataSplitB, nm::kPdataEndRva};
  for (std::size_t i = 0; i < kPieceCount; ++i) {
    EXPECT_LT(kPieceStarts[i], kPieceEnds[i]) << "piece " << i;
    if (i + 1 < kPieceCount) {
      EXPECT_EQ(kPieceEnds[i], kPieceStarts[i + 1]) << "piece " << i << " must meet the next";
    }
  }
  EXPECT_EQ(kPieceStarts[0], nm::kHealBubbleUpdateRva);
  EXPECT_EQ(kPieceEnds[kPieceCount - 1], nm::kPdataEndRva);
}

TEST(HealBubbleUpdateTargets, RetIsTheOpcodeAtTheLastByte) {
  EXPECT_EQ(nm::kRetOpcode, kExpectedRetOpcode);
  EXPECT_EQ(nm::kRetRva + nm::kImageBase, kExpectedRetVa);
}

TEST(HealBubbleUpdateTargets, EveryFieldReadIsTheConstantItNames) {
  for (const nm::FieldRead& r : nm::kFieldReads) {
    SCOPED_TRACE("instruction at " + Hex(r.va));
    EXPECT_GE(r.va, nm::kHealBubbleUpdateVa) << "outside the function";
    EXPECT_LT(r.va, kExtentEnd) << "outside the function";
    EXPECT_LE(static_cast<std::size_t>(r.length), nm::kMaxInstructionBytes);
    EXPECT_LE(static_cast<std::size_t>(r.fieldAt) + r.fieldLength, static_cast<std::size_t>(r.length));
    EXPECT_EQ(ReadField(r.bytes, r.fieldAt, r.fieldLength), r.expected) << "the field read at " << Hex(r.va) << " is not the constant";
  }
}

TEST(HealBubbleUpdateTargets, EveryCallSiteLandsOnItsCallee) {
  ASSERT_EQ(nm::kCallSites.size(), kExpectedCallCount);
  for (const nm::CallSite& c : nm::kCallSites) {
    SCOPED_TRACE("call at " + Hex(c.site));
    EXPECT_EQ(c.bytes[0], kCallOpcode);
    EXPECT_EQ(RipTarget(c.site, c.bytes, kCallRel32At, kCallLength), c.callee) << "site + 5 + rel32 must be the callee";
    EXPECT_GE(c.site, nm::kHealBubbleUpdateVa);
    EXPECT_LT(c.site, kExtentEnd);
  }
}

TEST(HealBubbleUpdateTargets, CallSitesAreDistinct) {
  for (std::size_t i = 0; i < nm::kCallSites.size(); ++i) {
    for (std::size_t j = i + 1; j < nm::kCallSites.size(); ++j) EXPECT_NE(nm::kCallSites[i].site, nm::kCallSites[j].site);
  }
}

TEST(HealBubbleUpdateTargets, RegistrationLeaIsTheUpdateAddress) {
  // LEA RCX,[rip+disp32] at the registration site: the next instruction's address plus disp32 is the Update function.
  const auto& lea = nm::kRegistrationLea;
  EXPECT_EQ(nm::kRegistrationSite, kExpectedRegistrationSite);
  EXPECT_EQ(lea, kExpectedRegistrationLea) << "the whole LEA instruction, as read from the listing";
  EXPECT_EQ(lea.size(), kLeaLength);
  EXPECT_EQ(lea[0], kRexW);
  EXPECT_EQ(lea[1], kLeaOpcode);
  EXPECT_EQ(RipTarget(nm::kRegistrationSite, lea, kRipDispAt, kLeaLength), nm::kHealBubbleUpdateVa)
      << "RIP + 7 + disp32 must be the Update";
}

TEST(HealBubbleUpdateTargets, TheRegistrarHoldsTheRegistrationSite) {
  EXPECT_EQ(nm::kRegistrar, kExpectedRegistrar);
  EXPECT_EQ(nm::kRegistrarSize, kExpectedRegistrarSize);
  EXPECT_GE(nm::kRegistrationSite, nm::kRegistrar);
  EXPECT_LT(nm::kRegistrationSite, nm::kRegistrar + nm::kRegistrarSize);
}

TEST(HealBubbleUpdateTargets, TheCallerJmpLandsOnTheRegistrar) {
  // A tail JMP rel32 at kCallerSite, 0x19 bytes into the function at kRegistrarCaller: its target is the registrar.
  EXPECT_EQ(nm::kCallerSite - nm::kRegistrarCaller, kCallerOffsetInFunction);
  EXPECT_EQ(nm::kCallerJmp[0], kJmpOpcode);
  EXPECT_EQ(RipTarget(nm::kCallerSite, nm::kCallerJmp, kCallRel32At, kJmpLength), nm::kRegistrar);
}

TEST(HealBubbleUpdateTargets, ClassNameLeaNamesTheString) {
  // LEA RCX,[rip+disp32] at 0x140d3341e names the class-name string the registrar hands the component system.
  EXPECT_EQ(nm::kClassNameLea, kExpectedClassNameLea) << "the whole LEA instruction, as read from the listing";
  EXPECT_EQ(RipTarget(nm::kClassNameLeaSite, nm::kClassNameLea, kRipDispAt, kLeaLength), nm::kClassNameString);
}

TEST(HealBubbleUpdateTargets, MessageLiteralAndFlagsAreTheRipTargetsOfTheirLoads) {
  // MOVDQA XMM0,[rip+disp32] at 0x140d6637b loads the message literal; MOV RBX,[rip+disp32] at 0x140d6645c loads the flags.
  EXPECT_EQ(nm::kDefaultLoad, kExpectedDefaultLoad) << "the whole MOVDQA instruction, as read from the listing";
  EXPECT_EQ(nm::kBroadcastLoad, kExpectedBroadcastLoad) << "the whole MOV instruction, as read from the listing";
  EXPECT_EQ(RipTarget(nm::kDefaultLoadSite, nm::kDefaultLoad, kMovdqaRipDispAt, kMovdqaLength), nm::kDefaultMessageLiteral);
  EXPECT_EQ(RipTarget(nm::kBroadcastLoadSite, nm::kBroadcastLoad, kRipDispAt, kLeaLength), nm::kBroadcastFlagsAddress);
}

TEST(HealBubbleUpdateTargets, OwnerStrideIsTheSibScaleOfTheLea) {
  // LEA RDX,[RAX+RAX*8] (48 8d 14 c0): the whole instruction is pinned, and the owner record is 9 units of the scale, 9 * 8 = 0x48.
  EXPECT_EQ(nm::kOwnerStrideLea, kExpectedOwnerLea);
  EXPECT_EQ(nm::kOwnerStrideLea[kSibAt], kOwnerSib);
  const std::uint64_t scale = std::uint64_t{1} << (nm::kOwnerStrideLea[kSibAt] >> kScaleShift);
  EXPECT_EQ(nm::kOwnerRecordStride, kOwnerUnitsPerRecord * scale);
}

TEST(HealBubbleUpdateTargets, NetActorRecordStrideIsTheSibScalesOfItsLeaAndLoad) {
  // LEA RDX,[RCX+RCX*2] (48 8d 14 49) makes 1 + 2 = 3 units; the load MOV RAX,[RAX+RDX*8+8] (scale 8) makes the record 3 * 8 = 0x18.
  EXPECT_EQ(nm::kNetActorLea, kExpectedNetActorLea);
  EXPECT_EQ(nm::kNetActorLoad, kExpectedNetActorLoad) << "the whole MOV instruction, as read from the listing";
  const std::uint64_t leaScale = std::uint64_t{1} << (nm::kNetActorLea[kSibAt] >> kScaleShift);
  const std::uint64_t loadScale = std::uint64_t{1} << (nm::kNetActorLoad[kSibAt] >> kScaleShift);
  EXPECT_EQ(nm::kNetActorRecordStride, (kNetActorBaseUnits + leaScale) * loadScale);
}

TEST(HealBubbleUpdateTargets, EveryFieldRowIsTheRecordedInstructionBytes) {
  // The header's table, row by row, against the bytes typed from the listing: the VA, the length and every byte of each row.
  ASSERT_EQ(std::size(nm::kFieldReads), kExpectedFieldRowCount);
  for (std::size_t i = 0; i < kExpectedFieldRowCount; ++i) {
    const nm::FieldRead& r = nm::kFieldReads[i];
    const ExpectedFieldRow& e = kExpectedFieldRows[i];
    SCOPED_TRACE("row " + std::to_string(i) + " at " + Hex(e.va));
    EXPECT_EQ(r.va, e.va);
    EXPECT_EQ(r.length, e.length);
    EXPECT_EQ(r.bytes, e.bytes) << "the instruction bytes at " << Hex(e.va) << " differ from the listing";
  }
}

TEST(HealBubbleUpdateTargets, HandleIndexNoneIsTheImmediateOfTheMove) {
  // MOV R13D,0xffff (41 bd ff ff 00 00) at 0x140d6633f: the "no netactor" value the compare at 0x140d663d0 tests against.
  EXPECT_EQ(nm::kHandleIndexNone, kExpectedHandleIndexNone);
}

TEST(HealBubbleUpdateTargets, HandleAndCompactEntryScalesAreTheSibScales) {
  EXPECT_EQ(nm::kHandleEntrySize, std::uint64_t{1} << (kHandleSib >> kScaleShift));
  EXPECT_EQ(nm::kHandleEntrySize, kHandleScaleExpected);
  EXPECT_EQ(nm::kCompactEntrySize, std::uint64_t{1} << (kCompactSib >> kScaleShift));
  EXPECT_EQ(nm::kCompactEntrySize, kCompactScaleExpected);
}

TEST(HealBubbleUpdateTargets, TheStatusAndTheDirtyFlagAreSeparateBytesOfTheRecord) {
  // The dirty byte is cleared before the send and the status word gates the timer: neither may alias the other, nor the timer.
  EXPECT_NE(nm::kCiStatus, nm::kCiParamsDirty);
  EXPECT_LT(nm::kCiHealDuration, nm::kCiStatus);
  EXPECT_LT(nm::kCiStatus, nm::kCiParamsDirty);
}
