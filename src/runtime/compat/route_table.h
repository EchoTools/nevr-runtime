#pragma once
// Which game socket a server reply goes back to (the bridge's routing decision, pure).
//
// The bar: every server reply goes back on the game socket that sent its request. The newest socket is never the rule.
// The bridge (ws_bridge.cpp) shares one login session between the game's sockets, so the server's frames arrive on one
// remote and this table says which game socket each message in a frame belongs to. It holds no socket: a game socket is a
// SocketId the bridge gave it (NewSocketId, never reused, so a new socket at a freed address is a different socket), and
// the bridge turns an id back into a live socket (or finds none and drops the bytes).
//
//   * Count(): the requests a game socket sends are counted in order (a sequence over all sockets), each with its symbol
//     (and, for a config request, its (type, id) key).
//   * Route(): each message of a server frame is matched to the oldest pending request it answers, over all sockets, and
//     goes to that request's socket; the request is used up. A frame that holds answers for two sockets is split in
//     segments, one per run of messages with the same socket, and nothing is dropped but what has no live owner.
//   * A reply nobody asked for goes to the socket of the current find, join or create (on the frame's login session). With none, a
//     lobby push (the lobby ping, a success with nothing outstanding) has no target and the bridge drops it, and any other push goes
//     to the login socket. The login, its settings and a login-family reply nobody asked for go to the login socket.
//     The friend list subscribe the bridge injects on the login socket is counted as that socket's request.
//   * RollBack(): a request whose frame was never sent forgets itself, so it cannot take a later answer.
//
// The server answers in the order it received the requests, across sockets (not checked against the stock server); a
// request that is never answered stays in its socket's queue (at most kMaxPendingPerSocket) and takes a later answer of its
// kind. Pure: no Windows, no ixwebsocket, tested natively (test_route_table.cpp).

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "runtime/compat/evr_codec.h"
#include "runtime/compat/lobby_frame.h"

