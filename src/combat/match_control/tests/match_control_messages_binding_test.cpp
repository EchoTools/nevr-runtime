// NEVR-NATIVE-UNIT-EXCLUDED: includes the PC binding (match_control_messages.cpp) that calls the Windows edge (combat_host_windows.h, nevr_combat) and <winsock2.h> and <windows.h>, so the host compile stops at winsock2.h: No such file or directory
// Tests for the PC binding of the match-control messages (src/runtime/combat/bindings/match_control_messages.cpp): the mailbox bytes a
// rules message lands in (and the ones it leaves alone), what the server reads, the one registration on the fake edge and on the PC
// edge, and the rate each type registers with. The binding is included whole and, like its siblings, must not bring in windows.h.
#include "runtime/combat/bindings/match_control_messages.cpp"

#ifdef _WINDOWS_
#error "the binding of the match-control messages must not include windows.h (ADR 0050 section 10)"
#endif

#include <winsock2.h>
#include <windows.h>

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <csetjmp>
#include <cstdarg>
#include <cstdint>
#include <cstring>
#include <limits>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "combat/combat_host_windows.h"
#include "combat/combat_messages.h"
#include "combat/tests/combat_host_fake.h"
#include "core/logging.h"
#include "nevr/broadcast.h"
#include "nevr/plugin_interface.h"
#include "runtime/compat/peer_dispatch_rules.h"

namespace nc = nevr_combat;
namespace b = nevr_combat::binding_match_control_messages;
namespace mc = nevr_combat::match_control;
namespace rules = nevr_combat::rules;

// The runtime's tests define Log() the same way; the edge's lines land nowhere here (the core's records are read in its own test).
VOID Log(EchoVR::LogLevel, const CHAR*, ...) {}

