// Tests for runtime/ext/plugin_broadcast.cpp (plugin API v10): the host's side of the three broadcast calls a plugin's context
// points at. peer_dispatch_rules_test.cpp holds the handler table and peer_message_test.cpp the typed-message half; this holds
// what the plugin-facing wiring DECIDES with them: which NevrBroadcastStatus each answer becomes, that a handler a plugin
// registers through nevr::BroadcastListen is the one a delivered typed message reaches, one handler per type, a plugin's
// handlers removed at its end and no other plugin's, that the calls never throw across the C ABI, and the records it writes.
//
// The SDK body limit equals the host's typed-body limit: peer_dispatch_rules_test.cpp (static_assert on
// nevr::kBroadcastMaxBody == kMaxTypedBodyBytes), not repeated here.
#include "runtime/ext/plugin_broadcast.h"

#include <winsock2.h>  // before windows.h: core/logging.h pulls it in
#include <windows.h>

#include <gtest/gtest.h>

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <new>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "abi/echovr.h"
#include "abi/echovr_functions.h"
#include "combat/combat_host_windows.h"
#include "core/logging.h"
#include "nevr/broadcast.h"
#include "nevr/plugin_interface.h"
#include "runtime/compat/peer_dispatch_rules.h"
#include "runtime/compat/peer_message.h"
#include "runtime/compat/peer_message_rules.h"
#include "runtime/compat/peer_message_targets.h"
#include "runtime/lifecycle/cli.h"
#include "runtime/lifecycle/config.h"

// The two process globals the typed-message half reads (their definitions live in lifecycle/cli.cpp and lifecycle/config.cpp).
BOOL g_isServer = FALSE;
PVOID g_pGame = nullptr;

namespace nevr_combat {
std::vector<std::string> ServerFeatures() { return {}; }
}  // namespace nevr_combat

namespace pm = nevr_peer_message;
namespace host = nevr_plugin_broadcast;

// A global operator new that fails one chosen allocation, so a call's exception path runs for real: the host's calls allocate
// (the handler table's owner string, the typed Envelope, the log line's id), and an allocation is the one exception they can raise.
namespace {
constexpr int kNotArmed = -1;
std::atomic<int> g_allocationsBeforeFailure{kNotArmed};
}  // namespace

// Not inlined: GCC would see free() in the callers of the replaced delete and call it a mismatch with new (-Werror=mismatched-new-delete).
[[gnu::noinline]] void* operator new(std::size_t size) {
  if (g_allocationsBeforeFailure.load() >= 0 && g_allocationsBeforeFailure.fetch_sub(1) == 0) throw std::bad_alloc();
  if (void* memory = std::malloc(size != 0 ? size : 1)) return memory;
  throw std::bad_alloc();
}
[[gnu::noinline]] void operator delete(void* memory) noexcept { std::free(memory); }
[[gnu::noinline]] void operator delete(void* memory, std::size_t) noexcept { std::free(memory); }

