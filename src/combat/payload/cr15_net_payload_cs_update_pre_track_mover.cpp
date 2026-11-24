// Source: nevr-giveyouup commit ee88da74dd, src/reconstruction/r15/cr15_net_payload_cs_update_pre_track_mover.cpp, copied byte for byte below this comment (seam S47, R6).
// Grade: REVIEW, not proven: the body's own header gives check-source masked 0.621 (ours 700 instructions, the original 723); a near-miss blocked by a checker path limit.
// Ruling: nevr-pm J420 standing ruling, which authorises a REVIEW body as the named exception. Quest libr15.so 0x226f0d8; PC echovr.exe 0x140d84ff0.
// NRadEngine::NRadGame::CR15NetPayloadCS::UpdatePreTrackMover
// Quest libr15.so VA 0x226f0d8 (ELF vaddr 0x216f0d8, exported); PC echovr.exe VA 0x140d84ff0, registered as
// "UpdatePreTrackMover" of "CR15NetPayloadCS" in the PC component-update table (FUN_140d32680).
// Per payload: count the attackers and defenders holding it (skipping holders with the DisableObjectives property
// modifier and dead holders), raise OnClaimCountsChanged when the counts change, ramp the track mover's speed toward the
// target the counts and the payload state give, and broadcast the misc state when it changed.
// Verdict: REVIEW (not proven), a near-miss blocked by a checker limit. check-source (with -reference libr15.so)
// masked 0.621; ours 700 instructions, the original 723; the frame matches (sub sp,#0x200, every pre-loop spill slot at
// the original's offset). The one finding is soft:
//   loop: not proven: path limit reached in the segments from L3
// L3 is the per-payload loop. Its body (claim counts, the target-speed choice with the inlined checkpoint test, the
// direction and the message) has more paths than the prover walks; ours has 66 conditional branches against the
// original's 68, so the count is the original's shape, not ours (internal/equiv/loop.go walkFrom, budget.go maxPaths).
// Shaping that moved it, each from listdiff then check-source:
//  - SendEventGlobal as an inline helper taking the handle by value: the inliner's lifetime markers make the two
//    ComponentID coercions undef in the upper half, so the original's single bfm-built argument replaces two
//    loop-carried coercion temporaries (two spill slots); the frame went from 0x210 to 0x200 and L1/L2 proved.
//  - The game_state lookup as a do/while (hi > lo) returning the value from inside the loop: the original's rotated
//    loop with the hi <= lo test at the latch; this put every pre-loop spill at the original's offset and L3's frame
//    proved.
//  - The checkpoint tests written !(Abs(d) > eps): b.le/b.gt as the original, so a NaN distance takes the original's
//    path (the <= form branched the other way on NaN).
//  - alignment == 1 tested before alignment == 0 (the original's ands/b.eq/cmp #1 order); the holder index unsigned int.
// Remaining listdiff hunks (123 places), all behaviour-neutral: register choice and spill slot assignment inside the
// loop (the claim counters share one 8-byte region in ours, two in the original); block placement of the holder-loop
// latch after HasModifier and of the game_state search's lt edge; scheduling of the misc-state message stores; the
// original rematerialises the 4.76837158e-07 threshold where ours keeps it in a register and keeps &p in a register
// where ours recomputes props + dataidx*0x48; operand order of commutative madd/fmul/fadd (source order has no effect).
// Techniques: #pragma STDC FP_CONTRACT ON (the original's fmadd); NevrSpinLock/NevrSpinUnlock from the prelude; hidden
// DAT_ symbols read through (addr & ~7) for the CSymbol64 constants; GOT globals for kReliable, kInvalid, kAllPeers and
// kDisableObjectives; SCompactPoolHandle as {uint16 index, generation}. No volatile, no asm labels. No PDB has this
// class (the r15.pdb builds predate the payload mode), so local names come from the PC twin's shape, not debug info.
#include "pipeline_prelude.h"
#pragma STDC FP_CONTRACT ON
#include <cstdint>
#include <cstddef>
#include <cstring>

