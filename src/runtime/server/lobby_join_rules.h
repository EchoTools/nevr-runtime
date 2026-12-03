#pragma once
// The dedicated server's lobby join path: what the game's two host handlers decide, as pure C++ over plain values, apart
// from the hooks that read the game's memory into these values (so the decisions are unit-tested without the game).
//
//   DecideJoin       CNSLobby::JoinRequestCBHost (echovr.exe 0x14060A920), the handler of SNSLobbyJoinRequestv4.
//   ApplyStartSession CNSLobby::StartSessionCBHost (echovr.exe 0x140616AE0), the handler of SNSLobbyStartSessionv4.
//
// Source: echovr.exe sha256 b6d08277e5846900c81004b64b298df6acba834b69700a640b758bda94a52043, read in ReVault (project echovr)
// with revault_disassemble of both functions and of the callees named below, and revault_read_memory of the data they use.
// Every statement says which instructions it comes from. The addresses, sizes and offsets are in lobby_join_targets.h.
//
// STATUS: unproven. No tool compares an x86-64 body with the original; this is a reading, tested against the recorded
// behaviour named in lobby_join_rules_test.cpp. The names are ours. What is not modelled is listed at the end of this comment.
//
// The shape of the table the join checks against. StartSessionCBHost builds two parallel arrays of N entries, N = the
// start message's player-limit byte (0x140616B0B, again at 0x140616D25): the slots at lobby+0xC8 (count lobby+0xD0) and the
// entrant records at lobby+0x360 (count lobby+0x368). Before the first start both counts are zero, so JoinRequestCBHost's
// slot scan finds nothing, the granted count differs from the request's, and it sends reason 5 and disconnects
// (0x14060AD76-0x14060AE3A). That is the "Server is full" a client sees when its join is dispatched before the start.
//
// Not modelled (each is read, not reproduced): the slot chooser at lobby+0x58 (DecideJoin returns kUnmodeled when a test
// gives one); the bytes of RemoveEntrant (0x140610700) beyond the slot reset it ends with (0x140610ABF-0x140610B19), namely
// its service notification, its per-state messages, the record reset, the owner reassignment and the peer removal; the
// display names and attribute sets written into a bot's record (0x140616F25-0x140617042); the settings the start message
// carries (0x140616D98-0x140616E05); the bytes of EndSession (0x140607E00).

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <set>
#include <vector>

