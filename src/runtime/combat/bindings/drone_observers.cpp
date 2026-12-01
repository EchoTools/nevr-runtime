// PC binding of the DRONE ordnance's observers (runtime/combat/drone.h). Ported from he_is_the_cat's dronefix.cpp (read as text at
// 82ad7ba): InstallDeathRule, Hooked_EnableComp, Revive, Shutdown, ExpiryHold, ExpiredDamageable, Hooked_Death, DroneFix_Killed,
// InstallEnableMirror, Hooked_EnableEnter, InstallGrabRule, Hooked_Disable, TouchLive, SafeDisable, LockedOn, InstallMuzzle,
// Hooked_FireLocal, MuzzleTransform, AfterBulletSpawn, InstallChase, Hooked_Attack, ChaseTarget, DroneHitsDue, QueueDeathFx,
// SpawnDeathFx, DeathFxDue, WallFxDue and TickFrame. Installed by combat.cpp with combat.drone on.
//
// The decisions are the pure rules: runtime/patch/dronekill_rules.h (the drone groups, the gun table, the explosion queue, the expiry,
// the chase velocity), runtime/patch/dronemuzzle_rules.h (the muzzle move and the frame time), runtime/patch/ecfx_rules.h (NEUTRON's
// drain), combat/drone/drone_death_fx_rules.h (the queue outcome and the replay order), combat/drone/drone_tracer_rules.h (the
// tracer) and combat/drone/drone_hit_sphere_rules.h (the hit sphere). This file reads the game, calls it and logs.
//
// The addresses: combat/drone/drone_kill_targets.h (the component enable and the death announcement), combat/drone/
// drone_observer_targets.h (CEnableComponentNode::Enter, AttackTarget, Component_Disable, the set-velocity, target-transform,
// deferred-queue and bullet-damage callees), combat/drone/drone_muzzle_targets.h (FireBulletLocal and its transform call site),
// runtime/combat/bullet_spawn_hook.h (the bullet spawn's one detour, shared with PowerBoost) and combat/drone/drone_script_rules.h
// (the death token). Each hook checks its target's bytes, passes the write gate and goes through PatchDetour (N84, N126); a mismatch is
// one Warning with Rule 6's fields and that behaviour stays stock.
//
// The record layouts (the offsets into the game's component records below) are his reading; each is named where it is used.
//
// Not a full replacement of any game function: the hooked functions are per event (a component enabled or disabled, a death, an enable
// node, a shot, a spawn), except AttackTarget, which runs per drone per frame while it has a target (drone_observer_targets.h: INFERRED,
// not measured). Its wrapper calls the game's AttackTarget and then adds a deferred velocity; replacing it needs the AttackTarget body
// (bindings/attack_target.cpp), whose install gate refuses while four vtable sites are open (#2859). Debt under ADR 0038 decision 4 and
// ADR 0051 rule 5: the AttackTarget wrapper's call rate is not measured; the row ends when the body replaces it.
//
// The muzzle is a checked byte patch (FireBulletLocal's call of CTransformCS::get re-pointed to a stub near the image). A hook on
// CTransformCS::get would run for every transform read in the game; the FireBulletLocal body that would carry the move instead
// (bindings/fire_bullet_local.cpp) refuses to install while nineteen of its callees are open (#2851). Debt under the same rules; the
// row ends when that body is installed.
#include <winsock2.h>
#include <windows.h>

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <optional>
#include <string>

#include "combat/drone/drone_death_fx_rules.h"
#include "combat/drone/drone_hit_sphere_rules.h"
#include "combat/drone/drone_kill_targets.h"
#include "combat/drone/drone_muzzle_targets.h"
#include "combat/drone/drone_observer_rules.h"
#include "combat/drone/drone_observer_targets.h"
#include "combat/drone/drone_script_rules.h"
#include "combat/drone/drone_tracer_rules.h"
#include "core/burst_then_count.h"
#include "core/logging.h"
#include "nevr/pc/nevr_common.h"
#include "runtime/combat/bullet_spawn_hook.h"
#include "runtime/combat/combat_edge.h"
#include "runtime/combat/drone.h"
#include "runtime/combat/fault_contain.h"
#include "runtime/combat/wall_script.h"
#include "runtime/combat/write_gate.h"
#include "runtime/hook/patching.h"
#include "runtime/hook/process_memory.h"
#include "runtime/patch/dronekill_rules.h"
#include "runtime/patch/dronemuzzle_rules.h"
#include "runtime/patch/ecfx_rules.h"