namespace {

constexpr pm::Targets kT = pm::kPcTargets;
constexpr std::uint64_t kTypeA = 0x5107E57000000011ULL;  // a type that is none of the host's own
constexpr std::uint64_t kTypeB = 0x5107E57000000012ULL;
constexpr std::uint64_t kTypeC = 0x5107E57000000013ULL;
constexpr std::uint64_t kTypeD = 0x5107E57000000014ULL;
constexpr std::uint64_t kPeerA = 11;
constexpr std::uint64_t kPeerOther = 77;
constexpr std::uint64_t kPollUs = 250000;  // the typed-message half's own step (peer_message.cpp)
constexpr std::size_t kContextBytes = 0x9000;
constexpr std::size_t kNetGameBytes = 0x3000;
constexpr std::size_t kBroadcasterBytes = 64;
constexpr std::uint16_t kListenOk = 7;
constexpr char kBody[] = {'a', 'b', '\0', 'c', 'd'};  // binary: a NUL inside, so a body is bytes and not text
constexpr std::size_t kBodyBytes = sizeof(kBody);
constexpr int kTypeHexDigits = 16;
constexpr int kHexPrefixBytes = 2;  // "0x"
constexpr std::size_t kTwoRemoved = 2;
constexpr std::size_t kListenCalls = 7;  // the calls EachListenWritesOneInfoRecordWithItsResult makes
constexpr char kAlpha[] = "alpha";
constexpr char kBeta[] = "beta";
constexpr char kAlphaTwo[] = "alpha2";
constexpr char kLongId[] = "a_plugin_with_a_long_id";  // longer than a std::string holds inline, so the host allocates for it

// What the fake broadcaster and the fake handlers saw.
struct Sent {
  std::uint64_t symbol = 0;
  std::uint64_t peer = 0;
  std::string bytes;
};
std::vector<Sent> g_sent;
bool g_sendThrows = false;  // the fake broadcaster throws instead of sending
std::vector<std::string> g_lines;
std::vector<EchoVR::LogLevel> g_levels;  // the level of each line in g_lines
std::uint64_t g_listenSymbol = 0;
void* g_proxyFunc = nullptr;

struct HandlerCall {
  void* user = nullptr;
  std::uint64_t sender = 0;
  std::uint64_t type = 0;
  std::string body;
};
std::vector<HandlerCall> g_calls;
int g_alphaToken = 0;
int g_betaToken = 0;

void RecordCall(void* user, std::uint64_t sender, std::uint64_t type, const void* body, std::uint64_t size) {
  g_calls.push_back({user, sender, type, std::string(static_cast<const char*>(body), static_cast<std::size_t>(size))});
}

UINT16 FakeListen(EchoVR::Broadcaster*, EchoVR::SymbolId id, BOOL, VOID* px, BOOL) {
  g_listenSymbol = static_cast<std::uint64_t>(id);
  g_proxyFunc = px != nullptr ? static_cast<EchoVR::DelegateProxy*>(px)->proxyFunc : nullptr;
  return kListenOk;
}

INT32 FakeSend(EchoVR::Broadcaster*, EchoVR::SymbolId id, INT32, VOID* item, UINT64 size, VOID*, UINT64, EchoVR::Peer peer,
               UINT64, FLOAT, EchoVR::SymbolId) {
  if (g_sendThrows) throw std::runtime_error("the broadcaster threw");
  Sent s;
  s.symbol = static_cast<std::uint64_t>(id);
  s.peer = peer;
  s.bytes.assign(static_cast<const char*>(item), static_cast<std::size_t>(size));
  g_sent.push_back(std::move(s));
  return 1;
}

VOID CaptureLog(EchoVR::LogLevel level, const CHAR* message) {
  g_lines.push_back(message);
  g_levels.push_back(level);
}

using ListenerFn = void (*)(void*, void*, const void*, std::uint64_t, std::uint64_t, std::uint64_t);

std::string TypeText(std::uint64_t type) {
  char text[kHexPrefixBytes + kTypeHexDigits + 1] = {};
  std::snprintf(text, sizeof(text), "0x%016llx", static_cast<unsigned long long>(type));
  return text;
}

// The context the host builds for one plugin: the three fields Offer sets, the plugin's id, and the full size.
NevrGameContext ContextOf(const char* pluginId) {
  NevrGameContext ctx = {};
  ctx.ctx_size = sizeof(NevrGameContext);
  ctx.plugin_id = pluginId;
  host::Offer(ctx);
  return ctx;
}

// The next allocation fails while this is alive.
struct FailNextAllocation {
  FailNextAllocation() { g_allocationsBeforeFailure.store(0); }
  ~FailNextAllocation() { g_allocationsBeforeFailure.store(kNotArmed); }
};

class PluginBroadcast : public ::testing::Test {
 protected:
  void SetUp() override {
    pm::ResetForTest();
    g_sent.clear();
    g_sendThrows = false;
    g_lines.clear();
  g_levels.clear();
    g_levels.clear();
    g_calls.clear();
    g_listenSymbol = 0;
    g_proxyFunc = nullptr;
    g_isServer = FALSE;
    context_.assign(kContextBytes, 0);
    netGame_.assign(kNetGameBytes, 0);
    broadcaster_.assign(kBroadcasterBytes, 0);
    flagWord_ = 0;
    Write(context_.data(), kT.contextNetGame, netGame_.data());
    Write(netGame_.data(), kT.netGameBroadcaster, broadcaster_.data());
    Write(netGame_.data(), kT.netGameFlags, &flagWord_);
    g_pGame = context_.data();
    savedListen_ = EchoVR::BroadcasterListen;
    savedSend_ = EchoVR::BroadcasterSend;
    EchoVR::BroadcasterListen = &FakeListen;
    EchoVR::BroadcasterSend = &FakeSend;
    SetBootLogSink(&CaptureLog);
  }
  void TearDown() override {
    SetBootLogSink(nullptr);
    EchoVR::BroadcasterListen = savedListen_;
    EchoVR::BroadcasterSend = savedSend_;
    g_pGame = nullptr;
    g_isServer = FALSE;
    for (const char* owner : {kAlpha, kBeta, kAlphaTwo, kLongId, nevr_combat::kCombatPluginId}) {
      pm::Dispatch().RemoveOwner(owner);  // the table is the process's
    }
    pm::ResetForTest();
  }

  static void Write(void* base, std::size_t offset, const void* pointer) {
    std::memcpy(static_cast<std::uint8_t*>(base) + offset, &pointer, sizeof(pointer));
  }

  // A server whose match holds kPeerA: the role that has a net game and a broadcaster with no authority image.
  void BecomeServer() {
    g_isServer = TRUE;
    match_.valid = true;
    match_.session = "session";
    match_.peers = {kPeerA};
    pm::SetMatchViewSource([this] { return match_; });
  }

  std::vector<std::uint8_t> context_, netGame_, broadcaster_;
  std::uint64_t flagWord_ = 0;
  pm::MatchView match_;
  EchoVR::BroadcasterListenFunc* savedListen_ = nullptr;
  EchoVR::BroadcasterSendFunc* savedSend_ = nullptr;
};

}  // namespace

// --- the status each answer becomes ---

