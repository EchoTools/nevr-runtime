// Provenance: nevr-giveyouup at 43e7693398, src/reconstruction/r15/cr15_net_heal_bubble_cs_update_active_heal_bubble.cpp.
// Grade: REVIEW, not proven (the source header: check-source strict 0.685, masked 0.7077). Ruling: nevr-pm J420 (standing).
// Placed beside the medigun component (seam S45, R4). The text below is the source's except at the OVERCHARGE link cone's call site
// (ConeAllows at the radius test): that call is a departure written as debt under ADR 0051 rule 5 in the commit that adds it, and
// the grade measures the source text, not this tree.
// NRadEngine::NRadGame::CR15NetHealBubbleCS::UpdateActiveHealBubble
// Quest libr15.so VA 0x22572cc (file vaddr 0x21572cc, 4940 bytes, 1235 instructions); PC echovr.exe VA 0x140d6d1d0
// (RVA 0xd6d1d0, 5251 bytes).
// Twin identification: certain. The reference exports
// _ZN10NRadEngine8NRadGame19CR15NetHealBubbleCS22UpdateActiveHealBubbleENS_18SCompactPoolHandleEf at file vaddr
// 0x21572cc. Update (Quest 0x225a0e8, call site 0x225a338 through thunk 0x100e7d0) calls it per active bubble exactly
// as PC Update 0x140d66310 calls 0x140d6d1d0, and the callee sets match: FindAllTargetsOfTeam (PC 0x140cde8d0), four
// balance-settings Boolean reads, four StaticRaycastOccluded (PC 0x1405139d0), SetTargetInsideBubble /
// SetTargetOutsideBubble. It is not inlined. PC's code cave at RVA 0xd6dcc6 (the radius/link test) is the Quest
// `distsq >= healradius^2` branch below.
// Verdict: REVIEW (not proven). check-source (with -reference libr15.so, check 9): strict 0.685, masked 0.7077;
// 1235 instructions on both sides, frame 0x4f0 on both; listdiff 113 places, 373/373 instructions involved. One
// finding, soft:
//   loop: not proven: the two frames differ where a stack address has left the function, before loop L1
// The frames differ in spill choice (below) and one 8-byte vs 2+2+4-byte default-init store, which the loop prover
// compares slot by slot. Remaining listdiff hunks, all behaviour-neutral:
//   - register permutation (`this` in x19 here, x20 in the original) and the rematerialised `mov #0x6c0` stride;
//   - spill choice: the original keeps one balance Boolean at [sp,#0xd0] and a flag at [sp,#8], ours at [sp,#12]
//     and [sp,#208];
//   - the default CComponentHandle<CR15NetDamageableCS> stores index/generation/lock as one 8-byte store here, three
//     stores in the original (same bytes; moving the defaults into SCompactPoolHandle changes nothing);
//   - block placement of the four inlined balance-table binary searches: the original lays out the search and the
//     found entry as fall-through, ours places the found entries at the end. It follows branch weights (a
//     __builtin_expect diagnostic moved the layout, 99 places but 508 instructions involved, and was removed); the
//     compare order is canonicalised, so source order does not move it;
//   - SLP vectorisation of y/z in the squared distance (the original was built with backend fp-contract=fast;
//     `#pragma clang fp contract(fast)` vectorises without the fmadd), scheduling of hoisted loop invariants, and
//     commutative fmul/fadd operand order.
// Behaviour fixed on the way: the heal lerp tests `!(currenttimer >= timetomaxheal)` (b.ge, ordered), as the original
// does; an earlier `<` form compiled to b.pl and differed on NaN.
// Techniques: #pragma STDC FP_CONTRACT ON (the original fuses x*x + yy and the lerp min - t*min + t); one hidden
// merged-globals struct DAT_038af764 for the balance lock/table, settings key and raycast flags (the original
// addresses them from one GlobalMerge base); SActorGUID and CTransfQ value constructors (load order); FindHandle and
// ActorTransform helpers returning prvalues (alloca lifetimes, frame 0x4f0); AddCurrentShieldMT helper (the handle
// argument becomes a zext, not an and/orr coercion temp); CComponentHandle copy constructor copying the head as one
// struct then the tail field by field (the original's q,q,x then ldur/stur q copy); pool lookups as
// `uint16_t slot = handlemap[i].slot; return data[slot];`. No volatile, no asm labels.
#pragma STDC FP_CONTRACT ON
#include <cstdint>
#include <cstddef>
#include <cstring>

