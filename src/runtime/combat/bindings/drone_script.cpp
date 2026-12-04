// PC binding of the drone's death explosion: the body is src/combat/drone/drone_script_rules.h and its pins (the decisions
// and the stock bytes); this file is the game's side of them. combat.cpp calls Register with the drone's death rule (combat.drone
// on, the follow guard in place); the translocator's binding (bindings/loc_script.cpp) calls DetonatorFor, SpawnEffect and
// PlaySoundEffect for its burst and teleport sound. What it calls is declared in drone_script_surface.h.
//
// The ReVault reconstructions it rests on (project echovr, decompiler claude-sonnet-5-5):
// - node 100895268, grade L: 221a0a3a2e56d247.dll execute_single_node at 0x180005D70, the drone script's node dispatcher.
//   The hooked nine bytes at 0x180005D74 (MOV RAX,[RCX+0x10]; MOV EDX,0xca5c4648) are byte-exact, and RCX there is the
//   node entry the wrapper records.
// - nodes 100895263 (spawn constructor, 0x180002710), 100895265 (spawn Execute, 0x180002830) and 100895266 (sound Execute,
//   0x1800039B0), grade H, and the plate comment at 0x180003900 (sound constructor; ReVault has no function record there),
//   grade H: the 190ed14fe3da5ed1.dll functions SpawnEffect and PlaySoundEffect call, only after DetonatorPinned has
//   compared every byte of all four with combat/drone/drone_script_pins.h.
//
// The hook is one row on the stock script 221a0a3a2e56d247 (the dispatcher, RVA 0x5D74, nine bytes). It goes through the
// script hook table (src/runtime/hook/script_hooks.h): the table compares the row's nine bytes with the loaded script before
// it writes, installs the detour with PatchDetour (the hook manager, ADR 0034) and refuses a second owner per (script, rva)
// (ADR 0039), so this binding calls no hook API itself.
//
// Hot path (ADR 0038, ADR 0051 rule 3): the dispatcher runs once per node the drone script executes. No ADR 0038 measurement
// records this function. Debt under ADR 0038 decision 4 and ADR 0051 rule 5: the wrapper's cost per call is seven register saves,
// one call, one interlocked add and one store, and its call rate is not measured; the row ends with a live run's count.
#include <winsock2.h>
#include <windows.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>

#include "combat/drone/drone_script_rules.h"
#include "core/logging.h"
#include "runtime/combat/bindings/drone_script_surface.h"
#include "runtime/hook/script_hooks.h"

