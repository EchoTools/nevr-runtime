// Provenance: nevr-giveyouup at d4330c143d, src/reconstruction/r15/cr15_net_capture_volume_cs_update.cpp (the finding
// of that tree: REVIEW, check-source masked 0.8377, strict 0.801; the import is the named REVIEW-grade exception of the
// nevr-pm J420 standing ruling). The text below is the source's, unedited.
// NRadEngine::NRadGame::CR15NetCaptureVolumeCS::Update
// Quest libr15.so VA 0x2227ac8 (file vaddr 0x2127ac8, 1528 bytes); PC echovr.exe VA 0x140d63da0 (3960 bytes).
// Twin identification: certain. The reference exports _ZN10NRadEngine8NRadGame22CR15NetCaptureVolumeCS6UpdateEv at
// file vaddr 0x2127ac8. The only reference to "Couldn't find team component on the player actor!" in libr15.so
// (0x32c88a4, data xref from 0x2227f54) is in it, as the PC string 0x141cabe70 is in FUN_140d63da0. Same shape on
// both: the server branch (net flags bit 1, or bit 6 without bit 2) runs UpdateClaims per volume, starts a claim,
// moves the claiming team's progress by +-dt, fires OnClaimBegin / OnClaimLost / OnPossessionChanged and broadcasts
// SR15NetCaptureVolumeUpdate; the client branch finds the local player's CTeamCS and fires OnPlayerEntered/Exited.
// PC calls the three claim events through helpers (FUN_140ccf0d0, 140ccfb20, 140ccf160); Quest inlines them.
// Names: locals from the PC PDB's S_GPROC32 for this function (net, w2lvl, dt, comp, ci, hvol, msg; team,
// playerteamslot, playerteam, involume); event names from the tagged literals the original reads.
// Verdict: REVIEW (not proven), a behaviour-neutral near-miss. check-source (with -reference libr15.so), check 2:
// masked 0.8377, strict 0.801; ours 378 instructions, the original 382. Three soft findings, no hard one:
//   original: unsupported: ldr / original: unsupported: str (paths 142)
//   loop: not proven: the segments from entry do not line up (the record cuts our half: "120030 more characters")
// The first two are a checker-input limit on the ORIGINAL: its progress load/store (0x2227d28 41 69 69 bc
// ldr s1,[x10,x9]; 0x2227d34 40 69 29 bc str s0,[x10,x9]) reach the checker as "ldr s1, x10, x9, ," (revault's
// text has no brackets), so internal/equiv cannot parse the operand (sym.go:1168 unsupported). The loop finding is on
// the same paths. No source change can model the original's own instructions.
// Remaining listdiff hunks, all behaviour-neutral: bfm vs bfi (the same instruction); the 0x50/0xc madd constants
// scheduled around the nop of the A53 erratum fix (both sides have it); block placement of the +-dt select; the progress
// address ((claims+4) + idx<<3 register offset vs our pre-indexed claims+idx*8+4) and the operand order of the
// commutative fadd (progress + delta vs delta + progress); the player team offset (original 0/8 in a register, ours
// 0/1 shifted by 3 in the preheader); the involume bool (cset before the branch vs cmp/cset at the store); register
// choice in the client loop. Tried without effect on these: progress += vs = delta + progress; if/else += dt/-= dt
// (worse: duplicated tails); default -dt; 64-bit claim index and claiming local; taking the progress reference
// before the sole-claimant test; a 64-bit playerteam; an unconditional load for the team slot; raw-AND involume.
// Techniques: SCompactPoolHandle as {uint16 index, generation} (the original's and/orr handle temporaries for the
// by-value UpdateClaims argument); CComponentHandle<CTeamCS> constructed with (gamespace, actor) and calling Find from
// its body (the original loads m_gamespace before UserActor and stores the handle after it); its field widths chosen so
// the default stores merge as the original's (a 14-byte 0xff run at +0x10, 64-bit 0xffff at +0x20 and +0x48); the
// message handle returned by value from an inline (one orr x,#1<<32 i64 store); the CSymbol64 hashes read from the
// aligned word before each tagged literal, declared hidden by address (DAT_032cf31a, DAT_02cb195a, DAT_032cf340,
// DAT_032cf3d5, DAT_032cf3fe). No volatile, no asm labels.
// PC vs Quest behaviour: PC's nevr-pm code cave at 0x140d649c6 (veilnet.cpp:2551,2599) scales capture progress
// (the dt read from the clock at +0x3c); Quest has no such patch, so this source is the unpatched game logic.
#include <cstdint>
#include "nevr/printf_format.h"
#include <cstddef>

