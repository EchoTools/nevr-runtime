// drone_observer_targets_test.cpp: the drone observers' pins and their pure decisions (drone_observer_targets.h,
// drone_observer_rules.h). Nothing here installs a hook: the owner is runtime/combat/bindings/drone_observers.cpp (ADR 0039).
//
// The prologue bytes below are typed from the echovr.exe read in this session (revault_read_memory), not copied from the header.
// The instruction lengths are typed from the same read, so a wrong pin cannot pass by matching itself.
#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "combat/drone/drone_observer_rules.h"
#include "combat/drone/drone_observer_targets.h"

namespace {

namespace obs = nevr_combat_drone_observers;

constexpr std::uint64_t kAttackTargetVaRead = 0x140caf9b0ULL;
constexpr std::uint64_t kEnterVaRead = 0x1412478d0ULL;

// The read bytes, as ReVault printed them at 0x140caf9b0 and 0x1412478d0 (16 bytes each; the pins are the whole instructions of each).
constexpr std::array<std::uint8_t, 16> kAttackTargetReadBytes = {0x48, 0x8b, 0xc4, 0x55, 0x53, 0x56, 0x57, 0x41,
                                                                 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57, 0x48};
constexpr std::array<std::uint8_t, 16> kEnterReadBytes = {0x40, 0x55, 0x56, 0x57, 0x48, 0x83, 0xec, 0x30,
                                                          0x48, 0x8b, 0x01, 0x48, 0x8b, 0xf1, 0xc7, 0x44};

// Instruction lengths read from the bytes above, one entry per instruction, in order.
constexpr std::array<std::size_t, 9> kAttackTargetInstructionLengths = {3, 1, 1, 1, 1, 2, 2, 2, 2};
constexpr std::array<std::size_t, 6> kEnterInstructionLengths = {2, 1, 1, 4, 3, 3};

constexpr std::size_t kBitsPerByte = 8;
constexpr std::uint8_t kFlipAllBits = 0xFF;
constexpr std::uint8_t kByteStartingAttackTargetNext = 0x48;  // the byte after the AttackTarget pin: REX of MOV
constexpr std::uint8_t kByteStartingEnterNext = 0xc7;        // the byte after the Enter pin: MOV dword ptr
constexpr std::uint64_t kHighHalfBit = 0x100000000ULL;
constexpr std::uint32_t kAllBits32 = 0xFFFFFFFFu;
constexpr std::uint64_t kAttackTargetRvaRead = 0xcaf9b0ULL;
constexpr std::uint64_t kEnterRvaRead = 0x12478d0ULL;
constexpr std::size_t kBitCount64 = 64;
constexpr std::size_t kHalfWidth = 32;
constexpr std::size_t kSpanBytes = 64;  // room past each pin, so a byte just past the pin is a real byte
constexpr std::size_t kFakeImageBytes = static_cast<std::size_t>(obs::kEnableComponentNodeEnterRva) + kSpanBytes;

// Distinct constants, one per data word, so a swapped index changes the decoded field.
constexpr std::uint64_t kActorValue = 0xA0A0000000000001ULL;
constexpr std::uint64_t kScopeValue = 0xB0B0000000000002ULL;
constexpr std::uint64_t kSystemValue = 0xC0C0000000000003ULL;
constexpr std::uint64_t kComponentValue = 0xD0D0000000000004ULL;
constexpr std::uint64_t kEnableValueLow = 0x00000001ULL;
constexpr std::uint64_t kAllBits = 0xFFFFFFFFFFFFFFFFULL;

template <std::size_t N>
void PlantAt(std::vector<std::uint8_t>& image, std::size_t rva, const std::array<std::uint8_t, N>& bytes) {
  for (std::size_t i = 0; i < N; ++i) image[rva + i] = bytes[i];
}

template <std::size_t N>
void ExpectEveryFlipRefused(std::vector<std::uint8_t>& image, std::size_t rva, const std::array<std::uint8_t, N>& pinned) {
  for (std::size_t i = 0; i < N; ++i) {
    for (std::size_t b = 0; b < kBitsPerByte; ++b) {
      SCOPED_TRACE(testing::Message() << "byte " << i << " bit " << b);
      const std::uint8_t saved = image[rva + i];
      image[rva + i] = static_cast<std::uint8_t>(saved ^ (1u << b));
      EXPECT_FALSE(obs::PrologueMatches(image.data() + rva, pinned));
      image[rva + i] = saved;
    }
  }
  EXPECT_TRUE(obs::PrologueMatches(image.data() + rva, pinned));
}

}  // namespace

