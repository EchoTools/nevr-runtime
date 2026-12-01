// PC binding of CR15NetFollowPlayerCS::Update (the per-frame driver, PC VA 0x140d65cb0, RVA 0xd65cb0), body
// src/combat/drone/follow_player_update.cpp. Installed by combat.cpp, always (a stock-game fix: combat.drone gates only the drone's
// per-frame work it runs), as the function's one full replacement (ADR 0038, ADR 0051 rule 3): the game's update is never called, the
// body below is. Ported from he_is_the_cat's dronefix.cpp Hooked_FollowUpdate, CallGuarded and Install (read as text at 82ad7ba).
//
// Debt (ADR 0038 decision 4, ADR 0051 rule 5): the call rate is not measured. It is INFERRED to be once per frame: the registrar
// enters it as a system update (drone_follow_targets.h, the registration rows), and his dronefix.cpp drives a frame clock from it.
// The row ends with a live run's count of calls per second against frames per second.
//
// Status of the body: UNPROVEN, written from the PC disassembly; its import source is not in this tree. The body is compiled under a
// recorded departure (ADR 0050 section 10 keeps an unproven reconstruction out of this repository). The callee 0x140CE4F10 is named
// 'Follow' here (inferred from Quest) and 'BuildEntityCreatePacket' in revault; the fallback clock getter is named 'ClockFallback' in
// the body and 'get' in revault. Neither name is confirmed. Both are called at the addresses the update's own two call sites name,
// and the install checks those sites' bytes before it writes anything.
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

// One call of the replacement, in his Hooked_FollowUpdate's order: the drone's per-frame work (`before`, then the explosion replay,
// then NEUTRON's drain), each only when given (combat.drone on), and then the body, only while the component's orbit target is set.
// The work runs on every call, target or not. `runBody` runs the body; the PC half contains a fault inside it.
template <class RunBody>
FollowOutcome FollowFrame(void* self, void (*before)(), ::nevr_drone_fx_drain::FollowFxDrivers* fx, RunBody&& runBody) {
  if (before != nullptr) before();
  if (fx != nullptr) ::nevr_drone_fx_drain::RunFollowFx(*fx);
  if (TargetBodySystem(self) == 0) return FollowOutcome::kSkippedNoTarget;
  runBody();
  return FollowOutcome::kRan;
}
}  // namespace nevr_combat::binding_follow_player_update

#ifndef NEVR_FOLLOW_UPDATE_HOST_TEST

#include <winsock2.h>
#include <windows.h>

#include <atomic>
#include <cstdio>
#include <string>

#include "core/burst_then_count.h"
#include "core/logging.h"
#include "nevr/pc/nevr_common.h"
#include "runtime/combat/drone.h"
#include "runtime/combat/fault_contain.h"
#include "runtime/combat/wall_script.h"
#include "runtime/combat/write_gate.h"
#include "runtime/hook/patching.h"

namespace nevr_combat::binding_follow_player_update {
namespace {

namespace ft = ::nevr_combat_drone;
namespace body = NRadEngine::nevr_drone;

constexpr const char* kHookName = "CR15NetFollowPlayerCS::Update (drone follow crash guard)";
// A fault Warning is written for each of the first kFaultBurst faults, then counted and written at most every kFaultWindowMs
// (core/burst_then_count.h): the update runs every frame, so a fault that repeats would otherwise write a line a frame.
constexpr unsigned kFaultBurst = 5;
constexpr std::uint64_t kFaultWindowMs = 10000;
constexpr LONG kFxDeferOn = 1;

using ClockFallbackFn = void*(__fastcall*)();
using FollowStepFn = void(__fastcall*)(void* self, std::uint32_t pair);

ClockFallbackFn g_clockFallback = nullptr;
FollowStepFn g_followStep = nullptr;
using UpdateFn = void(__fastcall*)(void* self);
UpdateFn g_trampoline = nullptr;  // PatchDetour's out parameter; never called (the replacement is whole)
FrameWork g_work;
bool g_installed = false;
bool g_answered = false;

volatile LONG g_skipped = 0;
volatile LONG g_faults = 0;
SRWLOCK g_faultLock = SRWLOCK_INIT;
nevr::BurstThenCount g_faultLines{kFaultBurst, kFaultWindowMs};
std::atomic<bool> g_faultPending{false};

// The game's two callees, at the addresses the update's own call sites name (checked at install).
class PcFollowOps final : public body::FollowUpdateOps {
 public:
  void* ClockFallback() override { return g_clockFallback(); }
  void Follow(void* self, std::uint32_t pair) override { g_followStep(self, pair); }
};

void ReportFaults(const nevr::BurstThenCount::Line& l, const void* self) {
  using V = nevr::BurstThenCount::Verdict;
  if (l.verdict == V::kWrite) {
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.COMBAT] drone follow update faulted and was contained cs=%p target_system=0x%llx faults=%llu (the update is "
        "skipped this frame; the game goes on)",
        self, static_cast<unsigned long long>(self != nullptr ? TargetBodySystem(self) : 0),
        static_cast<unsigned long long>(l.total));
  } else if (l.verdict == V::kCapped) {
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.COMBAT] drone follow update faults contained faults=%llu (later ones are counted, not logged; the count follows at "
        "most every 10 s)",
        static_cast<unsigned long long>(l.total));
  } else if (l.verdict == V::kCount) {
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.COMBAT] drone follow update faults contained faults=%llu since_last_line=%llu (counted, not logged)",
        static_cast<unsigned long long>(l.total), static_cast<unsigned long long>(l.sinceLine));
  }
}