// Tagged string literals: the CSymbol64 hash sits in the aligned eight bytes before the text.
#pragma GCC visibility push(hidden)
extern const char DAT_032cf31a[];  // "delegate_OnClaimBegin"
extern const char DAT_02cb195a[];  // "delegate_OnPossessionChanged"
extern const char DAT_032cf340[];  // "delegate_OnClaimLost"
extern const char DAT_032cf3d5[];  // "delegate_OnPlayerEntered"
extern const char DAT_032cf3fe[];  // "delegate_OnPlayerExited"
#pragma GCC visibility pop

namespace NRadEngine {

struct CSymbol64 {
    uint64_t value;
};

struct SActor {
    uint64_t value;
};

struct SActorGUID {
    SActorGUID() : lo(UINT64_MAX), hi(0x0000ffffffffffffULL) {}
    uint64_t lo;
    uint64_t hi;
};

struct SCompactPoolHandle {
    uint16_t index;
    uint16_t generation;
};

struct SPeer {
    uint64_t value;
    static const SPeer kAllPeers;
};

struct CBroadcaster {
    static const uint64_t kReliable;
};

struct CTransfQ {
    float q[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    float p[4] = {0.0f, 0.0f, 0.0f, 1.0f};
};

struct CMemBlock {
    void* m_data;
    uint8_t pad08[0x30 - 0x08];
    void* Get() const;
};

struct CClock {
    uint8_t pad00[0x3c];
    float timedelta;
};

class CncaGameSpaceMT {
};

class CncaGameSpace : public CncaGameSpaceMT {
public:
    uint8_t pad00[0x10];
    CClock* clock;         // +0x10
    uint8_t pad18[0x58 - 0x18];
    uint64_t id;           // +0x58

    void ComputeWorldToLevel(CTransfQ& w2lvl) const;
    CClock* GlobalClock() const;
    void SendComponentEventGlobal(CSymbol64 event, SActor actor, CSymbol64 component, unsigned int flags);
};

namespace NWriteLog {
enum ELogLevel : int { kWarning = 8 };
void WriteLog(ELogLevel level, unsigned long long channel, const char* fmt, ...) NEVR_PRINTF_CHANNEL;
}

class CTeamCS {
public:
    struct SIndexEntry { uint16_t slot; uint16_t generation; };
    struct STeamEntry { uint32_t unused; uint32_t alignment; uint32_t teams; };
    uint8_t pad00[0xd0];
    const SIndexEntry* m_handlemap;   // +0xd0
    uint8_t padd8[0x100 - 0xd8];
    const STeamEntry* m_data;         // +0x100
};

template <class T>
class CComponentHandle;

template <>
class CComponentHandle<CTeamCS> {
public:
    CncaGameSpaceMT* m_space = nullptr;     // +0x00
    uint64_t m_actor = UINT64_MAX;          // +0x08
    uint64_t m_type = UINT64_MAX;           // +0x10
    int16_t m_e18 = -1;                     // +0x18
    uint16_t m_e1a = 0xffff;                // +0x1a
    uint16_t m_e1c = 0xffff;                // +0x1c
    uint16_t m_e1e = 0;                     // +0x1e
    uint64_t m_e20 = 0xffff;                // +0x20
    uint64_t m_e28 = UINT64_MAX;            // +0x28
    uint64_t m_e30 = UINT64_MAX;            // +0x30
    uint64_t m_generation = UINT64_MAX;     // +0x38
    CTeamCS* m_cs;                          // +0x40
    uint64_t m_handle = 0xffff;             // +0x48 (handle; lock word in the high half)

    CComponentHandle(CncaGameSpaceMT* space, const SActorGUID& actor, CSymbol64 name = CSymbol64{UINT64_MAX})
    {
        Find(space, actor, name);
    }

    void Find(CncaGameSpaceMT* space, const SActorGUID& actor, CSymbol64 name);
    void RefreshCache() const;

    bool Valid() const
    {
        RefreshCache();
        CTeamCS* cs = m_cs;
        if (cs == nullptr || m_space == nullptr)
            return false;
        RefreshCache();
        typedef int (*IsComponentValidFn)(CTeamCS*, uint32_t);
        IsComponentValidFn isvalid = reinterpret_cast<IsComponentValidFn*>(*reinterpret_cast<void***>(cs))[0x1d0 / 8];
        return isvalid(cs, m_handle) != 0;
    }
};

namespace NRadGame {

class CR15NetGame {
public:
    uint8_t pad00[0xde];
    uint16_t m_numlocalusers;      // +0xde
    uint8_t pade0[0x178 - 0xe0];
    uint16_t m_localuserbits;      // +0x178
    uint8_t pad17a[0x2da0 - 0x17a];
    const uint64_t* m_netflags;    // +0x2da0

