// Tests for combat/medigun/medigun_targets.h: the table is held to the bytes it was read from. The 42 bytes of GetWeaponSlot carry
// the layout (table, record array, record size, slot offset, entry scale), so each layout constant is compared with the byte it
// was read from; each of the six call sites' E8 rel32 lands on the getter; the prologue is the first 16 bytes and Cat's 13-byte
// check is a prefix of it. Every value is also a compile-time value (static_assert), so a changed constant is a build error.
#include "combat/medigun/medigun_targets.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <set>

namespace nm = nevr_combat_medigun;

namespace {

// Byte positions inside the body, from the decode in the header (each is the immediate or displacement of one instruction).
constexpr std::size_t kIndexTableDispAt = 3;     // mov rax,[rcx+disp32]
constexpr std::size_t kEntryScaleSibAt = 18;     // movzx r8d, word [rax+r9*scale]: the SIB byte
constexpr std::size_t kRecordsDispAt = 22;       // mov rax,[r10+disp32]
constexpr std::size_t kRecordSizeImmAt = 29;     // imul rcx,r8,imm8
constexpr std::size_t kSlotDispAt = 34;          // mov rcx,[rcx+rax+disp8]
constexpr std::size_t kRetAt = 41;
constexpr std::uint8_t kRetOpcode = 0xC3;
constexpr unsigned kSibScaleShift = 6;           // the scale is the top two bits of the SIB byte, as a power of two
constexpr std::size_t kCatCheckSize = 13;        // powerboost.cpp SLOT_BYTES
constexpr std::size_t kCallerCount = 6;
constexpr std::size_t kRel32Offset = 1;
constexpr unsigned kByteBits = 8;
constexpr std::size_t kRel32Size = 4;

// Cat's check, copied from src/runtime/combat/powerboost.cpp SLOT_BYTES (the same bytes his hook was written against).
constexpr std::uint8_t kCatSlotBytes[kCatCheckSize] = {0x48, 0x8b, 0x81, 0xc8, 0x00, 0x00, 0x00, 0x4c, 0x8b, 0xd1, 0x45, 0x0f, 0xb7};
// Cat's MANAGER_RET_RVA, MANAGER_CALL_BYTES (the E8 at the return address minus 5) and SLOT_RVA.
constexpr std::uint64_t kCatSlotRva = 0xcea200;
constexpr std::uint64_t kExpectedGetterVa = 0x140cea200;  // ReVault: echovr.exe, 42 bytes
constexpr std::uint64_t kCatManagerRetRva = 0xf0dc45;
constexpr std::uint8_t kCatManagerCall[nm::kCallInstructionSize] = {0xe8, 0xbb, 0xc5, 0xdd, 0xff};

constexpr std::uint64_t Target(const nm::Caller& c) {
  std::int32_t rel = 0;
  std::uint32_t u = 0;
  for (std::size_t i = 0; i < kRel32Size; ++i) u |= static_cast<std::uint32_t>(c.bytes[kRel32Offset + i]) << (kByteBits * i);
  rel = static_cast<std::int32_t>(u);
  return c.site + nm::kCallInstructionSize + static_cast<std::uint64_t>(static_cast<std::int64_t>(rel));
}

static_assert(nm::kPcWeaponSlotGetter == kExpectedGetterVa, "R8: the getter's VA");
static_assert(nm::kPcWeaponSlotGetter - nm::kImageBase == kCatSlotRva, "Cat's RVA is this VA");
static_assert(nm::kPcWeaponSlotGetterBody[kRetAt] == kRetOpcode, "the 42nd byte is the ret");
static_assert(nm::kPcWeaponSlotGetterBody.size() == nm::kWeaponSlotGetterSize, "size");

}  // namespace

TEST(MedigunTargets, PrologueIsTheFirstBytesOfTheBody) {
  for (std::size_t i = 0; i < nm::kPrologueSize; ++i) EXPECT_EQ(nm::kPcWeaponSlotGetterPrologue[i], nm::kPcWeaponSlotGetterBody[i]) << i;
}

TEST(MedigunTargets, CatsCheckIsAPrefixOfThePrologue) {
  for (std::size_t i = 0; i < kCatCheckSize; ++i) EXPECT_EQ(kCatSlotBytes[i], nm::kPcWeaponSlotGetterPrologue[i]) << i;
}