namespace NRadEngine {

struct CSymbol64 {
    int64_t value;
};

struct SActor {
    int16_t index = -1;
    uint16_t generation = 0xffff;
    uint32_t uid = 0xffff;
};

struct SActorGUID {
    uint64_t gameSpace = ~0ull;
    SActor actor;
};

struct SPeer {
    uint64_t value;
    static SPeer kAllPeers;
};

struct SCompactPoolHandle {
    uint16_t index = 0xffff;
    uint16_t generation = 0;
};

struct SComponentID {
    SActor actor;
    CSymbol64 type;
};

struct CBroadcaster {
    static const uint64_t kReliable;
};

template <typename V, typename K>
struct CSimpleKey {
    K key;
    V value;
};

template <unsigned long long N, typename P, typename C, typename Q>
void Sort(P items, unsigned long long count, const C& less, const Q& partition);

template <unsigned long long N, typename P, typename C>
inline void Sort(P items, unsigned long long count, const C& less)
{
    Sort<N>(items, count, less, [](P base, unsigned long long a, unsigned long long b) {
        (void)base; (void)a; (void)b;
    });
}

template <typename T>
struct CTable {
    T* data;
    uint64_t pad08[5];
    uint64_t count;
    uint32_t flags;
    uint32_t pad3c;

    template <typename U>
    void Sort()
    {
        NRadEngine::Sort<512>(data, count, [](const U& a, const U& b) { return a.key.value < b.key.value; });
    }
};

template <typename T, unsigned long long N>
struct CArrayView {
    T* data;
    unsigned long long count;
};

struct CClock {
    uint8_t pad00[0x3c];
    float deltaTime;
};

class CncaGameSpaceMT {
};

class CncaGame {
public:
    CncaGameSpaceMT* GameSpaceMT(CSymbol64 name) const;
};

class CncaGameSpace : public CncaGameSpaceMT {
public:
    uint8_t pad00[0x10];
    const CClock* m_clock;

    const CClock* GlobalClock() const;
    CncaGame* GameMT() const;
    void SendComponentEventGlobal(CSymbol64 event, SActor actor, CSymbol64 component, unsigned int flags);

    const CClock* Clock() const { return m_clock != nullptr ? m_clock : GlobalClock(); }
};

class CComponentSystem {
public:
    virtual void v00(); virtual void v01(); virtual void v02(); virtual void v03();
    virtual void v04(); virtual void v05(); virtual void v06(); virtual void v07();
    virtual void v08(); virtual void v09(); virtual void v10(); virtual void v11();
    virtual void v12(); virtual void v13(); virtual void v14(); virtual void v15();
    virtual void v16(); virtual void v17(); virtual void v18(); virtual void v19();
    virtual void v20(); virtual void v21(); virtual void v22(); virtual void v23();
    virtual void v24(); virtual void v25(); virtual void v26(); virtual void v27();
    virtual void v28(); virtual void v29(); virtual void v30(); virtual void v31();
    virtual void v32(); virtual void v33(); virtual void v34(); virtual void v35();
    virtual void v36(); virtual void v37(); virtual void v38(); virtual void v39();
    virtual void v40(); virtual void v41(); virtual void v42(); virtual void v43();
    virtual void v44(); virtual void v45(); virtual void v46(); virtual void v47();
    virtual void v48(); virtual void v49(); virtual void v50(); virtual void v51();
    virtual void v52(); virtual void v53(); virtual void v54(); virtual void v55();
    virtual void v56(); virtual void v57();
    virtual int IsComponentValid(SCompactPoolHandle handle) const;
    virtual void ComponentGUID();
    virtual SComponentID ComponentID(SCompactPoolHandle handle) const;
};

struct SHandleSlot {
    uint16_t index;
    uint16_t generation;
};

template <typename T>
class CComponentHandle {
public:
    CComponentHandle() = default;
    CComponentHandle(const CComponentHandle& other)
    {
        m_lock = 0;
        std::memcpy(reinterpret_cast<unsigned char*>(this) + 0x00, reinterpret_cast<const unsigned char*>(&other) + 0x00, 16);
        std::memcpy(reinterpret_cast<unsigned char*>(this) + 0x10, reinterpret_cast<const unsigned char*>(&other) + 0x10, 16);
        std::memcpy(reinterpret_cast<unsigned char*>(this) + 0x20, reinterpret_cast<const unsigned char*>(&other) + 0x20, 8);
        std::memcpy(reinterpret_cast<unsigned char*>(this) + 0x28, reinterpret_cast<const unsigned char*>(&other) + 0x28, 16);
        std::memcpy(reinterpret_cast<unsigned char*>(this) + 0x38, reinterpret_cast<const unsigned char*>(&other) + 0x38, 16);
        m_handle = other.m_handle;
    }
    CComponentHandle(CncaGameSpaceMT* space, const SActorGUID& guid, CSymbol64 name);
    void Find(CncaGameSpaceMT* space, const SActorGUID& guid, CSymbol64 name);
    void RefreshCache() const;

