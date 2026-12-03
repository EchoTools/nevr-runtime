// NEVR-NATIVE-UNIT-EXCLUDED: needs the PC edge (nevr_combat, combat_host_windows.cpp, <winsock2.h>), so the host compile stops at the missing winsock2.h
// Tests for the PC binding of the item-use relay (src/runtime/combat/bindings/item_use_relay.cpp; docs/adr/0050-combat-message-schema.md
// section 4 rows 1 to 5, section 7). The binding is included here, as the other bindings' tests do, so a case reaches PageGame (the
// cells), InstallWith (the install on a PC edge) and the process's one relay.
//
// The cells are a buffer of the EC page's size: no case touches echovr.exe's own page. Each cell's offset is written here as the number
// the cutover inventory gives, so a drifted constant in ec_rules.h fails here. The PC edge is the real WindowsHost over a fake plugin
// context (the way combat_host_windows_test.cpp drives it), so the case "a request reaches the server and is answered" runs the real
// edge, the real core and the real cells together. Log() is defined here, as the runtime's tests define it.
#include "runtime/combat/bindings/item_use_relay.cpp"

#include <gtest/gtest.h>

#include <cstdarg>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

#include "core/logging.h"
#include "nevr/plugin_interface.h"
#include "runtime/compat/peer_dispatch_rules.h"

namespace iu = nevr_combat::item_use;
namespace nc = nevr_combat;
using iu::Item;

