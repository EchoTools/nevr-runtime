// Tests for the PC binding of CR15NetHealBubbleCS::Update (src/runtime/combat/bindings/heal_bubble_update.cpp). The binding includes
// the body (cr15_net_heal_bubble_cs_update.cpp, kept byte for byte) and defines what the PC build supplies: the out-of-line calls
// and the install gate. Each test ties the binding to the pins of src/combat/medigun/heal_bubble_update_targets.h, or runs the
// binding's detour on fake objects laid out at the offsets the body reads. Every fake records its arguments and its `this` in
// variables of its own.
//
// Not exercised: the PC functions themselves (the adapters call fakes), the vtable slot 0x1c8 against the body's 0x1d0 (the
// install gate lists it as open), and the dead-bubble branch of the body (src/combat/medigun/tests/cr15_net_heal_bubble_cs_update_test.cpp).
#include "runtime/combat/bindings/heal_bubble_update.cpp"

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string_view>
#include <vector>

namespace bhu = nevr_combat::binding_heal_bubble_update;
namespace ne = bhu::NRadEngine;
namespace nrg = ne::NRadGame;
namespace tg = nevr_combat_medigun;

// The body's virtual destructor is declared, and defined by the translation unit that builds a system object.
bhu::NRadEngine::SComponentSystemView::~SComponentSystemView() {}