    T* System() const
    {
        RefreshCache();
        return m_system;
    }

    SCompactPoolHandle Handle() const
    {
        RefreshCache();
        return m_handle;
    }

    bool IsValid() const
    {
        T* system = System();
        return system != nullptr && m_space != nullptr && system->IsComponentValid(Handle());
    }

    void* m_space = nullptr;
    uint64_t m_guidSpace = ~0ull;
    uint64_t m_guidActor = ~0ull;
    int16_t m_actorIndex = -1;
    uint16_t m_actorGeneration = 0xffff;
    uint16_t m_actorUidLo = 0xffff;
    uint16_t m_actorUidHi = 0;
    uint64_t m_componentIndex = 0xffff;
    uint64_t m_name[3] = {~0ull, ~0ull, ~0ull};
    T* m_system;
    SCompactPoolHandle m_handle;
    uint32_t m_lock = 0;
};

namespace NRadGame {

struct SR15NetUserId {
    uint32_t value;
    static SR15NetUserId kInvalid;
};

struct SUserSlot {
    uint16_t slot;
    uint16_t generation;
};

// One net variable entry: 0x30 bytes; the lock word pointer at +0x08 and the sorted variable table at +0x10.
struct SR15NetVarTable {
    uint64_t pad00;
    CTable<uint8_t[0x120]> vars;
};

struct SR15NetVarCI {
    uint64_t pad00;
    int* lock;
    SR15NetVarTable* table;
    uint8_t pad18[0x18];
};

class CR15NetVarCS : public CComponentSystem {
public:
    uint8_t pad08[0xc8];
    SHandleSlot* m_handleMap;          // +0xd0
    uint8_t padd8[0x28];
    SR15NetVarCI* m_components;        // +0x100
};

class CR15NetGame {
public:
    SActorGUID UserActor(unsigned short slot) const;
    unsigned short Alignment(unsigned short slot) const;
    template <typename T>
    void Broadcast(const T& message, const void* extra, unsigned long long extraSize, SPeer peer, unsigned long long flags);

    bool IsValid(SR15NetUserId id) const
    {
        uint64_t value = id.value;
        uint32_t generation = id.value >> 16;
        return generation != 0xffff && (value & 0xfff0) == 0 && generation == m_userSlots[value & 0xffff].generation &&
               m_userSlots[value & 0xffff].slot != 0xffff;
    }

    SActorGUID UserActor(SR15NetUserId id) const
    {
        if (IsValid(id)) {
            return UserActor(m_userSlots[id.value & 0xffff].slot);
        }
        return SActorGUID();
    }

    unsigned short Alignment(SR15NetUserId id) const
    {
        if (IsValid(id)) {
            return Alignment(m_userSlots[id.value & 0xffff].slot);
        }
        return 2;
    }

    uint8_t pad00[0x138];
    SUserSlot m_userSlots[16];
    uint8_t pad178[0x2da0 - 0x178];
    const uint64_t* m_stateFlags;                       // +0x2da0
    uint8_t pad2da8[0x2e00 - 0x2da8];
    CComponentHandle<CR15NetVarCS> m_netVars;           // +0x2e00
};

struct SR15NetRealModifierHeader;

struct SR15NetPropertyModifiersCI {
    uint64_t pad00;
    CTable<CSimpleKey<SR15NetRealModifierHeader*, CSymbol64> > modifiers;   // +0x08
    uint8_t pad48[0x10];
};

class CR15NetPropertyModifiersCS : public CComponentSystem {
public:
    static CSymbol64 kDisableObjectives;