namespace {

constexpr std::uint8_t kSentinel = 0xA5;
constexpr std::uint8_t kFlagOn = 1;
constexpr std::size_t kMailboxBytes = rules::kMailboxSize;
constexpr std::uint64_t kPeerA = 21;
constexpr std::uint64_t kPeerB = 22;
constexpr std::uint64_t kAuthority = 9;
constexpr std::uint64_t kSession = 5;
constexpr float kRoundSeconds = 90.0f;
constexpr std::uint32_t kRoundBits = 0x42B40000;  // 90.0f
constexpr std::uint8_t kRateFive = 5;
constexpr std::uint8_t kSpeedSeven = 7;
constexpr std::uint8_t kRequestsStart = 5;
constexpr std::uint8_t kRequestsNext = 6;
constexpr std::uint8_t kAskPauseOn = 0x21;
constexpr float kTooLongRound = 2.0e6f;

// ADR 0050 section 7 as literals.
constexpr std::uint32_t kAdrTypePerWindow = 10;
constexpr std::uint64_t kAdrWindowMs = 10000;

// A mailbox of sentinel bytes: a byte the binding should not write still reads the sentinel.
struct Mailbox {
  alignas(4) std::array<std::uint8_t, kMailboxBytes> bytes;
  Mailbox() { bytes.fill(kSentinel); }
  volatile std::uint8_t* Data() { return bytes.data(); }
  float Float(std::size_t at) const {
    float value = 0.0f;
    std::memcpy(&value, bytes.data() + at, sizeof value);
    return value;
  }
  void SetFloat(std::size_t at, float value) { std::memcpy(bytes.data() + at, &value, sizeof value); }
};

// The nine bytes a rules message lands in (rules_word_rules.h Apply).
const std::array<std::size_t, 9> kShownBytes{rules::kClassicShown, rules::kChassisShown, rules::kPointRate,    rules::kPausedShown, rules::kPayloadMap,
                                             rules::kPspeedShown,  rules::kCheckpointShown, rules::kSkipShown, rules::kPauseQueuedShown};

bool IsShownByte(std::size_t at) {
  for (const std::size_t shown : kShownBytes) {
    if (shown == at) return true;
  }
  return false;
}

mc::RulesMessage Distinct() {
  mc::RulesMessage m;
  m.loadout = mc::Loadout::kNew;
  m.series10Only = true;
  m.pause = mc::PauseState::kResuming;
  m.payloadMap = true;
  m.drivingToCheckpoint = true;
  m.pauseQueued = true;
  m.pointRate = kRateFive;
  m.payloadSpeed = kSpeedSeven;
  m.roundTotalS = kRoundSeconds;
  return m;
}

// ---- the sink: where a rules message lands

TEST(MatchControlBinding, AShownRulesMessageLandsInTheNineBytesAndNoOther) {
  Mailbox mailbox;
  b::MailboxSink sink(mailbox.Data());
  sink.ApplyShown(Distinct());
  EXPECT_EQ(mailbox.bytes[rules::kClassicShown], static_cast<std::uint8_t>(mc::Loadout::kNew));
  EXPECT_EQ(mailbox.bytes[rules::kChassisShown], kFlagOn);
  EXPECT_EQ(mailbox.bytes[rules::kPointRate], kRateFive);
  EXPECT_EQ(mailbox.bytes[rules::kPausedShown], static_cast<std::uint8_t>(mc::PauseState::kResuming));
  EXPECT_EQ(mailbox.bytes[rules::kPayloadMap], kFlagOn);
  EXPECT_EQ(mailbox.bytes[rules::kPspeedShown], kSpeedSeven);
  EXPECT_EQ(mailbox.bytes[rules::kCheckpointShown], 0) << "no server packs the checkpoint bits: a client writes 0";
  EXPECT_EQ(mailbox.bytes[rules::kSkipShown], kFlagOn);
  EXPECT_EQ(mailbox.bytes[rules::kPauseQueuedShown], kFlagOn);
  for (std::size_t at = 0; at < kMailboxBytes; ++at) {
    SCOPED_TRACE(at);
    if (!IsShownByte(at)) {
      EXPECT_EQ(mailbox.bytes[at], kSentinel);
    }
  }
}

TEST(MatchControlBinding, ARulesMessageNeverWritesMatchLiveOrPauseAllowedOrThePodiumsAskBytesOrT) {
  Mailbox mailbox;
  b::MailboxSink sink(mailbox.Data());
  sink.ApplyShown(Distinct());
  EXPECT_EQ(mailbox.bytes[rules::kMatchLive], kSentinel) << "+0x2F is the spawn-orb hook's (orb_pause.cpp)";
  EXPECT_EQ(mailbox.bytes[rules::kPauseAllowed], kSentinel) << "+0x35 is VeilNet's ApplyPause, a PAUSE effect (brief 19 A4)";
  EXPECT_EQ(mailbox.bytes[rules::kClassicRequests], kSentinel) << "+0x12 is the podium's";
  EXPECT_EQ(mailbox.bytes[rules::kClassicWant], kSentinel) << "+0x13 is the podium's";
  for (std::size_t at = rules::kRoundTotal; at < rules::kRoundTotal + sizeof(float); ++at) EXPECT_EQ(mailbox.bytes[at], kSentinel) << "T " << at;
}

TEST(MatchControlBinding, EachPauseStateLandsInThePauseByte) {
  for (const mc::PauseState state : {mc::PauseState::kOff, mc::PauseState::kOn, mc::PauseState::kResuming}) {
    SCOPED_TRACE(static_cast<int>(state));
    Mailbox mailbox;
    b::MailboxSink sink(mailbox.Data());
    mc::RulesMessage m;
    m.pause = state;
    sink.ApplyShown(m);
    EXPECT_EQ(mailbox.bytes[rules::kPausedShown], static_cast<std::uint8_t>(state));
    EXPECT_EQ(mailbox.bytes[rules::kPauseQueuedShown], 0);
  }
}

TEST(MatchControlBinding, ARoundTotalLandsAsTheFloatsBitsInOneStoreAtT) {
  Mailbox mailbox;
  b::MailboxSink sink(mailbox.Data());
  sink.ApplyRoundTotal(kRoundSeconds);
  std::uint32_t bits = 0;
  std::memcpy(&bits, mailbox.bytes.data() + rules::kRoundTotal, sizeof bits);
  EXPECT_EQ(bits, kRoundBits);
  for (std::size_t at = 0; at < kMailboxBytes; ++at) {
    SCOPED_TRACE(at);
    if (at < rules::kRoundTotal || at >= rules::kRoundTotal + sizeof(float)) {
      EXPECT_EQ(mailbox.bytes[at], kSentinel);
    }
  }
}

TEST(MatchControlBinding, ANewSessionPutsTheDefaultsBackAndLeavesTheOtherBytes) {
  Mailbox mailbox;
  b::MailboxSink sink(mailbox.Data());
  sink.ApplyShown(Distinct());
  sink.ApplyRoundTotal(kRoundSeconds);
  mailbox.SetFloat(rules::kBlueStartScore, kRoundSeconds);
  mailbox.SetFloat(rules::kCaptureTime, kRoundSeconds);
  sink.NewSession();
  EXPECT_EQ(mailbox.bytes[rules::kClassicShown], rules::kLoadoutAll);
  EXPECT_EQ(mailbox.bytes[rules::kChassisShown], 0);
  EXPECT_EQ(mailbox.bytes[rules::kPointRate], rules::kRateDefault);
  EXPECT_EQ(mailbox.bytes[rules::kPspeedShown], rules::kRateDefault);
  EXPECT_EQ(mailbox.bytes[rules::kPausedShown], 0);
  EXPECT_EQ(mailbox.bytes[rules::kPauseQueuedShown], 0);
  EXPECT_EQ(mailbox.Float(rules::kBlueStartScore), 0.0f);
  EXPECT_EQ(mailbox.Float(rules::kOrangeStartScore), 0.0f);
  EXPECT_EQ(mailbox.Float(rules::kRoundTotal), 0.0f);
  EXPECT_EQ(mailbox.Float(rules::kCaptureTime), 0.0f);
  EXPECT_EQ(mailbox.bytes[rules::kMatchLive], kSentinel);
  EXPECT_EQ(mailbox.bytes[rules::kPauseAllowed], kSentinel);
  EXPECT_EQ(mailbox.bytes[rules::kClassicRequests], kSentinel);
}

// An access violation under Faults() jumps back instead of ending the binary, so a missing null guard fails a named case.
std::jmp_buf g_faultJump;
volatile bool g_faultArmed = false;
LONG CALLBACK OnException(PEXCEPTION_POINTERS info) {
  if (g_faultArmed && info->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION) {
    g_faultArmed = false;
    std::longjmp(g_faultJump, 1);
  }
  return EXCEPTION_CONTINUE_SEARCH;
}
template <class Fn>
bool Faults(Fn fn) {
  void* const veh = AddVectoredExceptionHandler(1, &OnException);
  volatile bool faulted = false;
  g_faultArmed = true;
  if (setjmp(g_faultJump) == 0) {
    fn();
  } else {
    faulted = true;
  }
  g_faultArmed = false;
  RemoveVectoredExceptionHandler(veh);
  return faulted;
}

TEST(MatchControlBinding, ASinkWithNoMailboxDropsEveryWrite) {
  b::MailboxSink sink(nullptr);
  EXPECT_FALSE(Faults([&sink] { sink.ApplyShown(Distinct()); })) << "ApplyShown wrote through a null mailbox";
  EXPECT_FALSE(Faults([&sink] { sink.ApplyRoundTotal(kRoundSeconds); })) << "ApplyRoundTotal wrote through a null mailbox";
  EXPECT_FALSE(Faults([&sink] { sink.NewSession(); })) << "NewSession wrote through a null mailbox";
}

// ---- what the server reads

std::vector<std::uint64_t> g_peers;
std::optional<std::string> g_gameType;
std::uint64_t g_generation = 0;
b::PayloadFacts g_payload;
std::span<const std::uint64_t> TestPeers() { return g_peers; }
std::optional<std::string> TestGameType() { return g_gameType; }
std::uint64_t TestGeneration() { return g_generation; }
b::PayloadFacts TestPayload() { return g_payload; }

b::Sources TestSources() {
  b::Sources sources;
  sources.peers = &TestPeers;
  sources.gameType = &TestGameType;
  sources.generation = &TestGeneration;
  sources.payload = &TestPayload;
  return sources;
}

class InputsCase : public ::testing::Test {
 protected:
  void SetUp() override {
    g_peers = {kPeerA, kPeerB};
    g_gameType = std::nullopt;
    g_generation = 0;
    g_payload = b::PayloadFacts{};
  }
  Mailbox mailbox_;
};

TEST_F(InputsCase, ThePeersAndTheSessionCountPassThrough) {
  b::PcInputs inputs(TestSources(), mailbox_.Data());
  const auto peers = inputs.Peers();
  ASSERT_EQ(peers.size(), 2U);
  EXPECT_EQ(peers[0], kPeerA);
  EXPECT_EQ(peers[1], kPeerB);
  g_generation = kSession;
  EXPECT_EQ(inputs.SessionGeneration(), kSession);
}

TEST_F(InputsCase, TheMatchTypeIsReadFromTheSessionsGameType) {
  b::PcInputs inputs(TestSources(), mailbox_.Data());
  EXPECT_EQ(inputs.Context().privacy, mc::PrivacyState::kUnknown) << "no session yet";
  g_gameType = "echo_arena_private";
  EXPECT_EQ(inputs.Context().privacy, mc::PrivacyState::kPrivate);
  g_gameType = "echo_combat_private";
  EXPECT_EQ(inputs.Context().privacy, mc::PrivacyState::kPrivate);
  g_gameType = "echo_arena";
  EXPECT_EQ(inputs.Context().privacy, mc::PrivacyState::kPublic);
}

TEST_F(InputsCase, ThePayloadsFactsPassThroughEachOnItsOwn) {
  b::PcInputs inputs(TestSources(), mailbox_.Data());
  g_payload.map = true;
  EXPECT_TRUE(inputs.Context().payloadMap);
  EXPECT_FALSE(inputs.Context().pauseWaitsForCheckpoint);
  EXPECT_FALSE(inputs.Context().drivingToCheckpoint);
  g_payload = b::PayloadFacts{};
  g_payload.waitsForCheckpoint = true;
  EXPECT_TRUE(inputs.Context().pauseWaitsForCheckpoint);
  EXPECT_FALSE(inputs.Context().payloadMap);
  g_payload = b::PayloadFacts{};
  g_payload.drivingToCheckpoint = true;
  EXPECT_TRUE(inputs.Context().drivingToCheckpoint);
  EXPECT_FALSE(inputs.Context().payloadMap);
}

TEST_F(InputsCase, TheRoundTotalIsTheMailboxsTAndABadOneReadsAsUnset) {
  b::PcInputs inputs(TestSources(), mailbox_.Data());
  mailbox_.SetFloat(rules::kRoundTotal, kRoundSeconds);
  EXPECT_EQ(inputs.Context().roundTotalS, kRoundSeconds);
  mailbox_.SetFloat(rules::kRoundTotal, 0.0f);
  EXPECT_EQ(inputs.Context().roundTotalS, 0.0f);
  mailbox_.SetFloat(rules::kRoundTotal, mc::kRoundSecondsMax);
  EXPECT_EQ(inputs.Context().roundTotalS, mc::kRoundSecondsMax) << "the bound itself is a T";
  for (const float bad : {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), -1.0f, kTooLongRound}) {
    SCOPED_TRACE(bad);
    mailbox_.SetFloat(rules::kRoundTotal, bad);
    EXPECT_EQ(inputs.Context().roundTotalS, 0.0f);
  }
}