namespace nevr_route_table {

using SocketId = uint64_t;
/// No socket: a segment with this target has no owner, and the bridge drops its bytes.
inline constexpr SocketId kNoSocket = 0;

/// The most unanswered requests one socket keeps; a request beyond that forgets the oldest. A bridge bookkeeping bound, not a limit of the
/// game's.
inline constexpr std::size_t kMaxPendingPerSocket = 64;

/// A new socket id: never 0, never given twice in the process.
inline SocketId NewSocketId() {
  static std::atomic<SocketId> next{0};
  return ++next;
}

/// Whether `request` is a find, join or create: the requests that make a socket the owner of the frames nobody asked for.
inline bool IsLobbyRequest(uint64_t request) {
  return request == nevr_evr_codec::kSymFindSessionRequest || request == nevr_evr_codec::kSymJoinSessionRequest ||
         request == nevr_evr_codec::kSymCreateSessionRequest;
}

/// Whether a server reply is a lobby reply the table matches to a request (the find, join and create answers, the matchmaker status,
/// the player sessions list, the directory, the pending-session cancel).
inline bool IsLobbyReply(uint64_t reply) {
  return reply == nevr_lobby_frame::kSymSessionSuccess || reply == nevr_lobby_frame::kSymSessionFailure ||
         reply == nevr_lobby_frame::kSymMatchmakerStatus || reply == nevr_lobby_frame::kSymPlayerSessionsSuccess ||
         reply == nevr_lobby_frame::kSymDirectoryJson || reply == nevr_evr_codec::kSymPendingSessionCancel;
}

/// The login family: the replies the stock game takes only from the login socket's peer (session_router.cpp IsLoginSessionReply is the
/// list the Quest router drops them by). The login and its settings are the login socket's own; the others answer a request.
inline bool IsLoginFamilyReply(uint64_t reply) {
  switch (reply) {
    case nevr_evr_codec::kSymLoginSuccess:
    case nevr_evr_codec::kSymLoginFailure:
    case nevr_evr_codec::kSymLoginSettings:
    case nevr_evr_codec::kSymLoggedInUserProfileSuccess:
    case nevr_evr_codec::kSymLoggedInUserProfileFailure:
    case nevr_evr_codec::kSymDocumentSuccess:
    case nevr_evr_codec::kSymDocumentFailure:
    case nevr_evr_codec::kSymOtherUserProfileSuccess:
    case nevr_evr_codec::kSymOtherUserProfileFailure:
    case nevr_evr_codec::kSymUpdateProfileSuccess:
    case nevr_evr_codec::kSymUpdateProfileFailure:
    case nevr_evr_codec::kSymServerProfileUpdateSuccess:
    case nevr_evr_codec::kSymServerProfileUpdateFailure:
    case nevr_evr_codec::kSymChannelInfoResponse: return true;
    default: return false;
  }
}

/// Whether `reply` answers `request`, by symbol.
inline bool Answers(uint64_t reply, uint64_t request) {
  switch (reply) {
    case nevr_lobby_frame::kSymSessionSuccess:
    case nevr_lobby_frame::kSymSessionFailure: return IsLobbyRequest(request);
    case nevr_lobby_frame::kSymMatchmakerStatus: return request == nevr_evr_codec::kSymMatchmakerStatusRequest;
    case nevr_lobby_frame::kSymPlayerSessionsSuccess: return request == nevr_evr_codec::kSymPlayerSessionsRequest;
    case nevr_lobby_frame::kSymDirectoryJson: return request == nevr_evr_codec::kSymDirectoryRequest;
    // The service's reply to a cancel is the cancel's own symbol, headed for the client (legacy_codec.cpp, the case for
    // kSymPendingSessionCancel in the service-to-client direction).
    case nevr_evr_codec::kSymPendingSessionCancel: return request == nevr_evr_codec::kSymPendingSessionCancel;
    case nevr_evr_codec::kSymLoggedInUserProfileSuccess:
    case nevr_evr_codec::kSymLoggedInUserProfileFailure: return request == nevr_evr_codec::kSymLoggedInUserProfileRequest;
    case nevr_evr_codec::kSymDocumentSuccess:
    case nevr_evr_codec::kSymDocumentFailure: return request == nevr_evr_codec::kSymDocumentRequest;
    case nevr_evr_codec::kSymOtherUserProfileSuccess:
    case nevr_evr_codec::kSymOtherUserProfileFailure: return request == nevr_evr_codec::kSymOtherUserProfileRequest;
    case nevr_evr_codec::kSymUpdateProfileSuccess:
    case nevr_evr_codec::kSymUpdateProfileFailure: return request == nevr_evr_codec::kSymUpdateProfile;
    case nevr_evr_codec::kSymServerProfileUpdateSuccess:
    case nevr_evr_codec::kSymServerProfileUpdateFailure: return request == nevr_evr_codec::kSymServerProfileUpdateRequest;
    case nevr_evr_codec::kSymChannelInfoResponse: return request == nevr_evr_codec::kSymChannelInfoRequest;
    case nevr_evr_codec::kSymFriendListResponse: return request == nevr_evr_codec::kSymFriendListSubscribe;
    default: return false;
  }
}

/// Whether a game message is a request the table keeps pending until its reply. The config request is kept with its key.
inline bool IsCountedRequest(uint64_t symbol) {
  switch (symbol) {
    case nevr_evr_codec::kSymConfigRequest:
    case nevr_evr_codec::kSymFindSessionRequest:
    case nevr_evr_codec::kSymJoinSessionRequest:
    case nevr_evr_codec::kSymCreateSessionRequest:
    case nevr_evr_codec::kSymMatchmakerStatusRequest:
    case nevr_evr_codec::kSymPlayerSessionsRequest:
    case nevr_evr_codec::kSymDirectoryRequest:
    case nevr_evr_codec::kSymPendingSessionCancel:
    case nevr_evr_codec::kSymLoggedInUserProfileRequest:
    case nevr_evr_codec::kSymDocumentRequest:
    case nevr_evr_codec::kSymOtherUserProfileRequest:
    case nevr_evr_codec::kSymUpdateProfile:
    case nevr_evr_codec::kSymServerProfileUpdateRequest:
    case nevr_evr_codec::kSymChannelInfoRequest:
    case nevr_evr_codec::kSymFriendListSubscribe: return true;
    default: return false;
  }
}

/// A run of bytes of a server frame and the socket they go to (kNoSocket: nobody, drop them).
struct Segment {
  SocketId target = kNoSocket;
  std::size_t offset = 0;
  std::size_t length = 0;
};

/// A frame the bridge holds back until its remote opens, with the socket that sent it and the requests it counted when it was queued (Count's
/// return), so a frame whose send fails at the flush rolls its requests back as an immediate send does.
struct QueuedFrame {
  std::string frame;
  SocketId sender = kNoSocket;
  std::vector<uint64_t> seqs;
  QueuedFrame() = default;
  QueuedFrame(std::string f) : frame(std::move(f)) {}
  QueuedFrame(const char* f) : frame(f) {}
};

/// Sends each queued frame with `send` (true when it went); a frame that did not go has its requests rolled back through
/// `rollBack(sender, seqs)`. Returns how many frames did not go.
template <class SendFn, class RollBackFn>
std::size_t SendQueued(const std::vector<QueuedFrame>& batch, SendFn send, RollBackFn rollBack) {
  std::size_t failed = 0;
  for (const QueuedFrame& queued : batch) {
    if (send(queued.frame)) continue;
    ++failed;
    if (!queued.seqs.empty()) rollBack(queued.sender, queued.seqs);
  }
  return failed;
}

class RouteTable {
 public:
  /// Counts the requests in `frame`, which `id` sent, and returns their sequence numbers (for RollBack). `session` names the login
  /// session `id` shares (0: it shares none, as a config socket on its own remote); only a socket on the session Route is asked about
  /// can take a lobby or login-family reply.
  std::vector<uint64_t> Count(SocketId id, uint64_t session, const std::string& frame) {
    std::vector<uint64_t> added;
    Socket& socket = sockets_[id];
    socket.session = session;
    std::size_t offset = 0;
    nevr_evr_codec::Message message;
    while (nevr_evr_codec::ReadMessage(frame, offset, &message) == nevr_evr_codec::ReadStatus::Ok) {
      offset += nevr_evr_codec::kHeaderSize + static_cast<std::size_t>(message.length);
      if (!IsCountedRequest(message.symbol)) continue;
      Pending pending;
      pending.seq = ++seq_;
      pending.symbol = message.symbol;
      if (message.symbol == nevr_evr_codec::kSymConfigRequest) {
        const std::string_view payload(reinterpret_cast<const char*>(message.payload), static_cast<std::size_t>(message.length));
        pending.key = nevr_evr_codec::ParseConfigRequestKey(payload);
      }
      socket.pending.push_back(pending);
      added.push_back(pending.seq);
      if (socket.pending.size() > kMaxPendingPerSocket) socket.pending.pop_front();
      if (IsLobbyRequest(message.symbol)) {
        owner_ = id;
        ownerSession_ = session;
      }
    }
    return added;
  }