namespace {

// The cells, as the cutover inventory (veilnet group V4) and the issue give them: RVAs in echovr.exe, from the EC page's start at 0x2104000.
constexpr std::uint32_t kPageRvaAdr = 0x2104000;
constexpr std::uint32_t kVeilTokenRva = 0x2104cc0;
constexpr std::uint32_t kPointTokenRva = 0x2104ce0;
constexpr std::uint32_t kTeleportTokenRva = 0x2104d20;
constexpr std::uint32_t kOverchargeTokenRva = 0x2104ca8;
constexpr std::uint32_t kVeilUseRva = 0x2104f00;
constexpr std::uint32_t kPointUseRva = 0x2104f80;
constexpr std::uint32_t kTeleportUseRva = 0x2104d40;
constexpr std::uint32_t kOverchargeUseRva = 0x2104ca4;
// A token block: +00 u32 count, +08 u64 expiry in 100 ns; a token's life is 1.5 s (ec_rules.h kTokenLife).
constexpr std::size_t kBlockExpiryOffset = 8;
constexpr std::uint64_t kTokenLife100ns = 15000000;

struct Cell {
  Item item;
  std::uint32_t tokenRva;
  std::uint32_t useRva;
  const char* word;
};
constexpr std::array<Cell, 4> kCells{{{Item::kVeil, kVeilTokenRva, kVeilUseRva, "veil"},
                                      {Item::kPoint, kPointTokenRva, kPointUseRva, "point"},
                                      {Item::kTeleport, kTeleportTokenRva, kTeleportUseRva, "teleport"},
                                      {Item::kOvercharge, kOverchargeTokenRva, kOverchargeUseRva, "overcharge"}}};

constexpr std::size_t kPageBytes = 0x1000;
constexpr std::size_t kPageAlignment = 8;
constexpr std::uint64_t kTwo = 2;  // a token count, and the divisor and factor of a token's life
constexpr std::size_t kAdrTypes = 5;  // ADR 0050 section 4, rows 1 to 5
constexpr std::uint64_t kNow100 = 90000000;
constexpr std::uint32_t kPid = 0x1c4;
constexpr std::uint64_t kServerPeer = 0x5e05;
constexpr std::uint64_t kPeerA = 0x1a01;
constexpr std::uint64_t kPeerB = 0x2b02;
constexpr std::uint32_t kCountA = 7;
constexpr std::uint32_t kIdOne = 1;
constexpr std::uint64_t kStartMs = 5000;
constexpr std::uint64_t kLogBufferBytes = 2048;
constexpr char kCombatId[] = "combat";

std::uint64_t g_now100 = kNow100;
std::uint64_t TestClock100() noexcept { return g_now100; }
bool g_states = true;
bool States() noexcept { return g_states; }
std::vector<std::uint64_t> Peers() { return {kPeerA, kPeerB}; }
std::uint64_t g_nowMs = kStartMs;
std::uint64_t TestClockMs() noexcept { return g_nowMs; }

alignas(kPageAlignment) std::array<std::uint8_t, kPageBytes> g_page{};

std::uint32_t RvaToPage(std::uint32_t rva) { return rva - kPageRvaAdr; }
std::uint32_t Load(std::uint32_t rva) { return nevr_ec::Load32(g_page.data() + RvaToPage(rva)); }
void Store(std::uint32_t rva, std::uint32_t v) { nevr_ec::Store32(g_page.data() + RvaToPage(rva), v); }
std::uint64_t Expiry(std::uint32_t tokenRva) { return nevr_ec::Load64(g_page.data() + RvaToPage(tokenRva) + kBlockExpiryOffset); }

nevr_item_use_relay::detail::PageGame MakeGame(nevr_item_use_relay::detail::PageGame::PeersFn peers = &Peers) {
  return nevr_item_use_relay::detail::PageGame(g_page.data(), &TestClock100, &States, peers, kPid);
}

// ---- the host the PC edge calls: what each broadcast call saw ----
struct ListenCall {
  std::string pluginId;
  std::uint64_t type = 0;
  NevrBroadcastHandlerFn handler = nullptr;
  void* user = nullptr;
};
struct SendCall {
  std::uint64_t peer = 0;
  std::uint64_t type = 0;
  std::vector<std::uint8_t> body;
};
struct FakeState {
  std::vector<ListenCall> listens;
  std::int32_t listenAnswer = NEVR_BROADCAST_OK;
  std::map<std::uint64_t, std::int32_t> listenAnswerByType;
  std::vector<SendCall> sends;
  std::int32_t authorityAnswer = NEVR_BROADCAST_OK;
};
FakeState g;

std::int32_t FakeListen(const char* pluginId, std::uint64_t type, NevrBroadcastHandlerFn handler, void* user) {
  g.listens.push_back(ListenCall{pluginId != nullptr ? pluginId : "", type, handler, user});
  const auto it = g.listenAnswerByType.find(type);
  return it != g.listenAnswerByType.end() ? it->second : g.listenAnswer;
}
std::int32_t FakeSend(const char*, std::uint64_t peer, std::uint64_t type, const void* body, std::uint64_t size) {
  SendCall call{peer, type, {}};
  const auto* bytes = static_cast<const std::uint8_t*>(body);
  if (size != 0) call.body.assign(bytes, bytes + size);
  g.sends.push_back(std::move(call));
  return NEVR_BROADCAST_OK;
}
std::int32_t FakeAuthorityPeer(std::uint64_t* peer) {
  *peer = kServerPeer;
  return g.authorityAnswer;
}

NevrGameContext HostContext() {
  NevrGameContext ctx{};
  ctx.ctx_size = sizeof(NevrGameContext);
  ctx.broadcast_listen = &FakeListen;
  ctx.broadcast_send = &FakeSend;
  ctx.broadcast_authority_peer = &FakeAuthorityPeer;
  return ctx;
}

// Delivers a message to the handler the relay registered for `type`, as the host's dispatch would.
void Deliver(std::uint64_t sender, std::uint64_t type, const std::string& body) {
  for (const ListenCall& call : g.listens) {
    if (call.type == type) {
      call.handler(call.user, sender, type, body.data(), body.size());
      return;
    }
  }
  FAIL() << "no listener for type " << type;
}

struct Line {
  EchoVR::LogLevel level;
  std::string text;
};
std::vector<Line> g_lines;

int CountLines(const std::string& needle) {
  int n = 0;
  for (const Line& line : g_lines) {
    if (line.text.find(needle) != std::string::npos) ++n;
  }
  return n;
}

class ItemUseRelayBinding : public ::testing::Test {
 protected:
  void SetUp() override {
    g = FakeState{};
    g_lines.clear();
    g_page.fill(0);
    g_now100 = kNow100;
    g_nowMs = kStartMs;
    g_states = true;
    ctx_ = HostContext();
  }
  void TearDown() override { nevr_item_use_relay::Shutdown(); }

