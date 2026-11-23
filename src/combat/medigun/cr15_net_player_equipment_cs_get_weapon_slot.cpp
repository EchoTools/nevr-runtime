// NRadEngine::NRadGame::CR15NetPlayerEquipmentCS::GetWeaponSlot
// Quest libr15.so VA 0x227d0d8; ReVault binary 576.
// Proven by bulkworker check-runs on 2026-11-06: equivalence check ACCEPT; run 20261106T014639Z-bada, attempt 2.
// PC echovr.exe VA 0x140cea200 (GetWeaponSlot, the function the R8 seam establishes): src/combat/medigun/medigun_targets.h kPcWeaponSlotGetter.
#include "pipeline_prelude.h"
#include <cstdint>
#include <cstddef>
#include <cstring>
#include <cstdarg>
#include <new>

namespace NRadEngine {

struct SCompactPoolHandle {
    uint64_t raw; // minimal: handle value, low 16 bits used as index
};

class CComponentSystem {
public:
    virtual ~CComponentSystem();
};

namespace NRadGame {

struct SWeaponSlotEntry {
    uint8_t pad_0x00[0x18];
    uint64_t value; // accessed at +0x18; entry stride 0x58
    uint8_t pad_0x20[0x58 - 0x20];
};

class CR15NetPlayerEquipmentCS : public CComponentSystem {
public:
    uint8_t pad_0x08[0xc8 - 0x08];
    uint8_t* m_slotIndexTable;        // offset 0xc8: byte base of 4-byte-stride index table (16-bit value read per element)
    uint8_t pad_0xd0[0xf8 - 0xd0];
    SWeaponSlotEntry* m_slotEntries;  // offset 0xf8: pointer to entry array (stride 0x58)

    uint64_t GetWeaponSlot(SCompactPoolHandle handle) const;
};

uint64_t CR15NetPlayerEquipmentCS::GetWeaponSlot(SCompactPoolHandle handle) const {
    uint8_t* table = m_slotIndexTable;
    uint64_t off = (handle.raw & 0xffff) * 4;
    uint16_t idx = *(uint16_t*)(table + off);
    uint8_t* base = (uint8_t*)m_slotEntries;
    return *(uint64_t*)(base + (uint64_t)idx * 0x58 + 0x18);
}

} // namespace NRadGame
} // namespace NRadEngine