TEST(PluginBroadcastStatus, EveryRegisterResultMapsToItsStatus) {
  EXPECT_EQ(host::StatusOf(pm::RegisterResult::kOk), NEVR_BROADCAST_OK);
  EXPECT_EQ(host::StatusOf(pm::RegisterResult::kEmptyOwner), NEVR_BROADCAST_BAD_ARGUMENT);
  EXPECT_EQ(host::StatusOf(pm::RegisterResult::kZeroType), NEVR_BROADCAST_BAD_ARGUMENT);
  EXPECT_EQ(host::StatusOf(pm::RegisterResult::kNullHandler), NEVR_BROADCAST_BAD_ARGUMENT);
  EXPECT_EQ(host::StatusOf(pm::RegisterResult::kReservedType), NEVR_BROADCAST_RESERVED_TYPE);
  EXPECT_EQ(host::StatusOf(pm::RegisterResult::kDuplicateType), NEVR_BROADCAST_DUPLICATE_TYPE);
}

TEST(PluginBroadcastStatus, TheMappingIsOneToOneExceptTheThreeArgumentRefusals) {
  // Back: a status other than BAD_ARGUMENT names exactly one registration result, and BAD_ARGUMENT the three about arguments.
  const pm::RegisterResult all[] = {pm::RegisterResult::kOk,          pm::RegisterResult::kEmptyOwner,
                                    pm::RegisterResult::kZeroType,    pm::RegisterResult::kNullHandler,
                                    pm::RegisterResult::kReservedType, pm::RegisterResult::kDuplicateType};
  const int32_t statuses[] = {NEVR_BROADCAST_OK, NEVR_BROADCAST_BAD_ARGUMENT, NEVR_BROADCAST_RESERVED_TYPE,
                              NEVR_BROADCAST_DUPLICATE_TYPE};
  constexpr int kBadArgumentResults = 3;
  for (const int32_t status : statuses) {
    int n = 0;
    for (const pm::RegisterResult r : all) n += host::StatusOf(r) == status ? 1 : 0;
    EXPECT_EQ(n, status == NEVR_BROADCAST_BAD_ARGUMENT ? kBadArgumentResults : 1) << "status " << status;
  }
}

TEST(PluginBroadcastStatus, EverySendStatusMapsToItsStatus) {
  EXPECT_EQ(host::StatusOf(pm::SendStatus::kOk), NEVR_BROADCAST_OK);
  EXPECT_EQ(host::StatusOf(pm::SendStatus::kNotReady), NEVR_BROADCAST_NOT_READY);
  EXPECT_EQ(host::StatusOf(pm::SendStatus::kBadArgument), NEVR_BROADCAST_BAD_ARGUMENT);
  EXPECT_EQ(host::StatusOf(pm::SendStatus::kReservedType), NEVR_BROADCAST_RESERVED_TYPE);
  EXPECT_EQ(host::StatusOf(pm::SendStatus::kSendFailed), NEVR_BROADCAST_SEND_FAILED);
  EXPECT_EQ(host::StatusOf(pm::SendStatus::kNotOffered), NEVR_BROADCAST_NOT_OFFERED);
}

// --- the context ---

TEST(PluginBroadcastContext, OfferSetsTheThreeFieldsAndLeavesTheRestAlone) {
  NevrGameContext ctx = {};
  ctx.ctx_size = sizeof(NevrGameContext);
  ctx.plugin_id = kAlpha;

  host::Offer(ctx);

  EXPECT_EQ(ctx.broadcast_listen, &host::HostBroadcastListen);
  EXPECT_EQ(ctx.broadcast_send, &host::HostBroadcastSend);
  EXPECT_EQ(ctx.broadcast_authority_peer, &host::HostBroadcastAuthorityPeer);
  EXPECT_EQ(ctx.ctx_size, sizeof(NevrGameContext)) << "the size a plugin checks is the caller's";
  EXPECT_STREQ(ctx.plugin_id, kAlpha);
  EXPECT_EQ(ctx.register_resources, nullptr);
}

// --- listen ---

TEST_F(PluginBroadcast, AHandlerRegisteredThroughTheSdkWrapperGetsADeliveredMessage) {
  const NevrGameContext ctx = ContextOf(kAlpha);

  ASSERT_EQ(nevr::BroadcastListen(&ctx, kTypeA, RecordCall, &g_alphaToken), NEVR_BROADCAST_OK);

  EXPECT_EQ(pm::Dispatch().OwnerOf(kTypeA), kAlpha);
  EXPECT_EQ(pm::Dispatch().Deliver(kTypeA, kPeerA, kBody, kBodyBytes), pm::DeliverResult::kDelivered);
  ASSERT_EQ(g_calls.size(), 1U);
  EXPECT_EQ(g_calls[0].user, &g_alphaToken);
  EXPECT_EQ(g_calls[0].sender, kPeerA);
  EXPECT_EQ(g_calls[0].type, kTypeA);
  EXPECT_EQ(g_calls[0].body, std::string(kBody, kBodyBytes));
}