namespace {

// ---- fixture values: distinct where a swap or a misread would otherwise pass ------------------------------------------------
constexpr std::uint64_t kSpaceId = 0x5A5A0001ULL;
constexpr std::uint64_t kOwnerValue = 0x1002ULL;
constexpr std::uint64_t kOwnerDecoy = 0x1001ULL;
constexpr std::uint64_t kPeerValue = 0x77ULL;
constexpr std::uint64_t kDataSize = 0x1234ULL;
constexpr std::uint64_t kFlagsValue = 0x99ULL;
constexpr std::uint64_t kNoNetActor = ~std::uint64_t{0};
constexpr std::uint16_t kOwnerIndex = 2;
constexpr std::uint16_t kSparseIndex = 5;
constexpr std::uint16_t kRecordSlot = 1;
constexpr std::uint16_t kGeneration = 0x11;
constexpr std::uint16_t kInvalidHandleIndex = 0xffff;
constexpr std::size_t kCiCount = 3;
constexpr std::size_t kSparseCount = 8;
constexpr std::size_t kOwnerRecords = 4;
constexpr std::uint16_t kOneRecord = 1;
constexpr unsigned kSendEventOne = 1;
constexpr unsigned kSendEventProbe = 0x55;
constexpr float kMinHeal = 1.5f;
constexpr float kTimeToMax = 2.5f;
constexpr float kSelfHeal = 3.5f;
constexpr float kMaxHeal = 4.5f;
constexpr float kHealAmount = 5.5f;
constexpr float kHealDuration = 6.5f;
constexpr float kHealRadius = 7.5f;
constexpr float kShortDuration = 0.25f;
constexpr float kLongDuration = 100.0f;
constexpr float kSpaceDelta = 0.125f;
constexpr float kGlobalDelta = 0.5f;
constexpr float kStartTimer = 1.0f;
constexpr float kUpdateProbeDt = 0.75f;
constexpr std::uint8_t kStatusActive = 1;
constexpr std::uint8_t kFlagSet = 1;
constexpr std::uint8_t kFlipMask = 0xff;

// ---- the recorders: one variable for each argument of each fake ---------------------------------------------------------------
struct Recorded {
  int net_game_calls = 0;
  const nrg::CR15Game* net_game_game = nullptr;
  nrg::CR15NetGame* net_game_result = nullptr;
  int peer_calls = 0;
  const nrg::CR15NetGame* peer_self = nullptr;
  int broadcast_calls = 0;
  nrg::CR15NetGame* broadcast_self = nullptr;
  const void* broadcast_message = nullptr;
  const void* broadcast_data = nullptr;
  std::uint64_t broadcast_size = 0;
  std::uint64_t broadcast_peer = 0;
  std::uint64_t broadcast_flags = 0;
  nrg::SR15NetHealBubbleParamUpdate broadcast_copy{};
  int clock_calls = 0;
  const ne::CncaGameSpace* clock_self = nullptr;
  int active_calls = 0;
  nrg::CR15NetHealBubbleCS* active_self = nullptr;
  ne::SCompactPoolHandle active_handle{};
  float active_dt = 0.0f;
  int deactivate_calls = 0;
  nrg::CR15NetHealBubbleCS* deactivate_self = nullptr;
  ne::SCompactPoolHandle deactivate_handle{};
  unsigned deactivate_send = 0;
};
Recorded g_rec;

nrg::CR15NetGame g_net_game_object;
ne::CClock g_returned_clock{};

nrg::CR15NetGame* FakeGetNetGame(const nrg::CR15Game* game) {
  ++g_rec.net_game_calls;
  g_rec.net_game_game = game;
  return &g_net_game_object;
}
ne::SPeer FakeAuthorityPeer(const nrg::CR15NetGame* self) {
  ++g_rec.peer_calls;
  g_rec.peer_self = self;
  return ne::SPeer{kPeerValue};
}
void FakeBroadcast(nrg::CR15NetGame* self, const void* message, const void* data, std::uint64_t size, std::uint64_t peer,
                   std::uint64_t flags) {
  ++g_rec.broadcast_calls;
  g_rec.broadcast_self = self;
  g_rec.broadcast_message = message;
  g_rec.broadcast_data = data;
  g_rec.broadcast_size = size;
  g_rec.broadcast_peer = peer;
  g_rec.broadcast_flags = flags;
  std::memcpy(&g_rec.broadcast_copy, message, sizeof(g_rec.broadcast_copy));
}
ne::CClock* FakeGlobalClock(const ne::CncaGameSpace* self) {
  ++g_rec.clock_calls;
  g_rec.clock_self = self;
  return &g_returned_clock;
}
void FakeUpdateActive(nrg::CR15NetHealBubbleCS* self, ne::SCompactPoolHandle handle, float dt) {
  ++g_rec.active_calls;
  g_rec.active_self = self;
  g_rec.active_handle = handle;
  g_rec.active_dt = dt;
}
void FakeDeactivate(nrg::CR15NetHealBubbleCS* self, ne::SCompactPoolHandle handle, unsigned int send_event) {
  ++g_rec.deactivate_calls;
  g_rec.deactivate_self = self;
  g_rec.deactivate_handle = handle;
  g_rec.deactivate_send = send_event;
}

void InstallFakes() {
  bhu::g_pc.get_net_game = &FakeGetNetGame;
  bhu::g_pc.authority_peer = &FakeAuthorityPeer;
  bhu::g_pc.broadcast = &FakeBroadcast;
  bhu::g_pc.global_clock = &FakeGlobalClock;
  bhu::g_pc.update_active = &FakeUpdateActive;
  bhu::g_pc.deactivate = &FakeDeactivate;
}

class BindingTest : public ::testing::Test {
 protected:
  void SetUp() override {
    g_rec = Recorded{};
    g_returned_clock = ne::CClock{};
    g_returned_clock.timedelta = kGlobalDelta;
    bhu::g_pc = bhu::PcFunctions{};
  }
  void TearDown() override { bhu::g_pc = bhu::PcFunctions{}; }
};

// The heal system the detour runs on: one live record (loop index 0) whose handle maps through the sparse table to a record
// slot, and a space with a clock of its own.
struct HealWorld {
  std::vector<nrg::SR15NetHealBubbleCI> cis = std::vector<nrg::SR15NetHealBubbleCI>(kCiCount);
  std::vector<std::uint16_t> compact_to_sparse = std::vector<std::uint16_t>(kSparseCount);
  std::vector<ne::SHandleEntry> handle_map = std::vector<ne::SHandleEntry>(kSparseCount);
  std::vector<std::uint64_t> owner_table = std::vector<std::uint64_t>(kOwnerRecords * (tg::kOwnerRecordStride / sizeof(std::uint64_t)));
  std::uint8_t* owners_base = nullptr;
  nrg::CR15Game game{};
  ne::CClock space_clock{};
  ne::CncaGameSpace space{};
  nrg::CR15NetHealBubbleCS cs{};

