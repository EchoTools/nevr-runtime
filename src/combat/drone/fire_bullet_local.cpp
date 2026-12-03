// CR15NetAutoTargetCS::FireBulletLocal
// Quest libr15.so VA 0x220bff8; ReVault binary 576.
// PC address: see src/combat/drone/drone_muzzle_targets.h (S22, its header establishes it); not restated here.
// Proven by bulkworker 1+14bb37f2c0dc-dirty check-source on 2026-11-23: equivalence check ACCEPT (masked 0.930, strict 0.907); loop L1 proved by cut-point induction.
// Resolved from revault and the reference .so. PC vtable slots (ReVault node 100895215): ComponentID +0x1d8, ComponentOwner +0x1e0; the Quest .so holds +0x1e0 and +0x1e8 (vtable 0x3792018, recorded in the binding; this body is not built for Quest). Broadcast flags = CBroadcaster::kReliable (GOT 0x3813e10); the message owner starts as SR15NetUserId::kInvalid (GOT 0x381a350); the message's first 16 bytes come from DAT_02c2f960 = {~0, 0}.
// Shaping: UseHandle(gun) and the local copy of the handle keep the gun pointer and the handle's 64-bit form in the entry block, as the original's x27 and x23; the handle copy constructors copy in the original's chunks.
#include <cstddef>
#include "nevr/printf_format.h"
#include <cstdint>
#include <cstring>

namespace NRadEngine {

struct CSymbol64 {
    std::int64_t m_value;
    bool operator<(const CSymbol64& other) const { return m_value < other.m_value; }
    bool operator>(const CSymbol64& other) const { return m_value > other.m_value; }
    const char* String() const;
};

// Tag: leave the member for the copy constructor to fill.
struct SNoInit {};

// An actor: a pool index (0xffff = none) and its generation.
// 8 bytes, passed in one register; the low 16 bits of m_id index the actor tables.
struct SActor {
    SActor() : m_id(0xffffffffu), m_generation(0xffff), m_reserved(0) {}
    explicit SActor(SNoInit) {}
    std::uint32_t m_id;
    std::uint16_t m_generation;
    std::uint16_t m_reserved;
};

struct SActorGUID {
    CSymbol64 m_space;  // +0x0
    SActor m_actor;     // +0x8
};

// What CComponentSystem::ComponentID returns: the owning actor and the component type.
struct SComponentID {
    SActor m_actor;        // +0x0
    CSymbol64 m_type;      // +0x8
};

// Compact pool handle: bits 0-15 the slot (0xffff = none), bits 16-31 its generation.
struct SCompactPoolHandle {
    SCompactPoolHandle() : m_value(0xffff) {}
    explicit SCompactPoolHandle(SNoInit) {}
    SCompactPoolHandle(std::uint16_t index, std::uint16_t generation) : m_index(index), m_generation(generation) {}