namespace nevr_combat::binding_drone_script {

namespace rules = nevr_drone_script;

namespace {

// The stub's frame. The asm pushes kStubPushes registers after rbp, aligns rsp to kStubStackAlign, reserves kStubShadowBytes
// (the callee's home space), and restores rsp with `lea rsp, [rbp-kStubFrameBytes]`. The numbers written in the asm are these
// constants; the static_asserts after the asm fail if the two drift apart.
constexpr std::size_t kStubPushes = 7;        // rcx, rdx, r8, r9, r10, r11, rax
constexpr std::size_t kStubStackAlign = 16;   // `and rsp, -16`
constexpr std::size_t kStubShadowBytes = 32;  // `sub rsp, 32`
constexpr std::size_t kStubSlotBytes = sizeof(std::uint64_t);
constexpr std::size_t kStubFrameBytes = kStubPushes * kStubSlotBytes;  // `lea rsp, [rbp-56]`

using DetonatorCtor = void (*)(void* node);
using DetonatorExec = std::int64_t (*)(void* node, void* ctx);

// The state of the drone's death, shared by the dispatcher wrapper and the stubs.
std::uint8_t* g_token = nullptr;             // the exe's kTokenRva block, set once at Register
std::atomic<bool> g_warned_unpinned{false};  // the Warning about a detonator that is not the pinned build, once

template <typename T>
void StoreAt(std::uint8_t* at, std::uint32_t off, const T& value) {
    std::memcpy(at + off, &value, sizeof value);
}

// Runs one of the detonator's functions at its RVA from its base (the base is checked by DetonatorPinned first).
template <typename Fn>
Fn DetonatorFn(const std::uint8_t* det, std::uint32_t rva) {
    return reinterpret_cast<Fn>(const_cast<std::uint8_t*>(det) + rva);
}

}  // namespace

// The detonator's base when a particle effect can run for node context `ctx`. Null otherwise; a loaded detonator that is not
// the pinned build is logged once and not called.
const std::uint8_t* DetonatorFor(const void* ctx) {
    if (!rules::ContextEnabled(static_cast<const std::uint8_t*>(ctx))) return nullptr;
    const auto* det = static_cast<const std::uint8_t*>(nevr_script_hooks::LoadedBase(rules::kDetonatorScript));
    if (det == nullptr) return nullptr;
    if (rules::DetonatorPinned(det)) return det;
    bool expected = false;
    if (g_warned_unpinned.compare_exchange_strong(expected, true)) {
        Log(EchoVR::LogLevel::Warning,
            "[NEVR.COMBAT] drone explosion not run: the detonator script (190ed14fe3da5ed1) is loaded but its node "
            "functions are not the bytes this build was written against, so the stubs call none of them");
    }
    return nullptr;
}

// Runs the detonator's spawn node on `ctx`: the stock constructor, the fields the rule writes, the context's state cleared, then
// the stock Execute. Does nothing unless DetonatorFor(ctx) is non-null.
void SpawnEffect(void* ctx, const rules::SpawnSpec& spec) {
    const std::uint8_t* det = DetonatorFor(ctx);
    if (det == nullptr) return;
    alignas(16) std::uint8_t node[rules::kNodeBufferBytes] = {};
    DetonatorFn<DetonatorCtor>(det, rules::kSpawnCtorRva)(node);
    rules::BuildSpawnNode(node, spec);
    // Each effect starts its cloud fresh (the stock spawn stub clears the context's state the same way).
    rules::ClearContextState(static_cast<std::uint8_t*>(ctx));
    DetonatorFn<DetonatorExec>(det, rules::kSpawnExecRva)(node, ctx);
}

// Runs the detonator's sound node on `ctx` with `event`: the stock constructor, the fields the rule writes, the context's state
// cleared, then the stock Execute. Does nothing unless DetonatorFor(ctx) is non-null. One caller so far: the translocator's
// teleport (bindings/loc_script.cpp); the drone's own sound runs through the script's stub and the death token.
void PlaySoundEffect(void* ctx, std::uint32_t event) {
    const std::uint8_t* det = DetonatorFor(ctx);
    if (det == nullptr) return;
    alignas(16) std::uint8_t node[rules::kNodeBufferBytes] = {};
    DetonatorFn<DetonatorCtor>(det, rules::kSoundCtorRva)(node);
    rules::BuildSoundNode(node, event);
    // Each sound starts with the context's state fresh, as SpawnEffect's does: Execute reads the state qword (+0x18) first
    // (`48 83 7a 18 00`, node 100895266), so a sound after a spawn on one context does not inherit the spawn's state.
    rules::ClearContextState(static_cast<std::uint8_t*>(ctx));
    DetonatorFn<DetonatorExec>(det, rules::kSoundExecRva)(node, ctx);
}

// The dispatcher's record for one node run: the context into the token's last-context field, and the node count up by one.
extern "C" void NevrDroneScriptDispatchRecord(void* ctx) {
    rules::StoreLastContext(g_token, ctx);
    InterlockedIncrement(reinterpret_cast<volatile LONG*>(g_token + rules::kTokenNodesRun));
}

// The dispatcher wrapper. The hook overwrites the stock script's bytes at kDispatchRva with a jump here, so this runs with the
// node context in rcx and the stack as the stock dispatcher was entered. It records the context and then jumps to the
// trampoline the hook table made for the displaced instructions (nevr_drone_script_dispatch_original). Every register it
// changes is restored; the stack is the entry stack at the jump. It saves the integer registers it changes and no xmm
// registers: the stock dispatcher is entered from callers that pass only rcx, and NevrDroneScriptDispatchRecord is
// integer-only, so no float argument is live here. If a caller ever passes a float, this stub must save xmm0-xmm5 too.
extern "C" void nevr_drone_script_dispatch_stub();
extern "C" {
void* nevr_drone_script_dispatch_original = nullptr;
}

static_assert(kStubPushes * kStubSlotBytes == kStubFrameBytes, "the frame is the pushes");
static_assert(kStubFrameBytes == 56, "the asm's `lea rsp, [rbp-56]` is kStubFrameBytes");
static_assert(kStubStackAlign == 16 && kStubShadowBytes == 32, "the asm's `and rsp, -16` and `sub rsp, 32`");

asm(
    ".intel_syntax noprefix\n"
    ".text\n"
    ".globl nevr_drone_script_dispatch_stub\n"
    "nevr_drone_script_dispatch_stub:\n"
    "  push rbp\n"
    "  mov rbp, rsp\n"
    "  push rcx\n"
    "  push rdx\n"
    "  push r8\n"
    "  push r9\n"
    "  push r10\n"
    "  push r11\n"
    "  push rax\n"
    "  and rsp, -16\n"
    "  sub rsp, 32\n"
    "  call NevrDroneScriptDispatchRecord\n"
    "  lea rsp, [rbp-56]\n"
    "  pop rax\n"
    "  pop r11\n"
    "  pop r10\n"
    "  pop r9\n"
    "  pop r8\n"
    "  pop rdx\n"
    "  pop rcx\n"
    "  pop rbp\n"
    "  jmp qword ptr [rip + nevr_drone_script_dispatch_original]\n"
    ".att_syntax prefix\n");

// The two stubs the drone observers call through the token (+0x28, +0x30; bindings/drone_observers.cpp SpawnDeathFx). Each does nothing unless its detonator node functions are loaded
// and pinned and the context is enabled.
void __fastcall SpawnDeathEffect(void* ctx) { SpawnEffect(ctx, rules::kDeathSpawn); }

// The drone's death sound keeps its own node sequence rather than PlaySoundEffect: the two differ in the state reset
// (PlaySoundEffect resets the context's state for the translocator's node-class transplant; the death sound never did), and the
// death path's behaviour is the drone unit's, so only that unit changes it.
void __fastcall PlayDeathSound(void* ctx) {
    const std::uint8_t* det = DetonatorFor(ctx);
    if (det == nullptr) return;
    alignas(16) std::uint8_t node[rules::kNodeBufferBytes] = {};
    DetonatorFn<DetonatorCtor>(det, rules::kSoundCtorRva)(node);
    rules::BuildSoundNode(node, rules::kPointSoundEvent);
    DetonatorFn<DetonatorExec>(det, rules::kSoundExecRva)(node, ctx);
}

// The hook table's row: the stock script, the dispatcher's RVA, the nine stock bytes, the wrapper and its trampoline slot.
nevr_script_hooks::Hook DispatchHook() {
    return nevr_script_hooks::Hook{rules::kDispatchRow.script, rules::kDispatchRow.rva, rules::kDispatchRow.bytes,
                                   rules::kDispatchRow.len, reinterpret_cast<void*>(&nevr_drone_script_dispatch_stub),
                                   &nevr_drone_script_dispatch_original, rules::kDispatchRow.name};
}

// Adds the dispatcher row to the script hook table (Register calls it). The table checks the row's bytes before it installs.
void RegisterHooks() {
    static const nevr_script_hooks::Hook kRows[] = {DispatchHook()};
    nevr_script_hooks::Register(kRows, sizeof kRows / sizeof kRows[0]);
}

// Writes the two stub addresses into the exe's death token and adds the row. combat.cpp calls it with the drone's death rule.
void Register() {
    auto* exe = reinterpret_cast<std::uint8_t*>(GetModuleHandleW(nullptr));
    if (exe == nullptr) return;
    g_token = exe + rules::kTokenRva;
    void* spawn = reinterpret_cast<void*>(&SpawnDeathEffect);
    void* sound = reinterpret_cast<void*>(&PlayDeathSound);
    StoreAt(g_token, rules::kTokenSpawnStub, spawn);
    StoreAt(g_token, rules::kTokenSoundStub, sound);
    RegisterHooks();
}

}  // namespace nevr_combat::binding_drone_script
