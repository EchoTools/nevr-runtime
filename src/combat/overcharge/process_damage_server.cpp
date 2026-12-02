// CR15NetDamageableCS::ProcessDamageServer. Ported from he_is_the_cat's plugin/powerboost.cpp (heisthecat31/EchoCombat, c3ff4b54): its Hooked_Damage, which this body sits behind. The body is the game's ProcessDamageServer, checked against the binary.
// Quest libr15.so VA 0x2239c1c (ELF vaddr 0x2139c1c); PC echovr.exe VA 0x140d29770 (RVA 0xd29770).
// Proven by bulkworker 1+27d7e9c986a3-dirty check-source -reference libr15.so on 2026-11-23: equivalence check ACCEPT (masked 0.974, strict 0.924; 540 vs 540 instructions); loop L1 proved by cut-point induction.
// Names, types and the field layout of the events come from the game's PC debug info (r15.pdb, GUID
// {01B42F3B-A4CE-4FC1-ADEB-7189C7353430}, a later PC build than the echovr.exe in revault): parameters hdamage, damage,
// dmgtype, bodyparthit; locals ci, cd, prevshield, startinghealth, prevshieldbroken, fulldmgamt, damageduserid, globalgs,
// killeraguid, hxf, xfcs, killerpos, evt, evtkilled, evtdamaged, playername, info. The first pool (+0x1c, flag bit 1,
// event DAT_032cf5c4 = EmitOnShieldsDestroyed) is the shield; the second (+0x20, bit 2, DAT_032cf5f0 = EmitOnDeath) is
// the health; SProperties +0x20 maxshield, +0x24 maxhealth. The fourth parameter is the body part hit: washeadshot =
// (bodyparthit == DAT_038af970). The weapon field at +0xb0 is lasthitguntype.
// Remaining listdiff (7 hunks): register naming in the entry block, the operand order of three commutative fadds, one load
// pair scheduled across a GOT load.
// Shaping that moved the verdict, each from listdiff then check-source:
//  - NetUserInfo written as the inlined UserIndex (netuseridx = 0xffff unless the id checks pass, then the slot) fixes the
//    WriteLog block's shape.
//  - SendEventGlobal through a globalgs local (the PDB's own local) orders the m_gameSpace load as the original does.
//  - The net pointer passed into the inlined killer-position code is loaded before the id checks, as the original's x0.
//  - killerpos as a zero-initialised local gives the original's three zero materialisations (after UserActor, after the
//    handle's RefreshCache, and on the invalid-guid path).
//  - The damaged event's current shield and health read into locals just before damagedealt: this is what lets the
//    allocator keep &currentshield in x22 across EmitOnShieldsDestroyed (spilling &currenthealth to [sp,#0x18]) as the
//    original does. Fields are assigned in the original's load order (damagedid, shooterid, location, amount, weapon):
//    with the frame escaped, the loop prover keys each heap load to the frame contents at that point.
// Techniques: hidden-visibility DAT_ globals read as symbol constants (*(CSymbol64*)(addr & ~7)); alignas(16) invalid
// SActorGUID constant DAT_032c7650 (bytes ff*14 00 00); memcpy for evtkilled.gamespace (keeps the original's dead -1
// store); asm label ConstructHandle binds the CComponentHandle<CTransformCS> constructor to its C2 symbol, the only one
// the library exports (clang emits a C1 call for a complete object, which the checker cannot tie). Always judge with
// -reference: kR15MaxDamageTypes is a GOT load (slot 0x3821430).
#include <cstdint>
#include "nevr/printf_format.h"
#include <cstddef>
#include <cstring>

namespace NRadEngine {

struct CSymbol64 {
    int64_t value;
    const char* String() const;
};

struct SActor {
    int16_t index;
    uint16_t generation;
    uint32_t uid;
};

struct SActorGUID {
    uint64_t gameSpace;
    SActor actor;
};

struct SPeer {
    uint64_t value;
    static const SPeer kAllPeers;
};

struct SCompactPoolHandle {
    uint32_t value;
};

struct SComponentID {
    SActor actor;
    CSymbol64 type;
};

struct C3Vector {
    float x, y, z;

