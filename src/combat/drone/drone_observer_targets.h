// drone_observer_targets.h: the PC addresses and prologues of the game functions the drone observers hook or call (seam S54).
//
// ADR 0039 owner: src/runtime/combat/bindings/drone_observers.cpp installs a detour on AttackTarget (InstallChase) and on
// CEnableComponentNode::Enter (InstallEnableMirror) after it compares the bytes pinned here. This header installs nothing; the
// decode in drone_observer_rules.h reads the same words the owner's enable hook reads.
//
// What each pin rests on: a ReVault reconstruction (project echovr, binary echovr.exe), named by its node id and graded by the
// submission's confidence (H, M, L), listed in kNodes below. Every prologue was read with revault_read_memory and cut at an
// instruction boundary; drone_observer_targets_test.cpp holds the bytes as read, the byte that starts the next instruction, and the
// node of each pin, so a pin and the disassembly cannot drift apart.
//   AttackTarget, RVA 0xcaf9b0 (VA 0x140caf9b0): node 100895213, grade M. The 15 bytes below are whole instructions; the 16th byte
//     (48) starts LEA RBP,[RAX-0x108]. Call rate NOT MEASURED (ADR 0038): drone_muzzle_targets.h reads its caller as the per-update
//     loop of 0x140d62540, so once per update per slot is INFERRED from that reading, not counted.
//   CEnableComponentNode::Enter, RVA 0x12478d0 (VA 0x1412478d0): node 100895210, grade M. The 14 bytes below are whole instructions.
//     Callers (revault_callers, measured call graph): one edge, FUN_1410acd30 at site 0x1410acd70. Call rate NOT MEASURED. Node
//     100895210 reads it as the script node "EnableComponentNode" (string at 0x141ce47b8): it calls 0x140160070 (data->enable != 0)
//     or Component_Disable 0x1409cb780 (data->enable == 0) once per node run, so per script event is INFERRED, not counted.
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

// ---- The functions the observers hook or call besides the two above (bindings/drone_observers.cpp) ---------------------------------
// Each prologue was read in this change with revault_read_memory (project echovr, binary echovr.exe) and cut at an instruction
// boundary, so the bytes are whole instructions. The install checks each one against the live image before it hooks or calls it.
// The role and the arguments of each are its reconstruction's (node, grade):
//
//   Component_Disable 0x1409cb780 (system, u32 index, u16 flag): node 100895208, grade H. The drone observers' disable hook (the
//     grab rule and the expiry hold). 48 83 ec 78 SUB RSP,0x78; 48 8b c1 MOV RAX,RCX; 66 44 89 44 24 20 MOV word [RSP+0x20],R8W (the
//     flag is 16 bits). The next instruction is a RIP-relative LEA (48 8d 0d), which the hook manager relocates; it is not pinned.
//   0x140469cb0 (system, u16 index, const float* vec3): node 100895260, grade M. 48 89 5c 24 08 / 48 89 74 24 10 / 57 / 48 83 ec 60;
//     then MOV RAX,[RCX+0xc8], MOVZX EDX,DX, MOVZX EDX,word [RAX+RDX*4], IMUL RDX,RDX,0x78, ADD RDX,[RCX+0xf8]: the index's low 16
//     bits through the handle table, records of 0x78 bytes; R8 is kept (MOV RSI,R8). The node reads two record types (the type id
//     at record+0x40): one ends in AddLinearVelocity 0x140657fa0 (a velocity set); the other rotates the vec3 and adds it to the
//     record through 0x140467d60, which the node does not read as a velocity. kSetVelocity names the drone's use (the chase passes
//     its velocity); "velocity" is established for the first type only. KNOWN-WRONG #3002: the name.
//   0x140d5fe40 (system, pose* out, u32 index): node 100895261, grade M. The chase reads its target's pose. 48 89 5c 24 08 /
//     48 89 74 24 10 / 57 / 48 83 ec 40; RDX kept as the out pointer (MOV RBX,RDX) and R8W as the index (MOVZX R9D,R8W). It copies a
//     32-byte pose from the resolved object, or calls get 0x1403c4470 (node 100895257, grade M) when the object does not resolve.
//     The AttackTarget body (src/combat/drone/attack_target.cpp, GetTargetTransform_140d5fe40) calls it the same way.
//   CDeferredMethodQueue add 0x140198c40 (queue, system, method, u32 index, vec3*): node 100895262, grade H. The chase's velocity
//     goes through it, as AttackTarget's own calls do (the body's Fn_140198c40, its first argument [owner+0x80]+0x170). 48 89 5c 24
//     20 / 56 / 41 56 / 41 57 / 48 83 ec 30. With [queue+0x1f8] != 0 it calls method(system, index, &vec3) at once; otherwise it
//     reserves a 0x28-byte command, and a full buffer logs "CDeferredMethodQueue buffer is out of space" and INT3. 302 bytes (RET at
//     0x140198d6d, read; ReVault's size field says 297).
//   Bullet damage 0x140cc02f0 (bullet system, handle) -> float: node 100895245, grade M. The server hit sphere's damage. 48 89 6c 24
//     10 / 48 89 74 24 18 / 57 / 48 81 ec 80 00 00 00. RCX is the bullet component system (it reads [RCX+0xc8], the handle table,
//     and [RCX+0xf8], the records, with the stride 0x298 the hit sphere reads), DX's low 16 bits index it, and XMM0 returns the
//     record's +0xc0 float on three paths: no factor when the bullet's gun ref is invalid; times 1.0 (the constant at 0x1416ccef8)
//     when the gun's quantizer entry at +0x88 is -1; otherwise times the gun's curve (+0xe0) at the distance between the record's
//     position (+0xf8, +0xfc, +0x100) and get's position for the bullet's own transform (+0x30, +0x38). INFERRED: +0xc0 is the
//     bullet's damage. FireBullet (node 100895201) stores its 4th argument there (0x140ce208b); a ReVault comment reads it as the
//     speed.
inline constexpr std::uint64_t kComponentDisableVa = 0x1409cb780;
inline constexpr std::array<std::uint8_t, 13> kComponentDisablePrologue = {0x48, 0x83, 0xec, 0x78, 0x48, 0x8b, 0xc1,
                                                                          0x66, 0x44, 0x89, 0x44, 0x24, 0x20};
