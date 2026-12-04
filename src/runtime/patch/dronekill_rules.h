#pragma once
// The drone kill rules, for both builds (#2359): the drone's symbols, its chase velocity, the gun table the port follows, the group
// table (a release opens a group, the drone's other components join it, a pending list holds the ones that come first, a dead group's
// component is held off for the swallow window, a kill picks a group by its damageable index, the drone's own end marks its group dead),
// the explosion queue and the expiry. It reads no memory and calls nothing of the game's, so it needs no Env: the inputs a caller
// supplies are the arguments (its clock in ms, its actor id, its game space, its own per-component and per-group payload). Each caller
// keeps its own lock around every call, its own hooks, its own enable, disable and swallow mechanism and its own log lines:
// runtime/combat/bindings/drone_observers.cpp on PC (EnableEnterHook, AddTouch, Shutdown, ExpiredDamageable, DeathHook, SetGun,
// GunShown, TouchLive, ChaseTarget) and quest/combat/dronekill.cpp on Quest (EnterInScope, OnKilled, ChaseAfter; the due bits, the touch
// table and the chase slot table stay in quest/combat/dronekill_core.h). The PC GTest (runtime/tests/test_dronekill_rules.cpp) and the
// Quest host test (quest/tests/dronekill_test.cpp) both compile this one definition.
//
// What each rule rests on (ReVault project echovr; node id, grade):
//   - The four named symbols (kDamageable, kTouchInteract, kNcaModel, kNcaPhysics) are compile-time CSymbol64 literals of echovr.exe,
//     stored as [u64 hash]["OlPrEfIx"][name] in .rdata (the k*LiteralVa below hold the address of each literal's hash), and the hash
//     is CSymbol64::Lookup, echovr.exe 0x1400ce120: node 100895283, grade H. The test hashes each k*Name with EchoVR::CSymbol64Hash
//     and decodes the eight bytes read at each literal.
//   - kGun and kNcaModel are the system and component the drone script (scripts 221a0a3a2e56d247) writes into an enable-component node's
//     data to show and hide its gun: 0x1800077c0 (enable 1), node 100895277, grade M; 0x180006640 (enable 0), node 100895278, grade M.
//     kTouchInteract is the system and component of its touch-off node, 0x180008500: node 100895279, grade M. The data words are the ones
//     CEnableComponentNode::Enter reads (combat/drone/drone_observer_rules.h, node 100895210).
//   - kSatellite is written as a component symbol by scripts 190ed14fe6c74dd3 at 0x18000e9f0: node 100895280, grade L (the node's type
//     is not resolved).
//   - kDroneActor and kPort: no instruction and no decompiled line in any of the 1,041 binaries of the project holds either value; the
//     drone script takes its actor word from its owner at run time. Their game basis is open, #3004.
//   - kCtxDataBlockOffset: SpawnParticleEffectNode's update, echovr.exe 0x140de5210, loads the node context's data block at +0xB0:
//     node 100895253, grade H (combat/drone/drone_death_fx_rules.h decodes the instruction bytes).
//   - Everything else has no game counterpart and is the runtime's own: the chase velocity is a velocity the runtime computes and writes
//     for a drone that has a target (ChaseTarget); the gun table, the group table, the pending list, the swallow window, the explosion
//     queue and its hold are the runtime's bookkeeping of the enable nodes it observes, so that a drone's components go off with it and
//     its explosion runs outside a script node. Their values are this runtime's choices, pinned by the tests so a change is deliberate.
//     The six table capacities are literals with no game record (A13.9), #3005.
// The rule ids D1 to D11 below are this header's; the tests name them:
//   - D1: a chase whose distance is below kChaseMinDist gives no velocity. The Quest's `dist2 < 1e-6f` gives the same answer for every
//     float (each non-negative finite float was checked).
//   - D2: a drone or target position that is not finite, or a distance that is not, gives no velocity.
//   - D3: gun key 0 is ignored by Set and unknown to Shown.
//   - D4: the gun table takes a key; both callers pass the node's actor symbol, and a kill hides kDroneActor's state.
//   - D5, D6: 16 pending components; a full list is emptied whole before the new one is added.
//   - D7, D9: the first live group in table order for an actor and for a kill; release time, first in table order on a tie, for the
//     newest and the oldest.
//   - D8: the swallow window includes 25000 ms.
//   - D10: a non-zero game space unlike the table's clears the groups and the pending list; 0 is unknown and clears nothing. PC passes 0.
//   - D11: one dead-marking call by (system, handle); PC calls it at the drone's expiry and its server death, the Quest when a drone node
//     turns kDamageable off.
// The non-finite guard assumes IEEE 754 floating point: building with -ffast-math or -ffinite-math-only removes it.
#include <math.h>
#include <stdint.h>