namespace nevr_combat::drone {
namespace {

namespace dk = nevr_dronekill;
namespace dm = nevr_dronemuzzle;
namespace fx = nevr_ecfx;
namespace obs = nevr_combat_drone_observers;
namespace kt = nevr_combat_drone_kill;
namespace mz = nevr_drone_muzzle;
namespace hit = nevr_drone_hit;
namespace dfx = nevr_drone_death_fx;
namespace trc = nevr_drone_tracer;
namespace dsr = nevr_drone_script;
using ::nevr_combat::contain::Contained;

// ---- the game's record layouts (his reading in dronefix.cpp) ---------------------------------------------------------------------
// A component system: the handle table (u16 slot at +0, the second u16 at +2, 4 bytes an entry) and the records.
constexpr std::size_t kSysHandleTable = 0xc8;
constexpr std::size_t kSysRecords = 0xf8;
constexpr std::size_t kSysEnabledSlots = 0xd8;  // u16 slots, dense order
constexpr std::size_t kSysCount = 0xf4;         // u16
constexpr std::size_t kHandleEntryBytes = 4;
constexpr std::size_t kHandleSecondHalf = 2;
constexpr std::uint32_t kIndexMask = 0xffff;
constexpr std::uint32_t kHandleHighShift = 16;
// The vtable slot a component system answers "the actor that owns this component" with: (system, &out, handle). FACT for the slot on
// PC: FireBulletLocal calls [RAX+0x1e0] for ComponentOwner at 0x140CE2955 (bindings/fire_bullet_local.cpp kPcSlotComponentOwner).
constexpr std::size_t kComponentOwnerSlot = 0x1e0;
constexpr std::size_t kOwnerOutWords = 2;  // the out buffer the call writes the actor handle into (his reading: two words)
// The team system's "component of this actor" slot: (system, &out, actor, ~0) -> its index. His reading only (not read here).
constexpr std::size_t kTeamOfActorSlot = 0x1a8;
// CR15NetDamageableCS: the slot table (+0xd0, u16 per index, 4 bytes an entry), the records (+0x100, 0xb8 bytes), the class data
// (+0xc0 -> table of 0x38-byte rows; a record's u16 at +0 picks its row, whose +0x24 is the full health).
constexpr std::size_t kDamSlotTable = 0xd0;
constexpr std::size_t kDamRecords = 0x100;
constexpr std::size_t kDamRecordBytes = 0xb8;
constexpr std::size_t kDamClassData = 0xc0;
constexpr std::size_t kDamClassRowBytes = 0x38;
constexpr std::size_t kDamClassFullHealth = 0x24;
constexpr std::size_t kDamFlags = 2;      // byte: hit::kRecordDeadFlag is the dead bit
constexpr std::size_t kDamHealth = 0x20;  // float
// CR15NetAutoTargetCS records (0x90 bytes): +0x63 has a target, +0x7c the drone's transform, +0x80 the target's index, +0x84 the
// drone's physics index, +0x88 the target's system. The system's +0x130 is its transform system, +0x138 its physics system, whose
// +0x80 holds the deferred queue at +0x170.
constexpr std::size_t kAtRecordBytes = 0x90;
constexpr std::size_t kAtHasTarget = 0x63;
constexpr std::size_t kAtTransform = 0x7c;
constexpr std::size_t kAtTargetIndex = 0x80;
constexpr std::size_t kAtPhysicsIndex = 0x84;
constexpr std::size_t kAtTargetSystem = 0x88;
constexpr std::size_t kAtTransforms = 0x130;
constexpr std::size_t kAtPhysics = 0x138;
constexpr std::size_t kPhysicsOwner = 0x80;
constexpr std::size_t kOwnerDeferredQueue = 0x170;
// The bullet system's records (0x298 bytes): +0x20 its team system, +0x28 its team index, +0x30 / +0x38 its transform system and
// index, +0xb4 flags (hit::kBulletHitFlag), +0xc8 the spawn time, +0x11c the shooter's velocity, +0x128 the shooter's position, +0x134
// the start point. BULLET_DAMAGE reads the same table, records and stride (drone_observer_targets.h).
constexpr std::size_t kBulletRecordBytes = 0x298;
constexpr std::size_t kBulletTeamSystem = 0x20;
constexpr std::size_t kBulletTeamIndex = 0x28;
constexpr std::size_t kBulletTransforms = 0x30;
constexpr std::size_t kBulletTransformIndex = 0x38;
constexpr std::size_t kBulletFlags = 0xb4;
constexpr std::size_t kBulletSpawned = 0xc8;
constexpr std::size_t kBulletShooterVelocity = 0x11c;
constexpr std::size_t kBulletShooterPosition = 0x128;
constexpr std::size_t kBulletStart = 0x134;
// The team system: its slot table (+0xd0, as the damageable's) and its records (+0x100, 0xc bytes; +4 its flags: bit 0 team 0, bit 1
// team 1; all ones is unknown).
constexpr std::size_t kTeamSlotTable = 0xd0;
constexpr std::size_t kTeamRecords = 0x100;
constexpr std::size_t kTeamRecordBytes = 0xc;
constexpr std::size_t kTeamRecordFlags = 4;
constexpr std::uint32_t kTeamBits = 3;
constexpr std::uint32_t kTeamUnknown = 0xffffffffu;
// A node context's state word (cleared round each replay) and a wall's script data ([[ctx]+0x68]).
constexpr std::size_t kCtxState = dsr::kCtxState;
constexpr std::size_t kWallData = 0x68;
// The death token's last-context field (combat/drone/drone_script_rules.h), and the two stubs after it.
constexpr std::size_t kTokenStubs = 2;

// ---- limits of his tables and lines -------------------------------------------------------------------------------------------
constexpr std::size_t kAtHandles = 8;          // auto-target handles remembered from shots
constexpr std::size_t kInstanceCtxs = 16;      // drone script instances' explosion contexts
constexpr std::size_t kInstanceHashDivisor = 16;
constexpr std::size_t kTouches = 16;           // held touch interacts
constexpr std::size_t kChases = 16;
constexpr std::size_t kTargets = 8;            // drones tested by the hit sphere per frame
constexpr std::size_t kBulletsSeen = 1024;     // bullet records the hit sphere follows
constexpr std::size_t kDroneShots = 64;        // the drones' own bullets, so the sphere skips them
constexpr std::size_t kExpiryHeld = 8;
constexpr std::uint64_t kLockOnWindowMs = 120000;  // a held touch interact older than this is not taken by a first shot
constexpr std::uint64_t kAtHandleFreshMs = 25000;  // an auto-target handle not seen for this long is not a live drone's
constexpr LONG kShotLines = 40;
constexpr LONG kTracerLines = 3;
constexpr LONG kChaseLines = 5;
constexpr LONG kHitLines = 40;
constexpr LONG kMirrorLines = 5;
constexpr LONG kCtxMissLines = 10;
constexpr unsigned kWallBurst = 16;
constexpr std::uint64_t kLineWindowMs = 10000;
constexpr float kMsPerSecond = 1000.0f;
constexpr float kStartFps = 90.0f;

// CTransformCS::get's output: rotation (x, y, z, w), then position.
struct Pose {
  float q[hit::kQuatComponents];
  float p[hit::kAxes];
  float s;
};
using TransformGetFn = Pose*(__fastcall*)(void* transforms, Pose* out, std::uint32_t index);
using ComponentFn = void(__fastcall*)(void* system, std::uint32_t index, std::uint16_t flag);
using DeathFn = void(__fastcall*)(void* cs, std::uint32_t index);
using EnableEnterFn = void(__fastcall*)(void* node, const std::uint64_t* data);
using FireLocalFn = void(__fastcall*)(void* cs, std::uint32_t handle, const float* velocity, int remote);
using AttackFn = void(__fastcall*)(std::uint8_t* cs, std::uint32_t handle);
using TargetPoseFn = Pose*(__fastcall*)(void* system, Pose* out, std::uint32_t index);
using DeferFn = void(__fastcall*)(std::uintptr_t queue, void* system, void* method, std::uint32_t index, const float* value);
using BulletDamageFn = float(__fastcall*)(void* bullets, std::uint32_t handle);
using StubFn = void(__fastcall*)(void* ctx);

template <class T>
T At(const void* p, std::size_t off) {
  T v;
  std::memcpy(&v, static_cast<const std::uint8_t*>(p) + off, sizeof v);
  return v;
}
template <class T>
void Put(void* p, std::size_t off, const T& v) {
  std::memcpy(static_cast<std::uint8_t*>(p) + off, &v, sizeof v);
}
std::uint64_t SysKey(const void* p) { return static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(p)); }
void* SysPtr(std::uint64_t k) { return reinterpret_cast<void*>(static_cast<std::uintptr_t>(k)); }
std::uint16_t SlotOf(const void* sys, std::uint32_t handle) {
  return At<std::uint16_t>(At<const std::uint8_t*>(sys, kSysHandleTable), (handle & kIndexMask) * kHandleEntryBytes);
}

// ---- state -------------------------------------------------------------------------------------------------------------------
std::uint8_t* g_base = nullptr;
bool g_isServer = false;
bool g_started = false;

ComponentFn g_realEnable = nullptr;
DeathFn g_realDeath = nullptr;
DeathFn g_death = nullptr;  // the death announcement's entry: a call passes through the death hook, as a 0-health hit's does
ComponentFn g_realDisable = nullptr;
EnableEnterFn g_realEnableEnter = nullptr;
FireLocalFn g_realFireLocal = nullptr;
AttackFn g_realAttack = nullptr;
TransformGetFn g_transformGet = nullptr;
TargetPoseFn g_targetPose = nullptr;
DeferFn g_defer = nullptr;
void* g_setVelocity = nullptr;
BulletDamageFn g_bulletDamage = nullptr;

thread_local const float* t_velocity = nullptr;  // the shot FireBulletLocal is making
thread_local int t_remote = 0;
thread_local int t_droneEnable = 0;  // 1: a drone component going on, 2: its damageable (a release)
thread_local void* t_node = nullptr; // the drone script node inside the enable hook
thread_local bool t_capture = false; // the drone's touch interact is being turned off by its script
thread_local int t_expiryStep = 0;   // 1: the drone's physics system going off, 2: its damageable

void* volatile g_atCs = nullptr;      // the auto-target system (from a shot or an attack)
void* volatile g_bulletCs = nullptr;  // the bullet system (from a spawn)

struct AtHandle {
  std::uint32_t handle;
  ULONGLONG seen;
};
AtHandle g_atHandles[kAtHandles];
SRWLOCK g_atLock = SRWLOCK_INIT;

struct InstanceCtx {
  void* instance;
  void* ctx;
};
InstanceCtx g_ctxs[kInstanceCtxs];
SRWLOCK g_ctxsLock = SRWLOCK_INIT;
volatile LONG g_ctxMisses = 0;

struct Comp {
  void* system;
  std::uint32_t index;
};
struct PcGroup {
  void* ctx = nullptr;  // a node context of the drone's script, kept at its release: its explosion's
};
dk::Groups<dk::None, PcGroup> g_groups;
SRWLOCK g_dronesLock = SRWLOCK_INIT;
dk::GunTable g_guns;
SRWLOCK g_gunsLock = SRWLOCK_INIT;
volatile ULONGLONG g_lastDeath = 0;

dk::FxQueue<void*, Comp> g_fx;
SRWLOCK g_fxLock = SRWLOCK_INIT;

struct Expiry {
  void* ctx;
  int nsound;
  Comp sound[kExpiryHeld];
  bool open;
};
thread_local Expiry t_expiry = {};

struct TouchRec {
  void* system;
  std::uint32_t index;
  std::uint32_t handle;
  ULONGLONG deployed;
  bool locked;
};
TouchRec g_touch[kTouches];
SRWLOCK g_touchLock = SRWLOCK_INIT;

struct Chase {
  std::uint8_t* cs;
  std::uint16_t index;
  bool moving;
};
Chase g_chase[kChases];  // the auto-target update's thread only

struct BulletSeen {
  float spawned;
  hit::Vec3 p;
  bool done;
  bool drone;
};
BulletSeen g_seen[kBulletsSeen];
struct DroneShot {
  void* rec;
  float spawned;
};
DroneShot g_droneShots[kDroneShots];
volatile LONG g_droneShotNext = 0;

LARGE_INTEGER g_qpf{};
LARGE_INTEGER g_lastFrame{};
volatile float g_frameDt = 1.0f / kStartFps;  // his starting frame time, until the first two frames measure one

fx::Drain g_wallDrain;  // the follow update only
SRWLOCK g_wallLinesLock = SRWLOCK_INIT;
nevr::BurstThenCount g_wallLines{kWallBurst, kLineWindowMs};
std::uint64_t g_wallRefused = 0;
std::uint64_t g_wallNoWall = 0;
std::atomic<bool> g_wallLinesPending{false};

volatile LONG g_muzzleShots = 0, g_tracers = 0, g_chases = 0, g_sphereHits = 0, g_mirrored = 0;

// ---- lookups -------------------------------------------------------------------------------------------------------------------

// An auto-target handle seen in a shot: the hit sphere tests the drones whose handles were seen lately (the server's auto-target
// list is empty, so this is how it finds the live drones' components).
void NoteAtHandle(std::uint32_t handle) {
  AcquireSRWLockExclusive(&g_atLock);
  AtHandle* slot = nullptr;
  for (AtHandle& h : g_atHandles)
    if (h.handle == handle && h.seen) slot = &h;
  if (slot == nullptr)
    for (AtHandle& h : g_atHandles)
      if (slot == nullptr || h.seen < slot->seen) slot = &h;
  *slot = {handle, GetTickCount64()};
  ReleaseSRWLockExclusive(&g_atLock);
}

// The node context of the drone whose script node `node` is (its explosion's). The drone script's dispatcher leaves the context of
// the last node ANY drone ran in the death token, so with two drones out it can be the other one's: the token's context is taken only
// when its script instance (its first word) is this node's, and kept per instance for when it is not.
void* DroneCtx(void* node, bool quiet) {
  void* instance = nullptr;
  void* last = nullptr;
  void* lastInstance = nullptr;
  const bool read = Contained([&] {
    instance = At<void*>(node, 0);
    last = At<void*>(g_base + dsr::kTokenRva, dsr::kTokenLastCtx);
    if (last != nullptr) lastInstance = At<void*>(last, 0);
  });
  if (!read || instance == nullptr) return nullptr;
  void* ctx = nullptr;
  AcquireSRWLockExclusive(&g_ctxsLock);
  InstanceCtx* slot = nullptr;
  for (InstanceCtx& e : g_ctxs)
    if (e.instance == instance) {
      slot = &e;
      break;
    }
  if (last != nullptr && lastInstance == instance) {
    if (slot == nullptr)
      for (InstanceCtx& e : g_ctxs)
        if (e.instance == nullptr) {
          slot = &e;
          break;
        }
    if (slot == nullptr) slot = &g_ctxs[reinterpret_cast<std::uintptr_t>(instance) / kInstanceHashDivisor % kInstanceCtxs];
    *slot = {instance, last};
    ctx = last;
  } else if (slot != nullptr) {
    ctx = slot->ctx;
  } else {
    ctx = last;  // none of its own yet: the last one
  }
  ReleaseSRWLockExclusive(&g_ctxsLock);
  if (!quiet && ctx != last && InterlockedIncrement(&g_ctxMisses) <= kCtxMissLines) {
    Log(EchoVR::LogLevel::Debug,
        "[NEVR.COMBAT] drone script instance=%p last_node_instance=%p (the last node was another drone's; its own context kept "
        "from before is used)",
        instance, lastInstance);
  }
  return ctx;
}

// The actor a component belongs to: drones run two scripts each, so their parts are told apart by actor, not by script. 0: unread.
std::uint64_t ActorOf(void* system, std::uint32_t index) {
  std::uint64_t actor = 0;
  Contained([&] {
    using OwnerFn = std::uint64_t*(__fastcall*)(void*, std::uint64_t*, std::uint32_t);
    std::uint64_t out[kOwnerOutWords] = {};
    const auto owner = reinterpret_cast<OwnerFn>(At<void**>(system, 0)[kComponentOwnerSlot / sizeof(void*)]);
    actor = *owner(system, out, index);
  });
  return actor;
}

std::uint8_t* DamageRecord(std::uint8_t* cs, std::uint32_t index) {
  const std::uint16_t slot = At<std::uint16_t>(At<std::uint8_t*>(cs, kDamSlotTable), (index & kIndexMask) * kHandleEntryBytes);
  return At<std::uint8_t*>(cs, kDamRecords) + slot * kDamRecordBytes;
}

// A release: the drone's damageable back to full health and not dead (nothing else ever revives an ordnance).
void Revive(std::uint8_t* cs, std::uint32_t index) {
  float health = 0.0f;
  const bool ok = Contained([&] {
    std::uint8_t* rec = DamageRecord(cs, index);
    const std::uint8_t* row = At<std::uint8_t*>(At<std::uint8_t*>(cs, kDamClassData), 0) + At<std::uint16_t>(rec, 0) * kDamClassRowBytes;
    health = At<float>(row, kDamClassFullHealth);
    Put(rec, kDamHealth, health);
    rec[kDamFlags] = static_cast<std::uint8_t>(rec[kDamFlags] & ~hit::kRecordDeadFlag);
  });
  if (ok) {
    Log(EchoVR::LogLevel::Info, "[NEVR.COMBAT] drone deployed drone=%u health=%.0f (a new life: full health, not dead)",
        index & kIndexMask, static_cast<double>(health));
  } else {
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.COMBAT] drone deployed drone=%u revive=unreadable (its damageable record could not be read; it keeps its last health)",
        index & kIndexMask);
  }
}

