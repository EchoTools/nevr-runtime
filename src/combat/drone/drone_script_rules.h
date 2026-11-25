// drone_script_rules.h: the drone's death explosion, as the stock drone script's dispatcher row and the detonator's node
// functions it calls (#2242; EchoCombat's fix_drone_fx.py as a hook, read as text at 82ad7ba; the stock bytes are in revault,
// project echovr). The PC binding is src/runtime/combat/bindings/drone_script.cpp. The live module it replaces,
// src/runtime/combat/drone_script.cpp with drone_script.h, stays until the cutover removes it.
//
// Pure C++, header only: the standard library and drone_script_pins.h. Nothing here logs, reads a clock or calls a game
// function; the binding does those. The stock values are the live module's (src/runtime/combat/drone_script.h), cited by line.
//
// DroneFix (dronefix.cpp) reads the death token this module writes (kTokenRva); the token's fields are at the offsets below.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

#include "combat/drone/drone_script_pins.h"

namespace nevr_drone_script {

// The stock script and its dispatcher (drone_script.h lines 27 to 32).
inline constexpr std::uint64_t kScript = 0x221a0a3a2e56d247ULL;
inline constexpr std::uint64_t kDetonatorScript = 0x190ed14fe3da5ed1ULL;
inline constexpr std::uint32_t kDispatchRva = 0x5D74;
inline constexpr std::uint8_t kDispatchBytes[] = {0x48, 0x8b, 0x41, 0x10, 0xba, 0x48, 0x46, 0x5c, 0xca};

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

// DroneFix's death token, exe RVA and the fields this module writes (drone_script.h lines 35 to 39).
inline constexpr std::uint32_t kTokenRva = 0x2104D60;
inline constexpr std::uint32_t kTokenNodesRun = 0x18;   // dword: nodes the dispatcher ran
inline constexpr std::uint32_t kTokenLastCtx = 0x20;    // qword: the context of the last node run
inline constexpr std::uint32_t kTokenSpawnStub = 0x28;  // qword: the spawn stub
inline constexpr std::uint32_t kTokenSoundStub = 0x30;  // qword: the sound stub

// The detonator's node functions, RVAs from its base (drone_script.h lines 42 to 45).
inline constexpr std::uint32_t kSpawnCtorRva = 0x2710;
inline constexpr std::uint32_t kSpawnExecRva = 0x2830;
inline constexpr std::uint32_t kSoundCtorRva = 0x3900;
inline constexpr std::uint32_t kSoundExecRva = 0x39B0;

// A node's context: the state the spawn stub clears, and the byte that disables it (drone_script.h lines 48 and 49).
inline constexpr std::uint32_t kCtxState = 0x18;     // qword
inline constexpr std::uint32_t kCtxDisabled = 0xDB;  // byte: nonzero, the stubs do nothing

// SPAWNPARTICLEEFFECTNODE: the fields the spawn stub writes after its constructor (drone_script.h lines 52 to 67).
inline constexpr std::size_t kNodeBufferBytes = 0x100;   // the constructor writes through +0xB8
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

// PLAYSOUNDNODE: its actor and event (drone_script.h lines 70 and 71).
inline constexpr std::uint32_t kSoundActor = 0x18;  // qword
inline constexpr std::uint32_t kSoundEvent = 0x28;  // dword

// The stock drone's config (drone_script.h lines 76 to 81): death_effect_size, death_effect_lifetime, death_effect_time; the
// sound is POINT's; the self symbol is CSymbol64("self").
inline constexpr float kDeathScale = 0.5f;
inline constexpr float kDeathLife = 1.0f;
inline constexpr float kDeathDuration = 2.0f;
inline constexpr std::uint64_t kSelfSymbol = 0xC8C33E48297612B6ULL;
inline constexpr std::uint64_t kDeathAsset = 0xC9EB32D35038EB4CULL;
inline constexpr std::uint32_t kPointSoundEvent = 3404182162U;

// The values the stock spawn stub writes beside the constructor's (drone_script.cpp, BuildSpawnNode).
inline constexpr std::uint16_t kRefPointFlags = 0x0101;  // refpoint and leavebehind, the two bytes at +0x40
inline constexpr float kUnit = 1.0f;                      // emission, alpha, colour: the stock values the veil effect sets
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