namespace NRadEngine {

struct CSymbol64 {
    int64_t value;
};

struct SActor {
    uint16_t index;
    uint16_t generation;
    uint16_t uid;
    uint16_t pad;
};

struct SActorGUID {
    SActorGUID() = default;
    SActorGUID(CSymbol64 gs, SActor a) : gamespace(gs), actor(a) {}
    CSymbol64 gamespace;
    SActor actor;
};

struct SComponentGUID {
    CSymbol64 gamespace;
    SActor actor;
    CSymbol64 component;
};

struct SCompactPoolHandle {
    uint16_t index;
    uint16_t generation;
    uint16_t Index() const { return index; }
};

struct C3Vector {
    float x, y, z;
};

static inline C3Vector operator-(const C3Vector& a, const C3Vector& b)
{
    C3Vector r;
    r.x = a.x - b.x;
    r.y = a.y - b.y;
    r.z = a.z - b.z;
    return r;
}

static inline float SquaredMag(const C3Vector& v)
{
    float yy = v.y * v.y;
    float zz = v.z * v.z;
    float sum = v.x * v.x + yy;
    return sum + zz;
}

struct CQuaternion {
    float x, y, z, w;
};

struct CTransfQ {
    CTransfQ() = default;
    CTransfQ(CQuaternion r, const C3Vector& p, float s) : rotation(r), position(p), scale(s) {}
    CQuaternion rotation;
    C3Vector position;
    float scale;
};

class CAllocator;

class CMemoryContext {
public:
    static CAllocator* CurrentPtr() noexcept;
};

class CMemBlock {
public:
    CMemBlock(unsigned long long size, unsigned long long align, CAllocator* allocator) noexcept;
    ~CMemBlock() noexcept;
    void Detach() noexcept;

    void* m_data;
    uint8_t pad08[0x14];
    uint8_t m_flags;
    uint8_t pad1d[3];
};

template <typename T>
class CTable : public CMemBlock {
public:
    CTable() noexcept : CMemBlock(0, 0, CMemoryContext::CurrentPtr())
    {
        m_count = 0;
        m_reserved = 0;
        m_growth = 0x20;
    }
    ~CTable() noexcept
    {
        if (m_flags & 6)
            Detach();
    }
    T* Data() const { return static_cast<T*>(m_data); }

    uint64_t m_growth;
    uint64_t m_reserved;
    uint64_t m_count;
};

class CncaGameSpaceMT {
};

class CDeferredMethodQueue {
public:
    template <class R, class C, class A, class B, class D>
    struct SFunctor3 {
        C* object;
        R (C::*method)(A, B, D);
        A a;
        B b;
        D d;
        static void InvokeMethod(CDeferredMethodQueue& queue, char* data) noexcept;
    };
    template <class F>
    F* QueueFunctor(void (*invoke)(CDeferredMethodQueue&, char*)) noexcept;
};

namespace NRadGame {
class CR15Game;
}

class CncaGameSpace : public CncaGameSpaceMT {
public:
    CncaGameSpaceMT* GameSpaceMT(CSymbol64 name) const noexcept;
    int StaticRaycastOccluded(const C3Vector& a, const C3Vector& b) const noexcept;
    void SendEventGlobal(CSymbol64 event, const void* data, unsigned long long size, CSymbol64 type,
                         unsigned int flags) noexcept;

    uint8_t pad00[0x08];
    NRadGame::CR15Game* game;          // +0x08
    uint8_t pad10[0x58 - 0x10];
    CSymbol64 id;                      // +0x58
    uint8_t pad60[0x170 - 0x60];
    CDeferredMethodQueue deferred;     // +0x170
    uint8_t pad171[0x368 - 0x171];
    uint32_t mainthread;               // +0x368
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
    // A virtual call from this Quest numbering would reach a different PC function: PC's IsComponentValid is slot 0x1c8 (FACT,
    // heal_bubble_update_targets.h: CALL [RAX+0x1c8] at 0x140d664e9), eight bytes below the Quest slot this class declares. The other PC
    // slots are that numbering's eight bytes lower (not checked on PC; the install reads them). The three the body calls are non-virtual
    // here, and the PC binding reaches the object's PC slot itself; the Quest slot numbering is not used for them.
    int IsComponentValid(SCompactPoolHandle h) const noexcept;
    void ComponentGUID();
    void ComponentID();
    SActor ComponentOwner(SCompactPoolHandle h) const noexcept;
    SActorGUID ComponentOwnerGUID(SCompactPoolHandle h) const noexcept;
};

// One entry of a compact pool's sparse handle map.
struct SHandleEntry {
    uint16_t slot;
    uint16_t generation;
};

template <typename T>
class CComponentHandle {
public:
    CComponentHandle() noexcept {}
    CComponentHandle(CncaGameSpaceMT* gs, const SActorGUID& guid, CSymbol64 name) noexcept;
    CComponentHandle(const CComponentHandle& o) noexcept
    {
        m_head = o.m_head;
        m_tail.a = o.m_tail.a;
        m_tail.b = o.m_tail.b;
        m_tail.c = o.m_tail.c;
        m_tail.system = o.m_tail.system;
        m_handle = o.m_handle;
        m_lock = 0;
    }