  HealWorld() {
    space.id = kSpaceId;
    space.game = &game;
    space.clock = &space_clock;
    space_clock.timedelta = kSpaceDelta;
    owner_table[kOwnerIndex * (tg::kOwnerRecordStride / sizeof(std::uint64_t))] = kOwnerValue;
    owner_table[(kOwnerIndex - 1) * (tg::kOwnerRecordStride / sizeof(std::uint64_t))] = kOwnerDecoy;
    owners_base = reinterpret_cast<std::uint8_t*>(owner_table.data());
    compact_to_sparse[0] = kSparseIndex;
    handle_map[kSparseIndex].slot = kRecordSlot;
    handle_map[kSparseIndex].generation = kGeneration;
    cs.m_gamespace = &space;
    cs.m_owners = &owners_base;
    cs.m_handlemap = handle_map.data();
    cs.m_compacttosparse = compact_to_sparse.data();
    cs.m_count = kOneRecord;
    cs.m_data = cis.data();
    nrg::SR15NetHealBubbleCI& ci = cis[0];
    ci.hnetactor.handle.index = kInvalidHandleIndex;
    ci.owner = kOwnerIndex;
    ci.minhealamount = kMinHeal;
    ci.timetomaxheal = kTimeToMax;
    ci.selfhealmult = kSelfHeal;
    ci.maxhealamount = kMaxHeal;
    ci.healamount = kHealAmount;
    ci.healduration = kHealDuration;
    ci.healradius = kHealRadius;
  }
};

template <typename T, typename U>
std::size_t OffsetOf(const T& object, const U& member) {
  return static_cast<std::size_t>(reinterpret_cast<const char*>(&member) - reinterpret_cast<const char*>(&object));
}

}  // namespace

// ---- layouts: the body's structs sit where the pins say the PC binary reads them ---------------------------------------------

TEST_F(BindingTest, HealSystemFieldsAreWhereThePinsSayTheBinaryReadsThem) {
  nrg::CR15NetHealBubbleCS cs{};
  EXPECT_EQ(OffsetOf(cs, cs.m_gamespace), tg::kCsGameSpace);
  EXPECT_EQ(OffsetOf(cs, cs.m_owners), tg::kCsOwners);
  EXPECT_EQ(OffsetOf(cs, cs.m_handlemap), tg::kSystemHandleMap);
  EXPECT_EQ(OffsetOf(cs, cs.m_compacttosparse), tg::kCsCompactToSparse);
  EXPECT_EQ(OffsetOf(cs, cs.m_count), tg::kCsCount);
  EXPECT_EQ(OffsetOf(cs, cs.m_data), tg::kSystemRecords);
}

TEST_F(BindingTest, BubbleRecordFieldsAreWhereThePinsSayTheBinaryReadsThem) {
  nrg::SR15NetHealBubbleCI ci{};
  EXPECT_EQ(sizeof(ci), tg::kCiStride);
  EXPECT_EQ(OffsetOf(ci, ci.hnetactor.cs), tg::kCiNetActorSystem);
  EXPECT_EQ(OffsetOf(ci, ci.hnetactor.handle), tg::kCiNetActorHandle);
  EXPECT_EQ(OffsetOf(ci, ci.hdamageable.cs), tg::kCiDamageableSystem);
  EXPECT_EQ(OffsetOf(ci, ci.hdamageable.handle), tg::kCiDamageableHandle);
  EXPECT_EQ(OffsetOf(ci, ci.healamount), tg::kCiHealAmount);
  EXPECT_EQ(OffsetOf(ci, ci.healduration), tg::kCiHealDuration);
  EXPECT_EQ(OffsetOf(ci, ci.healradius), tg::kCiHealRadius);
  EXPECT_EQ(OffsetOf(ci, ci.selfhealmult), tg::kCiSelfHealMult);
  EXPECT_EQ(OffsetOf(ci, ci.maxhealamount), tg::kCiMaxHealAmount);
  EXPECT_EQ(OffsetOf(ci, ci.minhealamount), tg::kCiMinHealAmount);
  EXPECT_EQ(OffsetOf(ci, ci.timetomaxheal), tg::kCiTimeToMaxHeal);
  EXPECT_EQ(OffsetOf(ci, ci.currenttimer), tg::kCiCurrentTimer);
  EXPECT_EQ(OffsetOf(ci, ci.status), tg::kCiStatus);
  EXPECT_EQ(OffsetOf(ci, ci.paramsdirty), tg::kCiParamsDirty);
  EXPECT_EQ(OffsetOf(ci, ci.owner), tg::kCiOwner);
}