// ---- the death explosion ----------------------------------------------------------------------------------------------------------

bool CtxUsable(void* ctx) {
  std::uint64_t block = 0;
  if (ctx != nullptr) Contained([&] { block = At<std::uint64_t>(ctx, dk::kCtxDataBlockOffset); });
  return dfx::CtxUsableOf(ctx != nullptr, block);
}

void QueueDeathFx(void* ctx, const Comp* sound, int nsound) {
  AcquireSRWLockExclusive(&g_fxLock);
  const bool queued = g_fx.Queue(ctx, sound, nsound, GetTickCount64());
  ReleaseSRWLockExclusive(&g_fxLock);
  if (dfx::QueueOutcomeOf(queued) == dfx::QueueOutcome::kSoundsOffNow) {
    for (int i = 0; i < nsound; ++i) g_realDisable(sound[i].system, sound[i].index, 1);
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.COMBAT] drone explosion not queued slots=%d (every slot is taken: no explosion, its sound goes off now)", dk::kFxSlots);
  }
}

// The death token's spawn and sound stubs (bindings/drone_script.cpp) with a dead drone's node context: the detonator's explosion and
// POINT's sound on that drone. The context's state word is cleared round each and put back after both.
void SpawnDeathFx(void* ctx) {
  StubFn stubs[kTokenStubs] = {};
  std::memcpy(stubs, g_base + dsr::kTokenRva + dsr::kTokenSpawnStub, sizeof stubs);
  switch (dfx::ReplayOf(stubs[0] != nullptr, CtxUsable(ctx))) {
    case dfx::ReplayAction::kSkipNoSpawnStub:
      Log(EchoVR::LogLevel::Warning,
          "[NEVR.COMBAT] drone explosion skipped reason=no_spawn_stub (the death token holds no spawn stub: the drone script row is "
          "not installed)");
      return;
    case dfx::ReplayAction::kSkipReleasedContext:
      Log(EchoVR::LogLevel::Warning, "[NEVR.COMBAT] drone explosion skipped reason=context_released ctx=%p (the game freed the "
                                     "drone's node context first; replaying it would write freed memory)", ctx);
      return;
    case dfx::ReplayAction::kReplay:
      break;
  }
  const bool ok = Contained([&] {
    const std::uint64_t saved = At<std::uint64_t>(ctx, kCtxState);
    for (StubFn stub : stubs) {
      if (stub == nullptr) continue;
      Put<std::uint64_t>(ctx, kCtxState, 0);
      stub(ctx);
    }
    Put(ctx, kCtxState, saved);
  });
  if (ok) {
    Log(EchoVR::LogLevel::Info, "[NEVR.COMBAT] drone explosion spawned ctx=%p", ctx);
  } else {
    Log(EchoVR::LogLevel::Warning, "[NEVR.COMBAT] drone explosion faulted and was contained ctx=%p (no explosion; the game goes on)",
        ctx);
  }
}

void DeathFxDue() {
  void* spawn[dk::kFxSlots];
  Comp off[dk::kFxSlots * dk::kFxHeld];
  int noff = 0;
  AcquireSRWLockExclusive(&g_fxLock);
  const int nspawn = g_fx.Due(GetTickCount64(), spawn, dk::kFxSlots, off, dk::kFxSlots * dk::kFxHeld, &noff);
  ReleaseSRWLockExclusive(&g_fxLock);
  for (int i = 0; i < nspawn; ++i) SpawnDeathFx(spawn[i]);
  for (int i = 0; i < noff; ++i) g_realDisable(off[i].system, off[i].index, 1);
}

// ---- NEUTRON's effects, run on the follow update instead of inside the wall node that queued them (clients only) --------------

std::uint64_t WallOf(std::uint64_t ctx) {
  std::uint64_t wall = 0;
  Contained([&] { wall = At<std::uint64_t>(At<const std::uint8_t*>(reinterpret_cast<const void*>(ctx), 0), kWallData); });
  return wall;
}

void RunWallFx(void* ctx, std::uintptr_t stub) {
  if (!CtxUsable(ctx)) {
    Log(EchoVR::LogLevel::Warning, "[NEVR.COMBAT] NEUTRON effect skipped reason=context_released ctx=%p", ctx);
    return;
  }
  const bool ok = Contained([&] {
    const std::uint64_t saved = At<std::uint64_t>(ctx, kCtxState);
    Put<std::uint64_t>(ctx, kCtxState, 0);
    reinterpret_cast<StubFn>(stub)(ctx);
    Put(ctx, kCtxState, saved);
  });
  if (!ok) {
    Log(EchoVR::LogLevel::Warning, "[NEVR.COMBAT] NEUTRON effect faulted and was contained ctx=%p (that effect does not show)", ctx);
  }
}

