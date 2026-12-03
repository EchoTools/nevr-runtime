// Tests for combat/drone/drone_follow_targets.h: R3 (CR15NetFollowPlayerCS::Update) as read from echovr.exe through ReVault. Each
// expected value below is written here from the read itself (the bytes of revault_read_memory and the instructions of
// revault_disassemble 0x140d65cb0), not from the header: the table and the test are two statements of one reading, so a changed
// table value fails here. The prologue boundary is also derived by a small decoder of the four instruction forms the prologue holds,
// which the header does not use.
#include "combat/drone/drone_follow_targets.h"

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>

namespace nd = nevr_combat_drone;

namespace {

constexpr std::uint64_t kBase = 0x140000000ULL;
constexpr std::uint64_t kExpectedUpdateVa = 0x140d65cb0ULL;
constexpr std::size_t kExpectedUpdateSize = 135;  // 0x140d65d37 - 0x140d65cb0
constexpr std::uint64_t kExpectedEndVa = 0x140d65d37ULL;
constexpr std::size_t kExpectedPrologueSize = 16;
constexpr std::size_t kExpectedBoundary = 13;
constexpr std::size_t kExpectedFifthInstructionEnd = 20;  // MOV RCX,[RCX+0x80] is 7 bytes at +13
constexpr std::uint64_t kExpectedPdataEntry = 0x14217e950ULL;
constexpr std::uint64_t kExpectedPdataEndRva = 0xd65d37;
constexpr std::uint64_t kExpectedPdataUnwind = 0x1eb5798;
constexpr std::uint64_t kExpectedRetRva = 0xd65d36;
constexpr std::uint8_t kExpectedRet = 0xc3;

// The independent copy of the 16 bytes (revault_read_memory at 0x140d65cb0).
constexpr std::array<std::uint8_t, kExpectedPrologueSize> kReadBytes = {0x48, 0x89, 0x5c, 0x24, 0x10, 0x57, 0x48, 0x83,
                                                                        0xec, 0x20, 0x48, 0x8b, 0xd9, 0x48, 0x8b, 0x89};

// A decoder for the forms the prologue holds: [REX.W] opcode [modrm [sib] [disp]] [imm8]. It knows 0x57 (push), 0x89 and 0x8b
// (MOV r/m,r and r,r/m) and 0x83 (group 1 with imm8). Anything else returns 0, which fails the test, not a guess.
constexpr std::size_t kRexW = 0x48;
constexpr std::size_t kModrmModeShift = 6;
constexpr std::size_t kModrmRmMask = 7;
constexpr std::size_t kSibRm = 4;
constexpr std::size_t kModeDisp8 = 1;
constexpr std::size_t kModeDisp32 = 2;
constexpr std::size_t kModeRegister = 3;
constexpr std::size_t kDisp8Size = 1;
constexpr std::size_t kDisp32Size = 4;
constexpr std::size_t kImm8Size = 1;
constexpr std::uint8_t kOpPushRdi = 0x57;
constexpr std::uint8_t kOpMovStore = 0x89;
constexpr std::uint8_t kOpMovLoad = 0x8b;
constexpr std::uint8_t kOpGroup1Imm8 = 0x83;

constexpr std::size_t InstructionLength(const std::uint8_t* p) {
  std::size_t at = 0;
  if (p[at] == kRexW) ++at;
  const std::uint8_t op = p[at++];
  if (op == kOpPushRdi) return at;
  if (op != kOpMovStore && op != kOpMovLoad && op != kOpGroup1Imm8) return 0;
  const std::uint8_t modrm = p[at++];
  const std::size_t mode = static_cast<std::size_t>(modrm >> kModrmModeShift);
  const std::size_t rm = static_cast<std::size_t>(modrm & kModrmRmMask);
  if (mode != kModeRegister && rm == kSibRm) ++at;  // the SIB byte
  if (mode == kModeDisp8) at += kDisp8Size;
  if (mode == kModeDisp32) at += kDisp32Size;
  if (op == kOpGroup1Imm8) at += kImm8Size;
  return at;
}

// The whole instructions that end at or before `limit`, walking from the start.
constexpr std::size_t WholeBytes(const std::uint8_t* p, std::size_t limit) {
  std::size_t at = 0;
  while (true) {
    const std::size_t n = InstructionLength(p + at);
    if (n == 0 || at + n > limit) return at;
    at += n;
  }
}

constexpr std::size_t NextEnd(const std::uint8_t* p, std::size_t from) { return from + InstructionLength(p + from); }

static_assert(nd::kPrologueSize == kExpectedPrologueSize, "the prologue is 16 bytes");
static_assert(nd::kPrologueBytes.size() == kExpectedPrologueSize, "the table's array is 16 bytes");
static_assert(WholeBytes(kReadBytes.data(), kExpectedPrologueSize) == kExpectedBoundary, "the decoder cuts the read bytes at 13");
static_assert(NextEnd(kReadBytes.data(), kExpectedBoundary) == kExpectedFifthInstructionEnd, "the fifth instruction ends at +20");
static_assert(nd::kPrologueBoundary == WholeBytes(nd::kPrologueBytes.data(), nd::kPrologueSize), "the table's boundary is the decoder's");
static_assert(nd::kFollowUpdateVa == kExpectedUpdateVa, "R3's PC address");
static_assert(nd::kFollowImageBase + nd::kFollowUpdateRva == nd::kFollowUpdateVa, "RVA and VA agree");
static_assert(nd::kFollowUpdateSize == kExpectedUpdateSize, "R3's size");
static_assert(nd::kFollowUpdateVa + nd::kFollowUpdateSize == kExpectedEndVa, "the extent ends at the .pdata end");
static_assert(nd::kPdataEndRva + kBase == kExpectedEndVa, "the .pdata end is the extent's end");

// The expected field rows, written again from the disassembly: {va, expected value}.
struct ExpectedField {
  std::uint64_t va;
  std::uint64_t value;
};
constexpr std::array<ExpectedField, nd::kFieldReadCount> kExpectedFields = {{
    {0x140d65cbd, 0x80},
    {0x140d65cc4, 0x10},
    {0x140d65cd2, 0x3c},
    {0x140d65cd7, 0x198},
    {0x140d65cdd, 0xf4},
    {0x140d65cf0, 0xd8},
    {0x140d65cfe, 0xc8},
    {0x140d65d05, 0x30},
    {0x140d65d0a, 0x02},
    {0x140d65d0f, 0x32},
    {0x140d65d17, 0x30},
    {0x140d65d23, 0xf4},
}};

constexpr std::size_t kBitsPerByte = 8;

constexpr std::uint64_t ReadLe(const std::uint8_t* p, std::size_t n) {
  std::uint64_t v = 0;
  for (std::size_t i = 0; i < n; ++i) v |= static_cast<std::uint64_t>(p[i]) << (kBitsPerByte * i);
  return v;
}

constexpr std::uint64_t kTwo = 2;
constexpr std::size_t kRel32Size = 4;
constexpr std::size_t kCallSize = 5;
constexpr std::size_t kLeaSize = 7;
constexpr std::size_t kJmpSize = 5;
constexpr std::uint64_t kWrap32 = 0x100000000ULL;
constexpr std::uint64_t kSignBit32 = 0x80000000ULL;

// The target of a rel32 instruction at `site` of `size` bytes whose rel32 is the last four bytes.
constexpr std::uint64_t RipTarget(std::uint64_t site, std::size_t size, const std::uint8_t* rel) {
  const std::uint64_t r = ReadLe(rel, kRel32Size);
  const std::uint64_t next = site + size;
  return r >= kSignBit32 ? next + r - kWrap32 : next + r;
}

// The prologue's four whole instructions, in bytes (revault_disassemble 0x140d65cb0).
constexpr std::size_t kLenMovStoreRbx = 5;  // MOV [RSP+0x10],RBX
constexpr std::size_t kLenPushRdi = 1;      // PUSH RDI
constexpr std::size_t kLenSubRsp = 4;       // SUB RSP,0x20
constexpr std::size_t kLenMovRbxRcx = 3;    // MOV RBX,RCX
// Each named offset as its disassembly line shows it.
constexpr std::size_t kReadSelfClockHolder = 0x80;
constexpr std::size_t kReadHolderClock = 0x10;
constexpr std::size_t kReadClockTime = 0x3c;
constexpr std::size_t kReadSelfTimeStamp = 0x198;
constexpr std::size_t kReadSelfCount = 0xf4;
constexpr std::size_t kReadSelfCompactToSparse = 0xd8;
constexpr std::size_t kReadSelfHandleMap = 0xc8;
constexpr std::size_t kReadHandleEntrySize = 4;
constexpr std::size_t kReadHandleEntrySecondField = 2;
constexpr std::size_t kReadPairFirstLocal = 0x30;
constexpr std::size_t kReadPairSecondLocal = 0x32;
// Opcode bytes the rows start with.
constexpr std::uint8_t kOpTwoByteEscape = 0x0f;  // the first byte of MOVZX
constexpr std::uint8_t kOpMovzxWord = 0xb7;      // MOVZX r32, r/m16
constexpr std::uint8_t kOpCallRel32 = 0xe8;
constexpr std::uint8_t kOpJmpRel32 = 0xe9;
constexpr std::uint8_t kOpMovEcxImm32 = 0xb9;
// The callees, the registration run and the registrar, as read (header comments and the commit's ReVault reads).
constexpr std::uint64_t kExpectedClockFallback = 0x1404f3950ULL;
constexpr std::uint64_t kExpectedPerFollowerStep = 0x140ce4f10ULL;
constexpr std::size_t kExpectedPerFollowerStepSize = 955;
constexpr std::uint64_t kExpectedClockGlobal = 0x1420a00e8ULL;
constexpr std::uint64_t kExpectedRegistrationLeaSite = 0x140d33bf3ULL;
constexpr std::uint64_t kExpectedClassNameLeaSite = 0x140d33c36ULL;
constexpr std::uint64_t kExpectedUpdateNameLeaSite = 0x140d33c42ULL;
constexpr std::uint64_t kExpectedClassNameString = 0x141cb93f0ULL;
constexpr std::uint64_t kExpectedUpdateNameString = 0x141713b20ULL;
constexpr std::uint64_t kExpectedRegisterCallSite = 0x140d33c53ULL;
constexpr std::uint64_t kExpectedRegisterFunction = 0x140506810ULL;
constexpr std::uint16_t kExpectedLastPhase = 0x7ffe;
constexpr std::uint16_t kExpectedFirstPhase = 0x6000;
constexpr std::uint64_t kExpectedLastPhaseSite = 0x140d33c27ULL;
constexpr std::uint64_t kExpectedRegistrar = 0x140d32680ULL;
constexpr std::uint64_t kExpectedRegistrarCaller = 0x14011cba0ULL;
constexpr std::uint64_t kExpectedRegistrarJmpSite = 0x14011cbb9ULL;

}  // namespace

