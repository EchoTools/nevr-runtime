#include "runtime/server/join_hold.h"

#include <winsock2.h>
#include <windows.h>

#include <array>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <set>
#include <string>

#include "abi/echovr_functions.h"
#include "core/logging.h"
#include "nevr/pc/nevr_common.h"
#include "runtime/hook/addresses.h"
#include "runtime/hook/load_timing.h"
#include "runtime/hook/patching.h"
#include "runtime/lifecycle/service_config.h"
#include "runtime/server/join_hold_rules.h"
#include "runtime/server/messages.h"

namespace nevr_join_hold {
namespace {

// The prologues the two detours are written against (echovr.exe, 8 bytes each; tools/hook_identity_manifest.json); LoadLevel's is shared with the timing hook.
constexpr std::array<std::uint8_t, 8> kEnableGameSpacesPrologue = {0x40, 0x55, 0x53, 0x57, 0x48, 0x8D, 0xAC, 0x24};

// CncaGameSpace::LoadLevel(this, p2, p3) returns a 64-bit value (the decompilation reads three parameters); its caller
// is the game-space init fiber, once per load fiber. CR15NetGame::EnableGameSpaces(netGame) runs once per entry to
// NetGame state 9 from the game's update queue. Neither is per-frame; the detours forward every argument and the
// return value unchanged.
using LoadLevelFn = std::uint64_t(__fastcall*)(void* gameSpace, std::uint64_t p2, void* p3);
using EnableGameSpacesFn = std::uint64_t(__fastcall*)(void* netGame);

LoadLevelFn g_originalLoadLevel = nullptr;
EnableGameSpacesFn g_originalEnableGameSpaces = nullptr;

std::mutex g_mutex;
Gate g_gate;
std::atomic<bool> g_loadLevelHooked{false};  // a join-hold detour is installed on LoadLevel (armed or not)
std::atomic<bool> g_active{false};  // hooks in and the key above 0: the gate is in use
std::atomic<std::size_t> g_queued{0};  // the queue size, readable without the lock (ReleaseDue's idle path)
std::atomic<bool> g_mapsHolding{false};  // the maps hold stands (ReleaseDue reads it with g_queued, without the lock)
std::set<std::string> g_mountedGroups;   // the groups whose maps mounted in this process, under g_mutex
std::string g_sessionId;                 // for the detours' lines, under g_mutex

#ifdef NEVR_TEST_HOOKS
std::atomic<std::uint64_t (*)()> g_clockForTest{nullptr};  // a host test's clock (SetClockForTest); null reads the system's
std::uint64_t NowMs() {
  const auto clock = g_clockForTest.load(std::memory_order_acquire);
  return clock != nullptr ? clock() : GetTickCount64();
}
#else
std::uint64_t NowMs() { return GetTickCount64(); }
#endif

const char* Show(const char* sessionId) { return sessionId != nullptr && sessionId[0] != '\0' ? sessionId : "none"; }

std::uint64_t __fastcall LoadLevelDetour(void* gameSpace, std::uint64_t p2, void* p3) {
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_gate.OnLoadBegin(NowMs());
    Log(EchoVR::LogLevel::Debug, "[NEVR.GAMESERVER] join hold load begin pending=%zu", g_gate.Pending());
  }
  // The join hold owns this address while its detour is installed (armed, or left in place after a failed removal), so it times the load too (load_timing.h).
  const std::uint64_t result = nevr_load_timing::TimedLoad(p2, g_originalLoadLevel, gameSpace, p2, p3);
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_gate.OnLoadEnd(NowMs());
    Log(EchoVR::LogLevel::Debug, "[NEVR.GAMESERVER] join hold load end pending=%zu", g_gate.Pending());
  }
  return result;
}

std::uint64_t __fastcall EnableGameSpacesDetour(void* netGame) {
  const std::uint64_t result = g_originalEnableGameSpaces(netGame);
  std::lock_guard<std::mutex> lock(g_mutex);
  const std::uint64_t now = NowMs();
  if (g_gate.OnSetEnabled(now)) {
    Log(EchoVR::LogLevel::Info, "[NEVR.GAMESERVER] join hold level set enabled session=%s after_ms=%llu",
        Show(g_sessionId.c_str()), static_cast<unsigned long long>(now - g_gate.ArmedMs()));
  }
  return result;
}

void LogDropped(std::size_t dropped, const char* cause, const char* sessionId) {
  if (dropped == 0) return;
  Log(EchoVR::LogLevel::Warning,
      "[NEVR.GAMESERVER] join hold cleared dropped=%zu cause=%s session=%s (held accepts for a session that is gone "
      "were not forwarded)",
      dropped, cause, Show(sessionId));
}