  /// Forgets the requests of `id` with these sequence numbers (their frame was never sent). Any other pending request stays.
  void RollBack(SocketId id, const std::vector<uint64_t>& seqs) {
    const auto it = sockets_.find(id);
    if (it == sockets_.end()) return;
    for (const uint64_t seq : seqs) {
      for (auto p = it->second.pending.begin(); p != it->second.pending.end(); ++p) {
        if (p->seq == seq) {
          it->second.pending.erase(p);
          break;
        }
      }
    }
  }

  /// The socket is gone: its requests are forgotten and it owns nothing.
  void Retire(SocketId id) {
    sockets_.erase(id);
    if (owner_ == id) owner_ = kNoSocket;
  }

  /// Splits a server frame by the socket each message belongs to, and uses up the request each answer matched. `session` is the login
  /// session the frame arrived on, `loginSocket` the socket that logged in (kNoSocket: none). The segments cover the whole frame, in order;
  /// adjacent messages for one socket are one segment, so an ordinary frame is one segment.
  std::vector<Segment> Route(const std::string& frame, uint64_t session, SocketId loginSocket) {
    std::vector<Segment> segments;
    std::size_t offset = 0;
    nevr_evr_codec::Message message;
    while (nevr_evr_codec::ReadMessage(frame, offset, &message) == nevr_evr_codec::ReadStatus::Ok) {
      const std::size_t length = nevr_evr_codec::kHeaderSize + static_cast<std::size_t>(message.length);
      const SocketId target = TargetOf(message, session, loginSocket);
      if (!segments.empty() && segments.back().target == target) {
        segments.back().length += length;
      } else {
        segments.push_back(Segment{target, offset, length});
      }
      offset += length;
    }
    if (segments.empty()) {
      segments.push_back(Segment{Unrequested(nevr_evr_codec::FirstSymbol(frame), session, loginSocket), 0, frame.size()});
    } else if (offset < frame.size()) {
      segments.back().length += frame.size() - offset;  // bytes that are not a message ride with the last one
    }
    return segments;
  }