TEST(DroneFollowTargets, TheFunctionAndItsExtent) {
  EXPECT_EQ(nd::kFollowUpdateVa, kExpectedUpdateVa);
  EXPECT_EQ(nd::kFollowUpdateSize, kExpectedUpdateSize);
  EXPECT_EQ(nd::kFollowUpdateVa + nd::kFollowUpdateSize, kExpectedEndVa);
  EXPECT_EQ(nd::kPdataEntryVa, kExpectedPdataEntry);
  EXPECT_EQ(nd::kPdataEndRva, kExpectedPdataEndRva);
  EXPECT_EQ(nd::kPdataUnwindRva, kExpectedPdataUnwind);
  EXPECT_EQ(nd::kRetRva, kExpectedRetRva);
  EXPECT_EQ(nd::kRetRva, nd::kPdataEndRva - 1);
  EXPECT_EQ(nd::kRetOpcode, kExpectedRet);
}

TEST(DroneFollowTargets, EveryPrologueByteIsTheOneRead) {
  for (std::size_t i = 0; i < kExpectedPrologueSize; ++i) {
    EXPECT_EQ(nd::kPrologueBytes[i], kReadBytes[i]) << "prologue byte " << i;
  }
}

TEST(DroneFollowTargets, TheBoundaryIsTheDecodersAndNoByteBeforeItIsSplit) {
  EXPECT_EQ(nd::kPrologueBoundary, kExpectedBoundary);
  EXPECT_EQ(WholeBytes(nd::kPrologueBytes.data(), nd::kPrologueSize), kExpectedBoundary);
  // The four instructions in order: 5, 1, 4, 3 bytes.
  constexpr std::size_t kAtPush = kLenMovStoreRbx;
  constexpr std::size_t kAtSub = kAtPush + kLenPushRdi;
  constexpr std::size_t kAtMovRbx = kAtSub + kLenSubRsp;
  EXPECT_EQ(InstructionLength(nd::kPrologueBytes.data()), kLenMovStoreRbx);
  EXPECT_EQ(InstructionLength(nd::kPrologueBytes.data() + kAtPush), kLenPushRdi);
  EXPECT_EQ(InstructionLength(nd::kPrologueBytes.data() + kAtSub), kLenSubRsp);
  EXPECT_EQ(InstructionLength(nd::kPrologueBytes.data() + kAtMovRbx), kLenMovRbxRcx);
  // The fifth instruction (the 16th byte is inside it) runs past the 16 bytes.
  EXPECT_GT(NextEnd(nd::kPrologueBytes.data(), kExpectedBoundary), kExpectedPrologueSize);
}

