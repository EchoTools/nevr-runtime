// Tests for runtime/combat/combat_edge.cpp: the one process-wide PC edge of the combat core's port (combat/combat_host_windows.h).
// The edge is created on the first frame and never again, ticked on every frame after it, and released by Shutdown; these cases
// hold what it decides: the role and the host flags it passes, the owner id and broadcast calls of its context, the Tick on each
// frame, the one started record, what Shutdown drops, and what a frame after Shutdown does.
//
// The broadcast calls are test doubles defined here (the plugin ABI's Offer and RemoveListeners), so ext/plugin_broadcast.cpp and
// the typed-message half are not linked. Log() is defined here, as the runtime's tests define it, so each case reads the line the
// edge wrote.
#include "runtime/combat/combat_edge.h"

#include <winsock2.h>  // before windows.h: core/logging.h pulls it in
#include <windows.h>

#include <gtest/gtest.h>

#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "combat/combat_host.h"
#include "combat/combat_messages.h"
#include "combat/overcharge/overcharge_rules.h"
#include "core/logging.h"
#include "nevr/plugin_interface.h"
#include "runtime/combat/bindings/process_damage_pass_entry.h"
#include "runtime/ext/plugin_broadcast.h"

namespace {

// ---- the values the edge must produce, held as literals here so a drifted constant in the edge fails in this file ----
constexpr char kOwnerId[] = "combat";                 // the owner the edge registers under and removes (kCombatPluginId)
constexpr char kStartedText[] =
    "[NEVR.COMBAT] combat edge started role=server; the combat core ticks each frame, and no combat listener is registered until a "
    "binding seam registers one from a frame";
constexpr char kStartedClientText[] =
    "[NEVR.COMBAT] combat edge started role=client; the combat core ticks each frame, and no combat listener is registered until a "
    "binding seam registers one from a frame";
constexpr char kStartedConsequence[] = "no combat listener is registered until a binding seam registers one from a frame";
constexpr char kStartedNeedle[] = "combat edge started";
constexpr char kBoundNeedle[] = "combat broadcast bound";
constexpr std::uint64_t kListenedType = 0x0000000000000AB1ULL;  // a message type a binding seam would listen for
constexpr std::size_t kLogBufferBytes = 2048;                   // the buffer the runtime's own Log() formats into (Rule 15)
constexpr std::size_t kFrames = 3;                              // frames a case runs before it checks what did not repeat
constexpr std::size_t kOnce = 1;
constexpr std::size_t kNone = 0;
constexpr std::uint32_t kServerFlags = static_cast<std::uint32_t>(NEVR_HOST_IS_SERVER);
constexpr std::uint32_t kClientFlags = static_cast<std::uint32_t>(NEVR_HOST_IS_CLIENT);
constexpr std::uint32_t kHeadlessBit = static_cast<std::uint32_t>(NEVR_HOST_IS_HEADLESS);

struct LoggedLine {
  EchoVR::LogLevel level;
  std::string text;
};

struct ListenCall {
  std::uint64_t type = 0;
  NevrBroadcastHandlerFn handler = nullptr;
  void* user = nullptr;
};

// Everything the test doubles saw. One variable per fact: no two fakes write the same one (trap 23c).
struct Recorded {
  int offers = 0;
  std::string offerPluginId;
  std::uint32_t offerFlags = 0;
  std::size_t offerCtxSize = 0;
  int listenCalls = 0;
  std::vector<ListenCall> listens;  // every listen the host's broadcast call took, with the handler and the user pointer it was given
  std::string listenPluginId;
  std::uint64_t listenType = 0;
  std::int32_t listenAnswer = NEVR_BROADCAST_OK;
  std::uint64_t refuseType = 0;                      // the one type whose listen answers refuseAnswer instead (0: none)
  std::int32_t refuseAnswer = NEVR_BROADCAST_OK;
  int removeCalls = 0;
  std::string removedId;
  bool hostAliveAtRemove = false;  // whether the edge still existed when RemoveListeners ran (the host must outlive its listeners)
  std::vector<LoggedLine> lines;
};
Recorded g;

std::int32_t FakeListen(const char* pluginId, std::uint64_t type, NevrBroadcastHandlerFn handler, void* user) {
  ++g.listenCalls;
  g.listens.push_back(ListenCall{type, handler, user});
  g.listenPluginId = pluginId != nullptr ? pluginId : "<null>";
  g.listenType = type;
  if (type == g.refuseType) return g.refuseAnswer;
  return g.listenAnswer;
}

std::int32_t FakeSend(const char*, std::uint64_t, std::uint64_t, const void*, std::uint64_t) { return NEVR_BROADCAST_OK; }

std::int32_t FakeAuthorityPeer(std::uint64_t*) { return NEVR_BROADCAST_OK; }

void Handler(void*, std::uint64_t, std::uint64_t, nevr_combat::Bytes) {}

std::size_t CountLines(const char* needle) {
  std::size_t count = 0;
  for (const LoggedLine& line : g.lines) {
    if (line.text.find(needle) != std::string::npos) ++count;
  }
  return count;
}

const LoggedLine* FindLine(const char* needle) {
  for (const LoggedLine& line : g.lines) {
    if (line.text.find(needle) != std::string::npos) return &line;
  }
  return nullptr;
}

class CombatEdge : public ::testing::Test {
 protected:
  void SetUp() override {
    g = Recorded{};
    nevr_combat_edge::detail::ForgetForTest();
  }
  void TearDown() override { nevr_combat_edge::detail::ForgetForTest(); }
};

}  // namespace

