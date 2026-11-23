// drone_observer_targets.h: the PC addresses and prologues of the two game functions the drone observers read (seam S54).
//
// ADR 0039 owner: src/runtime/combat/dronefix.cpp already installs a detour on BOTH addresses below (InstallChase on AttackTarget,
// InstallEnableMirror on CEnableComponentNode::Enter). This header installs nothing. It pins the same bytes the owner checks, so
// the cutover that moves the owner (seam S60) reads one table, and the decode in drone_observer_rules.h reads the same words.
//
// Grades (FACT = read in this session from echovr.exe with revault_read_memory, project echovr, binary echovr.exe):
//   AttackTarget, RVA 0xcaf9b0 (VA 0x140caf9b0). Prologue FACT (the 15 bytes below, which are whole instructions: the 16th byte
//     starts instruction 48 ..). Call frequency INFERRED: once per frame per drone with a target (dronefix.cpp, the chase comment;
//     drone_muzzle_targets.h). NOT MEASURED: under ADR 0038 it takes no installer here.
//   CEnableComponentNode::Enter, RVA 0x12478d0 (VA 0x1412478d0). Prologue FACT (the 14 bytes below, whole instructions). Callers
//     (revault_callers, measured call graph): one edge, FUN_1410acd30 at site 0x1410acd70. Call rate NOT MEASURED. Its per-event
//     nature (once per enable or disable script node) is INFERRED from docs/quest/combat/dronekill.md, not counted.
//
// Not pinned here: the fx queue (seam P48). It is a data cell of the EchoCombat page, not a function, so it has no entry
// point to hook. The pinned queue offset is nevr_ec::kPageRva + 0xDA0 in src/runtime/combat/wall_script.h (FX_QUEUE_RVA).
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace nevr_combat_drone_observers {

inline constexpr std::uint64_t kImageBase = 0x140000000;

inline constexpr std::uint64_t kAttackTargetRva = 0xcaf9b0;
inline constexpr std::uint64_t kAttackTargetVa = kImageBase + kAttackTargetRva;

inline constexpr std::uint64_t kEnableComponentNodeEnterRva = 0x12478d0;
inline constexpr std::uint64_t kEnableComponentNodeEnterVa = kImageBase + kEnableComponentNodeEnterRva;

// AttackTarget's first 15 bytes, whole instructions:
//   48 8b c4        MOV RAX,RSP
//   55              PUSH RBP
//   53              PUSH RBX
//   56              PUSH RSI
//   57              PUSH RDI
//   41 54           PUSH R12
//   41 55           PUSH R13
//   41 56           PUSH R14
//   41 57           PUSH R15
inline constexpr std::array<std::uint8_t, 15> kAttackTargetPrologue = {
    0x48,  // MOV RAX,RSP
    0x8b,
    0xc4,
    0x55,  // PUSH RBP
    0x53,  // PUSH RBX
    0x56,  // PUSH RSI
    0x57,  // PUSH RDI
    0x41,  // PUSH R12
    0x54,
    0x41,  // PUSH R13
    0x55,
    0x41,  // PUSH R14
    0x56,
    0x41,  // PUSH R15
    0x57,
};

// CEnableComponentNode::Enter's first 14 bytes, whole instructions:
//   40 55           PUSH RBP
//   56              PUSH RSI
//   57              PUSH RDI
//   48 83 ec 30     SUB RSP,0x30
//   48 8b 01        MOV RAX,qword ptr [RCX]
//   48 8b f1        MOV RSI,RCX
inline constexpr std::array<std::uint8_t, 14> kEnableComponentNodeEnterPrologue = {
    0x40,  // PUSH RBP (REX prefix)
    0x55,
    0x56,  // PUSH RSI
    0x57,  // PUSH RDI
    0x48,  // SUB RSP,0x30
    0x83,
    0xec,
    0x30,
    0x48,  // MOV RAX,qword ptr [RCX]
    0x8b,
    0x01,
    0x48,  // MOV RSI,RCX
    0x8b,
    0xf1,
};

static_assert(kAttackTargetVa == 0x140caf9b0ULL, "AttackTarget: RVA 0xcaf9b0 under the image base 0x140000000");
static_assert(kEnableComponentNodeEnterVa == 0x1412478d0ULL, "CEnableComponentNode::Enter: RVA 0x12478d0");

}  // namespace nevr_combat_drone_observers
