// Provenance: nevr-giveyouup at b45e3bef18, src/reconstruction/r15/cr15_net_heal_bubble_cs_update.cpp (the finding
// of that tree: REVIEW, check-source masked 0.775, strict 0.734, 170 vs 173 instructions; the import is authorised by
// nevr-pm J420). The text below is the source's, unedited; this file moved from src/reconstruction/r15 (J428).
// NRadEngine::NRadGame::CR15NetHealBubbleCS::Update
// Quest libr15.so VA 0x225a0e8 (file vaddr 0x215a0e8, 692 bytes); PC echovr.exe VA 0x140d66310 (RVA 0xd66310, 709 bytes).
// Twin identification: certain. The reference exports _ZN10NRadEngine8NRadGame19CR15NetHealBubbleCS6UpdateEv at file
// vaddr 0x215a0e8. The shape matches the PC function: a loop over m_count (+0xf4) records of 0x6c0 bytes at +0xf8; the
// dirty flag at +0x660 sends SR15NetHealBubbleParamUpdate; status (+0x54) runs the inlined IsBubbleDead (virtual
// IsComponentValid, PC slot 0x1c8 = Quest 0x1d0), then UpdateActiveHealBubble, the timer, DeactivateHealBubbleLocally(h, 1).
// Names come from the later PC PDB's S_GPROC32 for this function (locals i, hhealbubble, dt, ci; inlinees
// HandleFromCompactIndex, IsBubbleDead > Valid/Get/IsDead, TimeDelta > GameSpaceClock) and from the proven
// CI setters (+0x30 healamount ... +0x4c timetomaxheal, +0x660 dirty).
// Verdict: REVIEW (not proven), a behaviour-neutral near-miss. check-source (with -reference libr15.so) masked 0.775,
// strict 0.734; ours 170 instructions, the original 173. The one finding is soft:
//   loop: not proven: the two frames differ where a stack address has left the function, before loop L1
// Blocked by a checker limit, not by the source. The message's default {owner = -1, netactor = 0} is a 16-byte compiler
// literal. The original loads it from 0x2c2f960, hoists it and spills it to [sp] before the loop. Ours does the same from
// our own .rodata.cst16 (the same bytes, ff*8 00*8). The checker ties only string literals to reference addresses
// (internal/equiv/sym.go relocAddr -> resolve.go literalVA), so our slot reads l:.rodata.cst16 and the original's
// a<2c2f960>. frameEqual (internal/equiv/loop.go) compares frame slots as text on every way into L1, so the frames
// differ. This is the .rodata literal limit of #506 (cst8 there, cst16 here). Reading the constant through a hidden
// DAT_02c2f960 instead moves the load into the loop (the original hoists it as a literal): 0.50, worse, reverted.
// Remaining listdiff hunks, all behaviour-neutral: register choice (0x48 kept in x29); scheduling of the message stores
// (ldr/stur q0 around str wzr, the +0xb8 owner load); block placement of the netactor -1 ternary (b.eq vs b.ne, same
// value); the index arithmetic for msg.netactor (lsl w,#2 + and #0x3fffc vs and #0xffff + lsl #2: the same byte offset);
// IsBubbleDead addressing (one record pointer x23 with offsets vs the original's two pre-indexed pointers x23/x29; a
// reused record pointer vs a recomputed mul #0xb8); and the operand order of the commutative fadd of the timer.
// Techniques: SCompactPoolHandle as {uint16 index, generation}, so each by-value call site coerces through memory and
// keeps the upper half (the original's three and/orr handle temporaries); HandleFromCompactIndex and the record Get by
// byte offset (keeps one record pointer live instead of re-deriving slot*0x6c0); ValidIndex taking the handle by value
// (the original's 32-bit load with mvn/tst). No volatile, no asm labels.
#include <cstdint>
#include <cstddef>

namespace NRadEngine {

struct SCompactPoolHandle {
    uint16_t index;
    uint16_t generation;
};

struct SPeer {
    uint64_t value;
};

struct CBroadcaster {
    static const uint64_t kReliable;
};

struct CClock {
    uint8_t pad00[0x3c];
    float timedelta;
};

class CncaGameSpace {
public:
    uint8_t pad00[0x08];
    void* game;            // +0x08 CR15Game
    CClock* clock;         // +0x10
    uint8_t pad18[0x58 - 0x18];
    uint64_t id;           // +0x58