    SActorGUID UserActor(unsigned short user) const;
    template <class T>
    void Broadcast(const T& msg, const void* data, unsigned long long size, SPeer peer, unsigned long long flags);
};

struct SR15NetCaptureVolumeClaim {
    uint16_t occupants;   // bit per team slot
    uint16_t claimers;
    float progress;
};

struct SR15NetCaptureVolumeCI {
    uint8_t pad00[0x08];
    CMemBlock claims;          // +0x08
    uint64_t numclaims;        // +0x38
    uint16_t disabled : 1;     // +0x40
    uint16_t reset : 1;
    uint16_t dirty : 1;
    uint16_t pad40 : 13;
    uint8_t pad42[2];
    uint16_t possession;       // +0x44
    uint16_t claimingteam;     // +0x46
    float capturetime;         // +0x48
    uint32_t involume;         // +0x4c

    SR15NetCaptureVolumeClaim& Claim(uint16_t team) const
    {
        return static_cast<SR15NetCaptureVolumeClaim*>(claims.m_data)[team];
    }
};
static_assert(sizeof(SR15NetCaptureVolumeCI) == 0x50, "CI stride");

struct SNetComponentHandle {
    SCompactPoolHandle handle;
    uint32_t valid;
};

static inline SNetComponentHandle NetHandle(SCompactPoolHandle h)
{
    SNetComponentHandle n;
    n.handle = h;
    n.valid = 1;
    return n;
}

struct SR15NetCaptureVolumeUpdate {
    uint64_t gamespace;
    SNetComponentHandle hvol;
    uint16_t possession;
    uint16_t reset : 1;
    uint16_t disabled : 1;
    uint16_t pad12 : 14;
    uint16_t claimingteam;
    uint16_t pad16 = 0;
};

struct SComponentID {
    SActor actor;
    CSymbol64 component;
};

struct SHandleEntry {
    uint16_t slot;
    uint16_t generation;
};


static inline CSymbol64 TaggedSymbol(const char* literal)
{
    CSymbol64 symbol;
    symbol.value = *reinterpret_cast<const uint64_t*>(reinterpret_cast<uintptr_t>(literal) & ~uintptr_t{7});
    return symbol;
}

class CR15NetCaptureVolumeCS {
public:
    void Update();
    void UpdateClaims(SR15NetCaptureVolumeCI& ci, CTransfQ w2lvl, SCompactPoolHandle hvol);

    void* vtable_;
    uint8_t pad08[0x80 - 0x08];
    CncaGameSpace* m_gamespace;          // +0x80
    uint8_t pad88[0xb8 - 0x88];
    CR15NetGame* m_net;                  // +0xb8
    uint8_t padc0[0xd0 - 0xc0];
    SHandleEntry* m_handlemap;           // +0xd0
    uint8_t padd8[0xe0 - 0xd8];
    uint16_t* m_compacttosparse;         // +0xe0
    uint8_t pade8[0xfc - 0xe8];
    uint16_t m_count;                    // +0xfc
    uint8_t padfe[0x100 - 0xfe];
    SR15NetCaptureVolumeCI* m_data;      // +0x100

    SCompactPoolHandle HandleFromCompactIndex(uint16_t i) const
    {
        uint16_t sparse = m_compacttosparse[i];
        SCompactPoolHandle h;
        h.index = sparse;
        h.generation = m_handlemap[sparse].generation;
        return h;
    }

    const SR15NetCaptureVolumeCI& Get(SCompactPoolHandle h) const
    {
        return m_data[m_handlemap[h.index].slot];
    }

    SComponentID ComponentID(SCompactPoolHandle h)
    {
        typedef SComponentID (*ComponentIDFn)(CR15NetCaptureVolumeCS*, SCompactPoolHandle);
        return reinterpret_cast<ComponentIDFn*>(vtable_)[0x1e0 / 8](this, h);
    }

    void SendEvent(const char* event, SCompactPoolHandle h)
    {
        m_gamespace->SendComponentEventGlobal(TaggedSymbol(event), ComponentID(h).actor, ComponentID(h).component, 1);
    }

