// CR15NetFollowPlayerCS::Update
// Status: the PC reconstruction is ReVault node 100895207 (reconstructed, grade H); its listing is read below. Each read is graded in
// src/combat/drone/drone_follow_targets.h; no body is taken from another project, and the body is the instructions below as C++.
// PC echovr.exe (sha256 b6d08277e5846900c81004b64b298df6acba834b69700a640b758bda94a52043, image base 0x140000000) VA
// 0x140d65cb0, 135 bytes (the RET at 0x140d65d36). The address, size, prologue, offsets, callees and callers are recorded in
// src/combat/drone/drone_follow_targets.h (S20, read in ReVault); this body takes every offset from that header, so no
// literal of the layout is written twice.
// Read in ReVault (echovr.exe): the bytes drone_follow_targets.h records, including the fallback callee 0x1404f3950. The listing
// (operands in Intel order), each line the instruction this body implements:
//   0x140d65cb0  48 89 5c 24 10 / 57 / 48 83 ec 20     prologue (save RBX, push RDI, 0x20 of stack)
//   0x140d65cba  48 8b d9                MOV RBX,RCX                     self is kept in RBX
//   0x140d65cbd  48 8b 89 80 00 00 00    MOV RCX,[RCX+0x80]              holder = self+kSelfClockHolder (no null check)
//   0x140d65cc4  48 8b 41 10             MOV RAX,[RCX+0x10]              clock = holder+kHolderClock
//   0x140d65cc8  48 85 c0 / 75 05        TEST RAX,RAX ; JNE 0x140d65cd2  a non-null clock skips the call
//   0x140d65ccd  e8 7e dc 78 ff          CALL 0x1404f3950                clock = GlobalClock() (MOV RAX,[0x1420a00e8] ; RET; node 100895248, H)
//   0x140d65cd2  8b 40 3c                MOV EAX,[RAX+0x3c]              time = the u32 at clock+kClockTime
//   0x140d65cd5  33 ff                   XOR EDI,EDI                     i = 0 (DI, 16 bits)
//   0x140d65cd7  89 83 98 01 00 00       MOV [RBX+0x198],EAX             self+kSelfTimeStamp = time, before the loop
//   0x140d65cdd  66 3b bb f4 00 00 00    CMP DI,[RBX+0xf4] ; JAE exit    unsigned u16 compare with the count
//   0x140d65cf0  48 8b 83 d8 00 00 00    MOV RAX,[RBX+0xd8]              the compact table, read again every turn
//   0x140d65cf7  0f b7 cf / 0f b7 14 48  MOVZX ECX,DI ; MOVZX EDX,word [RAX+RCX*2]   index = compact[i] (u16, stride 2)
//   0x140d65cfe  48 8b 83 c8 00 00 00    MOV RAX,[RBX+0xc8]              the handle map, read again every turn
//   0x140d65d05  66 89 54 24 30          MOV [RSP+0x30],DX               pair low half = index
//   0x140d65d0a  0f b7 4c 90 02          MOVZX ECX,word [RAX+RDX*4+2]    the u16 at +2 of handle entry `index` (stride 4)
//   0x140d65d0f  66 89 4c 24 32          MOV [RSP+0x32],CX               pair high half = that u16
//   0x140d65d14  48 8b cb / 8b 54 24 30  MOV RCX,RBX ; MOV EDX,[RSP+0x30]
//   0x140d65d1b  e8 f0 f1 f7 ff          CALL 0x140ce4f10                Follow(self, pair) (node 100895250, M)
//   0x140d65d20  66 ff c7                INC DI
//   0x140d65d23  66 3b bb f4 00 00 00    CMP DI,[RBX+0xf4] ; JB 0x140d65cf0   the count is read again after every call
//   0x140d65d2c  48 8b 5c 24 38 / 48 83 c4 20 / 5f / c3   epilogue, RET (no return value is set)
// These bytes equal the ones drone_follow_targets.h records from ReVault (kPrologueBytes, kCallSites, kFieldReads,
// kScaleReads): two readers, one listing.
// Grade, per statement:
//   FACT: every offset, width, stride, the order of the reads, the null check and its fallback, the store before the loop,
//         the per-turn re-read of the count, the compact table and the handle map, the pair's two halves, and the two calls'
//         arguments (RCX self and EDX the pair).
//   INFERRED: the two callees' names, Follow and GlobalClock. The Quest twin of Update (libr15.so 0x22496d4, read with
//         revault_disassemble) reads the same offsets (+0x80, +0x10, +0x3c, +0x198, +0xf4, +0xd8, +0xc8, +2), and its two
//         calls go to PLT stubs whose dynamic symbols are NRadEngine::CncaGameSpace::GlobalClock (0x2249704 -> 0xfd4860) and
//         NRadEngine::NRadGame::CR15NetFollowPlayerCS::Follow (0x2249744 -> 0x1033660). The PC bodies were read whole: Follow's
//         210 instructions (ReVault node 100895250, M) use only DX of the pair; GlobalClock's two (node 100895248, H) ignore RCX.
//   NOT ESTABLISHED: what the clock and its +0x3c word are (a time stamp by role only), and the value of the fallback global
//         (it is in .bss).
// Deviation: none in behaviour. The stock builds the pair in two stack halves and loads it as one dword; this body builds the
// same 32-bit value with a shift, whose width is the distance between the two halves (kPairSecondLocal - kPairFirstLocal).

