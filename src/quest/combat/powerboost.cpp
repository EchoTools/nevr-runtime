// POWER BOOST (rows R53, R55, R56); see powerboost.h and docs/quest/combat/powerboost.md.
// No namespace-scope object has a constructor; every read of game memory is a SafeRead; every wrapper calls the game's function on any
// doubt; every hook goes through the hook manager (InstallThunk, InstallAsmEntry).
#include "quest/combat/powerboost.h"

#include <dlfcn.h>
#include <pthread.h>
#include <time.h>
#include <unistd.h>

#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "quest/combat/combat_scope.h"
#include "quest/combat/combat_tick.h"
#include "quest/combat/powerboost_core.h"
#include "quest/combat/safe_read.h"
#include "quest/sentinel/hook_install.h"
#include "quest/sentinel/hook_log.h"
#include "runtime/patch/powerboost_rules.h"

// The two words the entry reads, its continuation and the entry itself (powerboost_thunk.inc, callback_thunk.h rule 7). Global scope,
// C names, hidden. The call-site word is stored (release) before the slot changes and never again while the entry is in; the next word is
// the manager's (InstallAsmEntry's nextOut).
extern "C" {
__attribute__((visibility("hidden"))) std::uintptr_t nevr_combat_pb_cone_ret = 0;
__attribute__((visibility("hidden"))) void* nevr_combat_pb_next = nullptr;
__attribute__((visibility("hidden"), noinline)) const std::uint8_t* nevr_combat_pb_cone_at(const void* target, const std::uint8_t* frame,
                                                                                         std::uintptr_t dcs);
__attribute__((visibility("hidden"))) const std::uint8_t* nevr_combat_pb_resolve_entry(const void* target);
}