TEST_F(PluginBroadcast, AMessageTheListenerAdmitsReachesThePluginsHandler) {
  BecomeServer();
  const NevrGameContext ctx = ContextOf(kAlpha);
  ASSERT_EQ(nevr::BroadcastListen(&ctx, kTypeA, RecordCall, &g_alphaToken), NEVR_BROADCAST_OK);
  pm::Poll(kPollUs);  // registers the listener on the fake broadcaster
  ASSERT_NE(g_proxyFunc, nullptr) << "the typed-message half registered no listener";
  const std::string envelope = pm::EncodeTyped(kTypeA, std::string_view(kBody, kBodyBytes));
  ASSERT_FALSE(envelope.empty());

  reinterpret_cast<ListenerFn>(g_proxyFunc)(nullptr, nullptr, envelope.data(), envelope.size(), 0, kPeerA);

  ASSERT_EQ(g_calls.size(), 1U);
  EXPECT_EQ(g_calls[0].sender, kPeerA);
  EXPECT_EQ(g_calls[0].type, kTypeA);
  EXPECT_EQ(g_calls[0].body, std::string(kBody, kBodyBytes));
}

TEST_F(PluginBroadcast, ASecondPluginOnTheSameTypeIsRefusedAndTheFirstKeepsIt) {
  const NevrGameContext alpha = ContextOf(kAlpha);
  const NevrGameContext beta = ContextOf(kBeta);
  ASSERT_EQ(nevr::BroadcastListen(&alpha, kTypeA, RecordCall, &g_alphaToken), NEVR_BROADCAST_OK);

  EXPECT_EQ(nevr::BroadcastListen(&beta, kTypeA, RecordCall, &g_betaToken), NEVR_BROADCAST_DUPLICATE_TYPE);

  EXPECT_EQ(pm::Dispatch().OwnerOf(kTypeA), kAlpha);
  pm::Dispatch().Deliver(kTypeA, kPeerA, kBody, kBodyBytes);
  ASSERT_EQ(g_calls.size(), 1U);
  EXPECT_EQ(g_calls[0].user, &g_alphaToken) << "the refused plugin's handler replaced the first's";
}

TEST_F(PluginBroadcast, EachRefusalOfAListenIsItsStatus) {
  const NevrGameContext ctx = ContextOf(kAlpha);
  EXPECT_EQ(nevr::BroadcastListen(&ctx, 0, RecordCall, nullptr), NEVR_BROADCAST_BAD_ARGUMENT) << "a zero type";
  EXPECT_EQ(nevr::BroadcastListen(&ctx, kTypeA, nullptr, nullptr), NEVR_BROADCAST_BAD_ARGUMENT) << "a null handler";
  EXPECT_EQ(nevr::BroadcastListen(&ctx, pm::kPingType, RecordCall, nullptr), NEVR_BROADCAST_RESERVED_TYPE) << "a host type";
  const NevrGameContext nameless = ContextOf("");
  EXPECT_EQ(nevr::BroadcastListen(&nameless, kTypeA, RecordCall, nullptr), NEVR_BROADCAST_BAD_ARGUMENT) << "an empty id";
  const NevrGameContext nullId = ContextOf(nullptr);
  EXPECT_EQ(nevr::BroadcastListen(&nullId, kTypeA, RecordCall, nullptr), NEVR_BROADCAST_BAD_ARGUMENT) << "a null id";
  EXPECT_FALSE(pm::Dispatch().Has(kTypeA)) << "a refused listen registered nothing";
}

TEST_F(PluginBroadcast, EachListenWritesOneInfoRecordWithItsResult) {
  const NevrGameContext alpha = ContextOf(kAlpha);
  const NevrGameContext beta = ContextOf(kBeta);

  nevr::BroadcastListen(&alpha, kTypeA, RecordCall, nullptr);
  nevr::BroadcastListen(&beta, kTypeA, RecordCall, nullptr);
  nevr::BroadcastListen(&alpha, pm::kPongType, RecordCall, nullptr);
  nevr::BroadcastListen(&alpha, 0, RecordCall, nullptr);
  nevr::BroadcastListen(&alpha, kTypeB, nullptr, nullptr);
  const NevrGameContext nameless = ContextOf("");
  nevr::BroadcastListen(&nameless, kTypeB, RecordCall, nullptr);
  const NevrGameContext nullId = ContextOf(nullptr);
  nevr::BroadcastListen(&nullId, kTypeB, RecordCall, nullptr);

  struct Expected {
    const char* plugin;
    std::uint64_t type;
    const char* result;
  };
  const Expected expected[kListenCalls] = {
      {"alpha", kTypeA, "ok"},           {"beta", kTypeA, "duplicate_type"}, {"alpha", pm::kPongType, "reserved_type"},
      {"alpha", 0, "zero_type"},         {"alpha", kTypeB, "null_handler"},  {"unknown", kTypeB, "empty_owner"},
      {"unknown", kTypeB, "empty_owner"}};
  ASSERT_EQ(g_lines.size(), kListenCalls) << "one record for each call";
  for (std::size_t i = 0; i < kListenCalls; ++i) {
    const std::string want = std::string("[NEVR.PLUGIN] plugin=") + expected[i].plugin + " broadcast listen type=" +
                             TypeText(expected[i].type) + " result=" + expected[i].result;
    EXPECT_NE(g_lines[i].find(want), std::string::npos) << "call " << i << ": " << g_lines[i];
    EXPECT_EQ(g_levels[i], EchoVR::LogLevel::Info) << "call " << i;
  }
}