#include <cmath>

namespace nevr_dronekill {

// ---- the symbols (CSymbol64)
constexpr uint64_t kDroneActor = 0x10E40287A9BF5A13ull;     // the drone actor (no basis in the binaries: #3004)
constexpr uint64_t kDamageable = 0xC9DC08CFC2F5920Full;     // R14NetDamageable: its ON is a release
constexpr uint64_t kTouchInteract = 0x2E40131422F7B1FCull;  // R14TouchInteract (drone script 0x180008500)
constexpr uint64_t kNcaModel = 0x38EE951A26FB816Aull;       // ncaModel (drone script 0x1800077c0, 0x180006640)
constexpr uint64_t kGun = 0x72F91FFFA17C3C8Cull;            // its gun (drone script 0x1800077c0, 0x180006640)
constexpr uint64_t kSatellite = 0x106C63A2927B7A4Dull;      // its satellite (190ed14fe6c74dd3 0x18000e9f0)
constexpr uint64_t kPort = 0x45B09F0FA9F7FA33ull;           // its port (no basis in the binaries: #3004)
// CSymbol64("ncaPhysics") (docs/quest/combat/drone_explosion.md): the first system the drone script turns off at its end. What the
// drone's graph uses that system for is not established.
constexpr uint64_t kNcaPhysics = 0x5B8CC538E22AD937ull;

// The names of the four symbols echovr.exe holds as literals, and the address of each literal's hash (CSymbol64::Lookup 0x1400ce120,
// node 100895283): the test hashes each name and decodes the bytes read there.
constexpr const char kDamageableName[] = "R14NetDamageable";
constexpr const char kTouchInteractName[] = "R14TouchInteract";
constexpr const char kNcaModelName[] = "ncaModel";
constexpr const char kNcaPhysicsName[] = "ncaPhysics";
constexpr uint64_t kDamageableLiteralVa = 0x1416D9A58;
constexpr uint64_t kTouchInteractLiteralVa = 0x141C44D68;
constexpr uint64_t kNcaModelLiteralVa = 0x1416D0D78;
constexpr uint64_t kNcaPhysicsLiteralVa = 0x1416D0D98;

// ---- the chase: the runtime's own velocity for a drone with a target (no game counterpart)
constexpr float kChaseSpeed = 7.0f;      // m/s at most
constexpr float kChaseDistance = 7.0f;   // m from the target it holds
constexpr float kChaseGain = 2.0f;       // speed per metre off that distance
constexpr float kChaseAbove = 0.5f;      // m above the target's position
constexpr float kChaseMinDist = 1e-3f;   // closer than this: no velocity (D1)

// p: the drone's position, q: the target's (both world). v: the velocity toward the point kChaseAbove above q, (dist - kChaseDistance) *
// kChaseGain clamped to +-kChaseSpeed. False, with v, distOut and speedOut left as they were, when dist < kChaseMinDist or
// dist is not finite (a NaN or infinite input gives a NaN or infinite dist).
inline bool ChaseVelocity(const float* p, const float* q, float* v, float* distOut = nullptr, float* speedOut = nullptr) {
    const float d[3] = { q[0] - p[0], q[1] + kChaseAbove - p[1], q[2] - p[2] };
    const float dist = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    if (!std::isfinite(dist)) return false;
    if (dist < kChaseMinDist) return false;
    float speed = (dist - kChaseDistance) * kChaseGain;
    speed = speed > kChaseSpeed ? kChaseSpeed : speed < -kChaseSpeed ? -kChaseSpeed : speed;
    for (int i = 0; i < 3; ++i) v[i] = d[i] / dist * speed;
    if (distOut) *distOut = dist;
    if (speedOut) *speedOut = speed;
    return true;
}

// ---- the gun table (runtime bookkeeping): the last gun state per key; full, the oldest goes
constexpr int kGuns = 32;
struct GunTable {
    struct Entry { uint64_t key = 0; uint32_t shown = 0; };
    Entry e[kGuns] = {};
    void Set(uint64_t key, uint32_t shown) {
        if (!key) return;                                                   // D3
        int slot = -1;
        for (int i = 0; i < kGuns && slot < 0; ++i) if (e[i].key == key) slot = i;
        for (int i = 0; i < kGuns && slot < 0; ++i) if (!e[i].key) slot = i;
        if (slot < 0) {                                                     // full: forget the oldest
            for (int i = 0; i + 1 < kGuns; ++i) e[i] = e[i + 1];
            slot = kGuns - 1;
        }
        e[slot].key = key;
        e[slot].shown = shown;
    }
    bool Shown(uint64_t key, uint32_t* shown) const {
        if (!key) return false;                                             // D3
        for (const Entry& x : e) if (x.key == key) { *shown = x.shown; return true; }
        return false;
    }
    void Clear() { for (Entry& x : e) x = Entry{}; }
};

// a kill hides the port: the drone symbol's state, whichever drone died (D4)
inline void HideGunOnKill(GunTable& t) { t.Set(kDroneActor, 0); }

// ---- the groups (runtime bookkeeping of the enable nodes the caller observes)
constexpr int kGroups = 8, kGroupComps = 20, kPending = 16;
constexpr uint64_t kPendingMs = 3000;   // a release takes pending components younger than this
constexpr uint64_t kJoinMs = 5000;      // a component joins the newest live group younger than this
constexpr uint64_t kSwallowMs = 25000;  // a dead group's component is held off up to and including this long after its release (D8)

struct None {};

// a component: (system, handle), when it was seen and the actor it was seen with (0 unknown); x: the caller's own
template <class CompX = None> struct Comp {
    uint64_t system = 0;
    uint32_t handle = 0;
    uint64_t at = 0, actor = 0;
    CompX x{};
};
// a drone's group: its damageable (system, handle) is comps[0]; opened: its release time; x: the caller's own
template <class CompX = None, class GroupX = None> struct Group {
    bool used = false, dead = false;
    uint64_t system = 0;
    uint32_t handle = 0;
    uint64_t opened = 0, actor = 0;
    int n = 0;
    Comp<CompX> comps[kGroupComps];
    GroupX x{};
};

// group: the slot (-1 none). comp: the component's index in that group (-1: not in it; for a swallow, the one held off).
// pendingJoined: pending components a release took. full: components not added because the group was full.
struct Verdict { int group = -1, comp = -1, pendingJoined = 0, full = 0; bool pending = false, swallowed = false, spaceCleared = false; };
struct DeadMark { int group = -1; bool wasAlive = false; };

template <class CompX = None, class GroupX = None> struct Groups {
    using C = Comp<CompX>;
    using G = Group<CompX, GroupX>;
    G g[kGroups];
    C pending[kPending];
    int pendingN = 0;
    uint64_t pendingDropped = 0;  // pending components forgotten when the list was full
    uint64_t space = 0;           // the game space of the table (0: none yet)
    uint32_t spaceClears = 0;

    void Clear() {
        for (G& x : g) x = G{};
        pendingN = 0;
    }
    // D10: a non-zero space unlike the table's empties it; true when it did
    bool ObserveSpace(uint64_t spaceNow) {
        bool cleared = false;
        if (spaceNow && space && spaceNow != space) { Clear(); ++spaceClears; cleared = true; }
        if (spaceNow) space = spaceNow;
        return cleared;
    }
    // the group whose damageable is (system, handle), any state; -1 none
    int Find(uint64_t system, uint32_t handle) const {
        for (int i = 0; i < kGroups; ++i) if (g[i].used && g[i].system == system && g[i].handle == handle) return i;
        return -1;
    }
    // Newest: this actor's first live group in table order (any age), else the live group released last and less than kJoinMs ago,
    // the first in table order on a tie; -1 none
    int Newest(uint64_t actor, uint64_t now) const {
        if (actor)
            for (int i = 0; i < kGroups; ++i) if (g[i].used && !g[i].dead && g[i].actor == actor) return i;
        int best = -1;
        for (int i = 0; i < kGroups; ++i)
            if (g[i].used && !g[i].dead && now - g[i].opened < kJoinMs && (best < 0 || g[i].opened > g[best].opened)) best = i;
        return best;
    }
    // Add: once per (system, handle). The component's index, or -1 when the group is full.
    int Add(int group, uint64_t system, uint32_t handle, uint64_t actor, uint64_t now, const CompX& x = CompX{}) {
        G& gr = g[group];
        for (int i = 0; i < gr.n; ++i) if (gr.comps[i].system == system && gr.comps[i].handle == handle) return i;
        if (gr.n >= kGroupComps) return -1;
        C& c = gr.comps[gr.n];
        c.system = system;
        c.handle = handle;
        c.at = now;
        c.actor = actor;
        c.x = x;
        return gr.n++;
    }
    // Swallowing: the first dead group in table order, released no more than kSwallowMs ago, that holds (system, handle); -1 none
    int Swallowing(uint64_t system, uint32_t handle, uint64_t now, int* comp) const {
        for (int i = 0; i < kGroups; ++i) {
            if (!g[i].used || !g[i].dead || now - g[i].opened > kSwallowMs) continue;
            for (int k = 0; k < g[i].n; ++k)
                if (g[i].comps[k].system == system && g[i].comps[k].handle == handle) {
                    if (comp) *comp = k;
                    return i;
                }
        }
        return -1;
    }
    // A release (the damageable goes on): the group of the same (system, handle), else the first free one, else the one released first
    // (the first in table order on a tie) starts again with the damageable, and takes the pending components younger than kPendingMs
    // whose actor or its own is unknown or which agree; older ones are forgotten, the others stay pending.
    Verdict Release(uint64_t system, uint32_t handle, uint64_t actor, uint64_t spaceNow, uint64_t now, const CompX& x = CompX{}) {
        Verdict r;
        r.spaceCleared = ObserveSpace(spaceNow);
        int s = Find(system, handle);
        if (s < 0) for (int i = 0; i < kGroups && s < 0; ++i) if (!g[i].used) s = i;
        if (s < 0) { s = 0; for (int i = 1; i < kGroups; ++i) if (g[i].opened < g[s].opened) s = i; }
        g[s] = G{};
        g[s].used = true;
        g[s].system = system;
        g[s].handle = handle;
        g[s].opened = now;
        g[s].actor = actor;
        Add(s, system, handle, actor, now, x);
        int kept = 0;
        for (int i = 0; i < pendingN; ++i) {
            const C p = pending[i];
            if (now - p.at >= kPendingMs) continue;
            if (!actor || !p.actor || p.actor == actor) {
                if (Add(s, p.system, p.handle, p.actor, p.at, p.x) < 0) ++r.full;
                ++r.pendingJoined;
            } else {
                pending[kept++] = p;
            }
        }
        pendingN = kept;
        r.group = s;
        r.comp = 0;
        return r;
    }
    // Any other component going on. A dead group's (Swallowing) is swallowed. Else, for a drone's (drone true), it joins Newest(actor)
    // when the actors agree (either unknown, or equal), else it waits in the pending list, which is emptied first when full (D6).
    // drone false: the swallow check only (PC: an enable that is not the drone script's).
    Verdict Enable(uint64_t system, uint32_t handle, uint64_t actor, uint64_t spaceNow, uint64_t now, bool drone, const CompX& x = CompX{}) {
        Verdict r;
        r.spaceCleared = ObserveSpace(spaceNow);
        int comp = -1;
        const int dead = Swallowing(system, handle, now, &comp);
        if (dead >= 0) {
            r.group = dead;
            r.comp = comp;
            r.swallowed = true;
            return r;
        }
        if (!drone) return r;
        const int s = Newest(actor, now);
        if (s >= 0 && (!actor || !g[s].actor || g[s].actor == actor)) {
            r.group = s;
            r.comp = Add(s, system, handle, actor, now, x);
            if (r.comp < 0) r.full = 1;
            return r;
        }
        if (pendingN == kPending) {   // D6: full, every pending component goes
            pendingDropped += static_cast<uint64_t>(pendingN);
            pendingN = 0;
        }
        C& c = pending[pendingN++];
        c.system = system;
        c.handle = handle;
        c.at = now;
        c.actor = actor;
        c.x = x;
        r.pending = true;
        return r;
    }
    // D11: the group whose damageable is (system, handle) is dead, whatever it was. wasAlive: it was not dead.
    DeadMark MarkDead(uint64_t system, uint32_t handle) {
        DeadMark m;
        m.group = Find(system, handle);
        if (m.group < 0) return m;
        m.wasAlive = !g[m.group].dead;
        g[m.group].dead = true;
        return m;
    }
    // KillIndex: the first live group in table order whose damageable index (the low 16 bits) is index's is dead; -1 none
    int KillIndex(uint32_t index) {
        for (int i = 0; i < kGroups; ++i)
            if (g[i].used && !g[i].dead && (g[i].handle & 0xffff) == (index & 0xffff)) {
                g[i].dead = true;
                return i;
            }
        return -1;
    }
    // LiveComp: (system, handle) is a component of a group that is not dead
    bool LiveComp(uint64_t system, uint32_t handle) const {
        for (const G& x : g) {
            if (!x.used || x.dead) continue;
            for (int k = 0; k < x.n; ++k) if (x.comps[k].system == system && x.comps[k].handle == handle) return true;
        }
        return false;
    }
};

// ---- the drone's explosion: the runtime's own queue (PC drone_observers.cpp QueueDeathFx / DeathFxDue / ExpiredDamageable, the Quest's dronekill.cpp)
// A dead drone's explosion runs at the next per-frame update, outside any script node. An expiry (the drone's own end) holds the first
// system its script turns off (kNcaPhysics) back, and turns it off kFxSoundHoldMs after the explosion was spawned; a shot-down drone's
// explosion holds nothing. (On the Quest the hold is a switch of its own, off by default: quest/combat/dronekill.h "The hold".)
constexpr int kFxSlots = 8;                  // explosions queued at once
constexpr int kFxHeld = 8;                   // held components per explosion
constexpr uint64_t kFxSoundHoldMs = 2500;    // the explosion's sound, then the held components off

// Ctx: the caller's explosion context (PC: the node context; Quest: the context, its group and index). Held: a held component.
template <class Ctx, class Held> struct FxQueue {
    struct Slot { bool used = false, spawned = false; uint64_t at = 0; Ctx ctx{}; int nheld = 0; Held held[kFxHeld]; };
    Slot s[kFxSlots];

    // the first free slot takes it (at most kFxHeld held components kept); false: all kFxSlots are taken, nothing was queued and the
    // caller turns its held components off now
    bool Queue(const Ctx& ctx, const Held* held, int nheld, uint64_t now) {
        for (Slot& x : s) {
            if (x.used) continue;
            x = Slot{};
            x.used = true;
            x.ctx = ctx;
            x.at = now;
            x.nheld = nheld < 0 ? 0 : nheld < kFxHeld ? nheld : kFxHeld;
            for (int i = 0; i < x.nheld; ++i) x.held[i] = held[i];
            return true;
        }
        return false;
    }
    // What is due at now: each explosion not yet spawned goes to spawn (its clock restarts at now); a slot with nothing held, or spawned
    // kFxSoundHoldMs or more ago, hands its held components to off and is freed. Returns the explosions written to spawn (at most
    // spawnCap); *nOff = the components written to off (at most offCap; the rest of a full off list are dropped with the slot).
    int Due(uint64_t now, Ctx* spawn, int spawnCap, Held* off, int offCap, int* nOff) {
        int n = 0, m = 0;
        for (Slot& x : s) {
            if (!x.used) continue;
            if (!x.spawned) {
                if (n >= spawnCap) continue;
                spawn[n++] = x.ctx;
                x.spawned = true;
                x.at = now;
            }
            if (now - x.at >= kFxSoundHoldMs || !x.nheld) {
                for (int i = 0; i < x.nheld && m < offCap; ++i) off[m++] = x.held[i];
                x = Slot{};
            }
        }
        *nOff = m;
        return n;
    }
    bool Any() const {
        for (const Slot& x : s) if (x.used) return true;
        return false;
    }
    void Clear() { for (Slot& x : s) x = Slot{}; }
};

// The expiry: the first-system off opens it; the damageable's off closes it. Then a drone that was alive, with an explosion context, has
// its explosion queued with the held components (none, when nothing was held); any other (already dead: shot down, its explosion then;
// or no context) has them off now. Both builds call OnDamageableOff.
enum class ExpiryAction { kQueue, kOffNow };
inline ExpiryAction OnDamageableOff(bool alive, bool open, bool haveCtx) {
    return alive && open && haveCtx ? ExpiryAction::kQueue : ExpiryAction::kOffNow;
}
// The Quest's let-go (quest/combat/dronekill.cpp FxTick): a hold no damageable off closed within kFxSoundHoldMs of its opening is let go
// (turned off) then. PC does not call it: its hold lives in the one script call on one thread (bindings/drone_observers.cpp t_expiry), from the
// first-system off to that thread's damageable off, and a next first-system off on that thread lets an unfinished one go.
inline bool ExpiryLetGo(bool open, uint64_t opened, uint64_t now) { return open && now - opened >= kFxSoundHoldMs; }

// The released context. A drone's explosion context is kept at its release, and its node reads its data block at +0xB0 (echovr.exe
// 0x140de5210 SpawnParticleEffectNode's update, node 100895253 grade H: `MOV RBX, [RCX+0xB0]` at 0x140de5227, then `mov [rbx], -1` at
// 0x140de52d3 on state 0). A block of 0 is a context released before the drone died: a replay through it writes to address 0 and the game dies with
// no BugSplat. PC reads the word under its own guard (bindings/drone_observers.cpp CtxUsable) and skips the replay when this is false. KNOWN-WRONG #2790:
// the Quest's RunExplosion (quest/combat/dronekill.cpp) does not read the word or call this yet; its drone library is not in revault.
constexpr uint64_t kCtxDataBlockOffset = 0xB0;
inline bool CtxDataBlockUsable(uint64_t dataBlock) { return dataBlock != 0; }

}  // namespace nevr_dronekill