// The real hooker for ArmHooks: site 0 is EnableGameSpaces, site 1 is LoadLevel.
struct Site {
  std::uint64_t rva;
  const std::array<std::uint8_t, 8>* prologue;
  const char* name;
  void** original;
  PVOID detour;
};

constexpr std::size_t kLoadLevelSite = 1;  // kSites below

class GameHooker {
 public:
  bool Matches(std::size_t site) {
    const Site& s = kSites[site];
    const void* address = AddressOf(s);
    if (nevr::ValidatePrologue(address, s.prologue->data(), s.prologue->size())) return true;
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.GAMESERVER] join hold not armed name=%s va=0x%llX reason=prologue_mismatch expected=%s actual=%s "
        "(no detour was installed; the levels hold is off)",
        s.name, static_cast<unsigned long long>(0x140000000ULL + s.rva),
        nevr_load_timing::HexBytes(s.prologue->data(), s.prologue->size()).c_str(), nevr_load_timing::HexBytes(static_cast<const std::uint8_t*>(address), s.prologue->size()).c_str());
    return false;
  }

  bool Attach(std::size_t site) {
    const Site& s = kSites[site];
    void* address = AddressOf(s);
    *s.original = address;
    if (PatchDetour(s.original, s.detour, s.name)) {
      if (site == kLoadLevelSite) g_loadLevelHooked.store(true, std::memory_order_release);
      return true;
    }
    *s.original = nullptr;
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.GAMESERVER] join hold not armed name=%s va=0x%llX reason=detour_failed expected=%s actual=%s "
        "(the levels hold is off)",
        s.name, static_cast<unsigned long long>(0x140000000ULL + s.rva),
        nevr_load_timing::HexBytes(s.prologue->data(), s.prologue->size()).c_str(), nevr_load_timing::HexBytes(static_cast<const std::uint8_t*>(address), s.prologue->size()).c_str());
    return false;
  }

  // Removes a detour Attach installed (MH_RemoveHook disables it, with the other threads frozen, and writes the game's
  // bytes back). When it is gone, the pointer a detour still running calls through goes back to the game's own
  // function, since the trampoline it held is freed. When it is not, the detour stays and keeps its trampoline.
  void Retire(std::size_t site) {
    const Site& s = kSites[site];
    void* address = AddressOf(s);
    const MH_STATUS status = PatchRetire(address);
    const bool gone = status == MH_OK || status == MH_ERROR_NOT_CREATED;
    if (gone && site == kLoadLevelSite) g_loadLevelHooked.store(false, std::memory_order_release);
    if (gone) *s.original = address;  // a detour that stays installed keeps its trampoline: the real address is hooked
    Log(gone ? EchoVR::LogLevel::Info : EchoVR::LogLevel::Warning,
        "[NEVR.GAMESERVER] join hold hook %s name=%s va=0x%llX status=%s (the other detour failed, so the hold is not "
        "armed%s)",
        gone ? "removed" : "NOT removed", s.name, static_cast<unsigned long long>(0x140000000ULL + s.rva),
        MH_StatusToString(status), gone ? "" : "; this detour stays installed and passes every call through");
  }

 private:
  static void* AddressOf(const Site& s) {
    return reinterpret_cast<void*>(reinterpret_cast<std::uintptr_t>(EchoVR::g_GameBaseAddress) + s.rva);
  }

  static inline const Site kSites[kHookSites] = {
      {nevr_patch_addresses::CR15NETGAME_ENABLE_GAME_SPACES, &kEnableGameSpacesPrologue, "EnableGameSpaces",
       reinterpret_cast<void**>(&g_originalEnableGameSpaces), reinterpret_cast<PVOID>(&EnableGameSpacesDetour)},
      {nevr_patch_addresses::CNCAGAMESPACE_LOAD_LEVEL, &nevr_load_timing::kLoadLevelPrologue, "LoadLevel",
       reinterpret_cast<void**>(&g_originalLoadLevel), reinterpret_cast<PVOID>(&LoadLevelDetour)}};
};

}  // namespace