// --- the rate a listen gives its type (ADR 0050 section 7, #2840) ---

namespace {

// ADR 0050 section 7's bounds, written here as the record states them: each is the most messages one peer may send of one type in
// one 10 s window. The host's constants (peer_dispatch_rules.h) are held to these numbers, so a changed bound changes this test.
constexpr std::uint64_t kAdrWindowMs = 10000;
constexpr std::uint32_t kAdrTypePerWindow = 10;
constexpr std::uint32_t kAdrMedigunBeamPerWindow = 20;
constexpr std::uint32_t kAdrOverchargeLinkPerWindow = 1280;
constexpr std::uint32_t kAdrOverchargeUnlinkPerWindow = 1280;
constexpr std::size_t kAdrCombatTypeCount = 15;  // ADR 0050 section 4: the fifteen messages

// One row of ADR 0050 section 4 with its section 7 bound: the name, the CSymbol64 the record gives for it, and its bound.
struct AdrCombatType {
  const char* name;
  std::uint64_t type;
  std::uint32_t perWindow;
  pm::TypedRate hostRate;  // the host constant the issue names for it
};

constexpr AdrCombatType kAdrCombatTypes[] = {
    {"nevr_combat_item_use", 0x901a325648d9e307ULL, kAdrTypePerWindow, pm::kCombatTypeRate},
    {"nevr_combat_veil", 0xc20415287cb531f8ULL, kAdrTypePerWindow, pm::kCombatTypeRate},
    {"nevr_combat_point", 0x287dd9a66033b320ULL, kAdrTypePerWindow, pm::kCombatTypeRate},
    {"nevr_combat_teleport", 0x8d0b3b5e67c3e216ULL, kAdrTypePerWindow, pm::kCombatTypeRate},
    {"nevr_combat_overcharge", 0x4dc76acdb0cd3281ULL, kAdrTypePerWindow, pm::kCombatTypeRate},
    {"nevr_combat_drone_killed", 0x183e8372dfe2e8beULL, kAdrTypePerWindow, pm::kCombatTypeRate},
    {"nevr_combat_medigun_beam", 0xb18c5cafeb0d9eb9ULL, kAdrMedigunBeamPerWindow, pm::kMedigunBeamRate},
    {"nevr_combat_medigun_state", 0xd5200f5b944bddefULL, kAdrTypePerWindow, pm::kCombatTypeRate},
    {"nevr_combat_rules_ask", 0x908a2fa7953c8a85ULL, kAdrTypePerWindow, pm::kCombatTypeRate},
    {"nevr_combat_map_ask", 0x15a7a0fd4fc56f13ULL, kAdrTypePerWindow, pm::kCombatTypeRate},
    {"nevr_combat_rules", 0x287dd9a47a36b827ULL, kAdrTypePerWindow, pm::kCombatTypeRate},
    {"nevr_combat_map_switch", 0x17b66ee6ea9eab66ULL, kAdrTypePerWindow, pm::kCombatTypeRate},
    {"nevr_combat_overcharge_use", 0xca2d2426e40a287fULL, kAdrTypePerWindow, pm::kCombatTypeRate},
    {"nevr_combat_overcharge_link", 0x5b85e5a2088ca66fULL, kAdrOverchargeLinkPerWindow, pm::kOverchargeLinkRate},
    {"nevr_combat_overcharge_unlink", 0x4d8806230b155c81ULL, kAdrOverchargeUnlinkPerWindow, pm::kOverchargeUnlinkRate},
};
static_assert(std::size(kAdrCombatTypes) == kAdrCombatTypeCount, "ADR 0050 section 4 lists fifteen messages");
static_assert(std::size(kAdrCombatTypes) == nevr_combat::kMessageTypeCount, "the combat edge's count is the ADR's");
static_assert(pm::kCombatOwner == std::string_view(nevr_combat::kCombatPluginId), "the host's combat owner is the edge's id");
static_assert(std::size(pm::kCombatTypeRates) == kAdrCombatTypeCount, "the host's table holds the fifteen");

}  // namespace

