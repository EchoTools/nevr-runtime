#pragma once

// The PC edge of the combat core's port (combat/combat_host.h; docs/quest/combat/combat_host.md, "The PC edge").
//
// WindowsHost binds the five calls of the concept CombatHost to the host's typed-message half through the plugin ABI's three
// broadcast calls (nevr/broadcast.h), the way a plugin calls them: it holds a copy of the NevrGameContext the host built, with
// the plugin id set to kCombatPluginId, so the combat core is the one owner of every handler it registers
// (runtime/ext/plugin_broadcast.h RemoveListeners(kCombatPluginId) drops them). It includes no runtime header, so the runtime
// links this library and not the other way round.
//
// The runtime creates the process's one WindowsHost (runtime/combat/combat_edge.h, S58) and calls Tick() once per frame; the
// binding seams register their listeners through it, and the cutover seams hand the core a reference to it.
//
// What it adds to the plain forwarding:
//   - a listen that answers kNotReady (the broadcaster is not up) is remembered and tried again by Tick(); a listen that
//     answers anything else, kNotOffered included, is final and is never asked again;
//   - a received message reaches the core's Handler with its sender, through one trampoline and the registration table below:
//     no allocation per message, no global;
//   - the records [NEVR.COMBAT] names for it (combat_host.md), each bounded per window.
//
// Threads: every call is made on the game thread (Listen may be made from the init that runs before the frame loop), as the
// plugin ABI requires of Send and AuthorityPeer; the class holds no lock.
//
// Lifetime: the host keeps the address of each registration slot as the handler's user pointer until it removes the listeners
// of kCombatPluginId, so a WindowsHost must outlive them and is neither copied nor moved.

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

#include "combat/combat_host.h"
#include "nevr/plugin_interface.h"

namespace nevr_combat {

/// The id the edge registers every handler under: the owner the host removes them by.
inline constexpr char kCombatPluginId[] = "combat";

/// The combat core's message types (combat/combat_messages.h): the registrations the edge's table holds.
inline constexpr std::size_t kMessageTypeCount = 15;
inline constexpr std::size_t kMaxListeners = kMessageTypeCount;

/// A record line is built in a buffer of this size and cut when it would pass it.
inline constexpr std::size_t kLineBytes = 1024;

/// The lines a limiter writes in one window: at most kLogLinesPerWindow in kLogWindowMs, the rest counted and reported by the
/// next written line (docs/standards/logging.md volume budget; ADR 0050 section 8).
inline constexpr std::uint64_t kLogWindowMs = 10000;
inline constexpr std::uint32_t kLogLinesPerWindow = 10;

/// The (peer, kind) pairs the message-line limiter remembers at once: every combat message type for every peer the host
/// can hold at once. There is no game record for a log table (AGENTS.md "Limit source": the reconstruction gives neither a
/// value nor a method), so the capacity is computed from this tree's own bound: kMaxLoggedPeers is the host's own
/// AcceptLimiter::kMaxPeers (src/runtime/compat/peer_message_rules.h, 32; a combat library may not include that header, so
/// a test ties the two numbers), times the combat message types. A match of 10 peers has up to 10 x 15 = 150 live pairs
/// (ADR 0050 section 4: a server sends 8 kinds to each peer and receives 7 from each), so a smaller table would forget a
/// spent budget while it is still live and write more than the bound. A pair past the capacity replaces the one used
/// least recently, whose budget is then forgotten.
inline constexpr std::size_t kMaxLoggedPeers = 32;
inline constexpr std::size_t kLogLimiterEntries = kMessageTypeCount * kMaxLoggedPeers;

/// How long a listen may answer kNotReady before the edge writes one Warning about it (it goes on asking every frame).
inline constexpr std::uint64_t kPendingWarnMs = 60000;

/// The name a message type shows in a log line as `kind`: the message's name without its `nevr_combat_` prefix, or "unknown"
/// for a type that is none of the fifteen.
std::string_view KindName(std::uint64_t type) noexcept;

/// A log bound: at most kLogLinesPerWindow lines in each kLogWindowMs window. The lines a window does not write are counted
/// and the next written line carries the count, so none goes uncounted.
class WindowLimiter {
 public:
  /// True when this line is written now; `*unlogged` is then the count of lines not written since the last written one.
  bool Take(std::uint64_t nowMs, std::uint64_t* unlogged) noexcept {
    if (!started_ || nowMs - windowStartMs_ >= kLogWindowMs) {
      started_ = true;
      windowStartMs_ = nowMs;
      written_ = 0;
    }
    if (written_ >= kLogLinesPerWindow) {
      ++pending_;
      return false;
    }
    ++written_;
    *unlogged = pending_;
    pending_ = 0;
    return true;
  }