  /// A frame that arrived on `id`'s own remote (a config socket's): its replies belong to `id`, so each message uses up the oldest request of
  /// `id` it answers (a config reply by its key) and nothing else is touched.
  void ReleaseOwn(SocketId id, const std::string& frame) {
    const auto it = sockets_.find(id);
    if (it == sockets_.end()) return;
    std::size_t offset = 0;
    nevr_evr_codec::Message message;
    while (nevr_evr_codec::ReadMessage(frame, offset, &message) == nevr_evr_codec::ReadStatus::Ok) {
      offset += nevr_evr_codec::kHeaderSize + static_cast<std::size_t>(message.length);
      std::optional<nevr_evr_codec::ConfigKey> key;
      if (message.symbol == nevr_evr_codec::kSymConfigSuccess || message.symbol == nevr_evr_codec::kSymConfigFailure) {
        const std::string_view payload(reinterpret_cast<const char*>(message.payload), static_cast<std::size_t>(message.length));
        key = nevr_evr_codec::ParseConfigReplyKey(message.symbol, payload);
        if (!key) continue;
      }
      for (auto p = it->second.pending.begin(); p != it->second.pending.end(); ++p) {
        const bool answered = key ? (p->symbol == nevr_evr_codec::kSymConfigRequest && p->key && *p->key == *key)
                                  : Answers(message.symbol, p->symbol);
        if (!answered) continue;
        it->second.pending.erase(p);
        break;
      }
    }
  }

  /// The socket of the latest find, join or create that is still counted (kNoSocket: none).
  SocketId CurrentLobbyOwner() const { return owner_; }

  /// How many requests `id` has pending.
  std::size_t PendingCount(SocketId id) const {
    const auto it = sockets_.find(id);
    return it == sockets_.end() ? 0 : it->second.pending.size();
  }

  void Reset() {
    sockets_.clear();
    seq_ = 0;
    owner_ = kNoSocket;
    ownerSession_ = 0;
  }

 private:
  struct Pending {
    uint64_t seq = 0;
    uint64_t symbol = 0;
    std::optional<nevr_evr_codec::ConfigKey> key;
  };
  struct Socket {
    uint64_t session = 0;
    std::deque<Pending> pending;  // oldest first
  };

  // The socket of the current find, join or create when it is on `session` (a socket on another remote is not asked about this frame).
  SocketId OwnerOn(uint64_t session) const { return session != 0 && ownerSession_ == session ? owner_ : kNoSocket; }

