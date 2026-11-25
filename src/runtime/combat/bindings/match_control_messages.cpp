// The PC binding of the match-control messages (docs/adr/0050-combat-message-schema.md sections 4, 7 and 10; the core is
// src/combat/match_control/match_control_messages.h, its records docs/quest/combat/match_control_messages.md).
//
// The core decides and sends; this file is the PC half of its three seams: where a rules message lands (the RULES mailbox, through the
// runtime's own writers in runtime/combat/match_control_rules.h and rules_state.h), what only the server reads (its match's peers, the
// match type, the payload's facts, the session count) and the one registration of both types on the combat edge.
//
// Inert: nothing in the tree calls Register until the cutover seam that removes VeilNet's PAUSE path does (brief 19 step B2), so no
// listener is registered and no message is sent by this file today.
//
// Each cell this file writes, with its writers (docs/adr/0039: one owner per game behaviour). Today VeilNet is each cell's writer and
// this file writes none, since nothing calls it; B2 makes this file the writer in the same change that removes VeilNet's:
//   +0x11 LOADOUTS, +0x2C SERIES-10 ONLY, +0x2D POINT RATE, +0x2E PAUSE, +0x30 payload map, +0x31 PAYLOAD SPEED, +0x32 checkpoint,
//   +0x33 driving, +0x34 PAUSE queued: written by ApplyShown (match_control_rules.h Apply), as VeilNet's 'G' branch writes them.
//   +0x08 T: written on a client by ApplyRoundTotal (VeilNet's 'R' branch). On a server the time page hooks write it.
//   a new session's defaults (the scores, T, the capture time and the shown bytes): written by NewSession (rules_state.h ApplyDefaults),
//   as VeilNet's ResetRules writes them.
// The cells this file does NOT write, with their writers: +0x2F match live (the spawn-orb script hook, combat/orb_pause.cpp, SetMatchLive)
// and +0x35 PAUSE allowed (VeilNet's ApplyPause writes it one second after +0x2F is set; it is a game-thread effect of PAUSE and not
// a field of a rules message, so it belongs with the PAUSE effects, brief 19 A4). The podium's ask bytes +0x12 and +0x13 are the
// podium's (combat/podium_pages.cpp writes them); this file only reads them.
//
// This file includes no Windows header: the mailbox is plain memory the caller resolved (the game's base and rules::kMailboxRva).
#include <cmath>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "combat/combat_host_windows.h"
#include "combat/match_control/match_control_messages.h"
#include "runtime/combat/match_control_rules.h"
#include "runtime/combat/rules_state.h"

namespace binding_match_control_messages {

namespace mc = nevr_combat::match_control;
namespace rules = nevr_combat::rules;

/// The payload's facts, which only VeilNet's payload state holds today (brief 19 hands them over when the payload is ported).
struct PayloadFacts {
  bool map = false;                  // the match is on a payload map
  bool waitsForCheckpoint = false;   // a pause on it waits for the next checkpoint (payload_speed::PauseWaitsForCheckpoint)
  bool drivingToCheckpoint = false;  // the server is driving the payload to a checkpoint
};

/// What the caller supplies for a server: the things this file cannot reach from here. Each is a plain function pointer so the
/// struct is trivially copyable; a null one reads as "nothing" (no peers, no session, no payload facts).
struct Sources {
  /// The broadcaster peers of the server's match (the host's MatchView::peers); valid until the next call.
  /// KNOWN-WRONG #2841: the host has no accessor for them (peer_message.cpp keeps ReadMatch in an anonymous namespace), so the cutover
  /// supplies this function from the game server's own source until that issue adds one.
  std::span<const std::uint64_t> (*peers)() = nullptr;
  /// The session's game type (nevr_arena_round_time::SessionGameType), or nothing before a session.
  std::optional<std::string> (*gameType)() = nullptr;
  /// The session store's count (nevr_arena_round_time::SessionGeneration).
  std::uint64_t (*generation)() = nullptr;
  PayloadFacts (*payload)() = nullptr;
};

struct Setup {
  bool server = false;
  bool matchControlOn = false;  // combat.match_control
  /// The RULES mailbox: the game's base plus rules::kMailboxRva. Null drops every write and reads as zero (RulesState's rule).
  volatile std::uint8_t* mailbox = nullptr;
  Sources sources;
};

/// The ADR's rate for each type this file listens for, as the host's registration takes it (runtime/compat/peer_dispatch_rules.h
/// TypedRate): the test ties these to kCombatTypeRate.
/// KNOWN-WRONG #2840: the edge's Listen has no rate parameter and HostBroadcastListen (runtime/ext/plugin_broadcast.cpp) registers a
/// listen with the shared per-peer bound, so these rates reach no dispatch table and both types are counted by the shared bound until
/// that issue lands. The marker goes with the fix.
inline constexpr mc::ListenRate kRulesAskListenRate = mc::kRulesAskRate;
inline constexpr mc::ListenRate kRulesListenRate = mc::kRulesRate;

/// Where a rules message lands: the RULES mailbox, through the runtime's own writers.
class MailboxSink final : public mc::RulesSink {
 public:
  explicit MailboxSink(volatile std::uint8_t* mailbox) : mailbox_(mailbox) {}

  // Cat claims +0x2E reads 0 running, 1 paused, 2 resuming in the script hooks that read it (clock_pause.h: "Not confirmed here"):
  // unconfirmed. This writes the byte as VeilNet's 'G' branch does and confirms nothing about what the readers do with it.
  // B2 and A4 carry what the 'G' branch does after the write that this does not (veilnet.cpp PageTexts), and a server with no
  // Sources.payload writes 0 into +0x30..+0x33 over the payload code's values.
  void ApplyShown(const mc::RulesMessage& message) override {
    if (mailbox_ == nullptr) return;
    nevr_combat::match_control::Apply(mailbox_, mc::PackRulesWord(message));
  }

