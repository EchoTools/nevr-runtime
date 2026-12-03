#include "runtime/server/early_join_hold.h"

#include <winsock2.h>
#include <windows.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <limits>
#include <mutex>
#include <string>

#include "abi/echovr_functions.h"
#include "core/logging.h"
#include "nevr/pc/nevr_common.h"
#include "runtime/hook/addresses.h"
#include "runtime/hook/patching.h"
#include "runtime/server/early_join_hold_rules.h"

namespace nevr_early_join_hold {
namespace {

// The first 8 bytes of CNSLobby::JoinRequestCBHost (echovr.exe 0x14060A920) and of RemovePeer (0x140610C50); tools/hook_identity_manifest.json.
constexpr std::array<std::uint8_t, 8> kJoinRequestPrologue = {0x48, 0x89, 0x5C, 0x24, 0x08, 0x55, 0x56, 0x57};
constexpr std::array<std::uint8_t, 8> kRemovePeerPrologue = {0x40, 0x53, 0x56, 0x48, 0x83, 0xEC, 0x38, 0x48};
constexpr std::uint64_t kImageBase = 0x140000000ULL;  // echovr.exe's image base, for the log lines' virtual addresses

// What the handler reads, from its decompilation (ReVault echovr.exe 0x14060A920, `FUN_14060a920(lobby, request)`): the request is
// {SPeer peer at +0, entrants pointer at +8, entrant count at +0x10}, each entrant 0x28 bytes; the lobby's entrant table size is the
// 64-bit word at +0xD0, which CNSLobby::StartSessionCBHost (0x140616AE0) sets and which is 0 before it.
struct JoinRequest {
  std::uint64_t peer;
  const std::uint8_t* entrants;
  std::uint64_t count;
};
constexpr std::size_t kEntrantBytes = 0x28;
constexpr unsigned kNibbleBits = 4;
constexpr unsigned kNibbleMask = 0xF;
constexpr std::size_t kLobbyEntrantTableSizeOffset = 0xD0;

using JoinRequestFn = void(__fastcall*)(void* lobby, JoinRequest* request);
// RemovePeer(lobby, peer, reason) (echovr.exe 0x140610C50, ReVault raw decompilation `FUN_140610c50(longlong, ulonglong, undefined1)`).
using RemovePeerFn = void(__fastcall*)(void* lobby, std::uint64_t peer, std::uint8_t reason);

JoinRequestFn g_original = nullptr;
RemovePeerFn g_originalRemovePeer = nullptr;
std::mutex g_mutex;
Gate g_gate;
void* g_lobby = nullptr;                 // the CNSLobby the held joins belong to, under g_mutex
std::string g_sessionId;                 // for the log lines, under g_mutex
std::atomic<bool> g_active{false};       // both hooks are in
std::atomic<std::size_t> g_queued{0};    // the queue size, readable without the lock (ReleaseDue's idle path)

const char* Show(const std::string& id) { return id.empty() ? "none" : id.c_str(); }

bool TableExists(const void* lobby) {
  return lobby != nullptr && *reinterpret_cast<const std::uint64_t*>(static_cast<const std::uint8_t*>(lobby) + kLobbyEntrantTableSizeOffset) != 0;
}

void __fastcall JoinRequestDetour(void* lobby, JoinRequest* request) {
  if (!g_active.load(std::memory_order_acquire) || request == nullptr || request->entrants == nullptr || request->count == 0 ||
      request->count > std::numeric_limits<std::size_t>::max() / kEntrantBytes) {
    g_original(lobby, request);
    return;
  }
  Held held;
  held.peer = request->peer;
  held.count = request->count;
  held.entrants.assign(request->entrants, request->entrants + static_cast<std::size_t>(request->count) * kEntrantBytes);
  std::size_t queued = 0;
  std::string session;
  bool pass = false;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    held.arrivedMs = GetTickCount64();
    pass = g_gate.Admit(TableExists(lobby), std::move(held)) == Verdict::kPassThrough;
    if (!pass) {
      g_lobby = lobby;
      queued = g_gate.QueueSize();
      g_queued.store(queued, std::memory_order_release);
      session = Show(g_sessionId);
    }
  }
  if (pass) {
    g_original(lobby, request);
    return;
  }
  Log(EchoVR::LogLevel::Info,
      "[NEVR.GAMESERVER] early join held peer=0x%llx entrants=%llu queued=%zu session=%s (the session start has not been applied: "
      "the join waits for it, where the game would refuse it as full)",
      static_cast<unsigned long long>(request->peer), static_cast<unsigned long long>(request->count), queued, session.c_str());
}

// The game removed a peer (it disconnected, its join wait ran out or the session ended): a join held for it is dropped, because the
// handler would find no pending connection for it. Runs on whichever thread the game calls RemovePeer from.
void __fastcall RemovePeerDetour(void* lobby, std::uint64_t peer, std::uint8_t reason) {
  if (g_queued.load(std::memory_order_acquire) != 0) {
    std::vector<Held> dropped;
    std::string session;
    std::uint64_t now = 0;
    {
      std::lock_guard<std::mutex> lock(g_mutex);
      now = GetTickCount64();
      dropped = g_gate.DropPeer(peer);
      g_queued.store(g_gate.QueueSize(), std::memory_order_release);
      session = Show(g_sessionId);
    }
    for (const Held& join : dropped) {
      Log(EchoVR::LogLevel::Info,
          "[NEVR.GAMESERVER] early join dropped peer=0x%llx entrants=%llu held_ms=%llu remove_reason=%u session=%s (the game removed "
          "the peer before the session start was applied: it disconnected, ran out of time to join, or the session ended)",
          static_cast<unsigned long long>(join.peer), static_cast<unsigned long long>(join.count),
          static_cast<unsigned long long>(now - join.arrivedMs), static_cast<unsigned>(reason), session.c_str());
    }
  }
  g_originalRemovePeer(lobby, peer, reason);
}

void Give(void* lobby, const Held& join) {
  JoinRequest request{join.peer, join.entrants.data(), join.count};
  g_original(lobby, &request);
}

std::string HexBytes(const std::uint8_t* bytes, std::size_t size) {
  static constexpr char kDigits[] = "0123456789abcdef";
  std::string out;
  for (std::size_t i = 0; i < size; ++i) {
    out.push_back(kDigits[bytes[i] >> kNibbleBits]);
    out.push_back(kDigits[bytes[i] & kNibbleMask]);
  }
  return out;
}

void* AddressOf(std::uintptr_t rva) { return reinterpret_cast<void*>(reinterpret_cast<std::uintptr_t>(EchoVR::g_GameBaseAddress) + rva); }

// Checks the prologue, then installs the detour (PatchDetour logs a failed hook, N126). False leaves the game as it was.
template <typename Fn>
bool Hook(std::uintptr_t rva, const std::array<std::uint8_t, 8>& prologue, const char* name, Fn* original, PVOID detour) {
  void* address = AddressOf(rva);
  if (!nevr::ValidatePrologue(address, prologue.data(), prologue.size())) {
    const std::string expected = HexBytes(prologue.data(), prologue.size());
    const std::string actual = HexBytes(static_cast<const std::uint8_t*>(address), prologue.size());
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.GAMESERVER] early join hold not armed name=%s va=0x%llX reason=prologue_mismatch expected=%s actual=%s (no detour was "
        "installed; an early join is refused as full)",
        name, static_cast<unsigned long long>(kImageBase + rva), expected.c_str(), actual.c_str());
    return false;
  }
  *original = reinterpret_cast<Fn>(address);
  if (PatchDetour(original, detour, name)) return true;
  *original = nullptr;
  Log(EchoVR::LogLevel::Warning,
      "[NEVR.GAMESERVER] early join hold not armed name=%s va=0x%llX reason=detour_failed (an early join is refused as full)", name,
      static_cast<unsigned long long>(kImageBase + rva));
  return false;
}

}  // namespace