TEST(DroneFollowTargets, EveryFieldRowReadsTheOffsetTheTableNames) {
  ASSERT_EQ(nd::kFieldReads.size(), kExpectedFields.size());
  for (std::size_t i = 0; i < nd::kFieldReads.size(); ++i) {
    const nd::FieldRead& row = nd::kFieldReads[i];
    EXPECT_EQ(row.va, kExpectedFields[i].va) << "row " << i;
    EXPECT_EQ(row.expected, kExpectedFields[i].value) << "row " << i;
    ASSERT_LE(static_cast<std::size_t>(row.fieldAt) + row.fieldLength, static_cast<std::size_t>(row.length)) << "row " << i;
    EXPECT_EQ(ReadLe(row.bytes.data() + row.fieldAt, row.fieldLength), row.expected) << "row " << i;
    EXPECT_GE(row.va, nd::kFollowUpdateVa) << "row " << i;
    EXPECT_LE(row.va + row.length, nd::kFollowUpdateVa + nd::kFollowUpdateSize) << "row " << i;
    // Rows are in address order and do not overlap.
    if (i > 0) {
      EXPECT_GE(row.va, nd::kFieldReads[i - 1].va + nd::kFieldReads[i - 1].length) << "row " << i;
    }
  }
}

TEST(DroneFollowTargets, EveryNamedOffsetEqualsItsRead) {
  EXPECT_EQ(nd::kSelfClockHolder, kReadSelfClockHolder);
  EXPECT_EQ(nd::kHolderClock, kReadHolderClock);
  EXPECT_EQ(nd::kClockTime, kReadClockTime);
  EXPECT_EQ(nd::kSelfTimeStamp, kReadSelfTimeStamp);
  EXPECT_EQ(nd::kSelfCount, kReadSelfCount);
  EXPECT_EQ(nd::kSelfCompactToSparse, kReadSelfCompactToSparse);
  EXPECT_EQ(nd::kSelfHandleMap, kReadSelfHandleMap);
  EXPECT_EQ(nd::kCompactEntrySize, kTwo);
  EXPECT_EQ(nd::kHandleEntrySize, kReadHandleEntrySize);
  EXPECT_EQ(nd::kHandleEntrySecondField, kReadHandleEntrySecondField);
  EXPECT_EQ(nd::kPairFirstLocal, kReadPairFirstLocal);
  EXPECT_EQ(nd::kPairSecondLocal, kReadPairSecondLocal);
}