    // Exactly one team claims the volume: `team` has claimers and no other team has any.
    bool SoleClaimant(SCompactPoolHandle h, uint16_t team) const
    {
        for (uint16_t t = 0; t < 2; ++t) {
            uint16_t claimers = Get(h).Claim(t).claimers;
            if (t == team) {
                if (claimers == 0)
                    return false;
            } else if (claimers != 0) {
                return false;
            }
        }
        return true;
    }
};

static inline uint16_t TeamAlignment(const CComponentHandle<CTeamCS>& team)
{
    team.RefreshCache();
    const CTeamCS* cs = team.m_cs;
    team.RefreshCache();
    uint32_t alignment = cs->m_data[cs->m_handlemap[static_cast<uint16_t>(team.m_handle)].slot].alignment;
    if (alignment != 0xffffffffu) {
        if (alignment & 1)
            return 0;
        if ((alignment >> 1) & 1)
            return 1;
    }
    return 0xffff;
}

void CR15NetCaptureVolumeCS::Update()
{
    CR15NetGame* net = m_net;
    uint64_t netflags = *net->m_netflags;
    if ((netflags & 2) != 0 || ((netflags & 4) == 0 && (netflags & 0x40) != 0)) {
        CTransfQ w2lvl;
        m_gamespace->ComputeWorldToLevel(w2lvl);
        CClock* clock = m_gamespace->clock;
        if (clock == nullptr)
            clock = m_gamespace->GlobalClock();
        float dt = clock->timedelta;
        for (uint16_t comp = 0; comp < m_count; ++comp) {
            SR15NetCaptureVolumeCI& ci = m_data[comp];
            SCompactPoolHandle hvol = HandleFromCompactIndex(comp);
            if (!ci.disabled) {
                UpdateClaims(ci, w2lvl, hvol);
                uint16_t claiming = ci.claimingteam;
                if (claiming == 0xffff) {
                    for (uint16_t team = 0; team < 2; ++team) {
                        if (ci.possession != team && SoleClaimant(hvol, team)) {
                            ci.claimingteam = team;
                            SendEvent(DAT_032cf31a, hvol);
                            break;
                        }
                    }
                } else {
                    ci.dirty = 1;
                    float delta = SoleClaimant(hvol, claiming) ? dt : -dt;
                    float& progress = ci.Claim(claiming).progress;
                    progress += delta;
                    if (progress > 0.0f) {
                        if (progress >= ci.capturetime) {
                            ci.possession = claiming;
                            progress = 0.0f;
                            ci.claimingteam = 0xffff;
                            SendEvent(DAT_02cb195a, hvol);
                        }
                    } else {
                        progress = 0.0f;
                        ci.claimingteam = 0xffff;
                        SendEvent(DAT_032cf340, hvol);
                    }
                }
            } else if (ci.reset) {
                ci.reset = 0;
                ci.dirty = 1;
            }
            if (ci.dirty) {
                SR15NetCaptureVolumeUpdate msg;
                msg.gamespace = m_gamespace->id;
                msg.hvol = NetHandle(hvol);
                msg.possession = ci.possession;
                msg.reset = ci.reset;
                msg.disabled = ci.disabled;
                msg.claimingteam = ci.claimingteam;
                m_net->Broadcast<SR15NetCaptureVolumeUpdate>(msg, ci.claims.Get(), ci.numclaims * sizeof(SR15NetCaptureVolumeClaim),
                                                             SPeer::kAllPeers, CBroadcaster::kReliable);
                ci.dirty = 0;
            }
        }
        return;
    }

    CComponentHandle<CTeamCS> team(m_gamespace, net->m_numlocalusers != 0 ? net->UserActor(0) : SActorGUID());
    if (team.Valid()) {
        uint16_t playerteam = TeamAlignment(team);
        if (playerteam == 0xffff)
            return;
        uint16_t playerteamslot = m_net->m_numlocalusers == 0 ? 0xffff : (m_net->m_localuserbits >> 5) & 0x1f;
        for (uint16_t comp = 0; comp < m_count; ++comp) {
            SR15NetCaptureVolumeCI& ci = m_data[comp];
            if (ci.disabled)
                continue;
            SCompactPoolHandle hvol = HandleFromCompactIndex(comp);
            bool involume = (ci.Claim(playerteam).occupants & (1u << playerteamslot)) != 0;
            if (involume) {
                if (ci.involume == 0)
                    SendEvent(DAT_032cf3d5, hvol);
            } else if (ci.involume != 0) {
                SendEvent(DAT_032cf3fe, hvol);
            }
            ci.involume = involume;
        }
        return;
    }
    NWriteLog::WriteLog(NWriteLog::kWarning, 0, "Couldn't find team component on the player actor!");
}

} // namespace NRadGame
} // namespace NRadEngine