// --- the addresses -------------------------------------------------------------------------------------------------------

TEST(DroneObserverTargets, AttackTargetVaIsTheReadAddress) {
  EXPECT_EQ(obs::kAttackTargetVa, kAttackTargetVaRead);
  EXPECT_EQ(obs::kAttackTargetRva, kAttackTargetRvaRead);
}

TEST(DroneObserverTargets, EnterVaIsTheReadAddress) {
  EXPECT_EQ(obs::kEnableComponentNodeEnterVa, kEnterVaRead);
  EXPECT_EQ(obs::kEnableComponentNodeEnterRva, kEnterRvaRead);
}

// --- the prologues: the pins are the bytes read, and they end on an instruction boundary -------------------------------

TEST(DroneObserverTargets, AttackTargetPrologueIsTheReadBytes) {
  for (std::size_t i = 0; i < obs::kAttackTargetPrologue.size(); ++i) {
    SCOPED_TRACE(testing::Message() << "byte " << i);
    EXPECT_EQ(obs::kAttackTargetPrologue[i], kAttackTargetReadBytes[i]);
  }
}

TEST(DroneObserverTargets, EnterPrologueIsTheReadBytes) {
  for (std::size_t i = 0; i < obs::kEnableComponentNodeEnterPrologue.size(); ++i) {
    SCOPED_TRACE(testing::Message() << "byte " << i);
    EXPECT_EQ(obs::kEnableComponentNodeEnterPrologue[i], kEnterReadBytes[i]);
  }
}

TEST(DroneObserverTargets, PinsEndOnAnInstructionBoundary) {
  std::size_t sum = 0;
  for (std::size_t len : kAttackTargetInstructionLengths) sum += len;
  EXPECT_EQ(sum, obs::kAttackTargetPrologue.size());
  EXPECT_EQ(kAttackTargetReadBytes[sum], kByteStartingAttackTargetNext) << "the byte after the pin starts a new instruction";

  sum = 0;
  for (std::size_t len : kEnterInstructionLengths) sum += len;
  EXPECT_EQ(sum, obs::kEnableComponentNodeEnterPrologue.size());
  EXPECT_EQ(kEnterReadBytes[sum], kByteStartingEnterNext) << "the byte after the pin starts a new instruction";
}

// --- matching on a fake image: the real RVA in a buffer of the real size -------------------------------------------------

TEST(DroneObserverTargets, PrologueMatchesAtItsRealRva) {
  std::vector<std::uint8_t> image(kFakeImageBytes, 0);
  PlantAt(image, static_cast<std::size_t>(obs::kAttackTargetRva), obs::kAttackTargetPrologue);
  PlantAt(image, static_cast<std::size_t>(obs::kEnableComponentNodeEnterRva), obs::kEnableComponentNodeEnterPrologue);
  EXPECT_TRUE(obs::PrologueMatches(image.data() + obs::kAttackTargetRva, obs::kAttackTargetPrologue));
  EXPECT_TRUE(obs::PrologueMatches(image.data() + obs::kEnableComponentNodeEnterRva, obs::kEnableComponentNodeEnterPrologue));
}

TEST(DroneObserverTargets, EveryFlippedByteOfAttackTargetIsRefused) {
  std::vector<std::uint8_t> image(kFakeImageBytes, 0);
  const auto rva = static_cast<std::size_t>(obs::kAttackTargetRva);
  PlantAt(image, rva, obs::kAttackTargetPrologue);
  ExpectEveryFlipRefused(image, rva, obs::kAttackTargetPrologue);
}