// The orbit target's lookup, which the replacement runs every frame: the init's call into it, the nav hash cell the init reads (an
// 8-byte word, aligned by the init's AND RDX,-8), the lookup's address, and the prologue the install checks before it trusts the callee.
TEST(DroneFollowTargets, TheOrbitLookupIsTheInitsCallAndItsPrologue) {
  constexpr std::uint64_t kExpectedInitLookupCallSite = 0x140d0015b;
  constexpr std::uint64_t kExpectedNavHashCell = 0x1416d0e68;
  constexpr std::uint64_t kExpectedLookup = 0x140105510;
  constexpr std::uint64_t kCellAlignment = 8;
  constexpr std::array<std::uint8_t, nd::kPrologueSize> kExpectedLookupPrologue = {
      0x48, 0x89, 0x5c, 0x24, 0x10, 0x57, 0x48, 0x83, 0xec, 0x20, 0x48, 0x8b, 0xda, 0x48, 0x8b, 0xf9};
  EXPECT_EQ(nd::kInitLookupCallSite, kExpectedInitLookupCallSite);
  EXPECT_EQ(nd::kPlayerNavHashCell, kExpectedNavHashCell);
  EXPECT_EQ(nd::kPlayerNavHashCell % kCellAlignment, 0u);
  EXPECT_EQ(nd::kCalleeLookup, kExpectedLookup);
  EXPECT_EQ(nd::kCalleeLookupPrologue, kExpectedLookupPrologue);
}

TEST(DroneFollowTargets, TheScalesAreTheSibBytes) {
  constexpr std::array<std::uint64_t, nd::kScaleReadCount> kExpectedScales = {2, 4};
  constexpr std::array<std::uint64_t, nd::kScaleReadCount> kExpectedSites = {0x140d65cfa, 0x140d65d0a};
  for (std::size_t i = 0; i < nd::kScaleReads.size(); ++i) {
    const nd::ScaleRead& row = nd::kScaleReads[i];
    EXPECT_EQ(row.va, kExpectedSites[i]) << "scale row " << i;
    EXPECT_EQ(row.expectedScale, kExpectedScales[i]) << "scale row " << i;
    EXPECT_EQ(1u << (row.bytes[row.sibAt] >> kModrmModeShift), row.expectedScale) << "scale row " << i;
    EXPECT_EQ(row.bytes[0], kOpTwoByteEscape) << "scale row " << i;  // MOVZX r32, word
    EXPECT_EQ(row.bytes[1], kOpMovzxWord) << "scale row " << i;
  }
}

TEST(DroneFollowTargets, TheCallSitesLandOnTheCallees) {
  constexpr std::array<std::uint64_t, nd::kCallSiteCount> kExpectedSites = {0x140d65ccd, 0x140d65d1b};
  constexpr std::array<std::uint64_t, nd::kCallSiteCount> kExpectedCallees = {kExpectedClockFallback, kExpectedPerFollowerStep};
  for (std::size_t i = 0; i < nd::kCallSites.size(); ++i) {
    const nd::CallSite& c = nd::kCallSites[i];
    EXPECT_EQ(c.site, kExpectedSites[i]) << "call " << i;
    EXPECT_EQ(c.callee, kExpectedCallees[i]) << "call " << i;
    EXPECT_EQ(c.bytes[0], kOpCallRel32) << "call " << i;
    EXPECT_EQ(RipTarget(c.site, kCallSize, c.bytes.data() + 1), c.callee) << "call " << i;
    EXPECT_GE(c.site, nd::kFollowUpdateVa);
    EXPECT_LT(c.site + kCallSize, nd::kFollowUpdateVa + nd::kFollowUpdateSize);
  }
  EXPECT_EQ(nd::kCalleeClockFallback, kExpectedClockFallback);
  EXPECT_EQ(nd::kCalleePerFollowerStep, kExpectedPerFollowerStep);
  EXPECT_EQ(nd::kPerFollowerStepSize, kExpectedPerFollowerStepSize);
}

// The orbit target the step reads unchecked (revault_disassemble 0x140ce4f10: 0x140ce4f83 MOV RBX,[R15+0x140], then the call at
// 0x140ce4fa0 with RCX = RBX; the index at 0x140ce4f92 MOV R8D,[R15+0x190]).
constexpr std::uint64_t kExpectedTargetReadSite = 0x140ce4f83ULL;
constexpr std::size_t kExpectedTargetBodySystem = 0x140;
constexpr std::size_t kExpectedTargetIndex = 0x190;
constexpr std::uint8_t kRexWrb = 0x49;     // REX.W + REX.B: a 64-bit load whose base is R8-R15
constexpr std::uint8_t kModRmRbxR15Disp32 = 0x9f;  // mod 10 (disp32), reg RBX, rm R15 (with REX.B)
constexpr std::size_t kDisp32At = 3;       // the disp32 follows REX, the opcode and ModRM
constexpr std::size_t kByteBits = 8;

TEST(DroneFollowTargets, TheStepReadsTheOrbitTargetAtTheOffsetTheReplacementTests) {
  EXPECT_EQ(nd::kTargetBodySystemReadSite, kExpectedTargetReadSite);
  EXPECT_GT(nd::kTargetBodySystemReadSite, nd::kCalleePerFollowerStep);
  EXPECT_LT(nd::kTargetBodySystemReadSite + nd::kTargetBodySystemRead.size(), nd::kCalleePerFollowerStep + nd::kPerFollowerStepSize);
  EXPECT_EQ(nd::kTargetBodySystemRead[0], kRexWrb);
  EXPECT_EQ(nd::kTargetBodySystemRead[1], kOpMovLoad);
  EXPECT_EQ(nd::kTargetBodySystemRead[2], kModRmRbxR15Disp32);
  std::size_t disp = 0;
  for (std::size_t i = 0; i < sizeof(std::uint32_t); ++i) {
    disp |= static_cast<std::size_t>(nd::kTargetBodySystemRead[kDisp32At + i]) << (i * kByteBits);
  }
  EXPECT_EQ(disp, nd::kSelfTargetBodySystem);
  EXPECT_EQ(nd::kSelfTargetBodySystem, kExpectedTargetBodySystem);
  EXPECT_EQ(nd::kSelfTargetIndex, kExpectedTargetIndex);
}