TEST_F(InputsCase, SourcesThatAreNotSuppliedReadAsNothing) {
  b::PcInputs inputs(b::Sources{}, nullptr);
  EXPECT_TRUE(inputs.Peers().empty());
  EXPECT_EQ(inputs.SessionGeneration(), 0U);
  const mc::AskContext context = inputs.Context();
  EXPECT_EQ(context.privacy, mc::PrivacyState::kUnknown);
  EXPECT_FALSE(context.payloadMap);
  EXPECT_EQ(context.roundTotalS, 0.0f);
}

// ---- the registration, on the fake edge

class RegisterCase : public ::testing::Test {
 protected:
  void SetUp() override {
    b::ForgetForTest<nc::FakeHost>();
    g_peers = {kPeerA, kPeerB};
    g_gameType = "echo_arena_private";
    g_generation = 0;
    g_payload = b::PayloadFacts{};
    host_.authority = nc::PeerResult{nc::HostStatus::kOk, kAuthority};
  }
  void TearDown() override { b::ForgetForTest<nc::FakeHost>(); }
  b::Setup ServerSetup() {
    b::Setup setup;
    setup.server = true;
    setup.matchControlOn = true;
    setup.mailbox = mailbox_.Data();
    setup.sources = TestSources();
    return setup;
  }
  b::Setup ClientSetup() {
    b::Setup setup;
    setup.server = false;
    setup.matchControlOn = true;
    setup.mailbox = mailbox_.Data();
    return setup;
  }
  nc::FakeHost host_;
  Mailbox mailbox_;
};