TEST_F(PluginBroadcast, ACombatTypeCarriesItsAdrRateOnlyWhenTheCombatOwnerListensForIt) {
  // The combat owner (the PC edge's id) listens for each of the fifteen: each answers its own section 7 bound, per (peer, type).
  const NevrGameContext combat = ContextOf(nevr_combat::kCombatPluginId);
  for (const AdrCombatType& row : kAdrCombatTypes) {
    SCOPED_TRACE(row.name);
    ASSERT_EQ(EchoVR::CSymbol64Hash(row.name), row.type) << "the ADR's id for the name";
    ASSERT_EQ(nevr::BroadcastListen(&combat, row.type, RecordCall, nullptr), NEVR_BROADCAST_OK);
    const pm::TypedRate rate = pm::Dispatch().RateOf(row.type);
    EXPECT_TRUE(rate.perType) << "a combat type is counted per (peer, type), not by the shared per-peer bound";
    EXPECT_EQ(rate.perWindow, row.perWindow);
    EXPECT_EQ(rate.windowMs, kAdrWindowMs);
    EXPECT_EQ(rate.perWindow, row.hostRate.perWindow);
    EXPECT_EQ(rate.windowMs, row.hostRate.windowMs);
  }
  // A type outside the fifteen has the shared bound, even for the combat owner.
  ASSERT_EQ(nevr::BroadcastListen(&combat, kTypeA, RecordCall, nullptr), NEVR_BROADCAST_OK);
  EXPECT_FALSE(pm::Dispatch().RateOf(kTypeA).perType) << "the combat owner's rates are for the fifteen types only";

  // Any other owner that listens for a combat type gets the shared bound: the rate is the combat owner's, not the type's alone.
  ASSERT_EQ(host::RemoveListeners(nevr_combat::kCombatPluginId), kAdrCombatTypeCount + 1);
  const NevrGameContext alpha = ContextOf(kAlpha);
  for (const AdrCombatType& row : kAdrCombatTypes) {
    SCOPED_TRACE(row.name);
    ASSERT_EQ(nevr::BroadcastListen(&alpha, row.type, RecordCall, nullptr), NEVR_BROADCAST_OK);
    EXPECT_FALSE(pm::Dispatch().RateOf(row.type).perType) << "only the combat owner's listen carries a combat rate";
  }
}

// --- remove ---

TEST_F(PluginBroadcast, RemovingAPluginsListenersRemovesExactlyItsHandlers) {
  const NevrGameContext alpha = ContextOf(kAlpha);
  const NevrGameContext beta = ContextOf(kBeta);
  const NevrGameContext alphaTwo = ContextOf(kAlphaTwo);
  ASSERT_EQ(nevr::BroadcastListen(&alpha, kTypeA, RecordCall, nullptr), NEVR_BROADCAST_OK);
  ASSERT_EQ(nevr::BroadcastListen(&alpha, kTypeB, RecordCall, nullptr), NEVR_BROADCAST_OK);
  ASSERT_EQ(nevr::BroadcastListen(&beta, kTypeC, RecordCall, nullptr), NEVR_BROADCAST_OK);
  ASSERT_EQ(nevr::BroadcastListen(&alphaTwo, kTypeD, RecordCall, nullptr), NEVR_BROADCAST_OK);
  g_lines.clear();
  g_levels.clear();

  EXPECT_EQ(host::RemoveListeners(kAlpha), kTwoRemoved);

  EXPECT_FALSE(pm::Dispatch().Has(kTypeA));
  EXPECT_FALSE(pm::Dispatch().Has(kTypeB));
  EXPECT_EQ(pm::Dispatch().OwnerOf(kTypeC), kBeta) << "another plugin's handler was removed";
  EXPECT_EQ(pm::Dispatch().OwnerOf(kTypeD), kAlphaTwo) << "a plugin whose id starts with the removed id lost its handler";
  EXPECT_EQ(pm::Dispatch().Deliver(kTypeA, kPeerA, kBody, kBodyBytes), pm::DeliverResult::kNoHandler);
  EXPECT_TRUE(g_calls.empty());
  ASSERT_EQ(g_lines.size(), 1U);
  EXPECT_NE(g_lines[0].find("[NEVR.PLUGIN] plugin=alpha broadcast listeners removed count=2"), std::string::npos) << g_lines[0];
  EXPECT_EQ(g_levels[0], EchoVR::LogLevel::Info);
}

TEST_F(PluginBroadcast, ARemovedTypeCanBeTakenByAnotherPlugin) {
  const NevrGameContext alpha = ContextOf(kAlpha);
  const NevrGameContext beta = ContextOf(kBeta);
  ASSERT_EQ(nevr::BroadcastListen(&alpha, kTypeA, RecordCall, nullptr), NEVR_BROADCAST_OK);
  host::RemoveListeners(kAlpha);

  EXPECT_EQ(nevr::BroadcastListen(&beta, kTypeA, RecordCall, nullptr), NEVR_BROADCAST_OK);
}

TEST_F(PluginBroadcast, RemovingTheListenersOfAPluginWithNoneWritesCountZero) {
  EXPECT_EQ(host::RemoveListeners(kBeta), 0U);
  ASSERT_EQ(g_lines.size(), 1U);
  EXPECT_NE(g_lines[0].find("plugin=beta broadcast listeners removed count=0"), std::string::npos) << g_lines[0];
}

TEST_F(PluginBroadcast, RemovingTheListenersOfANullIdRemovesNothing) {
  const NevrGameContext alpha = ContextOf(kAlpha);
  ASSERT_EQ(nevr::BroadcastListen(&alpha, kTypeA, RecordCall, nullptr), NEVR_BROADCAST_OK);

  EXPECT_EQ(host::RemoveListeners(nullptr), 0U);

  EXPECT_TRUE(pm::Dispatch().Has(kTypeA));
}

// --- send and the authority peer ---