TEST_F(BindingTest, DamageableSystemViewFieldsAreWhereThePinsSayTheBinaryReadsThem) {
  ne::SComponentSystemView system;
  EXPECT_EQ(OffsetOf(system, system.owners), tg::kDamOwners);
  EXPECT_EQ(OffsetOf(system, system.handlemap), tg::kSystemHandleMap);
  EXPECT_EQ(OffsetOf(system, system.compact), tg::kDamCompact);
  EXPECT_EQ(OffsetOf(system, system.records), tg::kSystemRecords);
  EXPECT_EQ(OffsetOf(system, system.data), tg::kDamData);
}

TEST_F(BindingTest, GameSpaceAndClockFieldsAreWhereThePinsSayTheBinaryReadsThem) {
  ne::CncaGameSpace space{};
  EXPECT_EQ(OffsetOf(space, space.game), tg::kGameSpaceGame);
  EXPECT_EQ(OffsetOf(space, space.clock), tg::kGameSpaceClock);
  EXPECT_EQ(OffsetOf(space, space.id), tg::kGameSpaceId);
  ne::CClock clock{};
  EXPECT_EQ(OffsetOf(clock, clock.timedelta), tg::kClockTimedelta);
}

TEST_F(BindingTest, ReliableFlagIsTheValueThePcLoadsFromItsReadOnlyQword) {
  EXPECT_EQ(ne::CBroadcaster::kReliable, bhu::kBroadcastFlagsValue);
  EXPECT_EQ(bhu::kBroadcastFlagsValue, ~std::uint64_t{0});
}

// ---- the adapters ---------------------------------------------------------------------------------------------------------

TEST_F(BindingTest, NetGameAdapterPassesTheGameAndReturnsTheNetGame) {
  InstallFakes();
  nrg::CR15Game game{};
  nrg::CR15NetGame* result = game.NetGameMT();
  EXPECT_EQ(g_rec.net_game_calls, 1);
  EXPECT_EQ(g_rec.net_game_game, &game);
  EXPECT_EQ(result, &g_net_game_object);
}

TEST_F(BindingTest, NetGameAdapterWithNoPcFunctionReturnsAnObjectToCallThrough) {
  nrg::CR15Game game{};
  EXPECT_NE(game.NetGameMT(), nullptr);
}

TEST_F(BindingTest, ServerAdapterPassesThisAndReturnsThePeer) {
  InstallFakes();
  nrg::CR15NetGame net_game;
  const ne::SPeer peer = net_game.Server();
  EXPECT_EQ(g_rec.peer_calls, 1);
  EXPECT_EQ(g_rec.peer_self, &net_game);
  EXPECT_EQ(peer.value, kPeerValue);
}

TEST_F(BindingTest, ServerAdapterWithNoPcFunctionReturnsTheZeroPeer) {
  nrg::CR15NetGame net_game;
  EXPECT_EQ(net_game.Server().value, 0u);
}

TEST_F(BindingTest, BroadcastAdapterPassesEveryArgumentInThePcOrder) {
  InstallFakes();
  nrg::CR15NetGame net_game;
  nrg::SR15NetHealBubbleParamUpdate message{};
  message.gamespace = kSpaceId;
  std::uint8_t data = 0;
  net_game.Broadcast<nrg::SR15NetHealBubbleParamUpdate>(message, &data, kDataSize, ne::SPeer{kPeerValue}, kFlagsValue);
  EXPECT_EQ(g_rec.broadcast_calls, 1);
  EXPECT_EQ(g_rec.broadcast_self, &net_game);
  EXPECT_EQ(g_rec.broadcast_message, &message);
  EXPECT_EQ(g_rec.broadcast_data, &data);
  EXPECT_EQ(g_rec.broadcast_size, kDataSize);
  EXPECT_EQ(g_rec.broadcast_peer, kPeerValue);
  EXPECT_EQ(g_rec.broadcast_flags, kFlagsValue);
  EXPECT_EQ(g_rec.broadcast_copy.gamespace, kSpaceId);
}

TEST_F(BindingTest, BroadcastAdapterWithNoPcFunctionSendsNothing) {
  nrg::CR15NetGame net_game;
  nrg::SR15NetHealBubbleParamUpdate message{};
  net_game.Broadcast<nrg::SR15NetHealBubbleParamUpdate>(message, nullptr, 0, ne::SPeer{kPeerValue}, kFlagsValue);
  EXPECT_EQ(g_rec.broadcast_calls, 0);
}

