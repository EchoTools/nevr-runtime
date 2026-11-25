// NEVR-NATIVE-UNIT-EXCLUDED: needs the Windows edge (combat_host_windows.cpp, <windows.h> and the plugin ABI's broadcast calls), so the host compile stops at the missing Windows header
// Tests for combat/combat_host_windows.cpp, the PC edge of the combat core's port (docs/quest/combat/combat_host.md, "The PC edge").
// The edge is driven through a fake plugin context whose three broadcast calls are test doubles, so no host, broadcaster or game is
// needed. Log() is defined here, as the runtime's tests do, so each case reads the line the edge wrote.
#include "combat/combat_host_windows.h"

#include <winsock2.h>
#include <windows.h>

#include <gtest/gtest.h>

#include <csetjmp>
#include <csignal>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <map>
#include <new>
#include <string>
#include <string_view>
#include <vector>

#include "combat/combat_host.h"
#include "combat/combat_messages.h"
#include "core/logging.h"
#include "nevr/broadcast.h"
#include "nevr/plugin_interface.h"
#include "nevr/symbol_hash.h"
#include "runtime/compat/peer_message_rules.h"

namespace nc = nevr_combat;

static_assert(nc::CombatHost<nc::WindowsHost>, "the PC edge is a combat host");
// The edge's log limiter holds as many peers as the host's own accept limiter (the combat library may not include the runtime
// header, so this test is where the two numbers meet).
static_assert(nc::kMaxLoggedPeers == nevr_peer_message::AcceptLimiter::kMaxPeers,
              "the combat edge's limiter peer capacity must equal the host's AcceptLimiter::kMaxPeers");

namespace {

// ---- the numbers of the written record, held as literals so a drifted constant in the edge fails here ----
constexpr std::uint64_t kAdrMaxBody = 1007;           // ADR 0050 section 1: kMaxTypedBodyBytes
constexpr std::size_t kAdrMessageTypes = 15;          // ADR 0050 section 4
constexpr std::uint64_t kAdrWindowMs = 10000;         // ADR 0050 section 8: 10 lines per 10 s
constexpr std::uint32_t kAdrLinesPerWindow = 10;
constexpr char kRole[] = "server";
constexpr char kHostPluginId[] = "host-given-name";   // what the host's context says; the edge must replace it
constexpr char kCombatId[] = "combat";                // the owner the edge registers under
constexpr std::uint64_t kPeer = 7;
constexpr std::uint64_t kOtherPeer = 9;
constexpr std::uint64_t kUnknownType = 0x0123456789ABCDEFULL;
constexpr std::int32_t kOutOfRangeStatus = 99;
constexpr std::uint64_t kStartMs = 5000;
constexpr std::size_t kFirstListen = 0;
constexpr std::size_t kSecondListen = 1;
constexpr int kExtraLines = 2;
constexpr std::size_t kTwo = 2;  // counts of records, calls and messages a case expects
constexpr std::size_t kThree = 3;
constexpr int kIdleTicks = 100;
constexpr std::size_t kLogBufferBytes = 2048;  // the buffer the runtime's own Log() formats into (Rule 15)
constexpr int kAuthorityAsks = 3;  // answers read before the unnamed ones
constexpr std::uint64_t kAdrPendingWarnMs = 60000;  // the edge's own decision: one Warning after a minute of not-ready
constexpr std::uint64_t kLeadingZeroType = 0x0123456789ABCDEFULL;
constexpr std::int32_t kNegativeStatus = -1;
constexpr std::int32_t kOnePastTheTopStatus = NEVR_BROADCAST_NOT_OFFERED + 1;  // the first value the ABI does not name
constexpr std::uint64_t kThirdType = 0x00000000000000ABULL;
constexpr std::size_t kAdrLoggedPeers = 32;  // the host's AcceptLimiter::kMaxPeers (src/runtime/compat/peer_message_rules.h)
constexpr std::uint64_t kHalfWait = kAdrPendingWarnMs / 2;

// ---- the fake host: what each broadcast call saw and answers ----
struct ListenCall {
  std::string pluginId;
  std::uint64_t type = 0;
  NevrBroadcastHandlerFn handler = nullptr;
  void* user = nullptr;
};
struct SendCall {
  std::string pluginId;
  std::uint64_t peer = 0;
  std::uint64_t type = 0;
  std::vector<std::uint8_t> body;
};
struct FakeState {
  std::vector<ListenCall> listens;
  std::map<std::uint64_t, std::int32_t> listenAnswerByType;
  std::int32_t listenAnswer = NEVR_BROADCAST_OK;
  std::vector<SendCall> sends;
  std::int32_t sendAnswer = NEVR_BROADCAST_OK;
  int authorityCalls = 0;
  std::int32_t authorityAnswer = NEVR_BROADCAST_OK;
  std::uint64_t authorityPeer = 0;
};
FakeState g;

std::int32_t FakeListen(const char* pluginId, std::uint64_t type, NevrBroadcastHandlerFn handler, void* user) {
  g.listens.push_back(ListenCall{pluginId != nullptr ? pluginId : "", type, handler, user});
  const auto it = g.listenAnswerByType.find(type);
  return it != g.listenAnswerByType.end() ? it->second : g.listenAnswer;
}
std::int32_t FakeSend(const char* pluginId, std::uint64_t peer, std::uint64_t type, const void* body, std::uint64_t size) {
  SendCall call{pluginId != nullptr ? pluginId : "", peer, type, {}};
  if (size != 0) {
    const auto* bytes = static_cast<const std::uint8_t*>(body);
    call.body.assign(bytes, bytes + size);
  }
  g.sends.push_back(std::move(call));
  return g.sendAnswer;
}
std::int32_t FakeAuthorityPeer(std::uint64_t* peer) {
  ++g.authorityCalls;
  *peer = g.authorityPeer;  // written even on a refusal: the edge must not pass it on
  return g.authorityAnswer;
}

NevrGameContext HostContext() {
  NevrGameContext ctx{};
  ctx.ctx_size = sizeof(NevrGameContext);
  ctx.plugin_id = kHostPluginId;
  ctx.broadcast_listen = &FakeListen;
  ctx.broadcast_send = &FakeSend;
  ctx.broadcast_authority_peer = &FakeAuthorityPeer;
  return ctx;
}

// ---- the log the edge wrote ----
struct Line {
  EchoVR::LogLevel level;
  std::string text;
};
std::vector<Line> g_lines;
bool g_logThrows = false;

std::uint64_t g_nowMs = kStartMs;
std::uint64_t TestClock() noexcept { return g_nowMs; }

// ---- the core's side: a handler and what it saw ----
struct Got {
  void* user = nullptr;
  std::uint64_t sender = 0;
  std::uint64_t type = 0;
  std::vector<std::uint8_t> body;
};
std::vector<Got> g_got;
bool g_nullBodyWithSize = false;  // a null body the edge should have refused, seen without dereferencing it
void CoreHandler(void* user, std::uint64_t sender, std::uint64_t type, nc::Bytes body) {
  if (body.data() == nullptr && !body.empty()) {
    g_nullBodyWithSize = true;
    return;
  }
  g_got.push_back(Got{user, sender, type, std::vector<std::uint8_t>(body.begin(), body.end())});
}

// Runs `fn` and reports whether it faulted (an access violation or an abort, as a missing guard or an exception out of a
// noexcept call would be), so a missing guard fails a named case instead of ending the binary.
std::jmp_buf g_faultJump;
volatile bool g_faultArmed = false;
void OnAbort(int) { std::longjmp(g_faultJump, 1); }
// An access violation (or the trap a compiler plants on a null dereference) under Faults() jumps back instead of ending the binary.
LONG CALLBACK OnException(PEXCEPTION_POINTERS info) {
  const DWORD code = info->ExceptionRecord->ExceptionCode;
  if (g_faultArmed && (code == EXCEPTION_ACCESS_VIOLATION || code == EXCEPTION_ILLEGAL_INSTRUCTION)) {
    g_faultArmed = false;
    std::longjmp(g_faultJump, 1);
  }
  return EXCEPTION_CONTINUE_SEARCH;
}
template <class Fn>
bool Faults(Fn fn) {
  void* const veh = AddVectoredExceptionHandler(1, &OnException);
  const auto oldAbrt = std::signal(SIGABRT, &OnAbort);
  volatile bool faulted = false;
  g_faultArmed = true;
  if (setjmp(g_faultJump) == 0) {
    fn();
  } else {
    faulted = true;
  }
  g_faultArmed = false;
  std::signal(SIGABRT, oldAbrt);
  RemoveVectoredExceptionHandler(veh);
  return faulted;
}

}  // namespace