// The plugin ABI's two calls the edge makes on the host. The edge passes its context to Offer before the WindowsHost copies it,
// so Offer records what the edge built.
namespace nevr_plugin_broadcast {

void Offer(NevrGameContext& ctx) {
  ++g.offers;
  g.offerPluginId = ctx.plugin_id != nullptr ? ctx.plugin_id : "<null>";
  g.offerFlags = ctx.flags;
  g.offerCtxSize = ctx.ctx_size;
  ctx.broadcast_listen = FakeListen;
  ctx.broadcast_send = FakeSend;
  ctx.broadcast_authority_peer = FakeAuthorityPeer;
}

std::size_t RemoveListeners(const char* pluginId) {
  ++g.removeCalls;
  g.removedId = pluginId != nullptr ? pluginId : "<null>";
  // The edge this module owns is alive exactly when the shared owner still holds its host (the listeners point at it).
  g.hostAliveAtRemove = nevr_combat_edge::Host() != nullptr;
  return 0;
}

}  // namespace nevr_plugin_broadcast

// The runtime's tests define Log() the same way; the edge's lines land here instead of the game's logger.
VOID Log(EchoVR::LogLevel level, const CHAR* format, ...) {
  char buffer[kLogBufferBytes] = {};
  va_list args;
  va_start(args, format);
  std::vsnprintf(buffer, sizeof(buffer), format, args);
  va_end(args);
  g.lines.push_back(LoggedLine{level, buffer});
}

TEST_F(CombatEdge, HostIsNullBeforeTheFirstFrame) {
  EXPECT_EQ(nevr_combat_edge::Host(), nullptr);
  EXPECT_EQ(g.offers, 0);
  EXPECT_EQ(CountLines(kStartedNeedle), kNone);
}

TEST_F(CombatEdge, TheFirstFrameCreatesTheEdgeAndLaterFramesCreateNoSecond) {
  nevr_combat_edge::OnFrame(true, false);
  nevr_combat::WindowsHost* first = nevr_combat_edge::Host();
  ASSERT_NE(first, nullptr);
  nevr_combat_edge::OnFrame(true, false);
  nevr_combat_edge::OnFrame(true, false);
  EXPECT_EQ(nevr_combat_edge::Host(), first) << "a later frame replaced the edge";
  EXPECT_EQ(g.offers, 1) << "the edge's context was built more than once";
  EXPECT_EQ(CountLines(kStartedNeedle), kOnce);
}

TEST_F(CombatEdge, ServerRoleAndFlags) {
  nevr_combat_edge::OnFrame(true, false);
  EXPECT_EQ(g.offerFlags, kServerFlags) << "a server edge carries NEVR_HOST_IS_SERVER and no other flag";
  EXPECT_EQ(g.offerFlags & kHeadlessBit, 0u);
  EXPECT_EQ(g.offerCtxSize, sizeof(NevrGameContext));
  const LoggedLine* started = FindLine(kStartedNeedle);
  ASSERT_NE(started, nullptr);
  EXPECT_EQ(started->text, kStartedText);
}

TEST_F(CombatEdge, ClientRoleAndHeadlessFlag) {
  nevr_combat_edge::OnFrame(false, true);
  EXPECT_EQ(g.offerFlags, kClientFlags | kHeadlessBit) << "a headless client carries CLIENT and HEADLESS";
  const LoggedLine* started = FindLine(kStartedNeedle);
  ASSERT_NE(started, nullptr);
  EXPECT_EQ(started->text, kStartedClientText);
}