  // A frame nobody asked for goes to the socket of the current find, join or create. With none, a lobby push has no target (dropped) and any
  // other push (a friend notification) goes to the login socket, so it is never lost and never goes to the newest socket.
  SocketId Unrequested(uint64_t symbol, uint64_t session, SocketId loginSocket) const {
    const SocketId owner = OwnerOn(session);
    if (owner != kNoSocket) return owner;
    return IsLobbyReply(symbol) || symbol == nevr_evr_codec::kSymLobbyPingRequest ? kNoSocket : loginSocket;
  }

  // The oldest pending request, over the sockets on `session`, that `reply` answers; it is used up. kNoSocket when none.
  SocketId TakeAnswered(uint64_t reply, uint64_t session) {
    if (session == 0) return kNoSocket;
    Socket* best = nullptr;
    SocketId bestId = kNoSocket;
    std::size_t bestIdx = 0;
    for (auto& entry : sockets_) {
      if (entry.second.session != session) continue;
      for (std::size_t i = 0; i < entry.second.pending.size(); ++i) {  // in order: the first match is this socket's oldest
        if (!Answers(reply, entry.second.pending[i].symbol)) continue;
        if (best == nullptr || entry.second.pending[i].seq < best->pending[bestIdx].seq) {
          best = &entry.second;
          bestId = entry.first;
          bestIdx = i;
        }
        break;
      }
    }
    if (best == nullptr) return kNoSocket;
    best->pending.erase(best->pending.begin() + static_cast<std::ptrdiff_t>(bestIdx));
    return bestId;
  }

  // The socket whose oldest open config request has this (type, id); it is used up. kNoSocket when none.
  SocketId TakeConfig(const nevr_evr_codec::ConfigKey& key) {
    Socket* best = nullptr;
    SocketId bestId = kNoSocket;
    std::size_t bestIdx = 0;
    for (auto& entry : sockets_) {
      for (std::size_t i = 0; i < entry.second.pending.size(); ++i) {
        const Pending& pending = entry.second.pending[i];
        if (pending.symbol != nevr_evr_codec::kSymConfigRequest || !pending.key || !(*pending.key == key)) continue;
        if (best == nullptr || pending.seq < best->pending[bestIdx].seq) {
          best = &entry.second;
          bestId = entry.first;
          bestIdx = i;
        }
        break;
      }
    }
    if (best == nullptr) return kNoSocket;
    best->pending.erase(best->pending.begin() + static_cast<std::ptrdiff_t>(bestIdx));
    return bestId;
  }

  SocketId TargetOf(const nevr_evr_codec::Message& message, uint64_t session, SocketId loginSocket) {
    const uint64_t symbol = message.symbol;
    if (symbol == nevr_evr_codec::kSymConfigSuccess || symbol == nevr_evr_codec::kSymConfigFailure) {
      const std::string_view payload(reinterpret_cast<const char*>(message.payload), static_cast<std::size_t>(message.length));
      const std::optional<nevr_evr_codec::ConfigKey> key = nevr_evr_codec::ParseConfigReplyKey(symbol, payload);
      return key ? TakeConfig(*key) : kNoSocket;  // a config reply nobody has an open request for is dropped
    }
    if (IsLobbyReply(symbol) || IsLoginFamilyReply(symbol) || symbol == nevr_evr_codec::kSymFriendListResponse) {
      const SocketId asker = TakeAnswered(symbol, session);
      if (asker != kNoSocket) return asker;
      if (IsLobbyReply(symbol)) return OwnerOn(session);
      if (IsLoginFamilyReply(symbol)) return loginSocket;  // the login, its settings, and a login-family reply nobody asked for
      return Unrequested(symbol, session, loginSocket);    // a friend list push
    }
    return Unrequested(symbol, session, loginSocket);
  }

  std::map<SocketId, Socket> sockets_;
  uint64_t seq_ = 0;
  SocketId owner_ = kNoSocket;
  uint64_t ownerSession_ = 0;  // the login session `owner_` sent its request on
};

}  // namespace nevr_route_table