TEST_F(RegisterCase, OneRegistrationListensForBothTypes) {
  EXPECT_EQ(b::RegisterOn(host_, ServerSetup()), nc::HostStatus::kOk);
  EXPECT_EQ(host_.Deliver(kPeerA, nc::kRulesAskType, nc::Bytes()), nc::DeliverResult::kDelivered);
  EXPECT_EQ(host_.Deliver(kPeerA, nc::kRulesType, nc::Bytes()), nc::DeliverResult::kDelivered);
}

TEST_F(RegisterCase, ASecondRegistrationLeavesTheFirstCoreAndItsStateAlone) {
  ASSERT_EQ(b::RegisterOn(host_, ServerSetup()), nc::HostStatus::kOk);
  const std::string body = R"({"on":true,"rule":"pause"})";
  host_.Deliver(kPeerA, nc::kRulesAskType, nc::Bytes(reinterpret_cast<const std::uint8_t*>(body.data()), body.size()));
  ASSERT_EQ(b::RegisterOn(host_, ServerSetup()), nc::HostStatus::kDuplicateType);
  ASSERT_TRUE(b::Slot<nc::FakeHost>().has_value());
  EXPECT_EQ(b::Slot<nc::FakeHost>()->Core().State().Pause(), mc::PauseState::kOn) << "the first core was replaced";
}

