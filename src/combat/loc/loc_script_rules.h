#pragma once

// The translocator's rules (#2242 H-LOC), pure: what the stun burst is, what a LOC token decides, and when a teleport node starts
// its effect. Moved from runtime/combat/loc_script.h: the constants are copied from there unchanged, and that file names their
// sources (the stock bytes, the RVAs, the EC page). The game-facing edge is runtime/combat/bindings/loc_script.cpp. No OS header
// and no hook here: each rule takes its inputs as values, so a test runs it on numbers.

#include <cstddef>
#include <cstdint>

#include "runtime/patch/ec_rules.h"

namespace nevr_combat::loc_script_rules {

inline constexpr std::uint64_t kScript = 0x9398a165c004a9c0ULL;  // the translocator script, 9398a165c004a9c0.dll
inline constexpr std::uint32_t kTeleportRva = 0x7040;            // FUN_180007040 (..0x7160)
inline constexpr std::uint32_t kDispatchRva = 0x5910;            // execute_single_node

// The stock bytes the hooks are written against: `mov r11,rsp; mov [r11+8],rbx; push rdi`, and `mov rax,[rcx+10h]; mov edx,0e039ee35h`.
inline constexpr std::uint8_t kTeleportBytes[] = {0x4c, 0x8b, 0xdc, 0x49, 0x89, 0x5b, 0x08, 0x57};
inline constexpr std::uint8_t kDispatchBytes[] = {0x48, 0x8b, 0x41, 0x10, 0xba, 0x35, 0xee, 0x39, 0xe0};

// The teleport node's state (qword: 0 on its first run) and the byte that disables it. The values are the drone script's node
// context offsets (runtime/combat/drone_script.h kCtxState and kCtxDisabled), copied here so this header compiles on the host;
// the binding's test checks they are equal.
inline constexpr std::uint32_t kNodeState = 0x18;
inline constexpr std::uint32_t kNodeDisabled = 0xDB;

// The EC page cells (runtime/patch/ec_rules.h): the LOC token block and the LOC use counter, as echovr.exe RVAs.
inline constexpr std::uint32_t kTokenRva = nevr_ec::kPageRva + nevr_ec::kLocTok;    // 0x2104D20
inline constexpr std::uint32_t kCounterRva = nevr_ec::kPageRva + nevr_ec::kLocUse;  // 0x2104D40

// The token block's fields: +00 count (LONG), +08 expiry (interrupt time, 100 ns), +10 shown (LONG, +1 per token taken).
inline constexpr std::uint32_t kTokenCount = 0x00;
inline constexpr std::uint32_t kTokenExpiry = 0x08;
inline constexpr std::uint32_t kTokenShown = 0x10;

// The stun field's burst: pfx_wpn_combat_stun_field_pulse, with fix_loc_fx.py's defaults for the config keys. The fields are the
// spawn node's (drone_script.h SpawnSpec: asset, particle life, size, seconds before the kill); the binding converts them to it.
struct SpawnValues {
    std::uint64_t asset;
    float life;
    float scale;
    float duration;
};
inline constexpr std::uint64_t kLocFxAsset = 0x4CE12AE42C1B6269ULL;
inline constexpr float kLocFxScale = 2.0f;
inline constexpr float kLocFxLife = 2.5f;
inline constexpr float kLocFxDuration = 2.5f;  // seconds; the effect is killed after it
inline constexpr SpawnValues kLocSpawn{kLocFxAsset, kLocFxLife, kLocFxScale, kLocFxDuration};

/// Whether a LOC token is held: the count is above 0 and `now` (interrupt time) is before the expiry.
inline bool TokenHeld(std::int32_t count, std::uint64_t expiry, std::uint64_t now) { return count > 0 && now < expiry; }

/// Whether a teleport node starts its effect: it is enabled and on its first run (state 0).
inline bool TeleportEffectDue(bool enabled, std::uint64_t state) { return enabled && state == 0; }

/// Whether a dispatched node runs the effect: a token is held and the detonator is present. A refused effect takes no token.
inline bool DispatchEffectDue(bool token_held, bool detonator_present) { return token_held && detonator_present; }

}  // namespace nevr_combat::loc_script_rules
