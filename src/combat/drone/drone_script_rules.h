// drone_script_rules.h: the drone's death explosion, as the stock drone script's dispatcher row and the detonator's node
// functions it calls (#2242). The PC binding is src/runtime/combat/bindings/drone_script.cpp, and what other code calls of
// it is src/runtime/combat/bindings/drone_script_surface.h.
//
// The ReVault reconstructions this rests on (project echovr, decompiler claude-sonnet-5-5):
// - node 100895268, grade L: the drone script's node dispatcher, 221a0a3a2e56d247.dll execute_single_node at 0x180005D70
//   (binary sha256 f606c7356d74a559b539a62815097d1691ba49a6bf0f1d370d11fb79ad88249f). The hook's nine bytes at
//   0x180005D74 and the dispatch key (RCX = the node entry, +0x10 = its node type) are byte-exact; the grade is L because
//   the handler bodies of the tree are not reconstructed, and the hook needs none of them.
// - nodes 100895263, 100895265 and 100895266, grade H, and the plate comment at 0x180003900, grade H: the detonator's four
//   node functions (drone_script_pins.h says which is which).
// Each constant below names the instruction it was read from; the tests (tests/drone_script_rules_test.cpp) check the
// offsets against the pinned bytes, so a constant that disagrees with the disassembly fails there.
//
// Pure C++, header only: the standard library and drone_script_pins.h. Nothing here logs, reads a clock or calls a game
// function; the binding does those.
//
// The drone observers (src/runtime/combat/bindings/drone_observers.cpp) read the death token this module writes (kTokenRva); the token's fields are at the offsets below.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

#include "combat/drone/drone_script_pins.h"