#include "combat/drone/drone_follow_targets.h"

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace NRadEngine::nevr_drone {

inline constexpr std::size_t kFollowBitsPerByte = 8;
// The pair's high half starts where the second stack half does: 2 bytes above the first, so 16 bits.
inline constexpr std::uint32_t kFollowPairSecondShift = static_cast<std::uint32_t>(
    (::nevr_combat_drone::kPairSecondLocal - ::nevr_combat_drone::kPairFirstLocal) * kFollowBitsPerByte);

// The two game calls the body makes. Each is a separate method so a test can answer each with its own fixture.
struct FollowUpdateOps {
    virtual ~FollowUpdateOps() = default;
    // 0x1404f3950, CncaGameSpace::GlobalClock (node 100895248): MOV RAX,[0x1420a00e8] ; RET. Called only when the holder's clock
    // pointer is null.
    virtual void* ClockFallback() = 0;
    // 0x140ce4f10, CR15NetFollowPlayerCS::Follow (node 100895250), called once per turn with RCX = self and EDX = the pair. The
    // update reads no result from it (no instruction after 0x140d65d1b reads RAX).
    virtual void Follow(void* self, std::uint32_t pair) = 0;
};

template <typename T>
T FollowRead(const std::byte* at) {
    T value;
    std::memcpy(&value, at, sizeof value);
    return value;
}

// CR15NetFollowPlayerCS::Update(this): the clock's word is copied to the component, then each follower is stepped in
// compact order. The count and both tables are read again every turn, as the stock does.
void FollowPlayerUpdate(void* self, FollowUpdateOps& ops) {
    namespace targets = ::nevr_combat_drone;
    auto* component = static_cast<std::byte*>(self);
    const auto* holder = FollowRead<const std::byte*>(component + targets::kSelfClockHolder);
    auto* clock = FollowRead<const std::byte*>(holder + targets::kHolderClock);
    if (clock == nullptr) {
        clock = static_cast<const std::byte*>(ops.ClockFallback());
    }
    const auto time = FollowRead<std::uint32_t>(clock + targets::kClockTime);
    std::memcpy(component + targets::kSelfTimeStamp, &time, sizeof time);

    for (std::uint16_t i = 0; i < FollowRead<std::uint16_t>(component + targets::kSelfCount); ++i) {
        const auto* compact = FollowRead<const std::byte*>(component + targets::kSelfCompactToSparse);
        const auto index = FollowRead<std::uint16_t>(compact + std::size_t{i} * targets::kCompactEntrySize);
        const auto* handles = FollowRead<const std::byte*>(component + targets::kSelfHandleMap);
        const auto second = FollowRead<std::uint16_t>(handles + std::size_t{index} * targets::kHandleEntrySize +
                                                      targets::kHandleEntrySecondField);
        const std::uint32_t pair = std::uint32_t{index} | (std::uint32_t{second} << kFollowPairSecondShift);
        ops.Follow(self, pair);
    }
}

}  // namespace NRadEngine::nevr_drone