// The runtime's tests define Log() the same way; the edge's lines land here instead of the game's logger.
VOID Log(EchoVR::LogLevel level, const CHAR* format, ...) {
  if (g_logThrows) throw std::bad_alloc();
  char buffer[kLogBufferBytes] = {};
  va_list args;
  va_start(args, format);
  std::vsnprintf(buffer, sizeof(buffer), format, args);
  va_end(args);
  g_lines.push_back(Line{level, buffer});
}

namespace {

class CombatHostWindows : public ::testing::Test {
 protected:
  void SetUp() override {
    g = FakeState{};
    g_lines.clear();
    g_got.clear();
    g_logThrows = false;
    g_nullBodyWithSize = false;
    g_nowMs = kStartMs;
    ctx_ = HostContext();
  }

  nc::WindowsHost Make() { return nc::WindowsHost(&ctx_, kRole, &TestClock); }

  static int Count(std::string_view needle) {
    int n = 0;
    for (const Line& line : g_lines) {
      if (line.text.find(needle) != std::string::npos) ++n;
    }
    return n;
  }
  // The last line written, or an empty one: a broken edge fails the case instead of reading past the vector.
  static const Line& Last() {
    static const Line none{EchoVR::LogLevel::Info, std::string()};
    return g_lines.empty() ? none : g_lines.back();
  }
  static const Line* First(std::string_view needle) {
    for (const Line& line : g_lines) {
      if (line.text.find(needle) != std::string::npos) return &line;
    }
    return nullptr;
  }
  // Calls the handler the fake host recorded, as the host's listener would.
  static void HostDelivers(std::size_t listen, std::uint64_t sender, std::uint64_t type, const void* body, std::uint64_t size) {
    ASSERT_LT(listen, g.listens.size());
    g.listens[listen].handler(g.listens[listen].user, sender, type, body, size);
  }