TEST_F(RegisterCase, AClientFrameWithNoMailboxReadsNothing) {
  b::Setup setup = ClientSetup();
  setup.mailbox = nullptr;
  ASSERT_EQ(b::RegisterOn(host_, setup), nc::HostStatus::kOk);
  EXPECT_FALSE(Faults([] { b::OnFrameOn<nc::FakeHost>(); })) << "OnFrame read the podium through a null mailbox";
}

TEST_F(RegisterCase, ASecondRegistrationChangesNothingAndSaysSo) {
  ASSERT_EQ(b::RegisterOn(host_, ServerSetup()), nc::HostStatus::kOk);
  EXPECT_EQ(b::RegisterOn(host_, ServerSetup()), nc::HostStatus::kDuplicateType);
}

TEST_F(RegisterCase, AServerTakesAPauseAskAndWritesItsOwnMailboxAndSendsEveryPeer) {
  ASSERT_EQ(b::RegisterOn(host_, ServerSetup()), nc::HostStatus::kOk);
  const std::string body = R"({"on":true,"rule":"pause"})";
  host_.Deliver(kPeerA, nc::kRulesAskType, nc::Bytes(reinterpret_cast<const std::uint8_t*>(body.data()), body.size()));
  EXPECT_EQ(mailbox_.bytes[rules::kPausedShown], static_cast<std::uint8_t>(mc::PauseState::kOn)) << "the server's own mailbox shows PAUSE";
  ASSERT_EQ(host_.sent.size(), 2U);
  EXPECT_EQ(host_.sent[0].peer, kPeerA);
  EXPECT_EQ(host_.sent[1].peer, kPeerB);
  EXPECT_EQ(host_.sent[0].type, nc::kRulesType);
}

TEST_F(RegisterCase, AServerWritesNothingOfTInTheMailboxWhenItAnnounces) {
  mailbox_.SetFloat(rules::kRoundTotal, kRoundSeconds);
  ASSERT_EQ(b::RegisterOn(host_, ServerSetup()), nc::HostStatus::kOk);
  const std::string body = R"({"on":true,"rule":"pause"})";
  host_.Deliver(kPeerA, nc::kRulesAskType, nc::Bytes(reinterpret_cast<const std::uint8_t*>(body.data()), body.size()));
  EXPECT_EQ(mailbox_.Float(rules::kRoundTotal), kRoundSeconds);
}

