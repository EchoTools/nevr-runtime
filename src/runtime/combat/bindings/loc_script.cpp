// PC binding of the translocator's effect (#2242 H-LOC): the game-facing half of the move. The rules are in
// src/combat/loc/loc_script_rules.h (pure, tested there); this file holds the two detours, the token and counter pointers and the
// two rows of the stock script. It installs nothing and nothing calls it: runtime/combat/loc_script.cpp still registers the same rows
// under combat.cpp's veil gate. The cutover that installs this binding removes that file. The departure, two implementations of
// one decision (ADR 0051 rule 4, ADR 0039 decision 1), is written debt under ADR 0051 rule 5. The old file stays live until that
// cutover, so this piece stays inert and reviewable. Owner: the nevr-runtime-one seat. The binding's test checks these rows
// against that file byte for byte.

#include <winsock2.h>
#include <windows.h>

#include <array>
#include <cstdint>
#include <cstring>

#include "combat/loc/loc_script_rules.h"
#include "runtime/combat/drone_script.h"
#include "runtime/hook/script_hook_calls.h"
#include "runtime/hook/script_hooks.h"

namespace nevr_combat::loc_script_binding {
namespace rules = nevr_combat::loc_script_rules;

namespace {

using TeleportFn = std::uint64_t (*)(void* ctx, void* a2, void* a3, void* a4);
using DispatchFn = std::int64_t (*)(void* node);

TeleportFn g_teleport = nullptr;
DispatchFn g_dispatch = nullptr;
std::uint8_t* g_token = nullptr;             // the exe's LOC token block, set by BindCells
volatile std::int32_t* g_counter = nullptr;  // the exe's LOC use counter, set by BindCells

// Interrupt time in 100 ns units: the clock the token's expiry is written in. Read from the shared user page, as the old file does.
constexpr std::uintptr_t kInterruptTimeAddress = 0x7ffe0008;
std::uint64_t InterruptNow() { return *reinterpret_cast<const volatile ULONGLONG*>(kInterruptTimeAddress); }

// The teleport node's state field: a qword, read and written as bytes.
std::uint64_t NodeState(const std::uint8_t* node) {
    std::uint64_t state = 0;
    std::memcpy(&state, node + rules::kNodeState, sizeof state);
    return state;
}

void SetNodeState(std::uint8_t* node, std::uint64_t state) { std::memcpy(node + rules::kNodeState, &state, sizeof state); }

void BumpCounter() { InterlockedIncrement(reinterpret_cast<volatile LONG*>(g_counter)); }

// Takes one LOC token from `token` when one is held at `now`: a compare-and-swap, so two threads cannot take the same token.
bool TakeToken(std::uint8_t* token, std::uint64_t now) {
    if (token == nullptr) return false;
    auto* count = reinterpret_cast<volatile LONG*>(token + rules::kTokenCount);
    const auto* expiry = reinterpret_cast<const volatile ULONGLONG*>(token + rules::kTokenExpiry);
    for (;;) {
        const LONG seen = *count;
        if (!rules::TokenHeld(seen, *expiry, now)) return false;
        if (InterlockedCompareExchange(count, seen - 1, seen) == seen) {
            InterlockedIncrement(reinterpret_cast<volatile LONG*>(token + rules::kTokenShown));
            return true;
        }
    }
}

// Whether the dispatched node runs the effect: a token is held, the detonator is present, and the token is taken. The detonator
// is looked up only while a token is held (ADR 0038): with none held, this is one read and one compare.
bool ClaimEffect(const std::uint8_t* node, std::uint8_t* token, std::uint64_t now) {
    if (token == nullptr) return false;
    const bool held = rules::TokenHeld(*reinterpret_cast<const volatile LONG*>(token + rules::kTokenCount),
                                       *reinterpret_cast<const volatile ULONGLONG*>(token + rules::kTokenExpiry), now);
    if (!rules::DispatchEffectDue(held, held && drone_script::DetonatorFor(node) != nullptr)) return false;
    return TakeToken(token, now);
}

// The stun burst's spawn node, from the rules' values.
drone_script::SpawnSpec LocSpawnSpec() {
    return drone_script::SpawnSpec{rules::kLocSpawn.asset, rules::kLocSpawn.life, rules::kLocSpawn.scale, rules::kLocSpawn.duration};
}

// The teleport node runs its effect on its first run, then the original teleport runs with the arguments it was given.
std::uint64_t TeleportHook(void* ctx, void* a2, void* a3, void* a4) {
    NEVR_SCRIPT_HOOK_CALL("LOC teleport");
    const auto* at = static_cast<const std::uint8_t*>(ctx);
    if (rules::TeleportEffectDue(drone_script::ContextEnabled(at), NodeState(at))) {
        BumpCounter();
        drone_script::SpawnEffect(ctx, LocSpawnSpec());
    }
    return g_teleport(ctx, a2, a3, a4);
}

// Every node the translocator script runs passes here. A held token makes the node's puck show the burst; the node keeps its own
// state, which the spawn clears.
std::int64_t DispatchHook(void* node) {
    NEVR_SCRIPT_HOOK_CALL("LOC dispatch");
    auto* at = static_cast<std::uint8_t*>(node);
    if (ClaimEffect(at, g_token, InterruptNow())) {
        const std::uint64_t state = NodeState(at);
        drone_script::SpawnEffect(node, LocSpawnSpec());
        SetNodeState(at, state);
    }
    return g_dispatch(node);
}

}  // namespace

// The two rows of the stock script, as the script hook table takes them: the script, the RVA, the bytes the hook is written against
// (the table refuses a script whose bytes differ), the detour, the slot the original is stored in, and the name.
inline std::array<nevr_script_hooks::Hook, 2> Rows() {
    return {{
        {rules::kScript, rules::kTeleportRva, rules::kTeleportBytes, sizeof rules::kTeleportBytes,
         reinterpret_cast<void*>(&TeleportHook), reinterpret_cast<void**>(&g_teleport),
         "LOC translocator: the teleport's burst and counter"},
        {rules::kScript, rules::kDispatchRva, rules::kDispatchBytes, sizeof rules::kDispatchBytes,
         reinterpret_cast<void*>(&DispatchHook), reinterpret_cast<void**>(&g_dispatch),
         "LOC translocator: the held token's burst on this puck"},
    }};
}

// Points the binding at the exe's token block and counter. Nothing calls it yet (the cutover does).
inline void BindCells(std::uint8_t* exe) {
    g_token = exe + rules::kTokenRva;
    g_counter = reinterpret_cast<volatile std::int32_t*>(exe + rules::kCounterRva);
}

}  // namespace nevr_combat::loc_script_binding