    union {
        std::uint32_t m_value;
        struct {
            std::uint16_t m_index;
            std::uint16_t m_generation;
        };
    };
};

struct SPeer {
    std::uint64_t value;
};

class CBroadcaster {
public:
    static const unsigned long long kReliable;
};

struct C3Vector {
    float x;
    float y;
    float z;
};

struct CQuaternion {
    float x;
    float y;
    float z;
    float w;
};

struct CTransfQ {
    CQuaternion q;  // +0x00
    C3Vector p;     // +0x10
    float pad;      // +0x1c
};

enum EComponentTeleportReason : std::uint32_t {};

namespace NWriteLog {
enum ELogLevel : std::uint32_t {};
void WriteLog(ELogLevel level, unsigned long long channel, const char* format, ...) NEVR_PRINTF_CHANNEL;
}  // namespace NWriteLog

class CComponentSystem {
public:
    virtual void v0();  virtual void v1();  virtual void v2();  virtual void v3();  virtual void v4();
    virtual void v5();  virtual void v6();  virtual void v7();  virtual void v8();  virtual void v9();
    virtual void v10(); virtual void v11(); virtual void v12(); virtual void v13(); virtual void v14();
    virtual void v15(); virtual void v16(); virtual void v17(); virtual void v18(); virtual void v19();
    virtual void v20(); virtual void v21(); virtual void v22(); virtual void v23(); virtual void v24();
    virtual void v25(); virtual void v26(); virtual void v27(); virtual void v28(); virtual void v29();
    virtual void v30(); virtual void v31(); virtual void v32(); virtual void v33(); virtual void v34();
    virtual void v35(); virtual void v36(); virtual void v37(); virtual void v38(); virtual void v39();
    virtual void v40(); virtual void v41(); virtual void v42(); virtual void v43(); virtual void v44();
    virtual void v45(); virtual void v46(); virtual void v47(); virtual void v48(); virtual void v49();
    virtual void v50(); virtual void v51(); virtual void v52(); virtual void v53(); virtual void v54();
    virtual void v55(); virtual void v56(); virtual void v57(); virtual void v58();
    virtual SComponentID ComponentID(SCompactPoolHandle handle) const;  // +0x1d8: echovr.exe 0x140CE2883 and 0x140CE289A
    virtual SActor ComponentOwner(SCompactPoolHandle handle) const;     // +0x1e0: echovr.exe 0x140CE2955
};

template <typename V, typename K>
struct CSimpleKey {  // 0x10 bytes
    K m_key;
    V m_value;
};

template <unsigned long long N, typename It, typename Cmp, typename Step>
void Sort(It first, unsigned long long count, const Cmp& cmp, const Step& step);

template <unsigned long long N, typename It, typename Cmp>
inline void Sort(It first, unsigned long long count, const Cmp& cmp) {
    Sort<N, It, Cmp>(first, count, cmp, [](It, unsigned long long, unsigned long long) {});
}

template <typename T>
class CTable {
public:
    template <typename U>
    void Sort() {
        NRadEngine::Sort<512ull, T*>(m_data, m_count, [](const U& a, const U& b) { return b.m_key > a.m_key; });
        m_flags &= ~1u;
    }

    // The value stored under key, or null.
    template <typename K>
    decltype(T::m_value) Find(K key) {
        if (m_count != 0 && (m_flags & 1)) {
            Sort<T>();
        }
        std::uint64_t lo = 0;
        std::uint64_t hi = m_count;
        while (hi > lo) {
            std::uint64_t mid = lo + ((hi - lo) >> 1);
            const K& probe = m_data[mid].m_key;
            if (probe > key) {
                hi = mid;
                continue;
            }
            if (probe < key) {
                lo = mid + 1;
                continue;
            }
            return m_data[mid].m_value;
        }
        return nullptr;
    }

    T* m_data;                  // +0x0
    std::uint8_t m_pad[0x28];   // +0x8
    std::uint64_t m_count;      // +0x30
    std::uint32_t m_flags;      // +0x38, bit 0 = unsorted
};

namespace NRadGame {
class CR15Game;
}

class CncaGameSpaceMT;

class CncaGameSpace {
public:
    CncaGameSpaceMT* GetST();
    void* GameMT() const;
    void* AvailablePooledActors(CSymbol64 type) const;
    SActorGUID AllocatePooledActor(CSymbol64 type);
    void WorldTeleport(SActor actor, CTransfQ transform, EComponentTeleportReason reason);
    void SendComponentEventGlobal(CSymbol64 event, SActor actor, CSymbol64 component, unsigned int flags);