TEST_F(RegisterCase, AServerFrameTicksTheCountdownAndAGreetingSendsTheRules) {
  ASSERT_EQ(b::RegisterOn(host_, ServerSetup()), nc::HostStatus::kOk);
  b::GreetOn<nc::FakeHost>(kPeerB);
  ASSERT_EQ(host_.sent.size(), 1U);
  EXPECT_EQ(host_.sent[0].peer, kPeerB);
  g_generation = kSession;
  b::OnFrameOn<nc::FakeHost>();  // the first session this process sees resets nothing
  host_.sent.clear();
  g_generation = kSession + 1;
  b::OnFrameOn<nc::FakeHost>();
  EXPECT_EQ(host_.sent.size(), 2U) << "a new session is announced to both peers";
}

TEST_F(RegisterCase, AClientFrameReadsThePodiumAndAsksOncePerPress) {
  mailbox_.bytes[rules::kClassicRequests] = kRequestsStart;
  mailbox_.bytes[rules::kClassicWant] = kAskPauseOn;
  ASSERT_EQ(b::RegisterOn(host_, ClientSetup()), nc::HostStatus::kOk);
  b::OnFrameOn<nc::FakeHost>();
  EXPECT_TRUE(host_.sent.empty()) << "the count the loop started from is no press";
  mailbox_.bytes[rules::kClassicRequests] = kRequestsNext;
  b::OnFrameOn<nc::FakeHost>();
  b::OnFrameOn<nc::FakeHost>();
  ASSERT_EQ(host_.sent.size(), 1U);
  EXPECT_EQ(host_.sent[0].peer, kAuthority);
  EXPECT_EQ(host_.sent[0].type, nc::kRulesAskType);
}

TEST_F(RegisterCase, AClientWithMatchControlOffNeverAsks) {
  mailbox_.bytes[rules::kClassicRequests] = kRequestsStart;
  mailbox_.bytes[rules::kClassicWant] = kAskPauseOn;
  b::Setup setup = ClientSetup();
  setup.matchControlOn = false;
  ASSERT_EQ(b::RegisterOn(host_, setup), nc::HostStatus::kOk);
  mailbox_.bytes[rules::kClassicRequests] = kRequestsNext;
  b::OnFrameOn<nc::FakeHost>();
  EXPECT_TRUE(host_.sent.empty());
}

TEST_F(RegisterCase, AClientAppliesTheRulesItsServerSendsToItsMailbox) {
  ASSERT_EQ(b::RegisterOn(host_, ClientSetup()), nc::HostStatus::kOk);
  mc::RulesMessage rulesMessage = Distinct();
  const std::string body = mc::EncodeRules(rulesMessage);
  host_.Deliver(kAuthority, nc::kRulesType, nc::Bytes(reinterpret_cast<const std::uint8_t*>(body.data()), body.size()));
  EXPECT_EQ(mailbox_.bytes[rules::kPausedShown], static_cast<std::uint8_t>(mc::PauseState::kResuming));
  EXPECT_EQ(mailbox_.bytes[rules::kPauseQueuedShown], kFlagOn);
  EXPECT_EQ(mailbox_.Float(rules::kRoundTotal), kRoundSeconds);
  EXPECT_EQ(mailbox_.bytes[rules::kMatchLive], kSentinel);
  EXPECT_EQ(mailbox_.bytes[rules::kPauseAllowed], kSentinel);
}

TEST_F(RegisterCase, AFrameBeforeAnyRegistrationDoesNothing) {
  b::OnFrameOn<nc::FakeHost>();
  b::GreetOn<nc::FakeHost>(kPeerA);
  EXPECT_TRUE(host_.sent.empty());
}

// ---- the rate each type registers with

TEST(MatchControlBindingRate, EachTypeIsBoundedAtTheHostsCombatTypeRate) {
  EXPECT_EQ(b::kRulesAskListenRate.perWindow, nevr_peer_message::kCombatTypeRate.perWindow);
  EXPECT_EQ(b::kRulesAskListenRate.windowMs, nevr_peer_message::kCombatTypeRate.windowMs);
  EXPECT_EQ(b::kRulesListenRate.perWindow, nevr_peer_message::kCombatTypeRate.perWindow);
  EXPECT_EQ(b::kRulesListenRate.windowMs, nevr_peer_message::kCombatTypeRate.windowMs);
  EXPECT_TRUE(nevr_peer_message::kCombatTypeRate.perType);
  EXPECT_EQ(nevr_peer_message::kCombatTypeRate.perWindow, kAdrTypePerWindow) << "ADR 0050 section 7";
  EXPECT_EQ(nevr_peer_message::kCombatTypeRate.windowMs, kAdrWindowMs);
}