TEST(DroneFollowTargets, TheRegistrationTiesTheAddressToTheNameAndTheCall) {
  // LEA RCX,[rip+disp32] and the like: opcode bytes then the rel32 in the last four.
  constexpr std::array<std::uint8_t, 3> kLeaRcx = {0x48, 0x8d, 0x0d};
  constexpr std::array<std::uint8_t, 3> kLeaR9 = {0x4c, 0x8d, 0x0d};
  for (std::size_t i = 0; i < kLeaRcx.size(); ++i) {
    EXPECT_EQ(nd::kRegistrationLea[i], kLeaRcx[i]);
    EXPECT_EQ(nd::kClassNameLea[i], kLeaRcx[i]);
    EXPECT_EQ(nd::kUpdateNameLea[i], kLeaR9[i]);
  }
  EXPECT_EQ(nd::kRegistrationLeaSite, kExpectedRegistrationLeaSite);
  EXPECT_EQ(nd::kClassNameLeaSite, kExpectedClassNameLeaSite);
  EXPECT_EQ(nd::kUpdateNameLeaSite, kExpectedUpdateNameLeaSite);
  EXPECT_EQ(RipTarget(nd::kRegistrationLeaSite, kLeaSize, nd::kRegistrationLea.data() + kLeaRcx.size()), nd::kFollowUpdateVa);
  EXPECT_EQ(RipTarget(nd::kClassNameLeaSite, kLeaSize, nd::kClassNameLea.data() + kLeaRcx.size()), nd::kClassNameString);
  EXPECT_EQ(RipTarget(nd::kUpdateNameLeaSite, kLeaSize, nd::kUpdateNameLea.data() + kLeaR9.size()), nd::kUpdateNameString);
  EXPECT_EQ(nd::kClassNameString, kExpectedClassNameString);
  EXPECT_EQ(nd::kUpdateNameString, kExpectedUpdateNameString);
  EXPECT_EQ(nd::kRegisterCall[0], kOpCallRel32);
  EXPECT_EQ(RipTarget(nd::kRegisterCallSite, kCallSize, nd::kRegisterCall.data() + 1), nd::kRegisterFunction);
  EXPECT_EQ(nd::kRegisterCallSite, kExpectedRegisterCallSite);
  EXPECT_EQ(nd::kRegisterFunction, kExpectedRegisterFunction);
  // The phase: MOV ECX,imm32 with 0x7ffe.
  EXPECT_EQ(nd::kLastPhaseMov[0], kOpMovEcxImm32);
  EXPECT_EQ(ReadLe(nd::kLastPhaseMov.data() + 1, kRel32Size), nd::kRegistrationLastPhase);
  EXPECT_EQ(nd::kRegistrationLastPhase, kExpectedLastPhase);
  EXPECT_EQ(nd::kRegistrationFirstPhase, kExpectedFirstPhase);
  EXPECT_EQ(nd::kLastPhaseSite, kExpectedLastPhaseSite);
  // The registrar's caller ends in a tail JMP to it.
  EXPECT_EQ(nd::kRegistrarJmp[0], kOpJmpRel32);
  EXPECT_EQ(RipTarget(nd::kRegistrarJmpSite, kJmpSize, nd::kRegistrarJmp.data() + 1), nd::kRegistrar);
  EXPECT_EQ(nd::kRegistrar, kExpectedRegistrar);
  EXPECT_EQ(nd::kRegistrarCaller, kExpectedRegistrarCaller);
  EXPECT_EQ(nd::kRegistrarJmpSite, kExpectedRegistrarJmpSite);
}

TEST(DroneFollowTargets, TheClockFallbackReadsItsGlobal) {
  // 48 8b 05 91 c7 ba 01 c3: MOV RAX,[rip+0x1bac791] then RET at 0x1404f3950.
  constexpr std::array<std::uint8_t, 4> kRel = {0x91, 0xc7, 0xba, 0x01};
  constexpr std::size_t kMovSize = 7;
  EXPECT_EQ(RipTarget(nd::kCalleeClockFallback, kMovSize, kRel.data()), nd::kClockFallbackGlobal);
  EXPECT_EQ(nd::kClockFallbackGlobal, kExpectedClockGlobal);
}