    std::uint8_t m_pad0[0x8];
    NRadGame::CR15Game* m_game;                                        // +0x8
    std::uint8_t m_pad10[0x58 - 0x10];
    CSymbol64 m_symbol;                                                // +0x58
    std::uint8_t m_pad60[0x420 - 0x60];
    CTable<CSimpleKey<CComponentSystem*, CSymbol64> > m_systems;      // +0x420
};

class CncaGameSpaceMT : public CncaGameSpace {};

class CTransformCS {
public:
    CTransfQ ComputeLocalToWorldTransfQ(SCompactPoolHandle handle) const;
};

// Two 64-bit words written as one 128-bit unit.
typedef std::uint64_t SPackedPair __attribute__((vector_size(16), aligned(8), may_alias));

// The game and space a component handle resolves in.
struct CComponentHandleCore {
    void* m_game = nullptr;            // +0x00
    CSymbol64 m_space{-1};             // +0x08
};

// The actor and component a handle names.
struct CComponentHandleBase : CComponentHandleCore {
    CComponentHandleBase() : m_systemType{-1}, m_flags(0) {}
    CComponentHandleBase(const CComponentHandleBase& other);

    CSymbol64 m_systemType;            // +0x10
    SActor m_actor;                    // +0x18
    SCompactPoolHandle m_component;    // +0x20
    std::uint32_t m_flags;             // +0x24
};

// Copied in two pieces: the system type and actor, then the component and flags.
inline CComponentHandleBase::CComponentHandleBase(const CComponentHandleBase& other)
    : CComponentHandleCore(other), m_actor(SNoInit{}), m_component(SNoInit{}) {
    std::memcpy(&m_systemType, &other.m_systemType, 16);
    std::memcpy(&m_component, &other.m_component, 8);
}

// A lock word that a copy does not take with it.
struct CHandleLock {
    CHandleLock() : m_value(0) {}
    explicit CHandleLock(SNoInit) {}
    std::int32_t m_value;
};

template <typename T>
class CComponentHandle : public CComponentHandleBase {
public:
    CComponentHandle(CncaGameSpaceMT* gameSpace, const SActorGUID& guid, CSymbol64 type);

    CComponentHandle() : m_pad28(~0ULL), m_componentType{-1}, m_stamp(-1), m_handle(0xffff, 0) {}
    CComponentHandle(CncaGameSpaceMT* gameSpace, SActor actor) : CComponentHandle() { Set(gameSpace, actor); }

    void Set(CncaGameSpaceMT* gameSpace, SActor actor) {
        m_flags &= ~2u;
        if (gameSpace != nullptr) {
            m_game = gameSpace->GameMT();
            m_space = gameSpace->m_symbol;
            m_actor = actor;
            FindInternal(gameSpace, actor, CSymbol64{-1});
        } else {
            Reset();
        }
    }

    // Copied in pieces; the lock is not taken with the copy.
    CComponentHandle(const CComponentHandle& other)
        : CComponentHandleBase(other), m_handle(SNoInit{}), m_lock(SNoInit{}) {
        std::memcpy(&m_pad28, &other.m_pad28, 16);
        std::memcpy(&m_stamp, &other.m_stamp, 16);
        m_handle = other.m_handle;
        m_lock.m_value = 0;
    }

    void FindInternal(CncaGameSpaceMT* gameSpace, SActor actor, CSymbol64 type);
    void RefreshCache() const;

    SCompactPoolHandle Handle() const {
        RefreshCache();
        return m_handle;
    }

    void Reset() {
        m_system = nullptr;
        m_handle.m_index = 0xffff;
        m_component.m_index = 0xffff;
        // The component type and the cache stamp are cleared together.
        *reinterpret_cast<SPackedPair*>(&m_componentType) = SPackedPair{~0ULL, ~0ULL};
        m_game = nullptr;
        m_space = CSymbol64{-1};
        m_systemType = CSymbol64{-1};
        m_actor.m_id = 0xffffffffu;
        m_actor.m_generation = 0xffff;
        m_flags = 0;
    }