void FaultLines(bool faulted, const void* self) {
  const ULONGLONG now = GetTickCount64();
  AcquireSRWLockExclusive(&g_faultLock);
  const nevr::BurstThenCount::Line l = faulted ? g_faultLines.Event(now) : g_faultLines.Flush(now);
  g_faultPending.store(g_faultLines.Pending(), std::memory_order_relaxed);
  ReleaseSRWLockExclusive(&g_faultLock);
  ReportFaults(l, self);
}

void __fastcall Replacement(void* self) {
  bool faulted = false;
  const FollowOutcome outcome = FollowFrame(self, g_work.before, g_work.fx, [self, &faulted] {
    PcFollowOps ops;
    faulted = !::nevr_combat::contain::Contained([self, &ops] { body::FollowPlayerUpdate(self, ops); });
  });
  if (outcome == FollowOutcome::kSkippedNoTarget && InterlockedIncrement(&g_skipped) == 1) {
    Log(EchoVR::LogLevel::Info,
        "[NEVR.COMBAT] drone follow update skipped cs=%p reason=no_orbit_target (a follow component is enabled before its target "
        "is set; the stock update would read through the null target and crash)",
        self);
  }
  if (faulted) InterlockedIncrement(&g_faults);
  // With no fault and no count pending, the per-frame cost is one relaxed load and one branch.
  if (faulted || g_faultPending.load(std::memory_order_relaxed)) FaultLines(faulted, self);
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
      "[NEVR.PATCH] hook failed name=%s va=0x%llX expected=%s actual=%s check=\"%s\" (the follow crash guard is not installed; the "
      "stock update runs)",
      kHookName, static_cast<unsigned long long>(va), Hex(expected, n).c_str(),
      at != nullptr ? Hex(actual.data(), n < actual.size() ? n : actual.size()).c_str() : "unresolved", what);
  return false;
}

}  // namespace

bool Install(std::uintptr_t gameBase, bool isServer, const FrameWork& work) {
  if (g_answered) return g_installed;
  g_answered = true;
  // The prologue to the boundary a detour cuts at (MOV RBX,RCX ends at +13), and the two call sites whose callees the body calls.
  if (!BytesAt(gameBase, ft::kFollowUpdateVa, ft::kPrologueBytes.data(), ft::kPrologueBoundary, "prologue")) return false;
  for (const ft::CallSite& site : ft::kCallSites) {
    if (!BytesAt(gameBase, site.site, site.bytes.data(), site.bytes.size(), "call site")) return false;
  }
  if (!::nevr_combat::contain::Install()) {
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.COMBAT] drone follow crash guard not installed reason=no_fault_handler error=%lu (the stock update runs)",
        GetLastError());
    return false;
  }
  void* const target = nevr::ResolveVA_Checked(gameBase, ft::kFollowUpdateVa);
  if (!::nevr_combat::GateWrite(target, ft::kPrologueBoundary, kHookName)) return false;  // GateWrite logs the range it met
  g_clockFallback = reinterpret_cast<ClockFallbackFn>(nevr::ResolveVA_Checked(gameBase, ft::kCalleeClockFallback));
  g_followStep = reinterpret_cast<FollowStepFn>(nevr::ResolveVA_Checked(gameBase, ft::kCalleePerFollowerStep));
  g_work = work;
  g_trampoline = reinterpret_cast<UpdateFn>(target);
  if (!PatchDetour(&g_trampoline, reinterpret_cast<PVOID>(&Replacement), kHookName)) {  // PatchDetour logs the failure (N126)
    g_work = FrameWork{};
    return false;
  }
  g_installed = true;
  const bool droneOn = work.fx != nullptr;
  Log(EchoVR::LogLevel::Info,
      "[NEVR.COMBAT] drone follow update replaced va=%p drone_work=%s (the update skips while its orbit target is null and contains "
      "a fault inside it)",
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