void Install(bool isServer) {
  if (!isServer) {
    Log(EchoVR::LogLevel::Info, "[NEVR.GAMESERVER] early join hold off reason=client (a join is handled as it arrives)");
    return;
  }
  // Both detours or neither: a hold with no RemovePeer detour would replay joins of peers the game already removed.
  if (!Hook(nevr_patch_addresses::CNSLOBBY_REMOVE_PEER, kRemovePeerPrologue, "RemovePeer", &g_originalRemovePeer,
            reinterpret_cast<PVOID>(&RemovePeerDetour))) {
    return;
  }
  if (!Hook(nevr_patch_addresses::CNSLOBBY_JOIN_REQUEST_CB_HOST, kJoinRequestPrologue, "JoinRequestCBHost", &g_original,
            reinterpret_cast<PVOID>(&JoinRequestDetour))) {
    const MH_STATUS status = PatchRetire(AddressOf(nevr_patch_addresses::CNSLOBBY_REMOVE_PEER));
    const bool gone = status == MH_OK || status == MH_ERROR_NOT_CREATED;
    Log(gone ? EchoVR::LogLevel::Info : EchoVR::LogLevel::Warning,
        "[NEVR.GAMESERVER] early join hold RemovePeer detour %s status=%s (the join detour did not install, so the hold is off%s)",
        gone ? "removed" : "NOT removed", MH_StatusToString(status),
        gone ? "" : "; the RemovePeer detour stays and passes every call through");
    return;
  }
  g_active.store(true, std::memory_order_release);
  Log(EchoVR::LogLevel::Info,
      "[NEVR.GAMESERVER] early join hold on bound_ms=%llu hooks=2 (a join that reaches the host before the session start waits for "
      "it, or for the game to remove its peer)",
      static_cast<unsigned long long>(kPendingConnectionTimeoutMs));
}