// ---- Independent fixtures: the bytes ReVault returned, copied once, against which the header's sites and values are held -------
// A constant that the header and the test above both name can be changed in both at once; these arrays are the reads themselves
// (revault_read_memory, project echovr, echovr.exe), so such a change fails here.
namespace {

// revault_read_memory 0x140d33bf3, 101 bytes: the registrar's run from the callback LEA to the end of the register CALL.
constexpr std::uint64_t kRegistrarRunVa = 0x140d33bf3ULL;
constexpr std::size_t kRegistrarRunSize = 101;
constexpr std::array<std::uint8_t, kRegistrarRunSize> kRegistrarRunRead = {
    0x48, 0x8d, 0x0d, 0xb6, 0x20, 0x03, 0x00, 0x48, 0x89, 0x4d, 0xe7, 0x48, 0xc7, 0x45, 0xef, 0x00,  // 0x140d33bf3
    0x00, 0x00, 0x00, 0x44, 0x89, 0x7d, 0xf7, 0x0f, 0x10, 0x45, 0xe7, 0x0f, 0x29, 0x45, 0x07, 0xf2,  // 0x140d33c03
    0x0f, 0x10, 0x4d, 0xf7, 0xf2, 0x0f, 0x11, 0x4d, 0x17, 0x66, 0x44, 0x89, 0x7c, 0x24, 0x40, 0x4c,  // 0x140d33c13
    0x89, 0x7c, 0x24, 0x38, 0xb9, 0xfe, 0x7f, 0x00, 0x00, 0x66, 0x89, 0x4c, 0x24, 0x30, 0x66, 0x89,  // 0x140d33c23
    0x74, 0x24, 0x28, 0x48, 0x8d, 0x0d, 0xb3, 0x57, 0xf8, 0x00, 0x48, 0x89, 0x4c, 0x24, 0x20, 0x4c,  // 0x140d33c33
    0x8d, 0x0d, 0xd7, 0xfe, 0x9d, 0x00, 0x4c, 0x8d, 0x45, 0x07, 0x48, 0x8b, 0xd0, 0x48, 0x8b, 0xcb,  // 0x140d33c43
    0xe8, 0xb8, 0x2b, 0x7d, 0xff,                                                                    // 0x140d33c53
};
// The instruction before MOV ECX,0x7ffe: MOV [RSP+0x38],R15 (4c 89 7c 24 38), at 0x140d33c22 (revault_disassemble of the registrar).
constexpr std::array<std::uint8_t, 5> kStoreR15Bytes = {0x4c, 0x89, 0x7c, 0x24, 0x38};
// MOV [RSP+0x28],SI (66 89 74 24 28) at 0x140d33c31 (revault_search_instructions 'word ptr \[RSP \+ 0x28\], SI' on echovr.exe).
constexpr std::uint64_t kSiStoreVa = 0x140d33c31ULL;
constexpr std::array<std::uint8_t, 5> kSiStoreBytes = {0x66, 0x89, 0x74, 0x24, 0x28};
// revault_read_memory 0x140d33a69, 5 bytes: MOV ESI,0x6000.
constexpr std::uint8_t kOpMovEsiImm32 = 0xbe;
constexpr std::array<std::uint8_t, 5> kMovEsiRead = {0xbe, 0x00, 0x60, 0x00, 0x00};
// revault_read_memory 0x14011cba0, 30 bytes: FUN_14011cba0 whole (revault_function size 30), its last instruction the tail JMP.
constexpr std::size_t kRegistrarCallerSize = 30;
constexpr std::array<std::uint8_t, kRegistrarCallerSize> kRegistrarCallerRead = {
    0x40, 0x53, 0x48, 0x83, 0xec, 0x20, 0x48, 0x8b, 0xca, 0x48, 0x8b, 0xda, 0xe8, 0x9f, 0x55,
    0x7c, 0x00, 0x48, 0x8b, 0xcb, 0x48, 0x83, 0xc4, 0x20, 0x5b, 0xe9, 0xc2, 0x5a, 0xc1, 0x00,
};
// revault_read_memory 0x14217e950, 12 bytes: the .pdata RUNTIME_FUNCTION of the Update (begin, end, unwind RVAs).
constexpr std::size_t kRuntimeFunctionSize = 12;
constexpr std::size_t kRuntimeFunctionEndAt = 4;
constexpr std::size_t kRuntimeFunctionUnwindAt = 8;
constexpr std::array<std::uint8_t, kRuntimeFunctionSize> kUpdatePdataRead = {0xb0, 0x5c, 0xd6, 0x00, 0x37, 0x5d,
                                                                             0xd6, 0x00, 0x98, 0x57, 0xeb, 0x01};
// revault_read_memory 0x142179e44, 12 bytes: the .pdata RUNTIME_FUNCTION of the per-follower step (revault_xrefs' [data] row).
constexpr std::array<std::uint8_t, kRuntimeFunctionSize> kStepPdataRead = {0x10, 0x4f, 0xce, 0x00, 0xcb, 0x52,
                                                                           0xce, 0x00, 0xe4, 0x32, 0xf8, 0x01};

// The offset of `va` in the registrar read, and whether `bytes` sit there.
template <std::size_t N>
bool InRegistrarRead(std::uint64_t va, const std::array<std::uint8_t, N>& bytes) {
  if (va < kRegistrarRunVa || va - kRegistrarRunVa + N > kRegistrarRunSize) return false;
  const std::size_t at = static_cast<std::size_t>(va - kRegistrarRunVa);
  for (std::size_t i = 0; i < N; ++i) {
    if (kRegistrarRunRead[at + i] != bytes[i]) return false;
  }
  return true;
}

}  // namespace

TEST(DroneFollowTargets, TheLastPhaseMovSitsAtItsSiteInTheRegistrarRead) {
  EXPECT_TRUE(InRegistrarRead(nd::kLastPhaseSite, nd::kLastPhaseMov));
  // The byte before is the last byte of MOV [RSP+0x38],R15, whole in the read just before the site.
  EXPECT_TRUE(InRegistrarRead(nd::kLastPhaseSite - kStoreR15Bytes.size(), kStoreR15Bytes));
  const std::size_t at = static_cast<std::size_t>(nd::kLastPhaseSite - kRegistrarRunVa);
  EXPECT_EQ(ReadLe(kRegistrarRunRead.data() + at + 1, kRel32Size), nd::kRegistrationLastPhase);
}