 private:
  bool started_ = false;
  std::uint64_t windowStartMs_ = 0;
  std::uint32_t written_ = 0;
  std::uint64_t pending_ = 0;
};

/// The bound of ADR 0050 section 8 for the message lines: at most kLogLinesPerWindow lines for each (peer, kind) in each
/// kLogWindowMs window, each pair counting its own unwritten lines.
class PeerKindLimiter {
 public:
  /// True when this (peer, kind) line is written now; `*unlogged` is then the count of that pair's lines not written since
  /// its last written one.
  bool Take(std::uint64_t peer, std::size_t kind, std::uint64_t nowMs, std::uint64_t* unlogged) noexcept {
    Entry* entry = Find(peer, kind, nowMs);
    entry->lastMs = nowMs;
    return entry->window.Take(nowMs, unlogged);
  }

 private:
  struct Entry {
    bool used = false;
    std::uint64_t peer = 0;
    std::size_t kind = 0;
    std::uint64_t lastMs = 0;
    WindowLimiter window;
  };
  Entry* Find(std::uint64_t peer, std::size_t kind, std::uint64_t nowMs) noexcept {
    Entry* victim = &entries_[0];
    for (Entry& entry : entries_) {
      if (entry.used && entry.peer == peer && entry.kind == kind) return &entry;
      if (!victim->used) continue;
      if (!entry.used || entry.lastMs < victim->lastMs) victim = &entry;
    }
    *victim = Entry{};
    victim->used = true;
    victim->peer = peer;
    victim->kind = kind;
    victim->lastMs = nowMs;
    return victim;
  }

  std::array<Entry, kLogLimiterEntries> entries_{};
};

class WindowsHost {
 public:
  /// A millisecond clock for a test to set; the default reads GetTickCount64, as the CDN's WindowsEnv does.
  using Clock = std::uint64_t (*)() noexcept;

  /// `host` is the context the host built (null is allowed: every call then answers kNotOffered); only the part its ctx_size
  /// covers is copied. `role` is "server" or "client" and must outlive the edge (a literal). `clock` null reads the system's.
  WindowsHost(const NevrGameContext* host, const char* role, Clock clock = nullptr) noexcept;
  WindowsHost(const WindowsHost&) = delete;
  WindowsHost& operator=(const WindowsHost&) = delete;

  HostStatus Send(std::uint64_t peer, std::uint64_t type, Bytes body) noexcept;
  HostStatus Listen(std::uint64_t type, Handler handler, void* user) noexcept;
  PeerResult AuthorityPeer() noexcept;
  std::uint64_t NowMs() const noexcept;
  void Log(const LogRecord& record) noexcept;

  /// Once per frame, once something was registered: tries again each listen the host answered kNotReady for, and writes
  /// `combat broadcast bound` when the last of them is bound. With nothing registered it does four comparisons (pending,
  /// nothing pending, announced, bound) and returns: no host call, no allocation, no log. Once announced it does three.
  void Tick() noexcept;

 private:
  enum class SlotState : std::uint8_t { kFree, kPending, kBound };
  /// One registration: the core's handler and user pointer, and the edge that owns it. Its address is the user pointer the host
  /// holds, so Deliver finds the core's handler without a lookup.
  struct Slot {
    WindowsHost* owner = nullptr;
    std::uint64_t type = 0;
    Handler handler = nullptr;
    void* user = nullptr;
    SlotState state = SlotState::kFree;
  };
  enum class Direction : std::uint8_t { kSent, kReceived };

  static void Deliver(void* slot, std::uint64_t sender, std::uint64_t type, const void* body, std::uint64_t size) noexcept;
  static std::size_t KindIndex(std::uint64_t type) noexcept;

  void Receive(const Slot& slot, std::uint64_t sender, std::uint64_t type, const void* body, std::uint64_t size) noexcept;
  Slot* FindSlot(std::uint64_t type) noexcept;
  void RetryPending() noexcept;
  void LogMessage(Direction direction, std::uint64_t type, std::uint64_t peer, std::uint64_t bytes) noexcept;
  void Refuse(std::uint64_t type, std::uint64_t peer, std::uint64_t bytes, std::string_view reason) noexcept;
  void ReportNotBound(std::uint64_t type, HostStatus status, std::int32_t code) noexcept;
  void WarnIfPendingTooLong() noexcept;
  void Write(LogLevel level, std::string_view event, std::span<const LogField> fields) noexcept;

  NevrGameContext ctx_{};
  const char* role_;
  Clock clock_;
  std::array<Slot, kMaxListeners> slots_{};
  std::size_t pending_ = 0;
  std::size_t bound_ = 0;
  bool announced_ = false;
  bool pendingWarned_ = false;
  std::uint64_t pendingSinceMs_ = 0;
  PeerKindLimiter messageLimiter_;
  WindowLimiter refusedLimiter_;
  WindowLimiter notBoundLimiter_;
};

}  // namespace nevr_combat
