// Heal  (echovr.exe, VA 0x140cecc40 (RVA 0xCECC40), 552 bytes). Ported from he_is_the_cat's plugin/powerboost.cpp (heisthecat31/EchoCombat, c3ff4b54): its Hooked_Heal, which this body sits behind. The body is the game's HealServer, reconstructed from the binary.
// sha256 of the file read: b6d08277e5846900c81004b64b298df6acba834b69700a640b758bda94a52043
// Status: proven. The game function's code is the same on PC and Quest apart from its addresses, so the body stands for both. The record that names the
// nevr-giveyouup commit and the grade is not in this tree (J543/J608 are the read; this header named no checker run).
// Names are inferred from the code; no PDB exists for this module. Revault names this
// function "ProcessEquipmentChange"; the code is a health-then-armour heal, so this body uses "Heal".
// Confidence: medium. Biggest open question: what UpdateWeaponSystem (0x140cece70) returns as the heal multiplier, and whether +0x1c/+0x20 are armour/health or other pools.
//
// Shape: amount = requested * multiplier. Fill health (entry+0x20) up to the
// definition's max (def+0x24); spill what is left into armour (entry+0x1c) up to
// def+0x20. Then the sync step, then, if both handles are valid, send a 16-byte
// heal message (hash 0x9fe9183334399f50) carrying the healer handle, the
// target handle and the total healed.

#include <cstdint>

extern "C" float     UpdateWeaponSystem(char* self, uint32_t id);              // 0x140cece70 (returns XMM0)
extern "C" int       IsPlayerInUnassignedWeaponState(char* self, uint32_t id); // 0x140d09db0
extern "C" void      CompareSyncFields(char* self, uint32_t id);               // 0x140d43c70
extern "C" void      ResolveHandle(void* table, uint32_t* outHandle, const void* key16); // 0x1401c92d0
extern "C" void      SendMessage(void* target, uint64_t hash, const void* payload, uint32_t size,
                                 uint64_t mask, uint32_t flags);                // 0x1405100a0
extern uint32_t g_InvalidHandle;                                                // 0x141ffcea0
// 0x1416d9eef & ~7 = 0x1416d9ee8 in .rdata holds 50 9f 39 34 33 18 e9 9f.
static const uint64_t kHealMessageHash = 0x9fe9183334399f50ull;

// MINSS dst, src: (dst < src) ? dst : src. A NaN in either operand yields src.
static inline float MinSS(float dst, float src) { return dst < src ? dst : src; }

// 16:16 handle compare as compiled: (a > b) != (a < b), i.e. a != b.
static inline bool HandleNotEqual(uint32_t a, uint32_t b) { return (a > b) != (a < b); }

struct HealMessage {     // [RSP+0x30], 16 bytes
    uint32_t targetHandle;   // +0x00
    uint32_t healerHandle;   // +0x04 = param 4
    float    totalHealed;    // +0x08
    uint32_t zero;           // +0x0c
};

void Heal(char** self, uint32_t id, float amount, uint32_t healerHandle)
{
    char* s = reinterpret_cast<char*>(self);

    // 0x140cecc4d-0x140cecc79: the entry, by the 16-bit index.
    uint16_t idx = *reinterpret_cast<uint16_t*>(*reinterpret_cast<char**>(s + 0xd0) + uint64_t(uint16_t(id)) * 4);
    char* entry = *reinterpret_cast<char**>(s + 0x100) + uint64_t(idx) * 0xb8;

    // 0x140cecc80
    float mult = UpdateWeaponSystem(s, id);

    // 0x140cecc85-0x140cecca5
    float health = *reinterpret_cast<float*>(entry + 0x20);
    float healed = 0.0f;                    // XMM7
    float left = amount * mult;             // XMM6
    char* def = **reinterpret_cast<char***>(s + 0xc0) + uint64_t(*reinterpret_cast<uint16_t*>(entry)) * 0x38;
    float maxHealth = *reinterpret_cast<float*>(def + 0x24);

    // 0x140ceccaa-0x140ceccd6: COMISS health, max; JNC skips, so NaN enters.
    if (!(health >= maxHealth)) {
        healed = MinSS(maxHealth - health, left);
        health = health + healed;
        left = left - healed;
        *reinterpret_cast<float*>(entry + 0x20) = MinSS(health, maxHealth);
    }

    // 0x140ceccdb-0x140cecce8: both COMISS with JBE: NaN skips.
    if (left > 0.0f) {
        float maxArmour = *reinterpret_cast<float*>(def + 0x20);
        if (maxArmour > 0.0f) {
            // 0x140ceccea-0x140cecd16: left is not reduced here.
            float armour = *reinterpret_cast<float*>(entry + 0x1c);
            float add = MinSS(maxArmour - armour, left);
            armour = armour + add;
            healed = healed + add;
            *reinterpret_cast<float*>(entry + 0x1c) = MinSS(armour, maxArmour);
        }
    }

    // 0x140cecd1b-0x140cecd3b
    if (IsPlayerInUnassignedWeaponState(s, id) != 0)
        *reinterpret_cast<uint32_t*>(s + 0x15c) = 1;
    else
        CompareSyncFields(s, id);

    // 0x140cecd40-0x140cecd95: key16 = { *(*(self+0x80)+0x58), *vfunc[0x1e0/8](self, &tmp, id) }.
    void* table = *reinterpret_cast<void**>(s + 0xb8);
    alignas(16) uint64_t key16[2];
    key16[0] = *reinterpret_cast<uint64_t*>(*reinterpret_cast<char**>(s + 0x80) + 0x58);
    uint64_t tmp;                                                     // [RSP+0x90]
    using VFn = uint64_t* (*)(char**, uint64_t*, uint32_t);
    VFn getKey = reinterpret_cast<VFn>(*reinterpret_cast<void**>(reinterpret_cast<char*>(*self) + 0x1e0));
    key16[1] = *getKey(self, &tmp, id);
    // (0x140cecd8a-0x140cecd8f: a 16-byte reload and store of key16 onto itself; no effect.)
    uint32_t targetHandle;                                            // [RSP+0x98]
    ResolveHandle(table, &targetHandle, key16);

    // 0x140cecd9a-0x140cece03: both handles must differ from the invalid handle.
    uint32_t invalid = g_InvalidHandle;
    if (!HandleNotEqual(invalid, healerHandle))
        return;
    if (!HandleNotEqual(invalid, targetHandle))
        return;

    // 0x140cece05-0x140cece48
    HealMessage msg;
    msg.zero = 0;                       // +0x0c
    msg.totalHealed = healed;           // +0x08
    msg.healerHandle = healerHandle;    // +0x04
    msg.targetHandle = targetHandle;    // +0x00
    SendMessage(*reinterpret_cast<void**>(s + 0x80), kHealMessageHash, &msg, 0x10, ~0ull, 1);
    // 0x140cece4d-0x140cece67: epilogue.
}