// The combination the production server runs: -server sets the headless flag with the server flag (boot.cpp), so the
// frame dispatcher passes (true, true). Nothing else in this file runs that pair.
TEST_F(CombatEdge, ProductionServerCarriesServerAndHeadless) {
  nevr_combat_edge::OnFrame(true, true);
  EXPECT_EQ(g.offerFlags, kServerFlags | kHeadlessBit) << "the -server edge carries SERVER and HEADLESS";
  EXPECT_EQ(g.offerPluginId, kOwnerId);
  const LoggedLine* started = FindLine(kStartedNeedle);
  ASSERT_NE(started, nullptr);
  EXPECT_EQ(started->text, kStartedText);
}

TEST_F(CombatEdge, ClientWithoutHeadlessCarriesOnlyClient) {
  nevr_combat_edge::OnFrame(false, false);
  EXPECT_EQ(g.offerFlags, kClientFlags) << "a windowed client carries NEVR_HOST_IS_CLIENT alone";
}

TEST_F(CombatEdge, ContextOwnsTheEdgeAndCarriesTheBroadcastCalls) {
  nevr_combat_edge::OnFrame(true, false);
  EXPECT_EQ(g.offerPluginId, kOwnerId) << "the edge's context must name the combat owner before the host copies it";
  nevr_combat::WindowsHost* host = nevr_combat_edge::Host();
  ASSERT_NE(host, nullptr);
  EXPECT_EQ(host->Listen(kListenedType, Handler, nullptr), nevr_combat::HostStatus::kOk);
  EXPECT_EQ(g.listenCalls, 1) << "the listen did not reach the host's broadcast call";
  EXPECT_EQ(g.listenPluginId, kOwnerId);
  EXPECT_EQ(g.listenType, kListenedType);
}

TEST_F(CombatEdge, EveryFrameAfterTheFirstTicksTheEdge) {
  nevr_combat_edge::OnFrame(true, false);
  nevr_combat::WindowsHost* host = nevr_combat_edge::Host();
  ASSERT_NE(host, nullptr);
  g.listenAnswer = NEVR_BROADCAST_NOT_READY;
  EXPECT_EQ(host->Listen(kListenedType, Handler, nullptr), nevr_combat::HostStatus::kNotReady);
  ASSERT_EQ(g.listenCalls, 1);

  // The host is up on the next frame: the frame's Tick retries the pending listen once, and binds it.
  g.listenAnswer = NEVR_BROADCAST_OK;
  nevr_combat_edge::OnFrame(true, false);
  EXPECT_EQ(g.listenCalls, 2) << "the frame did not tick the edge: the pending listen was not retried";
  EXPECT_EQ(CountLines(kBoundNeedle), kOnce);

  // Nothing is pending now: a further frame makes no host call and writes nothing new.
  nevr_combat_edge::OnFrame(true, false);
  nevr_combat_edge::OnFrame(true, false);
  EXPECT_EQ(g.listenCalls, 2) << "a bound listener was asked again";
  EXPECT_EQ(CountLines(kBoundNeedle), kOnce);
}

TEST_F(CombatEdge, ClientBoundRecordNamesTheClient) {
  nevr_combat_edge::OnFrame(false, false);
  nevr_combat::WindowsHost* host = nevr_combat_edge::Host();
  ASSERT_NE(host, nullptr);
  g.listenAnswer = NEVR_BROADCAST_NOT_READY;
  EXPECT_EQ(host->Listen(kListenedType, Handler, nullptr), nevr_combat::HostStatus::kNotReady);
  g.listenAnswer = NEVR_BROADCAST_OK;
  nevr_combat_edge::OnFrame(false, false);
  const LoggedLine* bound = FindLine(kBoundNeedle);
  ASSERT_NE(bound, nullptr);
  EXPECT_NE(bound->text.find("role=client"), std::string::npos) << bound->text;
}

TEST_F(CombatEdge, StartedRecordIsWrittenOnceAtInfo) {
  for (std::size_t frame = 0; frame < kFrames; ++frame) nevr_combat_edge::OnFrame(true, false);
  EXPECT_EQ(CountLines(kStartedNeedle), kOnce);
  const LoggedLine* started = FindLine(kStartedNeedle);
  ASSERT_NE(started, nullptr);
  EXPECT_EQ(started->level, EchoVR::LogLevel::Info);
  // The record states what it means for an operator (logging.md, Category G): the core ticks, and no listener exists yet.
  EXPECT_NE(started->text.find(kStartedConsequence), std::string::npos) << started->text;
}