TEST_F(BindingTest, GlobalClockAdapterPassesThisAndReturnsTheClock) {
  InstallFakes();
  ne::CncaGameSpace space{};
  ne::CClock* clock = space.GlobalClock();
  EXPECT_EQ(g_rec.clock_calls, 1);
  EXPECT_EQ(g_rec.clock_self, &space);
  EXPECT_EQ(clock, &g_returned_clock);
}

TEST_F(BindingTest, GlobalClockAdapterWithNoPcFunctionReturnsAZeroClock) {
  ne::CncaGameSpace space{};
  ne::CClock* clock = space.GlobalClock();
  ASSERT_NE(clock, nullptr);
  EXPECT_EQ(clock->timedelta, 0.0f);
}

TEST_F(BindingTest, UpdateActiveAdapterPassesThisHandleAndDelta) {
  InstallFakes();
  nrg::CR15NetHealBubbleCS cs{};
  ne::SCompactPoolHandle handle;
  handle.index = kSparseIndex;
  handle.generation = kGeneration;
  cs.UpdateActiveHealBubble(handle, kUpdateProbeDt);
  EXPECT_EQ(g_rec.active_calls, 1);
  EXPECT_EQ(g_rec.active_self, &cs);
  EXPECT_EQ(g_rec.active_handle.index, kSparseIndex);
  EXPECT_EQ(g_rec.active_handle.generation, kGeneration);
  EXPECT_EQ(g_rec.active_dt, kUpdateProbeDt);
}

TEST_F(BindingTest, DeactivateAdapterPassesThisHandleAndSendEvent) {
  InstallFakes();
  nrg::CR15NetHealBubbleCS cs{};
  ne::SCompactPoolHandle handle;
  handle.index = kSparseIndex;
  handle.generation = kGeneration;
  cs.DeactivateHealBubbleLocally(handle, kSendEventProbe);
  EXPECT_EQ(g_rec.deactivate_calls, 1);
  EXPECT_EQ(g_rec.deactivate_self, &cs);
  EXPECT_EQ(g_rec.deactivate_handle.index, kSparseIndex);
  EXPECT_EQ(g_rec.deactivate_handle.generation, kGeneration);
  EXPECT_EQ(g_rec.deactivate_send, kSendEventProbe);
}

TEST_F(BindingTest, UpdateActiveAndDeactivateWithNoPcFunctionDoNothing) {
  nrg::CR15NetHealBubbleCS cs{};
  ne::SCompactPoolHandle handle{};
  cs.UpdateActiveHealBubble(handle, kUpdateProbeDt);
  cs.DeactivateHealBubbleLocally(handle, kSendEventProbe);
  EXPECT_EQ(g_rec.active_calls, 0);
  EXPECT_EQ(g_rec.deactivate_calls, 0);
}

// ---- the install gate ------------------------------------------------------------------------------------------------------

TEST_F(BindingTest, GateChecksTheWholePinnedPrologue) {
  EXPECT_EQ(bhu::kPrologueBytesChecked, tg::kPrologueBytes.size());
  EXPECT_EQ(bhu::kPrologueBytesChecked, tg::kPrologueSize);
}

TEST_F(BindingTest, GateInstallsOnlyWhenThePrologueMatchesAndNothingIsOpen) {
  const std::array<std::uint8_t, tg::kPrologueSize> live = tg::kPrologueBytes;
  const bhu::InstallCheck check = bhu::CheckInstall(live.data(), 0);
  EXPECT_EQ(check.result, bhu::InstallResult::kInstall);
  EXPECT_EQ(check.first_difference, bhu::kPrologueBytesChecked);
}

TEST_F(BindingTest, GateRefusesAChangedPrologueByteAtEveryPositionAndNamesIt) {
  for (std::size_t i = 0; i < tg::kPrologueSize; ++i) {
    SCOPED_TRACE(i);
    std::array<std::uint8_t, tg::kPrologueSize> live = tg::kPrologueBytes;
    live[i] = static_cast<std::uint8_t>(live[i] ^ kFlipMask);
    const bhu::InstallCheck check = bhu::CheckInstall(live.data(), 0);
    EXPECT_EQ(check.result, bhu::InstallResult::kPrologueMismatch);
    EXPECT_EQ(check.first_difference, i);
  }
}