    CClock* GlobalClock() const;
};

// One entry of a compact pool's sparse handle map.
struct SHandleEntry {
    uint16_t slot;
    uint16_t generation;
};

// A component system as the inlined handle lookups see it.
struct SComponentSystemView {
    virtual ~SComponentSystemView();
    uint8_t pad08[0xc0 - 0x08];
    uint8_t** owners;      // +0xc0 (record stride 0x38)
    SHandleEntry* handlemap; // +0xc8
    uint8_t* compact;      // +0xd0 (4-byte entries)
    uint8_t padd8[0xf8 - 0xd8];
    uint8_t* records;      // +0xf8
    uint8_t* data;         // +0x100 (record stride 0xb8)
};

namespace NRadGame {

class CR15NetGame {
public:
    SPeer Server() const;
    template <class T>
    void Broadcast(const T& msg, const void* data, unsigned long long size, SPeer peer, unsigned long long flags);
};

class CR15Game {
public:
    CR15NetGame* NetGameMT() const;
};

struct SR15NetHealBubbleParamUpdate {
    uint64_t gamespace;
    uint64_t owner = UINT64_MAX;
    uint64_t netactor = 0;
    float minhealamount;
    float timetomaxheal;
    float selfhealmult;
    float maxhealamount;
    float healamount;
    float healduration;
    float healradius;
    uint32_t reserved = 0;
};

struct SComponentHandleView {
    SComponentSystemView* cs;
    SCompactPoolHandle handle;
    uint32_t pad;
};

struct SR15NetHealBubbleCI {
    uint8_t pad00[0x10];
    SComponentHandleView hnetactor;   // +0x10
    SComponentHandleView hdamageable; // +0x20
    float healamount;     // +0x30
    float healduration;   // +0x34
    float healradius;     // +0x38
    float selfhealmult;   // +0x3c
    float maxhealamount;  // +0x40
    uint32_t uniquehealingonly; // +0x44
    float minhealamount;  // +0x48
    float timetomaxheal;  // +0x4c
    float currenttimer;   // +0x50
    uint32_t status;      // +0x54
    uint8_t pad58[0x660 - 0x58];
    uint8_t paramsdirty;  // +0x660
    uint8_t pad661;
    uint16_t owner;       // +0x662
    uint8_t pad664[0x6c0 - 0x664];
};
static_assert(sizeof(SR15NetHealBubbleCI) == 0x6c0, "CI stride");

class CR15NetHealBubbleCS {
public:
    void Update();
    void UpdateActiveHealBubble(SCompactPoolHandle hhealbubble, float dt);
    void DeactivateHealBubbleLocally(SCompactPoolHandle hhealbubble, unsigned int sendevent);

    void* vtable_;
    uint8_t pad08[0x80 - 0x08];
    CncaGameSpace* m_gamespace;   // +0x80
    uint8_t pad88[0xb8 - 0x88];
    uint8_t** m_owners;           // +0xb8 (record stride 0x48)
    uint8_t padc0[0xc8 - 0xc0];
    SHandleEntry* m_handlemap;    // +0xc8
    uint8_t padd0[0xd8 - 0xd0];
    uint16_t* m_compacttosparse;  // +0xd8
    uint8_t pade0[0xf4 - 0xe0];
    uint16_t m_count;             // +0xf4
    uint8_t padf6[0xf8 - 0xf6];
    SR15NetHealBubbleCI* m_data;  // +0xf8

    SCompactPoolHandle HandleFromCompactIndex(uint16_t i) const
    {
        uint16_t sparse = m_compacttosparse[i];
        SCompactPoolHandle h;
        h.index = sparse;
        h.generation = m_handlemap[sparse].generation;
        return h;
    }