    C3Vector() = default;
    C3Vector(float vx, float vy, float vz) : x(vx), y(vy), z(vz) {}
};

struct CTransformQ {
    float rotation[4];
    C3Vector position;
    float pad;
};

struct CBroadcaster {
    static const uint64_t kReliable;
};

extern const uint64_t kR15MaxDamageTypes;

struct CMemory {
    static void Fill(void* dst, unsigned char value, unsigned long long size);
};

namespace NWriteLog {
enum ELogLevel { kWarning = 2, kError = 4 };
void WriteLog(ELogLevel level, unsigned long long channel, const char* format, ...) NEVR_PRINTF_CHANNEL;
}

template <unsigned long long N, typename P, typename C, typename Q>
void Sort(P items, unsigned long long count, const C& less, const Q& partition);

template <unsigned long long N, typename P, typename C>
inline void Sort(P items, unsigned long long count, const C& less)
{
    Sort<N>(items, count, less, [](P base, unsigned long long a, unsigned long long b) {
        (void)base; (void)a; (void)b;
    });
}

template <typename V, typename K>
struct CSimpleKey {
    K key;
    V value;
    uint32_t reserved;
};

template <typename T>
struct CTable {
    T* data;
    uint64_t pad08[5];
    uint64_t count;
    uint32_t flags;
    uint32_t pad3c;

    void Insert(unsigned long long index, const T* items, unsigned long long count);

    template <typename U>
    void Sort()
    {
        NRadEngine::Sort<512>(data, count, [](const U& a, const U& b) { return a.key.value < b.key.value; });
    }
};

class CncaGameSpaceMT {
};

struct CClock {
    uint8_t pad00[0x28];
    uint64_t microseconds;
};

class CncaGameSpace : public CncaGameSpaceMT {
public:
    uint8_t pad00[0x58];
    uint64_t id;

    void SendComponentEventGlobal(CSymbol64 event, SActor actor, CSymbol64 component, unsigned int flags);
    void SendEventGlobal(CSymbol64 event, const void* data, unsigned long long size, CSymbol64 type, unsigned int flags);
    const CClock* GlobalClock() const;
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
    virtual int IsComponentValid(SCompactPoolHandle hdamage) const;
    virtual void ComponentGUID();
    virtual SComponentID ComponentID(SCompactPoolHandle hdamage) const;
    virtual SActor ComponentOwner(SCompactPoolHandle hdamage) const;
};

class CTransformCS : public CComponentSystem {
public:
    CTransformQ ComputeLocalToWorldTransfQ(SCompactPoolHandle hdamage) const;
};

template <typename T>
class CComponentHandle {
public:
    // Constructed through ConstructHandle below: the library exports only the C2 constructor.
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

    void* m_space;
    uint8_t pad08[0x38];
    T* m_system;
    SCompactPoolHandle m_handle;
};

// CComponentHandle<CTransformCS>::CComponentHandle(CncaGameSpaceMT*, const SActorGUID&, CSymbol64), base-object (C2)
// symbol: the only one the library exports. C1 and C2 are the same code for a class without virtual bases.
void ConstructHandle(CComponentHandle<CTransformCS>* self, CncaGameSpaceMT* space, const SActorGUID& guid, CSymbol64 name) __asm__(
    "_ZN10NRadEngine16CComponentHandleINS_12CTransformCSEEC2EPNS_15CncaGameSpaceMTERKNS_10SActorGUIDENS_9CSymbol64E");

namespace NRadGame {

struct SR15NetUserId {
    uint32_t value;
    static const SR15NetUserId kInvalid;
};

// PC: {gamespace, killedid, killerid}; the Quest build adds the damage type at +8.
struct SR15NetDamageablePlayerKilled {
    uint64_t gamespace = ~0ull;
    CSymbol64 dmgtype = {-1};
    SR15NetUserId killedid = SR15NetUserId::kInvalid;
    SR15NetUserId killerid = SR15NetUserId::kInvalid;
};

struct SR15NetPlayerKilledEvent {
    SR15NetUserId killerid = SR15NetUserId::kInvalid;
    SR15NetUserId killedid;
    C3Vector killedlocation = {0.0f, 0.0f, 0.0f};
    C3Vector killerpos = {0.0f, 0.0f, 0.0f};
    float damageamt;
    uint32_t washeadshot;
    CSymbol64 killingweapon = {-1};
};

struct SR15NetPlayerDamagedEvent {
    SR15NetUserId shooterid = SR15NetUserId::kInvalid;
    SR15NetUserId damagedid;
    float damagedealt;
    C3Vector damagedlocation = {0.0f, 0.0f, 0.0f};
    CSymbol64 weapondamagedby = {-1};
};

struct SUserSlot {
    uint16_t slot;
    uint16_t generation;
};

// PC SR15NetUserInfo is 176 bytes with teamslot at +156; the Quest record is 168 bytes and this field sits at +0x94.
struct SR15NetUserInfo {
    uint8_t pad00[0x94];
    uint16_t teamslot;
    uint8_t pad96[0xa8 - 0x96];
};

class CR15NetGame {
public:
    SR15NetUserId UserId(SActorGUID guid) const;
    SActorGUID UserActor(unsigned short slot) const;
    const char* UserName(SR15NetUserId id) const;
    template <typename T>
    void Broadcast(const T& message, const void* extra, unsigned long long extraSize, SPeer peer, unsigned long long flags);