    void Find(CncaGameSpaceMT* gs, const SActorGUID& guid, CSymbol64 name) noexcept;
    void RefreshCache() const noexcept;

    T* System() const
    {
        RefreshCache();
        return static_cast<T*>(m_tail.system);
    }

    SCompactPoolHandle Handle() const
    {
        RefreshCache();
        return m_handle;
    }

    const SCompactPoolHandle& HandleRef() const
    {
        RefreshCache();
        return m_handle;
    }

    bool Valid() const
    {
        T* cs = System();
        return cs != nullptr && m_head.space != nullptr && cs->IsComponentValid(Handle()) != 0;
    }

    struct SHead {
        void* space = nullptr;
        int64_t name = -1;
        int64_t owner = -1;
        SActor actor = {0xffff, 0xffff, 0xffff, 0};
        uint64_t component = 0xffff;
    };
    struct STail {
        int64_t a = -1;
        int64_t b = -1;
        int64_t c = -1;
        void* system;
    };

    SHead m_head;
    STail m_tail;
    SCompactPoolHandle m_handle = {0xffff, 0};
    uint32_t m_lock = 0;
};

struct CPhBody {
    uint8_t pad000[0x8f8];
    C3Vector position;      // +0x8f8
    uint8_t pad904[0xb38 - 0x904];
    float scale;            // +0xb38
    uint8_t padb3c[0xbd0 - 0xb3c];
    CQuaternion rotation;   // +0xbd0

    CTransfQ Frame() const
    {
        return CTransfQ(rotation, position, scale);
    }
};

class CPhTarget {
public:
    CPhBody* ResolveBody() const noexcept;
    uint8_t raw[0x18];
};

class CPhysicsCS : public CComponentSystem {
public:
    CPhTarget PrimaryBody(SCompactPoolHandle h) const noexcept;
};

class CTransformCS : public CComponentSystem {
public:
    CTransfQ ComputeLocalToWorldTransfQ(SCompactPoolHandle h) const noexcept;
};

struct STeamCI {
    uint32_t pad;
    uint32_t flags;
    uint32_t pad8;
};

class CTeamCS : public CComponentSystem {
public:
    uint8_t pad08[0xd0 - 0x08];
    SHandleEntry* m_handlemap;   // +0xd0
    uint8_t padd8[0x100 - 0xd8];
    STeamCI* m_data;             // +0x100
};

class CJson {
public:
    int Boolean(CSymbol64 name, unsigned int def) const noexcept;
};

class CJsonConfigCS {
public:
    static CJson* Json(CSymbol64 name) noexcept;
};

extern const uint64_t kR14CombatHealBubbleStackingEnable;

namespace NRadGame {

struct SR15NetUserId {
    uint32_t value;
    static const SR15NetUserId kInvalid;
};

struct SR15NetPlayerHealedEvent {
    SR15NetUserId healedid;
    SR15NetUserId healerid;
    float healamt;
    uint32_t pad;
};

struct SR15NetPlayerStoppedHealingEvent {
    SR15NetUserId healedid;
    SR15NetUserId healerid;
    uint32_t clearall;
    uint32_t pad;
};

struct SR15NetPlayerInfo {
    uint8_t pad00[0x1c];
    C3Vector position;           // +0x1c
    uint8_t pad28[0x74 - 0x28];
};

class CR15NetGame {
public:
    SR15NetUserId UserIdFromNetId(unsigned long long netid) noexcept;

    uint8_t pad00[0x138];
    SHandleEntry m_userslots[16];        // +0x138
    uint8_t pad178[0x2da0 - 0x178];
    const uint64_t* m_flags;             // +0x2da0
    uint8_t pad2da8[0x63fd8 - 0x2da8];
    SR15NetPlayerInfo m_players[16];     // +0x63fd8
};

class CR15Game {
public:
    CR15NetGame* NetGameMT() const noexcept;
};

struct SR15NetActorCI {
    uint64_t pad;
    uint64_t netid;
    uint64_t pad10;
};

class CR15NetActorCS : public CComponentSystem {
public:
    uint8_t pad08[0xc8 - 0x08];
    SHandleEntry* m_handlemap;   // +0xc8
    uint8_t padd0[0xf8 - 0xd0];
    SR15NetActorCI* m_data;      // +0xf8
};

class CR15NetPropertyModifiersCS : public CComponentSystem {
public:
    static const CSymbol64 kHealModifier;
    float Value(SCompactPoolHandle h, CSymbol64 name, float def) noexcept;
};

struct SR15NetDamageableCD {
    struct SProperties {
        uint8_t pad00[0x20];
        float maxshield;             // +0x20
        uint8_t pad24[0x38 - 0x24];
    };
};

struct SR15NetDamageableCI {
    uint16_t dataidx;
    uint8_t pad02[6];
    SCompactPoolHandle hxform;   // +0x08
    SCompactPoolHandle hphys;    // +0x0c
    uint8_t pad10[0x0c];
    float currentshield;         // +0x1c
    uint8_t pad20[0xb8 - 0x20];
};

class CR15NetDamageableCS : public CComponentSystem {
public:
    void AddCurrentShield(SCompactPoolHandle h, float amount, SR15NetUserId healer) noexcept;

