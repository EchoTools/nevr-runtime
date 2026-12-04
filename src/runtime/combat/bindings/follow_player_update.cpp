// PC binding of CR15NetFollowPlayerCS::Update (the per-frame driver, PC VA 0x140d65cb0, RVA 0xd65cb0), body
// src/combat/drone/follow_player_update.cpp. Installed by combat.cpp, always (a stock-game fix: combat.drone gates only the drone's
// per-frame work it runs), as the function's one full replacement (ADR 0038, ADR 0051 rule 3): the game's update is never called, the
// body below is.
//
// Debt (ADR 0038 decision 4, ADR 0051 rule 5): the call rate is not measured. It is INFERRED to be once per frame: the registrar
// enters it by name as a component system's "Update" over the phase range 0x6000..0x7ffe (drone_follow_targets.h, the registration
// rows), and each call copies the clock's +0x3c word into the component (node 100895207). The row ends with a live run's count of
// calls per second against frames per second.
//
// Status of the body: written from the PC disassembly (ReVault node 100895207, grade H; drone_follow_targets.h grades each read). The
// update's two callees are reconstructed in ReVault: 0x140ce4f10 CR15NetFollowPlayerCS::Follow (node 100895250, grade M) and
// 0x1404f3950 CncaGameSpace::GlobalClock (node 100895248, grade H); the orbit target's lookup 0x140105510 is node 100895249, grade H.
// The two names are INFERRED from the Quest twin of the update, whose calls at the same positions go to PLT stubs with those dynamic
// symbols (drone_follow_targets.h, Callees); the PC addresses are FACT. The body's ClockFallback and Follow are those two. The
// install checks the update's prologue, both call sites, and the first bytes of each callee it calls (GlobalClock's whole 8 bytes,
// Follow's and the lookup's 16-byte prologues) before it writes.
//
// The orbit target is not cached. The stock update reads the component's +0x140 unchecked, and its init stores it once, unchecked.
// The replacement looks it up every frame from the holder's space under the game's nav hash (drone_follow_targets.h, kCalleeLookup and
// kPlayerNavHashCell), and skips the step, with one logged line, while it is null. The body runs unguarded, as the stock update does:
// the reads it still makes (the clock, the tables) are the stock's own, and a fault in them is the stock's fault.
//
// ADR 0050 section 10: the prelude is included before the namespace, and the body is included inside a namespace of its own. The PC
// half (the install, Windows and the game's addresses) is after the body and outside its namespace; a host test that includes this
// file defines NEVR_FOLLOW_UPDATE_HOST_TEST and gets only the body and FollowFrame.
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>

#include "combat/pipeline_prelude.h"
// The offsets live at file scope (::nevr_combat_drone), as the body's host test includes them; the body's own include of this
// header inside the namespace is then a no-op (#pragma once).
#include "combat/drone/drone_follow_targets.h"
#include "combat/drone/drone_fx_drain_rules.h"

namespace nevr_combat::binding_follow_player_update {
#include "combat/drone/follow_player_update.cpp"

// What one call of the replacement did.
enum class FollowOutcome : std::uint8_t { kSkippedNoTarget, kRan };

// The component's orbit target (drone_follow_targets.h kSelfTargetBodySystem): the word the per-follower step loads and passes on
// unchecked.
inline std::uintptr_t TargetBodySystem(const void* self) {
  std::uintptr_t target = 0;
  std::memcpy(&target, static_cast<const std::byte*>(self) + ::nevr_combat_drone::kSelfTargetBodySystem, sizeof target);
  return target;
}

// Looks up the component's orbit target for this frame: the body system of the nav the holder's space holds under `hash` (the stock
// init's lookup, run every frame, so a nav that is replaced or removed after the init is seen). A component with no holder has no
// space to look in, so its target is cleared and no lookup is made. `lookup(space, hash)` returns 0 when the space holds no such nav.
template <class Lookup>
void RefreshOrbitTarget(void* self, std::uint64_t hash, Lookup&& lookup) {
  auto* component = static_cast<std::byte*>(self);
  void* holder = nullptr;
  std::memcpy(&holder, component + ::nevr_combat_drone::kSelfClockHolder, sizeof holder);
  std::uintptr_t target = 0;
  if (holder != nullptr) target = lookup(holder, hash);
  std::memcpy(component + ::nevr_combat_drone::kSelfTargetBodySystem, &target, sizeof target);
}

// One call of the replacement, in order: the drone's frame work (the clock, the explosion replay and the NEUTRON drain, each only when
// given), the orbit target's refresh, then the body. The body is skipped while the orbit target is null, because the stock step would
// read through it.
template <class Resolve, class RunBody>
FollowOutcome FollowFrame(void* self, void (*before)(), ::nevr_drone_fx_drain::FollowFxDrivers* fx, Resolve&& resolve, RunBody&& runBody) {
  if (before != nullptr) before();
  if (fx != nullptr) ::nevr_drone_fx_drain::RunFollowFx(*fx);
  resolve(self);
  if (TargetBodySystem(self) == 0) return FollowOutcome::kSkippedNoTarget;
  runBody();
  return FollowOutcome::kRan;
}
}  // namespace nevr_combat::binding_follow_player_update