void Install(bool isServer) {
  const char* text = isServer ? NevrCfgJoinHoldMs() : nullptr;
  const InstallPlan plan = PlanInstall(isServer, text);
  for (const Line& line : plan.lines)
    Log(line.warning ? EchoVR::LogLevel::Warning : EchoVR::LogLevel::Info, "%s", line.text.c_str());
  if (plan.timeoutMs == 0) return;

  // Both prologues are checked before either detour goes in, so a mismatch leaves the game untouched; a detour that
  // fails after its prologue matched has the other one removed again (ArmHooks).
  GameHooker hooker;
  if (ArmHooks(hooker) != ArmOutcome::kArmed) return;  // g_active stays false: the gate is never used

  {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_gate.Configure(plan.timeoutMs);
  }
  g_active.store(true, std::memory_order_release);
  Log(EchoVR::LogLevel::Info,
      "[NEVR.GAMESERVER] join hold on timeout_ms=%u settle_ms=%llu hooks=2 (accepts wait until the session's levels are "
      "enabled)",
      plan.timeoutMs, static_cast<unsigned long long>(kSettleMs));
}

bool HooksLoadLevel() { return g_loadLevelHooked.load(std::memory_order_acquire); }

bool Admit(const void* encoded, std::size_t size, std::size_t entrants, const char* sessionId) {
  if (!g_active.load(std::memory_order_acquire) || encoded == nullptr) return false;
  Held held;
  held.bytes.assign(static_cast<const std::uint8_t*>(encoded), static_cast<const std::uint8_t*>(encoded) + size);
  held.entrants = entrants;
  std::lock_guard<std::mutex> lock(g_mutex);
  held.arrivedMs = NowMs();
  if (!g_gate.Admit(std::move(held))) return false;
  g_queued.store(g_gate.QueueSize(), std::memory_order_release);
  Log(EchoVR::LogLevel::Info,
      "[NEVR.GAMESERVER] join hold held accept count=%zu queued=%zu pending_loads=%zu session=%s (forwarded when the "
      "session's levels are enabled)",
      entrants, g_gate.QueueSize(), g_gate.Pending(), Show(sessionId));
  return true;
}

// The maps hold's deadline (ADR 0048 decision 17): lifted here, once, with the Warning naming the group, the set's size, the
// bytes fetched, the timeout and the consequence. Called under g_mutex, every frame the hold stands.
void PollMapsLocked(std::uint64_t now) {
  nevr_maps::ServerMapHold& maps = g_gate.Maps();
  if (!maps.Holding()) return;
  if (maps.Poll(now) != nevr_maps::ServerMapHold::Step::kTimeout) return;
  g_mapsHolding.store(false, std::memory_order_release);
  Log(EchoVR::LogLevel::Warning, "%s", nevr_maps::MapHoldTimeoutLine(maps.Group(), maps.Plan(), maps.TimeoutMs()).c_str());
}

void ReleaseDue(void* broadcaster, const char* sessionId) {
  if (!g_active.load(std::memory_order_acquire)) return;
  if (g_queued.load(std::memory_order_acquire) == 0 && !g_mapsHolding.load(std::memory_order_acquire)) return;
  Release due;
  std::uint64_t now = 0;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    now = NowMs();
    PollMapsLocked(now);
    due = g_gate.TakeDue(now);
    g_queued.store(g_gate.QueueSize(), std::memory_order_release);
  }
  struct Sink {
    void* broadcaster;
    const char* sessionId;
    void Forwarded(const Held& held, std::uint64_t waited, ReleaseReason reason) const {
      const bool timeout = reason == ReleaseReason::kTimeout;
      Log(timeout ? EchoVR::LogLevel::Warning : EchoVR::LogLevel::Info,
          "[NEVR.GAMESERVER] join hold released accept count=%zu after_ms=%llu reason=%s session=%s%s", held.entrants,
          static_cast<unsigned long long>(waited), ReleaseReasonName(reason), Show(sessionId),
          timeout ? " (the levels were not seen enabled; the accept is forwarded anyway)" : "");
      EchoVR::BroadcasterReceiveLocalEvent(static_cast<EchoVR::Broadcaster*>(broadcaster),
                                           Sym::LobbyAcceptPlayersSuccessV2, "SNSLobbyAcceptPlayersSuccessv2",
                                           const_cast<std::uint8_t*>(held.bytes.data()), held.bytes.size());
    }
    void Dropped(const Held& held, std::uint64_t waited, ReleaseReason reason) const {
      Log(EchoVR::LogLevel::Warning,
          "[NEVR.GAMESERVER] join hold dropped accept count=%zu after_ms=%llu reason=%s session=%s (no broadcaster or "
          "send function to forward it to; the accept was not delivered)",
          held.entrants, static_cast<unsigned long long>(waited), ReleaseReasonName(reason), Show(sessionId));
    }
  } sink{broadcaster, sessionId};
  Deliver(due, now, broadcaster != nullptr && EchoVR::BroadcasterReceiveLocalEvent != nullptr, sink);
}

