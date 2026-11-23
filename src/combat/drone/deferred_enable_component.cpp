// CComponentSystem::DeferredEnableComponent
// Status: written from the PC body, not checker-proven. The behaviour is the same on both builds (nevr-giveyouup's
// finding: ProcessDamageServer's ACCEPT covers EmitOnDeath's inlined copies; Quest inlines them at 63 and 3 sites,
// as that finding states them; the mapping of the two counts to the two functions is not re-measured here).
// PC echovr.exe VA 0x140160070, 302 bytes (the RET at 0x14016019d). ReVault's stored size, 297, stops before the four
// epilogue pops at 0x140160199..0x14016019c: the bytes win. The address and the prologue are recorded in
// src/combat/drone/drone_kill_targets.h (kDeferredComponentCall), read in an earlier seam.
// Quest: no standalone Quest function is recorded here (NOT ESTABLISHED: the Quest twin was not read for this seam).
// ReVault: project echovr, binary echovr.exe. Read by disassembly (revault_disassemble) and its raw decompilation
// (one row) as a cross-check. No ReVault node is recorded for it: this body is written from the disassembly.
// Grade, per statement below:
//   FACT: every offset and branch below, the record's fields and their widths, the calls and their order, the two error
//         messages (read from the decompilation and matched to the instructions that build them), the trampoline
//         0x14014fcd0 (MOV RAX,[RCX]; JMP qword ptr [RAX+0x200]), and the trampoline's address.
//   FACT (the record's first qword): the thunk at 0x140176a60 is CODE, not a vtable: 21 bytes (48 63 4a 10 ... ff 60 08),
//         with no ReVault function record at that VA and 8 data references from the record writers (read_memory, xrefs).
//   INFERRED: the component system's virtual at +0x200 is the "enable component" call (the name the drone code gives
//         the trampoline; not established by reading the virtual's own body).
//   NOT ESTABLISHED: the PDB name CComponentSystem::DeferredEnableComponent and the parameter names the seam brief gives
//         (SCompactPoolHandle, EComponentEnableCategory): the parameters here are a 32-bit index and a 16-bit flag.
//         Quest inlining and slot numbers were not read.
// Deviation (FACT, stated here, not hidden): the stock stores the 8 bytes at record+0x20 from a stack slot whose low
// dword is zero and whose high dword is an uninitialised stack word. This body writes the low dword only and leaves
// the high dword as it was; no value of the function is set there.

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace NRadEngine::nevr_drone {

// Offsets. Each names the instruction that reads or writes it (the game space is the object at system+0x80).
inline constexpr std::size_t kGameSpaceOffset = 0x80;      // MOV RSI,qword ptr [RCX+0x80] at 0x14016007d
inline constexpr std::size_t kDeferredCountOffset = 0x368;  // CMP dword ptr [RSI+0x368],EAX at 0x1401600a4
inline constexpr std::size_t kQueueCounterOffset = 0x358;   // LOCK XADD qword ptr [RSI+0x358],R15 at 0x1401600ce
inline constexpr std::size_t kBlockOffset = 0x338;          // the CMemBlock: LEA RCX,[RSI+0x338] (0x1401600de, 0x140160114)
inline constexpr std::size_t kQueueOffset = 0x180;          // the CLockFreeQueue: LEA RCX,[RSI+0x180] (0x14016012e)
inline constexpr std::size_t kQueueCallsOffset = 0xc0;      // the max-calls message reads [[RSI+0x180]+0xc0] (0x14016014f)
inline constexpr std::size_t kEnableSlot = 0x200;           // MOV RAX,[RCX]; JMP qword ptr [RAX+0x200] (0x14014fcd0)

// The record: 0x30 bytes, written at the old cursor of the block.
inline constexpr std::uint64_t kDeferredRecordBytes = 0x30;  // the XADD increment at 0x1401600c8
inline constexpr std::size_t kRecordThunkOffset = 0x0;      // MOV qword ptr [RDI],RAX at 0x140160166: the thunk's address (code, not a vtable)
inline constexpr std::size_t kRecordSystemOffset = 0x8;      // MOV qword ptr [RDI+0x8],RBP at 0x140160187
inline constexpr std::size_t kRecordCalleeOffset = 0x10;     // [RSP+0x20] = the trampoline (MOV [RSP+0x20],RAX at 0x14016008b), copied by MOVUPS at 0x140160161
inline constexpr std::size_t kRecordZeroOffset = 0x18;       // [RSP+0x28] = 0 (MOV [RSP+0x28],RAX at 0x14016009b), copied by MOVUPS at 0x140160161
inline constexpr std::size_t kRecordLowWordOffset = 0x20;    // MOVSD [RDI+0x20] from [RSP+0x30]: low dword 0
inline constexpr std::size_t kRecordIndexOffset = 0x28;      // MOV dword ptr [RDI+0x28],EBX at 0x140160174
inline constexpr std::size_t kRecordFlagOffset = 0x2c;       // MOV word ptr [RDI+0x2c],R14W at 0x14016018b

// The two messages (the decompilation's strings, read at the addresses the LEA instructions name). Level 8 is the
// error level, channel 0 (NWriteLog::WriteLog(8,0,...) at 0x140160107 and 0x140160156).
inline constexpr std::int32_t kLogLevelError = 8;
inline constexpr std::int32_t kLogChannel = 0;
inline constexpr char kOutOfSpaceText[] =
    "CDeferredMethodQueue buffer is out of space (size = %lld). This is probably because of too many deferred calls "
    "from scriptnodes in Autorun threads that should be in Initialize instead. Please verify recent changes and if the "
    "issue continues, shelve your changes and alert the gameplay team.";
inline constexpr char kMaxCallsText[] =
    "CDeferredMethodQueue buffer has exceeded max number of calls (%llu). This is probably because of too many deferred "
    "calls from scriptnodes in Autorun threads that should be in Initialize instead. Please verify recent changes and if "
    "the issue continues, shelve your changes and alert the gameplay team.";

// The game calls the body makes. Each is a separate method so a test can answer each with its own fixture.
struct DeferredEnableOps {
    virtual ~DeferredEnableOps() = default;
    // CMemBlock size at 0x1400da1c0 and data pointer at 0x1400d5d30.
    virtual std::int64_t MemBlockSize(void* block) = 0;
    virtual void* MemBlockDataPtr(void* block) = 0;
    // CLockFreeQueue::Enqueue at 0x140104cf0: nonzero when the item was queued.
    virtual int Enqueue(void* queue, void** item) = 0;
    // NWriteLog::WriteLog at 0x1400ebe50.
    virtual void WriteLog(std::int32_t level, std::int32_t channel, const char* format, std::uint64_t value) = 0;
    // The stock executes INT3 after each message; the body returns after this call.
    virtual void Trap() = 0;
    // The record's first qword: the address of the thunk at 0x140176a60 (code, not a vtable). The callee the record
    // stores: the trampoline, 0x14014fcd0.
    virtual void* RecordThunk() = 0;
    virtual void* EnableTarget() = 0;
};

using EnableFn = void (*)(void* system, std::uint32_t index, std::uint16_t flag);

template <typename T>
void Store(std::byte* base, std::size_t offset, T value) {
    std::memcpy(base + offset, &value, sizeof value);
}

// CComponentSystem::DeferredEnableComponent(this, index, flag). When the game space's count is not zero the enable
// runs now, through the system's virtual at +0x200. When it is zero, a record is queued on the game space's block.
void DeferredEnableComponent(void* system, std::uint32_t index, std::uint16_t flag, DeferredEnableOps& ops) {
    auto* sys = static_cast<std::byte*>(system);
    auto* game_space = *reinterpret_cast<std::byte**>(sys + kGameSpaceOffset);

    if (*reinterpret_cast<std::uint32_t*>(game_space + kDeferredCountOffset) != 0) {
        void** vtable = *reinterpret_cast<void***>(system);
        const auto enable = reinterpret_cast<EnableFn>(vtable[kEnableSlot / sizeof(void*)]);
        enable(system, index, flag);
        return;
    }

    auto* block = game_space + kBlockOffset;
    auto* queue = game_space + kQueueOffset;
    const std::uint64_t old_cursor =
        __atomic_fetch_add(reinterpret_cast<std::uint64_t*>(game_space + kQueueCounterOffset), kDeferredRecordBytes,
                           __ATOMIC_SEQ_CST);

    // The block must hold old_cursor + one record: a signed comparison, as the stock's JLE.
    if (ops.MemBlockSize(block) < static_cast<std::int64_t>(old_cursor + kDeferredRecordBytes)) {
        ops.WriteLog(kLogLevelError, kLogChannel, kOutOfSpaceText,
                     static_cast<std::uint64_t>(ops.MemBlockSize(block)));
        ops.Trap();
        return;
    }

    auto* record = static_cast<std::byte*>(ops.MemBlockDataPtr(block)) + old_cursor;
    void* item = record;
    if (ops.Enqueue(queue, &item) == 0) {
        auto* queue_state = *reinterpret_cast<std::byte**>(queue);
        ops.WriteLog(kLogLevelError, kLogChannel, kMaxCallsText,
                     *reinterpret_cast<std::uint64_t*>(queue_state + kQueueCallsOffset));
        ops.Trap();
        return;
    }

    Store<void*>(record, kRecordThunkOffset, ops.RecordThunk());
    Store<void*>(record, kRecordSystemOffset, system);
    Store<void*>(record, kRecordCalleeOffset, ops.EnableTarget());
    Store<std::uint64_t>(record, kRecordZeroOffset, 0);
    Store<std::uint32_t>(record, kRecordLowWordOffset, 0);
    Store<std::uint32_t>(record, kRecordIndexOffset, index);
    Store<std::uint16_t>(record, kRecordFlagOffset, flag);
}

}  // namespace NRadEngine::nevr_drone