TEST_F(BindingTest, GateNamesTheFirstOfTwoChangedBytes) {
  std::array<std::uint8_t, tg::kPrologueSize> live = tg::kPrologueBytes;
  live[tg::kPrologueBoundary] = static_cast<std::uint8_t>(live[tg::kPrologueBoundary] ^ kFlipMask);
  live[tg::kPrologueBoundary - 1] = static_cast<std::uint8_t>(live[tg::kPrologueBoundary - 1] ^ kFlipMask);
  const bhu::InstallCheck check = bhu::CheckInstall(live.data(), 0);
  EXPECT_EQ(check.first_difference, tg::kPrologueBoundary - 1);
}

TEST_F(BindingTest, GateReportsAMismatchBeforeAnOpenFact) {
  std::array<std::uint8_t, tg::kPrologueSize> live = tg::kPrologueBytes;
  live[0] = static_cast<std::uint8_t>(live[0] ^ kFlipMask);
  const bhu::InstallCheck check = bhu::CheckInstall(live.data(), bhu::kUnestablishedCallees.size());
  EXPECT_EQ(check.result, bhu::InstallResult::kPrologueMismatch);
}

TEST_F(BindingTest, GateRefusesWhileAnyFactIsOpen) {
  const std::array<std::uint8_t, tg::kPrologueSize> live = tg::kPrologueBytes;
  const bhu::InstallCheck all = bhu::CheckInstall(live.data(), bhu::kUnestablishedCallees.size());
  EXPECT_EQ(all.result, bhu::InstallResult::kUnestablished);
  EXPECT_EQ(all.first_difference, bhu::kPrologueBytesChecked);
  const bhu::InstallCheck one = bhu::CheckInstall(live.data(), 1);
  EXPECT_EQ(one.result, bhu::InstallResult::kUnestablished);
}

// ---- KNOWN-WRONG #2846: the open vtable-slot fact (ledger row B008 7az) ----------------------------------------------------

namespace {
constexpr std::uint64_t kExpectedPcValidVa = 0x140331990;
constexpr std::uint64_t kExpectedPcWriterVa = 0x1402D51A0;
constexpr std::size_t kExpectedBodySlot = 0x1d0;
constexpr std::size_t kExpectedPcValidSlot = 0x1c8;
constexpr std::string_view kLedgerRow = "B008 7az";
constexpr std::string_view kKnownWrongMarker = "KNOWN-WRONG #2846";
}  // namespace

TEST_F(BindingTest, PcValidAndTheSlot1d0WriterAreTwoDifferentFunctions) {
  EXPECT_NE(bhu::kPcIsComponentValidVa, bhu::kPcSlot1d0WriterVa);
}

TEST_F(BindingTest, PcValidAndTheSlot1d0WriterAreTheAddressesOfRowB008x7az) {
  EXPECT_EQ(bhu::kPcIsComponentValidVa, kExpectedPcValidVa);
  EXPECT_EQ(bhu::kPcSlot1d0WriterVa, kExpectedPcWriterVa);
}

TEST_F(BindingTest, TheBodySlotIsNotThePcValidSlot) {
  EXPECT_EQ(bhu::kBodyValidSlot, kExpectedBodySlot);
  EXPECT_EQ(tg::kVtableIsComponentValidSlot, kExpectedPcValidSlot);
  EXPECT_NE(bhu::kBodyValidSlot, tg::kVtableIsComponentValidSlot);
}

TEST_F(BindingTest, TheSlotEntryOfTheRefusalTableCitesRowB008x7az) {
  const std::string_view reason = bhu::kUnestablishedCallees[0].reason;
  EXPECT_NE(reason.find(kKnownWrongMarker), std::string_view::npos);
  EXPECT_NE(reason.find(kLedgerRow), std::string_view::npos);
}

// ---- the detour runs the body ----------------------------------------------------------------------------------------------

