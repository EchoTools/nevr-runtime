// drone_muzzle_targets.h: the PC addresses and bytes of the drone's local muzzle spawn (reconstruction source name
// `fire_bullet_local`, R2 of the EchoCombat port), read from echovr.exe through ReVault (project echovr, binary echovr.exe).
// Nothing is built on an address until it is read: each value says where it was read and its grade.
//   FACT: read directly in the disassembly (the bytes and instructions are quoted below).
//   INFERRED: reasoned from reads (the basis is named).
//   NOT ESTABLISHED: not read; the field holds 0 and nothing may use it until it is read.
// PC VAs are image VAs (base 0x140000000). The bytes were read with revault_read_memory and decoded by hand against
// revault_disassemble, which is the prologue validation a checked patch needs (AGENTS.md Guardrails).
//
// R2 is `fcn.140ce2550`, 1185 bytes (0x140ce2550 to its RET at 0x140ce29f0, 0x4a1 bytes): FireBulletLocal, not FireBullet.
// Its Quest twin is CR15NetAutoTargetCS::FireBulletLocal at 0x220bff8 (ReVault libr15.so symbol, FACT by name; its bytes
// were not read here).
//
// Prologue of R2 (16 bytes, FACT):
//   44 89 4c 24 20   mov dword ptr [rsp+0x20], r9d        (the fourth argument, saved to its home slot)
//   55               push rbp
//   53               push rbx
//   57               push rdi
//   41 54            push r12
//   41 55            push r13
//   41 56            push r14
//   41 57            push r15
// Arguments read from the body (FACT, the first use of each): rcx = the auto-target component (r14), edx = the handle
// (u16 slot index in the low half), r8 = a pointer to the 12-byte direction vector (r12), r9d = a flag the callers set to 0 (AttackTarget) or 1 (FireBulletNetwork): its meaning is INFERRED (local or from the network), not read.
//
// The call to FireBullet inside R2 (FACT): 0x140ce286a, `e8 b1 f7 ff ff` = call rel32 -0x84f; 0x140ce286f - 0x84f =
// 0x140ce2020, CR15NetBulletCS::FireBullet (its first 16 bytes are in the table; ReVault's note on it says "0x140ce2550 is
// FireBulletLocal, not FireBullet").
//
// The bytes at Cat's P41 site (FACT, unpatched image): 0x140ce27e3, `e8 88 1c 6e ff` = call rel32 -0x91e378, so the call
// goes to 0x1403c4470, which ReVault names `get` ("get transform", 148 bytes). R2 reaches it with rcx = [r14+0x130] (the
// transform component), rdx = rbp+0x40 (the 32-byte result), r8d = [r13+0x7c] (the muzzle's transform index); the result at
// rbp+0x40 is the transform FireBullet then receives (lea rax,[rbp+0x40] stored at [rsp+0x20] before the call at 0x140ce286a).
// The site is inside R2, 0x293 bytes after its entry (0x140ce27e3 - 0x140ce2550).
//
// Callers of R2 (FACT, ReVault call graph, ghidra and rizin edges):
//   0x140caf9b0 (AttackTarget, 1806 bytes) at 0x140cb0089, passing 0 as the fourth argument (the decompile: FUN_140ce2550(p, h, &v, 0)).
//   0x140ce2a00 (FireBulletNetwork, 460 bytes: it logs "CR15NetAutoTarget handle is not valid in FireBulletNetwork") at 0x140ce2ba1,
//   passing 1 (FUN_140ce2550(p, h, &v, 1)).
// Call frequency (INFERRED from the decompilation, not measured at run time): AttackTarget runs once per player slot from
// 0x140d62540's loop (called from 0x140d32680 through a vtable-style reference, an inferred edge). Inside it R2 is called only
// after the attack timer `[slot+0x78] += dt` reaches the fire interval `[slot+0x6c]`, and the timer is reset to 0 at once. So R2
// runs once per fired bullet (a per-spawn event, gated by the weapon's refire interval), inside a per-update scan of every
// player. FireBulletNetwork has no measured caller; its two edges are inferred.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace nevr_drone_muzzle {

enum class Grade : std::uint8_t { kFact, kInferred, kNotEstablished };

inline constexpr std::size_t kPrologueSize = 16;
inline constexpr std::size_t kCallSize = 5;  // e8 + rel32

using Prologue = std::array<std::uint8_t, kPrologueSize>;
using CallBytes = std::array<std::uint8_t, kCallSize>;

// A function: its entry VA, its size in bytes (0 when not read), its first 16 bytes and the grade of all three.
struct Function {
  std::uint64_t va;
  std::size_t size;
  Prologue prologue;
  Grade grade;
};

// A direct call: where it is, its five bytes, the VA it targets (as the bytes decode) and the grade.
struct Call {
  std::uint64_t site;
  CallBytes bytes;
  std::uint64_t target;
  Grade grade;
};

struct Targets {
  Function fireBulletLocal;  // R2, 0x140ce2550: FACT (prologue above)
  Function fireBullet;       // CR15NetBulletCS::FireBullet 0x140ce2020: FACT entry and prologue; size not read (0)
  Call fireBulletCall;       // R2's call to FireBullet at 0x140ce286a: FACT
  Call transformCall;        // the stock call to `get` 0x1403c4470 at 0x140ce27e3: FACT (not rewritten; g_transformGet names its target)
  Function worldTeleport;    // 0x140519e00, the teleport the shot's pose copy is passed to: FACT (prologue read, 16 bytes; size not read)
  Call worldTeleportCall;    // 0x140ce2806 inside FireBulletLocal, the call that takes the shot's pose copy: FACT (its bytes decode to 0x140519e00)
  std::uint64_t attackTarget;           // 0x140caf9b0: FACT (calls R2 at attackTargetCallSite)
  std::uint64_t attackTargetCallSite;   // 0x140cb0089: FACT (call graph; the decompile shows the call with 0 as the fourth argument)
  std::uint64_t fireBulletNetwork;      // 0x140ce2a00: FACT (calls R2 at fireBulletNetworkCallSite with 1)
  std::uint64_t fireBulletNetworkCallSite;  // 0x140ce2ba1: FACT (call graph)
  std::uint64_t questFireBulletLocal;   // libr15.so 0x220bff8: FACT by ReVault's symbol; the bytes and the layout are NOT ESTABLISHED here
};

inline constexpr Targets kPcTargets = {
    {0x140ce2550, 1185, {0x44, 0x89, 0x4c, 0x24, 0x20, 0x55, 0x53, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57}, Grade::kFact},
    {0x140ce2020, 0, {0x48, 0x89, 0x5c, 0x24, 0x10, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57}, Grade::kFact},
    {0x140ce286a, {0xe8, 0xb1, 0xf7, 0xff, 0xff}, 0x140ce2020, Grade::kFact},
    {0x140ce27e3, {0xe8, 0x88, 0x1c, 0x6e, 0xff}, 0x1403c4470, Grade::kFact},
    {0x140519e00, 0, {0x48, 0x8b, 0xc4, 0x48, 0x89, 0x58, 0x08, 0x48, 0x89, 0x70, 0x10, 0x57, 0x48, 0x81, 0xec, 0xa0}, Grade::kFact},
    {0x140ce2806, {0xe8, 0xf5, 0x75, 0x83, 0xff}, 0x140519e00, Grade::kFact},
    0x140caf9b0,
    0x140cb0089,
    0x140ce2a00,
    0x140ce2ba1,
    0x220bff8,
};

}  // namespace nevr_drone_muzzle