inline constexpr std::uint64_t kSetVelocityVa = 0x140469cb0;
inline constexpr std::array<std::uint8_t, 15> kSetVelocityPrologue = {0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x74,
                                                                     0x24, 0x10, 0x57, 0x48, 0x83, 0xec, 0x60};
inline constexpr std::uint64_t kTargetTransformVa = 0x140d5fe40;
inline constexpr std::array<std::uint8_t, 15> kTargetTransformPrologue = {0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x74,
                                                                         0x24, 0x10, 0x57, 0x48, 0x83, 0xec, 0x40};
inline constexpr std::uint64_t kDeferredQueueAddVa = 0x140198c40;
inline constexpr std::array<std::uint8_t, 14> kDeferredQueueAddPrologue = {0x48, 0x89, 0x5c, 0x24, 0x20, 0x56, 0x41,
                                                                          0x56, 0x41, 0x57, 0x48, 0x83, 0xec, 0x30};
inline constexpr std::uint64_t kBulletDamageVa = 0x140cc02f0;
inline constexpr std::array<std::uint8_t, 18> kBulletDamagePrologue = {0x48, 0x89, 0x6c, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24,
                                                                      0x18, 0x57, 0x48, 0x81, 0xec, 0x80, 0x00, 0x00, 0x00};

// The ReVault reconstruction each pin rests on (project echovr, binary echovr.exe): the node id as revault_reconstruction_nodes
// lists it, and its grade, the submission's confidence (H, M or L).
struct RevaultNode {
  std::uint64_t va;
  std::uint64_t id;
  char grade;
};
inline constexpr std::array<RevaultNode, 7> kNodes = {{
    {kAttackTargetVa, 100895213, 'M'},
    {kEnableComponentNodeEnterVa, 100895210, 'M'},
    {kComponentDisableVa, 100895208, 'H'},
    {kSetVelocityVa, 100895260, 'M'},
    {kTargetTransformVa, 100895261, 'M'},
    {kDeferredQueueAddVa, 100895262, 'H'},
    {kBulletDamageVa, 100895245, 'M'},
}};

static_assert(kAttackTargetVa == 0x140caf9b0ULL, "AttackTarget: RVA 0xcaf9b0 under the image base 0x140000000");
static_assert(kEnableComponentNodeEnterVa == 0x1412478d0ULL, "CEnableComponentNode::Enter: RVA 0x12478d0");

}  // namespace nevr_combat_drone_observers