TEST_F(BindingTest, DetourBroadcastsTheParamUpdateOfADirtyRecordAndClearsTheFlag) {
  InstallFakes();
  HealWorld world;
  world.cis[0].paramsdirty = kFlagSet;
  bhu::HealBubbleUpdateDetour(&world.cs);
  EXPECT_EQ(g_rec.net_game_calls, 1);
  EXPECT_EQ(g_rec.net_game_game, &world.game);
  EXPECT_EQ(g_rec.peer_calls, 1);
  EXPECT_EQ(g_rec.peer_self, &g_net_game_object);
  ASSERT_EQ(g_rec.broadcast_calls, 1);
  EXPECT_EQ(g_rec.broadcast_self, &g_net_game_object);
  EXPECT_EQ(g_rec.broadcast_data, nullptr);
  EXPECT_EQ(g_rec.broadcast_size, 0u);
  EXPECT_EQ(g_rec.broadcast_peer, kPeerValue);
  EXPECT_EQ(g_rec.broadcast_flags, bhu::kBroadcastFlagsValue);
  EXPECT_EQ(g_rec.broadcast_copy.gamespace, kSpaceId);
  EXPECT_EQ(g_rec.broadcast_copy.owner, kOwnerValue);
  EXPECT_EQ(g_rec.broadcast_copy.netactor, kNoNetActor);
  EXPECT_EQ(g_rec.broadcast_copy.minhealamount, kMinHeal);
  EXPECT_EQ(g_rec.broadcast_copy.timetomaxheal, kTimeToMax);
  EXPECT_EQ(g_rec.broadcast_copy.selfhealmult, kSelfHeal);
  EXPECT_EQ(g_rec.broadcast_copy.maxhealamount, kMaxHeal);
  EXPECT_EQ(g_rec.broadcast_copy.healamount, kHealAmount);
  EXPECT_EQ(g_rec.broadcast_copy.healduration, kHealDuration);
  EXPECT_EQ(g_rec.broadcast_copy.healradius, kHealRadius);
  EXPECT_EQ(world.cis[0].paramsdirty, 0);
  EXPECT_EQ(g_rec.active_calls, 0);
  EXPECT_EQ(g_rec.deactivate_calls, 0);
}

TEST_F(BindingTest, DetourUpdatesAnActiveRecordWithTheSpaceClockAndAdvancesItsTimer) {
  InstallFakes();
  HealWorld world;
  world.cis[0].status = kStatusActive;
  world.cis[0].healduration = kLongDuration;
  world.cis[0].currenttimer = kStartTimer;
  bhu::HealBubbleUpdateDetour(&world.cs);
  EXPECT_EQ(g_rec.broadcast_calls, 0);
  EXPECT_EQ(g_rec.clock_calls, 0);
  ASSERT_EQ(g_rec.active_calls, 1);
  EXPECT_EQ(g_rec.active_self, &world.cs);
  EXPECT_EQ(g_rec.active_handle.index, kSparseIndex);
  EXPECT_EQ(g_rec.active_handle.generation, kGeneration);
  EXPECT_EQ(g_rec.active_dt, kSpaceDelta);
  EXPECT_EQ(world.cis[0].currenttimer, kStartTimer + kSpaceDelta);
  EXPECT_EQ(g_rec.deactivate_calls, 0);
}

TEST_F(BindingTest, DetourUsesTheGlobalClockWhenTheSpaceHasNone) {
  InstallFakes();
  HealWorld world;
  world.space.clock = nullptr;
  world.cis[0].status = kStatusActive;
  world.cis[0].healduration = kLongDuration;
  bhu::HealBubbleUpdateDetour(&world.cs);
  EXPECT_EQ(g_rec.clock_calls, 1);
  EXPECT_EQ(g_rec.clock_self, &world.space);
  ASSERT_EQ(g_rec.active_calls, 1);
  EXPECT_EQ(g_rec.active_dt, kGlobalDelta);
}

TEST_F(BindingTest, DetourDeactivatesARecordWhoseTimerPassesItsDuration) {
  InstallFakes();
  HealWorld world;
  world.cis[0].status = kStatusActive;
  world.cis[0].healduration = kShortDuration;
  world.cis[0].currenttimer = kStartTimer;
  bhu::HealBubbleUpdateDetour(&world.cs);
  ASSERT_EQ(g_rec.deactivate_calls, 1);
  EXPECT_EQ(g_rec.deactivate_self, &world.cs);
  EXPECT_EQ(g_rec.deactivate_handle.index, kSparseIndex);
  EXPECT_EQ(g_rec.deactivate_handle.generation, kGeneration);
  EXPECT_EQ(g_rec.deactivate_send, kSendEventOne);
}

TEST_F(BindingTest, DetourLeavesAnIdleCleanRecordAlone) {
  InstallFakes();
  HealWorld world;
  bhu::HealBubbleUpdateDetour(&world.cs);
  EXPECT_EQ(g_rec.net_game_calls, 0);
  EXPECT_EQ(g_rec.broadcast_calls, 0);
  EXPECT_EQ(g_rec.active_calls, 0);
  EXPECT_EQ(g_rec.deactivate_calls, 0);
}