void OnSessionCreate(const char* sessionId) {
  if (!g_active.load(std::memory_order_acquire)) return;
  std::size_t dropped = 0;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_sessionId = sessionId != nullptr ? sessionId : "";
    dropped = g_gate.Arm(NowMs());
    g_queued.store(0, std::memory_order_release);
  }
  LogDropped(dropped, "session_create", sessionId);
}

void OnSessionEnd(const char* cause, const char* sessionId) {
  if (!g_active.load(std::memory_order_acquire)) return;
  std::size_t dropped = 0;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    dropped = g_gate.Clear();
    g_queued.store(0, std::memory_order_release);
    g_mapsHolding.store(false, std::memory_order_release);
  }
  LogDropped(dropped, cause, sessionId);
}

void MapsEnable(bool isServer) {
  if (!isServer) return;
  g_active.store(true, std::memory_order_release);
}

MapsArmResult MapsArm(const std::string& group) {
  std::lock_guard<std::mutex> lock(g_mutex);
  nevr_maps::ServerMapHold& maps = g_gate.Maps();
  if (group.empty()) {
    maps.Clear();
    g_mapsHolding.store(false, std::memory_order_release);
    return MapsArmResult::kNoGroup;
  }
  const nevr_maps::SessionCheck check = nevr_maps::SessionCheckFor(group, g_mountedGroups.count(group) != 0);
  const MapsArmResult armed = check == nevr_maps::SessionCheck::kRecheck ? MapsArmResult::kRecheck : MapsArmResult::kArmed;
  // A hold already standing for this group keeps its deadline: a session both frames name arms it once.
  if (maps.Holding() && maps.Group() == group) return armed;
  maps.Arm(group, NowMs());
  g_mapsHolding.store(true, std::memory_order_release);
  Log(EchoVR::LogLevel::Info, "%s", nevr_maps::MapHoldArmedLine(group, nevr_maps::kMapHoldCeilingMs).c_str());
  return armed;
}

void MapsNoteProgress(const std::string& group, const nevr_maps::HoldPlan& plan) {
  std::lock_guard<std::mutex> lock(g_mutex);
  g_gate.Maps().Note(group, plan);
}

void MapsNoteMounted(const std::string& group) {
  std::lock_guard<std::mutex> lock(g_mutex);
  g_mountedGroups.insert(group);
  nevr_maps::ServerMapHold& maps = g_gate.Maps();
  const std::uint64_t armed = maps.ArmedMs();
  const std::uint64_t now = NowMs();
  if (maps.Mounted(group) != nevr_maps::ServerMapHold::Step::kMounted) return;
  g_mapsHolding.store(false, std::memory_order_release);
  Log(EchoVR::LogLevel::Info, "%s",
      nevr_maps::MapHoldMountedLine(group, now >= armed ? now - armed : 0).c_str());
}

void MapsNoteUpdated(const std::string& group, const std::vector<std::string>& ids) {
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_mountedGroups.insert(group);
    g_gate.Maps().Updated(group);
  }
  Log(EchoVR::LogLevel::Warning, "%s", nevr_maps::MapUpdateLine(group, ids).c_str());
}

void MapsNoteCheckFailed(const std::string& group, const std::string& reason) {
  const char* held_for = "";
  std::string held_group;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!nevr_maps::FailedCheckGoesAhead(g_mountedGroups.count(group) != 0)) return;
    if (g_gate.Maps().Mounted(group) == nevr_maps::ServerMapHold::Step::kMounted) {
      g_mapsHolding.store(false, std::memory_order_release);
    } else {
      // A hold the failed check did not lift still keeps the joins waiting: the line says so, never that the session goes ahead (#2773).
      held_for = nevr_maps::FailedCheckHeldFor(g_gate.Maps(), group);
      held_group = g_gate.Maps().Group();
    }
  }
  const std::string line = held_for[0] != '\0' ? nevr_maps::MapCheckFailedHeldLine(group, reason, held_for, held_group)
                                               : nevr_maps::MapCheckFailedLine(group, reason);
  Log(EchoVR::LogLevel::Warning, "%s", line.c_str());
}

#ifdef NEVR_TEST_HOOKS
void SetClockForTest(std::uint64_t (*clock)()) { g_clockForTest.store(clock, std::memory_order_release); }

void ResetForTest() {
  std::lock_guard<std::mutex> lock(g_mutex);
  g_gate = Gate();
  g_mountedGroups.clear();
  g_sessionId.clear();
  g_queued.store(0, std::memory_order_release);
  g_mapsHolding.store(false, std::memory_order_release);
  g_active.store(false, std::memory_order_release);
}

bool MapsHoldingForTest() { return g_mapsHolding.load(std::memory_order_acquire); }
#endif

}  // namespace nevr_join_hold