void ReportWallRefusals(const nevr::BurstThenCount::Line& l, const fx::Counts& c, std::uint64_t refused, std::uint64_t nowall) {
  using V = nevr::BurstThenCount::Verdict;
  if (l.verdict == V::kWrite) {
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.COMBAT] NEUTRON effects freed unrun refused=%d nowall=%d drain=%llu (refused: no entry or a stray flag bit; nowall: a "
        "sound whose wall could not be read; the first 16 drains are logged)",
        c.refused, c.nowall, static_cast<unsigned long long>(l.total));
  } else if (l.verdict == V::kCapped) {
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.COMBAT] NEUTRON effects freed unrun drains=%llu refused=%llu nowall=%llu (later drains are counted, not logged; the "
        "count follows at most every 10 s)",
        static_cast<unsigned long long>(l.total), static_cast<unsigned long long>(refused), static_cast<unsigned long long>(nowall));
  } else if (l.verdict == V::kCount) {
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.COMBAT] NEUTRON effects freed unrun drains=%llu since_last_line=%llu refused=%llu nowall=%llu",
        static_cast<unsigned long long>(l.total), static_cast<unsigned long long>(l.sinceLine),
        static_cast<unsigned long long>(refused), static_cast<unsigned long long>(nowall));
  }
}

void WallFxDue() {
  if (g_isServer) return;  // the stun explosion is the server's alone; a client runs its own effects only
  auto* q = reinterpret_cast<std::uint64_t*>(g_base + ::nevr_combat::wall_script::kFxQueueRva);
  fx::Env env;
  env.wallOf = &WallOf;
  fx::Counts c;
  const ULONGLONG now = GetTickCount64();
  g_wallDrain.Plan(q, env, now, [](const fx::Run& r) { RunWallFx(reinterpret_cast<void*>(r.ctx), static_cast<std::uintptr_t>(r.fn)); },
                   &c);
  const bool bad = c.refused != 0 || c.nowall != 0;
  if (!bad && !g_wallLinesPending.load(std::memory_order_relaxed)) return;
  AcquireSRWLockExclusive(&g_wallLinesLock);
  if (bad) {
    g_wallRefused += static_cast<std::uint64_t>(c.refused);
    g_wallNoWall += static_cast<std::uint64_t>(c.nowall);
  }
  const nevr::BurstThenCount::Line l = bad ? g_wallLines.Event(now) : g_wallLines.Flush(now);
  g_wallLinesPending.store(g_wallLines.Pending(), std::memory_order_relaxed);
  const std::uint64_t refused = g_wallRefused;
  const std::uint64_t nowall = g_wallNoWall;
  ReleaseSRWLockExclusive(&g_wallLinesLock);
  ReportWallRefusals(l, c, refused, nowall);
}

// ---- the drone's death: its components go off and stay off until its next release ------------------------------------------------

void __fastcall EnableHook(void* system, std::uint32_t index, std::uint16_t flag) {
  const int what = t_droneEnable;
  if (what == 0) {
    const ULONGLONG died = g_lastDeath;
    // No drone died lately: every other enable in the game goes straight through, with no lock.
    if (died == 0 || GetTickCount64() - died > dk::kSwallowMs) {
      g_realEnable(system, index, flag);
      return;
    }
  }
  const std::uint64_t actor = what != 0 ? ActorOf(system, index) : 0;
  bool swallow = false;
  AcquireSRWLockExclusive(&g_dronesLock);
  const ULONGLONG now = GetTickCount64();
  if (what == 2) {  // a release: this drone's new life; the node is the drone script's own, so the token's context is its
    const dk::Verdict r = g_groups.Release(SysKey(system), index, actor, 0, now);
    g_groups.g[r.group].x.ctx = t_node != nullptr ? DroneCtx(t_node, false) : nullptr;
  } else {
    swallow = g_groups.Enable(SysKey(system), index, actor, 0, now, what == 1).swallowed;
  }
  ReleaseSRWLockExclusive(&g_dronesLock);
  if (what == 2) Revive(static_cast<std::uint8_t*>(system), index);
  if (!swallow) g_realEnable(system, index, flag);
}

// A touch interact the grab rule held back is part of the newest drone too: it goes when the drone does.
void AddTouch(void* system, std::uint32_t index) {
  const std::uint64_t actor = ActorOf(system, index);
  AcquireSRWLockExclusive(&g_dronesLock);
  const ULONGLONG now = GetTickCount64();
  const int g = g_groups.Newest(actor, now);
  if (g >= 0) g_groups.Add(g, SysKey(system), index, actor, now);
  ReleaseSRWLockExclusive(&g_dronesLock);
}

// Turns off the drone whose damageable is (dcs, didx); dcs null: the one whose damageable index is didx (a client told by the server).
// True when a live drone was found.
bool Shutdown(std::uint8_t* dcs, std::uint32_t didx, const char* why) {
  Comp comps[dk::kGroupComps];
  int n = 0;
  void* ctx = nullptr;
  AcquireSRWLockExclusive(&g_dronesLock);
  int g = -1;
  if (dcs != nullptr) {
    const dk::DeadMark m = g_groups.MarkDead(SysKey(dcs), didx);
    if (m.wasAlive) g = m.group;
  } else {
    g = g_groups.KillIndex(didx);
  }
  if (g >= 0) {
    const auto& d = g_groups.g[g];
    g_lastDeath = GetTickCount64();
    n = d.n;
    ctx = d.x.ctx;
    for (int i = 0; i < n; ++i) comps[i] = {SysPtr(d.comps[i].system), d.comps[i].handle};
  }
  ReleaseSRWLockExclusive(&g_dronesLock);
  if (n == 0 || g_realDisable == nullptr) return g >= 0;
  AcquireSRWLockExclusive(&g_gunsLock);
  dk::HideGunOnKill(g_guns);  // the port's override: hidden
  ReleaseSRWLockExclusive(&g_gunsLock);
  for (int i = 0; i < n; ++i) g_realDisable(comps[i].system, comps[i].index, 1);
  // The explosion, on the next follow update (the game thread). Clients only: a particle spawn on the headless server crashed it.
  const bool explosion = !g_isServer && ctx != nullptr;
  if (explosion) QueueDeathFx(ctx, nullptr, 0);
  Log(EchoVR::LogLevel::Info, "[NEVR.COMBAT] drone shut down drone=%u cause=%s components_off=%d explosion=%s", didx & kIndexMask, why,
      n, explosion ? "queued" : "none");
  return true;
}

// The drone's own end (its 20 s lifetime): its script turns its physics system off first (held back here on a client), then its
// damageable, which names the drone: still alive, its explosion is queued with the held components to go off after it; already dead
// (shot down, its explosion was then), they go off now.
void ExpiryHold(void* system, std::uint32_t index) {
  if (t_expiry.nsound < static_cast<int>(kExpiryHeld)) {
    t_expiry.sound[t_expiry.nsound++] = {system, index};
  } else {
    g_realDisable(system, index, 1);
  }
}

void ExpiredDamageable(void* system, std::uint32_t index) {
  bool alive = false;
  ULONGLONG age = 0;
  AcquireSRWLockExclusive(&g_dronesLock);
  const dk::DeadMark m = g_groups.MarkDead(SysKey(system), index);
  if (m.group >= 0) {
    alive = m.wasAlive;
    g_lastDeath = GetTickCount64();
    age = GetTickCount64() - g_groups.g[m.group].opened;
    if (g_groups.g[m.group].x.ctx != nullptr) t_expiry.ctx = g_groups.g[m.group].x.ctx;  // this drone's, kept at its release
  }
  ReleaseSRWLockExclusive(&g_dronesLock);
  const Expiry e = t_expiry;
  t_expiry = {};
  const double seconds = static_cast<double>(age) / static_cast<double>(kMsPerSecond);
  if (dk::OnDamageableOff(alive && !g_isServer, e.open, e.ctx != nullptr) == dk::ExpiryAction::kQueue) {
    QueueDeathFx(e.ctx, e.sound, e.nsound);
    Log(EchoVR::LogLevel::Info, "[NEVR.COMBAT] drone expired drone=%u age_s=%.1f explosion=queued", index & kIndexMask, seconds);
  } else {
    for (int i = 0; i < e.nsound; ++i) g_realDisable(e.sound[i].system, e.sound[i].index, 1);
    if (alive) Log(EchoVR::LogLevel::Info, "[NEVR.COMBAT] drone expired drone=%u age_s=%.1f explosion=none", index & kIndexMask, seconds);
  }
}

void __fastcall DeathHook(void* cs, std::uint32_t index) {
  g_realDeath(cs, index);
  if (!Shutdown(static_cast<std::uint8_t*>(cs), index, "destroyed")) return;  // not a live drone
  if (!g_isServer) return;
  // The clients shut this drone down too: the combat edge announces the kill as nevr_combat_drone_killed from the next frame
  // (combat_edge.h QueueDroneKilled; ADR 0050 section 4 row 6).
  ::nevr_combat_edge::QueueDroneKilled(index & kIndexMask);
}