  NevrGameContext ctx_{};
};

}  // namespace

// The runtime's tests define Log() the same way; the edge's lines land here instead of the game's logger.
VOID Log(EchoVR::LogLevel level, const CHAR* format, ...) {
  char buffer[kLogBufferBytes] = {};
  va_list args;
  va_start(args, format);
  std::vsnprintf(buffer, sizeof(buffer), format, args);
  va_end(args);
  g_lines.push_back(Line{level, buffer});
}

// ---- the cells

TEST_F(ItemUseRelayBinding, TheEcPageStartsWhereTheInventoryPutsIt) { EXPECT_EQ(nevr_ec::kPageRva, kPageRvaAdr); }

TEST_F(ItemUseRelayBinding, EachItemsUseCounterIsTheCellTheInventoryNamesAndNoOtherItemsCell) {
  for (const Cell& cell : kCells) {
    SCOPED_TRACE(cell.word);
    g_page.fill(0);
    Store(cell.useRva, kCountA);
    const auto game = MakeGame();
    for (const Cell& other : kCells) {
      EXPECT_EQ(game.UseCounter(other.item), other.item == cell.item ? kCountA : 0u) << other.word;
    }
  }
}

TEST_F(ItemUseRelayBinding, ATokenIsOneCountInTheItemsOwnBlockWithTheClocksExpiryAndNoOtherBlockMoves) {
  for (const Cell& cell : kCells) {
    SCOPED_TRACE(cell.word);
    g_page.fill(0);
    auto game = MakeGame();
    game.AddToken(cell.item);
    for (const Cell& other : kCells) {
      EXPECT_EQ(Load(other.tokenRva), other.item == cell.item ? 1u : 0u) << other.word;
      EXPECT_EQ(Expiry(other.tokenRva), other.item == cell.item ? kNow100 + kTokenLife100ns : 0u) << other.word;
    }
  }
}

TEST_F(ItemUseRelayBinding, ASecondTokenInsideItsLifeCountsTwoAndOneAfterItsLifeStartsAgain) {
  auto game = MakeGame();
  game.AddToken(Item::kVeil);
  g_now100 += kTokenLife100ns / kTwo;
  game.AddToken(Item::kVeil);
  EXPECT_EQ(Load(kVeilTokenRva), kTwo);
  g_now100 += kTokenLife100ns * kTwo;
  game.AddToken(Item::kVeil);
  EXPECT_EQ(Load(kVeilTokenRva), 1u);
}

TEST_F(ItemUseRelayBinding, TheGatesAndTheProcessIdAreWhatTheGameWasHanded) {
  auto game = MakeGame();
  g_states = true;
  EXPECT_TRUE(game.ServerStatesEchoCombat());
  g_states = false;
  EXPECT_FALSE(game.ServerStatesEchoCombat());
  EXPECT_EQ(game.ProcessId(), kPid);
  EXPECT_EQ(game.MatchPeers(), (std::vector<std::uint64_t>{kPeerA, kPeerB}));
  EXPECT_TRUE(MakeGame(nullptr).MatchPeers().empty());  // a server given no peer source knows no peer
}

TEST_F(ItemUseRelayBinding, TheProductionGateIsTheClientStateOfTheServerFeatures) {
  nevr_server_features::Client().Apply(nevr_server_features::Gate{true, false});
  EXPECT_TRUE(nevr_item_use_relay::detail::ServerStatesEchoCombat());
  nevr_server_features::Client().Clear();
  EXPECT_FALSE(nevr_item_use_relay::detail::ServerStatesEchoCombat());
}

// ---- the install on the PC edge