    std::uint64_t m_pad28;                                       // +0x28
    CSymbol64 m_componentType;                                   // +0x30
    mutable std::int64_t m_stamp;                                // +0x38
    mutable CComponentSystem* m_system;                          // +0x40
    mutable SCompactPoolHandle m_handle;                         // +0x48
    mutable CHandleLock m_lock;                                  // +0x4c
};

namespace NRadGame {

class CR15NetGunCS;
class CR15NetActorCS;

// Bits 0-15 the user slot, bits 16-31 the slot's generation.
struct SR15NetUserId {
    std::uint32_t value;
    static const SR15NetUserId kInvalid;
};

class CR15NetBulletCS : public CComponentSystem {
public:
    void SetBulletOwner(SCompactPoolHandle bullet, SR15NetUserId owner);
    void FireBullet(SCompactPoolHandle bullet, CComponentHandle<CR15NetGunCS> gun, float speed,
                    const CQuaternion& rotation, const C3Vector& direction, unsigned int arg5,
                    unsigned int arg6);
};

struct SR15NetAutoTargetFireBullet {
    std::uint64_t m_target;                         // +0x00, starts ~0
    std::uint64_t m_shooter;                        // +0x08, starts 0
    SR15NetUserId m_owner = SR15NetUserId::kInvalid; // +0x10
    C3Vector m_direction;                           // +0x14
    std::uint64_t m_unused20;                       // +0x20
    float m_speed;                                  // +0x28
    std::uint32_t m_pad2c = 0;                      // +0x2c
};

class CR15NetGame {
public:
    SPeer Server() const;

    template <class T>
    void Broadcast(const T& message, const void* payload, unsigned long long payloadSize, SPeer peer,
                   unsigned long long flags);
};

class CR15Game {
public:
    CR15NetGame* NetGameMT() const;
};

// One bullet type of the resource table (0x68 bytes).
struct SBulletType {
    std::uint8_t m_pad[0x50];
    CSymbol64 m_actorType;      // +0x50
    std::uint8_t m_pad58[0x10];
};

struct SBulletTypeTable {
    std::uint8_t* m_data;  // packed SBulletType records

    const SBulletType& operator[](std::size_t index) const {
        return *reinterpret_cast<const SBulletType*>(m_data + index * sizeof(SBulletType));
    }
};

// One auto-target component (0x90 bytes).
struct SAutoTarget {
    CComponentHandle<CR15NetGunCS> m_gun;   // +0x00
    std::uint8_t m_pad50[0x10];
    std::uint16_t m_bulletType;             // +0x60
    std::uint16_t m_pad62;
    SR15NetUserId m_owner;                  // +0x64
    std::uint8_t m_pad68[0x8];
    float m_speed;                          // +0x70
    std::uint8_t m_pad74[0x8];
    SCompactPoolHandle m_transform;         // +0x7c
    std::uint8_t m_pad80[0x10];
};

struct SPoolSlot {
    std::uint16_t m_record;
    std::uint16_t m_generation;
};

struct SNetActorRecord {  // 0x18 bytes
    std::uint64_t m_pad0;
    std::uint64_t m_netId;  // +0x08
    std::uint64_t m_pad10;
};

struct SNetActorPool {
    std::uint8_t m_pad[0xc8];
    SPoolSlot* m_slots;            // +0xc8
    std::uint8_t m_padd0[0xf8 - 0xd0];
    SNetActorRecord* m_records;    // +0xf8

    std::uint64_t NetId(const SCompactPoolHandle& handle) const {
        if (handle.m_index == 0xffff) {
            return ~0ULL;
        }
        return m_records[m_slots[handle.m_index].m_record].m_netId;
    }
};

class CR15NetAutoTargetCS : public CComponentSystem {
public:
    void FireBulletLocal(SCompactPoolHandle handle, C3Vector direction, unsigned int remote);