TEST_F(PluginBroadcast, ASendReachesTheBroadcasterAsOneTypedMessageToThePeer) {
  BecomeServer();
  const NevrGameContext ctx = ContextOf(kAlpha);
  g_sent.clear();

  EXPECT_EQ(nevr::BroadcastSend(&ctx, kPeerOther, kTypeA, kBody, kBodyBytes), NEVR_BROADCAST_OK);

  ASSERT_EQ(g_sent.size(), 1U);
  EXPECT_EQ(g_sent[0].peer, kPeerOther);
  const pm::TypedDecoded decoded = pm::DecodeTyped(g_sent[0].bytes.data(), g_sent[0].bytes.size());
  EXPECT_EQ(decoded.refusal, pm::Refusal::kNone);
  EXPECT_EQ(decoded.type, kTypeA);
  EXPECT_EQ(decoded.body, std::string(kBody, kBodyBytes));
}

TEST_F(PluginBroadcast, ABodyOverTheBoundIsBadArgumentAndNothingIsSent) {
  BecomeServer();
  const NevrGameContext ctx = ContextOf(kAlpha);
  const std::string over(pm::kMaxTypedBodyBytes + 1, 'x');
  g_sent.clear();

  EXPECT_EQ(nevr::BroadcastSend(&ctx, kPeerOther, kTypeA, over.data(), over.size()), NEVR_BROADCAST_BAD_ARGUMENT);

  EXPECT_TRUE(g_sent.empty());
}

TEST_F(PluginBroadcast, ABodyAtTheBoundIsSentWhole) {
  BecomeServer();
  const NevrGameContext ctx = ContextOf(kAlpha);
  const std::string atBound(pm::kMaxTypedBodyBytes, 'x');
  g_sent.clear();

  EXPECT_EQ(nevr::BroadcastSend(&ctx, kPeerOther, kTypeA, atBound.data(), atBound.size()), NEVR_BROADCAST_OK);

  ASSERT_EQ(g_sent.size(), 1U);
  EXPECT_EQ(pm::DecodeTyped(g_sent[0].bytes.data(), g_sent[0].bytes.size()).body, atBound);
}

TEST_F(PluginBroadcast, EachRefusalOfASendIsItsStatusAndSendsNothing) {
  BecomeServer();
  const NevrGameContext ctx = ContextOf(kAlpha);
  g_sent.clear();
  EXPECT_EQ(nevr::BroadcastSend(&ctx, kPeerOther, 0, kBody, kBodyBytes), NEVR_BROADCAST_BAD_ARGUMENT) << "a zero type";
  EXPECT_EQ(nevr::BroadcastSend(&ctx, kPeerOther, kTypeA, nullptr, kBodyBytes), NEVR_BROADCAST_BAD_ARGUMENT) << "a null body";
  EXPECT_EQ(nevr::BroadcastSend(&ctx, kPeerOther, pm::kPingType, kBody, kBodyBytes), NEVR_BROADCAST_RESERVED_TYPE)
      << "a host type, to a peer that is not the type";
  const NevrGameContext nullId = ContextOf(nullptr);
  EXPECT_EQ(nevr::BroadcastSend(&nullId, kPeerOther, kTypeA, kBody, kBodyBytes), NEVR_BROADCAST_BAD_ARGUMENT) << "a null id";
  EXPECT_TRUE(g_sent.empty());
}

TEST_F(PluginBroadcast, ASendBeforeTheBroadcasterExistsIsNotReady) {
  g_pGame = nullptr;
  const NevrGameContext ctx = ContextOf(kAlpha);

  EXPECT_EQ(nevr::BroadcastSend(&ctx, kPeerOther, kTypeA, kBody, kBodyBytes), NEVR_BROADCAST_NOT_READY);

  EXPECT_TRUE(g_sent.empty());
}

TEST_F(PluginBroadcast, TheAuthorityPeerIsNotOfferedOnAServerAndLeftAlone) {
  BecomeServer();
  const NevrGameContext ctx = ContextOf(kAlpha);
  constexpr std::uint64_t kUntouched = 0xABCDEF;
  std::uint64_t peer = kUntouched;

  EXPECT_EQ(nevr::BroadcastAuthorityPeer(&ctx, &peer), NEVR_BROADCAST_NOT_OFFERED);

  EXPECT_EQ(peer, kUntouched);
}

TEST_F(PluginBroadcast, TheAuthorityPeerOfAClientWithNoServerYetIsNotReady) {
  g_pGame = nullptr;
  const NevrGameContext ctx = ContextOf(kAlpha);
  std::uint64_t peer = 0;

  EXPECT_EQ(nevr::BroadcastAuthorityPeer(&ctx, &peer), NEVR_BROADCAST_NOT_READY);
}

TEST_F(PluginBroadcast, ANullOutputPointerIsBadArgument) {
  const NevrGameContext ctx = ContextOf(kAlpha);

  EXPECT_EQ(nevr::BroadcastAuthorityPeer(&ctx, nullptr), NEVR_BROADCAST_BAD_ARGUMENT);
}

// --- no exception crosses the C ABI ---