  NevrGameContext ctx_{};
};

const std::vector<std::uint8_t> kBody = {'{', '"', 'i', 'd', '"', ':', '1', '}'};
nc::Bytes BodyView() { return nc::Bytes(kBody.data(), kBody.size()); }

// ---- the id and name of each of the fifteen, from ADR 0050 section 4 ----
struct ExpectedKind {
  std::uint64_t type;
  const char* name;
};
const ExpectedKind kExpectedKinds[] = {
    {nc::kItemUseType, "item_use"},
    {nc::kVeilType, "veil"},
    {nc::kPointType, "point"},
    {nc::kTeleportType, "teleport"},
    {nc::kOverchargeType, "overcharge"},
    {nc::kDroneKilledType, "drone_killed"},
    {nc::kMedigunBeamType, "medigun_beam"},
    {nc::kMedigunStateType, "medigun_state"},
    {nc::kRulesAskType, "rules_ask"},
    {nc::kMapAskType, "map_ask"},
    {nc::kRulesType, "rules"},
    {nc::kMapSwitchType, "map_switch"},
    {nc::kOverchargeUseType, "overcharge_use"},
    {nc::kOverchargeLinkType, "overcharge_link"},
    {nc::kOverchargeUnlinkType, "overcharge_unlink"},
};

TEST_F(CombatHostWindows, KindNamesAreTheFifteenWithoutThePrefixAndEachIsTheHashOfItsName) {
  EXPECT_EQ(sizeof(kExpectedKinds) / sizeof(kExpectedKinds[0]), kAdrMessageTypes);
  EXPECT_EQ(nc::kMessageTypeCount, kAdrMessageTypes);
  for (const ExpectedKind& expected : kExpectedKinds) {
    EXPECT_EQ(nc::KindName(expected.type), expected.name);
    const std::string full = std::string("nevr_combat_") + expected.name;
    EXPECT_EQ(EchoVR::CSymbol64Hash(full.c_str()), expected.type) << expected.name;
  }
  EXPECT_EQ(nc::KindName(kUnknownType), "unknown");
  EXPECT_EQ(nc::KindName(0), "unknown");
}

TEST_F(CombatHostWindows, TheBodyBoundIsTheSdksAndTheAdrs) {
  EXPECT_EQ(nevr::kBroadcastMaxBody, kAdrMaxBody);
  EXPECT_EQ(nc::kLogWindowMs, kAdrWindowMs);
  EXPECT_EQ(nc::kLogLinesPerWindow, kAdrLinesPerWindow);
}

// ---- listen ----

TEST_F(CombatHostWindows, AListenTheHostTakesIsRegisteredUnderTheCombatIdAndAnnouncedOnceAtTheFirstTick) {
  nc::WindowsHost host = Make();
  ASSERT_EQ(host.Listen(nc::kVeilType, &CoreHandler, &g_got), nc::HostStatus::kOk);
  ASSERT_EQ(g.listens.size(), 1u);
  EXPECT_EQ(g.listens[0].pluginId, kCombatId);  // not the host's name for the context
  EXPECT_EQ(g.listens[0].type, nc::kVeilType);
  EXPECT_EQ(Count("combat broadcast bound"), 0);  // nothing is announced before a Tick

  host.Tick();
  ASSERT_EQ(g_lines.size(), 1u);
  EXPECT_EQ(g_lines[0].text, "[NEVR.COMBAT] combat broadcast bound role=server listeners=1");
  EXPECT_EQ(g_lines[0].level, EchoVR::LogLevel::Info);

  host.Tick();
  host.Tick();
  EXPECT_EQ(g_lines.size(), 1u);  // once
  EXPECT_EQ(g.listens.size(), 1u);  // and an idle Tick asks the host nothing
}

TEST_F(CombatHostWindows, ANotReadyListenIsRetriedOnTheNextTickAndBoundWhenTheHostAnswersOk) {
  g.listenAnswer = NEVR_BROADCAST_NOT_READY;
  nc::WindowsHost host = Make();
  EXPECT_EQ(host.Listen(nc::kVeilType, &CoreHandler, &g_got), nc::HostStatus::kNotReady);
  ASSERT_EQ(g.listens.size(), 1u);

  host.Tick();  // still not ready: asked again, nothing written
  EXPECT_EQ(g.listens.size(), kTwo);
  EXPECT_TRUE(g_lines.empty());

  g.listenAnswer = NEVR_BROADCAST_OK;
  host.Tick();
  ASSERT_EQ(g.listens.size(), kThree);
  EXPECT_EQ(g.listens.back().type, nc::kVeilType);
  EXPECT_EQ(g.listens.back().user, g.listens[0].user);  // the same registration, so a message finds its handler
  ASSERT_EQ(g_lines.size(), 1u);
  EXPECT_EQ(g_lines[0].text, "[NEVR.COMBAT] combat broadcast bound role=server listeners=1");

  host.Tick();
  EXPECT_EQ(g.listens.size(), kThree);  // bound: no longer asked
  EXPECT_EQ(g_lines.size(), 1u);
}

TEST_F(CombatHostWindows, TheBoundRecordCountsEveryListenerAndWaitsForTheLastPendingOne) {
  g.listenAnswerByType[nc::kPointType] = NEVR_BROADCAST_NOT_READY;
  nc::WindowsHost host = Make();
  EXPECT_EQ(host.Listen(nc::kVeilType, &CoreHandler, nullptr), nc::HostStatus::kOk);
  EXPECT_EQ(host.Listen(nc::kPointType, &CoreHandler, nullptr), nc::HostStatus::kNotReady);
  host.Tick();
  EXPECT_EQ(Count("combat broadcast bound"), 0);  // one is still pending
  g.listenAnswerByType.clear();
  host.Tick();
  ASSERT_EQ(g_lines.size(), 1u);
  EXPECT_EQ(g_lines[0].text, "[NEVR.COMBAT] combat broadcast bound role=server listeners=2");
}

TEST_F(CombatHostWindows, ANotOfferedListenIsFinalAskedOnceAndWarnedOnce) {
  g.listenAnswer = NEVR_BROADCAST_NOT_OFFERED;
  nc::WindowsHost host = Make();
  EXPECT_EQ(host.Listen(nc::kVeilType, &CoreHandler, nullptr), nc::HostStatus::kNotOffered);
  host.Tick();
  host.Tick();
  host.Tick();
  EXPECT_EQ(g.listens.size(), 1u);  // never retried
  ASSERT_EQ(Count("combat broadcast not bound"), 1);
  const Line* line = First("combat broadcast not bound");
  ASSERT_NE(line, nullptr);
  EXPECT_EQ(line->level, EchoVR::LogLevel::Warning);
  EXPECT_NE(line->text.find("[NEVR.COMBAT] combat broadcast not bound role=server kind=veil type=0xc20415287cb531f8 "
                            "status=not_offered code=6 suppressed=0 consequence=\"the host does not offer broadcast listens"),
            std::string::npos)
      << line->text;
  EXPECT_EQ(Count("combat broadcast bound"), 0);  // nothing was bound
}

TEST_F(CombatHostWindows, EveryOtherFinalAnswerIsReturnedWarnedOnceAndNeverRetried) {
  struct Case {
    std::int32_t answer;
    nc::HostStatus status;
    const char* name;
  };
  const Case cases[] = {{NEVR_BROADCAST_BAD_ARGUMENT, nc::HostStatus::kBadArgument, "bad_argument"},
                        {NEVR_BROADCAST_RESERVED_TYPE, nc::HostStatus::kReservedType, "reserved_type"},
                        {NEVR_BROADCAST_DUPLICATE_TYPE, nc::HostStatus::kDuplicateType, "duplicate_type"},
                        {NEVR_BROADCAST_SEND_FAILED, nc::HostStatus::kSendFailed, "send_failed"},
                        {kOutOfRangeStatus, nc::HostStatus::kSendFailed, "send_failed"}};
  for (const Case& c : cases) {
    SetUp();
    g.listenAnswer = c.answer;
    nc::WindowsHost host = Make();
    EXPECT_EQ(host.Listen(nc::kVeilType, &CoreHandler, nullptr), c.status) << c.name;
    host.Tick();
    host.Tick();
    EXPECT_EQ(g.listens.size(), 1u) << c.name;
    ASSERT_EQ(Count("combat broadcast not bound"), 1) << c.name;
    ASSERT_NE(First("combat broadcast not bound"), nullptr) << c.name;
    EXPECT_NE(First("combat broadcast not bound")->text.find(std::string("status=") + c.name + " "), std::string::npos) << c.name;
    // the final answer left no registration behind
    g.listenAnswer = NEVR_BROADCAST_OK;
    EXPECT_EQ(host.Listen(nc::kVeilType, &CoreHandler, nullptr), nc::HostStatus::kOk) << c.name;
  }
}

TEST_F(CombatHostWindows, APendingListenThatTurnsFinalIsWarnedOnceAndNotAskedAgain) {
  g.listenAnswer = NEVR_BROADCAST_NOT_READY;
  nc::WindowsHost host = Make();
  EXPECT_EQ(host.Listen(nc::kVeilType, &CoreHandler, nullptr), nc::HostStatus::kNotReady);
  g.listenAnswer = NEVR_BROADCAST_NOT_OFFERED;
  host.Tick();
  host.Tick();
  host.Tick();
  EXPECT_EQ(g.listens.size(), kTwo);  // the first answer and the retry that turned final
  EXPECT_EQ(Count("combat broadcast not bound"), 1);
  EXPECT_EQ(Count("status=not_offered"), 1);
  // the final answer freed the registration: the same type can be registered again
  g.listenAnswer = NEVR_BROADCAST_OK;
  EXPECT_EQ(host.Listen(nc::kVeilType, &CoreHandler, nullptr), nc::HostStatus::kOk);
}

TEST_F(CombatHostWindows, AListenForATypeAlreadyHeldIsRefusedByTheEdgeWithoutAskingTheHost) {
  nc::WindowsHost host = Make();
  ASSERT_EQ(host.Listen(nc::kVeilType, &CoreHandler, nullptr), nc::HostStatus::kOk);
  EXPECT_EQ(host.Listen(nc::kVeilType, &CoreHandler, nullptr), nc::HostStatus::kDuplicateType);
  EXPECT_EQ(g.listens.size(), 1u);
  EXPECT_EQ(Count("status=duplicate_type"), 1);
}

TEST_F(CombatHostWindows, AZeroTypeOrANullHandlerIsABadArgumentTheHostIsNotAsked) {
  nc::WindowsHost host = Make();
  EXPECT_EQ(host.Listen(0, &CoreHandler, nullptr), nc::HostStatus::kBadArgument);
  EXPECT_EQ(host.Listen(nc::kVeilType, nullptr, nullptr), nc::HostStatus::kBadArgument);
  EXPECT_TRUE(g.listens.empty());
  EXPECT_EQ(Count("status=bad_argument"), static_cast<int>(kTwo));
  // the null-handler listen left no registration behind: the type can still be registered
  EXPECT_EQ(host.Listen(nc::kVeilType, &CoreHandler, nullptr), nc::HostStatus::kOk);
}

TEST_F(CombatHostWindows, TheTableHoldsTheFifteenTypesAndRefusesASixteenth) {
  nc::WindowsHost host = Make();
  for (const ExpectedKind& expected : kExpectedKinds) {
    EXPECT_EQ(host.Listen(expected.type, &CoreHandler, nullptr), nc::HostStatus::kOk) << expected.name;
  }
  EXPECT_EQ(host.Listen(kUnknownType, &CoreHandler, nullptr), nc::HostStatus::kBadArgument);
  EXPECT_EQ(g.listens.size(), kAdrMessageTypes);  // the sixteenth never reached the host
  EXPECT_EQ(Count("status=bad_argument"), 1);  // and it was warned
  host.Tick();
  ASSERT_NE(First("combat broadcast bound"), nullptr);
  EXPECT_EQ(First("combat broadcast bound")->text, "[NEVR.COMBAT] combat broadcast bound role=server listeners=15");
}

TEST_F(CombatHostWindows, AContextThatCoversNothingOrEndsBeforeTheFieldsOffersNothing) {
  NevrGameContext empty = HostContext();
  empty.ctx_size = 0;  // a host that says it holds nothing
  nc::WindowsHost none(&empty, kRole, &TestClock);
  EXPECT_EQ(none.Listen(nc::kVeilType, &CoreHandler, nullptr), nc::HostStatus::kNotOffered);
  EXPECT_EQ(none.Send(kPeer, nc::kVeilType, BodyView()), nc::HostStatus::kNotOffered);
  EXPECT_EQ(none.AuthorityPeer().status, nc::HostStatus::kNotOffered);

  ctx_.ctx_size = static_cast<std::uint32_t>(offsetof(NevrGameContext, broadcast_listen));  // a pre-v10 host
  nc::WindowsHost old = Make();
  EXPECT_EQ(old.Listen(nc::kVeilType, &CoreHandler, nullptr), nc::HostStatus::kNotOffered);
  EXPECT_EQ(old.Send(kPeer, nc::kVeilType, BodyView()), nc::HostStatus::kNotOffered);
  EXPECT_EQ(old.AuthorityPeer().status, nc::HostStatus::kNotOffered);
  EXPECT_TRUE(g.listens.empty());
  EXPECT_TRUE(g.sends.empty());
  EXPECT_EQ(g.authorityCalls, 0);
}

// ---- a received message ----

TEST_F(CombatHostWindows, AMessageTheHostDeliversReachesTheCoreHandlerWithItsSenderTypeAndBody) {
  nc::WindowsHost host = Make();
  int token = 0;
  ASSERT_EQ(host.Listen(nc::kVeilType, &CoreHandler, &token), nc::HostStatus::kOk);
  HostDelivers(kFirstListen, kPeer, nc::kVeilType, kBody.data(), kBody.size());
  ASSERT_EQ(g_got.size(), 1u);
  EXPECT_EQ(g_got[0].user, &token);
  EXPECT_EQ(g_got[0].sender, kPeer);
  EXPECT_EQ(g_got[0].type, nc::kVeilType);
  EXPECT_EQ(g_got[0].body, kBody);
  ASSERT_EQ(g_lines.size(), 1u);
  EXPECT_EQ(g_lines[0].text, "[NEVR.COMBAT] veil received role=server kind=veil peer=7 bytes=8 unlogged_before=0");
  EXPECT_EQ(g_lines[0].level, EchoVR::LogLevel::Info);
}

TEST_F(CombatHostWindows, EachTypeKeepsItsOwnHandlerAndUserPointer) {
  nc::WindowsHost host = Make();
  int a = 0;
  int b = 0;
  ASSERT_EQ(host.Listen(nc::kVeilType, &CoreHandler, &a), nc::HostStatus::kOk);
  ASSERT_EQ(host.Listen(nc::kPointType, &CoreHandler, &b), nc::HostStatus::kOk);
  HostDelivers(kSecondListen, kOtherPeer, nc::kPointType, kBody.data(), kBody.size());
  HostDelivers(kFirstListen, kPeer, nc::kVeilType, kBody.data(), kBody.size());
  ASSERT_EQ(g_got.size(), kTwo);
  EXPECT_EQ(g_got[0].user, &b);
  EXPECT_EQ(g_got[0].sender, kOtherPeer);
  EXPECT_EQ(g_got[0].type, nc::kPointType);
  EXPECT_EQ(g_got[1].user, &a);
  EXPECT_EQ(g_got[1].sender, kPeer);
  EXPECT_EQ(g_got[1].type, nc::kVeilType);
}

TEST_F(CombatHostWindows, AnEmptyBodyIsDeliveredAsAnEmptyView) {
  nc::WindowsHost host = Make();
  ASSERT_EQ(host.Listen(nc::kVeilType, &CoreHandler, nullptr), nc::HostStatus::kOk);
  HostDelivers(kFirstListen, kPeer, nc::kVeilType, nullptr, 0);
  ASSERT_EQ(g_got.size(), 1u);
  EXPECT_TRUE(g_got[0].body.empty());
}

TEST_F(CombatHostWindows, ABodyOverTheBoundOrANullBodyWithASizeIsRefusedAndNeverReachesTheCore) {
  nc::WindowsHost host = Make();
  ASSERT_EQ(host.Listen(nc::kVeilType, &CoreHandler, nullptr), nc::HostStatus::kOk);
  const std::vector<std::uint8_t> atBound(kAdrMaxBody, 'x');
  const std::vector<std::uint8_t> overBound(kAdrMaxBody + 1, 'x');
  HostDelivers(kFirstListen, kPeer, nc::kVeilType, atBound.data(), atBound.size());
  EXPECT_EQ(g_got.size(), 1u);  // exactly the bound is taken
  HostDelivers(kFirstListen, kPeer, nc::kVeilType, overBound.data(), overBound.size());
  HostDelivers(kFirstListen, kPeer, nc::kVeilType, nullptr, 1);
  EXPECT_EQ(g_got.size(), 1u);
  EXPECT_FALSE(g_nullBodyWithSize) << "a null body with a size reached the core";
  ASSERT_EQ(Count("message refused"), static_cast<int>(kTwo));
  EXPECT_EQ(g_lines[g_lines.size() - kTwo].text,
            "[NEVR.COMBAT] message refused role=server kind=veil peer=7 bytes=1008 reason=oversize suppressed=0");
  EXPECT_EQ(g_lines[g_lines.size() - 1].text,
            "[NEVR.COMBAT] message refused role=server kind=veil peer=7 bytes=1 reason=undecodable suppressed=0");
  EXPECT_EQ(g_lines[g_lines.size() - 1].level, EchoVR::LogLevel::Warning);
}

TEST_F(CombatHostWindows, ATypeThatIsNoneOfTheFifteenLogsKindUnknown) {
  nc::WindowsHost host = Make();
  ASSERT_EQ(host.Listen(kUnknownType, &CoreHandler, nullptr), nc::HostStatus::kOk);
  HostDelivers(kFirstListen, kPeer, kUnknownType, kBody.data(), kBody.size());
  EXPECT_EQ(g_got.size(), 1u);
  EXPECT_EQ(Last().text, "[NEVR.COMBAT] unknown received role=server kind=unknown peer=7 bytes=8 unlogged_before=0");
}

// ---- send ----

TEST_F(CombatHostWindows, ASendGoesToTheHostUnderTheCombatIdAndIsLogged) {
  nc::WindowsHost host = Make();
  EXPECT_EQ(host.Send(kPeer, nc::kVeilType, BodyView()), nc::HostStatus::kOk);
  ASSERT_EQ(g.sends.size(), 1u);
  EXPECT_EQ(g.sends[0].pluginId, kCombatId);
  EXPECT_EQ(g.sends[0].peer, kPeer);
  EXPECT_EQ(g.sends[0].type, nc::kVeilType);
  EXPECT_EQ(g.sends[0].body, kBody);
  ASSERT_EQ(g_lines.size(), 1u);
  EXPECT_EQ(g_lines[0].text, "[NEVR.COMBAT] veil sent role=server kind=veil peer=7 bytes=8 unlogged_before=0");
}

TEST_F(CombatHostWindows, EachHostStatusOfASendIsTheSameStatusOfThePortAndOnlyAnOkSendIsLogged) {
  struct Case {
    std::int32_t answer;
    nc::HostStatus status;
  };
  const Case cases[] = {{NEVR_BROADCAST_OK, nc::HostStatus::kOk},
                        {NEVR_BROADCAST_NOT_READY, nc::HostStatus::kNotReady},
                        {NEVR_BROADCAST_BAD_ARGUMENT, nc::HostStatus::kBadArgument},
                        {NEVR_BROADCAST_RESERVED_TYPE, nc::HostStatus::kReservedType},
                        {NEVR_BROADCAST_DUPLICATE_TYPE, nc::HostStatus::kDuplicateType},
                        {NEVR_BROADCAST_SEND_FAILED, nc::HostStatus::kSendFailed},
                        {NEVR_BROADCAST_NOT_OFFERED, nc::HostStatus::kNotOffered},
                        {kOutOfRangeStatus, nc::HostStatus::kSendFailed},
                        {kNegativeStatus, nc::HostStatus::kSendFailed},
                        {kOnePastTheTopStatus, nc::HostStatus::kSendFailed}};
  for (const Case& c : cases) {
    SetUp();
    g.sendAnswer = c.answer;
    nc::WindowsHost host = Make();
    EXPECT_EQ(host.Send(kPeer, nc::kVeilType, BodyView()), c.status) << c.answer;
    EXPECT_EQ(g.sends.size(), 1u);
    EXPECT_EQ(Count("veil sent"), c.status == nc::HostStatus::kOk ? 1 : 0) << c.answer;
  }
}

TEST_F(CombatHostWindows, ASendOverTheBoundIsABadArgumentTheHostIsNeverAskedAndTheRefusalIsWarned) {
  nc::WindowsHost host = Make();
  const std::vector<std::uint8_t> atBound(kAdrMaxBody, 'x');
  const std::vector<std::uint8_t> overBound(kAdrMaxBody + 1, 'x');
  EXPECT_EQ(host.Send(kPeer, nc::kVeilType, nc::Bytes(atBound.data(), atBound.size())), nc::HostStatus::kOk);
  EXPECT_EQ(g.sends.size(), 1u);
  EXPECT_EQ(host.Send(kPeer, nc::kVeilType, nc::Bytes(overBound.data(), overBound.size())), nc::HostStatus::kBadArgument);
  EXPECT_EQ(g.sends.size(), 1u);  // not asked
  EXPECT_EQ(Last().text, "[NEVR.COMBAT] message refused role=server kind=veil peer=7 bytes=1008 reason=oversize suppressed=0");
  EXPECT_EQ(Last().level, EchoVR::LogLevel::Warning);
}

TEST_F(CombatHostWindows, AnEmptyBodyIsSentAsNothingToTheHost) {
  nc::WindowsHost host = Make();
  EXPECT_EQ(host.Send(kPeer, nc::kVeilType, nc::Bytes()), nc::HostStatus::kOk);
  ASSERT_EQ(g.sends.size(), 1u);
  EXPECT_TRUE(g.sends[0].body.empty());
}

// ---- authority peer and clock ----

TEST_F(CombatHostWindows, TheAuthorityPeerIsTheHostsOnOkAndZeroOnEveryRefusal) {
  nc::WindowsHost host = Make();
  g.authorityPeer = kPeer;
  const nc::PeerResult ok = host.AuthorityPeer();
  EXPECT_EQ(ok.status, nc::HostStatus::kOk);
  EXPECT_EQ(ok.peer, kPeer);
  g.authorityAnswer = NEVR_BROADCAST_NOT_READY;
  const nc::PeerResult notReady = host.AuthorityPeer();
  EXPECT_EQ(notReady.status, nc::HostStatus::kNotReady);
  EXPECT_EQ(notReady.peer, 0u);
  g.authorityAnswer = NEVR_BROADCAST_NOT_OFFERED;
  const nc::PeerResult notOffered = host.AuthorityPeer();
  EXPECT_EQ(notOffered.status, nc::HostStatus::kNotOffered);
  EXPECT_EQ(notOffered.peer, 0u);
  g.authorityAnswer = kOutOfRangeStatus;  // a status the ABI does not name is never taken for an answer
  const nc::PeerResult unnamed = host.AuthorityPeer();
  EXPECT_EQ(unnamed.status, nc::HostStatus::kSendFailed);
  EXPECT_EQ(unnamed.peer, 0u);
  g.authorityAnswer = kNegativeStatus;
  EXPECT_EQ(host.AuthorityPeer().status, nc::HostStatus::kSendFailed);
  EXPECT_EQ(g.authorityCalls, kAuthorityAsks + static_cast<int>(kTwo));
}

TEST_F(CombatHostWindows, TheClockIsTheOneHandedInAndTheDefaultNeverRunsBackwards) {
  nc::WindowsHost host = Make();
  EXPECT_EQ(host.NowMs(), kStartMs);
  g_nowMs = kStartMs + 1;
  EXPECT_EQ(host.NowMs(), kStartMs + 1);
  nc::WindowsHost system(&ctx_, kRole);
  const std::uint64_t first = system.NowMs();
  EXPECT_GE(system.NowMs(), first);
  EXPECT_GT(first, 0u);
}

// ---- the core's own records ----

TEST_F(CombatHostWindows, ARecordTheCoreStatesIsWrittenUnderTheTagWithTheRoleAndItsFieldsAtItsLevel) {
  nc::WindowsHost host = Make();
  const nc::LogField fields[] = {{"kind", "veil"}, {"id", "42"}, {"reason", "bad value"}, {"empty", ""}, {"quote", "a\"b\\c"}};
  host.Log(nc::LogRecord{nc::LogLevel::kWarning, "veil_refused", fields});
  host.Log(nc::LogRecord{nc::LogLevel::kDebug, "plain", {}});
  ASSERT_EQ(g_lines.size(), kTwo);
  EXPECT_EQ(g_lines[0].text,
            "[NEVR.COMBAT] veil_refused role=server kind=veil id=42 reason=\"bad value\" empty=\"\" quote=\"a\\\"b\\\\c\"");
  EXPECT_EQ(g_lines[0].level, EchoVR::LogLevel::Warning);
  EXPECT_EQ(g_lines[1].text, "[NEVR.COMBAT] plain role=server");
  EXPECT_EQ(g_lines[1].level, EchoVR::LogLevel::Debug);
}

TEST_F(CombatHostWindows, AControlCharacterInAValueIsWrittenAsAnEscapeSoOneRecordIsOneLine) {
  nc::WindowsHost host = Make();
  const nc::LogField fields[] = {{"text", "a\nb\x7f"}};
  host.Log(nc::LogRecord{nc::LogLevel::kInfo, "event", fields});
  ASSERT_EQ(g_lines.size(), 1u);
  EXPECT_EQ(g_lines[0].text, "[NEVR.COMBAT] event role=server text=\"a\\x0ab\\x7f\"");
}

TEST_F(CombatHostWindows, ALogRecordThatThrowsInTheLoggerNeverLeavesTheEdge) {
  nc::WindowsHost host = Make();
  g_logThrows = true;
  EXPECT_FALSE(Faults([&host] { host.Log(nc::LogRecord{nc::LogLevel::kInfo, "event", {}}); })) << "the logger's exception left Log";
  nc::HostStatus sent = nc::HostStatus::kSendFailed;
  EXPECT_FALSE(Faults([&host, &sent] { sent = host.Send(kPeer, nc::kVeilType, BodyView()); })) << "the exception left Send";
  EXPECT_EQ(sent, nc::HostStatus::kOk);  // its record threw; the send still answers
  EXPECT_FALSE(Faults([&host] { host.Tick(); }));
}

TEST_F(CombatHostWindows, ANullHostContextIsGuardedAndOffersNothing) {
  const NevrGameContext* const none = nullptr;  // not a constant the compiler can see through
  nc::HostStatus listen = nc::HostStatus::kBadArgument;
  EXPECT_FALSE(Faults([none, &listen] {
    nc::WindowsHost host(none, kRole, &TestClock);
    listen = host.Listen(nc::kVeilType, &CoreHandler, nullptr);
  })) << "a null context was dereferenced";
  EXPECT_EQ(listen, nc::HostStatus::kNotOffered);
}

TEST_F(CombatHostWindows, ANullRoleIsWrittenAsUnknown) {
  nc::WindowsHost host(&ctx_, nullptr, &TestClock);
  host.Log(nc::LogRecord{nc::LogLevel::kInfo, "event", {}});
  ASSERT_EQ(g_lines.size(), 1u);
  EXPECT_EQ(g_lines[0].text, "[NEVR.COMBAT] event role=unknown");
}

// ---- the bounds ----

TEST_F(CombatHostWindows, AtMostTenReceivedLinesPerKindPerWindowAndTheNextCarriesTheCountButEveryMessageIsDelivered) {
  nc::WindowsHost host = Make();
  ASSERT_EQ(host.Listen(nc::kVeilType, &CoreHandler, nullptr), nc::HostStatus::kOk);
  ASSERT_EQ(host.Listen(nc::kPointType, &CoreHandler, nullptr), nc::HostStatus::kOk);
  const int total = static_cast<int>(kAdrLinesPerWindow) + kExtraLines;
  for (int i = 0; i < total; ++i) HostDelivers(kFirstListen, kPeer, nc::kVeilType, kBody.data(), kBody.size());
  EXPECT_EQ(g_got.size(), static_cast<std::size_t>(total));  // the log bound drops no message
  EXPECT_EQ(Count("veil received role=server kind=veil"), static_cast<int>(kAdrLinesPerWindow));

  // another kind has a window of its own
  HostDelivers(kSecondListen, kPeer, nc::kPointType, kBody.data(), kBody.size());
  EXPECT_EQ(Count("kind=point"), 1);

  g_nowMs += kAdrWindowMs - 1;  // still inside the window
  HostDelivers(kFirstListen, kPeer, nc::kVeilType, kBody.data(), kBody.size());
  EXPECT_EQ(Count("veil received role=server kind=veil"), static_cast<int>(kAdrLinesPerWindow));

  g_nowMs += 1;  // the window ends
  HostDelivers(kFirstListen, kPeer, nc::kVeilType, kBody.data(), kBody.size());
  EXPECT_EQ(Last().text,
            "[NEVR.COMBAT] veil received role=server kind=veil peer=7 bytes=8 unlogged_before=3");
}

TEST_F(CombatHostWindows, TheLineBoundIsPerPeerAndKindSoOnePeerNeverSpendsAnothersBudget) {
  nc::WindowsHost host = Make();
  ASSERT_EQ(host.Listen(nc::kVeilType, &CoreHandler, nullptr), nc::HostStatus::kOk);
  for (std::uint32_t i = 0; i < kAdrLinesPerWindow + 1; ++i) {
    EXPECT_EQ(host.Send(kPeer, nc::kVeilType, BodyView()), nc::HostStatus::kOk);
  }
  EXPECT_EQ(Count("veil sent"), static_cast<int>(kAdrLinesPerWindow));
  EXPECT_EQ(g.sends.size(), kAdrLinesPerWindow + 1);  // every send went
  // the same pair is spent whichever way the message goes (ADR 0050 section 8: at most 10 per (peer, kind))
  HostDelivers(kFirstListen, kPeer, nc::kVeilType, kBody.data(), kBody.size());
  EXPECT_EQ(Count("veil received"), 0);
  // another peer has a budget of its own
  EXPECT_EQ(host.Send(kOtherPeer, nc::kVeilType, BodyView()), nc::HostStatus::kOk);
  HostDelivers(kFirstListen, kOtherPeer, nc::kVeilType, kBody.data(), kBody.size());
  EXPECT_EQ(Count("veil sent role=server kind=veil peer=9"), 1);
  EXPECT_EQ(Count("veil received role=server kind=veil peer=9"), 1);
}

TEST_F(CombatHostWindows, AThirdWindowCarriesNoCountFromTheFirstTwo) {
  nc::WindowsHost host = Make();
  ASSERT_EQ(host.Listen(nc::kVeilType, &CoreHandler, nullptr), nc::HostStatus::kOk);
  const int total = static_cast<int>(kAdrLinesPerWindow) + kExtraLines;
  for (int i = 0; i < total; ++i) HostDelivers(kFirstListen, kPeer, nc::kVeilType, kBody.data(), kBody.size());
  g_nowMs += kAdrWindowMs;
  HostDelivers(kFirstListen, kPeer, nc::kVeilType, kBody.data(), kBody.size());
  EXPECT_NE(Last().text.find("unlogged_before=2"), std::string::npos) << Last().text;
  g_nowMs += kAdrWindowMs;
  HostDelivers(kFirstListen, kPeer, nc::kVeilType, kBody.data(), kBody.size());
  EXPECT_NE(Last().text.find("unlogged_before=0"), std::string::npos) << Last().text;
}

TEST_F(CombatHostWindows, ThePeerKindLimiterForgetsTheLeastRecentlyUsedPairWhenItIsFull) {
  nc::PeerKindLimiter limiter;
  std::uint64_t unlogged = 0;
  std::uint64_t now = kStartMs;
  for (std::uint64_t peer = 0; peer < nc::kLogLimiterEntries; ++peer) EXPECT_TRUE(limiter.Take(peer, 0, ++now, &unlogged));
  // peer 0 is the most recent and has spent its window; peer 1 is now the least recent
  ++now;
  for (std::uint32_t i = 1; i < kAdrLinesPerWindow; ++i) EXPECT_TRUE(limiter.Take(0, 0, now, &unlogged));
  EXPECT_FALSE(limiter.Take(0, 0, now, &unlogged));
  ++now;
  EXPECT_TRUE(limiter.Take(nc::kLogLimiterEntries + 1, 0, now, &unlogged));  // a new pair replaces peer 1
  EXPECT_FALSE(limiter.Take(0, 0, now, &unlogged)) << "the spent pair was forgotten";
  // a different kind of the same peer is a pair of its own
  EXPECT_TRUE(limiter.Take(0, 1, now, &unlogged));
}

TEST_F(CombatHostWindows, RefusalWarningsAreBoundedAndTheNextCarriesTheCount) {
  nc::WindowsHost host = Make();
  const std::vector<std::uint8_t> overBound(kAdrMaxBody + 1, 'x');
  const nc::Bytes big(overBound.data(), overBound.size());
  const int total = static_cast<int>(kAdrLinesPerWindow) + kExtraLines;
  for (int i = 0; i < total; ++i) EXPECT_EQ(host.Send(kPeer, nc::kVeilType, big), nc::HostStatus::kBadArgument);
  EXPECT_EQ(Count("message refused"), static_cast<int>(kAdrLinesPerWindow));
  g_nowMs += kAdrWindowMs;
  EXPECT_EQ(host.Send(kPeer, nc::kVeilType, big), nc::HostStatus::kBadArgument);
  EXPECT_EQ(Last().text,
            "[NEVR.COMBAT] message refused role=server kind=veil peer=7 bytes=1008 reason=oversize suppressed=2");
}

TEST_F(CombatHostWindows, NotBoundWarningsAreBounded) {
  nc::WindowsHost host = Make();
  const int total = static_cast<int>(kAdrLinesPerWindow) + kExtraLines;
  for (int i = 0; i < total; ++i) EXPECT_EQ(host.Listen(0, &CoreHandler, nullptr), nc::HostStatus::kBadArgument);
  EXPECT_EQ(Count("combat broadcast not bound"), static_cast<int>(kAdrLinesPerWindow));
}

TEST_F(CombatHostWindows, ATypeThatIsNoneOfTheFifteenHasALineBudgetOfItsOwn) {
  nc::WindowsHost host = Make();
  ASSERT_EQ(host.Listen(nc::kItemUseType, &CoreHandler, nullptr), nc::HostStatus::kOk);
  ASSERT_EQ(host.Listen(kUnknownType, &CoreHandler, nullptr), nc::HostStatus::kOk);
  for (std::uint32_t i = 0; i < kAdrLinesPerWindow + 1; ++i) {
    HostDelivers(kFirstListen, kPeer, nc::kItemUseType, kBody.data(), kBody.size());
  }
  EXPECT_EQ(Count("kind=item_use"), static_cast<int>(kAdrLinesPerWindow));
  HostDelivers(kSecondListen, kPeer, kUnknownType, kBody.data(), kBody.size());
  EXPECT_EQ(Count("kind=unknown"), 1);
}

TEST_F(CombatHostWindows, ALongRecordIsCutAtTheLineBufferNotOverrunIt) {
  nc::WindowsHost host = Make();
  const std::string longValue(nc::kLineBytes * kTwo, 'a');
  const nc::LogField fields[] = {{"text", longValue}};
  host.Log(nc::LogRecord{nc::LogLevel::kInfo, "event", fields});
  ASSERT_EQ(g_lines.size(), 1u);
  EXPECT_EQ(g_lines[0].text.size(), nc::kLineBytes - 1);  // the buffer's last byte is the terminator
  EXPECT_EQ(g_lines[0].text.rfind("[NEVR.COMBAT] event role=server text=", 0), 0u);
}

TEST_F(CombatHostWindows, TwoPendingListensAreEachAskedAgainOnlyUntilTheyAreBound) {
  g.listenAnswerByType[nc::kVeilType] = NEVR_BROADCAST_NOT_READY;
  g.listenAnswerByType[nc::kPointType] = NEVR_BROADCAST_NOT_READY;
  nc::WindowsHost host = Make();
  EXPECT_EQ(host.Listen(nc::kVeilType, &CoreHandler, nullptr), nc::HostStatus::kNotReady);
  EXPECT_EQ(host.Listen(nc::kPointType, &CoreHandler, nullptr), nc::HostStatus::kNotReady);
  g.listenAnswerByType[nc::kVeilType] = NEVR_BROADCAST_OK;
  host.Tick();  // veil is bound now, point is asked again
  host.Tick();
  host.Tick();
  int veilAsks = 0;
  int pointAsks = 0;
  for (const ListenCall& call : g.listens) {
    if (call.type == nc::kVeilType) ++veilAsks;
    if (call.type == nc::kPointType) ++pointAsks;
  }
  EXPECT_EQ(veilAsks, static_cast<int>(kTwo));  // its first listen and the retry that bound it
  EXPECT_EQ(pointAsks, static_cast<int>(kThree + 1));  // the first and three Ticks
}

TEST_F(CombatHostWindows, ASecondListenForATypeStillPendingIsADuplicateAndTheHostIsNotAsked) {
  g.listenAnswer = NEVR_BROADCAST_NOT_READY;
  nc::WindowsHost host = Make();
  EXPECT_EQ(host.Listen(nc::kVeilType, &CoreHandler, nullptr), nc::HostStatus::kNotReady);
  EXPECT_EQ(host.Listen(nc::kVeilType, &CoreHandler, nullptr), nc::HostStatus::kDuplicateType);
  EXPECT_EQ(g.listens.size(), 1u);
}

TEST_F(CombatHostWindows, AHostDeliveryToANullOrAFreedRegistrationDoesNothing) {
  g.listenAnswer = NEVR_BROADCAST_NOT_OFFERED;
  nc::WindowsHost host = Make();
  EXPECT_EQ(host.Listen(nc::kVeilType, &CoreHandler, nullptr), nc::HostStatus::kNotOffered);  // its slot is freed
  ASSERT_EQ(g.listens.size(), 1u);
  EXPECT_FALSE(Faults([] { g.listens[0].handler(nullptr, kPeer, nc::kVeilType, kBody.data(), kBody.size()); })) << "a null user pointer";
  EXPECT_FALSE(Faults([] { g.listens[0].handler(g.listens[0].user, kPeer, nc::kVeilType, kBody.data(), kBody.size()); }))
      << "a freed registration";
  EXPECT_TRUE(g_got.empty());
  EXPECT_EQ(Count("veil received"), 0);
}

TEST_F(CombatHostWindows, EachFinalStatusStatesItsOwnConsequence) {
  struct Case {
    std::int32_t answer;
    const char* consequence;
  };
  const Case cases[] = {
      {NEVR_BROADCAST_NOT_OFFERED,
       "consequence=\"the host does not offer broadcast listens in this role: this listener is never bound and its messages are never received\""},
      {NEVR_BROADCAST_BAD_ARGUMENT,
       "consequence=\"the listener was refused as given (a zero type, a null handler or no free registration): it is never bound\""},
      {NEVR_BROADCAST_RESERVED_TYPE,
       "consequence=\"the type is one the host keeps for its own messages: this listener is never bound\""},
      {NEVR_BROADCAST_DUPLICATE_TYPE,
       "consequence=\"another handler already listens for this type: this listener is never bound\""},
      {NEVR_BROADCAST_SEND_FAILED,
       "consequence=\"the host answered a status the edge does not retry: this listener is never bound\""},
  };
  for (const Case& c : cases) {
    SetUp();
    g.listenAnswer = c.answer;
    nc::WindowsHost host = Make();
    host.Listen(nc::kVeilType, &CoreHandler, nullptr);
    ASSERT_EQ(g_lines.size(), 1u) << c.answer;
    EXPECT_NE(g_lines[0].text.find(c.consequence), std::string::npos) << g_lines[0].text;
  }
}

TEST_F(CombatHostWindows, AStatusTheAbiDoesNotNameKeepsItsRawNumberInTheWarning) {
  g.listenAnswer = kOutOfRangeStatus;
  nc::WindowsHost host = Make();
  EXPECT_EQ(host.Listen(nc::kVeilType, &CoreHandler, nullptr), nc::HostStatus::kSendFailed);
  ASSERT_EQ(g_lines.size(), 1u);
  EXPECT_NE(g_lines[0].text.find("status=send_failed code=99 "), std::string::npos) << g_lines[0].text;
}

TEST_F(CombatHostWindows, ALaterRegistrationAnnouncesTheBoundCountAgain) {
  nc::WindowsHost host = Make();
  ASSERT_EQ(host.Listen(nc::kVeilType, &CoreHandler, nullptr), nc::HostStatus::kOk);
  host.Tick();
  EXPECT_EQ(Last().text, "[NEVR.COMBAT] combat broadcast bound role=server listeners=1");
  ASSERT_EQ(host.Listen(nc::kPointType, &CoreHandler, nullptr), nc::HostStatus::kOk);  // bound at once
  host.Tick();
  EXPECT_EQ(Last().text, "[NEVR.COMBAT] combat broadcast bound role=server listeners=2");
  g.listenAnswerByType[nc::kTeleportType] = NEVR_BROADCAST_NOT_READY;
  ASSERT_EQ(host.Listen(nc::kTeleportType, &CoreHandler, nullptr), nc::HostStatus::kNotReady);  // bound later
  host.Tick();
  EXPECT_EQ(Count("combat broadcast bound"), static_cast<int>(kTwo));  // not while one is pending
  g.listenAnswerByType.clear();
  host.Tick();
  EXPECT_EQ(Last().text, "[NEVR.COMBAT] combat broadcast bound role=server listeners=3");
}

TEST_F(CombatHostWindows, ARefusalAndANotBoundWarningDoNotShareAWindow) {
  nc::WindowsHost host = Make();
  const std::vector<std::uint8_t> overBound(kAdrMaxBody + 1, 'x');
  const nc::Bytes big(overBound.data(), overBound.size());
  for (std::uint32_t i = 0; i < kAdrLinesPerWindow; ++i) host.Listen(0, &CoreHandler, nullptr);  // spends the not-bound window
  EXPECT_EQ(host.Send(kPeer, nc::kVeilType, big), nc::HostStatus::kBadArgument);
  EXPECT_EQ(Count("message refused"), 1);
  SetUp();
  nc::WindowsHost other = Make();
  for (std::uint32_t i = 0; i < kAdrLinesPerWindow; ++i) other.Send(kPeer, nc::kVeilType, big);  // spends the refusal window
  other.Listen(0, &CoreHandler, nullptr);
  EXPECT_EQ(Count("combat broadcast not bound"), 1);
}

TEST_F(CombatHostWindows, ATypeWithALeadingZeroIsWrittenInSixteenDigits) {
  g.listenAnswer = NEVR_BROADCAST_NOT_OFFERED;
  nc::WindowsHost host = Make();
  host.Listen(kLeadingZeroType, &CoreHandler, nullptr);
  ASSERT_EQ(g_lines.size(), 1u);
  EXPECT_NE(g_lines[0].text.find("type=0x0123456789abcdef "), std::string::npos) << g_lines[0].text;
}

TEST_F(CombatHostWindows, AnEqualsSignInAValueIsQuoted) {
  nc::WindowsHost host = Make();
  const nc::LogField fields[] = {{"text", "a=b"}};
  host.Log(nc::LogRecord{nc::LogLevel::kInfo, "event", fields});
  ASSERT_EQ(g_lines.size(), 1u);
  EXPECT_EQ(g_lines[0].text, "[NEVR.COMBAT] event role=server text=\"a=b\"");
}

TEST_F(CombatHostWindows, AListenThatStaysNotReadyIsWarnedOnceAfterAMinuteAndKeepsBeingAsked) {
  g.listenAnswer = NEVR_BROADCAST_NOT_READY;
  nc::WindowsHost host = Make();
  EXPECT_EQ(host.Listen(nc::kVeilType, &CoreHandler, nullptr), nc::HostStatus::kNotReady);
  g_nowMs += kAdrPendingWarnMs - 1;
  host.Tick();
  EXPECT_EQ(Count("combat broadcast still pending"), 0);
  g_nowMs += 1;
  host.Tick();
  ASSERT_EQ(Count("combat broadcast still pending"), 1);
  EXPECT_NE(Last().text.find("role=server listeners=1 waited_ms=60000 consequence=\"the host keeps answering not ready"),
            std::string::npos) << Last().text;
  EXPECT_EQ(Last().level, EchoVR::LogLevel::Warning);
  const std::size_t asks = g.listens.size();
  host.Tick();
  EXPECT_EQ(Count("combat broadcast still pending"), 1);  // once
  EXPECT_EQ(g.listens.size(), asks + 1);                  // and it still asks
  // bound, then a new wait is warned again
  g.listenAnswer = NEVR_BROADCAST_OK;
  host.Tick();
  g.listenAnswer = NEVR_BROADCAST_NOT_READY;
  EXPECT_EQ(host.Listen(kThirdType, &CoreHandler, nullptr), nc::HostStatus::kNotReady);
  g_nowMs += kAdrPendingWarnMs;
  host.Tick();
  EXPECT_EQ(Count("combat broadcast still pending"), static_cast<int>(kTwo));
}

TEST_F(CombatHostWindows, ARetriedListenThatTurnsFinalIsNeverAskedAgainWhateverTheStatus) {
  struct Case {
    std::int32_t answer;
    const char* name;
  };
  const Case cases[] = {{NEVR_BROADCAST_NOT_OFFERED, "not_offered"},
                        {NEVR_BROADCAST_SEND_FAILED, "send_failed"},
                        {NEVR_BROADCAST_RESERVED_TYPE, "reserved_type"},
                        {NEVR_BROADCAST_DUPLICATE_TYPE, "duplicate_type"},
                        {NEVR_BROADCAST_BAD_ARGUMENT, "bad_argument"}};
  for (const Case& c : cases) {
    SetUp();
    g.listenAnswer = NEVR_BROADCAST_NOT_READY;
    nc::WindowsHost host = Make();
    EXPECT_EQ(host.Listen(nc::kVeilType, &CoreHandler, nullptr), nc::HostStatus::kNotReady) << c.name;
    g.listenAnswer = c.answer;
    host.Tick();
    host.Tick();
    host.Tick();
    EXPECT_EQ(g.listens.size(), kTwo) << c.name;  // the first answer and the one retry that turned final
    ASSERT_EQ(Count("combat broadcast not bound"), 1) << c.name;
    EXPECT_NE(First("combat broadcast not bound")->text.find(std::string("status=") + c.name + " "), std::string::npos) << c.name;
    g.listenAnswer = NEVR_BROADCAST_OK;
    EXPECT_EQ(host.Listen(nc::kVeilType, &CoreHandler, nullptr), nc::HostStatus::kOk) << c.name;  // its slot was freed
  }
}

TEST_F(CombatHostWindows, TheNotBoundWarningCarriesTheCountOfTheOnesItDidNotWrite) {
  nc::WindowsHost host = Make();
  const int total = static_cast<int>(kAdrLinesPerWindow) + kExtraLines;
  for (int i = 0; i < total; ++i) host.Listen(0, &CoreHandler, nullptr);
  g_nowMs += kAdrWindowMs;
  host.Listen(0, &CoreHandler, nullptr);
  EXPECT_NE(Last().text.find(" suppressed=2 "), std::string::npos) << Last().text;
}

TEST_F(CombatHostWindows, AnEvictedSpentPairLeavesTheNewPairAFullBudget) {
  nc::PeerKindLimiter limiter;
  std::uint64_t unlogged = 0;
  std::uint64_t now = kStartMs;
  for (std::uint32_t i = 0; i < kAdrLinesPerWindow; ++i) EXPECT_TRUE(limiter.Take(0, 0, now, &unlogged));  // peer 0 spends its window
  EXPECT_FALSE(limiter.Take(0, 0, now, &unlogged));
  for (std::uint64_t peer = 1; peer < nc::kLogLimiterEntries; ++peer) EXPECT_TRUE(limiter.Take(peer, 0, ++now, &unlogged));
  // the table is full and peer 0 is the least recently used: a new pair replaces it and starts with the whole budget
  const std::uint64_t fresh = nc::kLogLimiterEntries + 1;
  ++now;
  for (std::uint32_t i = 0; i < kAdrLinesPerWindow; ++i) EXPECT_TRUE(limiter.Take(fresh, 0, now, &unlogged)) << i;
  EXPECT_FALSE(limiter.Take(fresh, 0, now, &unlogged));
}

TEST_F(CombatHostWindows, TheLimiterHoldsEveryKindOfEveryPeerTheHostCanHold) {
  EXPECT_EQ(nc::kMaxLoggedPeers, kAdrLoggedPeers);
  EXPECT_EQ(nc::kLogLimiterEntries, kAdrMessageTypes * kAdrLoggedPeers);
}

TEST_F(CombatHostWindows, ThePendingWaitIsMeasuredFromTheFirstPendingListenNotTheLatest) {
  g.listenAnswer = NEVR_BROADCAST_NOT_READY;
  nc::WindowsHost host = Make();
  EXPECT_EQ(host.Listen(nc::kVeilType, &CoreHandler, nullptr), nc::HostStatus::kNotReady);
  g_nowMs += kHalfWait;
  EXPECT_EQ(host.Listen(nc::kPointType, &CoreHandler, nullptr), nc::HostStatus::kNotReady);
  g_nowMs += kHalfWait;
  host.Tick();
  ASSERT_EQ(Count("combat broadcast still pending"), 1) << "the wait began with the first listen";
  EXPECT_NE(Last().text.find("listeners=2 waited_ms=60000 "), std::string::npos) << Last().text;
}

TEST_F(CombatHostWindows, AnUnknownTypeNeverSpendsTheBudgetOfTheLastKind) {
  nc::WindowsHost host = Make();
  ASSERT_EQ(host.Listen(nc::kOverchargeUnlinkType, &CoreHandler, nullptr), nc::HostStatus::kOk);
  ASSERT_EQ(host.Listen(kUnknownType, &CoreHandler, nullptr), nc::HostStatus::kOk);
  for (std::uint32_t i = 0; i < kAdrLinesPerWindow; ++i) {
    HostDelivers(kFirstListen, kPeer, nc::kOverchargeUnlinkType, kBody.data(), kBody.size());
  }
  HostDelivers(kSecondListen, kPeer, kUnknownType, kBody.data(), kBody.size());
  EXPECT_EQ(Count("unknown received"), 1);
}

TEST_F(CombatHostWindows, EveryKindWritesItsSentAndReceivedEventWhole) {
  nc::WindowsHost host = Make();
  std::size_t listen = 0;
  for (const ExpectedKind& expected : kExpectedKinds) {
    ASSERT_EQ(host.Listen(expected.type, &CoreHandler, nullptr), nc::HostStatus::kOk) << expected.name;
    HostDelivers(listen++, kPeer, expected.type, kBody.data(), kBody.size());
    EXPECT_EQ(Last().text, std::string("[NEVR.COMBAT] ") + expected.name + " received role=server kind=" + expected.name +
                               " peer=7 bytes=8 unlogged_before=0");
    EXPECT_EQ(host.Send(kPeer, expected.type, BodyView()), nc::HostStatus::kOk) << expected.name;
    EXPECT_EQ(Last().text, std::string("[NEVR.COMBAT] ") + expected.name + " sent role=server kind=" + expected.name +
                               " peer=7 bytes=8 unlogged_before=0");
  }
}

TEST_F(CombatHostWindows, AValueOfOnlyADoubleQuoteIsQuotedAndEscaped) {
  nc::WindowsHost host = Make();
  const nc::LogField fields[] = {{"text", "\""}};
  host.Log(nc::LogRecord{nc::LogLevel::kInfo, "event", fields});
  ASSERT_EQ(g_lines.size(), 1u);
  EXPECT_EQ(g_lines[0].text, "[NEVR.COMBAT] event role=server text=\"\\\"\"");  // text="\"" : quoted, and the quote has a backslash
}

TEST_F(CombatHostWindows, AValueOfOnlyADeleteCharacterOrOnlyABackslashIsQuoted) {
  nc::WindowsHost host = Make();
  const nc::LogField del[] = {{"text", "\x7f"}};
  const nc::LogField backslash[] = {{"text", "\\"}};
  host.Log(nc::LogRecord{nc::LogLevel::kInfo, "event", del});
  host.Log(nc::LogRecord{nc::LogLevel::kInfo, "event", backslash});
  ASSERT_EQ(g_lines.size(), kTwo);
  EXPECT_EQ(g_lines[0].text, "[NEVR.COMBAT] event role=server text=\"\\x7f\"");
  EXPECT_EQ(g_lines[1].text, "[NEVR.COMBAT] event role=server text=\"\\\\\"");
}

TEST_F(CombatHostWindows, AnIdleTickWithNothingRegisteredOrNothingPendingDoesNothing) {
  nc::WindowsHost host = Make();
  host.Tick();
  EXPECT_TRUE(g_lines.empty());
  EXPECT_TRUE(g.listens.empty());
  ASSERT_EQ(host.Listen(nc::kVeilType, &CoreHandler, nullptr), nc::HostStatus::kOk);
  host.Tick();
  const std::size_t lines = g_lines.size();
  for (int i = 0; i < kIdleTicks; ++i) host.Tick();
  EXPECT_EQ(g_lines.size(), lines);
  EXPECT_EQ(g.listens.size(), 1u);
  EXPECT_EQ(g.sends.size(), 0u);
  EXPECT_EQ(g.authorityCalls, 0);
}

}  // namespace