namespace nevr_drone_script {

// The stock script and its dispatcher: execute_single_node at RVA 0x5D70 (`48 83 ec 28`, SUB RSP,0x28), hooked four bytes in,
// at the node-type load: `48 8b 41 10` MOV RAX,[RCX+0x10] and `ba 48 46 5c ca` MOV EDX,0xca5c4648 (node 100895268).
inline constexpr std::uint64_t kScript = 0x221a0a3a2e56d247ULL;
inline constexpr std::uint64_t kDetonatorScript = 0x190ed14fe3da5ed1ULL;
inline constexpr std::uint32_t kDispatchRva = 0x5D74;
inline constexpr std::uint8_t kDispatchBytes[] = {0x48, 0x8b, 0x41, 0x10, 0xba, 0x48, 0x46, 0x5c, 0xca};
inline constexpr std::uint32_t kDispatchNodeTypeOffset = 0x10;  // the disp8 of `48 8b 41 10`: the entry's node type

// The row the script hook table takes (src/runtime/hook/script_hooks.h, Hook). The binding adds the detour and the trampoline.
struct HookRow {
  std::uint64_t script;
  std::uint32_t rva;
  const std::uint8_t* bytes;
  std::size_t len;
  const char* name;
};

inline constexpr HookRow kDispatchRow{kScript, kDispatchRva, kDispatchBytes, sizeof kDispatchBytes,
                                      "drone script dispatcher: death token context"};

// The death token, exe RVA and the fields this module writes. The token is a cell the runtime chose in echovr.exe's image:
// ReVault records no reference to 0x142104D60 and holds no file bytes there (revault_xrefs: none; revault_read_memory: "not
// within any mapped section"), so it is not a game fact. The drone observers (another unit) read it.
inline constexpr std::uint32_t kTokenRva = 0x2104D60;
inline constexpr std::uint32_t kTokenNodesRun = 0x18;   // dword: nodes the dispatcher ran
inline constexpr std::uint32_t kTokenLastCtx = 0x20;    // qword: the context of the last node run
inline constexpr std::uint32_t kTokenSpawnStub = 0x28;  // qword: the spawn stub
inline constexpr std::uint32_t kTokenSoundStub = 0x30;  // qword: the sound stub

// The detonator's node functions, RVAs from its base (drone_script_pins.h: each VA less the image base 0x180000000).
inline constexpr std::uint32_t kSpawnCtorRva = 0x2710;
inline constexpr std::uint32_t kSpawnExecRva = 0x2830;
inline constexpr std::uint32_t kSoundCtorRva = 0x3900;
inline constexpr std::uint32_t kSoundExecRva = 0x39B0;

// A node's context (the node entry the dispatcher receives in RCX, passed to Execute in RDX).
// kCtxState: both Execute functions open with `48 83 7a 18 00` CMP qword [RDX+0x18],0 (0x18000283a, 0x1800039ba).
// kCtxDisabled is inferred, not read from the detonator: none of the four pinned functions reads +0xDB. Another stock
// script's dispatcher tests the node entry's byte there (`CMP byte ptr [RCX+0xdb],0`, 156208a7bf6bcfec.dll
// execute_single_node, 0x18001e4fc), and echovr.exe writes a byte there (`88 81 db 00 00 00`, 0x1414219b4).
inline constexpr std::uint32_t kCtxState = 0x18;     // qword
inline constexpr std::uint32_t kCtxDisabled = 0xDB;  // byte: nonzero, the stubs do nothing

// SPAWNPARTICLEEFFECTNODE: the fields the spawn stub writes after its constructor. Each offset is one the constructor
// (node 100895263) initialises or Execute (node 100895265) reads into: `4c 8d 47 <off>` / `4c 8d 87 <off32>`.
inline constexpr std::size_t kNodeBufferBytes = 0x100;   // the constructor's last store is the dword at +0xB4
inline constexpr std::uint32_t kSpawnAsset = 0x08;       // qword: the particle effect's id
inline constexpr std::uint32_t kSpawnDurationOn = 0x11;  // byte: enableduration
inline constexpr std::uint32_t kSpawnDuration = 0x14;    // float: the duration, seconds
inline constexpr std::uint32_t kSpawnKillAtEnd = 0x18;   // byte: killatend
inline constexpr std::uint32_t kSpawnActor = 0x20;       // qword: the actor symbol ("self")
inline constexpr std::uint32_t kSpawnEmission = 0x44;    // float
inline constexpr std::uint32_t kSpawnLife = 0x48;        // float
inline constexpr std::uint32_t kSpawnColorR = 0x4C;      // float
inline constexpr std::uint32_t kSpawnColorG = 0x50;      // float
inline constexpr std::uint32_t kSpawnColorB = 0x54;      // float
inline constexpr std::uint32_t kSpawnAlpha = 0x58;       // float
inline constexpr std::uint32_t kSpawnRefPoint = 0x40;    // word: refpoint, leavebehind
inline constexpr std::uint32_t kSpawnParticle[3] = {0x78, 0x7C, 0x80};  // floats: particle scale
inline constexpr std::uint32_t kSpawnScale[3] = {0xA8, 0xAC, 0xB0};     // floats: scale
inline constexpr std::uint32_t kSpawnRing = 0x90;                        // three dwords: the cloud's offset

// PLAYSOUNDNODE: its actor and event. The constructor stores qword -1 at +0x18 (`48 c7 41 18 ff ff ff ff`, 0x180003925)
// and dword 0 at +0x28 (`89 51 28`, 0x180003931). The detonator's inline sound case (0x18000a980, its node at rbp-0x39)
// fills +0x18 with a qword from its caller's object (`48 89 45 df`, 0x18000aa60) and writes its event dword at +0x28
// (`c7 45 ef <event>`, 0x18000aa64). Execute does not read +0x18; +0x28 it does.
inline constexpr std::uint32_t kSoundActor = 0x18;  // qword
inline constexpr std::uint32_t kSoundEvent = 0x28;  // dword

// The drone's death values. kSelfSymbol is CSymbol64("self") (the test hashes it), and the stock scripts load it as
// `MOV RCX,-0x373cc1b7d689ed4a` (for example 18000621255c6ea5.dll 0x18000e85f). kDeathAsset, kPointSoundEvent and the three
// floats are data values: no instruction of any of the 1041 binaries in ReVault carries them, so they are not checked
// against the disassembly.
inline constexpr float kDeathScale = 0.5f;
inline constexpr float kDeathLife = 1.0f;
inline constexpr float kDeathDuration = 2.0f;
inline constexpr std::uint64_t kSelfSymbol = 0xC8C33E48297612B6ULL;
inline constexpr std::uint64_t kDeathAsset = 0xC9EB32D35038EB4CULL;
inline constexpr std::uint32_t kPointSoundEvent = 3404182162U;

// The values the stock spawn stub writes beside the constructor's (BuildSpawnNode below).
inline constexpr std::uint16_t kRefPointFlags = 0x0101;  // refpoint and leavebehind, the two bytes at +0x40
inline constexpr float kUnit = 1.0f;                      // emission, alpha, colour: 1.0f, the constructor's value at each
inline constexpr std::size_t kRingEntries = 3;            // the cloud's offset: three dwords, one point
inline constexpr std::uint32_t kRingStride = 4;           // bytes per dword
inline constexpr std::size_t kQwordBytes = 8;             // a qword field

/// What a spawn node asks the particle effect for: the asset, the particle life (a multiplier), the emitter and particle size,
/// and the seconds before the effect is killed (0: never). The drone's death uses kDeathSpawn; the translocator has its own.
struct SpawnSpec {
  std::uint64_t asset;
  float life;
  float scale;
  float duration;
};

inline constexpr SpawnSpec kDeathSpawn{kDeathAsset, kDeathLife, kDeathScale, kDeathDuration};

/// Writes `value` at `node + off` (the byte copy the stock stubs make).
template <typename T>
inline void StoreField(std::uint8_t* at, std::uint32_t off, const T& value) {
  std::memcpy(at + off, &value, sizeof value);
}

/// Writes the fields the spawn stub sets after the constructor ran on `node` (kNodeBufferBytes).
inline void BuildSpawnNode(std::uint8_t* node, const SpawnSpec& spec) {
  node[kSpawnDurationOn] = spec.duration > 0.0f ? 1 : 0;
  StoreField(node, kSpawnDuration, spec.duration);
  node[kSpawnKillAtEnd] = 1;
  StoreField(node, kSpawnAsset, spec.asset);
  StoreField(node, kSpawnActor, kSelfSymbol);
  StoreField(node, kSpawnRefPoint, kRefPointFlags);
  StoreField(node, kSpawnEmission, kUnit);
  StoreField(node, kSpawnLife, spec.life);
  StoreField(node, kSpawnAlpha, kUnit);
  StoreField(node, kSpawnColorR, kUnit);
  StoreField(node, kSpawnColorG, kUnit);
  StoreField(node, kSpawnColorB, kUnit);
  for (std::uint32_t off : kSpawnParticle) StoreField(node, off, spec.scale);
  for (std::uint32_t off : kSpawnScale) StoreField(node, off, spec.scale);
  for (std::size_t k = 0; k < kRingEntries; ++k) {
    StoreField(node, kSpawnRing + static_cast<std::uint32_t>(k * kRingStride), std::uint32_t{0});
  }
}

/// Writes the fields the sound stub sets after the constructor ran on `node`.
inline void BuildSoundNode(std::uint8_t* node, std::uint32_t event) {
  StoreField(node, kSoundActor, kSelfSymbol);
  StoreField(node, kSoundEvent, event);
}

/// Whether `len` bytes at `at` are exactly `pin` (false when `at` is null).
inline bool PinnedBytesMatch(const void* at, const std::uint8_t* pin, std::size_t len) {
  return at != nullptr && std::memcmp(at, pin, len) == 0;
}

/// Whether the detonator at `base` has its four functions as pinned (false when `base` is null).
inline bool DetonatorPinned(const std::uint8_t* base) {
  if (base == nullptr) return false;
  return PinnedBytesMatch(base + kSpawnCtorRva, pins::kSpawnCtorPin, pins::kSpawnCtorPinLen) &&
         PinnedBytesMatch(base + kSpawnExecRva, pins::kSpawnExecPin, pins::kSpawnExecPinLen) &&
         PinnedBytesMatch(base + kSoundCtorRva, pins::kSoundCtorPin, pins::kSoundCtorPinLen) &&
         PinnedBytesMatch(base + kSoundExecRva, pins::kSoundExecPin, pins::kSoundExecPinLen);
}

/// Whether the stubs run for a context: its disabled byte is 0 (false for a null context).
inline bool ContextEnabled(const std::uint8_t* ctx) {
  return ctx != nullptr && ctx[kCtxDisabled] == 0;
}

/// Records the context of the last node run into the token (kTokenLastCtx). The binding adds the node count itself.
inline void StoreLastContext(std::uint8_t* token, const void* ctx) {
  StoreField(token, kTokenLastCtx, ctx);
}

/// Clears the context's state word before each spawn, as the stock spawn stub does.
inline void ClearContextState(std::uint8_t* ctx) {
  std::memset(ctx + kCtxState, 0, kQwordBytes);
}

}  // namespace nevr_drone_script
