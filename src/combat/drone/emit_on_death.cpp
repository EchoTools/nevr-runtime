// CR15NetDamageableCS::EmitOnDeath
// Status: written from the PC body, not checker-proven. The behaviour is the same on both builds (nevr-giveyouup's
// finding: ProcessDamageServer's ACCEPT covers EmitOnDeath's inlined copies; Quest inlines them at 63 and 3 sites,
// as that finding states them; the mapping of the two counts to the two functions is not re-measured here).
// PC echovr.exe VA 0x140ccf3a0, 130 bytes (the RET at 0x140ccf421). The address, size and prologue are recorded in
// src/combat/drone/drone_kill_targets.h (kDeathNotify), and its callers are the three sites named there.
// Quest: no standalone Quest function is recorded here (NOT ESTABLISHED: the Quest twin was not read for this seam).
// ReVault: project echovr, binary echovr.exe. Read by disassembly (revault_disassemble, revault_function); the raw
// decompilation (one row) is a cross-check only. No ReVault node is recorded for it: this body is written from the disassembly.
// Grade, per statement below:
//   FACT: the instructions, the two calls to the virtual at vtable+0x1d8 and their argument order, the offset 0x80 of the
//         game space, the value at record+0x8 and key at record+0 (the second record), the dispatch's five arguments and
//         the flags value 1, and the event bytes at 0x141ca62a8 (3e 37 73 d3 ee be c9 a4).
//   INFERRED: the event's name, delegate_OnDeath (the repo's symbol corpus, src/runtime/log/symcache_data.cpp; not read
//         from the binary).
//   NOT ESTABLISHED: the name of the virtual at vtable+0x1d8. The seam brief calls the calls ComponentID(handle); the
//         disassembly does not show that name, and the body does not depend on it. DispatchComponentEvent's return value
//         is not read by the stock body, so none is modelled.
// The out buffers are 16 bytes each (ReVault raw decompilation: undefined1 local_28[16] and local_18[16]).

#include <cstddef>
#include <cstdint>

namespace NRadEngine::nevr_drone {

// Offsets and slots. Each names the instruction that reads it.
inline constexpr std::size_t kGameSpaceOffset = 0x80;     // MOV RBP,qword ptr [RCX+0x80] at 0x140ccf3b9
inline constexpr std::size_t kActorRecordSlot = 0x1d8;    // CALL qword ptr [RAX+0x1d8] at 0x140ccf3cb and 0x140ccf3e3
inline constexpr std::size_t kRecordValueOffset = 0x8;    // MOV RBX,qword ptr [RAX+0x8] at 0x140ccf3dc (the first record)
inline constexpr std::size_t kOutBytes = 0x10;            // the out buffer each call writes into (16 bytes)

// The OnDeath event symbol: LEA RDX,[0x141ca62af]; AND RDX,-8; MOV RDX,[RDX] reads the 8 bytes at 0x141ca62a8.
inline constexpr std::uint64_t kDeathEvent = 0xa4c9beeed373373e;
// The fifth argument of DispatchComponentEvent: MOV dword ptr [RSP+0x20],1 at 0x140ccf3f0.
inline constexpr std::uint32_t kDeathFlags = 1;

// The game call the body makes: DispatchComponentEvent at 0x140510060, called from 0x140ccf408 with
// (gameSpace, event, key, value, flags). Its result is not read.
struct EmitOnDeathOps {
    virtual ~EmitOnDeathOps() = default;
    virtual void DispatchComponentEvent(void* game_space, std::uint64_t event, std::uint64_t key,
                                        std::uint64_t value, std::uint32_t flags) = 0;
};

// The virtual at vtable+0x1d8 of the damageable: (this, out, slot). It returns the slot's record in RAX.
using ActorRecordFn = void* (*)(void* self, void* out, std::uint32_t slot);

void* CallActorRecord(void* self, void* out, std::uint32_t slot) {
    void** vtable = *reinterpret_cast<void***>(self);
    const auto fn = reinterpret_cast<ActorRecordFn>(vtable[kActorRecordSlot / sizeof(void*)]);
    return fn(self, out, slot);
}

// CR15NetDamageableCS::EmitOnDeath(this, slot): the game space is read first; the first record's value is read before
// the second call; the second record's key is read after it. Then the event goes out once.
void EmitOnDeath(void* self, std::uint32_t slot, EmitOnDeathOps& ops) {
    auto* object = static_cast<std::byte*>(self);
    void* game_space = *reinterpret_cast<void**>(object + kGameSpaceOffset);

    alignas(8) std::byte first_out[kOutBytes];
    auto* first_record = static_cast<std::byte*>(CallActorRecord(self, first_out, slot));
    const auto value = *reinterpret_cast<std::uint64_t*>(first_record + kRecordValueOffset);

    alignas(8) std::byte second_out[kOutBytes];
    auto* second_record = static_cast<std::byte*>(CallActorRecord(self, second_out, slot));
    const auto key = *reinterpret_cast<std::uint64_t*>(second_record);

    ops.DispatchComponentEvent(game_space, kDeathEvent, key, value, kDeathFlags);
}

}  // namespace NRadEngine::nevr_drone