    uint8_t pad08[0x80 - 0x08];
    CncaGameSpace* m_gamespace;                  // +0x80
    uint8_t pad88[0xc0 - 0x88];
    SR15NetDamageableCD::SProperties** m_props;  // +0xc0
    uint8_t padc8[0xd0 - 0xc8];
    SHandleEntry* m_handlemap;                   // +0xd0
    uint8_t padd8[0x100 - 0xd8];
    SR15NetDamageableCI* m_data;                 // +0x100
    uint8_t pad108[0x138 - 0x108];
    CTransformCS* m_transformcs;                 // +0x138
    CPhysicsCS* m_physicscs;                     // +0x140
};

struct SR15NetEnteredBubbleEntry {
    uint32_t flags;
    uint8_t pad04[0x1c];
};

struct SR15NetHealBubbleTargetCI {
    SR15NetEnteredBubbleEntry enteredbubbles[10];
    uint32_t count;               // +0x140
    uint8_t pad144[0x158 - 0x144];
    uint64_t healedthisframe;     // +0x158
};

class CR15NetHealBubbleTargetCS : public CComponentSystem {
public:
    static void FindAllTargetsOfTeam(CTable<SComponentGUID>& targets, unsigned short teamid, CncaGameSpaceMT* gs,
                                     CSymbol64 component) noexcept;

    SR15NetHealBubbleTargetCI& Get(SCompactPoolHandle h) const
    {
        uint16_t slot = m_handlemap[h.Index()].slot;
        return m_data[slot];
    }

    uint8_t pad08[0xc8 - 0x08];
    SHandleEntry* m_handlemap;    // +0xc8
    uint8_t padd0[0xf8 - 0xd0];
    SR15NetHealBubbleTargetCI* m_data;   // +0xf8
};

struct SR15NetHealBubbleCD {
    struct SProperties {
        uint8_t pad00[0x30];
        CSymbol64 targetcomponent;   // +0x30
        uint8_t pad38[0x48 - 0x38];
    };
};

struct SLocalHandle {
    CComponentSystem* cs;
    SCompactPoolHandle handle;
    uint32_t pad;
};

struct SR15NetHealBubbleCI {
    SLocalHandle hphys;           // +0x00
    SLocalHandle hnetactor;       // +0x10
    SLocalHandle hbubbledmg;      // +0x20
    float healamount;             // +0x30
    float healduration;           // +0x34
    float healradius;             // +0x38
    float selfhealmult;           // +0x3c
    float maxhealamount;          // +0x40
    float totalamounthealed;      // +0x44
    float minhealamount;          // +0x48
    float timetomaxheal;          // +0x4c
    float currenttimer;           // +0x50
    uint32_t status;              // +0x54
    uint8_t pad58[0x662 - 0x58];
    uint16_t dataidx;             // +0x662
    uint16_t onlyhealedself;      // +0x664
    uint16_t playershealed;       // +0x666
    uint8_t pad668[0x674 - 0x668];
    SR15NetUserId currentteammateshealingids[16];   // +0x674
    uint32_t numteammateshealing;                   // +0x6b4
    uint8_t pad6b8[0x6c0 - 0x6b8];
};
static_assert(sizeof(SR15NetHealBubbleCI) == 0x6c0, "CI stride");

class CR15NetHealBubbleCS : public CComponentSystem {
public:
    void UpdateActiveHealBubble(SCompactPoolHandle hhealbubble, float dt);
    void SetTargetInsideBubble(SCompactPoolHandle hhealbubble, CComponentHandle<CR15NetHealBubbleTargetCS> htarget,
                               const C3Vector& position, unsigned int self) noexcept;
    void SetTargetOutsideBubble(SCompactPoolHandle hhealbubble,
                                CComponentHandle<CR15NetHealBubbleTargetCS> htarget) noexcept;

    SR15NetHealBubbleCI& Get(SCompactPoolHandle h) const
    {
        uint16_t slot = m_handlemap[h.Index()].slot;
        return m_data[slot];
    }