TEST(DroneFollowTargets, TheRegistrationRowsSitInTheRegistrarRead) {
  EXPECT_EQ(nd::kRegistrationLeaSite, kRegistrarRunVa);
  EXPECT_TRUE(InRegistrarRead(nd::kRegistrationLeaSite, nd::kRegistrationLea));
  EXPECT_TRUE(InRegistrarRead(nd::kClassNameLeaSite, nd::kClassNameLea));
  EXPECT_TRUE(InRegistrarRead(nd::kUpdateNameLeaSite, nd::kUpdateNameLea));
  EXPECT_TRUE(InRegistrarRead(nd::kRegisterCallSite, nd::kRegisterCall));
  EXPECT_EQ(nd::kRegisterCallSite + kCallSize, kRegistrarRunVa + kRegistrarRunSize);  // the CALL ends the read
  // Each target recomputed from the read's own rel32, not from the header's copy of the bytes.
  constexpr std::size_t kLeaOpcodeSize = 3;
  const auto rel = [](std::uint64_t site, std::size_t skip) {
    return kRegistrarRunRead.data() + static_cast<std::size_t>(site - kRegistrarRunVa) + skip;
  };
  EXPECT_EQ(RipTarget(nd::kRegistrationLeaSite, kLeaSize, rel(nd::kRegistrationLeaSite, kLeaOpcodeSize)), nd::kFollowUpdateVa);
  EXPECT_EQ(RipTarget(nd::kClassNameLeaSite, kLeaSize, rel(nd::kClassNameLeaSite, kLeaOpcodeSize)), nd::kClassNameString);
  EXPECT_EQ(RipTarget(nd::kUpdateNameLeaSite, kLeaSize, rel(nd::kUpdateNameLeaSite, kLeaOpcodeSize)), nd::kUpdateNameString);
  EXPECT_EQ(RipTarget(nd::kRegisterCallSite, kCallSize, rel(nd::kRegisterCallSite, 1)), nd::kRegisterFunction);
}

TEST(DroneFollowTargets, TheFirstPhaseIsTheMovEsiImmediateAndSiIsStored) {
  EXPECT_EQ(kMovEsiRead[0], kOpMovEsiImm32);
  EXPECT_EQ(ReadLe(kMovEsiRead.data() + 1, kRel32Size), nd::kRegistrationFirstPhase);
  EXPECT_TRUE(InRegistrarRead(kSiStoreVa, kSiStoreBytes));
}

TEST(DroneFollowTargets, TheRegistrarCallerEndsInTheJmpRead) {
  ASSERT_GE(nd::kRegistrarJmpSite, nd::kRegistrarCaller);
  const std::size_t at = static_cast<std::size_t>(nd::kRegistrarJmpSite - nd::kRegistrarCaller);
  ASSERT_EQ(at + kJmpSize, kRegistrarCallerSize);  // the JMP is the function's last instruction
  for (std::size_t i = 0; i < kJmpSize; ++i) {
    EXPECT_EQ(kRegistrarCallerRead[at + i], nd::kRegistrarJmp[i]) << "jmp byte " << i;
  }
  EXPECT_EQ(RipTarget(nd::kRegistrarJmpSite, kJmpSize, kRegistrarCallerRead.data() + at + 1), nd::kRegistrar);
}

TEST(DroneFollowTargets, ThePdataEntriesAreTheReads) {
  EXPECT_EQ(ReadLe(kUpdatePdataRead.data(), kRel32Size), nd::kFollowUpdateRva);
  EXPECT_EQ(ReadLe(kUpdatePdataRead.data() + kRuntimeFunctionEndAt, kRel32Size), nd::kPdataEndRva);
  EXPECT_EQ(ReadLe(kUpdatePdataRead.data() + kRuntimeFunctionUnwindAt, kRel32Size), nd::kPdataUnwindRva);
  const std::uint64_t stepBegin = ReadLe(kStepPdataRead.data(), kRel32Size);
  const std::uint64_t stepEnd = ReadLe(kStepPdataRead.data() + kRuntimeFunctionEndAt, kRel32Size);
  EXPECT_EQ(nd::kFollowImageBase + stepBegin, nd::kCalleePerFollowerStep);
  EXPECT_EQ(stepEnd - stepBegin, nd::kPerFollowerStepSize);
}

