// ApplyDamageAndNotify  (echovr.exe, VA 0x140CC10B0, 96 bytes: .pdata row 0x140CC10B0..0x140CC1110). Ported from he_is_the_cat's plugin/powerboost.cpp (heisthecat31/EchoCombat, c3ff4b54), the Hooked_Apply hook this body sits behind. The body is the game's ApplyDamageAndNotify, reconstructed from the binary, not his code.
// sha256 of the file read: b6d08277e5846900c81004b64b298df6acba834b69700a640b758bda94a52043
// Status: unproven, J543/J608. Not checked against the original by any checker or emulator.
// Names are inferred from the code; no PDB exists for this module.
// Confidence: high for the 96 bytes covered. Biggest open question: what the two chained chunks
// (0x140CC1110..0x140CC1395 and 0x140CC1395..0x140CC13A3) do with the state this body hands them;
// they are not covered here.
//
// Scope: only the bytes between Begin and End of the .pdata row. Two exits leave the bounds, and
// both land in chunks of this same function (rows with UNW_FLAG_CHAININFO, chain start 0xCC10B0):
//   0x140CC1103 JZ 0x140CC1110 (and the fall-through at 0x140CC110A) -> chunk 0x140CC1110..0x140CC1395
//   0x140CC110A JZ 0x140CC1395 -> chunk 0x140CC1395..0x140CC13A3 (epilogue, ret)
// No call is made inside the bounds.

#include <cstdint>

// Out-of-bounds continuations, chunks of this function (not reconstructed here).
// State live at the hand-off: rsi=self, ebx=id, r13=(uint16)id, r12=arg4, rbp=entry, r15=def,
// [rsp+0xc0]=damage (homed xmm2), [rsp+0xb8]=id (homed edx).
extern void ApplyDamageAndNotify_Chunk_140CC1110(char* self, uint32_t id, float damage, uint64_t arg4,
                                                 char* entry, char* def);
extern void ApplyDamageAndNotify_Chunk_140CC1395(); // add rsp,0x78; pop x6; ret

void ApplyDamageAndNotify(char* self /*rcx*/, uint32_t id /*edx*/, float damage /*xmm2*/,
                          uint64_t arg4 /*r9*/) {
    // 0x140CC10B0: movss [rsp+0x18], xmm2 (home arg3) ; 0x140CC10B6: mov [rsp+0x10], edx (home arg2)
    // 0x140CC10BA..0x140CC10C3: push rbx/rbp/rsi/r12/r13/r15 ; sub rsp,0x78
    // 0x140CC10C7: rax = *(self+0xd0)  (index table, 4-byte slots)
    char* indexTable = *reinterpret_cast<char**>(self + 0xd0);
    // 0x140CC10CE: r12 = r9 ; 0x140CC10D1: r13d = (uint16)id ; 0x140CC10D5: rsi = self ; 0x140CC10D8: ebx = id
    uint16_t slot = static_cast<uint16_t>(id);
    // 0x140CC10DA: edx = *(uint16*)(indexTable + slot*4)
    uint16_t entryIndex = *reinterpret_cast<uint16_t*>(indexTable + static_cast<uint64_t>(slot) * 4);
    // 0x140CC10DF..0x140CC10E6: rbp = entryIndex*0xb8 + *(self+0x100)
    char* entry = static_cast<uint64_t>(entryIndex) * 0xb8 + *reinterpret_cast<char**>(self + 0x100);
    // 0x140CC10ED: eax = *(uint16*)entry
    uint16_t defIndex = *reinterpret_cast<uint16_t*>(entry);
    // 0x140CC10F1..0x140CC10FC: r15 = defIndex*0x38 + **(self+0xc0)
    char* def = static_cast<uint64_t>(defIndex) * 0x38 + **reinterpret_cast<char***>(self + 0xc0);
    // 0x140CC10FF..0x140CC1103: test byte [entry+2], 4 ; jz 0x140CC1110
    if ((*reinterpret_cast<uint8_t*>(entry + 2) & 0x04) != 0) {
        // 0x140CC1105..0x140CC110A: test byte [def+0x18], 0x40 ; jz 0x140CC1395
        if ((*reinterpret_cast<uint8_t*>(def + 0x18) & 0x40) == 0) {
            ApplyDamageAndNotify_Chunk_140CC1395(); // early return through the shared epilogue chunk
            return;
        }
    }
    // 0x140CC1110: jz target / fall-through, chunk 0x140CC1110 (out of bounds)
    ApplyDamageAndNotify_Chunk_140CC1110(self, id, damage, arg4, entry, def);
}