#ifndef NEVR_FOLLOW_UPDATE_HOST_TEST

#include <winsock2.h>
#include <windows.h>

#include <cstdio>
#include <string>

#include "core/logging.h"
#include "nevr/pc/nevr_common.h"
#include "runtime/combat/drone.h"
#include "runtime/combat/wall_script.h"
#include "runtime/combat/write_gate.h"
#include "runtime/hook/patching.h"

namespace nevr_combat::binding_follow_player_update {
namespace {

namespace ft = ::nevr_combat_drone;
namespace body = NRadEngine::nevr_drone;

constexpr const char* kHookName = "CR15NetFollowPlayerCS::Update (drone follow update)";
constexpr LONG kFxDeferOn = 1;

using ClockFallbackFn = void*(__fastcall*)();
using FollowStepFn = void(__fastcall*)(void* self, std::uint32_t pair);
// The game's lookup of a nav's body system (drone_follow_targets.h kCalleeLookup): (space, hash) -> body system, 0 when none.
using LookupFn = std::uintptr_t(__fastcall*)(void* space, std::uint64_t hash);

ClockFallbackFn g_clockFallback = nullptr;
FollowStepFn g_followStep = nullptr;
LookupFn g_lookup = nullptr;
const void* g_navHashCell = nullptr;  // the game's 8-byte cell that holds the nav hash; read every frame
using UpdateFn = void(__fastcall*)(void* self);
UpdateFn g_trampoline = nullptr;  // PatchDetour's out parameter; never called (the replacement is whole)
FrameWork g_work;
bool g_installed = false;
bool g_answered = false;

volatile LONG g_skipped = 0;

// The game's callees, at the addresses the update's own call sites name (checked at install): GlobalClock and Follow.
class PcFollowOps final : public body::FollowUpdateOps {
 public:
  void* ClockFallback() override { return g_clockFallback(); }
  void Follow(void* self, std::uint32_t pair) override { g_followStep(self, pair); }
};

std::uint64_t CurrentNavHash() {
  std::uint64_t hash = 0;
  std::memcpy(&hash, g_navHashCell, sizeof hash);
  return hash;
}

void __fastcall Replacement(void* self) {
  const FollowOutcome outcome = FollowFrame(
      self, g_work.before, g_work.fx,
      [](void* component) {
        RefreshOrbitTarget(component, CurrentNavHash(), [](void* space, std::uint64_t hash) { return g_lookup(space, hash); });
      },
      [self] {
        PcFollowOps ops;
        body::FollowPlayerUpdate(self, ops);
      });
  if (outcome == FollowOutcome::kSkippedNoTarget && InterlockedIncrement(&g_skipped) == 1) {
    Log(EchoVR::LogLevel::Info,
        "[NEVR.COMBAT] drone follow update skipped cs=%p reason=no_orbit_target (no nav found for the follower's orbit; the step is "
        "skipped while the target is null)",
        self);
  }
}

std::string Hex(const std::uint8_t* bytes, std::size_t n) {
  std::string out;
  constexpr std::size_t kHexDigitsPerByte = 3;  // two digits and the NUL
  for (std::size_t i = 0; i < n; ++i) {
    char text[kHexDigitsPerByte] = {};
    std::snprintf(text, sizeof text, "%02x", static_cast<unsigned>(bytes[i]));
    out += text;
  }
  return out;
}

bool BytesAt(std::uintptr_t gameBase, std::uint64_t va, const std::uint8_t* expected, std::size_t n, const char* what) {
  void* at = nevr::ResolveVA_Checked(gameBase, va);
  if (at != nullptr && nevr::ValidatePrologue(at, expected, n)) return true;
  std::array<std::uint8_t, ft::kPrologueSize> actual{};
  if (at != nullptr) std::memcpy(actual.data(), at, n < actual.size() ? n : actual.size());
  Log(EchoVR::LogLevel::Warning,
      "[NEVR.PATCH] hook failed name=%s va=0x%llX expected=%s actual=%s check=\"%s\" (the follow update is not replaced; the stock "
      "update runs)",
      kHookName, static_cast<unsigned long long>(va), Hex(expected, n).c_str(),
      at != nullptr ? Hex(actual.data(), n < actual.size() ? n : actual.size()).c_str() : "unresolved", what);
  return false;
}

}  // namespace

bool Install(std::uintptr_t gameBase, bool isServer, const FrameWork& work) {
  if (g_answered) return g_installed;
  g_answered = true;
  // The prologue to the boundary a detour cuts at (MOV RBX,RCX ends at +13), the two call sites whose callees the body calls, and the
  // first bytes of each game function the replacement calls: the lookup the orbit target's refresh calls, GlobalClock and Follow.
  if (!BytesAt(gameBase, ft::kFollowUpdateVa, ft::kPrologueBytes.data(), ft::kPrologueBoundary, "prologue")) return false;
  for (const ft::CallSite& site : ft::kCallSites) {
    if (!BytesAt(gameBase, site.site, site.bytes.data(), site.bytes.size(), "call site")) return false;
  }
  if (!BytesAt(gameBase, ft::kCalleeLookup, ft::kCalleeLookupPrologue.data(), ft::kCalleeLookupPrologue.size(), "lookup prologue")) {
    return false;
  }
  if (!BytesAt(gameBase, ft::kCalleeClockFallback, ft::kCalleeClockFallbackBytes.data(), ft::kCalleeClockFallbackBytes.size(),
               "GlobalClock body")) {
    return false;
  }
  if (!BytesAt(gameBase, ft::kCalleePerFollowerStep, ft::kCalleePerFollowerStepPrologue.data(),
               ft::kCalleePerFollowerStepPrologue.size(), "Follow prologue")) {
    return false;
  }
  g_navHashCell = nevr::ResolveVA_Checked(gameBase, ft::kPlayerNavHashCell);
  if (g_navHashCell == nullptr) {
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.PATCH] hook failed name=%s va=0x%llX check=\"nav hash cell unresolved\" (the follow update is not replaced; the stock "
        "update runs)",
        kHookName, static_cast<unsigned long long>(ft::kPlayerNavHashCell));
    return false;
  }
  void* const target = nevr::ResolveVA_Checked(gameBase, ft::kFollowUpdateVa);
  if (!::nevr_combat::GateWrite(target, ft::kPrologueBoundary, kHookName)) return false;  // GateWrite logs the range it met
  g_clockFallback = reinterpret_cast<ClockFallbackFn>(nevr::ResolveVA_Checked(gameBase, ft::kCalleeClockFallback));
  g_followStep = reinterpret_cast<FollowStepFn>(nevr::ResolveVA_Checked(gameBase, ft::kCalleePerFollowerStep));
  g_lookup = reinterpret_cast<LookupFn>(nevr::ResolveVA_Checked(gameBase, ft::kCalleeLookup));
  g_work = work;
  g_trampoline = reinterpret_cast<UpdateFn>(target);
  if (!PatchDetour(&g_trampoline, reinterpret_cast<PVOID>(&Replacement), kHookName)) {  // PatchDetour logs the failure (N126)
    g_work = FrameWork{};
    return false;
  }
  g_installed = true;
  const bool droneOn = work.fx != nullptr;
  Log(EchoVR::LogLevel::Info,
      "[NEVR.COMBAT] drone follow update replaced va=%p drone_work=%s (each frame the update refreshes its orbit target, and skips the "
      "step while the target is null)",
      target, droneOn ? "on" : "off");
  if (::nevr_drone_fx_drain::FxDeferWrites(true, isServer, droneOn)) {
    // The cell is in the .data tail combat.cpp's GateWrite checked before it installed the drone (the cells range).
    *reinterpret_cast<volatile LONG*>(gameBase + ::nevr_combat::wall_script::kFxDeferRva) = kFxDeferOn;
    Log(EchoVR::LogLevel::Info,
        "[NEVR.COMBAT] NEUTRON effects deferred to the follow update rva=0x%x (its wall node queues them, and they run outside the "
        "node that queued them)",
        static_cast<unsigned>(::nevr_combat::wall_script::kFxDeferRva));
  }
  return true;
}

}  // namespace nevr_combat::binding_follow_player_update

#endif  // NEVR_FOLLOW_UPDATE_HOST_TEST