TEST_F(PluginBroadcast, AnExceptionInsideACallBecomesItsStatusAndAWarning) {
  bool escaped = false;
  int32_t answer = 0;
  try {
    answer = host::detail::Guarded(kAlpha, "listen", NEVR_BROADCAST_NOT_READY, []() -> int32_t { throw std::runtime_error("boom"); });
  } catch (const std::exception&) {
    escaped = true;
  }

  EXPECT_FALSE(escaped) << "an exception crossed the boundary";
  EXPECT_EQ(answer, NEVR_BROADCAST_NOT_READY);
  ASSERT_EQ(g_lines.size(), 1U);
  EXPECT_NE(g_lines[0].find("[NEVR.PLUGIN] plugin=alpha broadcast listen threw reason=exception result=" +
                            std::to_string(NEVR_BROADCAST_NOT_READY)),
            std::string::npos)
      << g_lines[0];
  EXPECT_EQ(g_lines[0].find("boom"), std::string::npos) << "the exception's text is not logged (Rule 4)";
}

TEST_F(PluginBroadcast, ACallThatThrowsNothingAnswersItsOwnStatus) {
  EXPECT_EQ(host::detail::Guarded(kAlpha, "send", NEVR_BROADCAST_SEND_FAILED, []() -> int32_t { return NEVR_BROADCAST_OK; }),
            NEVR_BROADCAST_OK);
  EXPECT_TRUE(g_lines.empty());
}

TEST_F(PluginBroadcast, ABodyIsNeverLogged) {
  BecomeServer();
  const NevrGameContext ctx = ContextOf(kAlpha);
  const std::string secret = "supersecretbody";

  nevr::BroadcastSend(&ctx, kPeerOther, kTypeA, secret.data(), secret.size());
  nevr::BroadcastListen(&ctx, kTypeA, RecordCall, nullptr);

  for (const std::string& l : g_lines) EXPECT_EQ(l.find(secret), std::string::npos) << l;
}

TEST_F(PluginBroadcast, AnAllocationFailingInsideAListenIsNotReadyAndRegistersNothing) {
  const NevrGameContext ctx = ContextOf(kLongId);
  int32_t answer = 0;
  bool escaped = false;
  try {
    const FailNextAllocation fail;
    answer = nevr::BroadcastListen(&ctx, kTypeA, RecordCall, nullptr);
  } catch (const std::exception&) {
    escaped = true;
  }

  EXPECT_FALSE(escaped) << "the allocation failure crossed the call";
  EXPECT_EQ(answer, host::kListenThrown);
  EXPECT_FALSE(pm::Dispatch().Has(kTypeA));
  ASSERT_EQ(g_lines.size(), 1U);
  EXPECT_NE(g_lines[0].find("plugin=a_plugin_with_a_long_id broadcast listen threw reason=exception result=" +
                            std::to_string(host::kListenThrown)),
            std::string::npos)
      << g_lines[0];
  EXPECT_EQ(g_levels[0], EchoVR::LogLevel::Warning);
}

TEST_F(PluginBroadcast, AnExceptionFromTheBroadcasterInsideASendIsSendFailedAndSendsNothing) {
  BecomeServer();
  const NevrGameContext ctx = ContextOf(kLongId);
  g_sent.clear();
  g_lines.clear();
  g_levels.clear();
  int32_t answer = 0;
  bool escaped = false;
  g_sendThrows = true;
  try {
    answer = nevr::BroadcastSend(&ctx, kPeerOther, kTypeA, kBody, kBodyBytes);
  } catch (const std::exception&) {
    escaped = true;
  }

  EXPECT_FALSE(escaped) << "the exception crossed the call";
  EXPECT_EQ(answer, host::kSendThrown);
  EXPECT_TRUE(g_sent.empty());
  ASSERT_EQ(g_lines.size(), 1U);
  EXPECT_NE(g_lines[0].find("plugin=a_plugin_with_a_long_id broadcast send threw reason=exception result=" +
                            std::to_string(host::kSendThrown)),
            std::string::npos)
      << g_lines[0];
}

TEST_F(PluginBroadcast, AnAllocationFailingInsideARemovalIsReportedAndTheCallReturns) {
  const NevrGameContext ctx = ContextOf(kLongId);
  ASSERT_EQ(nevr::BroadcastListen(&ctx, kTypeA, RecordCall, nullptr), NEVR_BROADCAST_OK);
  g_lines.clear();
  g_levels.clear();
  bool escaped = false;
  try {
    const FailNextAllocation fail;
    host::RemoveListeners(kLongId);
  } catch (const std::exception&) {
    escaped = true;
  }

  EXPECT_FALSE(escaped) << "the allocation failure crossed the call";
  ASSERT_EQ(g_lines.size(), 1U);
  EXPECT_NE(g_lines[0].find("plugin=a_plugin_with_a_long_id broadcast remove_listeners threw reason=exception"), std::string::npos)
      << g_lines[0];
}

TEST(PluginBroadcastStatus, WhatACallAnswersWhenItThrowsIsTheDocumentedStatus) {
  EXPECT_EQ(host::kListenThrown, NEVR_BROADCAST_NOT_READY);
  EXPECT_EQ(host::kSendThrown, NEVR_BROADCAST_SEND_FAILED);
  EXPECT_EQ(host::kAuthorityPeerThrown, NEVR_BROADCAST_NOT_READY);
}