TEST(DroneObserverTargets, EveryFlippedByteOfEnterIsRefused) {
  std::vector<std::uint8_t> image(kFakeImageBytes, 0);
  const auto rva = static_cast<std::size_t>(obs::kEnableComponentNodeEnterRva);
  PlantAt(image, rva, obs::kEnableComponentNodeEnterPrologue);
  ExpectEveryFlipRefused(image, rva, obs::kEnableComponentNodeEnterPrologue);
}

TEST(DroneObserverTargets, ByteJustPastEachPinIsNotCompared) {
  std::vector<std::uint8_t> image(kFakeImageBytes, 0);
  const auto attack = static_cast<std::size_t>(obs::kAttackTargetRva);
  const auto enter = static_cast<std::size_t>(obs::kEnableComponentNodeEnterRva);
  PlantAt(image, attack, obs::kAttackTargetPrologue);
  PlantAt(image, enter, obs::kEnableComponentNodeEnterPrologue);
  image[attack + obs::kAttackTargetPrologue.size()] ^= kFlipAllBits;
  image[enter + obs::kEnableComponentNodeEnterPrologue.size()] ^= kFlipAllBits;
  EXPECT_TRUE(obs::PrologueMatches(image.data() + attack, obs::kAttackTargetPrologue));
  EXPECT_TRUE(obs::PrologueMatches(image.data() + enter, obs::kEnableComponentNodeEnterPrologue));
}

TEST(DroneObserverTargets, ByteJustBeforeEachPinIsNotCompared) {
  std::vector<std::uint8_t> image(kFakeImageBytes, 0);
  const auto attack = static_cast<std::size_t>(obs::kAttackTargetRva);
  const auto enter = static_cast<std::size_t>(obs::kEnableComponentNodeEnterRva);
  PlantAt(image, attack, obs::kAttackTargetPrologue);
  PlantAt(image, enter, obs::kEnableComponentNodeEnterPrologue);
  image[attack - 1] ^= kFlipAllBits;
  image[enter - 1] ^= kFlipAllBits;
  EXPECT_TRUE(obs::PrologueMatches(image.data() + attack, obs::kAttackTargetPrologue));
  EXPECT_TRUE(obs::PrologueMatches(image.data() + enter, obs::kEnableComponentNodeEnterPrologue));
}

// --- the decode of CEnableComponentNode::Enter's data --------------------------------------------------------------------

TEST(DroneObserverRules, DecodeReadsEachFieldFromItsOwnWord) {
  const std::array<std::uint64_t, obs::kEnableDataWords> data = {kActorValue, kScopeValue, kSystemValue, kComponentValue,
                                                                 kEnableValueLow};
  const obs::EnableNodeFact fact = obs::DecodeEnableNode(data);
  EXPECT_EQ(fact.actor, kActorValue);
  EXPECT_EQ(fact.system, kSystemValue);
  EXPECT_EQ(fact.component, kComponentValue);
  EXPECT_EQ(fact.enable, 1u);
}

TEST(DroneObserverRules, WordIndexesAreTheGamesOrder) {
  EXPECT_EQ(obs::kActorWord, 0u);
  EXPECT_EQ(obs::kScopeWord, 1u);
  EXPECT_EQ(obs::kSystemWord, 2u);
  EXPECT_EQ(obs::kComponentWord, 3u);
  EXPECT_EQ(obs::kEnableWord, 4u);
}

TEST(DroneObserverRules, ScopeWordIsNotInTheFact) {
  const std::array<std::uint64_t, obs::kEnableDataWords> data = {0, kScopeValue, 0, 0, 0};
  const obs::EnableNodeFact fact = obs::DecodeEnableNode(data);
  EXPECT_EQ(fact.actor, 0u);
  EXPECT_EQ(fact.system, 0u);
  EXPECT_EQ(fact.component, 0u);
  EXPECT_EQ(fact.enable, 0u);
}