    std::uint8_t m_pad8[0x80 - 0x8];
    CncaGameSpaceMT* m_gameSpace;           // +0x80
    std::uint8_t m_pad88[0xb8 - 0x88];
    SBulletTypeTable* m_bulletTypes;        // +0xb8
    std::uint8_t m_padc0[0xc8 - 0xc0];
    SPoolSlot* m_slots;                     // +0xc8
    std::uint8_t m_padd0[0xd8 - 0xd0];
    std::uint16_t* m_slotOfRecord;          // +0xd8
    std::uint8_t m_pade0[0xf8 - 0xe0];
    SAutoTarget* m_records;                 // +0xf8
    std::uint8_t m_pad100[0x130 - 0x100];
    CTransformCS* m_transformCS;            // +0x130
    std::uint8_t m_pad138[0x150 - 0x138];
    SNetActorPool* m_netActors;             // +0x150
};

}  // namespace NRadGame

#pragma GCC visibility push(hidden)
extern const char DAT_03283f1f[];
extern const char DAT_032ca58a[];  // "No available bullets of type '%s'; add more to their pool"
extern const char DAT_032cefed[];
alignas(16) extern const std::uint64_t DAT_02c2f960[2];  // {~0, 0}: a fire-bullet message's target and shooter before they are set
#pragma GCC visibility pop

#define g_bulletSystemType \
    (*reinterpret_cast<const CSymbol64*>(reinterpret_cast<std::uintptr_t>(DAT_03283f1f) & ~static_cast<std::uintptr_t>(7)))
#define g_fireBulletEvent \
    (*reinterpret_cast<const CSymbol64*>(reinterpret_cast<std::uintptr_t>(DAT_032cefed) & ~static_cast<std::uintptr_t>(7)))

namespace NRadGame {

// Marks a handle as in use for the rest of the function; it generates no code.
template <typename T>
inline void UseHandle(const CComponentHandle<T>&) {}

void CR15NetAutoTargetCS::FireBulletLocal(SCompactPoolHandle handle, C3Vector direction, unsigned int remote) {
    const SCompactPoolHandle self = handle;
    std::uint16_t record = m_slots[handle.m_index].m_record;
    SAutoTarget& target = m_records[record];
    const CComponentHandle<CR15NetGunCS>& gun = target.m_gun;
    UseHandle(gun);
    const SBulletType& bulletType = (*m_bulletTypes)[target.m_bulletType];

    CncaGameSpaceMT* space = m_gameSpace->GetST();
    CR15NetBulletCS* bullets =
        static_cast<CR15NetBulletCS*>(space->m_systems.Find(g_bulletSystemType));

    CSymbol64 actorType = bulletType.m_actorType;
    if (space->AvailablePooledActors(actorType) == nullptr) {
        NWriteLog::WriteLog(NWriteLog::ELogLevel(8), 0, DAT_032ca58a,
                            actorType.String());
        return;
    }

    SActorGUID guid = space->AllocatePooledActor(actorType);
    CComponentHandle<CR15NetBulletCS> bullet;
    bullet.Set(m_gameSpace, guid.m_actor);
    CComponentHandle<CR15NetActorCS> actor(space, guid, CSymbol64{-1});

    CTransfQ transform = m_transformCS->ComputeLocalToWorldTransfQ(target.m_transform);
    space->WorldTeleport(guid.m_actor, transform, EComponentTeleportReason(0));
    bullets->SetBulletOwner(bullet.Handle(), target.m_owner);
    bullets->FireBullet(bullet.Handle(), gun, target.m_speed, transform.q, direction, 0, 0);

    m_gameSpace->SendComponentEventGlobal(g_fireBulletEvent, ComponentID(self).m_actor,
                                          ComponentID(self).m_type, 1);

    if (remote != 0) {
        return;
    }

    SR15NetAutoTargetFireBullet message;
    std::memcpy(&message, DAT_02c2f960, sizeof(DAT_02c2f960));
    message.m_direction = direction;
    message.m_owner = target.m_owner;
    message.m_speed = target.m_speed;

    std::uint16_t slot = m_slotOfRecord[m_slots[handle.m_index].m_record];
    SActor owner = ComponentOwner(SCompactPoolHandle{slot, m_slots[slot].m_generation});
    CComponentHandle<CR15NetActorCS> ownerHandle(m_gameSpace, owner);
    message.m_shooter = m_netActors->NetId(ownerHandle.Handle());

    CR15NetGame* netGame = m_gameSpace->m_game->NetGameMT();
    netGame->Broadcast(message, nullptr, 0, netGame->Server(), CBroadcaster::kReliable);
}

}  // namespace NRadGame
}  // namespace NRadEngine