    uint8_t pad08[0xc0];
    SHandleSlot* m_handleMap;                   // +0xc8
    uint8_t padd0[0x28];
    SR15NetPropertyModifiersCI* m_components;   // +0xf8
    uint8_t pad100[0x38];
    int* m_lock;                                // +0x138
};

struct SR15NetDamageableCD {
    struct SProperties {
        uint8_t pad00[0x18];
        uint8_t flags;
        uint8_t pad19[0x1f];
    };
};

struct SR15NetDamageableCI {
    uint16_t dataidx;
    uint8_t flags;
    uint8_t pad03[0xb5];
};

class CR15NetDamageableCS : public CComponentSystem {
public:
    uint8_t pad08[0xb8];
    SR15NetDamageableCD::SProperties** m_props;     // +0xc0
    uint8_t padc8[0x08];
    SHandleSlot* m_handleMap;                       // +0xd0
    uint8_t padd8[0x28];
    SR15NetDamageableCI* m_components;              // +0x100
};

class CR15NetTouchInteractCS {
public:
    unsigned long long Holders(SCompactPoolHandle handle, const CArrayView<SR15NetUserId, 0ull>& holders) const;
};

class CR15TrackPointCS {
public:
    SCompactPoolHandle PrevTrackPoint(SCompactPoolHandle handle) const;
    unsigned int CheckPoint(SCompactPoolHandle handle) const;
    unsigned int MajorCheckPoint(SCompactPoolHandle handle) const;
};

struct SR15NetTrackMoverCI {
    float speed;
    float distFromPrev;
    float distToNext;
    uint8_t pad0c[0x08];
    SCompactPoolHandle prevPoint;
    SCompactPoolHandle nextPoint;
    uint8_t pad1c[0x2c];
};

class CR15NetTrackMoverCS {
public:
    uint8_t pad00[0xd0];
    SHandleSlot* m_handleMap;               // +0xd0
    uint8_t padd8[0x28];
    SR15NetTrackMoverCI* m_components;      // +0x100
    uint8_t pad108[0x38];
    CR15TrackPointCS* m_trackPoints;        // +0x140
};

class CR15NetActorIdCS {
public:
    uint8_t pad00[0xd0];
    SHandleSlot* m_handleMap;   // +0xd0
    uint8_t padd8[0x28];
    uint16_t* m_ids;            // +0x100
};

struct SR15NetPayloadCD {
    struct SProperties {
        uint8_t pad00[0x18];
        uint8_t flags;
        uint8_t pad19[0x0b];
        float acceleration;     // +0x24
        float idleTime;         // +0x28
        uint8_t pad2c[0x18];
        float reverseScale;     // +0x44
    };
};

struct SR15NetPayloadCI {
    uint16_t dataidx;
    uint8_t pad02[0x02];
    uint16_t trackMover;            // +0x04
    uint8_t pad06[0x02];
    SCompactPoolHandle touch;       // +0x08
    uint16_t netActor;              // +0x0c
    uint8_t pad0e[0x06];
    float idleTime;                 // +0x14
    float speed;                    // +0x18
    float overrideSpeed;            // +0x1c
    float speedScale;               // +0x20
    uint8_t pad24[0x04];
    uint8_t attackers;              // +0x28
    uint8_t defenders;              // +0x29
    uint8_t spoofedAttackers;       // +0x2a
    uint8_t spoofedDefenders;       // +0x2b
    uint8_t pad2c[0x04];
    uint32_t flags;                 // +0x30
    uint8_t pad34[0x04];
    float claimSpeeds[4];           // +0x38
    float reverseSpeed;             // +0x48
    float reverseSpeedPerDefender;  // +0x4c
    uint8_t pad50[0x07];
    int8_t direction;               // +0x57
};

struct SR15NetPayloadUpdateMiscStateReliable {
    uint16_t payload = 0xfff;
    uint16_t flags = 0;
    int8_t attackers;
    int8_t defenders;
    int8_t direction;
    uint8_t pad = 0;
};

class CR15NetPayloadCS : public CComponentSystem {
public:
    void UpdatePreTrackMover();