TEST(DroneObserverRules, EnableKeepsTheLowThirtyTwoBitsOfItsWordForEveryBit) {
  for (std::size_t b = 0; b < kBitCount64; ++b) {
    SCOPED_TRACE(testing::Message() << "enable bit " << b);
    const std::uint64_t word = 1ULL << b;
    const std::array<std::uint64_t, obs::kEnableDataWords> data = {0, 0, 0, 0, word};
    const std::uint32_t expected = b < kHalfWidth ? static_cast<std::uint32_t>(1ULL << b) : 0u;
    EXPECT_EQ(obs::DecodeEnableNode(data).enable, expected);
  }
}

TEST(DroneObserverRules, EnableOfAllBitsIsTheLowWordAndHighBitsAreDropped) {
  const std::array<std::uint64_t, obs::kEnableDataWords> all = {0, 0, 0, 0, kAllBits};
  EXPECT_EQ(obs::DecodeEnableNode(all).enable, kAllBits32);
  const std::array<std::uint64_t, obs::kEnableDataWords> high = {0, 0, 0, 0, kHighHalfBit};
  EXPECT_EQ(obs::DecodeEnableNode(high).enable, 0u);
  const std::array<std::uint64_t, obs::kEnableDataWords> zero = {0, 0, 0, 0, 0};
  EXPECT_EQ(obs::DecodeEnableNode(zero).enable, 0u);
}

namespace {

// The callees the observers hook or call besides the two above, typed from the revault_disassemble reads of this change (project
// echovr, echovr.exe), one instruction per row; the pins are those rows' bytes run together.
struct CalleeRead {
  std::uint64_t va;
  std::vector<std::vector<std::uint8_t>> instructions;
};
const CalleeRead kComponentDisableRead = {0x1409cb780ULL, {{0x48, 0x83, 0xec, 0x78}, {0x48, 0x8b, 0xc1}, {0x66, 0x44, 0x89, 0x44, 0x24, 0x20}}};
const CalleeRead kSetVelocityRead = {0x140469cb0ULL,
                                     {{0x48, 0x89, 0x5c, 0x24, 0x08}, {0x48, 0x89, 0x74, 0x24, 0x10}, {0x57}, {0x48, 0x83, 0xec, 0x60}}};
const CalleeRead kTargetTransformRead = {0x140d5fe40ULL,
                                         {{0x48, 0x89, 0x5c, 0x24, 0x08}, {0x48, 0x89, 0x74, 0x24, 0x10}, {0x57}, {0x48, 0x83, 0xec, 0x40}}};
const CalleeRead kDeferredQueueAddRead = {0x140198c40ULL,
                                          {{0x48, 0x89, 0x5c, 0x24, 0x20}, {0x56}, {0x41, 0x56}, {0x41, 0x57}, {0x48, 0x83, 0xec, 0x30}}};
const CalleeRead kBulletDamageRead = {
    0x140cc02f0ULL, {{0x48, 0x89, 0x6c, 0x24, 0x10}, {0x48, 0x89, 0x74, 0x24, 0x18}, {0x57}, {0x48, 0x81, 0xec, 0x80, 0x00, 0x00, 0x00}}};

template <std::size_t N>
void ExpectPinIsTheRead(std::uint64_t va, const std::array<std::uint8_t, N>& pin, const CalleeRead& read) {
  EXPECT_EQ(va, read.va);
  std::vector<std::uint8_t> bytes;
  for (const auto& instruction : read.instructions) bytes.insert(bytes.end(), instruction.begin(), instruction.end());
  ASSERT_EQ(pin.size(), bytes.size()) << "the pin must end where an instruction ends";
  for (std::size_t i = 0; i < N; ++i) EXPECT_EQ(pin[i], bytes[i]) << "byte " << i;
}

}  // namespace

TEST(DroneObserverTargets, ComponentDisablePinIsTheRead) {
  ExpectPinIsTheRead(obs::kComponentDisableVa, obs::kComponentDisablePrologue, kComponentDisableRead);
}

TEST(DroneObserverTargets, SetVelocityPinIsTheRead) { ExpectPinIsTheRead(obs::kSetVelocityVa, obs::kSetVelocityPrologue, kSetVelocityRead); }

TEST(DroneObserverTargets, TargetTransformPinIsTheRead) {
  ExpectPinIsTheRead(obs::kTargetTransformVa, obs::kTargetTransformPrologue, kTargetTransformRead);
}