// ---- the drone stays grabbable until it locks on ---------------------------------------------------------------------------------
// A moment after release the drone's script turns its touch interact off, which stops it being grabbed. That disable is held back and
// the component kept; at the drone's first shot it is turned off, so a drone that has locked onto someone can't be grabbed.

void HoldTouch(void* system, std::uint32_t index) {
  AcquireSRWLockExclusive(&g_touchLock);
  int slot = -1;
  int oldest = 0;
  for (int i = 0; i < static_cast<int>(kTouches) && slot < 0; ++i)
    if (g_touch[i].system == system && g_touch[i].index == index) slot = i;
  for (int i = 0; i < static_cast<int>(kTouches) && slot < 0; ++i)
    if (g_touch[i].system == nullptr) slot = i;
  for (int i = 1; i < static_cast<int>(kTouches); ++i)
    if (g_touch[i].deployed < g_touch[oldest].deployed) oldest = i;
  if (slot < 0) slot = oldest;
  g_touch[slot] = {system, index, 0, GetTickCount64(), false};
  ReleaseSRWLockExclusive(&g_touchLock);
  AddTouch(system, index);
  Log(EchoVR::LogLevel::Info,
      "[NEVR.COMBAT] drone deployed touch_interact=%p index=%u (it stays grabbable until it locks on)", system, index);
}

void __fastcall DisableHook(void* system, std::uint32_t index, std::uint16_t flag) {
  if (t_expiryStep == 1 && !g_isServer) {
    ExpiryHold(system, index);
    return;
  }
  if (t_expiryStep == 2) {
    g_realDisable(system, index, flag);
    ExpiredDamageable(system, index);
    return;
  }
  if (!t_capture) {
    g_realDisable(system, index, flag);
    return;
  }
  HoldTouch(system, index);
}

// The touch interact is still part of a live drone: a record outlives its drone, and disabling a component the game has since freed
// crashed clients (echovr+0x198b2d read through a stale component).
bool TouchLive(void* system, std::uint32_t index) {
  AcquireSRWLockExclusive(&g_dronesLock);
  const bool live = g_groups.LiveComp(SysKey(system), index);
  ReleaseSRWLockExclusive(&g_dronesLock);
  return live;
}

// At a drone's shot: the first one locks that drone on and turns its touch interact off. The drone that has not fired yet and was
// deployed last is the one shooting.
void LockedOn(std::uint32_t handle) {
  if (g_realDisable == nullptr) return;
  void* system = nullptr;
  std::uint32_t index = 0;
  AcquireSRWLockExclusive(&g_touchLock);
  int mine = -1;
  int newest = -1;
  const ULONGLONG now = GetTickCount64();
  for (int i = 0; i < static_cast<int>(kTouches); ++i) {
    if (g_touch[i].system == nullptr) continue;
    if (g_touch[i].handle == handle) {
      mine = i;
    } else if (g_touch[i].handle == 0 && !g_touch[i].locked && now - g_touch[i].deployed < kLockOnWindowMs &&
               (newest < 0 || g_touch[i].deployed > g_touch[newest].deployed)) {
      newest = i;
    }
  }
  if (mine < 0 && newest >= 0) {
    mine = newest;
    g_touch[mine].handle = handle;
  }
  if (mine >= 0 && !g_touch[mine].locked) {
    g_touch[mine].locked = true;
    system = g_touch[mine].system;
    index = g_touch[mine].index;
  }
  ReleaseSRWLockExclusive(&g_touchLock);
  if (system == nullptr) return;
  if (!TouchLive(system, index)) {
    Log(EchoVR::LogLevel::Info,
        "[NEVR.COMBAT] drone locked on drone=%u touch_interact=%p index=%u grab=left (it belongs to no live drone)", handle, system, index);
    return;
  }
  if (Contained([&] { g_realDisable(system, index, 1); })) {
    Log(EchoVR::LogLevel::Info, "[NEVR.COMBAT] drone locked on drone=%u touch_interact=%p index=%u grab=off", handle, system, index);
  } else {
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.COMBAT] drone locked on drone=%u touch_interact=%p index=%u grab=fault (the disable faulted and was contained)", handle,
        system, index);
  }
}

// ---- the drone script's enable nodes ----------------------------------------------------------------------------------------------

void SetGun(std::uint64_t actor, std::uint32_t shown) {
  AcquireSRWLockExclusive(&g_gunsLock);
  g_guns.Set(actor, shown);
  ReleaseSRWLockExclusive(&g_gunsLock);
}

bool GunShown(std::uint64_t actor, std::uint32_t* shown) {
  AcquireSRWLockShared(&g_gunsLock);
  const bool found = g_guns.Shown(actor, shown);
  ReleaseSRWLockShared(&g_gunsLock);
  return found;
}

struct EnableTag {
  int saved;
  explicit EnableTag(int v) : saved(t_droneEnable) { t_droneEnable = v; }
  ~EnableTag() { t_droneEnable = saved; }
  EnableTag(const EnableTag&) = delete;
  EnableTag& operator=(const EnableTag&) = delete;
};

struct NodeTag {
  void* saved;
  explicit NodeTag(void* n) : saved(t_node) { t_node = n; }
  ~NodeTag() { t_node = saved; }
  NodeTag(const NodeTag&) = delete;
  NodeTag& operator=(const NodeTag&) = delete;
};

void __fastcall EnableEnterHook(void* node, const std::uint64_t* data) {
  std::array<std::uint64_t, obs::kEnableDataWords> words{};
  std::memcpy(words.data(), data, sizeof(std::uint64_t) * obs::kEnableDataWords);
  const obs::EnableNodeFact f = obs::DecodeEnableNode(words);
  const bool drone = f.actor == dk::kDroneActor;
  NodeTag nodeTag(drone ? node : t_node);
  if (drone) DroneCtx(node, true);  // each drone node: learn its drone's context
  // The drone's end: its physics system, then its damageable, going off.
  if (drone && f.enable == 0 && g_realEnable != nullptr && g_realDisable != nullptr &&
      (f.system == dk::kNcaPhysics || f.system == dk::kDamageable)) {
    if (f.system == dk::kNcaPhysics) {
      for (int i = 0; i < t_expiry.nsound; ++i) g_realDisable(t_expiry.sound[i].system, t_expiry.sound[i].index, 1);  // an unfinished one
      t_expiry = {};
      t_expiry.open = true;
      t_expiry.ctx = DroneCtx(node, false);
    }
    t_expiryStep = f.system == dk::kNcaPhysics ? 1 : 2;
    g_realEnableEnter(node, data);
    t_expiryStep = 0;
    return;
  }
  EnableTag tag(drone && f.enable != 0 ? (f.system == dk::kDamageable ? 2 : 1) : 0);
  if (drone && f.system == dk::kTouchInteract && f.enable == 0 && g_realDisable != nullptr) {
    t_capture = true;  // the engine resolves the component; DisableHook keeps it
    g_realEnableEnter(node, data);
    t_capture = false;
    return;
  }
  if (f.system == dk::kNcaModel && f.component == dk::kPort) {  // the script's own say on the port: the gun's instead
    std::uint32_t shown = 0;
    if (GunShown(f.actor, &shown) && shown != f.enable) {
      std::uint64_t copy[obs::kEnableDataWords];
      std::memcpy(copy, data, sizeof copy);
      copy[obs::kEnableWord] = shown;
      g_realEnableEnter(node, copy);
      return;
    }
  }
  g_realEnableEnter(node, data);
  if (f.system == dk::kNcaModel && f.component == dk::kGun) {  // the satellite and the port show and hide with the gun
    SetGun(f.actor, f.enable);
    std::uint64_t copy[obs::kEnableDataWords];
    std::memcpy(copy, data, sizeof copy);
    copy[obs::kComponentWord] = dk::kSatellite;
    g_realEnableEnter(node, copy);
    copy[obs::kComponentWord] = dk::kPort;
    g_realEnableEnter(node, copy);
    if (InterlockedIncrement(&g_mirrored) <= kMirrorLines) {
      Log(EchoVR::LogLevel::Debug, "[NEVR.COMBAT] drone gun %s actor=0x%016llx (its satellite and port too)",
          f.enable != 0 ? "shown" : "hidden", static_cast<unsigned long long>(f.actor));
    }
  }
}

// ---- the drone's shot: from its gun's muzzle --------------------------------------------------------------------------------------

void __fastcall FireLocalHook(void* cs, std::uint32_t handle, const float* velocity, int remote) {
  g_atCs = cs;
  NoteAtHandle(handle);
  LockedOn(handle);
  t_velocity = velocity;
  t_remote = remote;
  g_realFireLocal(cs, handle, velocity, remote);
  t_velocity = nullptr;
}