TEST(MedigunTargets, LayoutConstantsAreTheBytesTheyWereReadFrom) {
  const auto& b = nm::kPcWeaponSlotGetterBody;
  EXPECT_EQ(b[kIndexTableDispAt], nm::kEquipmentCsIndexTable);
  EXPECT_EQ(b[kRecordsDispAt], nm::kEquipmentCsRecords);
  EXPECT_EQ(b[kRecordSizeImmAt], nm::kEquipmentRecordSize);
  EXPECT_EQ(b[kSlotDispAt], nm::kEquipmentRecordWeaponSlot);
  EXPECT_EQ(std::size_t{1} << (b[kEntryScaleSibAt] >> kSibScaleShift), nm::kEquipmentCsIndexEntrySize);
}

TEST(MedigunTargets, EveryCallSiteLandsOnTheGetter) {
  ASSERT_EQ(nm::kPcCallers.size(), kCallerCount);
  for (const nm::Caller& c : nm::kPcCallers) {
    EXPECT_EQ(c.bytes[0], nm::kCallOpcode) << std::hex << c.site;
    EXPECT_EQ(Target(c), nm::kPcWeaponSlotGetter) << std::hex << c.site;
    EXPECT_GT(c.site, c.function) << std::hex << c.site;
  }
}

TEST(MedigunTargets, CallSitesAndCallersAreDistinct) {
  std::set<std::uint64_t> sites;
  std::set<std::uint64_t> functions;
  for (const nm::Caller& c : nm::kPcCallers) {
    sites.insert(c.site);
    functions.insert(c.function);
  }
  EXPECT_EQ(sites.size(), kCallerCount);
  EXPECT_EQ(functions.size(), kCallerCount);
}

TEST(MedigunTargets, CatsManagerCallIsTheWeaponSlotExpressionsCall) {
  const auto it = std::find_if(nm::kPcCallers.begin(), nm::kPcCallers.end(),
                               [](const nm::Caller& c) { return c.role == nm::CallerRole::kWeaponSlotExpression; });
  ASSERT_NE(it, nm::kPcCallers.end());
  EXPECT_EQ(it->site + nm::kCallInstructionSize, nm::kPcWeaponSlotExpressionReturn);
  EXPECT_EQ(nm::kPcWeaponSlotExpressionReturn - nm::kImageBase, kCatManagerRetRva);
  for (std::size_t i = 0; i < nm::kCallInstructionSize; ++i) EXPECT_EQ(it->bytes[i], kCatManagerCall[i]) << i;
}

TEST(MedigunTargets, OnlyTheEstablishedRolesAreGradedFact) {
  // The lookup expressions and the snapshot were read in their bodies; the exporter's and the change callback's roles are
  // reasoned, so a future edit that promotes them must change this list with its basis.
  for (const nm::Caller& c : nm::kPcCallers) {
    const bool reasoned = c.role == nm::CallerRole::kStateExporter || c.role == nm::CallerRole::kWeaponChangeCallback;
    EXPECT_EQ(c.roleGrade, reasoned ? nm::Grade::kInferred : nm::Grade::kFact) << std::hex << c.site;
  }
}

TEST(MedigunTargets, SiblingGettersSitBesideTheGetter) {
  // 0x140cea1a0, 0x140cea1d0 and 0x140cea200 are three small getters of one table, in address order.
  EXPECT_LT(nm::kPcWeaponActorsGetter, nm::kPcWeaponArmGetter);
  EXPECT_LT(nm::kPcWeaponArmGetter, nm::kPcWeaponSlotGetter);
  EXPECT_LT(nm::kEquipmentRecordLocalFlag, nm::kEquipmentRecordWeaponSlot);
  EXPECT_LT(nm::kEquipmentRecordWeaponSlot, nm::kEquipmentRecordWeaponArm);
  EXPECT_LT(nm::kEquipmentRecordWeaponArm, nm::kEquipmentRecordWeaponActors);
  EXPECT_LT(nm::kEquipmentRecordWeaponActors, nm::kEquipmentRecordSize);
}