TEST_F(CombatEdge, ShutdownDropsTheCombatListenersAndTheEdge) {
  nevr_combat_edge::OnFrame(true, false);
  nevr_combat_edge::Shutdown();
  EXPECT_EQ(g.removeCalls, 1);
  EXPECT_EQ(g.removedId, kOwnerId) << "the listeners removed must be the combat owner's";
  EXPECT_EQ(nevr_combat_edge::Host(), nullptr);
}

// The listeners point at the host, so they must go while the host still exists: RemoveListeners sees a live edge.
TEST_F(CombatEdge, ShutdownRemovesTheListenersWhileTheEdgeIsAlive) {
  nevr_combat_edge::OnFrame(true, false);
  nevr_combat_edge::Shutdown();
  EXPECT_EQ(g.removeCalls, 1);
  EXPECT_TRUE(g.hostAliveAtRemove) << "the edge was destroyed before its listeners were removed";
}

// An owner's destruction would run at DLL detach, under the loader lock, after ExitProcess ended the other threads: it must take
// no lock and write nothing, so it makes no broadcast call (RemoveListeners takes the dispatch table's mutex and logs) and
// writes no line. Built here as a local owner, so the destructor runs inside the case. The runtime's own owner is never
// destroyed at all (the wiring test pins the leak).
TEST_F(CombatEdge, OwnerDestructorMakesNoBroadcastCallAndWritesNothing) {
  NevrGameContext ctx = {};
  ctx.ctx_size = sizeof(NevrGameContext);
  ctx.plugin_id = kOwnerId;
  std::size_t linesBefore = 0;
  {
    nevr_combat_edge::detail::EdgeOwner owner;
    owner.Create(&ctx, "client");
    ASSERT_NE(owner.Host(), nullptr);
    linesBefore = g.lines.size();
  }
  EXPECT_EQ(g.removeCalls, static_cast<int>(kNone)) << "the owner's destructor removed listeners (a lock and a log line at detach)";
  EXPECT_EQ(g.lines.size(), linesBefore) << "the owner's destructor wrote a line";
}

TEST_F(CombatEdge, FramesAfterShutdownCreateNothing) {
  nevr_combat_edge::OnFrame(true, false);
  nevr_combat_edge::Shutdown();
  for (std::size_t frame = 0; frame < kFrames; ++frame) nevr_combat_edge::OnFrame(true, false);
  EXPECT_EQ(g.offers, 1) << "a frame after Shutdown built a second edge";
  EXPECT_EQ(CountLines(kStartedNeedle), kOnce);
  EXPECT_EQ(nevr_combat_edge::Host(), nullptr);
  EXPECT_EQ(g.removeCalls, 1) << "a frame after Shutdown removed listeners again";
}

TEST_F(CombatEdge, ShutdownBeforeTheFirstFrameRemovesNothingAndStopsTheEdge) {
  nevr_combat_edge::Shutdown();
  EXPECT_EQ(g.removeCalls, kNone) << "with no edge there are no listeners to remove";
  nevr_combat_edge::OnFrame(true, false);
  EXPECT_EQ(nevr_combat_edge::Host(), nullptr);
  EXPECT_EQ(g.offers, 0);
}

TEST_F(CombatEdge, ShutdownTwiceRemovesOnce) {
  nevr_combat_edge::OnFrame(true, false);
  nevr_combat_edge::Shutdown();
  nevr_combat_edge::Shutdown();
  EXPECT_EQ(g.removeCalls, static_cast<int>(kOnce)) << "a second Shutdown removed the listeners again";
}

// ---- the OVERCHARGE messages' registration (combat/overcharge/overcharge.h; nothing in the runtime calls InstallOvercharge yet)