    uint8_t pad08[0x80 - 0x08];
    CncaGameSpace* m_gamespace;                 // +0x80
    uint8_t pad88[0xb8 - 0x88];
    SR15NetHealBubbleCD::SProperties** m_datatable;   // +0xb8
    uint8_t padc0[0xc8 - 0xc0];
    SHandleEntry* m_handlemap;                  // +0xc8
    uint8_t padd0[0xf8 - 0xd0];
    SR15NetHealBubbleCI* m_data;                // +0xf8
    uint8_t pad100[0x138 - 0x100];
    uint32_t m_uniquehealingonly;               // +0x138
};

} // namespace NRadGame
} // namespace NRadEngine

#pragma GCC visibility push(hidden)
extern const char DAT_02cb19da[];
extern const char DAT_02cb1a03[];
struct SBalanceEntry {
    int64_t key;
    uint64_t value;
    uint64_t reserved;
};
struct SBalanceTable {
    SBalanceEntry* entries;
    unsigned char pad08[0x28];
    uint64_t count;
};
// The statics this function reads sit in one merged block at 0x38af764 (LLVM GlobalMerge), and the original
// addresses them all from that base: the balance-settings lock (+0), its table (+0xfc, 0x38af860), the settings
// key (+0x274, 0x38af9d8) and the four occlusion-test flag names (+0x27c.., 0x38af9e0..0x38af9f8).
#pragma pack(push, 4)
struct SHealBubbleStatics {
    uint32_t balancelock;                      // 0x38af764
    unsigned char pad004[0xfc - 0x4];
    SBalanceTable* balancetable;               // 0x38af860
    unsigned char pad104[0x274 - 0x104];
    NRadEngine::CSymbol64 settingskey;         // 0x38af9d8
    NRadEngine::CSymbol64 occlusionflags[4];   // 0x38af9e0, 0x38af9e8, 0x38af9f0, 0x38af9f8
};
#pragma pack(pop)
extern SHealBubbleStatics DAT_038af764;
#pragma GCC visibility pop