    uint8_t pad00[0x138];
    SUserSlot m_userSlots[16];
    uint8_t pad178[0x63558 - 0x178];
    SR15NetUserInfo m_users[1];
};

struct SR15NetDamageableCD {
    struct SProperties {
        uint8_t pad00[0x20];
        float maxshield;
        float maxhealth;
        uint8_t pad28[0x10];
    };
};

struct SR15NetDamageableActor {
    SActor actor;
    uint64_t pad;
};

// Quest layout, 0xb8 bytes. Byte +2 holds the state bits: bit 1 shieldbroken, bit 2 dead, bit 0 cleared by every hit.
struct SR15NetDamageableCI {
    uint16_t dataidx;
    uint8_t flags;
    uint8_t pad03;
    SR15NetUserId lasthitshooter;
    uint8_t pad08[0x0c];
    int16_t owner;
    uint8_t pad16[0x06];
    float currentshield;
    float currenthealth;
    float lasthittimestamp;
    uint8_t pad28[0x18];
    C3Vector lasthitposition;
    uint8_t pad4c[0x24];
    CTable<CSimpleKey<float, CSymbol64> > dmgpertype;
    CSymbol64 lasthitguntype;
};

struct SHandleSlot {
    uint16_t index;
    uint16_t generation;
};

class CR15NetDamageableCS : public CComponentSystem {
public:
    void ProcessDamageServer(SCompactPoolHandle hdamage, float damage, CSymbol64 dmgtype, CSymbol64 bodyparthit);

    uint8_t pad08[0x78];
    CncaGameSpace* m_gameSpace;
    uint8_t pad88[0x30];
    CR15NetGame* m_netGame;
    SR15NetDamageableCD::SProperties** m_props;
    uint8_t padc8[0x08];
    SHandleSlot* m_handleMap;
    uint8_t padd8[0x28];
    SR15NetDamageableCI* m_components;
    SR15NetDamageableActor* m_actors;
};

}  // namespace NRadGame
}  // namespace NRadEngine

#pragma GCC visibility push(hidden)
extern const char DAT_032cf5c4[];
extern const char DAT_032cf5f0[];
extern const char DAT_032cf000[];
extern const char DAT_032cf611[];
extern const char DAT_032c9968[];
extern const char DAT_032c99b5[];
extern const char DAT_02cb19b1[];
extern const char DAT_02cb1987[];
extern const char DAT_032c99c8[];
extern const char DAT_032c997a[];
alignas(16) extern const NRadEngine::SActorGUID DAT_032c7650;
extern const int64_t DAT_038af970;
#pragma GCC visibility pop