TEST_F(ItemUseRelayBinding, InstallRegistersTheFiveTypesUnderTheCombatOwnerOnTheEdge) {
  nc::WindowsHost host(&ctx_, "server", &TestClockMs);
  ASSERT_EQ(nevr_item_use_relay::detail::InstallWith(host, true, MakeGame()), nc::HostStatus::kOk);
  ASSERT_EQ(g.listens.size(), kAdrTypes);
  const std::array<std::uint64_t, kAdrTypes> expected{iu::kItemUseMessageType, nc::kVeilType, nc::kPointType, nc::kTeleportType,
                                              nc::kOverchargeType};
  for (std::size_t i = 0; i < expected.size(); ++i) {
    EXPECT_EQ(g.listens[i].type, expected[i]);
    EXPECT_EQ(g.listens[i].pluginId, kCombatId);
  }
}

TEST_F(ItemUseRelayBinding, ASecondInstallIsRefusedAndAnInstallAfterShutdownIsTaken) {
  nc::WindowsHost host(&ctx_, "server", &TestClockMs);
  ASSERT_EQ(nevr_item_use_relay::detail::InstallWith(host, true, MakeGame()), nc::HostStatus::kOk);
  EXPECT_EQ(nevr_item_use_relay::detail::InstallWith(host, true, MakeGame()), nc::HostStatus::kDuplicateType);
  EXPECT_EQ(g.listens.size(), kAdrTypes);  // the refused install asked the host for nothing
  EXPECT_EQ(CountLines("item_use relay installed"), 1);  // and made no second relay: the first one's listeners still point at it
  nevr_item_use_relay::Shutdown();
}

TEST_F(ItemUseRelayBinding, AListenTheHostAnswersNotReadyIsPendingAndTheInstallIsStillDone) {
  g.listenAnswer = NEVR_BROADCAST_NOT_READY;
  nc::WindowsHost host(&ctx_, "server", &TestClockMs);
  EXPECT_EQ(nevr_item_use_relay::detail::InstallWith(host, true, MakeGame()), nc::HostStatus::kOk);
  EXPECT_EQ(CountLines("bound=0 pending=5 failed=0"), 1);
}

TEST_F(ItemUseRelayBinding, TheFirstListenTheHostRefusesIsTheStatusTheInstallAnswers) {
  g.listenAnswerByType[nc::kVeilType] = NEVR_BROADCAST_DUPLICATE_TYPE;
  g.listenAnswerByType[nc::kPointType] = NEVR_BROADCAST_RESERVED_TYPE;
  nc::WindowsHost host(&ctx_, "server", &TestClockMs);
  EXPECT_EQ(nevr_item_use_relay::detail::InstallWith(host, true, MakeGame()), nc::HostStatus::kDuplicateType);
  EXPECT_EQ(CountLines("bound=3 pending=0 failed=2"), 1);  // the three others are bound, and both refusals are counted
}

TEST_F(ItemUseRelayBinding, AServerTakesARequestThroughTheEdgeAnswersTheOtherPeersAndTokensItsOwnPage) {
  nc::WindowsHost host(&ctx_, "server", &TestClockMs);
  ASSERT_EQ(nevr_item_use_relay::detail::InstallWith(host, true, MakeGame()), nc::HostStatus::kOk);
  const std::string request = iu::EncodeItemUse(iu::ItemUse{Item::kVeil, kIdOne});
  Deliver(kPeerA, iu::kItemUseMessageType, request);
  ASSERT_EQ(g.sends.size(), 1u);  // the match is {A, B}; A asked, so only B hears
  EXPECT_EQ(g.sends[0].peer, kPeerB);
  EXPECT_EQ(g.sends[0].type, nc::kVeilType);
  EXPECT_EQ(Load(kVeilTokenRva), 1u);
  EXPECT_EQ(Expiry(kVeilTokenRva), kNow100 + kTokenLife100ns);
}

TEST_F(ItemUseRelayBinding, AClientsTeleportCounterSendsARequestAndAddsNoLocalToken) {
  nc::WindowsHost host(&ctx_, "client", &TestClockMs);
  ASSERT_EQ(nevr_item_use_relay::detail::InstallWith(host, false, MakeGame()), nc::HostStatus::kOk);
  nevr_item_use_relay::OnFrame();
  EXPECT_TRUE(g.sends.empty());  // nothing moved yet
  Store(kTeleportUseRva, kCountA);
  nevr_item_use_relay::OnFrame();
  ASSERT_EQ(g.sends.size(), 1u);
  EXPECT_EQ(g.sends[0].peer, kServerPeer);
  EXPECT_EQ(g.sends[0].type, iu::kItemUseMessageType);
  EXPECT_EQ(Load(kTeleportTokenRva), 0u);  // the teleport's own script tokens its page (LocalUseGivesToken)
  EXPECT_EQ(Load(kPointTokenRva), 0u);
}

