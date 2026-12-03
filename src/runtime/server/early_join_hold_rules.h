#pragma once

// Early join hold on the PC dedicated server: the pure decisions. A client's join request (SNSLobbyJoinRequestv4) can reach the
// game's host handler (CNSLobby::JoinRequestCBHost, echovr.exe 0x14060A920) before the service's session start
// (SNSLobbyStartSessionv4, CNSLobby::StartSessionCBHost 0x140616AE0) has built the entrant table. The stock handler then finds no
// slot and rejects with reason 4 or 5 ("lobby full" is 5) and disconnects the peer. The hold keeps such a join, and gives it to the
// stock handler once the table exists, so the game's own flow takes over (the client waits on the owner state's "ingame" through the
// level load). The pairing is docs/reference/join-hold.md "Early join hold". No game image, no clock of its own (the caller passes
// milliseconds), no lock (early_join_hold.cpp holds one around the Gate).

#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace nevr_early_join_hold {

/// The longest a join is held: the game's own wait for a connection's join request. The game stores 60.0f (0x42700000) in the
/// pending-connection record when the connection arrives (echovr.exe 0x1406008F0, `*puVar5 = 0x42700000` at record+0x18, called
/// from the "pending connection from %s" callback 0x140606430), and CNSLobby::Update (0x140617890) removes the peer when it runs
/// out (RemovePeer, call at 0x140617983; the countdown itself is INFERRED, not read). A join held for this long, measured from the
/// join's arrival, is given to the stock handler: with the pending record still there it rejects the join; with the record gone
/// (the game removed the peer first, which drops the held join, DropPeer) there is nothing to give.
constexpr std::uint64_t kPendingConnectionTimeoutMs = 60000;

/// One held join: the peer, the entrant records the request named (copied: the game frees its buffer when the handler returns),
/// how many there are, and when it arrived. The game's own decode produced the count and the records, so the copy is no larger than
/// what the game already holds for this request. One peer holds one join (Admit).
struct Held {
  std::uint64_t peer = 0;
  std::vector<std::uint8_t> entrants;
  std::uint64_t count = 0;
  std::uint64_t arrivedMs = 0;
};

enum class Verdict { kPassThrough, kHeld };

struct Due {
  std::vector<Held> released;  // the session start was applied: given to the stock handler, in arrival order
  std::vector<Held> expired;   // held for kPendingConnectionTimeoutMs with no start: given to the stock handler
};

class Gate {
 public:
  /// A join arrived. `started` is true when the entrant table exists (the session start was applied). kHeld: the copy was queued
  /// and the caller must not run the stock handler now. kPassThrough: run it now. Once anything is queued every later join
  /// queues behind it, so none overtakes another and the slot order stays the order of arrival.
  ///
  /// Not held, so the stock handler decides it: a join naming no entrants (the game rejects it, reason 1), and a second join from a
  /// peer that already has one held (the held join has not erased the peer's pending record, so the stock handler would take the
  /// second one as the peer's first; running it now refuses the peer as the game does, and the disconnect drops the held join).
  /// Nothing else bounds how many are held: each held join is a pending connection, which the game itself removes after
  /// kPendingConnectionTimeoutMs, and the removal drops the join (DropPeer).
  Verdict Admit(bool started, Held&& join) {
    if (join.count == 0 || Holds(join.peer)) return Verdict::kPassThrough;
    if (queue_.empty() && started) return Verdict::kPassThrough;
    queue_.push_back(std::move(join));
    return Verdict::kHeld;
  }

  /// What is due now. With the start applied, every held join is released. Without it, the joins held for
  /// kPendingConnectionTimeoutMs expire and the rest stay. A clock that went back counts as no wait.
  Due TakeDue(bool started, std::uint64_t nowMs) {
    Due out;
    if (queue_.empty()) return out;
    if (started) {
      out.released = std::move(queue_);
      queue_.clear();
      return out;
    }
    std::vector<Held> kept;
    for (Held& held : queue_) {
      const std::uint64_t waited = nowMs >= held.arrivedMs ? nowMs - held.arrivedMs : 0;
      (waited >= kPendingConnectionTimeoutMs ? out.expired : kept).push_back(std::move(held));
    }
    queue_ = std::move(kept);
    return out;
  }

  /// The game removed `peer` (it disconnected, timed out or the session ended: RemovePeer, echovr.exe 0x140610C50): its held join
  /// is dropped, never given to the handler, which would find no pending record for it. Returns what was dropped.
  std::vector<Held> DropPeer(std::uint64_t peer) {
    std::vector<Held> dropped;
    std::vector<Held> kept;
    for (Held& held : queue_) (held.peer == peer ? dropped : kept).push_back(std::move(held));
    queue_ = std::move(kept);
    return dropped;
  }

  std::size_t QueueSize() const { return queue_.size(); }

 private:
  bool Holds(std::uint64_t peer) const {
    for (const Held& held : queue_) {
      if (held.peer == peer) return true;
    }
    return false;
  }

  std::vector<Held> queue_;
};

}  // namespace nevr_early_join_hold