// ---- The function's own bytes: every row of the table held whole (opcode, ModRM, operands and length) ----------------------------
namespace {

// revault_read_memory 0x140d65cb0, 135 bytes: the whole of CR15NetFollowPlayerCS::Update.
constexpr std::size_t kFunctionReadSize = 135;
constexpr std::array<std::uint8_t, kFunctionReadSize> kFunctionRead = {
    0x48, 0x89, 0x5c, 0x24, 0x10, 0x57, 0x48, 0x83, 0xec, 0x20, 0x48, 0x8b, 0xd9, 0x48, 0x8b, 0x89,  // 0x140d65cb0
    0x80, 0x00, 0x00, 0x00, 0x48, 0x8b, 0x41, 0x10, 0x48, 0x85, 0xc0, 0x75, 0x05, 0xe8, 0x7e, 0xdc,  // 0x140d65cc0
    0x78, 0xff, 0x8b, 0x40, 0x3c, 0x33, 0xff, 0x89, 0x83, 0x98, 0x01, 0x00, 0x00, 0x66, 0x3b, 0xbb,  // 0x140d65cd0
    0xf4, 0x00, 0x00, 0x00, 0x73, 0x46, 0x66, 0x66, 0x0f, 0x1f, 0x84, 0x00, 0x00, 0x00, 0x00, 0x00,  // 0x140d65ce0
    0x48, 0x8b, 0x83, 0xd8, 0x00, 0x00, 0x00, 0x0f, 0xb7, 0xcf, 0x0f, 0xb7, 0x14, 0x48, 0x48, 0x8b,  // 0x140d65cf0
    0x83, 0xc8, 0x00, 0x00, 0x00, 0x66, 0x89, 0x54, 0x24, 0x30, 0x0f, 0xb7, 0x4c, 0x90, 0x02, 0x66,  // 0x140d65d00
    0x89, 0x4c, 0x24, 0x32, 0x48, 0x8b, 0xcb, 0x8b, 0x54, 0x24, 0x30, 0xe8, 0xf0, 0xf1, 0xf7, 0xff,  // 0x140d65d10
    0x66, 0xff, 0xc7, 0x66, 0x3b, 0xbb, 0xf4, 0x00, 0x00, 0x00, 0x72, 0xc4, 0x48, 0x8b, 0x5c, 0x24,  // 0x140d65d20
    0x38, 0x48, 0x83, 0xc4, 0x20, 0x5f, 0xc3,                                                        // 0x140d65d30
};
// revault_disassemble 0x140d65cb0: the address of each of its 32 instructions.
constexpr std::size_t kFunctionInstructionCount = 32;
constexpr std::array<std::uint64_t, kFunctionInstructionCount> kFunctionInstructionVas = {
    0x140d65cb0, 0x140d65cb5, 0x140d65cb6, 0x140d65cba, 0x140d65cbd, 0x140d65cc4, 0x140d65cc8, 0x140d65ccb,
    0x140d65ccd, 0x140d65cd2, 0x140d65cd5, 0x140d65cd7, 0x140d65cdd, 0x140d65ce4, 0x140d65ce6, 0x140d65cf0,
    0x140d65cf7, 0x140d65cfa, 0x140d65cfe, 0x140d65d05, 0x140d65d0a, 0x140d65d0f, 0x140d65d14, 0x140d65d17,
    0x140d65d1b, 0x140d65d20, 0x140d65d23, 0x140d65d2a, 0x140d65d2c, 0x140d65d31, 0x140d65d35, 0x140d65d36,
};

// True when `va` starts one of the function's instructions, or is the end of the function.
bool IsInstructionBoundary(std::uint64_t va) {
  if (va == nd::kFollowUpdateVa + kFunctionReadSize) return true;
  for (const std::uint64_t start : kFunctionInstructionVas) {
    if (start == va) return true;
  }
  return false;
}

// The row's `length` bytes equal the read at its offset, it is one whole instruction (it starts on a boundary and its end is
// the next one), and the bytes past `length` in the row's array are zero.
template <std::size_t N>
::testing::AssertionResult WholeInstructionInRead(std::uint64_t va, std::size_t length, const std::array<std::uint8_t, N>& bytes) {
  if (va < nd::kFollowUpdateVa || va - nd::kFollowUpdateVa + length > kFunctionReadSize || length > N) {
    return ::testing::AssertionFailure() << "outside the read";
  }
  if (!IsInstructionBoundary(va)) return ::testing::AssertionFailure() << "does not start an instruction";
  if (!IsInstructionBoundary(va + length)) return ::testing::AssertionFailure() << "does not end on an instruction";
  const std::size_t at = static_cast<std::size_t>(va - nd::kFollowUpdateVa);
  for (std::size_t i = 0; i < N; ++i) {
    const std::uint8_t want = i < length ? kFunctionRead[at + i] : 0;
    if (bytes[i] != want) return ::testing::AssertionFailure() << "byte " << i << " differs from the read";
  }
  return ::testing::AssertionSuccess();
}

}  // namespace

TEST(DroneFollowTargets, EveryBodyRowIsAWholeInstructionOfTheFunctionRead) {
  EXPECT_EQ(nd::kFollowUpdateSize, kFunctionReadSize);
  EXPECT_EQ(kFunctionInstructionVas.front(), nd::kFollowUpdateVa);
  for (std::size_t i = 0; i < nd::kFieldReads.size(); ++i) {
    const nd::FieldRead& row = nd::kFieldReads[i];
    EXPECT_TRUE(WholeInstructionInRead(row.va, row.length, row.bytes)) << "field row " << i;
  }
  for (std::size_t i = 0; i < nd::kScaleReads.size(); ++i) {
    const nd::ScaleRead& row = nd::kScaleReads[i];
    EXPECT_TRUE(WholeInstructionInRead(row.va, row.length, row.bytes)) << "scale row " << i;
  }
  for (std::size_t i = 0; i < nd::kCallSites.size(); ++i) {
    const nd::CallSite& c = nd::kCallSites[i];
    EXPECT_TRUE(WholeInstructionInRead(c.site, c.bytes.size(), c.bytes)) << "call " << i;
  }
}

TEST(DroneFollowTargets, ThePrologueAndTheRetAreTheFunctionRead) {
  for (std::size_t i = 0; i < nd::kPrologueSize; ++i) {
    EXPECT_EQ(nd::kPrologueBytes[i], kFunctionRead[i]) << "prologue byte " << i;
  }
  EXPECT_TRUE(IsInstructionBoundary(nd::kFollowUpdateVa + nd::kPrologueBoundary));
  const std::size_t retAt = static_cast<std::size_t>(nd::kRetRva - nd::kFollowUpdateRva);
  ASSERT_LT(retAt, kFunctionReadSize);
  EXPECT_EQ(kFunctionRead[retAt], nd::kRetOpcode);
  EXPECT_EQ(nd::kFollowImageBase + nd::kRetRva, kFunctionInstructionVas.back());
  EXPECT_EQ(retAt + 1, kFunctionReadSize);  // the RET is the last byte
}