// FireBulletLocal's call of CTransformCS::get is re-pointed here: the spawn pose moves from the drone's root to its gun's muzzle,
// turned the way AttackTarget turns the drone for this shot, a frame's travel behind it (dronemuzzle_rules.h MuzzleMove).
Pose* __fastcall MuzzleTransform(void* transforms, Pose* out, std::uint32_t index) {
  g_transformGet(transforms, out, index);
  const float* v = t_velocity;
  if (v == nullptr) return out;
  const float root[hit::kAxes] = {out->p[0], out->p[1], out->p[2]};
  const float frame = g_frameDt;
  if (!dm::MuzzleMove(root, v, frame, out->p)) return out;
  const LONG n = InterlockedIncrement(&g_muzzleShots);
  if (n <= kShotLines) {
    Log(EchoVR::LogLevel::Debug,
        "[NEVR.COMBAT] drone shot n=%ld remote=%d root=(%.3f %.3f %.3f) spawn=(%.3f %.3f %.3f) velocity=(%.2f %.2f %.2f) frame_ms=%.1f",
        n, t_remote, static_cast<double>(root[0]), static_cast<double>(root[1]), static_cast<double>(root[2]),
        static_cast<double>(out->p[0]), static_cast<double>(out->p[1]), static_cast<double>(out->p[2]), static_cast<double>(v[0]),
        static_cast<double>(v[1]), static_cast<double>(v[2]), static_cast<double>(dm::ClampDt(frame) * kMsPerSecond));
  }
  return out;
}

void NoteDroneShot(std::uint8_t* rec) {
  const LONG i = InterlockedIncrement(&g_droneShotNext) % static_cast<LONG>(kDroneShots);
  g_droneShots[i] = {rec, At<float>(rec, kBulletSpawned)};
}

// After the game's bullet spawn: a drone bullet's tracer starts at the drone, not at some player's position (the spawn is a player
// gun's and reads the system's own player).
void AfterBulletSpawn(const ::nevr_combat::bullet_spawn::Call& call) {
  g_bulletCs = call.sys;
  std::optional<trc::Vec3> pose;
  if (call.pose != nullptr) {
    const auto* p = static_cast<const Pose*>(call.pose);
    pose = trc::Vec3{p->p[0], p->p[1], p->p[2]};
  }
  const std::optional<trc::ShooterState> state = trc::DroneTracerFilter(t_velocity != nullptr, pose);
  if (!state) return;
  Contained([&] {
    std::uint8_t* rec = At<std::uint8_t*>(call.sys, kSysRecords) + SlotOf(call.sys, static_cast<std::uint32_t>(call.index)) * kBulletRecordBytes;
    Put(rec, kBulletShooterVelocity, state->velocity);
    Put(rec, kBulletShooterPosition, state->position);
    NoteDroneShot(rec);
  });
  if (InterlockedIncrement(&g_tracers) <= kTracerLines) {
    Log(EchoVR::LogLevel::Debug, "[NEVR.COMBAT] drone bullet tracer starts at the drone at=(%.2f %.2f %.2f)",
        static_cast<double>(state->position[0]), static_cast<double>(state->position[1]), static_cast<double>(state->position[2]));
  }
}

// ---- the drone chases the enemy it is shooting ------------------------------------------------------------------------------------

void SetDroneVelocity(std::uint8_t* cs, const std::uint8_t* rec, const float* v) {
  std::uint8_t* physics = At<std::uint8_t*>(cs, kAtPhysics);
  g_defer(At<std::uintptr_t>(physics, kPhysicsOwner) + kOwnerDeferredQueue, physics, g_setVelocity, At<std::uint32_t>(rec, kAtPhysicsIndex),
          v);
}

void ChaseTarget(std::uint8_t* cs, std::uint32_t handle) {
  const std::uint8_t* rec = At<std::uint8_t*>(cs, kSysRecords) + SlotOf(cs, handle) * kAtRecordBytes;
  Chase* c = nullptr;
  for (Chase& e : g_chase)
    if (e.cs == cs && e.index == static_cast<std::uint16_t>(handle)) {
      c = &e;
      break;
    }
  const bool target = rec[kAtHasTarget] != 0;
  if (!target) {
    if (c != nullptr && c->moving) {
      const float zero[hit::kAxes] = {};
      SetDroneVelocity(cs, rec, zero);
      c->moving = false;
    }
    return;
  }
  if (c == nullptr) {
    for (Chase& e : g_chase)
      if (e.cs == nullptr || !e.moving) {
        c = &e;
        break;
      }
    if (c == nullptr) return;
    *c = {cs, static_cast<std::uint16_t>(handle), false};
  }
  Pose me{};
  Pose them{};
  g_transformGet(At<void*>(cs, kAtTransforms), &me, At<std::uint32_t>(rec, kAtTransform));
  g_targetPose(At<void*>(rec, kAtTargetSystem), &them, At<std::uint16_t>(rec, kAtTargetIndex));
  float v[hit::kAxes];
  float dist = 0.0f;
  float speed = 0.0f;
  if (!dk::ChaseVelocity(me.p, them.p, v, &dist, &speed)) return;
  SetDroneVelocity(cs, rec, v);
  c->moving = true;
  if (InterlockedIncrement(&g_chases) <= kChaseLines) {
    Log(EchoVR::LogLevel::Debug, "[NEVR.COMBAT] drone chasing drone=%u distance_m=%.1f speed=%.1f", handle & kIndexMask,
        static_cast<double>(dist), static_cast<double>(speed));
  }
}

void __fastcall AttackHook(std::uint8_t* cs, std::uint32_t handle) {
  g_atCs = cs;
  g_realAttack(cs, handle);
  Contained([&] { ChaseTarget(cs, handle); });
}

// ---- the drone's hitbox: a sphere round its body, tested on the server --------------------------------------------------------

std::uint32_t TeamFlags(const std::uint8_t* teamSys, std::uint32_t index) {
  if (teamSys == nullptr) return 0;
  const std::uint16_t slot = At<std::uint16_t>(At<const std::uint8_t*>(teamSys, kTeamSlotTable), (index & kIndexMask) * kHandleEntryBytes);
  const std::uint32_t f = At<std::uint32_t>(At<const std::uint8_t*>(teamSys, kTeamRecords), kTeamRecordFlags + slot * kTeamRecordBytes);
  return f == kTeamUnknown ? 0 : f & kTeamBits;
}

std::uint32_t ActorTeam(std::uint8_t* teamSys, std::uint64_t actor) {
  if (teamSys == nullptr || actor == 0) return 0;
  using TeamOfFn = std::uint32_t*(__fastcall*)(void*, std::uint32_t*, std::uint64_t, std::uint64_t);
  std::uint32_t out = kTeamUnknown;
  const auto of = reinterpret_cast<TeamOfFn>(At<void**>(teamSys, 0)[kTeamOfActorSlot / sizeof(void*)]);
  const std::uint32_t idx = *of(teamSys, &out, actor, ~0ull);
  if ((idx & kIndexMask) == kIndexMask) return 0;
  return TeamFlags(teamSys, idx);
}

struct Target {
  hit::Vec3 c;
  std::uint8_t* dcs;
  std::uint32_t didx;
  std::uint32_t team;
};

// The live drones' sphere centres: each live drone's auto-target component (the server's enabled list is empty, so the handles seen
// in its shots), matched to its group by actor, or the one drone out when there is one.
int DroneTargets(std::uint8_t* at, std::uint8_t* bs, Target* targets) {
  int nt = 0;
  struct Live {
    std::uint8_t* dcs;
    std::uint32_t didx;
    std::uint64_t actor;
    std::uint32_t handle;
  } live[kTargets];
  int nl = 0;
  std::uint8_t* teamSys = nullptr;
  if (At<std::uint16_t>(bs, kSysCount) != 0) teamSys = At<std::uint8_t*>(At<std::uint8_t*>(bs, kSysRecords), kBulletTeamSystem);
  AtHandle hs[kAtHandles];
  AcquireSRWLockShared(&g_atLock);
  std::memcpy(hs, g_atHandles, sizeof hs);
  ReleaseSRWLockShared(&g_atLock);
  const ULONGLONG now = GetTickCount64();
  AcquireSRWLockShared(&g_dronesLock);
  int alive = 0;
  const dk::Group<dk::None, PcGroup>* only = nullptr;
  for (const auto& d : g_groups.g)
    if (d.used && !d.dead) {
      ++alive;
      only = &d;
    }
  for (const AtHandle& h : hs) {
    if (h.seen == 0 || now - h.seen > kAtHandleFreshMs || nl == static_cast<int>(kTargets)) continue;
    const std::uint64_t actor = ActorOf(at, h.handle);
    const dk::Group<dk::None, PcGroup>* g = nullptr;
    for (const auto& d : g_groups.g)
      if (d.used && !d.dead && actor != 0 && d.actor == actor) g = &d;
    if (g == nullptr && alive == 1 && only->opened <= h.seen) g = only;  // one drone out: its shots are its
    if (g != nullptr) live[nl++] = {static_cast<std::uint8_t*>(SysPtr(g->system)), g->handle, g->actor, h.handle};
  }
  ReleaseSRWLockShared(&g_dronesLock);
  for (int i = 0; i < nl && nt < static_cast<int>(kTargets); ++i) {
    if (live[i].dcs == nullptr) continue;
    const std::uint8_t* rec = At<std::uint8_t*>(at, kSysRecords) + SlotOf(at, live[i].handle) * kAtRecordBytes;
    Pose p{};
    g_transformGet(At<void*>(at, kAtTransforms), &p, At<std::uint32_t>(rec, kAtTransform));
    const hit::Quat q = {p.q[0], p.q[1], p.q[2], p.q[3]};
    const hit::Vec3 pos = {p.p[0], p.p[1], p.p[2]};
    targets[nt++] = {hit::DroneCentre(q, pos), live[i].dcs, live[i].didx, ActorTeam(teamSys, live[i].actor)};
  }
  return nt;
}

