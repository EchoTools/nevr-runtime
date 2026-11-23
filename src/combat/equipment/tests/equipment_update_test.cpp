// equipment_update_test.cpp: the equipment-update body decode (src/combat/equipment/equipment_update.h) and the handle test.
// The field offsets are the ones the game's ReceivePlayerEquipmentUpdate reads from the message payload (SMsg+0x10), read in
// ReVault's raw decompilation of echovr.exe 0x140d37300 (ghidra 12.1.3); the body is copied into a real buffer and decoded.
// Every case names its decision, so a mutant of that decision fails a named case (mutant-proof).
#include <gtest/gtest.h>

#include <cstdint>
#include <cstring>
#include <optional>
#include <vector>

#include "combat/equipment/equipment_update.h"

namespace ce = nevr_combat_equipment;

// The boundary the game's reads imply (INFERRED: the last read ends at 0x24), held as a literal here so that a mutant of the
// header's constant moves against it and is not moved with it.
constexpr std::size_t kSpecMinBody = 0x24;

namespace {

// A real buffer of the payload's size class, filled with a byte that is none of the test's field values.
std::vector<std::uint8_t> Body(std::size_t size) { return std::vector<std::uint8_t>(size, 0xEE); }

template <typename T>
void Put(std::vector<std::uint8_t>& body, std::size_t offset, T value) {
  std::memcpy(body.data() + offset, &value, sizeof value);
}

// The distinct per-field values of the canonical body.
constexpr std::uint32_t kHandle = 0x00050003;
constexpr std::uint64_t kWeapon = 0x1111222233334444ULL;
constexpr std::uint64_t kAbility = 0x5555666677778888ULL;
constexpr std::uint64_t kGrenade = 0x9999AAAABBBBCCCCULL;
constexpr std::int32_t kOrdnance = -123456;

std::vector<std::uint8_t> Canonical(std::size_t size) {
  auto body = Body(size);
  Put<std::uint32_t>(body, 0x00, kHandle);
  Put<std::uint64_t>(body, 0x08, kWeapon);
  Put<std::uint64_t>(body, 0x10, kAbility);
  Put<std::uint64_t>(body, 0x18, kGrenade);
  Put<std::int32_t>(body, 0x20, kOrdnance);
  return body;
}

}  // namespace

// Decision: the body is refused below kMinBodyBytes, and accepted at exactly it.
TEST(EquipmentUpdateDecode, ShorterThanTheMinimumIsRefusedAtEveryLength) {
  for (std::size_t len = 0; len < kSpecMinBody; ++len) {
    SCOPED_TRACE(len);
    auto body = Canonical(0x100);
    EXPECT_FALSE(ce::DecodeUpdate(body.data(), len).has_value());
  }
}

TEST(EquipmentUpdateDecode, TheMinimumLengthIsAccepted) {
  auto body = Canonical(0x100);  // a real buffer: the minimum length is a decode length, not the buffer size
  const auto update = ce::DecodeUpdate(body.data(), kSpecMinBody);
  ASSERT_TRUE(update.has_value());
  EXPECT_EQ(update->handle, kHandle);
}

// Decision: a longer body is decoded from the same offsets; bytes past the last field are not read into it.
TEST(EquipmentUpdateDecode, ALongerBodyDecodesTheSameFields) {
  for (std::size_t len : {kSpecMinBody + 1, std::size_t{0x40}, std::size_t{0x100}}) {
    SCOPED_TRACE(len);
    auto body = Canonical(0x100);
    const auto update = ce::DecodeUpdate(body.data(), len);
    ASSERT_TRUE(update.has_value());
    EXPECT_EQ(update->handle, kHandle);
    EXPECT_EQ(update->weapon, kWeapon);
    EXPECT_EQ(update->ability, kAbility);
    EXPECT_EQ(update->grenade, kGrenade);
    EXPECT_EQ(update->ordnance, kOrdnance);
  }
}

// Decision: each field is read from its offset and width (the handle is 4 bytes, the weapon, ability and grenade 8, the
// ordnance a signed 4 at +0x20, which ends the minimum body).
TEST(EquipmentUpdateDecode, EachFieldComesFromItsOffset) {
  auto body = Canonical(0x100);
  const auto update = ce::DecodeUpdate(body.data(), 0x100);
  ASSERT_TRUE(update.has_value());
  EXPECT_EQ(update->handle, kHandle);
  EXPECT_EQ(update->weapon, kWeapon);
  EXPECT_EQ(update->ability, kAbility);
  EXPECT_EQ(update->grenade, kGrenade);
  EXPECT_EQ(update->ordnance, kOrdnance);
}

// Decision: a 4-byte handle read as 2 bytes would lose the high half (the generation) and fail here.
TEST(EquipmentUpdateDecode, HandleKeepsBothHalves) {
  auto body = Body(0x100);
  Put<std::uint32_t>(body, 0x00, 0xFFFE8001U);
  const auto update = ce::DecodeUpdate(body.data(), 0x100);
  ASSERT_TRUE(update.has_value());
  EXPECT_EQ(update->handle, 0xFFFE8001U);
}