TEST(DroneObserverTargets, DeferredQueueAddPinIsTheRead) {
  ExpectPinIsTheRead(obs::kDeferredQueueAddVa, obs::kDeferredQueueAddPrologue, kDeferredQueueAddRead);
}

TEST(DroneObserverTargets, BulletDamagePinIsTheRead) { ExpectPinIsTheRead(obs::kBulletDamageVa, obs::kBulletDamagePrologue, kBulletDamageRead); }

// --- the ReVault reconstructions the pins rest on --------------------------------------------------------------------------

namespace {

// The node of each pin, typed from revault_reconstruction_nodes (project echovr, echovr.exe) as it listed them in this change,
// and the grade of each submission (its @confidence line).
const std::vector<obs::RevaultNode> kNodesRead = {
    {0x140caf9b0ULL, 100895213ULL, 'M'},  // AttackTarget
    {0x1412478d0ULL, 100895210ULL, 'M'},  // CEnableComponentNode::Enter
    {0x1409cb780ULL, 100895208ULL, 'H'},  // Component_Disable
    {0x140469cb0ULL, 100895260ULL, 'M'},  // the chase's vec3 set
    {0x140d5fe40ULL, 100895261ULL, 'M'},  // the target transform
    {0x140198c40ULL, 100895262ULL, 'H'},  // CDeferredMethodQueue add
    {0x140cc02f0ULL, 100895245ULL, 'M'},  // bullet damage
};

// The bytes revault_read_memory returned at each callee, from its entry: the pin's instructions, then the whole instruction
// that follows the pin.
struct EntryRead {
  std::uint64_t va;
  std::vector<std::uint8_t> bytes;
  std::size_t nextInstructionBytes;
};
// The lengths of the instructions that follow the pins, from the reads below.
constexpr std::size_t kSevenByteInstruction = 7;  // LEA RCX,[rip+disp32]; MOV RAX,[RCX+disp32]; CMP dword [RCX+disp32],imm8
constexpr std::size_t kSixBytesRead = 6;          // the part of MOV RAX,[RCX+0xc8] the 24-byte read holds

const std::vector<EntryRead> kEntryReads = {
    // SUB RSP,0x78; MOV RAX,RCX; MOV [RSP+0x20],R8W; then LEA RCX,[rip+disp32] (48 8d 0d + 4).
    {0x1409cb780ULL, {0x48, 0x83, 0xec, 0x78, 0x48, 0x8b, 0xc1, 0x66, 0x44, 0x89, 0x44, 0x24, 0x20, 0x48, 0x8d, 0x0d, 0x78, 0x66,
                      0x8e, 0xff},
     kSevenByteInstruction},
    // ...; SUB RSP,0x60; then MOV RAX,[RCX+0xc8].
    {0x140469cb0ULL, {0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x74, 0x24, 0x10, 0x57, 0x48, 0x83, 0xec, 0x60, 0x48, 0x8b, 0x81,
                      0xc8, 0x00, 0x00, 0x00},
     kSevenByteInstruction},
    // ...; SUB RSP,0x40; then MOV RAX,[RCX+0xd0].
    {0x140d5fe40ULL, {0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x74, 0x24, 0x10, 0x57, 0x48, 0x83, 0xec, 0x40, 0x48, 0x8b, 0x81,
                      0xd0, 0x00, 0x00, 0x00},
     kSevenByteInstruction},
    // ...; SUB RSP,0x30; then CMP dword [RCX+0x1f8],0.
    {0x140198c40ULL, {0x48, 0x89, 0x5c, 0x24, 0x20, 0x56, 0x41, 0x56, 0x41, 0x57, 0x48, 0x83, 0xec, 0x30, 0x83, 0xb9, 0xf8, 0x01,
                      0x00, 0x00, 0x00},
     kSevenByteInstruction},
    // ...; SUB RSP,0x80; then MOV RAX,[RCX+0xc8] (the six bytes read; the last displacement byte is past the read).
    {0x140cc02f0ULL, {0x48, 0x89, 0x6c, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x57, 0x48, 0x81, 0xec, 0x80, 0x00, 0x00, 0x00,
                      0x48, 0x8b, 0x81, 0xc8, 0x00, 0x00},
     kSixBytesRead},
};

// kEntryReads in order.
constexpr std::size_t kDisableEntry = 0;
constexpr std::size_t kSetVelocityEntry = 1;
constexpr std::size_t kTargetTransformEntry = 2;
constexpr std::size_t kDeferredQueueAddEntry = 3;
constexpr std::size_t kBulletDamageEntry = 4;

template <std::size_t N>
void ExpectPinIsTheEntryRead(std::uint64_t va, const std::array<std::uint8_t, N>& pin, const EntryRead& read) {
  EXPECT_EQ(va, read.va);
  ASSERT_EQ(N + read.nextInstructionBytes, read.bytes.size()) << "the pin ends where the next instruction starts";
  for (std::size_t i = 0; i < N; ++i) EXPECT_EQ(pin[i], read.bytes[i]) << "byte " << i;
}

// Byte offsets of Enter's data words, as node 100895210's listing reads them ([RDI], [RDI+0x8], [RDI+0x10], [RDI+0x18],
// dword [RDI+0x20]).
constexpr std::size_t kActorOffsetRead = 0x00;      // [RDI]
constexpr std::size_t kScopeOffsetRead = 0x08;      // [RDI+0x8]
constexpr std::size_t kSystemOffsetRead = 0x10;     // [RDI+0x10]
constexpr std::size_t kComponentOffsetRead = 0x18;  // [RDI+0x18]
constexpr std::size_t kEnableOffsetRead = 0x20;     // dword [RDI+0x20]
constexpr std::array<std::size_t, obs::kEnableDataWords> kEnterDataOffsetsRead = {kActorOffsetRead, kScopeOffsetRead, kSystemOffsetRead,
                                                                                 kComponentOffsetRead, kEnableOffsetRead};

}  // namespace

