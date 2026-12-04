#pragma once
// The drone's death explosion: the queue's outcome when a death or an expiry asks for an explosion, the released-context check
// and the replay's order. Pure: the PC edge, runtime/combat/bindings/drone_observers.cpp, reads the game (the token cells, the
// node context's data block, the spawn stub slots) and hands each result in as a value.
//
// What the game says, from the disassembly (ReVault project echovr):
//   - echovr.exe 0x140de5210 is SpawnParticleEffectNode's update: it is registered at 0x140f4f385 (LEA RDX,[0x140de5210]) under
//     the symbol at 0x141cc63d0, the eight bytes before the string "OlPrEfIxSpawnParticleEffectNode". Reconstruction: node
//     100895253, grade H (claude-sonnet-5-5). It loads the context's data block from ctx+0xB0 at 0x140de5227, before it tests
//     the state word at ctx+0x18, and in state 0 its first write goes through that block (0x140de52d3, MOV qword [RBX],-1).
//     A context whose block reads 0 therefore faults on that write. The replay clears the state word to 0, so if its stub reaches
//     this node it takes that path (an inference: see the detonator's unresolved slot below).
//   - The detonator script's spawn node (190ed14fe3da5ed1.dll 0x180002830, drone_script_rules.h kSpawnExecRva) reads the same
//     block, MOV RCX,[RBX+0xB0] at 0x18000286a with RBX the context, in state above 0; in state 0 it calls a binding slot the
//     game fills at run time (0x1800158f8, not mapped in the file), which is not resolved here.
// The queue itself (nevr_dronekill::FxQueue in runtime/patch/dronekill_rules.h) is runtime memory, not a game structure: a queued
// explosion is never written to the game's EC page queue (runtime/combat/wall_script.h kFxQueueRva). The released-block test is
// nevr_dronekill::CtxDataBlockUsable in that same header; this header calls it and copies none of it.
#include <stddef.h>
#include <stdint.h>

#include "runtime/patch/dronekill_rules.h"

namespace nevr_drone_death_fx {

// SpawnParticleEffectNode's update and the two instructions the released-context check rests on (ReVault node 100895253).
inline constexpr uint64_t kSpawnNodeUpdateVa = 0x140de5210;
inline constexpr uint64_t kBlockLoadVa = 0x140de5227;
inline constexpr uint8_t kBlockLoadBytes[] = {0x48, 0x8b, 0x99, 0xb0, 0x00, 0x00, 0x00};  // MOV RBX, qword ptr [RCX + 0xb0]
inline constexpr uint64_t kFirstBlockWriteVa = 0x140de52d3;
inline constexpr uint8_t kFirstBlockWriteBytes[] = {0x48, 0xc7, 0x03, 0xff, 0xff, 0xff, 0xff};  // MOV qword ptr [RBX], -1

// The x86-64 fields of the block load: REX.W, opcode 8B (MOV r64, r/m64), ModRM, then a 32-bit little-endian displacement.
inline constexpr size_t kRexIndex = 0;
inline constexpr size_t kOpcodeIndex = 1;
inline constexpr size_t kModRmIndex = 2;
inline constexpr size_t kDispIndex = 3;
inline constexpr size_t kDispBytes = 4;
inline constexpr unsigned kBitsPerByte = 8;
inline constexpr unsigned kModShift = 6;
inline constexpr unsigned kRegShift = 3;
inline constexpr uint8_t kRegMask = 0x7;

// The displacement of a ModRM-addressed instruction's disp32, read from its bytes.
constexpr uint32_t Disp32Of(const uint8_t* insn) {
  uint32_t v = 0;
  for (size_t i = 0; i < kDispBytes; ++i) v |= static_cast<uint32_t>(insn[kDispIndex + i]) << (kBitsPerByte * i);
  return v;
}
constexpr unsigned ModOf(uint8_t modrm) { return modrm >> kModShift; }
constexpr unsigned RegOf(uint8_t modrm) { return (modrm >> kRegShift) & kRegMask; }
constexpr unsigned RmOf(uint8_t modrm) { return modrm & kRegMask; }

// QueueDeathFx: the queue took the explosion, or it refused (every slot is taken) and the explosion's sound components are switched
// off at once, since no explosion will run to switch them off.
enum class QueueOutcome { kQueued, kSoundsOffNow };
inline QueueOutcome QueueOutcomeOf(bool queued) {
  return queued ? QueueOutcome::kQueued : QueueOutcome::kSoundsOffNow;
}

// CtxUsable: no context is never usable. A context whose data block (at nevr_dronekill::kCtxDataBlockOffset, the displacement of
// kBlockLoadBytes) reads 0 was released first. The edge reads the block under its try block and passes 0 when the read faults: a
// context that is not mapped reads as released.
inline bool CtxUsableOf(bool haveCtx, uint64_t dataBlock) {
  return haveCtx && nevr_dronekill::CtxDataBlockUsable(dataBlock);
}

// SpawnDeathFx's order: the spawn stub slot is looked at before the context, so a drone script that never installed the stub is
// reported as such even when its context is gone too. Only a usable context with a stub is replayed.
enum class ReplayAction { kSkipNoSpawnStub, kSkipReleasedContext, kReplay };
inline ReplayAction ReplayOf(bool hasSpawnStub, bool ctxUsable) {
  if (!hasSpawnStub) return ReplayAction::kSkipNoSpawnStub;
  if (!ctxUsable) return ReplayAction::kSkipReleasedContext;
  return ReplayAction::kReplay;
}

}  // namespace nevr_drone_death_fx
