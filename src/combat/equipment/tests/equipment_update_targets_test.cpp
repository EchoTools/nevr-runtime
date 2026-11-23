// equipment_update_targets_test.cpp: the PC pins of the equipment-update listener (src/combat/equipment/equipment_update_targets.h)
// held to the bytes and the call site they were read from. The prologue's instructions are decoded here by hand, one table row per
// instruction, independent of the header's array.
#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>

#include "combat/equipment/equipment_update_targets.h"

namespace ct = nevr_combat_equipment;

// Decision: the listener's VA is 0x140d37300 (ReVault: echovr.exe ReceivePlayerEquipmentUpdate, FUN_140d37300).
TEST(EquipmentUpdateTargets, TheListenerVaIsTheRecordedFunction) {
  EXPECT_EQ(ct::kPcReceiveEquipmentUpdateVa, 0x140d37300ULL);
}

// Decision: the extent is ReVault's size field, 470 bytes (0x140d37300 + 470 = 0x140d374d6).
TEST(EquipmentUpdateTargets, TheExtentIsReVaultsSize) {
  EXPECT_EQ(ct::kPcReceiveEquipmentUpdateSize, 470U);
}

// Decision: the prologue is the 16 bytes of the pin, which is the one definition in peer_message_targets.h.
TEST(EquipmentUpdateTargets, ThePrologueIsTheOneDefinitionInThePeerTargets) {
  const std::uint8_t expected[16] = {0x48, 0x89, 0x5c, 0x24, 0x10, 0x48, 0x89, 0x6c,
                                     0x24, 0x18, 0x56, 0x57, 0x41, 0x56, 0x48, 0x83};
  ASSERT_EQ(ct::kPcReceiveEquipmentUpdatePrologue.size(), 16U);
  for (std::size_t i = 0; i < 16; ++i) {
    SCOPED_TRACE(i);
    EXPECT_EQ(ct::kPcReceiveEquipmentUpdatePrologue[i], expected[i]);
  }
}

// Decision: the instructions the 16 bytes hold, decoded by hand. Each row is one whole instruction (length and its bytes),
// and the trailing 48 83 is the start of SUB RSP,imm8, which a detour copies whole from 0x140d37300.
struct Insn {
  std::size_t length;
  std::uint8_t bytes[5];
  const char* text;
};

TEST(EquipmentUpdateTargets, ThePrologueDecodesToItsInstructions) {
  const Insn rows[] = {
      {5, {0x48, 0x89, 0x5c, 0x24, 0x10}, "MOV qword ptr [RSP+0x10],RBX"},
      {5, {0x48, 0x89, 0x6c, 0x24, 0x18}, "MOV qword ptr [RSP+0x18],RBP"},
      {1, {0x56}, "PUSH RSI"},
      {1, {0x57}, "PUSH RDI"},
      {2, {0x41, 0x56}, "PUSH R14"},
  };
  std::size_t at = 0;
  for (const Insn& row : rows) {
    SCOPED_TRACE(row.text);
    for (std::size_t i = 0; i < row.length; ++i) {
      EXPECT_EQ(ct::kPcReceiveEquipmentUpdatePrologue[at + i], row.bytes[i]);
    }
    at += row.length;
  }
  EXPECT_EQ(at, 14U);
  EXPECT_EQ(ct::kPcReceiveEquipmentUpdatePrologue[14], 0x48);  // SUB RSP,imm8 starts here (48 83 ec 50)
  EXPECT_EQ(ct::kPcReceiveEquipmentUpdatePrologue[15], 0x83);
}

// Decision: the registration is the Listen call at 0x140d1af29 in the twin OnEnabledAfterComponents 0x140d1ae50 (its size
// 356). Its five bytes are read from echovr.exe (revault_read_memory): e8 a2 5f 26 00, a CALL rel32 of 0x265fa2, which lands at
// 0x140d1af2e + 0x265fa2 = 0x140f80ed0, the CBroadcaster::Listen the pin names.
TEST(EquipmentUpdateTargets, TheRegistrationCallSiteIsTheListenCall) {
  constexpr std::uint64_t kCallSite = ct::kPcRegistrationCallSite;
  constexpr std::uint64_t kOnEnabledAfterComponents = 0x140d1ae50ULL;
  constexpr std::uint64_t kOnEnabledSize = 356ULL;
  const std::uint8_t expected[5] = {0xe8, 0xa2, 0x5f, 0x26, 0x00};
  ASSERT_EQ(ct::kPcRegistrationCallBytes.size(), 5U);
  for (std::size_t i = 0; i < 5; ++i) {
    SCOPED_TRACE(i);
    EXPECT_EQ(ct::kPcRegistrationCallBytes[i], expected[i]);
  }
  const std::int64_t rel32 = static_cast<std::int64_t>(expected[1]) | (static_cast<std::int64_t>(expected[2]) << 8) |
                             (static_cast<std::int64_t>(expected[3]) << 16) | (static_cast<std::int64_t>(expected[4]) << 24);
  EXPECT_EQ(rel32, 0x265fa2);
  EXPECT_EQ(static_cast<std::int64_t>(kCallSite) + 5 + rel32, static_cast<std::int64_t>(ct::kPcBroadcasterListen));
  EXPECT_GE(kCallSite, kOnEnabledAfterComponents);
  EXPECT_LT(kCallSite, kOnEnabledAfterComponents + kOnEnabledSize);
}