namespace NRadEngine {
namespace NRadGame {

static inline CSymbol64 Symbol(const char* p)
{
    return *reinterpret_cast<const CSymbol64*>(reinterpret_cast<uintptr_t>(p) & ~static_cast<uintptr_t>(7));
}

// CR15NetBalanceSettingsCS::Json, inlined.
static inline CJson* BalanceJson(CSymbol64 symbol)
{
    int64_t key = symbol.value;
    if (DAT_038af764.balancelock == 0) {
        SBalanceTable* tbl = DAT_038af764.balancetable;
        if (tbl != nullptr) {
            uint64_t count = tbl->count;
            if (count != 0) {
                uint64_t lo = 0;
                uint64_t hi = count;
                do {
                    uint64_t mid = lo + ((hi - lo) >> 1);
                    SBalanceEntry* e = &tbl->entries[mid];
                    int64_t k = e->key;
                    if (k <= key) {
                        if (key <= k)
                            return reinterpret_cast<CJson*>(&e->value);
                        lo = mid + 1;
                        mid = hi;
                    }
                    hi = mid;
                } while (lo < hi);
            }
        }
    }
    return CJsonConfigCS::Json(symbol);
}

static inline int BalanceBoolean(CSymbol64 name)
{
    CJson* json = BalanceJson(DAT_038af764.settingskey);
    if (json == nullptr)
        return 0;
    return json->Boolean(name, 0);
}

static inline bool IsAuthority(const CR15NetGame& net)
{
    uint64_t flags = *net.m_flags;
    return ((flags >> 1) & 1) != 0 || (((flags >> 2) & 1) == 0 && ((flags >> 6) & 1) != 0);
}

static inline const SR15NetPlayerInfo* NetPlayerInfo(const CR15NetGame& net, SR15NetUserId id)
{
    uint32_t generation = id.value >> 16;
    if (generation != 0xffff && (id.value & 0xfff0) == 0 &&
        generation == net.m_userslots[id.value & 0xffff].generation) {
        uint16_t slot = net.m_userslots[id.value & 0xffff].slot;
        if (slot != 0xffff)
            return &net.m_players[slot];
    }
    return nullptr;
}

static inline int64_t CompareSimple(int64_t a, int64_t b)
{
    return (int64_t)(a > b) - (int64_t)(b > a);
}

static inline int64_t CompareSimple(uint16_t a, uint16_t b)
{
    return (int64_t)(a > b) - (int64_t)(b > a);
}

static inline int64_t Compare(const SActorGUID& a, const SActorGUID& b)
{
    int64_t c = CompareSimple(a.gamespace.value, b.gamespace.value);
    if (c == 0) {
        c = CompareSimple(a.actor.index, b.actor.index);
        if (c == 0) {
            c = CompareSimple(a.actor.generation, b.actor.generation);
            if (c == 0)
                c = CompareSimple(a.actor.uid, b.actor.uid);
        }
    }
    return c;
}

static inline uint16_t TeamId(const CComponentHandle<CTeamCS>& hteam)
{
    CTeamCS* cs = hteam.System();
    SCompactPoolHandle h = hteam.Handle();
    uint16_t slot = cs->m_handlemap[h.Index()].slot;
    uint32_t flags = cs->m_data[slot].flags;
    if (flags != 0xffffffff) {
        if (flags & 1)
            return 0;
        if (flags & 2)
            return 1;
    }
    return 0xffff;
}

static inline bool ValidIndex(SCompactPoolHandle h) { return h.Index() != 0xffff; }

static inline uint64_t NetId(const CComponentHandle<CR15NetActorCS>& hactor)
{
    CR15NetActorCS* cs = hactor.System();
    const SCompactPoolHandle& h = hactor.HandleRef();
    uint64_t netid = ~0ull;
    if (ValidIndex(h)) {
        uint16_t slot = cs->m_handlemap[h.index].slot;
        netid = cs->m_data[slot].netid;
    }
    return netid;
}

static inline CPhBody* BubbleBody(const SR15NetHealBubbleCI& ci)
{
    CPhTarget target = static_cast<CPhysicsCS*>(ci.hphys.cs)->PrimaryBody(ci.hphys.handle);
    return target.ResolveBody();
}

// The handle's generation is the high 16 bits (SCompactPoolHandle).
inline constexpr std::uint32_t kHandleGenerationShift = 16;

// The OVERCHARGE link cone's decision at the radius test (combat/overcharge/cone_edge.h), supplied by the PC binding. True keeps
// the target in the bubble; false puts it outside, where the game's radius test drops it. The binding sends a link or an unlink
// when the target's sent state changes. DEPARTURE (ADR 0051 rule 5): the body is REVIEW grade, and this call is not part of the
// reconstruction the grade measures.
bool ConeAllows(const SR15NetHealBubbleCI& ci, const CTransfQ& owner, CR15NetDamageableCS* target, std::uint32_t targetHandle,
                const C3Vector& targetPosition);

// Runs AddCurrentShield now on the main thread, otherwise queues it on the game space's deferred method queue.
static inline void AddCurrentShieldMT(CR15NetDamageableCS* cs, SCompactPoolHandle h, float amount, SR15NetUserId id)
{
    if (cs->m_gamespace->mainthread != 0) {
        cs->AddCurrentShield(h, amount, id);
    } else {
        typedef CDeferredMethodQueue::SFunctor3<void, CR15NetDamageableCS, SCompactPoolHandle, float, SR15NetUserId>
            SFunctor;
        SFunctor* f = cs->m_gamespace->deferred.QueueFunctor<SFunctor>(&SFunctor::InvokeMethod);
        f->object = cs;
        f->method = &CR15NetDamageableCS::AddCurrentShield;
        f->a = h;
        f->b = amount;
        f->d = id;
    }
}

template <typename T>
static inline CComponentHandle<T> FindHandle(CncaGameSpaceMT* gs, const SActorGUID& guid, CSymbol64 name)
{
    CComponentHandle<T> h;
    h.Find(gs, guid, name);
    return h;
}

static inline CTransfQ ActorTransform(CR15NetDamageableCS* cs, const SR15NetDamageableCI& dci)
{
    CPhTarget phtarget = cs->m_physicscs->PrimaryBody(dci.hphys);
    CPhBody* body = phtarget.ResolveBody();
    if (body != nullptr)
        return body->Frame();
    return cs->m_transformcs->ComputeLocalToWorldTransfQ(dci.hxform);
}

static inline void RemoveHealingTeammate(CR15NetHealBubbleCS* self, SCompactPoolHandle h, SR15NetUserId id)
{
    SR15NetHealBubbleCI& ci = self->Get(h);
    for (uint64_t i = 0; i < ci.numteammateshealing; ++i) {
        if (ci.currentteammateshealingids[i].value == id.value) {
            uint32_t last = ci.numteammateshealing - 1;
            for (; i < last; ++i) {
                ci.currentteammateshealingids[i] = ci.currentteammateshealingids[i + 1];
                last = ci.numteammateshealing - 1;
            }
            ci.numteammateshealing = last;
            return;
        }
    }
}

static inline void AddHealingTeammate(CR15NetHealBubbleCS* self, SCompactPoolHandle h, SR15NetUserId id)
{
    SR15NetHealBubbleCI& ci = self->Get(h);
    uint32_t n = ci.numteammateshealing;
    for (uint64_t i = 0; i < n; ++i) {
        if (ci.currentteammateshealingids[i].value == id.value)
            return;
    }
    if (n == 16)
        return;
    ci.numteammateshealing = n + 1;
    ci.currentteammateshealingids[n] = id;
}

void CR15NetHealBubbleCS::UpdateActiveHealBubble(SCompactPoolHandle hhealbubble, float dt)
{
    CR15NetGame& net = *m_gamespace->game->NetGameMT();
    SR15NetHealBubbleCI& ci = Get(hhealbubble);
    const SR15NetHealBubbleCD::SProperties& cd = *(const SR15NetHealBubbleCD::SProperties*)((const char*)*m_datatable + (uint64_t)ci.dataidx * sizeof(SR15NetHealBubbleCD::SProperties));
    CPhBody* ownerbody = BubbleBody(ci);
    C3Vector areacenter = ownerbody != nullptr ? ownerbody->position : C3Vector{0.0f, 0.0f, 0.0f};
    const CTransfQ ownerframe = ownerbody != nullptr ? ownerbody->Frame() : CTransfQ{};
    SActorGUID bubbleactor(m_gamespace->id, ComponentOwner(hhealbubble));

    CComponentHandle<CTeamCS> hteam = FindHandle<CTeamCS>(m_gamespace, bubbleactor, CSymbol64{-1});
    uint16_t bubbleteamid = TeamId(hteam);

    CComponentHandle<CR15NetActorCS> hbubbleactor(m_gamespace, bubbleactor, CSymbol64{-1});
    SR15NetUserId bubbleuserid = net.UserIdFromNetId(NetId(hbubbleactor));

    CTable<SComponentGUID> targets;
    CR15NetHealBubbleTargetCS::FindAllTargetsOfTeam(targets, bubbleteamid, m_gamespace, cd.targetcomponent);

    for (uint64_t i = 0; i < targets.m_count; ++i) {
        SComponentGUID target = targets.Data()[i];
        CncaGameSpaceMT* gs = m_gamespace->GameSpaceMT(target.gamespace);
        SActorGUID actorguid = {target.gamespace, target.actor};

        CComponentHandle<CR15NetDamageableCS> userdmg = FindHandle<CR15NetDamageableCS>(gs, actorguid, CSymbol64{-1});
        CComponentHandle<CR15NetHealBubbleTargetCS> healtarget(gs, actorguid, target.component);
        CComponentHandle<CR15NetPropertyModifiersCS> hmod(gs, actorguid, CSymbol64{-1});

        if (m_uniquehealingonly != 0 && healtarget.System()->Get(healtarget.Handle()).healedthisframe != 0)
            continue;

        CComponentHandle<CR15NetHealBubbleCS> hotherbubble(
            gs, healtarget.System()->ComponentOwnerGUID(healtarget.Handle()), CSymbol64{-1});
        if (m_uniquehealingonly != 0 && hotherbubble.Valid() &&
            hotherbubble.System()->Get(hotherbubble.Handle()).status == 1) {
            if (gs != m_gamespace)
                continue;
            SCompactPoolHandle other = hotherbubble.Handle();
            if (other.index != hhealbubble.index || other.generation != hhealbubble.generation)
                continue;
        }

        CComponentHandle<CR15NetActorCS> useractor(gs, actorguid, CSymbol64{-1});
        SR15NetUserId userid = net.UserIdFromNetId(NetId(useractor));

        float healmod = 1.0f;
        if (hmod.Valid())
            healmod = hmod.System()->Value(hmod.Handle(), CR15NetPropertyModifiersCS::kHealModifier, 1.0f);

        if (!userdmg.Valid() || !healtarget.Valid())
            continue;

        CR15NetDamageableCS* damagablecs = userdmg.System();
        SCompactPoolHandle damagablecomp = userdmg.Handle();
        const SR15NetDamageableCI& dci = damagablecs->m_data[damagablecs->m_handlemap[damagablecomp.Index()].slot];
        CTransfQ usertrans = ActorTransform(damagablecs, dci);
        C3Vector userpos = usertrans.position;

        float distsq = SquaredMag(userpos - areacenter);
        // The cone is asked for every target, as the removed ConeFilter was at this site: a target already linked that leaves the
        // radius in one frame (a teleport, a respawn) still gets its unlink, and the radius test then drops it.
        const std::uint32_t targetHandle = static_cast<std::uint32_t>(damagablecomp.index) |
                                           (static_cast<std::uint32_t>(damagablecomp.generation) << kHandleGenerationShift);
        const bool coneok = ConeAllows(ci, ownerframe, damagablecs, targetHandle, userpos);
        bool inbubble = !(distsq >= ci.healradius * ci.healradius) && coneok;
        if (inbubble) {
        unsigned int self = Compare(actorguid, bubbleactor) == 0;
        float healamt = ci.healamount;
        if (self)
            healamt = ci.selfhealmult * healamt;
        if (ci.healduration > 4.7683716e-07f)
            healamt = healamt * dt / ci.healduration;
        healamt = healamt * healmod;
        if (ci.timetomaxheal > 0.0f && !(ci.currenttimer >= ci.timetomaxheal)) {
            float t = ci.currenttimer / ci.timetomaxheal;
            healamt = (ci.minhealamount - t * ci.minhealamount + t) * healamt;
        }

        if (__builtin_fabsf(healmod) > 4.7683716e-07f)
            SetTargetInsideBubble(hhealbubble, healtarget, userpos, self);
        else
            SetTargetOutsideBubble(hhealbubble, healtarget);

        if (!IsAuthority(net))
            continue;
        if (ci.maxhealamount > 0.0f && ci.totalamounthealed >= ci.maxhealamount)
            continue;

        const SR15NetDamageableCI& userci = damagablecs->m_data[damagablecs->m_handlemap[damagablecomp.Index()].slot];
        const SR15NetDamageableCD::SProperties& usercd = (*damagablecs->m_props)[userci.dataidx];
        if (userci.currentshield + 9.536743e-07f >= usercd.maxshield) {
            if (SR15NetUserId::kInvalid.value == userid.value || SR15NetUserId::kInvalid.value == bubbleuserid.value)
                continue;
            AddHealingTeammate(this, hhealbubble, userid);
            SR15NetPlayerHealedEvent healevt = {userid, bubbleuserid, 0.0f, 0};
            m_gamespace->SendEventGlobal(Symbol(DAT_02cb19da), &healevt, sizeof(healevt), CSymbol64{-1}, 1);
            continue;
        }

        int b1 = BalanceBoolean(DAT_038af764.occlusionflags[0]);
        int b2 = BalanceBoolean(DAT_038af764.occlusionflags[1]);
        int b3 = BalanceBoolean(DAT_038af764.occlusionflags[2]);
        int b4 = BalanceBoolean(DAT_038af764.occlusionflags[3]);
        const SR15NetPlayerInfo* healer = NetPlayerInfo(net, bubbleuserid);
        const SR15NetPlayerInfo* healed = NetPlayerInfo(net, userid);
        int occluded = (b1 && b2 && b3 && b4) ? 1 : 0;
        C3Vector healerpos = healer != nullptr ? healer->position : C3Vector{0.0f, 0.0f, 0.0f};
        C3Vector healedpos = healed != nullptr ? healed->position : C3Vector{0.0f, 0.0f, 0.0f};
        if (b1 && occluded)
            occluded = m_gamespace->StaticRaycastOccluded(healerpos, healedpos);
        if (b2 && occluded)
            occluded = m_gamespace->StaticRaycastOccluded(healerpos, userpos);
        if (b3 && occluded)
            occluded = m_gamespace->StaticRaycastOccluded(areacenter, healedpos);
        if (b4 && occluded)
            occluded = m_gamespace->StaticRaycastOccluded(areacenter, userpos);
        if (occluded)
            continue;

        if (kR14CombatHealBubbleStackingEnable == 0 && m_uniquehealingonly == 0) {
            const SR15NetHealBubbleTargetCI& tci = healtarget.System()->Get(healtarget.Handle());
            uint64_t n = tci.count;
            if (n != 0) {
                uint64_t numunpaused = 0;
                for (uint64_t k = 0; k < n; ++k)
                    numunpaused += tci.enteredbubbles[k].flags & 1;
                if (numunpaused > 1)
                    healamt = healamt / (float)numunpaused;
            }
        }

        if (SR15NetUserId::kInvalid.value == userid.value || SR15NetUserId::kInvalid.value == bubbleuserid.value)
            continue;

        AddCurrentShieldMT(damagablecs, damagablecomp, healamt, bubbleuserid);
        healtarget.System()->Get(healtarget.Handle()).healedthisframe++;
        AddHealingTeammate(this, hhealbubble, userid);
        ci.totalamounthealed += healamt;
        if (userid.value != bubbleuserid.value)
            ci.onlyhealedself = 0;
        ci.playershealed |= 1 << (userid.value & 0xffff);
        } else {
            SetTargetOutsideBubble(hhealbubble, healtarget);
            if (IsAuthority(net) && SR15NetUserId::kInvalid.value != userid.value &&
                SR15NetUserId::kInvalid.value != bubbleuserid.value) {
                RemoveHealingTeammate(this, hhealbubble, userid);
                SR15NetPlayerStoppedHealingEvent stophealevt = {userid, bubbleuserid, 0, 0};
                m_gamespace->SendEventGlobal(Symbol(DAT_02cb1a03), &stophealevt, sizeof(stophealevt), CSymbol64{-1}, 1);
            }
        }
    }
}

} // namespace NRadGame
} // namespace NRadEngine