namespace nevr_lobby_join {

constexpr std::size_t kGuidBytes = 16;
using Guid = std::array<std::uint8_t, kGuidBytes>;

// The peer sentinels: the game's globals 0x142025F20 (local) and 0x142025F38 (no peer, a free slot) hold these values.
constexpr std::uint64_t kPeerLocal = 0xFFFFFFFFFFFFFFFCULL;
constexpr std::uint64_t kPeerNone = 0xFFFFFFFFFFFFFFFFULL;
constexpr std::uint64_t kNoOwnerSlot = 0xFFFFFFFFFFFFFFFFULL;  // StartSessionCBHost 0x140616C40 stores -1 at lobby+0x1F0
constexpr float kSlotTimeoutSeconds = 60.0F;                    // 60,000,000 (0x1416CA3B8) times 1e-6f (0x1416CCEEC)
constexpr std::uint16_t kTeamUnset = 0xFFFF;                    // the value the game reads for a record index past the table (0x14060AC7B)

// lobby+0x1C, hostingFlags: bit 0 set takes the local accept at 0x14060AFD8, clear hands the accept to the service at
// 0x14060AFBF (test at 0x14060AFA1-0x14060AFA5; the same bit skips the team pre-check at 0x14060ABB0-0x14060ABB4 and
// the service notification at 0x14060A99C-0x14060A9A3 and 0x14060ADA0-0x14060ADA7). Bit 3 arms the lock test (0x14060AB5E).
constexpr std::uint32_t kHostingLocalAccept = 0x1;
constexpr std::uint32_t kHostingLockGate = 0x8;

// The join state of a slot, the values the game's accept handler names (docs/reference/lobby_join.md).
enum class JoinState : std::uint64_t {
  kNotJoined = 0,
  kJoinPending = 1,   // JoinRequestCBHost writes this at 0x14060AE97
  kAddPending = 2,    // StartSessionCBHost writes this for a bot at 0x140616ED2
  kStatePending = 3,
  kAccepted = 4,
};

// The reason byte of SNSLobbyJoinRejectedInternal. 1, 2, 4 and 5 are JoinRequestCBHost's (0x14060AA63, 0x14060A9E3,
// 0x14060ADF1-0x14060ADF9); 3 is the reason JoinRequestCBHost passes to RemoveEntrant for a duplicate (0x14060AADA), which
// RemoveEntrant sends to the removed slot's peer when that slot is in state 1 (0x140610A1B-0x140610A8A). The names of 4 and 5
// are inferred from the log line and the lock test; the values are read.
enum RejectReason : std::uint8_t {
  kRejectNoEntrants = 1,
  kRejectNonCandidate = 2,
  kRejectRemovedAsDuplicate = 3,
  kRejectLocked = 4,
  kRejectFull = 5,
};
constexpr std::uint8_t kFullReasonBase = 4;  // reason = (R15D == 0) + 4 (0x14060ADF1-0x14060ADF9)

// The platform symbol the game derives from the first qword of a player id (0x14014FA00): bit 4 selects one symbol; otherwise
// the low nibble indexes a 7-entry table (0x14014FADC) in which nibbles 1, 2, 3, 4, 6 and 7 have a symbol each and 5 (and
// 0, 8..15) give -1. The symbols are modelled by their ordinal; two invalid platforms compare equal, as -1 does.
constexpr std::uint64_t kPlatformNibbleMask = 0xF;
constexpr std::uint64_t kPlatformSpecialBit = 0x10;
constexpr std::uint64_t kPlatformSpecialSymbol = 0x100;
constexpr std::uint64_t kPlatformInvalidSymbol = 0xFFFFFFFFFFFFFFFFULL;
constexpr std::array<std::uint64_t, 6> kPlatformNibbles = {1, 2, 3, 4, 6, 7};
// A start-message entry whose platform nibble is 6 is a bot and takes a slot (0x140616E90-0x140616E98).
constexpr std::uint64_t kBotPlatformNibble = 6;

struct PlayerId {
  std::uint64_t platform = 0;  // first qword of the 16-byte id
  std::uint64_t account = 0;   // second qword
};

inline std::uint64_t PlatformSymbol(std::uint64_t platform) {
  if ((platform & kPlatformSpecialBit) != 0) return kPlatformSpecialSymbol;
  const std::uint64_t nibble = platform & kPlatformNibbleMask;
  return std::find(kPlatformNibbles.begin(), kPlatformNibbles.end(), nibble) != kPlatformNibbles.end() ? nibble : kPlatformInvalidSymbol;
}

// ComparePlayerEntries (0x14015D780) returns 0 for the same player: equal platform symbols (0x14015D7BE-0x14015D7E4) and
// equal account qwords (0x14015D7E6-0x14015D7FB).
inline bool SamePlayer(const PlayerId& a, const PlayerId& b) {
  return PlatformSymbol(a.platform) == PlatformSymbol(b.platform) && a.account == b.account;
}

// One entry of a join request (0x28 bytes): the player id at +0x00, the player session at +0x10, the team word at +0x24.
struct JoinEntrant {
  PlayerId id;
  Guid playerSession{};
  std::uint16_t team = kTeamUnset;
};

// The callback argument of JoinRequestCBHost: the sending peer, then the entries.
struct JoinRequest {
  std::uint64_t peer = 0;
  std::vector<JoinEntrant> entrants;
};

// A player session slot (0x28 bytes at lobby+0xC8).
struct Slot {
  std::uint64_t peer = kPeerNone;
  Guid playerSession{};
  JoinState state = JoinState::kNotJoined;
  float timeoutSeconds = kSlotTimeoutSeconds;
};

// The fields of an entrant record (0xD8 bytes at lobby+0x360) the two handlers touch.
struct Record {
  PlayerId id;
  std::uint16_t flags = 0;  // record+0x88
  std::uint16_t team = kTeamUnset;
};

// The lobby as the two handlers see it. `pendingConnections` is the set at lobby+0x60 (peers that connected and have not
// sent their join request); `numTeams` and `playersPerTeam` are the settings read by key at 0x14060ABBA-0x14060ABE9
// ("numteams", "players_per_team"), 0 for an absent key (0x1406162EC).
struct Lobby {
  std::uint32_t hostingFlags = 0;
  std::uint32_t entrantsLocked = 0;
  bool hasServerService = false;  // lobby+0x38 != 0
  bool hasSlotChooser = false;    // lobby+0x58 != 0
  std::uint64_t ownerSlot = kNoOwnerSlot;
  std::uint32_t ownerChanged = 0;
  std::uint8_t startSessionFlag = 0;
  Guid sessionId{};
  Guid groupId{};
  Guid unsetGuid{};  // the 16 bytes at 0x142100B20 a reset slot takes; set by the caller, read from the game at run time
  std::vector<Slot> slots;
  std::vector<Record> records;
  std::set<std::uint64_t> pendingConnections;
  std::uint64_t numTeams = 0;
  std::uint64_t playersPerTeam = 0;
};

enum class EventKind : std::uint8_t {
  kLogNonCandidate,         // "[NSLOBBY] received join request from non-candidate %s, rejecting" (0x141C3B690)
  kLogNoEntrants,           // "[NSLOBBY] join request from %s with no entrants, rejecting" (0x141C3B6D8)
  kLogDuplicate,            // "[NSLOBBY] removing duplicate entrant in slot %llu due to new join request from %s" (0x141C3B720)
  kLogRejected,             // "[NSLOBBY] game rejected join request from %s" (0x141C3B778)
  kLogAccepting,            // "[NSLOBBY] attempting to accept %llu player sessions for join request from %s" (0x141C3B7B0)
  kLogStartSession,         // "[NSLOBBY] start session %s" (0x141C3B620)
  kRefuseToService,         // lobby+0x38's virtual +0x58 on an entrant's player session (0x14060A9D2, 0x14060ADD6)
  kRemoveEntrant,           // RemoveEntrant(slot, reason) (0x140610700)
  kSendJoinRejected,        // SendJoinRejectedInternal (0x140600330): the payload is [lobby session id][reason][3 zero bytes]
  kDisconnect,              // CBroadcaster::Disconnect (0x140F7BE50) on the peer
  kAcceptViaService,        // lobby+0x38's virtual +0x50 with the player sessions (0x14060AFBF)
  kAcceptLocal,             // CommitPlaceholder (0x140614350), the local accept (0x14060AFD8; StartSessionCBHost 0x1406170A3)
  kEndSession,              // CNSLobby::EndSession (0x140607E00)
  kSessionStarting,         // the local event SNSLobbySessionStarting through CBroadcaster::ReceiveLocalEvent (0x1406171A2)
};

struct Event {
  EventKind kind = EventKind::kLogRejected;
  std::uint64_t peer = 0;
  std::uint64_t slot = 0;
  std::uint8_t reason = 0;
  std::vector<Guid> sessions;
};

enum class Verdict : std::uint8_t {
  kAccepted,   // every entry got a slot
  kRejected,   // a reject was sent and the peer disconnected
  kDropped,    // the team pre-check returned with no reply (0x14060ACC2 JNC 0x14060ACD2)
  kUnmodeled,  // the slot chooser decides (0x14060AB99); not reproduced
};

struct Outcome {
  Verdict verdict = Verdict::kRejected;
  std::uint8_t reason = 0;
  std::vector<std::size_t> grantedSlots;  // the slot index each entry received, in entry order
  std::vector<Event> events;              // in the order the game acts
};

// The slot reset RemoveEntrant ends with: peer = none, the unset GUID, state 0, timeout 60.0f (0x140610ABF-0x140610B19).
inline void ResetSlot(const Lobby& lobby, Slot& slot) {
  slot.peer = kPeerNone;
  slot.playerSession = lobby.unsetGuid;
  slot.state = JoinState::kNotJoined;
  slot.timeoutSeconds = kSlotTimeoutSeconds;
}

namespace detail {

inline Event Plain(EventKind kind) {
  Event event;
  event.kind = kind;
  return event;
}

// The reject exit all three branches share: SendJoinRejectedInternal, then Disconnect on the same peer (0x14060AA24-0x14060AA30,
// 0x14060AE2E-0x14060AE3A).
inline void SendRejectAndDisconnect(Outcome& out, std::uint64_t peer, std::uint8_t reason) {
  Event send = Plain(EventKind::kSendJoinRejected);
  send.peer = peer;
  send.reason = reason;
  out.events.push_back(send);
  Event disconnect = Plain(EventKind::kDisconnect);
  disconnect.peer = peer;
  out.events.push_back(disconnect);
  out.verdict = Verdict::kRejected;
  out.reason = reason;
}

// Each entry's player session is refused to the service when the accept would go to the service (hostingFlags bit 0 clear),
// the service exists and the request has entries (0x14060A99C-0x14060A9E1, 0x14060ADA0-0x14060ADE4).
inline void RefuseToService(const Lobby& lobby, const JoinRequest& request, Outcome& out) {
  if ((lobby.hostingFlags & kHostingLocalAccept) != 0 || !lobby.hasServerService) return;
  for (const JoinEntrant& entrant : request.entrants) {
    Event refuse = Plain(EventKind::kRefuseToService);
    refuse.sessions.push_back(entrant.playerSession);
    out.events.push_back(refuse);
  }
}

}  // namespace detail

// JoinRequestCBHost (0x14060A920-0x14060B014). Applies to `lobby` what the game applies and returns what the game does, in order.
inline Outcome DecideJoin(Lobby& lobby, const JoinRequest& request) {
  Outcome out;

  // 1. The sender gate (0x14060A940-0x14060A97C). A request from the local peer skips it; any other sender must be a pending
  //    connection, and the lookup erases that record (PendingConnectionLookup, 0x140606F30-0x140607042). A sender that is
  //    not one is refused with reason 2.
  if (request.peer != kPeerLocal) {
    const bool wasCandidate = lobby.pendingConnections.erase(request.peer) != 0;
    if (!wasCandidate) {
      out.events.push_back(detail::Plain(EventKind::kLogNonCandidate));
      detail::RefuseToService(lobby, request, out);
      detail::SendRejectAndDisconnect(out, request.peer, kRejectNonCandidate);
      return out;
    }
  }

  // 2. A request with no entries is refused with reason 1, with no service notification (0x14060AA3A-0x14060AA67).
  if (request.entrants.empty()) {
    out.events.push_back(detail::Plain(EventKind::kLogNoEntrants));
    detail::SendRejectAndDisconnect(out, request.peer, kRejectNoEntrants);
    return out;
  }

  // 3. Duplicates (0x14060AA6C-0x14060AB15). Every entry is compared with the record of every slot index, whatever the
  //    slot's state; a match removes that slot with reason 3 (RemoveEntrant), which resets it to free. The game bounds the
  //    loop by the slot count (0x14060AAF6) and reads the record unchecked (ReVault comment at 0x14060AAA3); the model also stops
  //    at the record count, which only a table pair the start never builds would reach. RemoveEntrant also clears the record
  //    through ClearEntrantDetail (0x140610B39 -> 0x140612F20: id reset, team word 0xFFFF at 0x140613092); the model leaves the
  //    record's old id and team, so a later team pre-check of the same call still counts that team and a second entry matching the
  //    same record removes again, where the game does neither.
  for (const JoinEntrant& entrant : request.entrants) {
    for (std::size_t index = 0; index < lobby.slots.size() && index < lobby.records.size(); ++index) {
      if (!SamePlayer(lobby.records.at(index).id, entrant.id)) continue;
      Event log = detail::Plain(EventKind::kLogDuplicate);
      log.slot = index;
      out.events.push_back(log);
      Event remove = detail::Plain(EventKind::kRemoveEntrant);
      remove.slot = index;
      remove.reason = kRejectRemovedAsDuplicate;
      out.events.push_back(remove);
      ResetSlot(lobby, lobby.slots.at(index));
    }
  }

  // 4. The slots (0x14060AB57-0x14060AD72). R15D is 1 only when the lock gate holds (0x14060AB5E-0x14060AB6B): the accepted
  //    count is then 0 and the reject below carries reason 4. On every other path R15D is 0 (0x14060AB7A, 0x14060AB7D).
  std::uint32_t r15d = 0;
  std::vector<std::size_t> granted;
  const bool locked = (lobby.hostingFlags & kHostingLockGate) != 0 && lobby.entrantsLocked != 0;
  if (locked) {
    r15d = 1;
  } else if (lobby.hasSlotChooser) {
    out.verdict = Verdict::kUnmodeled;
    return out;
  } else {
    // 4a. The team pre-check (0x14060ABB0-0x14060ACF4), only when hostingFlags bit 0 is clear and numteams is not 0. The
    //     records are counted by their team word, whatever their slot's state; an entry whose team already holds
    //     players_per_team ends the call with no reply (0x14060ACBF-0x14060ACD2, 0x14060AFE6-0x14060B014).
    if ((lobby.hostingFlags & kHostingLocalAccept) == 0 && lobby.numTeams != 0) {
      std::vector<std::uint64_t> held(static_cast<std::size_t>(lobby.numTeams), 0);
      for (const Record& record : lobby.records) {
        if (record.team < lobby.numTeams) ++held.at(record.team);
      }
      for (const JoinEntrant& entrant : request.entrants) {
        if (entrant.team >= lobby.numTeams) continue;
        if (held.at(entrant.team) >= lobby.playersPerTeam) {
          out.verdict = Verdict::kDropped;
          return out;
        }
        ++held.at(entrant.team);
      }
    }
    // 4b. The lowest free slots (0x14060AD16-0x14060AD70): index i is taken when it is inside the slot table and its peer
    //     is none, until every entry has one.
    for (std::size_t index = 0; index < lobby.records.size() && granted.size() < request.entrants.size(); ++index) {
      if (index < lobby.slots.size() && lobby.slots.at(index).peer == kPeerNone) granted.push_back(index);
    }
  }

  // 5. Fewer slots than entries: the reject exit with reason (R15D == 0) + 4 (0x14060AD76-0x14060AE3F). Nothing is written.
  if (granted.size() != request.entrants.size()) {
    out.events.push_back(detail::Plain(EventKind::kLogRejected));
    detail::RefuseToService(lobby, request, out);
    detail::SendRejectAndDisconnect(out, request.peer, static_cast<std::uint8_t>(kFullReasonBase + (r15d == 0 ? 1 : 0)));
    return out;
  }

  // 6. The grant (0x14060AE44-0x14060AEE5): each slot takes the peer, the entry's player session and state 1; its record
  //    takes the entry's player id and team word.
  for (std::size_t entry = 0; entry < granted.size(); ++entry) {
    const std::size_t index = granted[entry];
    const JoinEntrant& entrant = request.entrants[entry];
    lobby.slots.at(index).peer = request.peer;
    lobby.slots.at(index).playerSession = entrant.playerSession;
    lobby.slots.at(index).state = JoinState::kJoinPending;
    lobby.records.at(index).id = entrant.id;
    lobby.records.at(index).team = entrant.team;
  }
  out.grantedSlots = granted;
  out.verdict = Verdict::kAccepted;

  // 7. The accept (0x14060AF03-0x14060AFDD): the player sessions go to the service when hostingFlags bit 0 is clear and there
  //    is one, and to the local accept when it is set.
  out.events.push_back(detail::Plain(EventKind::kLogAccepting));
  Event accept;
  accept.sessions.reserve(request.entrants.size());
  for (const JoinEntrant& entrant : request.entrants) accept.sessions.push_back(entrant.playerSession);
  if ((lobby.hostingFlags & kHostingLocalAccept) != 0) {
    accept.kind = EventKind::kAcceptLocal;
    out.events.push_back(accept);
  } else if (lobby.hasServerService) {
    accept.kind = EventKind::kAcceptViaService;
    out.events.push_back(accept);
  }
  return out;
}

// One entry of a start message (0x28 bytes): the player session at +0x00, the player id at +0x10 (the platform nibble of its
// first byte marks a bot), the team word at +0x24.
struct StartEntrant {
  Guid playerSession{};
  PlayerId id;
  std::uint16_t team = kTeamUnset;
};

struct StartSession {
  std::uint8_t playerLimit = 0;  // msg+0x28
  std::uint8_t flag = 0;         // msg+0x29
  Guid sessionId{};              // msg+0x08
  Guid groupId{};                // msg+0x18
  bool settingsDecoded = true;   // the settings JSON at msg+0x30 decodes (0x140616DA6-0x140616DC1)
  std::vector<StartEntrant> entrants;
};

struct StartOutcome {
  bool endedSession = false;       // the settings did not decode: EndSession was called and the call returned
  std::size_t bots = 0;            // entries with platform nibble 6, whether or not they fitted
  bool botsOverrunTables = false;  // more bots than the player limit: the game writes past both tables (0x140616E9E-0x140617064, no bound)
  std::vector<Event> events;
};

// StartSessionCBHost (0x140616AE0-0x1406171E1). Replaces the lobby's slot and record tables with `playerLimit` fresh entries and
// resets the session fields. The old tables are dropped with no RemoveEntrant (0x140616B18-0x140616B31, 0x140616D40).
inline StartOutcome ApplyStartSession(Lobby& lobby, const StartSession& message) {
  StartOutcome out;
  const std::size_t limit = message.playerLimit;

  Slot freeSlot;
  freeSlot.playerSession = lobby.unsetGuid;
  lobby.slots.assign(limit, freeSlot);  // 0x140616B35-0x140616C0B: peer none, unset GUID, state 0, flags 0, timeout 60.0f

  lobby.sessionId = message.sessionId;  // 0x140616C1F-0x140616C32
  lobby.groupId = message.groupId;
  lobby.entrantsLocked = 0;  // 0x140616C39: a new session unlocks
  lobby.ownerSlot = kNoOwnerSlot;
  lobby.ownerChanged = 0;
  lobby.startSessionFlag = message.flag;  // 0x140616C52-0x140616C58

  // The game builds each fresh record through 0x140600530 with its id from 0x140602C50 (a symbol ordinal word, +0x10 = -1); the
  // model's Record{} has a zero id, which is a convention here and not the game's value. Its team word is the game's 0xFFFF.
  lobby.records.assign(limit, Record{});  // 0x140616D25-0x140616D87

  if (!message.settingsDecoded) {  // 0x140616DBF-0x140616DCB: EndSession, then the call returns
    out.endedSession = true;
    out.events.push_back(detail::Plain(EventKind::kEndSession));
    return out;
  }

  // The bot rows (0x140616E90-0x14061707A): an entry whose platform nibble is 6 takes the next slot and record, with no bound
  // against the player limit. Slot: the local peer, the entry's player session, state 2. Record: the entry's player id and
  // team word, flag bit 0 set and bit 2 clear.
  constexpr std::uint16_t kRecordBotSet = 0x1;
  constexpr std::uint16_t kRecordBotClear = 0xFFFB;
  std::vector<Guid> botSessions;
  for (const StartEntrant& entrant : message.entrants) {
    if ((entrant.id.platform & kPlatformNibbleMask) != kBotPlatformNibble) continue;
    const std::size_t index = out.bots;
    ++out.bots;
    botSessions.push_back(entrant.playerSession);
    if (index >= limit) {
      out.botsOverrunTables = true;
      continue;
    }
    lobby.slots.at(index).peer = kPeerLocal;
    lobby.slots.at(index).playerSession = entrant.playerSession;
    lobby.slots.at(index).state = JoinState::kAddPending;
    lobby.records.at(index).id = entrant.id;
    lobby.records.at(index).flags = static_cast<std::uint16_t>((lobby.records.at(index).flags | kRecordBotSet) & kRecordBotClear);
    lobby.records.at(index).team = entrant.team;
  }

  // 0x1406170A3: CommitPlaceholder with the bots' player sessions while hostingFlags bit 0 is held set; the flag is put back.
  Event accept = detail::Plain(EventKind::kAcceptLocal);
  accept.sessions = botSessions;
  out.events.push_back(accept);
  out.events.push_back(detail::Plain(EventKind::kLogStartSession));  // 0x1406170F8
  out.events.push_back(detail::Plain(EventKind::kSessionStarting));  // 0x1406171A2
  return out;
}

}  // namespace nevr_lobby_join