TEST_F(ItemUseRelayBinding, TheVeilPointAndOverchargeCountersAreNotReadByTheFrame) {
  nc::WindowsHost host(&ctx_, "client", &TestClockMs);
  ASSERT_EQ(nevr_item_use_relay::detail::InstallWith(host, false, MakeGame()), nc::HostStatus::kOk);
  Store(kVeilUseRva, kCountA);
  Store(kPointUseRva, kCountA);
  Store(kOverchargeUseRva, kCountA);
  nevr_item_use_relay::OnFrame();
  EXPECT_TRUE(g.sends.empty());
}

TEST_F(ItemUseRelayBinding, AClientsLocalVeilUseSendsARequestAndTokensItsOwnPage) {
  nc::WindowsHost host(&ctx_, "client", &TestClockMs);
  ASSERT_EQ(nevr_item_use_relay::detail::InstallWith(host, false, MakeGame()), nc::HostStatus::kOk);
  EXPECT_TRUE(nevr_item_use_relay::NoteLocalUse(Item::kVeil));
  ASSERT_EQ(g.sends.size(), 1u);
  EXPECT_EQ(g.sends[0].peer, kServerPeer);
  EXPECT_EQ(g.sends[0].type, iu::kItemUseMessageType);
  EXPECT_EQ(Load(kVeilTokenRva), 1u);
  EXPECT_EQ(Load(kPointTokenRva), 0u);
}

TEST_F(ItemUseRelayBinding, ALocalUseBeforeInstallIsNotTaken) {
  EXPECT_FALSE(nevr_item_use_relay::NoteLocalUse(Item::kVeil));
}

TEST_F(ItemUseRelayBinding, AnOutcomeFromTheAuthorityTokensTheClientsPage) {
  nc::WindowsHost host(&ctx_, "client", &TestClockMs);
  ASSERT_EQ(nevr_item_use_relay::detail::InstallWith(host, false, MakeGame()), nc::HostStatus::kOk);
  Deliver(kServerPeer, nc::kTeleportType, iu::EncodeItemOutcome(iu::ItemOutcome{kIdOne}));
  EXPECT_EQ(Load(kTeleportTokenRva), 1u);
}

TEST_F(ItemUseRelayBinding, TheFrameCallBeforeInstallAndAfterShutdownDoesNothing) {
  nevr_item_use_relay::OnFrame();
  nc::WindowsHost host(&ctx_, "client", &TestClockMs);
  ASSERT_EQ(nevr_item_use_relay::detail::InstallWith(host, false, MakeGame()), nc::HostStatus::kOk);
  nevr_item_use_relay::Shutdown();
  Store(kTeleportUseRva, kCountA);
  nevr_item_use_relay::OnFrame();
  EXPECT_FALSE(nevr_item_use_relay::NoteLocalUse(Item::kVeil));
  EXPECT_TRUE(g.sends.empty());
}

// ---- the rates (ADR 0050 section 7)

TEST_F(ItemUseRelayBinding, TheRelaysRateIsTheHostsCombatTypeRate) {
  EXPECT_EQ(iu::kRatePerWindow, nevr_peer_message::kCombatTypePerWindow);
  EXPECT_EQ(iu::kRateWindowMs, nevr_peer_message::kCombatWindowMs);
  EXPECT_TRUE(nevr_peer_message::kCombatTypeRate.perType);
  EXPECT_EQ(nevr_peer_message::kCombatTypeRate.perWindow, iu::kRatePerWindow);
  EXPECT_EQ(nevr_peer_message::kCombatTypeRate.windowMs, iu::kRateWindowMs);
}