namespace nevr_quest::combat::powerboost {

namespace {

using namespace pbcore;                // the link line's filter (Quest only)
using namespace ::nevr_powerboost;     // the cone, shared with PC (runtime/patch/powerboost_rules.h, #2339)
namespace pinned = sentinel::pinned;

constexpr std::uintptr_t kTargetHandle = 0x48;    // CComponentHandle<CR15NetHealBubbleTargetCS> in the link call's third argument
constexpr int kLinkCap = 160, kConeLineCap = 240, kScopeLineCap = 64;
constexpr std::uintptr_t kFrRadius = 0xe8, kFrIndex = 0xa0;  // UpdateActiveHealBubble's frame at the cone call
constexpr std::uintptr_t kRecRadius = 0x38, kRecHandle = 0x8, kBodyPos = 0x8f8, kBodyQuat = 0xbd0;

sentinel::GotHook g_linkHook, g_resolveHook;

std::atomic<bool> g_ran{false};
std::atomic<std::uintptr_t> g_base{0};
Fns g_fns{};  // written by the install before any hook goes in
std::atomic<bool> g_cone{false};
std::atomic<int> g_stage{0};
std::atomic<std::uintptr_t> g_game{0};  // the CR15Game of the last game tick: a new game asks the scope at once
// The scope: refreshed by the game tick, read by every wrapper. False until a tick saw a combat map or the combat lobby.
std::atomic<bool> g_inScope{false};
// The one place the module asks "is this combat?": the game tick's cached copy of the combat level answer (combat_scope.h), the handlers' test.
// The copy is only as fresh as the tick's last ask and nothing re-judges it while the tick is stopped, so every in-scope body starts with
// scope::LookIsFresh() (README rule 9): a combat answer older than kStaleAfterMs passes the call on.
inline bool Scoped() noexcept { return g_inScope.load(std::memory_order_acquire); }
std::atomic<std::uint32_t> g_frames{0};
std::atomic<int> g_scopeKind{-1};
std::atomic<int> g_linkLines{0}, g_coneLines{0}, g_scopeLines{0};
std::atomic<std::uint32_t> g_links{0}, g_coneCalls{0}, g_coneRejects{0}, g_scopeChecks{0};
std::atomic<std::uint64_t> g_lastConeLine{0};
std::uint64_t (*g_clock)() = nullptr;
std::atomic<sentinel::ImageLookup> g_lookup{nullptr};
std::atomic<const Pins*> g_pinsOverride{nullptr};
pthread_mutex_t g_mu = PTHREAD_MUTEX_INITIALIZER;  // a std::mutex would register a destructor at load time
LinkFilter g_filter;     // under g_mu
ConeTable g_coneTable;   // under g_mu

// A rejected target's body: all zero but +0x8f8 x = 1e30, so the game's own dist^2 is +inf and its test takes the outside branch.
// UpdateActiveHealBubble reads only +0x8f8 / +0x900 / +0xb38 / +0xbd0 of it.
struct alignas(16) StandIn {
  std::uint8_t lo[kBodyPos];
  float pos[3];
  std::uint8_t hi[0xf40 - kBodyPos - 12];
};
const StandIn kStandIn = {{}, {1e30f, 0.0f, 0.0f}, {}};

std::uint64_t NowMs() noexcept {
  if (g_clock != nullptr) return g_clock();
  timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return static_cast<std::uint64_t>(ts.tv_sec) * 1000ull + static_cast<std::uint64_t>(ts.tv_nsec) / 1000000;
}

std::uint32_t Tid() noexcept { return static_cast<std::uint32_t>(gettid()); }

void Lock() noexcept { pthread_mutex_lock(&g_mu); }
void Unlock() noexcept { pthread_mutex_unlock(&g_mu); }

// A float as text for a log field (the log carries integers and strings only).
struct Num {
  char text[24];
  explicit Num(double v) noexcept { std::snprintf(text, sizeof(text), "%g", v); }
};

// One line of a kind under its cap; one Info line when the cap is first reached (a dropped line is announced).
bool Take(std::atomic<int>& n, int cap, const char* what) noexcept {
  const int k = n.fetch_add(1, std::memory_order_relaxed);
  if (k < cap) return true;
  if (k == cap) {
    sentinel::LogFields(sentinel::LogLevel::kInfo, "combat_powerboost_capped",
                        {{"kind", what}, {"cap", cap}, {"msg", "this kind of powerboost line reached its cap; later ones are counted, not logged"}});
  }
  return false;
}

// R53, in scope, after the game's call: one line per (bubble, target) change, or per second for the same pair.
__attribute__((noinline)) void LinkAct(std::uint64_t bubble, const void* target, const void* pos, std::uint64_t arg) noexcept {
  if (!scope::LookIsFresh()) return;  // the tick stopped: the answer is not believed (combat_scope.h); the game's call is made
  g_links.fetch_add(1, std::memory_order_relaxed);
  if (g_linkLines.load(std::memory_order_relaxed) > kLinkCap) return;  // one more call than the cap: it announces the cap
  std::uint32_t handle = 0xffffffffu;  // ffffffff = unreadable
  SafeRead(reinterpret_cast<std::uintptr_t>(target) + kTargetHandle, &handle, sizeof handle);
  Lock();
  const bool show = g_filter.Show(static_cast<std::uint32_t>(bubble), handle, NowMs());
  Unlock();
  if (!show || !Take(g_linkLines, kLinkCap, "link")) return;
  float v[3];
  if (!SafeRead(reinterpret_cast<std::uintptr_t>(pos), v, sizeof v)) {
    sentinel::LogFields(sentinel::LogLevel::kInfo, "combat_powerboost_link",
                        {{"bubble", bubble & 0xffff}, {"target", handle & 0xffff}, {"at", "unreadable"}, {"arg", arg}, {"tid", Tid()}});
    return;
  }
  const Num x(static_cast<double>(v[0])), y(static_cast<double>(v[1])), z(static_cast<double>(v[2]));
  sentinel::LogFields(sentinel::LogLevel::kInfo, "combat_powerboost_link",
                      {{"bubble", bubble & 0xffff}, {"target", handle & 0xffff}, {"x", x.text}, {"y", y.text}, {"z", z.text}, {"arg", arg},
                       {"tid", Tid()}});
}

// The handler. Outside the scope (an arena match) it is the game's call and a load of the cached scope; the work in scope is in LinkAct,
// so the arena path carries none of its frame.
void LinkHandler(LinkThunk::Fn original, void* cs, std::uint64_t bubble, const void* target, const void* pos, std::uint64_t arg) noexcept {
  original(cs, bubble, target, pos, arg);
  if (Scoped()) LinkAct(bubble, target, pos, arg);
}

NEVR_HOOK_RECORD(kLinkRecord, LinkThunk, &LinkHandler);

using ResolveFn = const std::uint8_t* (*)(const PhTarget*);
ResolveFn Next() noexcept { return reinterpret_cast<ResolveFn>(__atomic_load_n(&nevr_combat_pb_next, __ATOMIC_ACQUIRE)); }

// ---- stage 2: the cone ------------------------------------------------------------------------------------------------------------

const std::uint8_t* Reject() noexcept {  // a stand-in body: the game's own test takes its outside branch
  g_coneRejects.fetch_add(1, std::memory_order_relaxed);
  return reinterpret_cast<const std::uint8_t*>(&kStandIn);
}

}  // namespace

const std::uint8_t* ConeAt(const PhTarget* target, const std::uint8_t* frame, std::uintptr_t dcs) noexcept;

// The one call the entry acts on: ResolveBody's call that returns to base + 0x215799c. target = the CPhTarget UpdateActiveHealBubble passes,
// frame = its sp, dcs = its x24 (the target's CR15NetDamageableCS*). Returns what ResolveBody would have, or the stand-in (a reject). On
// any unreadable word, and outside combat, it returns what ResolveBody returned.
const std::uint8_t* ConeAt(const PhTarget* target, const std::uint8_t* frame, std::uintptr_t dcs) noexcept {
  const ResolveFn resolve = Next();
  if (resolve == nullptr) return nullptr;  // cannot happen: the manager publishes the next word before the slot changes
  const std::uint8_t* body = resolve(target);
  if (!Scoped() || !g_cone.load(std::memory_order_acquire) || !scope::LookIsFresh()) return body;
  g_coneCalls.fetch_add(1, std::memory_order_relaxed);
  if (body == nullptr) return body;  // UpdateActiveHealBubble's own null path
  bool ok = true;
  const auto radiusAt = SafeRead<std::uintptr_t>(reinterpret_cast<std::uintptr_t>(frame) + kFrRadius, &ok);
  float radius = 0;
  if (ok) radius = SafeRead<float>(radiusAt, &ok);
  if (!ok) return body;
  const int angle = ConeAngle(radius);
  // not POWER BOOST's bubble: neither (a radius that is not finite, Repair Matrix's whole one), or MEDIGUN's band, which is PC's (the Quest
  // has no MEDIGUN and leaves such a bubble to the game's own radius check)
  if (BubbleOf(angle) != Bubble::kPowerBoost) return body;
  const std::uintptr_t record = radiusAt - kRecRadius;
  const auto physics = SafeRead<std::uintptr_t>(record, &ok);
  const auto handle = SafeRead<std::uint32_t>(record + kRecHandle, &ok);
  const auto index = SafeRead<std::uint32_t>(reinterpret_cast<std::uintptr_t>(frame) + kFrIndex, &ok);
  std::uint8_t probe[8];
  if (!ok || g_fns.primary == nullptr || !SafeRead(physics, probe, sizeof probe)) return body;
  const PhTarget ot = g_fns.primary(reinterpret_cast<const void*>(physics), handle);  // the owner, as UpdateActiveHealBubble's prologue
  const std::uint8_t* owner = resolve(&ot);
  if (owner == nullptr) return Reject();
  float tp[3], op[3], q[4];
  const auto bd = reinterpret_cast<std::uintptr_t>(body), ow = reinterpret_cast<std::uintptr_t>(owner);
  if (!SafeRead(bd + kBodyPos, tp, sizeof tp) || !SafeRead(ow + kBodyPos, op, sizeof op) || !SafeRead(ow + kBodyQuat, q, sizeof q)) return body;
  const float d[3] = {tp[0] - op[0], tp[1] - op[1], tp[2] - op[2]};
  const float dist = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
  if (dist < kOwnerMinDist) return Reject();  // the owner: never self-linked
  static constexpr float kAxis[3] = {0, 0, 1};  // +z; there is no PowerBoost.ini on the Quest
  const float off = AngleTo(q, kAxis, d, dist);
  const std::uint64_t now = NowMs();
  // The verdict only: ConeDecide's `send` (a change the server should hear of) has no sender on the Quest (powerboost.h, "Link messages").
  Lock();  // table work only
  const ConeVerdict v = ConeDecide(g_coneTable, record, dcs, index, radius, angle, dist, off, now);
  Unlock();
  std::uint64_t was = g_lastConeLine.load(std::memory_order_relaxed);  // diagnostics, twice a second
  if (now - was >= 500 && g_lastConeLine.compare_exchange_strong(was, now) && Take(g_coneLines, kConeLineCap, "cone")) {
    const Num dm(static_cast<double>(dist)), mm(static_cast<double>(std::floor(radius))), od(static_cast<double>(off));
    sentinel::LogFields(sentinel::LogLevel::kInfo, "combat_powerboost_cone",
                        {{"target", index & 0xffff}, {"dist_m", dm.text}, {"max_m", mm.text}, {"off_deg", od.text}, {"max_deg", angle},
                         {"verdict", v.ok ? "LINK" : "no"}, {"tid", Tid()}});
  }
  return v.ok ? body : Reject();
}

namespace {
NEVR_ASM_ENTRY_RECORD(kResolveEntry, ::nevr_combat_pb_resolve_entry, ::nevr_combat_pb_cone_at);

ModuleResult Refused(const char* token, int stage, const char* consequence) noexcept {
  sentinel::LogFields(sentinel::LogLevel::kError, "combat_powerboost_install",
                      {{"result", "refused"}, {"stage", 0}, {"asked_stage", stage}, {"reason", token}, {"consequence", consequence}});
  return {false, token};
}

constexpr const char* kNothing = "nothing is installed: the heal bubble's link calls are not logged and its targets are not filtered by the cone";

const char* StatusOf(sentinel::GotStatus status) noexcept { return sentinel::GotStatusName(status); }

void LogHook(const char* hook, std::uint64_t slot, sentinel::GotStatus status) noexcept {
  char at[19];
  sentinel::LogFields(status == sentinel::GotStatus::kOk ? sentinel::LogLevel::kInfo : sentinel::LogLevel::kError, "combat_powerboost_hook",
                      {{"hook", hook}, {"slot_vaddr", sentinel::HexString(at, slot)}, {"status", StatusOf(status)}});
}

template <typename Thunk, typename Record>
sentinel::GotStatus InstallOne(const char* name, sentinel::GotHook& hook, const sentinel::GotTarget& target, const Record& record,
                               sentinel::ImageLookup lookup) noexcept {
  Thunk::Arm(record);
  const sentinel::GotStatus got = sentinel::InstallThunk<Thunk>(hook, target, lookup);
  if (got != sentinel::GotStatus::kOk) Thunk::Disarm();
  LogHook(name, *target.slotVaddr, got);
  return got;
}

}  // namespace

bool InScope() noexcept { return Scoped(); }

void GameTick(std::uintptr_t game) noexcept {
  const std::uintptr_t was = g_game.load(std::memory_order_relaxed);
  if (was != game) g_game.store(game, std::memory_order_release);
  const std::uint32_t frame = g_frames.fetch_add(1, std::memory_order_relaxed);
  if (was == game && frame % kScopeEveryFrames != 0) return;  // low cadence: once every kScopeEveryFrames frames, or a new game
  g_scopeChecks.fetch_add(1, std::memory_order_relaxed);
  // One record of the combat level answer (combat_scope.h LastLook) decides, classes and names the level, so the line describes the look that decided.
  const scope::Look look = scope::LastLook();
  const bool in = scope::InCombatOrLobby(look);
  const scope::LookClass cls = scope::ClassOf(look);
  g_inScope.store(in, std::memory_order_release);
  if (g_scopeKind.exchange(static_cast<int>(cls), std::memory_order_acq_rel) != static_cast<int>(cls) &&
      Take(g_scopeLines, kScopeLineCap, "scope")) {
    char lv[19];
    sentinel::LogFields(sentinel::LogLevel::kInfo, "combat_powerboost_scope",
                        {{"in_combat", in ? 1 : 0}, {"kind", scope::LookClassName(cls)}, {"level", sentinel::HexString(lv, look.level)},
                         {"msg", in ? "a combat map or the combat lobby is loaded: POWER BOOST acts"
                                    : "no combat map or combat lobby is loaded: POWER BOOST only passes every call on"}});
  }
}

bool ResolveFns(std::uintptr_t base, const Pins& pins, Fns* out) noexcept {
  void* h = dlopen(pinned::kLibR15, RTLD_NOW | RTLD_NOLOAD);
  if (h == nullptr) return false;
  void* resolve = dlsym(h, kResolveSymbol);
  void* primary = dlsym(h, kPrimarySymbol);
  dlclose(h);
  if (resolve == nullptr || primary == nullptr) return false;
  if (reinterpret_cast<std::uintptr_t>(resolve) != base + pins.resolveFn || reinterpret_cast<std::uintptr_t>(primary) != base + pins.primaryFn)
    return false;
  out->resolve = reinterpret_cast<decltype(out->resolve)>(resolve);
  out->primary = reinterpret_cast<decltype(out->primary)>(primary);
  return true;
}

ModuleResult InstallAt(sentinel::ImageLookup lookup, const Pins& pins, int stage, const Fns* fns) noexcept {
  if (stage < kRead || stage > kCone) {
    sentinel::LogFields(sentinel::LogLevel::kInfo, "combat_powerboost_install",
                        {{"result", "off"}, {"stage", 0}, {"asked_stage", stage}, {"reason", "stage"},
                         {"consequence", "the stage is not 1 or 2: nothing is installed"}});
    return {false, "off", true};  // off by its key: counted apart on the phase line, neither installed nor failed
  }
  if (g_ran.exchange(true, std::memory_order_acq_rel)) {
    sentinel::LogFields(sentinel::LogLevel::kWarn, "combat_powerboost_install",
                        {{"result", "refused"}, {"reason", "already_ran"}, {"consequence", "a second step installs nothing"}});
    return {false, "already_ran"};
  }
  // The scope is the combat level answer (combat_scope.h): when it cannot change (the tick or the scope row's refresh is not installed) the module
  // could never act, so nothing is hooked.
  if (!scope::Live()) return Refused("scope_not_live", stage, "the combat level answer cannot change: nothing is installed");
  sentinel::ElfImage image;
  if (lookup == nullptr || !lookup(pinned::kLibR15, &image)) return Refused("module_not_loaded", stage, kNothing);
  char id[64] = {};
  if (!sentinel::ReadBuildId(image, id, sizeof(id))) return Refused("no_build_id", stage, kNothing);
  if (std::strcmp(id, pinned::LibR15PatchedBuildId()) != 0) return Refused("build_id_mismatch", stage, kNothing);
  // The scope comes from the game tick: without it the module could never act.
  if (!tick::Add(&GameTick)) return Refused("tick_table_full", stage, "the game tick has no room for the scope check: nothing is installed");
  const std::uintptr_t base = image.base;
  g_base.store(base, std::memory_order_release);
  const int asked = stage;
  const char* reason = "ok";
  Fns f{};
  const bool have = fns != nullptr ? (f = *fns, true) : ResolveFns(base, pins, &f);
  if (!have && stage >= kCone) {
    sentinel::LogFields(sentinel::LogLevel::kError, "combat_powerboost_fns",
                        {{"asked_stage", stage}, {"status", "not_resolved"},
                         {"consequence", "ResolveBody or PrimaryBody is not the pinned build's: stage 1 only"}});
    reason = "cone_off";
    stage = kRead;
  }
  g_fns = f;  // before any hook goes in

  // Stage 1: the link call's word.
  const sentinel::GotStatus got = InstallOne<LinkThunk>("link", g_linkHook, LinkTarget(base, pins), kLinkRecord, lookup);
  if (got != sentinel::GotStatus::kOk) {
    sentinel::LogFields(sentinel::LogLevel::kError, "combat_powerboost_install",
                        {{"result", "refused"}, {"stage", 0}, {"asked_stage", asked}, {"reason", "hook_failed"}, {"failed_hook", "link"},
                         {"status", StatusOf(got)}, {"consequence", kNothing}});
    return {false, "hook_failed"};
  }
  g_stage.store(kRead, std::memory_order_release);

  if (stage >= kCone) {
    bool ok = true;
    const auto call = SafeRead<std::uint32_t>(base + pins.coneCall, &ok);
    const char* why = (f.resolve == nullptr || f.primary == nullptr) ? "ResolveBody / PrimaryBody not resolved"
                      : (!ok || call != kConeCallWord) ? "UpdateActiveHealBubble's call site is not `bl` ResolveBody"
                                                       : nullptr;
    if (why == nullptr) {
      __atomic_store_n(&nevr_combat_pb_cone_ret, base + pins.coneRet, __ATOMIC_RELEASE);  // before the one slot store
      g_cone.store(true, std::memory_order_release);
      const sentinel::GotStatus r = sentinel::InstallAsmEntry(g_resolveHook, ResolveTarget(base, pins), kResolveEntry, &nevr_combat_pb_next, lookup);
      LogHook("resolve", pins.resolveSlot, r);
      if (r != sentinel::GotStatus::kOk) {
        g_cone.store(false, std::memory_order_release);
        __atomic_store_n(&nevr_combat_pb_cone_ret, std::uintptr_t{0}, __ATOMIC_RELEASE);
        why = "ResolveBody's slot was not hooked";
      }
    }
    if (why != nullptr) {
      sentinel::LogFields(sentinel::LogLevel::kError, "combat_powerboost_cone_off",
                          {{"why", why}, {"consequence", "no cone: every target in a POWER BOOST bubble stays linked; stage 1 is unchanged"}});
      reason = "cone_off";
    } else {
      g_stage.store(kCone, std::memory_order_release);
    }
  }
  const int on = g_stage.load(std::memory_order_acquire);
  const bool full = on == asked;
  char ret[19];
  sentinel::LogFields(full ? sentinel::LogLevel::kInfo : sentinel::LogLevel::kError, "combat_powerboost_install",
                      {{"result", full ? "installed" : "partial"}, {"stage", on}, {"asked_stage", asked}, {"reason", reason},
                       {"return_address_vaddr", on == kCone ? sentinel::HexString(ret, pins.coneRet) : "none"},
                       {"consequence", on == kCone ? "a target outside the cone is unlinked and the link calls are logged; "
                                                     "in a combat map or the combat lobby only"
                                                   : "the link calls are logged; no cone; in a combat map or the combat lobby only"}});
  return {full, full ? "installed" : "partial"};
}

ModuleResult Install(int stage) noexcept {
  const sentinel::ImageLookup lookup = g_lookup.load(std::memory_order_acquire);
  const Pins* const pins = g_pinsOverride.load(std::memory_order_acquire);
  return InstallAt(lookup != nullptr ? lookup : &sentinel::FindLoadedImage, pins != nullptr ? *pins : kPins, stage, nullptr);
}

Stats CurrentStats() noexcept {
  return {g_links.load(), g_coneCalls.load(), g_coneRejects.load(), g_scopeChecks.load(), g_stage.load(), g_cone.load()};
}

const std::uint8_t* ConeAtForTest(const PhTarget* target, const std::uint8_t* frame, std::uintptr_t dcs) noexcept {
  return ConeAt(target, frame, dcs);
}

void SetClockForTest(std::uint64_t (*nowMs)()) noexcept { g_clock = nowMs; }
void SetImageLookupForTest(sentinel::ImageLookup lookup) noexcept { g_lookup.store(lookup, std::memory_order_release); }
void SetPinsForTest(const Pins* pins) noexcept { g_pinsOverride.store(pins, std::memory_order_release); }
std::uintptr_t ConeRetForTest() noexcept { return __atomic_load_n(&nevr_combat_pb_cone_ret, __ATOMIC_ACQUIRE); }
std::uintptr_t NextForTest() noexcept { return reinterpret_cast<std::uintptr_t>(Next()); }

void ResetForTest() noexcept {
  for (sentinel::GotHook* h : {&g_linkHook, &g_resolveHook}) h->Forget();
  LinkThunk::Reset();
  __atomic_store_n(&nevr_combat_pb_next, static_cast<void*>(nullptr), __ATOMIC_RELEASE);
  __atomic_store_n(&nevr_combat_pb_cone_ret, std::uintptr_t{0}, __ATOMIC_RELEASE);
  g_ran = false;
  g_base = 0;
  g_fns = Fns{};
  g_cone = false;
  g_stage = 0;
  g_game = 0;
  g_inScope = false;
  g_frames = 0;
  g_scopeKind = -1;
  g_lastConeLine = 0;
  for (std::atomic<int>* n : {&g_linkLines, &g_coneLines, &g_scopeLines}) n->store(0);
  for (std::atomic<std::uint32_t>* n : {&g_links, &g_coneCalls, &g_coneRejects, &g_scopeChecks}) n->store(0);
  g_lookup = nullptr;
  g_pinsOverride = nullptr;
  Lock();
  g_filter = LinkFilter();
  g_coneTable = ConeTable();
  Unlock();
}

}  // namespace nevr_quest::combat::powerboost

// ---- the entry and its continuation ---------------------------------------------------------------------------------------------

namespace pb = nevr_quest::combat::powerboost;

extern "C" const std::uint8_t* nevr_combat_pb_cone_at(const void* target, const std::uint8_t* frame, std::uintptr_t dcs) {
  return pb::ConeAt(static_cast<const pb::PhTarget*>(target), frame, dcs);
}

#if defined(__aarch64__)
#include "quest/combat/powerboost_thunk.inc"
#else
// Host build only (x86-64): the arm64 entry cannot run here. This stand-in passes every call to the next word; the entry itself runs under
// qemu (src/quest/tests/pb_thunk_qemu.cpp, src/quest/combat/check/powerboost_thunk.sh), and its continuation is tested directly.
extern "C" __attribute__((visibility("hidden"), noinline)) const std::uint8_t* nevr_combat_pb_resolve_entry(const void* target) {
  const auto next = reinterpret_cast<const std::uint8_t* (*)(const void*)>(__atomic_load_n(&nevr_combat_pb_next, __ATOMIC_ACQUIRE));
  return next != nullptr ? next(target) : nullptr;
}
#endif