namespace NRadEngine {
namespace NRadGame {

static inline CSymbol64 Symbol(const char* p)
{
    return *reinterpret_cast<const CSymbol64*>(reinterpret_cast<uintptr_t>(p) & ~static_cast<uintptr_t>(7));
}

static inline C3Vector KillerPosition(CR15NetDamageableCS* self, const CR15NetGame* net, SR15NetUserId id)
{
    uint64_t value = id.value;
    uint32_t generation = id.value >> 16;
    C3Vector killerpos(0.0f, 0.0f, 0.0f);
    SActorGUID killeraguid;
    if (generation != 0xffff && (value & 0xfff0) == 0 && generation == net->m_userSlots[value & 0xffff].generation &&
        net->m_userSlots[value & 0xffff].slot != 0xffff) {
        killeraguid = net->UserActor(net->m_userSlots[value & 0xffff].slot);
        if (killeraguid.gameSpace != ~0ull && killeraguid.actor.index != -1) {
            CComponentHandle<CTransformCS> hxf;
            ConstructHandle(&hxf, self->m_gameSpace, killeraguid, CSymbol64{-1});
            if (hxf.IsValid()) {
                CTransformCS* xfcs = hxf.System();
                if (xfcs != nullptr) {
                    killerpos = xfcs->ComputeLocalToWorldTransfQ(hxf.Handle()).position;
                }
            }
        }
    } else {
        killeraguid = DAT_032c7650;
    }
    return killerpos;
}

void CR15NetDamageableCS::ProcessDamageServer(SCompactPoolHandle hdamage, float damage, CSymbol64 dmgtype,
                                              CSymbol64 bodyparthit)
{
    uint64_t h = hdamage.value;
    uint64_t index = m_handleMap[h & 0xffff].index;
    SR15NetDamageableCI* rows = m_components;
    SR15NetDamageableCI* ci = &rows[index];
    uint64_t dataidx = ci->dataidx;
    const SR15NetDamageableCD::SProperties* cd = reinterpret_cast<const SR15NetDamageableCD::SProperties*>(
        reinterpret_cast<char*>(*m_props) + dataidx * sizeof(SR15NetDamageableCD::SProperties));
    if (ci->flags & 4) {
        return;
    }

    SActor actor = m_actors[index].actor;
    SR15NetUserId owner = m_netGame->UserId(SActorGUID{m_gameSpace->id, actor});
    if (rows[index].owner == -1 && SR15NetUserId::kInvalid.value != owner.value) {
        SActorGUID actorguid = {m_gameSpace->id, ComponentOwner(hdamage)};
        SR15NetUserId damageduserid = m_netGame->UserId(actorguid);
        float* health = &rows[index].currenthealth;
        float* shield = &rows[index].currentshield;
        float prevshield = *shield;
        float startinghealth = *health;
        float overflow = damage;
        float healthnow = startinghealth;
        uint32_t prevshieldbroken = (ci->flags >> 1) & 1;
        float fulldmgamt;
        if (prevshield > 0.0f) {
            float left = prevshield - damage;
            float doubled = prevshield + prevshield;
            *shield = left;
            if (!(left > 0.0f)) {
                m_gameSpace->SendComponentEventGlobal(Symbol(DAT_032cf5c4), ComponentID(hdamage).actor,
                                                      ComponentID(hdamage).type, 1);
                ci->flags |= 2;
                left = *shield;
                healthnow = *health;
                overflow = -left;
            }
            left = __builtin_fminf(__builtin_fmaxf(left, 0.0f), cd->maxshield);
            if (!(doubled > damage)) {
                prevshieldbroken = 1;
            }
            damage = (doubled > damage) ? 0.0f : overflow;
            fulldmgamt = prevshield - left;
            *shield = left;
        } else {
            fulldmgamt = 0.0f;
        }

        if (prevshieldbroken != 0) {
        if (healthnow > 0.0f) {
            float left = __builtin_fminf(__builtin_fmaxf(healthnow - damage, 0.0f), cd->maxhealth);
            fulldmgamt = (healthnow - left) + fulldmgamt;
            *health = left;
            if (!(left > 0.0f)) {
                m_gameSpace->SendComponentEventGlobal(Symbol(DAT_032cf5f0), ComponentID(hdamage).actor,
                                                      ComponentID(hdamage).type, 1);
                ci->flags |= 4;

                CR15NetGame* net = m_netGame;
                SR15NetUserId* killerid = &rows[index].lasthitshooter;
                uint64_t id = killerid->value;
                C3Vector killerpos = KillerPosition(this, net, *killerid);

                SR15NetPlayerKilledEvent evt;
                evt.killedid = damageduserid;
                evt.killerid = *killerid;
                evt.killerpos = killerpos;
                evt.killingweapon = rows[index].lasthitguntype;
                evt.killedlocation = rows[index].lasthitposition;
                evt.washeadshot = DAT_038af970 == bodyparthit.value;
                evt.damageamt = fulldmgamt;
                CncaGameSpace* globalgs = m_gameSpace;
                CSymbol64 evtType = Symbol(DAT_032c9968);
                globalgs->SendEventGlobal(Symbol(DAT_02cb19b1), &evt, sizeof(evt), evtType, 1);

                SR15NetDamageablePlayerKilled evtkilled;
                evtkilled.killedid = damageduserid;
                evtkilled.killerid = *killerid;
                evtkilled.dmgtype = dmgtype;
                memcpy(&evtkilled.gamespace, &m_gameSpace->id, sizeof(uint64_t));
                m_netGame->Broadcast(evtkilled, nullptr, 0, SPeer::kAllPeers, CBroadcaster::kReliable);

                const char* playername = m_netGame->UserName(damageduserid);
                net = m_netGame;
                uint16_t netuseridx = 0xffff;
                uint64_t useridValue = damageduserid.value;
                uint32_t useridGeneration = damageduserid.value >> 16;
                if ((useridValue & 0xfff0) == 0 && useridGeneration != 0xffff &&
                    useridGeneration == net->m_userSlots[useridValue & 0xffff].generation) {
                    netuseridx = net->m_userSlots[useridValue & 0xffff].slot;
                }
                SR15NetUserInfo* info = netuseridx != 0xffff ? &net->m_users[netuseridx] : nullptr;
                const C3Vector& pos = rows[index].lasthitposition;
                NWriteLog::WriteLog(NWriteLog::kWarning, 0, DAT_032c997a, net->UserName(*killerid), playername,
                                    info->teamslot, rows[index].lasthitguntype.String(), (double)pos.x,
                                    (double)pos.y, (double)pos.z);
            }
        }
        }

        SR15NetPlayerDamagedEvent evtdamaged;
        evtdamaged.damagedid = damageduserid;
        evtdamaged.shooterid = rows[index].lasthitshooter;
        evtdamaged.damagedlocation = rows[index].lasthitposition;
        float currentshield = *shield;
        float currenthealth = *health;
        evtdamaged.damagedealt = ((startinghealth + prevshield) - currentshield) - currenthealth;
        evtdamaged.weapondamagedby = rows[index].lasthitguntype;
        CncaGameSpace* globalgs = m_gameSpace;
        CSymbol64 evtType = Symbol(DAT_032c99b5);
        globalgs->SendEventGlobal(Symbol(DAT_02cb1987), &evtdamaged, sizeof(evtdamaged), evtType, 1);
        damage = fulldmgamt;
    } else {
        float* health = &rows[index].currenthealth;
        float left = *health - damage;
        *health = left;
        if (!(left > 0.0f)) {
            ci->flags |= 4;
            m_gameSpace->SendComponentEventGlobal(Symbol(DAT_032cf5f0), ComponentID(hdamage).actor,
                                                  ComponentID(hdamage).type, 1);
            left = *health;
        }
        *health = __builtin_fminf(__builtin_fmaxf(left, 0.0f), cd->maxhealth);
    }

    CTable<CSimpleKey<float, CSymbol64> >& table = rows[index].dmgpertype;
    uint64_t count = table.count;
    if (count >= kR15MaxDamageTypes) {
        NWriteLog::WriteLog(NWriteLog::kError, 0, DAT_032c99c8);
    } else {
        uint64_t slot;
        uint64_t lo = 0;
        if (count != 0) {
            if (table.flags & 1) {
                table.Sort<CSimpleKey<float, CSymbol64> >();
                table.flags &= ~1u;
                count = table.count;
                if (count == 0) {
                    goto insert;
                }
            }
            {
                CSimpleKey<float, CSymbol64>* data = table.data;
                uint64_t hi = count;
                while (lo < hi) {
                    uint64_t mid = lo + ((hi - lo) >> 1);
                    if (data[mid].key.value > dmgtype.value) {
                        hi = mid;
                    } else if (data[mid].key.value < dmgtype.value) {
                        lo = mid + 1;
                    } else {
                        slot = mid;
                        goto found;
                    }
                }
                count = hi;
            }
        }
    insert : {
        CSimpleKey<float, CSymbol64> entry;
        entry.key = dmgtype;
        CMemory::Fill(&entry.reserved, 0, sizeof(entry.reserved));
        table.Insert(count, &entry, 1);
        slot = count;
    }
    found:
        table.data[slot].value += damage;
    }

    m_gameSpace->SendComponentEventGlobal(Symbol(DAT_032cf611), ComponentID(hdamage).actor, ComponentID(hdamage).type, 1);
    rows[index].lasthittimestamp = (float)m_gameSpace->GlobalClock()->microseconds * 1e-6f;
    ci->flags &= 0xfe;
}

}  // namespace NRadGame
}  // namespace NRadEngine