void TestBullets(std::uint8_t* bs, const Target* targets, int nt) {
  const std::uint16_t n = At<std::uint16_t>(bs, kSysCount);
  for (std::uint16_t i = 0; i < n && i < kBulletsSeen; ++i) {
    std::uint8_t* rec = At<std::uint8_t*>(bs, kSysRecords) + i * kBulletRecordBytes;
    BulletSeen& s = g_seen[i];
    const float spawned = At<float>(rec, kBulletSpawned);
    Pose p{};
    g_transformGet(At<void*>(rec, kBulletTransforms), &p, At<std::uint32_t>(rec, kBulletTransformIndex));
    if (s.spawned != spawned) {  // a new bullet in this record
      s = {spawned, At<hit::Vec3>(rec, kBulletStart), false, false};
      for (const DroneShot& d : g_droneShots)
        if (d.rec == rec && d.spawned == spawned) s.drone = true;
    }
    const hit::Vec3 from = s.p;
    const hit::Vec3 to = {p.p[0], p.p[1], p.p[2]};
    s.p = to;
    if (!hit::BulletTestable(s.done, s.drone, nt != 0, At<std::uint32_t>(rec, kBulletFlags))) continue;
    const std::uint32_t team = TeamFlags(At<const std::uint8_t*>(rec, kBulletTeamSystem), At<std::uint16_t>(rec, kBulletTeamIndex));
    for (int t = 0; t < nt; ++t) {
      if (hit::SameTeam(team, targets[t].team)) continue;  // its own team's
      if (!hit::PathCrossesSphere(from, to, targets[t].c)) continue;
      s.done = true;
      const std::uint16_t bslot = At<std::uint16_t>(At<const std::uint8_t*>(bs, kSysEnabledSlots), i * sizeof(std::uint16_t));
      const std::uint32_t handle =
          bslot | static_cast<std::uint32_t>(At<std::uint16_t>(At<const std::uint8_t*>(bs, kSysHandleTable),
                                                               kHandleSecondHalf + bslot * kHandleEntryBytes))
                      << kHandleHighShift;
      const float dmg = g_bulletDamage(bs, handle);
      std::uint8_t* dr = DamageRecord(targets[t].dcs, targets[t].didx);
      const hit::HitOutcome o = hit::TakeHit(dr[kDamFlags], At<float>(dr, kDamHealth), dmg);
      if (o.outcome == hit::Outcome::kNoHit) break;
      Put(dr, kDamHealth, o.health);
      if (InterlockedIncrement(&g_sphereHits) <= kHitLines) {
        Log(EchoVR::LogLevel::Debug, "[NEVR.COMBAT] drone hit drone=%u bullet_team=%u drone_team=%u damage=%.1f health=%.1f",
            targets[t].didx & kIndexMask, team, targets[t].team, static_cast<double>(dmg), static_cast<double>(o.health));
      }
      if (o.outcome == hit::Outcome::kHitDied) {
        dr[kDamFlags] = static_cast<std::uint8_t>(dr[kDamFlags] | hit::kRecordDeadFlag);
        g_death(targets[t].dcs, targets[t].didx);
      }
      break;
    }
  }
}

void DroneHitsDue() {
  if (!g_isServer || g_death == nullptr || g_bulletDamage == nullptr || g_transformGet == nullptr) return;
  auto* at = static_cast<std::uint8_t*>(g_atCs);
  auto* bs = static_cast<std::uint8_t*>(g_bulletCs);
  if (at == nullptr || bs == nullptr) return;
  Target targets[kTargets];
  int nt = 0;
  if (!Contained([&] { nt = DroneTargets(at, bs, targets); })) return;
  Contained([&] { TestBullets(bs, targets, nt); });
}

// ---- the follow update's per-frame work -------------------------------------------------------------------------------------------

void FrameBefore() {
  LARGE_INTEGER now;
  QueryPerformanceCounter(&now);
  if (g_lastFrame.QuadPart != 0 && g_qpf.QuadPart != 0) {
    const float dt = static_cast<float>(now.QuadPart - g_lastFrame.QuadPart) / static_cast<float>(g_qpf.QuadPart);
    g_frameDt = dm::FrameDt(g_frameDt, dt);
  }
  g_lastFrame = now;
  DroneHitsDue();
}

class Drivers final : public ::nevr_drone_fx_drain::FollowFxDrivers {
 public:
  void DeathFxDue() override {
    if (g_realDisable != nullptr) ::nevr_combat::drone::DeathFxDue();
  }
  void WallFxDue() override { ::nevr_combat::drone::WallFxDue(); }
};
Drivers g_drivers;

// ---- installs ---------------------------------------------------------------------------------------------------------------------

std::string Hex(const std::uint8_t* bytes, std::size_t n) {
  constexpr std::size_t kByteText = 3;  // two digits and the NUL
  std::string out;
  for (std::size_t i = 0; i < n; ++i) {
    char text[kByteText] = {};
    std::snprintf(text, sizeof text, "%02x", static_cast<unsigned>(bytes[i]));
    out += text;
  }
  return out;
}

// The bytes at `va` are the `n` expected ones, or one Rule 6 Warning that says what stays stock. Null when they are not.
void* Checked(std::uintptr_t base, std::uint64_t va, const std::uint8_t* expected, std::size_t n, const char* name, const char* stock) {
  void* at = nevr::ResolveVA_Checked(base, va);
  if (at != nullptr && nevr::ValidatePrologue(at, expected, n)) return at;
  std::string actual = "unresolved";
  if (at != nullptr) actual = Hex(static_cast<const std::uint8_t*>(at), n);
  Log(EchoVR::LogLevel::Warning, "[NEVR.PATCH] hook failed name=%s va=0x%llX expected=%s actual=%s (%s)", name,
      static_cast<unsigned long long>(va), Hex(expected, n).c_str(), actual.c_str(), stock);
  return nullptr;
}

template <class Fn>
bool Hook(std::uintptr_t base, std::uint64_t va, const std::uint8_t* expected, std::size_t n, Fn* real, void* detour, const char* name,
          const char* stock) {
  void* at = Checked(base, va, expected, n, name, stock);
  if (at == nullptr) return false;
  if (!::nevr_combat::GateWrite(at, n, name)) return false;  // GateWrite logs the range it met
  Fn trampoline = reinterpret_cast<Fn>(at);
  if (!PatchDetour(&trampoline, detour, name)) return false;  // PatchDetour logs the failure (N126)
  *real = trampoline;
  return true;
}

template <std::size_t N>
bool HookArray(std::uintptr_t base, std::uint64_t va, const std::array<std::uint8_t, N>& expected, auto* real, void* detour,
               const char* name, const char* stock) {
  return Hook(base, va, expected.data(), N, real, detour, name, stock);
}

// Each install below is one behaviour; it logs what it enabled, and a failure leaves that behaviour stock.

void InstallDeathRule(std::uintptr_t base) {
  constexpr const char* kStock = "the drone cannot be shot down; it lives out its lifetime as stock";
  ComponentFn enable = nullptr;
  if (!HookArray(base, kt::kDeferredComponentCall.va, kt::kDeferredComponentCall.prologue, &enable,
                 reinterpret_cast<void*>(&EnableHook), "drone component enable", kStock)) {
    return;
  }
  g_realEnable = enable;
  DeathFn death = nullptr;
  if (!HookArray(base, kt::kDeathNotify.va, kt::kDeathNotify.prologue, &death, reinterpret_cast<void*>(&DeathHook),
                 "drone damageable death", kStock)) {
    return;  // the enable hook stays: with no death it only keeps groups, which nothing turns off
  }
  g_realDeath = death;
  g_death = reinterpret_cast<DeathFn>(nevr::ResolveVA_Checked(base, kt::kDeathNotify.va));
  g_started = true;
  Log(EchoVR::LogLevel::Info,
      "[NEVR.COMBAT] drone death rule installed side=%s (a drone whose health runs out is shut down, and stays off until its next "
      "release)",
      g_isServer ? "server" : "client");
}