namespace {

constexpr std::size_t kOverchargeTypes = 3;
constexpr std::uint64_t kUsingPeer = 5;
constexpr std::uint32_t kUsingHandle = 1234;
constexpr std::uint32_t kUsingPermille = 90;
constexpr std::uint32_t kUsingSeconds = 12;
constexpr char kNotForClientNeedle[] = "reason=not_for_client";
constexpr char kRefusedNeedle[] = "message refused";

bool HasListenFor(std::uint64_t type) {
  for (const ListenCall& call : g.listens) {
    if (call.type == type) return true;
  }
  return false;
}

// Delivers `body` to the handler the edge registered for `type`, as the host's broadcaster would.
void DeliverToEdge(std::uint64_t type, std::uint64_t sender, const std::string& body) {
  for (const ListenCall& call : g.listens) {
    if (call.type != type) continue;
    call.handler(call.user, sender, type, body.data(), body.size());
    return;
  }
  FAIL() << "no listener was registered for the type";
}

std::string AUseBody() {
  return nevr_combat::overcharge::EncodeOverchargeUse(
      nevr_combat::overcharge::OverchargeUse{kUsingHandle, kUsingPermille, kUsingSeconds, false});
}

}  // namespace

TEST_F(CombatEdge, OverchargeInstallBeforeTheFirstFrameRegistersNothing) {
  EXPECT_EQ(nevr_combat_edge::InstallOvercharge(true), nevr_combat_edge::OverchargeInstall::kNoEdge);
  EXPECT_EQ(g.listenCalls, 0);
  EXPECT_EQ(nevr_combat_edge::Overcharge(), nullptr);
}

TEST_F(CombatEdge, OverchargeInstallWithNoEdgeIsNoEdgeWhateverTheSwitchSays) {
  EXPECT_EQ(nevr_combat_edge::InstallOvercharge(false), nevr_combat_edge::OverchargeInstall::kNoEdge);
  nevr_combat_edge::detail::EdgeOwner owner;
  EXPECT_EQ(owner.InstallOvercharge(), nevr_combat_edge::OverchargeInstall::kNoEdge);
  EXPECT_EQ(owner.Overcharge(), nullptr);
}

TEST_F(CombatEdge, OverchargeInstallWithTheSwitchOffRegistersNothingAndLeavesTheTypesFree) {
  nevr_combat_edge::OnFrame(true, false);
  EXPECT_EQ(nevr_combat_edge::InstallOvercharge(false), nevr_combat_edge::OverchargeInstall::kSwitchOff);
  EXPECT_EQ(g.listenCalls, 0) << "the switch is off: no type may be registered";
  EXPECT_EQ(nevr_combat_edge::Overcharge(), nullptr);
}

TEST_F(CombatEdge, OverchargeInstallRegistersTheThreeTypesUnderTheCombatOwnerOnce) {
  nevr_combat_edge::OnFrame(true, false);
  EXPECT_EQ(nevr_combat_edge::InstallOvercharge(true), nevr_combat_edge::OverchargeInstall::kRegistered);
  EXPECT_EQ(g.listens.size(), kOverchargeTypes);
  EXPECT_TRUE(HasListenFor(nevr_combat::kOverchargeUseType));
  EXPECT_TRUE(HasListenFor(nevr_combat::kOverchargeLinkType));
  EXPECT_TRUE(HasListenFor(nevr_combat::kOverchargeUnlinkType));
  EXPECT_EQ(g.listenPluginId, kOwnerId);
  EXPECT_NE(nevr_combat_edge::Overcharge(), nullptr);
  EXPECT_EQ(nevr_combat_edge::InstallOvercharge(true), nevr_combat_edge::OverchargeInstall::kAlreadyInstalled);
  EXPECT_EQ(g.listens.size(), kOverchargeTypes) << "a second install asked the host again";
}

TEST_F(CombatEdge, OverchargeInstallWaitsForABroadcasterThatIsNotUpAndRefusesAFinalAnswer) {
  nevr_combat_edge::OnFrame(true, false);
  g.listenAnswer = NEVR_BROADCAST_NOT_READY;
  EXPECT_EQ(nevr_combat_edge::InstallOvercharge(true), nevr_combat_edge::OverchargeInstall::kRegistered)
      << "a type waiting for the broadcaster is registered, not refused";
  nevr_combat_edge::detail::ForgetForTest();

  g = Recorded{};
  nevr_combat_edge::OnFrame(true, false);
  g.listenAnswer = NEVR_BROADCAST_NOT_OFFERED;
  EXPECT_EQ(nevr_combat_edge::InstallOvercharge(true), nevr_combat_edge::OverchargeInstall::kRefused);
}