// Decision: the 64-bit fields keep every bit, checked one bit at a time, each alone and distinct from the others.
TEST(EquipmentUpdateDecode, EveryBitOfEachWideFieldSurvives) {
  for (unsigned bit = 0; bit < 64; ++bit) {
    SCOPED_TRACE(bit);
    const std::uint64_t one = std::uint64_t{1} << bit;
    auto body = Body(0x100);
    Put<std::uint64_t>(body, 0x08, one);
    Put<std::uint64_t>(body, 0x10, ~one);
    Put<std::uint64_t>(body, 0x18, one ^ 0x0F0F0F0F0F0F0F0FULL);
    const auto update = ce::DecodeUpdate(body.data(), 0x100);
    ASSERT_TRUE(update.has_value());
    EXPECT_EQ(update->weapon, one);
    EXPECT_EQ(update->ability, ~one);
    EXPECT_EQ(update->grenade, one ^ 0x0F0F0F0F0F0F0F0FULL);
  }
}

// Decision: the ordnance is a 4-byte signed word; every bit alone, and the sign bit, survive.
TEST(EquipmentUpdateDecode, EveryBitOfTheOrdnanceSurvives) {
  for (unsigned bit = 0; bit < 32; ++bit) {
    SCOPED_TRACE(bit);
    const std::uint32_t one = std::uint32_t{1} << bit;
    auto body = Body(0x100);
    Put<std::uint32_t>(body, 0x20, one);
    const auto update = ce::DecodeUpdate(body.data(), 0x100);
    ASSERT_TRUE(update.has_value());
    EXPECT_EQ(static_cast<std::uint32_t>(update->ordnance), one);
  }
}

// Decision: the handle's index is its low 16 bits, and the index is a slot only below kHandleSlots (16). Every single
// bit of the index is checked: the 16 bits below kHandleSlots name a slot, the bits from 16 up do not.
TEST(EquipmentUpdateHandle, IndexIsTheLowSixteenBits) {
  for (unsigned bit = 0; bit < 16; ++bit) {
    SCOPED_TRACE(bit);
    EXPECT_EQ(ce::HandleIndex(std::uint32_t{1} << bit), std::uint32_t{1} << bit);
  }
  EXPECT_EQ(ce::HandleIndex(0xFFFF0000U), 0U);
  EXPECT_EQ(ce::HandleIndex(0xABCD1234U), 0x1234U);
}

// Decision: the generation is the high 16 bits; every bit of it is read.
TEST(EquipmentUpdateHandle, GenerationIsTheHighSixteenBits) {
  for (unsigned bit = 0; bit < 16; ++bit) {
    SCOPED_TRACE(bit);
    EXPECT_EQ(ce::HandleGeneration(std::uint32_t{1} << (bit + 16)), std::uint16_t{1} << bit);
  }
  EXPECT_EQ(ce::HandleGeneration(0x0000FFFFU), 0U);
}

// Decision: a handle resolves when its index is below 16, its generation is not the no-slot word, the table's generation
// equals it, and the table's index is not the no-slot word. Each row is a separate case with its own tables.
TEST(EquipmentUpdateHandle, EverySlotBelowTheBoundResolves) {
  for (std::uint32_t slot = 0; slot < ce::kHandleSlots; ++slot) {
    SCOPED_TRACE(slot);
    const std::uint16_t gen = 0x0007;
    const std::uint32_t handle = (std::uint32_t{gen} << 16) | slot;
    EXPECT_TRUE(ce::HandleIsLive(handle, gen, 0x0003));
  }
}

TEST(EquipmentUpdateHandle, TheFirstIndexAtTheBoundIsRefused) {
  // Index 16 is the first index past the slots: refused, not clamped to slot 15.
  const std::uint16_t gen = 0x0007;
  EXPECT_FALSE(ce::HandleIsLive((std::uint32_t{gen} << 16) | 16U, gen, 0x0003));
  EXPECT_FALSE(ce::HandleIsLive((std::uint32_t{gen} << 16) | 17U, gen, 0x0003));
}

TEST(EquipmentUpdateHandle, EverySingleBitIndexAboveTheBoundIsRefused) {
  for (unsigned bit = 4; bit < 16; ++bit) {
    SCOPED_TRACE(bit);
    const std::uint16_t gen = 0x0007;
    const std::uint32_t index = std::uint32_t{1} << bit;
    // Tables at index 0 hold a matching entry, so a mask that drops the bit would resolve here and fail.
    EXPECT_FALSE(ce::HandleIsLive((std::uint32_t{gen} << 16) | index, gen, 0x0003));
  }
}

TEST(EquipmentUpdateHandle, TheNoSlotGenerationIsRefused) {
  // Generation 0xFFFF is the game's "no slot": refused even when the table also holds 0xFFFF.
  EXPECT_FALSE(ce::HandleIsLive(0xFFFF0003U, 0xFFFF, 0x0003));
}

TEST(EquipmentUpdateHandle, EveryBitOfAGenerationMismatchIsRefused) {
  for (unsigned bit = 0; bit < 16; ++bit) {
    SCOPED_TRACE(bit);
    const std::uint16_t gen = 0x0007;
    const std::uint16_t table = static_cast<std::uint16_t>(gen ^ (std::uint16_t{1} << bit));
    EXPECT_FALSE(ce::HandleIsLive((std::uint32_t{gen} << 16) | 0x0003U, table, 0x0003));
  }
}

TEST(EquipmentUpdateHandle, TheNoSlotTableIndexIsRefused) {
  EXPECT_FALSE(ce::HandleIsLive(0x00070003U, 0x0007, 0xFFFF));
  // The index word that is not the no-slot word still resolves: the refusal is for 0xFFFF alone.
  EXPECT_TRUE(ce::HandleIsLive(0x00070003U, 0x0007, 0xFFFE));
}