void ReleaseDue() {
  if (!g_active.load(std::memory_order_acquire) || g_queued.load(std::memory_order_acquire) == 0) return;
  Due due;
  void* lobby = nullptr;
  std::string session;
  std::uint64_t now = 0;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    now = GetTickCount64();
    lobby = g_lobby;
    due = g_gate.TakeDue(TableExists(lobby), now);
    g_queued.store(g_gate.QueueSize(), std::memory_order_release);
    session = Show(g_sessionId);
  }
  for (const Held& join : due.released) {
    Log(EchoVR::LogLevel::Info,
        "[NEVR.GAMESERVER] early join released peer=0x%llx entrants=%llu held_ms=%llu session=%s (the session start was applied: the "
        "game's handler decides the join now)",
        static_cast<unsigned long long>(join.peer), static_cast<unsigned long long>(join.count),
        static_cast<unsigned long long>(now - join.arrivedMs), session.c_str());
    Give(lobby, join);
  }
  for (const Held& join : due.expired) {
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.GAMESERVER] early join expired peer=0x%llx entrants=%llu held_ms=%llu bound_ms=%llu session=%s (no session start was "
        "applied within the game's own wait for a join: the game's handler refuses the join, reason 4 or 5, or finds the peer gone)",
        static_cast<unsigned long long>(join.peer), static_cast<unsigned long long>(join.count),
        static_cast<unsigned long long>(now - join.arrivedMs), static_cast<unsigned long long>(kPendingConnectionTimeoutMs),
        session.c_str());
    Give(lobby, join);
  }
}

void OnSessionCreate(const char* sessionId) {
  std::lock_guard<std::mutex> lock(g_mutex);
  g_sessionId = sessionId != nullptr ? sessionId : "";
}

void OnSessionEnd() {
  std::lock_guard<std::mutex> lock(g_mutex);
  g_sessionId.clear();
}

}  // namespace nevr_early_join_hold