void InstallMuzzle(std::uintptr_t base) {
  constexpr const char* kStock = "bullets spawn at the drone's root as stock";
  const mz::Call& site = mz::kPcTargets.transformCall;
  auto* call = static_cast<std::uint8_t*>(Checked(base, site.site, site.bytes.data(), site.bytes.size(), "drone muzzle call", kStock));
  if (call == nullptr) return;
  FireLocalFn fire = nullptr;
  if (!HookArray(base, mz::kPcTargets.fireBulletLocal.va, mz::kPcTargets.fireBulletLocal.prologue, &fire,
                 reinterpret_cast<void*>(&FireLocalHook), "drone FireBulletLocal", kStock)) {
    return;
  }
  g_realFireLocal = fire;
  g_transformGet = reinterpret_cast<TransformGetFn>(nevr::ResolveVA_Checked(base, site.target));
  // The call's rel32 has to reach MuzzleTransform: a jump stub within 2 GB below the site.
  SYSTEM_INFO si;
  GetSystemInfo(&si);
  const std::uintptr_t gran = si.dwAllocationGranularity;
  constexpr std::uintptr_t kRel32Reach = 0x7ff00000;
  constexpr std::size_t kStubBytes = 16;
  const std::uint8_t kJmpRipIndirect[] = {0xff, 0x25, 0, 0, 0, 0};  // jmp [rip+0]; the 8-byte target follows
  const auto at = reinterpret_cast<std::uintptr_t>(call);
  std::uint8_t* stub = nullptr;
  for (std::uintptr_t a = (at & ~(gran - 1)) - gran; a > at - kRel32Reach && stub == nullptr; a -= gran) {
    stub = static_cast<std::uint8_t*>(VirtualAlloc(reinterpret_cast<void*>(a), kStubBytes, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
  }
  if (stub == nullptr) {
    Log(EchoVR::LogLevel::Warning, "[NEVR.COMBAT] drone muzzle not patched reason=no_stub_memory (%s)", kStock);
    return;
  }
  void* target = reinterpret_cast<void*>(&MuzzleTransform);
  std::memcpy(stub, kJmpRipIndirect, sizeof kJmpRipIndirect);
  std::memcpy(stub + sizeof kJmpRipIndirect, &target, sizeof target);
  const auto rel = static_cast<std::int32_t>(reinterpret_cast<std::intptr_t>(stub) - static_cast<std::intptr_t>(at + mz::kCallSize));
  // Checked patch: the call is still the bytes read, and the write passes the gate, or nothing is written.
  if (Checked(base, site.site, site.bytes.data(), site.bytes.size(), "drone muzzle call", kStock) == nullptr) return;
  if (!::nevr_combat::GateWrite(call + 1, sizeof rel, "drone muzzle call rel32 (FireBulletLocal +0x293)")) return;
  DWORD error = 0;
  if (!ProcessMemcpy(call + 1, &rel, sizeof rel, &error, "drone muzzle call rel32")) {
    Log(EchoVR::LogLevel::Warning, "[NEVR.COMBAT] drone muzzle not patched error=%lu va=%p (%s)", error, call, kStock);
    return;
  }
  Log(EchoVR::LogLevel::Info, "[NEVR.COMBAT] drone muzzle patched va=%p muzzle=(%.4f %.4f %.4f) (drone bullets fire from its gun)", call,
      static_cast<double>(dm::kMuzzle[0]), static_cast<double>(dm::kMuzzle[1]), static_cast<double>(dm::kMuzzle[2]));
}

void InstallChase(std::uintptr_t base) {
  constexpr const char* kStock = "the drone stays put and its tracers start as stock";
  void* pose = Checked(base, obs::kTargetTransformVa, obs::kTargetTransformPrologue.data(), obs::kTargetTransformPrologue.size(),
                       "drone chase target transform", kStock);
  void* defer = Checked(base, obs::kDeferredQueueAddVa, obs::kDeferredQueueAddPrologue.data(), obs::kDeferredQueueAddPrologue.size(),
                        "drone chase deferred queue", kStock);
  void* velocity = Checked(base, obs::kSetVelocityVa, obs::kSetVelocityPrologue.data(), obs::kSetVelocityPrologue.size(),
                           "drone chase set velocity", kStock);
  void* damage = Checked(base, obs::kBulletDamageVa, obs::kBulletDamagePrologue.data(), obs::kBulletDamagePrologue.size(),
                         "drone hit sphere bullet damage", kStock);
  if (pose == nullptr || defer == nullptr || velocity == nullptr || damage == nullptr) return;
  if (g_transformGet == nullptr) {
    g_transformGet = reinterpret_cast<TransformGetFn>(nevr::ResolveVA_Checked(base, mz::kPcTargets.transformCall.target));
  }
  g_targetPose = reinterpret_cast<TargetPoseFn>(pose);
  g_defer = reinterpret_cast<DeferFn>(defer);
  g_setVelocity = velocity;
  g_bulletDamage = reinterpret_cast<BulletDamageFn>(damage);
  // The spawn rule is a filter on the shared detour, set before the attack hook and cleared when it fails, so both go in or neither.
  if (!::nevr_combat::bullet_spawn::SetAfter(base, &AfterBulletSpawn, "drone")) {
    Log(EchoVR::LogLevel::Warning, "[NEVR.COMBAT] drone chase not installed reason=bullet_spawn_filter (%s)", kStock);
    return;
  }
  AttackFn attack = nullptr;
  if (!HookArray(base, obs::kAttackTargetVa, obs::kAttackTargetPrologue, &attack, reinterpret_cast<void*>(&AttackHook),
                 "drone AttackTarget", kStock)) {
    ::nevr_combat::bullet_spawn::SetAfter(base, nullptr, "drone");
    return;
  }
  g_realAttack = attack;
  Log(EchoVR::LogLevel::Info,
      "[NEVR.COMBAT] drone chase installed speed=%.0f hold_m=%.0f (a drone chases the enemy it shoots; its tracers start at it; the "
      "server tests its hit sphere)",
      static_cast<double>(dk::kChaseSpeed), static_cast<double>(dk::kChaseDistance));
}

void InstallEnableMirror(std::uintptr_t base) {
  EnableEnterFn enter = nullptr;
  if (!HookArray(base, obs::kEnableComponentNodeEnterVa, obs::kEnableComponentNodeEnterPrologue, &enter,
                 reinterpret_cast<void*>(&EnableEnterHook), "drone CEnableComponentNode::Enter",
                 "the satellite does not hide with the gun, and the drone's end runs as stock")) {
    return;
  }
  g_realEnableEnter = enter;
  Log(EchoVR::LogLevel::Info,
      "[NEVR.COMBAT] drone enable nodes hooked (the satellite and the port show and hide with the gun; the drone's end queues its "
      "explosion)");
}

void InstallGrabRule(std::uintptr_t base) {
  ComponentFn disable = nullptr;
  if (!HookArray(base, obs::kComponentDisableVa, obs::kComponentDisablePrologue, &disable, reinterpret_cast<void*>(&DisableHook),
                 "drone component disable", "the drone can't be grabbed after release, as stock; a dead drone's parts are not turned off")) {
    return;
  }
  g_realDisable = disable;
  Log(EchoVR::LogLevel::Info, "[NEVR.COMBAT] drone grab rule installed (a drone stays grabbable until it locks on)");
}

// The drone_killed listener's apply (combat_edge.h EnableDroneKilled), on the game-loop thread: the server killed the drone whose
// damageable index is `drone`. It is shut down here once the observers are in place; false when they are not, which the listener logs.
bool ApplyKilled(std::uint32_t drone) noexcept {
  if (!Started()) return false;
  Killed(drone);
  return true;
}

}  // namespace

nevr_combat::binding_follow_player_update::FrameWork Start(std::uintptr_t gameBase, bool isServer) {
  static bool once = false;
  if (once) return {&FrameBefore, &g_drivers};
  once = true;
  g_base = reinterpret_cast<std::uint8_t*>(gameBase);
  g_isServer = isServer;
  QueryPerformanceFrequency(&g_qpf);
  if (!::nevr_combat::contain::Install()) {
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.COMBAT] drone fault handler not installed error=%lu (a fault inside the drone's guarded reads is not contained)",
        GetLastError());
  }
  // A drone the server reports killed is shut down here (a client), and this server's kills are announced (a server): the combat edge
  // carries nevr_combat_drone_killed from its next frame (combat_edge.h EnableDroneKilled).
  ::nevr_combat_edge::EnableDroneKilled(&ApplyKilled);
  // His Install's order.
  InstallDeathRule(gameBase);
  InstallMuzzle(gameBase);
  InstallChase(gameBase);
  InstallEnableMirror(gameBase);
  InstallGrabRule(gameBase);
  return {&FrameBefore, &g_drivers};
}

bool Started() { return g_started; }

void Killed(std::uint32_t index) {
  if (g_realDisable != nullptr) Shutdown(nullptr, index, "destroyed_on_server");
}

}  // namespace nevr_combat::drone