    uint8_t pad08[0x78];
    CncaGameSpace* m_gameSpace;                         // +0x80
    uint8_t pad88[0x30];
    CR15NetGame* m_netGame;                             // +0xb8
    SR15NetPayloadCD::SProperties** m_props;            // +0xc0
    uint8_t padc8[0x08];
    SHandleSlot* m_handleMap;                           // +0xd0
    uint8_t padd8[0x08];
    uint16_t* m_handleIndices;                          // +0xe0
    uint8_t pade8[0x14];
    uint16_t m_count;                                   // +0xfc
    uint8_t padfe[0x02];
    SR15NetPayloadCI* m_components;                     // +0x100
    uint8_t pad108[0x30];
    CR15NetActorIdCS* m_netActors;                      // +0x138
    CR15NetTrackMoverCS* m_trackMover;                  // +0x140
    CR15NetTouchInteractCS* m_touchInteract;            // +0x148
};

}  // namespace NRadGame
}  // namespace NRadEngine

#pragma GCC visibility push(hidden)
extern const char DAT_02ca741a[];   // "game_state"
extern const char DAT_02cafec7[];   // "main_loop_update"
extern const char DAT_032cbb92[];   // "still"
extern const char DAT_032cbba8[];   // "forward"
extern const char DAT_032cbbc0[];   // "backward"
extern const char DAT_032cfc4e[];   // "delegate_OnClaimCountsChanged"
#pragma GCC visibility pop