TEST_F(CombatEdge, OverchargeInstallIsRefusedWhenAnyOneOfTheThreeTypesIsRefusedForGood) {
  for (const std::uint64_t type : {nevr_combat::kOverchargeUseType, nevr_combat::kOverchargeLinkType, nevr_combat::kOverchargeUnlinkType}) {
    SCOPED_TRACE(type);
    g = Recorded{};
    nevr_combat_edge::detail::ForgetForTest();
    nevr_combat_edge::OnFrame(true, false);
    g.refuseType = type;
    g.refuseAnswer = NEVR_BROADCAST_DUPLICATE_TYPE;
    EXPECT_EQ(nevr_combat_edge::InstallOvercharge(true), nevr_combat_edge::OverchargeInstall::kRefused);
  }
}

// The damage path reads the OVERCHARGE rules through nevr_combat::binding_process_damage_pass::g_rules, which the cutover wires from the frame
// (combat.cpp, overcharge_cutover::OnFrame). The edge clears that pointer before it frees the messages that own the rules.
TEST_F(CombatEdge, ShutdownClearsTheRulesPointerTheDamagePathReads) {
  nevr_combat_edge::OnFrame(true, false);
  ASSERT_EQ(nevr_combat_edge::InstallOvercharge(true), nevr_combat_edge::OverchargeInstall::kRegistered);
  ASSERT_NE(nevr_combat_edge::Overcharge(), nullptr);
  nevr_combat::binding_process_damage_pass::g_rules = &nevr_combat_edge::Overcharge()->Rules();
  nevr_combat_edge::Shutdown();
  EXPECT_EQ(nevr_combat::binding_process_damage_pass::g_rules, nullptr) << "the damage path would read rules whose messages were just freed";
}

TEST_F(CombatEdge, ForgetClearsTheRulesPointerTheDamagePathReads) {
  nevr_combat_edge::OnFrame(true, false);
  ASSERT_EQ(nevr_combat_edge::InstallOvercharge(true), nevr_combat_edge::OverchargeInstall::kRegistered);
  ASSERT_NE(nevr_combat_edge::Overcharge(), nullptr);
  nevr_combat::binding_process_damage_pass::g_rules = &nevr_combat_edge::Overcharge()->Rules();
  nevr_combat_edge::detail::ForgetForTest();
  EXPECT_EQ(nevr_combat::binding_process_damage_pass::g_rules, nullptr) << "the damage path would read rules whose messages were just freed";
}

TEST_F(CombatEdge, OverchargeListenersOfAServerEdgeOpenTheSendersWindow) {
  nevr_combat_edge::OnFrame(true, false);
  ASSERT_EQ(nevr_combat_edge::InstallOvercharge(true), nevr_combat_edge::OverchargeInstall::kRegistered);
  DeliverToEdge(nevr_combat::kOverchargeUseType, kUsingPeer, AUseBody());
  ASSERT_NE(nevr_combat_edge::Overcharge(), nullptr);
  EXPECT_TRUE(nevr_combat_edge::Overcharge()->Rules().WindowOpen(kUsingPeer, GetTickCount64()));
  EXPECT_EQ(CountLines(kNotForClientNeedle), kNone);
}

TEST_F(CombatEdge, OverchargeListenersOfAClientEdgeRefuseTheRequestsAsNotForClient) {
  nevr_combat_edge::OnFrame(false, false);
  ASSERT_EQ(nevr_combat_edge::InstallOvercharge(true), nevr_combat_edge::OverchargeInstall::kRegistered);
  DeliverToEdge(nevr_combat::kOverchargeUseType, kUsingPeer, AUseBody());
  ASSERT_NE(nevr_combat_edge::Overcharge(), nullptr);
  EXPECT_FALSE(nevr_combat_edge::Overcharge()->Rules().WindowOpen(kUsingPeer, GetTickCount64()));
  const LoggedLine* refused = FindLine(kRefusedNeedle);
  ASSERT_NE(refused, nullptr);
  EXPECT_NE(refused->text.find(kNotForClientNeedle), std::string::npos) << refused->text;
  EXPECT_NE(refused->text.find("role=client"), std::string::npos) << refused->text;
}

TEST_F(CombatEdge, ShutdownDropsTheOverchargeMessagesAfterTheirListeners) {
  nevr_combat_edge::OnFrame(true, false);
  ASSERT_EQ(nevr_combat_edge::InstallOvercharge(true), nevr_combat_edge::OverchargeInstall::kRegistered);
  nevr_combat_edge::Shutdown();
  EXPECT_EQ(g.removeCalls, 1);
  EXPECT_EQ(nevr_combat_edge::Overcharge(), nullptr);
  EXPECT_EQ(nevr_combat_edge::InstallOvercharge(true), nevr_combat_edge::OverchargeInstall::kNoEdge);
}