TEST(DroneObserverTargets, EveryPinRestsOnItsReVaultNode) {
  ASSERT_EQ(obs::kNodes.size(), kNodesRead.size());
  for (std::size_t i = 0; i < kNodesRead.size(); ++i) {
    SCOPED_TRACE(testing::Message() << "node row " << i);
    EXPECT_EQ(obs::kNodes[i].va, kNodesRead[i].va);
    EXPECT_EQ(obs::kNodes[i].id, kNodesRead[i].id);
    EXPECT_EQ(obs::kNodes[i].grade, kNodesRead[i].grade);
  }
}

TEST(DroneObserverTargets, EachCalleePinIsItsEntryReadUpToTheNextInstruction) {
  ExpectPinIsTheEntryRead(obs::kComponentDisableVa, obs::kComponentDisablePrologue, kEntryReads[kDisableEntry]);
  ExpectPinIsTheEntryRead(obs::kSetVelocityVa, obs::kSetVelocityPrologue, kEntryReads[kSetVelocityEntry]);
  ExpectPinIsTheEntryRead(obs::kTargetTransformVa, obs::kTargetTransformPrologue, kEntryReads[kTargetTransformEntry]);
  ExpectPinIsTheEntryRead(obs::kDeferredQueueAddVa, obs::kDeferredQueueAddPrologue, kEntryReads[kDeferredQueueAddEntry]);
  ExpectPinIsTheEntryRead(obs::kBulletDamageVa, obs::kBulletDamagePrologue, kEntryReads[kBulletDamageEntry]);
}

TEST(DroneObserverRules, EnableDataOffsetsAreTheOffsetsEnterReads) {
  const std::array<std::size_t, obs::kEnableDataWords> offsets = {
      obs::EnableDataOffset(obs::kActorWord), obs::EnableDataOffset(obs::kScopeWord), obs::EnableDataOffset(obs::kSystemWord),
      obs::EnableDataOffset(obs::kComponentWord), obs::EnableDataOffset(obs::kEnableWord)};
  EXPECT_EQ(offsets, kEnterDataOffsetsRead);
}