namespace NRadEngine {
namespace NRadGame {

static inline CSymbol64 Symbol(const char* p)
{
    return *reinterpret_cast<const CSymbol64*>(reinterpret_cast<uintptr_t>(p) & ~static_cast<uintptr_t>(7));
}

static inline float Min(float a, float b)
{
    float d = a - b;
    int32_t bits;
    std::memcpy(&bits, &d, sizeof bits);
    return bits < 0 ? a : b;
}

static inline float Max(float a, float b)
{
    float d = a - b;
    int32_t bits;
    std::memcpy(&bits, &d, sizeof bits);
    return bits < 0 ? b : a;
}

static inline float Abs(float a)
{
    return __builtin_fabsf(a);
}

static inline CSymbol64 FindVarValue(const CTable<uint8_t[0x120]>& table, CSymbol64 name)
{
    uint64_t hi = table.count;
    if (hi == 0) {
        return CSymbol64{-1};
    }
    const uint8_t (*records)[0x120] = table.data;
    uint64_t lo = 0;
    do {
        uint64_t mid = lo + ((hi - lo) >> 1);
        int64_t key;
        std::memcpy(&key, records[mid], sizeof key);
        if (key > name.value) {
            hi = mid;
        } else if (key < name.value) {
            lo = mid + 1;
        } else {
            CSymbol64 value;
            std::memcpy(&value, records[mid] + 0x118, sizeof value);
            return value;
        }
    } while (hi > lo);
    return CSymbol64{-1};
}

static inline CSymbol64 NetVarSymbol(const CComponentHandle<CR15NetVarCS>& handle, const char* symbol)
{
    CR15NetVarCS* vars = handle.System();
    SCompactPoolHandle h = handle.Handle();
    const SR15NetVarCI& ci = vars->m_components[vars->m_handleMap[h.index].index];
    CSymbol64 name = Symbol(symbol);
    int* lock = ci.lock;
    NevrSpinLock(lock);
    const CTable<uint8_t[0x120]>& vt = ci.table->vars;
    CSymbol64 result = FindVarValue(vt, name);
    NevrSpinUnlock(lock);
    return result;
}

static inline uint64_t FindModifier(CTable<CSimpleKey<SR15NetRealModifierHeader*, CSymbol64> >& table, CSymbol64 key)
{
    if (table.count == 0) {
        return ~0ull;
    }
    if (table.flags & 1) {
        table.Sort<CSimpleKey<SR15NetRealModifierHeader*, CSymbol64> >();
        table.flags &= ~1u;
        if (table.count == 0) {
            return ~0ull;
        }
    }
    const CSimpleKey<SR15NetRealModifierHeader*, CSymbol64>* data = table.data;
    uint64_t lo = 0;
    uint64_t hi = table.count;
    while (lo < hi) {
        uint64_t mid = lo + ((hi - lo) >> 1);
        if (data[mid].key.value > key.value) {
            hi = mid;
        } else if (data[mid].key.value < key.value) {
            lo = mid + 1;
        } else {
            return mid;
        }
    }
    return ~0ull;
}

static inline bool HasModifier(CR15NetPropertyModifiersCS* modifiers, SCompactPoolHandle handle, CSymbol64 key)
{
    int* lock = modifiers->m_lock;
    SR15NetPropertyModifiersCI& ci = modifiers->m_components[modifiers->m_handleMap[handle.index].index];
    NevrSpinLock(lock);
    uint64_t index = FindModifier(ci.modifiers, key);
    NevrSpinUnlock(lock);
    return index != ~0ull;
}

static inline bool AtCheckPoint(const CR15NetTrackMoverCS* mover, uint16_t handle)
{
    const SR15NetTrackMoverCI& ci = mover->m_components[mover->m_handleMap[handle].index];
    if (!(Abs(ci.distFromPrev) > 4.76837158e-07f)) {
        SCompactPoolHandle point = ci.prevPoint;
        if (mover->m_trackPoints->PrevTrackPoint(point).index == 0xffff) {
            return true;
        }
        return mover->m_trackPoints->CheckPoint(point) != 0 || mover->m_trackPoints->MajorCheckPoint(point) != 0;
    }
    if (!(Abs(ci.distToNext) > 4.76837158e-07f)) {
        SCompactPoolHandle point = ci.nextPoint;
        return mover->m_trackPoints->CheckPoint(point) != 0 || mover->m_trackPoints->MajorCheckPoint(point) != 0;
    }
    return false;
}

static inline void SendEventGlobal(const CR15NetPayloadCS* cs, CSymbol64 event, SCompactPoolHandle handle, unsigned int flags)
{
    cs->m_gameSpace->SendComponentEventGlobal(event, cs->ComponentID(handle).actor, cs->ComponentID(handle).type, flags);
}

void CR15NetPayloadCS::UpdatePreTrackMover()
{
    float dt = m_gameSpace->Clock()->deltaTime;
    CComponentHandle<CR15NetVarCS> netVars(m_netGame->m_netVars);
    CSymbol64 gameState = NetVarSymbol(netVars, DAT_02ca741a);

    uint64_t stateFlags = *m_netGame->m_stateFlags;
    const CSymbol64 mainLoop = Symbol(DAT_02cafec7);
    if (!((stateFlags & 2) || (!(stateFlags & 4) && (stateFlags & 0x40)))) {
        return;
    }

    uint64_t count = m_count;
    for (uint64_t i = 0; i < count; ++i) {
        uint16_t handleIndex = m_handleIndices[i];
        SR15NetPayloadCI& ci = m_components[i];
        SR15NetPayloadCD::SProperties* props = *m_props;
        uint16_t dataidx = ci.dataidx;
        SCompactPoolHandle handle;
        handle.index = handleIndex;
        handle.generation = m_handleMap[handleIndex].generation;

        SR15NetUserId holders[16];
        for (int h = 0; h < 16; ++h) {
            holders[h] = SR15NetUserId::kInvalid;
        }
        unsigned long long numHolders = m_touchInteract->Holders(ci.touch, CArrayView<SR15NetUserId, 0ull>{holders, 16});

        int attackers = 0;
        int defenders = 0;
        for (unsigned int h = 0; h < numHolders; ++h) {
            SActorGUID guid = m_netGame->UserActor(holders[h]);
            CncaGameSpaceMT* space = m_gameSpace->GameMT()->GameSpaceMT(CSymbol64{static_cast<int64_t>(guid.gameSpace)});
            CComponentHandle<CR15NetPropertyModifiersCS> hmods(space, guid, CSymbol64{-1});
            if (hmods.IsValid()) {
                CR15NetPropertyModifiersCS* mods = hmods.System();
                if (HasModifier(mods, hmods.Handle(), CR15NetPropertyModifiersCS::kDisableObjectives)) {
                    continue;
                }
            }
            CComponentHandle<CR15NetDamageableCS> hdamage;
            hdamage.Find(space, guid, CSymbol64{-1});
            if (hdamage.IsValid()) {
                CR15NetDamageableCS* damageable = hdamage.System();
                SCompactPoolHandle dh = hdamage.Handle();
                const SR15NetDamageableCI& dci = damageable->m_components[damageable->m_handleMap[dh.index].index];
                if ((dci.flags & 4) && !((*damageable->m_props)[dci.dataidx].flags & 0x40)) {
                    continue;
                }
            }
            unsigned short alignment = m_netGame->Alignment(holders[h]);
            if (alignment == 1) {
                ++attackers;
            } else if (alignment == 0) {
                ++defenders;
            }
        }

        uint8_t numAttackers = ci.spoofedAttackers + attackers;
        uint8_t numDefenders = ci.spoofedDefenders + defenders;
        float current = ci.speed;
        SR15NetPayloadCD::SProperties& p = props[dataidx];
        if (numAttackers != ci.attackers || ci.defenders != numDefenders) {
            ci.flags |= 0x20;
            ci.attackers = numAttackers;
            ci.defenders = numDefenders;
            SendEventGlobal(this, Symbol(DAT_032cfc4e), handle, 1);
        }

        float scale = ci.speedScale;
        float target;
        float accel;
        uint32_t flags = ci.flags;
        if (flags & 2) {
            target = ci.overrideSpeed;
            ci.idleTime = 0.0f;
            current = target;
        } else if ((flags & 1) || (numAttackers != 0 & numDefenders != 0) || gameState.value != mainLoop.value) {
            ci.idleTime = 0.0f;
            target = 0.0f;
            current = target;
        } else if (numAttackers == 0) {
            target = 0.0f;
            ci.idleTime += dt;
            if ((flags & 4) || AtCheckPoint(m_trackMover, ci.trackMover)) {
                current = target;
            } else if (numDefenders != 0 || ci.idleTime > p.idleTime) {
                target = -(scale * (ci.reverseSpeed + static_cast<float>(numDefenders) * ci.reverseSpeedPerDefender));
            } else {
                current = target;
            }
        } else {
            uint32_t index = static_cast<uint16_t>(numAttackers - 1);
            if (index > 3) {
                index = 3;
            }
            target = ci.claimSpeeds[index] * scale;
            ci.idleTime = 0.0f;
        }
        accel = p.acceleration * dt;
        float speed = current > target ? Max(current - accel, target) : Min(current + accel, target);
        ci.speed = speed;

        float moving = m_components[m_handleMap[handleIndex].index].speed;
        CSymbol64 direction = 4.76837158e-07f < Abs(moving) ? (0.0f <= moving ? Symbol(DAT_032cbba8) : Symbol(DAT_032cbbc0))
                                                            : Symbol(DAT_032cbb92);
        int8_t dir;
        if (direction.value == Symbol(DAT_032cbbc0).value) {
            dir = -1;
        } else {
            dir = direction.value != Symbol(DAT_032cbb92).value;
        }
        if (dir != ci.direction) {
            ci.flags |= 0x20;
            ci.direction = dir;
        }

        if (!(speed >= 0.0f) && (p.flags & 0x20)) {
            speed = p.reverseScale * speed;
        }
        m_trackMover->m_components[m_trackMover->m_handleMap[ci.trackMover].index].speed = speed;

        if (ci.flags & 0x20) {
            SR15NetPayloadUpdateMiscStateReliable msg;
            msg.payload = m_netActors->m_ids[m_netActors->m_handleMap[ci.netActor].index];
            msg.attackers = ci.attackers - ci.spoofedAttackers;
            msg.defenders = ci.defenders - ci.spoofedDefenders;
            msg.direction = ci.direction;
            msg.flags = ci.flags & 0x1f;
            m_netGame->Broadcast(msg, nullptr, 0, SPeer::kAllPeers, CBroadcaster::kReliable);
            ci.flags &= ~0x20u;
        }
    }
}

}  // namespace NRadGame
}  // namespace NRadEngine
