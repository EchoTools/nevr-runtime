// Tests for combat/match_control/pause_effects_targets.h: each pinned prologue is the bytes that header's comment decodes (read from echovr.exe
// with the PE section table and objdump), the point after a hook's jump is an instruction boundary, and the addresses other headers of the
// tree record for the same functions are the same numbers.
#include "combat/match_control/pause_effects_targets.h"

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <set>
#include <string>
#include <vector>

#include "combat/drone/drone_kill_targets.h"
#include "runtime/patch/canvas_set_text.h"

namespace pe = nevr_combat::match_control::pause_effects;

namespace {

// The instructions each prologue's 16 bytes hold, whole and in order (the header's comment). The last entry may be cut by the window.
struct Decoded {
  const pe::Target* target;
  std::vector<std::vector<std::uint8_t>> instructions;
};

std::vector<Decoded> Table() {
  return {
      {&pe::kDispatchEvent,
       {{0x48, 0x89, 0x5c, 0x24, 0x10}, {0x48, 0x89, 0x74, 0x24, 0x18}, {0x57}, {0x48, 0x83, 0xec, 0x30}, {0x48}}},
      {&pe::kCaptureReset,
       {{0x48, 0x89, 0x5c, 0x24, 0x18}, {0x89, 0x54, 0x24, 0x10}, {0x57}, {0x48, 0x83, 0xec, 0x40}, {0x48, 0x8b}}},
      {&pe::kDispatchComponent,
       {{0x48, 0x83, 0xec, 0x58}, {0x48, 0x8b, 0x41, 0x58}, {0x48, 0x89, 0x54, 0x24, 0x20}, {0x48, 0x8d, 0x54}}},
      {&pe::kSetText, {{0x40, 0x53}, {0x48, 0x83, 0xec, 0x40}, {0x49, 0x8b, 0xd9}, {0x4d, 0x85, 0xc9}, {0x74, 0x3f}, {0x4d, 0x8b}}},
  };
}

constexpr std::uint8_t kFirstBytePatchedByAJump = pe::kJmpRel32Opcode;

}  // namespace

TEST(PauseEffectsTargets, EachPrologueIsTheInstructionsTheHeaderDecodes) {
  for (const Decoded& decoded : Table()) {
    SCOPED_TRACE(decoded.target->name);
    std::vector<std::uint8_t> joined;
    for (const auto& instruction : decoded.instructions) joined.insert(joined.end(), instruction.begin(), instruction.end());
    ASSERT_EQ(joined.size(), pe::kPrologueBytes);
    for (std::size_t i = 0; i < joined.size(); ++i) EXPECT_EQ(decoded.target->prologue[i], joined[i]) << "byte " << i;
  }
}

TEST(PauseEffectsTargets, AfterJumpIsTheFirstInstructionBoundaryAtOrAfterTheJump) {
  for (const Decoded& decoded : Table()) {
    SCOPED_TRACE(decoded.target->name);
    std::size_t boundary = 0;
    for (const auto& instruction : decoded.instructions) {
      if (boundary >= pe::kJmpRel32Bytes) break;
      boundary += instruction.size();
    }
    EXPECT_EQ(decoded.target->afterJump, boundary);
    EXPECT_GE(decoded.target->afterJump, pe::kJmpRel32Bytes);
    EXPECT_LT(decoded.target->afterJump, pe::kPrologueBytes);
  }
}

TEST(PauseEffectsTargets, NoStockPrologueStartsWithAJumpSoAJumpMeansAHook) {
  for (const pe::Target& target : pe::kTargets) {
    SCOPED_TRACE(target.name);
    EXPECT_NE(target.prologue[0], kFirstBytePatchedByAJump);
  }
}

TEST(PauseEffectsTargets, TheTargetsAreDistinctInsideTheImage) {
  std::set<std::uint64_t> vas;
  std::set<std::string> names;
  for (const pe::Target& target : pe::kTargets) {
    EXPECT_GT(target.va, pe::kImageBase) << target.name;
    EXPECT_TRUE(vas.insert(target.va).second) << target.name;
    EXPECT_TRUE(names.insert(target.name).second) << target.name;
  }
}

TEST(PauseEffectsTargets, TheAddressesAreTheOnesTheTreeRecordsElsewhere) {
  EXPECT_EQ(pe::kSetText.va, nevr_canvas_set_text::kSetTextVA);
  for (std::size_t i = 0; i < pe::kPrologueBytes; ++i) EXPECT_EQ(pe::kSetText.prologue[i], nevr_canvas_set_text::kSetTextPrologue[i]) << i;
  EXPECT_EQ(pe::kDispatchComponent.va, nevr_combat_drone_kill::kDispatchComponentEvent);
}

TEST(PauseEffectsTargets, TheCaptureLayoutIsWhatTheResetFunctionsBytesRead) {
  // 48 8b 81 d0 00 00 00: MOV RAX,[RCX+0xd0]; 48 03 91 00 01 00 00: ADD RDX,[RCX+0x100]; 48 8d 14 92: LEA RDX,[RDX+RDX*4];
  // 48 c1 e2 04: SHL RDX,4; 0f b7 14 90: MOVZX EDX,WORD [RAX+RDX*4].
  constexpr std::uint32_t kSparseDisplacement = 0xd0;
  constexpr std::uint32_t kVolumesDisplacement = 0x100;
  constexpr std::uint32_t kLeaFactor = 5;
  constexpr std::uint32_t kShiftBits = 4;
  constexpr std::uint32_t kScale = 4;
  EXPECT_EQ(pe::kCaptureSparseTable, kSparseDisplacement);
  EXPECT_EQ(pe::kCaptureVolumes, kVolumesDisplacement);
  EXPECT_EQ(pe::kCaptureVolumeBytes, kLeaFactor << kShiftBits);
  EXPECT_EQ(pe::kSparseEntryBytes, kScale);
}