  void ApplyRoundTotal(float seconds) override {
    if (mailbox_ == nullptr) return;
    std::uint32_t bits = 0;
    static_assert(sizeof bits == sizeof seconds, "T is the float's bits in one 4-byte store");
    std::memcpy(&bits, &seconds, sizeof bits);
    nevr_combat::match_control::ApplyRoundTotal(mailbox_, bits);
  }

  void NewSession() override {
    if (mailbox_ == nullptr) return;
    rules::ApplyDefaults(mailbox_);
  }

 private:
  volatile std::uint8_t* mailbox_;
};

/// What only the server reads, from the caller's sources and the mailbox.
class PcInputs final : public mc::ServerInputs {
 public:
  PcInputs(const Sources& sources, volatile std::uint8_t* mailbox) : sources_(sources), mailbox_(mailbox) {}

  std::span<const std::uint64_t> Peers() override {
    return sources_.peers != nullptr ? sources_.peers() : std::span<const std::uint64_t>();
  }

  mc::AskContext Context() override {
    mc::AskContext context;
    const std::optional<std::string> gameType = sources_.gameType != nullptr ? sources_.gameType() : std::nullopt;
    context.privacy = mc::ClassifyGameType(gameType ? std::optional<std::string_view>(*gameType) : std::nullopt);
    if (sources_.payload != nullptr) {
      const PayloadFacts facts = sources_.payload();
      context.payloadMap = facts.map;
      context.pauseWaitsForCheckpoint = facts.waitsForCheckpoint;
      context.drivingToCheckpoint = facts.drivingToCheckpoint;
    }
    // T is the server's own, in the mailbox. A value the rules message cannot carry (not finite, negative, or past the bound) reads
    // as 0, "unset, the map's own" (ADR section 5), so a bad cell cannot refuse every ask.
    const float total = rules::RulesState(mailbox_).RoundTotal();
    const bool valid = std::isfinite(total) && total >= 0.0f && total <= nevr_combat::match_control::kMaxRoundSeconds;
    context.roundTotalS = valid ? total : 0.0f;
    return context;
  }

  std::uint64_t SessionGeneration() override { return sources_.generation != nullptr ? sources_.generation() : 0; }

 private:
  Sources sources_;
  volatile std::uint8_t* mailbox_;
};

/// The core and its seams, on edge `H`. One per process per edge type.
template <nevr_combat::CombatHost H>
class Installed {
 public:
  Installed(H& host, const Setup& setup)
      : mailbox_(setup.mailbox),
        sink_(setup.mailbox),
        inputs_(setup.sources, setup.mailbox),
        core_(host, setup.server ? mc::Role::kServer : mc::Role::kClient, setup.matchControlOn, setup.server ? &inputs_ : nullptr,
              &sink_, setup.mailbox != nullptr ? setup.mailbox[rules::kClassicRequests] : std::uint8_t{0}),
        server_(setup.server) {}

  nevr_combat::HostStatus Register() noexcept { return core_.Register(); }

  /// Once per frame on the game thread: a server ticks its state, a client reads the podium's two ask bytes.
  void OnFrame() noexcept {
    if (server_) {
      core_.Tick();
    } else if (mailbox_ != nullptr) {
      core_.PollPodium(mailbox_[rules::kClassicRequests], mailbox_[rules::kClassicWant]);
    }
  }

  void Greet(std::uint64_t peer) noexcept { core_.Greet(peer); }

  mc::MatchControl<H>& Core() { return core_; }
  MailboxSink& Sink() { return sink_; }

 private:
  volatile std::uint8_t* mailbox_;
  MailboxSink sink_;
  PcInputs inputs_;
  mc::MatchControl<H> core_;
  bool server_;
};

/// The process's one installation on edge `H`, empty until Register.
template <nevr_combat::CombatHost H>
std::optional<Installed<H>>& Slot() {
  static std::optional<Installed<H>> installed;
  return installed;
}

/// Registers both types on `host` and keeps the core for OnFrame and Greet. A second call changes nothing and answers kDuplicateType.
template <nevr_combat::CombatHost H>
nevr_combat::HostStatus RegisterOn(H& host, const Setup& setup) {
  std::optional<Installed<H>>& installed = Slot<H>();
  if (installed) return nevr_combat::HostStatus::kDuplicateType;
  installed.emplace(host, setup);
  return installed->Register();
}

template <nevr_combat::CombatHost H>
void OnFrameOn() {
  if (Slot<H>()) Slot<H>()->OnFrame();
}

template <nevr_combat::CombatHost H>
void GreetOn(std::uint64_t peer) {
  if (Slot<H>()) Slot<H>()->Greet(peer);
}

/// Tests only: forgets the installation, so one binary can run each case from a clean state. Nothing in the runtime calls it.
template <nevr_combat::CombatHost H>
void ForgetForTest() {
  Slot<H>().reset();
}

// The PC edge's entry points, which the cutover seam calls (inert until then).
nevr_combat::HostStatus Register(nevr_combat::WindowsHost& host, const Setup& setup) { return RegisterOn(host, setup); }
void OnFrame() { OnFrameOn<nevr_combat::WindowsHost>(); }
void Greet(std::uint64_t peer) { GreetOn<nevr_combat::WindowsHost>(peer); }

}  // namespace binding_match_control_messages