// ---- the registration, on the PC edge

struct ListenCall {
  std::string pluginId;
  std::uint64_t type = 0;
};
struct SendCall {
  std::string pluginId;
  std::uint64_t peer = 0;
  std::uint64_t type = 0;
};
std::vector<ListenCall> g_listens;
std::vector<SendCall> g_sends;

std::int32_t EdgeListen(const char* pluginId, std::uint64_t type, NevrBroadcastHandlerFn, void*) {
  g_listens.push_back(ListenCall{pluginId != nullptr ? pluginId : "", type});
  return NEVR_BROADCAST_OK;
}
std::int32_t EdgeSend(const char* pluginId, std::uint64_t peer, std::uint64_t type, const void*, std::uint64_t) {
  g_sends.push_back(SendCall{pluginId != nullptr ? pluginId : "", peer, type});
  return NEVR_BROADCAST_OK;
}
std::int32_t EdgeAuthority(std::uint64_t* peer) {
  *peer = kAuthority;
  return NEVR_BROADCAST_OK;
}

class WindowsEdgeCase : public ::testing::Test {
 protected:
  void SetUp() override {
    b::ForgetForTest<nc::WindowsHost>();
    g_listens.clear();
    g_sends.clear();
    g_peers = {kPeerA};
    g_gameType = "echo_arena_private";
    g_generation = 0;
    g_payload = b::PayloadFacts{};
    ctx_ = NevrGameContext{};
    ctx_.ctx_size = sizeof(NevrGameContext);
    ctx_.broadcast_listen = &EdgeListen;
    ctx_.broadcast_send = &EdgeSend;
    ctx_.broadcast_authority_peer = &EdgeAuthority;
  }
  void TearDown() override { b::ForgetForTest<nc::WindowsHost>(); }
  b::Setup ServerSetup() {
    b::Setup setup;
    setup.server = true;
    setup.matchControlOn = true;
    setup.mailbox = mailbox_.Data();
    setup.sources = TestSources();
    return setup;
  }
  NevrGameContext ctx_{};
  Mailbox mailbox_;
};

TEST_F(WindowsEdgeCase, TheRegistrationListensForBothTypesUnderTheCombatOwner) {
  nc::WindowsHost edge(&ctx_, "server");
  EXPECT_EQ(b::Register(edge, ServerSetup()), nc::HostStatus::kOk);
  ASSERT_EQ(g_listens.size(), 2U);
  EXPECT_EQ(g_listens[0].type, nc::kRulesAskType);
  EXPECT_EQ(g_listens[1].type, nc::kRulesType);
  EXPECT_EQ(g_listens[0].pluginId, nc::kCombatPluginId);
  EXPECT_EQ(g_listens[1].pluginId, nc::kCombatPluginId);
}

TEST_F(WindowsEdgeCase, AGreetingGoesOutThroughTheEdgesSend) {
  nc::WindowsHost edge(&ctx_, "server");
  ASSERT_EQ(b::Register(edge, ServerSetup()), nc::HostStatus::kOk);
  b::Greet(kPeerA);
  ASSERT_EQ(g_sends.size(), 1U);
  EXPECT_EQ(g_sends[0].peer, kPeerA);
  EXPECT_EQ(g_sends[0].type, nc::kRulesType);
  EXPECT_EQ(g_sends[0].pluginId, nc::kCombatPluginId);
}

TEST_F(WindowsEdgeCase, AFrameTicksTheServer) {
  nc::WindowsHost edge(&ctx_, "server");
  ASSERT_EQ(b::Register(edge, ServerSetup()), nc::HostStatus::kOk);
  g_generation = kSession;
  b::OnFrame();
  g_generation = kSession + 1;
  b::OnFrame();
  EXPECT_EQ(g_sends.size(), 1U) << "the new session is announced to the one peer";
}

}  // namespace