    const SR15NetHealBubbleCI& Get(SCompactPoolHandle h) const
    {
        uint16_t slot = m_handlemap[h.index].slot;
        return *reinterpret_cast<const SR15NetHealBubbleCI*>(
            reinterpret_cast<const uint8_t*>(m_data) + (uint64_t)slot * sizeof(SR15NetHealBubbleCI));
    }
};

static inline bool ValidIndex(SCompactPoolHandle h) { return h.index != 0xffff; }
static inline uint64_t NetActorGUID(const SComponentHandleView& h)
{
    if (ValidIndex(h.handle)) {
        uint64_t idx = h.handle.index;
        uint16_t slot = *reinterpret_cast<const uint16_t*>(reinterpret_cast<const char*>(h.cs->handlemap) + idx * 4);
        return *reinterpret_cast<uint64_t*>(h.cs->records + (uint64_t)slot * 0x18 + 8);
    }
    return UINT64_MAX;
}

// CComponentHandle<CR15NetDamageableCS>::Valid: a system and a live component.
static inline bool Valid(const SComponentHandleView& h)
{
    SComponentSystemView* cs = h.cs;
    if (cs == nullptr)
        return false;
    typedef int (*IsComponentValidFn)(SComponentSystemView*, SCompactPoolHandle);
    IsComponentValidFn isvalid = reinterpret_cast<IsComponentValidFn*>(*reinterpret_cast<void***>(cs))[0x1d0 / 8];
    return isvalid(cs, h.handle) != 0;
}

// CComponentHandle<CR15NetDamageableCS>::Get: the component's pool record (stride 0xb8).
static inline const uint8_t* Get(const SComponentHandleView& h)
{
    SComponentSystemView* cs = h.cs;
    uint16_t idx = *reinterpret_cast<uint16_t*>(cs->compact + (uint64_t)h.handle.index * 4);
    return cs->data + (uint64_t)idx * 0xb8;
}

static inline bool IsDead(const SComponentHandleView& h)
{
    if (!Valid(h))
        return false;
    const SComponentSystemView* cs = h.cs;
    const uint8_t* rec = Get(h);
    if (((rec[2] >> 2) & 1) == 0)
        return false;
    uint16_t owner = *reinterpret_cast<const uint16_t*>(rec);
    return ((((*cs->owners) + (uint64_t)owner * 0x38)[0x18] >> 6) & 1) == 0;
}

static inline bool IsBubbleDead(const SR15NetHealBubbleCI& ci)
{
    return IsDead(ci.hdamageable);
}

void CR15NetHealBubbleCS::Update()
{
    for (uint16_t i = 0; i < m_count; ++i) {
        SR15NetHealBubbleCI& ci = m_data[i];
        if (ci.paramsdirty) {
            ci.paramsdirty = 0;
            SR15NetHealBubbleParamUpdate msg;
            msg.gamespace = m_gamespace->id;
            msg.owner = *reinterpret_cast<uint64_t*>(*m_owners + (uint64_t)ci.owner * 0x48);
            msg.netactor = NetActorGUID(ci.hnetactor);
            msg.minhealamount = ci.minhealamount;
            msg.timetomaxheal = ci.timetomaxheal;
            msg.selfhealmult = ci.selfhealmult;
            msg.maxhealamount = ci.maxhealamount;
            msg.healamount = ci.healamount;
            msg.healduration = ci.healduration;
            msg.healradius = ci.healradius;
            CR15NetGame* netgame = static_cast<CR15Game*>(m_gamespace->game)->NetGameMT();
            netgame->Broadcast<SR15NetHealBubbleParamUpdate>(msg, nullptr, 0, netgame->Server(), CBroadcaster::kReliable);
        }
        if (ci.status) {
            SCompactPoolHandle hhealbubble = HandleFromCompactIndex(i);
            if (IsBubbleDead(Get(hhealbubble))) {
                DeactivateHealBubbleLocally(hhealbubble, 1);
                continue;
            }
            CClock* clock = m_gamespace->clock;
            if (clock == nullptr)
                clock = m_gamespace->GlobalClock();
            float dt = clock->timedelta;
            UpdateActiveHealBubble(hhealbubble, dt);
            ci.currenttimer += dt;
            if (ci.currenttimer > ci.healduration)
                DeactivateHealBubbleLocally(hhealbubble, 1);
        }
    }
}

} // namespace NRadGame
} // namespace NRadEngine
