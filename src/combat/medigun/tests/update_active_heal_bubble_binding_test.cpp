// Tests for the PC binding of UpdateActiveHealBubble (src/runtime/combat/bindings/update_active_heal_bubble.cpp). The binding includes
// the REVIEW-grade body (debt B008 row 7z) and defines the stand-ins and the install gate. The "fake image" of this test is a 16-byte
// buffer standing for the bytes at the resolved target; the install itself (the hook manager call) is the cutover seam's, so the test
// proves the gate's decision, the Rule 6 text and that the detour runs the body on the object it is given.
#include "runtime/combat/bindings/update_active_heal_bubble.cpp"

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>

#include "combat/medigun/heal_bubble_update_targets.h"

namespace buahb = nevr_combat::binding_update_active_heal_bubble;
namespace ne = buahb::NRadEngine;
namespace nrg = ne::NRadGame;

namespace {

// ---- named values ---------------------------------------------------------------------------------------------------------------
constexpr std::size_t kSlots = 8;
constexpr std::uint16_t kHandleIndex = 3;     // the handle the detour is given
constexpr std::uint16_t kHandleSlot = 5;      // the slot the handle map names for it
constexpr std::uint16_t kDataIndex = 2;       // the data row the slot's instance names
constexpr std::uint16_t kOtherSlot = 0;       // what a handle index of 0 names: the wrong handle's slot
constexpr std::int64_t kComponentWanted = 0x0A0A0001;
constexpr std::int64_t kComponentOther = 0x0A0A0002;
constexpr std::int64_t kComponentUnrelated = 0x0A0A0003;
constexpr std::int64_t kSpaceFirst = 0x5A5A0001;
constexpr std::int64_t kSpaceSecond = 0x5A5A0002;
constexpr float kDt = 0.25f;
// The component virtuals' PC slots and the fake vtable's answers: 0x1c8 is FACT (heal_bubble_update_targets.h:131,250); 0x1e0 and 0x1e8
// are the Quest numbering's (ComponentOwner 0x1e8, fire_bullet_local.cpp:5,108-109; ComponentOwnerGUID 0x1f0, the body's own class)
// eight bytes lower, and are not checked on PC.
constexpr std::size_t kFakeVtableSlots = 64;
constexpr std::size_t kFakePcSlot = 0x1c8 / sizeof(void*);
constexpr std::size_t kFakePcOwnerSlot = 0x1e0 / sizeof(void*);
constexpr std::size_t kFakePcOwnerGuidSlot = 0x1e8 / sizeof(void*);
constexpr std::uint32_t kFakePackedHandle = 3;
constexpr int kFakeValidAnswer = 7;
// The PC data facts the binding now carries (docs/reference/overcharge-heal-bubble-pc-body.md).
constexpr std::uint64_t kPcHealModifier = 0x3ee8951b69f28b62;
constexpr std::uint64_t kPcHealedEvent = 0x9fe9183334399f50;
constexpr std::uint64_t kPcStoppedHealingEvent = 0xcbc52c1745f0d32a;
constexpr std::size_t kPcNetGameOffset = 0x8518;
constexpr std::uint16_t kFakeOwnerIndex = 0x11;
constexpr std::uint16_t kFakeOwnerGuidIndex = 0x12;
constexpr int kRefusedExit = 0;  // the guard returned; the child saw no call
constexpr int kCalledExit = 1;   // the adapter called through a null pointer, or a call was made

// What the fake FindAllTargetsOfTeam records, each in its own variable.
struct FindRecord {
  int calls = 0;
  std::uint16_t team = 0;
  const ne::CncaGameSpaceMT* gamespace = nullptr;
  std::int64_t component = 0;
};
FindRecord g_find;

void FakeFindAllTargetsOfTeam(ne::CTable<ne::SComponentGUID>&, unsigned short teamid, ne::CncaGameSpaceMT* gs, ne::CSymbol64 component) {
  ++g_find.calls;
  g_find.team = teamid;
  g_find.gamespace = gs;
  g_find.component = component.value;
}

// The world the body reads: a handle map, instances, and a data table, as the body's own layout has them.
struct World {
  ne::CncaGameSpace first_space{};
  ne::CncaGameSpace second_space{};
  // The PC game object is a load surface: NetGameMT reads [game+0x8518] (the reconstructed CR15Game declares no fields). The fixture
  // gives it that many bytes and a valid net game pointer, so the body's first read is in bounds.
  alignas(8) std::array<char, kPcNetGameOffset + sizeof(void*)> game{};
  nrg::CR15NetGame net_game{};
  ne::CPhysicsCS physics{};
  ne::SHandleEntry map[kSlots]{};
  nrg::SR15NetHealBubbleCI instances[kSlots]{};
  nrg::SR15NetHealBubbleCD::SProperties properties[kSlots]{};
  nrg::SR15NetHealBubbleCD::SProperties* properties_base = properties;
  nrg::CR15NetHealBubbleCS first{};
  nrg::CR15NetHealBubbleCS second{};

  World() {
    *reinterpret_cast<nrg::CR15NetGame**>(game.data() + kPcNetGameOffset) = &net_game;
    first_space.game = reinterpret_cast<nrg::CR15Game*>(game.data());
    first_space.id = ne::CSymbol64{kSpaceFirst};
    second_space.game = reinterpret_cast<nrg::CR15Game*>(game.data());
    second_space.id = ne::CSymbol64{kSpaceSecond};
    map[kHandleIndex] = ne::SHandleEntry{kHandleSlot, 0};
    map[0] = ne::SHandleEntry{kOtherSlot, 0};
    instances[kHandleSlot].dataidx = kDataIndex;
    instances[kHandleSlot].hphys.cs = &physics;
    instances[kOtherSlot].dataidx = 1;
    instances[kOtherSlot].hphys.cs = &physics;
    properties[kDataIndex].targetcomponent = ne::CSymbol64{kComponentWanted};
    properties[1].targetcomponent = ne::CSymbol64{kComponentOther};
    properties[0].targetcomponent = ne::CSymbol64{kComponentUnrelated};
    for (nrg::CR15NetHealBubbleCS* bubble : {&first, &second}) {
      bubble->m_handlemap = map;
      bubble->m_data = instances;
      bubble->m_datatable = &properties_base;
    }
    first.m_gamespace = &first_space;
    second.m_gamespace = &second_space;
  }
};

class BindingTest : public ::testing::Test {
 protected:
  void SetUp() override {
    g_find = FindRecord{};
    buahb::g_pc = buahb::PcFunctions{};
  }
  void TearDown() override { buahb::g_pc = buahb::PcFunctions{}; }
};

// ---- the pin --------------------------------------------------------------------------------------------------------------------

TEST_F(BindingTest, PinAddressIsTheImageBasePlusTheRvaAndTheTargetsHeaderAgrees) {
  EXPECT_EQ(buahb::kUpdateActiveHealBubbleVa, buahb::kImageBase + buahb::kUpdateActiveHealBubbleRva);
  EXPECT_EQ(buahb::kUpdateActiveHealBubbleVa, nevr_combat_medigun::kCalleeUpdateActiveHealBubble);
}

TEST_F(BindingTest, PinPrologueIsTheSixteenBytesReadFromThePcBinary) {
  // 48 8b c4 / 48 89 58 18 / 48 89 48 08 / 55 / 56 / 57 / 41 54, as read at file offset 0xd6c5d0 of .text (see the binding).
  // The pinned prologue length: sixteen bytes, ending on an instruction boundary.
  constexpr std::size_t kPinnedPrologueBytes = 16;
  const std::array<std::uint8_t, kPinnedPrologueBytes> read ={0x48, 0x8b, 0xc4, 0x48, 0x89, 0x58, 0x18, 0x48, 0x89, 0x48, 0x08, 0x55, 0x56, 0x57, 0x41, 0x54};
  EXPECT_EQ(buahb::kPrologue, read);
  EXPECT_EQ(buahb::kPrologueBytes, read.size());
}

TEST_F(BindingTest, PinEndsOnAnInstructionBoundaryAndTheStartsAscend) {
  EXPECT_EQ(buahb::kPrologueInstructionStarts.front(), 0u);
  EXPECT_EQ(buahb::kPrologueInstructionStarts.back(), buahb::kPrologueBytes);
  for (std::size_t i = 1; i < buahb::kPrologueInstructionStarts.size(); ++i) {
    SCOPED_TRACE(i);
    EXPECT_GT(buahb::kPrologueInstructionStarts[i], buahb::kPrologueInstructionStarts[i - 1]);
  }
}

TEST_F(BindingTest, PinSizeAndTheCaveInsideIt) {
  // The length of the .pdata RUNTIME_FUNCTION entry for RVA 0xd6d1d0 (0xd6e653 - 0xd6d1d0); the body's header states the same size.
  constexpr std::uint32_t kPdataFunctionSize = 5251;
  EXPECT_EQ(buahb::kUpdateActiveHealBubbleSize, kPdataFunctionSize);
  EXPECT_GT(buahb::kRadiusTestCaveRva, buahb::kUpdateActiveHealBubbleRva);
  EXPECT_LT(buahb::kRadiusTestCaveRva, buahb::kUpdateActiveHealBubbleRva + buahb::kUpdateActiveHealBubbleSize);
}

// ---- the install gate (the fake image: the live bytes at the target) ----------------------------------------------------------------

TEST_F(BindingTest, GateInstallsWhenThePrologueMatchesAndNothingIsOpen) {
  const auto live = buahb::kPrologue;
  const auto check = buahb::CheckInstall(live.data(), 0);
  EXPECT_EQ(check.result, buahb::InstallResult::kInstall);
  EXPECT_EQ(check.first_difference, buahb::kPrologueBytesChecked);
}

TEST_F(BindingTest, GateRefusesAChangedByteAtEveryPositionAndNamesIt) {
  for (std::size_t i = 0; i < buahb::kPrologueBytes; ++i) {
    SCOPED_TRACE(i);
    auto live = buahb::kPrologue;
    live[i] ^= 0x01;
    const auto check = buahb::CheckInstall(live.data(), 0);
    EXPECT_EQ(check.result, buahb::InstallResult::kPrologueMismatch);
    EXPECT_EQ(check.first_difference, i);
  }
}

TEST_F(BindingTest, GateNamesTheFirstOfTwoChangedBytes) {
  constexpr std::size_t kEarly = 4;
  constexpr std::size_t kLate = 12;
  auto live = buahb::kPrologue;
  live[kLate] ^= 0x01;
  live[kEarly] ^= 0x01;
  const auto check = buahb::CheckInstall(live.data(), 0);
  EXPECT_EQ(check.result, buahb::InstallResult::kPrologueMismatch);
  EXPECT_EQ(check.first_difference, kEarly);
}

TEST_F(BindingTest, GateInstallsWithNoEntryOpen) {
  // Every callee and datum the body needs on PC is read, so no gate entry is open: the count the cutover passes is 0.
  const auto live = buahb::kPrologue;
  EXPECT_EQ(buahb::kUnestablishedCalleeCount, 0u);
  const auto check = buahb::CheckInstall(live.data(), buahb::kUnestablishedCalleeCount);
  EXPECT_EQ(check.result, buahb::InstallResult::kInstall);
}

TEST_F(BindingTest, GateRefusesAMatchingPrologueWhileAnEntryIsOpen) {
  const auto live = buahb::kPrologue;
  constexpr std::size_t kOneOpen = 1;
  const auto check = buahb::CheckInstall(live.data(), kOneOpen);
  EXPECT_EQ(check.result, buahb::InstallResult::kUnestablished);
}

TEST_F(BindingTest, GateReportsAMismatchBeforeOpenEntries) {
  auto live = buahb::kPrologue;
  live[0] ^= 0x01;
  constexpr std::size_t kOneOpen = 1;
  const auto check = buahb::CheckInstall(live.data(), kOneOpen);
  EXPECT_EQ(check.result, buahb::InstallResult::kPrologueMismatch);
}

TEST_F(BindingTest, StackingSwitchAllowsOnlyTheFileValue) {
  // The body reads the switch as the file's 0; the install turns the body on for that word only.
  EXPECT_EQ(buahb::StackingSwitchVa(), static_cast<std::uintptr_t>(0x1416cbda0ULL));
  EXPECT_TRUE(buahb::StackingSwitchAllowsBody(0));
  EXPECT_FALSE(buahb::StackingSwitchAllowsBody(1));
  EXPECT_FALSE(buahb::StackingSwitchAllowsBody(0xffffffffu));
}

// ---- the Rule 6 text ------------------------------------------------------------------------------------------------------------

TEST_F(BindingTest, MismatchWarningCarriesNameAddressBytesAndFirstDifference) {
  constexpr std::size_t kChanged = 7;
  auto live = buahb::kPrologue;
  live[kChanged] = 0xcc;
  const std::string text = buahb::PrologueMismatchWarning(live.data(), kChanged);
  EXPECT_EQ(text,
            "[NEVR.PATCH] hook failed name=CR15NetHealBubbleCS::UpdateActiveHealBubble va=0x140d6d1d0 "
            "expected=488bc448895818488948085556574154"
            " actual=488bc448895818cc8948085556574154 first_difference=7"
            "; the heal bubble's update is not replaced, so the game's own update runs and the combat core's radius test is not in force");
}

// The other two Rule 6 refusals carry name, VA, expected and actual too (review F1): a failed callee pin shows the table's bytes against
// the live ones, and a target that did not resolve says actual=unresolved instead of inventing bytes.
TEST_F(BindingTest, CalleePinRefusalCarriesTheTablesExpectedBytesAgainstTheLiveOnes) {
  std::array<std::uint8_t, buahb::kCalleePrologueBytes> live{};
  std::memcpy(live.data(), buahb::kPcCallees[2].prologue.data(), buahb::kCalleePrologueBytes);
  live[0] = 0x49;
  const std::string text = buahb::CalleePinRefusalText(buahb::kPcCallees[2].name, buahb::kPcCallees[2].va, live.data(), buahb::CalleePinBytes());
  EXPECT_EQ(text,
            "[NEVR.PATCH] hook failed name=CComponentHandle<CR15NetDamageableCS>::Find va=0x140cdd810 "
            "expected=48895c24104889742418574883ec2049 actual=49895c24104889742418574883ec2049"
            "; the body's call cannot be wired, so the game's own update runs and the combat core's radius test is not in force");
}

TEST_F(BindingTest, CalleePinRefusalSaysUnresolvedWhenTheAddressDidNotResolve) {
  const std::string text = buahb::CalleePinRefusalText(buahb::kPcCallees[8].name, buahb::kPcCallees[8].va, nullptr, buahb::CalleePinBytes());
  EXPECT_EQ(text,
            "[NEVR.PATCH] hook failed name=CncaGameSpace::GameSpaceMT va=0x1404f3700 "
            "expected=48895c2408574883ec20488b7908488b actual=unresolved"
            "; the body's call cannot be wired, so the game's own update runs and the combat core's radius test is not in force");
}

TEST_F(BindingTest, UnresolvedBodyRefusalCarriesThePinnedVaAndExpectedBytes) {
  EXPECT_EQ(buahb::UnresolvedBodyRefusalText(),
            "[NEVR.PATCH] hook failed name=CR15NetHealBubbleCS::UpdateActiveHealBubble va=0x140d6d1d0 "
            "expected=488bc448895818488948085556574154 actual=unresolved"
            "; the address does not resolve in this image, so the game's own update runs and the combat core's radius test is not in "
            "force");
}

// ---- the detour -----------------------------------------------------------------------------------------------------------------

TEST_F(BindingTest, DetourRunsTheBodyOnTheGivenObjectAndHandle) {
  World world;
  buahb::g_pc.find_all_targets_of_team = &FakeFindAllTargetsOfTeam;
  buahb::UpdateActiveHealBubbleDetour(&world.second, ne::SCompactPoolHandle{kHandleIndex, 0}, kDt);
  ASSERT_EQ(g_find.calls, 1);
  // The body took the game space from the object it was given (not the other bubble's) ...
  EXPECT_EQ(g_find.gamespace, static_cast<const ne::CncaGameSpaceMT*>(&world.second_space));
  // ... the data row from the handle's slot (not index 0's) ...
  EXPECT_EQ(g_find.component, kComponentWanted);
  // ... and the team the team lookup answered.
  EXPECT_EQ(g_find.team, buahb::kStandinTeamId);
}

TEST_F(BindingTest, DetourOnTheFirstObjectUsesItsOwnGameSpace) {
  World world;
  buahb::g_pc.find_all_targets_of_team = &FakeFindAllTargetsOfTeam;
  buahb::UpdateActiveHealBubbleDetour(&world.first, ne::SCompactPoolHandle{kHandleIndex, 0}, kDt);
  ASSERT_EQ(g_find.calls, 1);
  EXPECT_EQ(g_find.gamespace, static_cast<const ne::CncaGameSpaceMT*>(&world.first_space));
}

// The entry the install attaches takes the PC call's shape as bytes: the handle arrives as the packed 32-bit word (EDX) and reaches the
// body as its own handle type.
TEST_F(BindingTest, PcShapeDetourEntryPacksTheHandleAndRunsTheBody) {
  World world;
  buahb::g_pc.find_all_targets_of_team = &FakeFindAllTargetsOfTeam;
  std::uint32_t packed = 0;
  const ne::SCompactPoolHandle handle{kHandleIndex, 0};
  std::memcpy(&packed, &handle, sizeof packed);
  buahb::UpdateActiveHealBubbleDetour(static_cast<void*>(&world.second), packed, kDt);
  ASSERT_EQ(g_find.calls, 1);
  EXPECT_EQ(g_find.gamespace, static_cast<const ne::CncaGameSpaceMT*>(&world.second_space));
  EXPECT_EQ(g_find.component, kComponentWanted);
}

// The body's deferred-queue path goes through the stand-in, which drops the queued heal and counts it; the cutover reads and clears the
// count (the binding's debt row's observable).
TEST_F(BindingTest, QueuedHealIsCountedAsDroppedAndTheCountClearsOnRead) {
  (void)buahb::TakeDeferredDrops();
  ne::CDeferredMethodQueue queue{};
  using Functor = ne::CDeferredMethodQueue::SFunctor3<void, nrg::CR15NetDamageableCS, ne::SCompactPoolHandle, float, nrg::SR15NetUserId>;
  Functor* const standin = queue.QueueFunctor<Functor>(nullptr);
  ASSERT_NE(standin, nullptr);
  EXPECT_EQ(buahb::TakeDeferredDrops(), 1u);
  EXPECT_EQ(buahb::TakeDeferredDrops(), 0u);
}

// ---- the callee resolution (the install's adapter resolution) ----------------------------------------------------------------------

// A fake game image: one slot per pinned callee, at an address the fake resolver answers for that pin's VA.
constexpr std::size_t kFakeSlotBytes = 32;
std::array<std::array<std::uint8_t, kFakeSlotBytes>, buahb::kPcCalleeCount> g_fakeImage{};
std::size_t g_missingPin = buahb::kPcCalleeCount;  // the resolver answers nullptr for this pin; kPcCalleeCount means none

void LayFakeCallees() {
  g_missingPin = buahb::kPcCalleeCount;
  for (std::size_t i = 0; i < buahb::kPcCalleeCount; ++i) {
    g_fakeImage[i] = {};
    std::memcpy(g_fakeImage[i].data(), buahb::kPcCallees[i].prologue.data(), buahb::kPcCallees[i].prologue.size());
  }
}

void* FakeResolve(std::uint64_t va) {
  for (std::size_t i = 0; i < buahb::kPcCalleeCount; ++i) {
    if (buahb::kPcCallees[i].va == va) return i == g_missingPin ? nullptr : g_fakeImage[i].data();
  }
  return nullptr;
}

bool FakeMatches(const void* at, const std::uint8_t* expected, std::size_t count) {
  return std::memcmp(at, expected, count) == 0;
}

TEST_F(BindingTest, ResolveFillsEveryCalleeWhenEveryPinMatches) {
  LayFakeCallees();
  const char* failed = nullptr;
  std::uint64_t failedVa = 0;
  ASSERT_TRUE(buahb::ResolvePcCallees(&FakeResolve, &FakeMatches, &failed, &failedVa));
  EXPECT_EQ(failed, nullptr);
  // The first and last entries of the table reach their own fields (the table's order is SetPcCallees' order).
  EXPECT_EQ(buahb::g_pc.find_team, reinterpret_cast<decltype(buahb::g_pc.find_team)>(g_fakeImage.front().data()));
  EXPECT_EQ(buahb::g_pc.set_inside_bubble, reinterpret_cast<decltype(buahb::g_pc.set_inside_bubble)>(g_fakeImage.back().data()));
}

// Every row's setter fills the field the body's call reads for that function, not another: row order and setter association are checked
// whole (review F2), so a swapped setter or a duplicated row fails even though the fake image cannot tell a wrong pin byte from a right one.
TEST_F(BindingTest, ResolveFillsEachPinIntoTheFieldItsNameNames) {
  LayFakeCallees();
  ASSERT_TRUE(buahb::ResolvePcCallees(&FakeResolve, &FakeMatches, nullptr, nullptr));
  const auto slot = [](std::size_t i) -> void* { return g_fakeImage[i].data(); };
  const auto at = [](const char* name) {
    for (std::size_t i = 0; i < buahb::kPcCalleeCount; ++i) {
      if (std::strcmp(buahb::kPcCallees[i].name, name) == 0) return i;
    }
    return buahb::kPcCalleeCount;
  };
  EXPECT_EQ(buahb::g_pc.find_team, reinterpret_cast<decltype(buahb::g_pc.find_team)>(slot(at("CComponentHandle<CTeamCS>::Find"))));
  EXPECT_EQ(buahb::g_pc.find_actor,
            reinterpret_cast<decltype(buahb::g_pc.find_actor)>(slot(at("CComponentHandle<CR15NetActorCS>::Find"))));
  EXPECT_EQ(buahb::g_pc.find_damageable,
            reinterpret_cast<decltype(buahb::g_pc.find_damageable)>(slot(at("CComponentHandle<CR15NetDamageableCS>::Find"))));
  EXPECT_EQ(buahb::g_pc.find_target,
            reinterpret_cast<decltype(buahb::g_pc.find_target)>(slot(at("CComponentHandle<CR15NetHealBubbleTargetCS>::Find"))));
  EXPECT_EQ(buahb::g_pc.find_modifiers,
            reinterpret_cast<decltype(buahb::g_pc.find_modifiers)>(slot(at("CComponentHandle<CR15NetPropertyModifiersCS>::Find"))));
  EXPECT_EQ(buahb::g_pc.find_bubble,
            reinterpret_cast<decltype(buahb::g_pc.find_bubble)>(slot(at("CComponentHandle<CR15NetHealBubbleCS>::Find"))));
  EXPECT_EQ(buahb::g_pc.refresh_cache, reinterpret_cast<decltype(buahb::g_pc.refresh_cache)>(slot(at("CComponentHandle::RefreshCache"))));
  EXPECT_EQ(buahb::g_pc.find_all_targets_of_team,
            reinterpret_cast<decltype(buahb::g_pc.find_all_targets_of_team)>(slot(at("CR15NetHealBubbleTargetCS::FindAllTargetsOfTeam"))));
  EXPECT_EQ(buahb::g_pc.gamespace_mt, reinterpret_cast<decltype(buahb::g_pc.gamespace_mt)>(slot(at("CncaGameSpace::GameSpaceMT"))));
  EXPECT_EQ(buahb::g_pc.static_raycast_occluded,
            reinterpret_cast<decltype(buahb::g_pc.static_raycast_occluded)>(slot(at("CncaGameSpace::StaticRaycastOccluded"))));
  EXPECT_EQ(buahb::g_pc.send_event_global,
            reinterpret_cast<decltype(buahb::g_pc.send_event_global)>(slot(at("CncaGameSpace::SendEventGlobal"))));
  EXPECT_EQ(buahb::g_pc.user_id_from_net_id,
            reinterpret_cast<decltype(buahb::g_pc.user_id_from_net_id)>(slot(at("CR15NetGame::UserIdFromNetId"))));
  EXPECT_EQ(buahb::g_pc.primary_body, reinterpret_cast<decltype(buahb::g_pc.primary_body)>(slot(at("CPhysicsCS::PrimaryBody"))));
  EXPECT_EQ(buahb::g_pc.resolve_body, reinterpret_cast<decltype(buahb::g_pc.resolve_body)>(slot(at("CPhTarget::ResolveBody"))));
  EXPECT_EQ(buahb::g_pc.local_to_world,
            reinterpret_cast<decltype(buahb::g_pc.local_to_world)>(slot(at("CTransformCS::ComputeLocalToWorldTransfQ"))));
  EXPECT_EQ(buahb::g_pc.value, reinterpret_cast<decltype(buahb::g_pc.value)>(slot(at("CR15NetPropertyModifiersCS::Value"))));
  EXPECT_EQ(buahb::g_pc.add_current_shield,
            reinterpret_cast<decltype(buahb::g_pc.add_current_shield)>(slot(at("CR15NetDamageableCS::AddCurrentShield"))));
  EXPECT_EQ(buahb::g_pc.set_target_outside_bubble,
            reinterpret_cast<decltype(buahb::g_pc.set_target_outside_bubble)>(slot(at("CR15NetHealBubbleCS::SetTargetOutsideBubble"))));
  EXPECT_EQ(buahb::g_pc.balance_boolean, reinterpret_cast<decltype(buahb::g_pc.balance_boolean)>(slot(at("Balance Boolean"))));
  EXPECT_EQ(buahb::g_pc.find_target_entry,
            reinterpret_cast<decltype(buahb::g_pc.find_target_entry)>(slot(at("find-or-insert the bubble's target entry"))));
  EXPECT_EQ(buahb::g_pc.set_inside_bubble,
            reinterpret_cast<decltype(buahb::g_pc.set_inside_bubble)>(slot(at("the target's inside-bubble setter"))));
  EXPECT_EQ(buahb::CalleePinBytes(), buahb::kCalleePrologueBytes);
}

TEST_F(BindingTest, ResolveRefusesAByteThatDiffersAndNamesThePin) {
  LayFakeCallees();
  constexpr std::size_t kEditedPin = 3;
  g_fakeImage[kEditedPin][0] ^= 0x01;
  const char* failed = nullptr;
  std::uint64_t failedVa = 0;
  EXPECT_FALSE(buahb::ResolvePcCallees(&FakeResolve, &FakeMatches, &failed, &failedVa));
  EXPECT_STREQ(failed, buahb::kPcCallees[kEditedPin].name);
  EXPECT_EQ(failedVa, buahb::kPcCallees[kEditedPin].va);
  // Nothing was filled: a partial table would call some function through an address whose bytes were never seen.
  EXPECT_EQ(buahb::g_pc.find_team, nullptr);
}

TEST_F(BindingTest, ResolveRefusesAnAddressThatDoesNotResolve) {
  LayFakeCallees();
  constexpr std::size_t kMissingPin = 8;  // GameSpaceMT
  g_missingPin = kMissingPin;
  const char* failed = nullptr;
  std::uint64_t failedVa = 0;
  EXPECT_FALSE(buahb::ResolvePcCallees(&FakeResolve, &FakeMatches, &failed, &failedVa));
  EXPECT_STREQ(failed, buahb::kPcCallees[kMissingPin].name);
  EXPECT_EQ(failedVa, buahb::kPcCallees[kMissingPin].va);
  EXPECT_EQ(buahb::g_pc.gamespace_mt, nullptr);
}

// ---- the install's order (InstallConeInOrder) ---------------------------------------------------------------------------------------

// Each step is a fake that counts its calls and records whether the adapter is live when the attach runs, so a refusal that runs a later
// step, and an attach that leaves the adapter on or starts with it off, fails the test.
struct ConeSteps {
  buahb::InstallGate gate = buahb::InstallGate::kPass;
  bool callees = true;
  bool stacking = true;
  bool attach = true;
  int calleesCalls = 0;
  int stackingCalls = 0;
  int attachCalls = 0;
  int adapterCalls = 0;
  bool adapterLive = false;
  bool adapterLiveAtAttach = false;

  buahb::ConeInstallResult Run() {
    return buahb::InstallConeInOrder(
        [this] { return gate; },
        [this] {
          ++calleesCalls;
          return callees;
        },
        [this] {
          ++stackingCalls;
          return stacking;
        },
        [this](bool on) {
          ++adapterCalls;
          adapterLive = on;
        },
        [this] {
          ++attachCalls;
          adapterLiveAtAttach = adapterLive;
          return attach;
        });
  }
};

TEST_F(BindingTest, InstallOrderRunsNoStepAfterAGateRefusal) {
  ConeSteps steps;
  steps.gate = buahb::InstallGate::kPrologueMismatch;
  EXPECT_EQ(steps.Run(), buahb::ConeInstallResult::kRefusedPrologue);
  EXPECT_EQ(steps.calleesCalls, 0);
  EXPECT_EQ(steps.stackingCalls, 0);
  EXPECT_EQ(steps.attachCalls, 0);
  EXPECT_EQ(steps.adapterCalls, 0);

  steps = ConeSteps{};
  steps.gate = buahb::InstallGate::kUnestablished;
  EXPECT_EQ(steps.Run(), buahb::ConeInstallResult::kRefusedUnestablished);
  EXPECT_EQ(steps.calleesCalls, 0);
  EXPECT_EQ(steps.stackingCalls, 0);
  EXPECT_EQ(steps.attachCalls, 0);
  EXPECT_EQ(steps.adapterCalls, 0);
}

TEST_F(BindingTest, InstallOrderStopsAtACalleeOrAStackingRefusalBeforeTheAdapter) {
  ConeSteps steps;
  steps.callees = false;
  EXPECT_EQ(steps.Run(), buahb::ConeInstallResult::kRefusedCallee);
  EXPECT_EQ(steps.calleesCalls, 1);
  EXPECT_EQ(steps.stackingCalls, 0);
  EXPECT_EQ(steps.attachCalls, 0);
  EXPECT_EQ(steps.adapterCalls, 0);
  EXPECT_FALSE(steps.adapterLive);

  steps = ConeSteps{};
  steps.stacking = false;
  EXPECT_EQ(steps.Run(), buahb::ConeInstallResult::kRefusedStackingSwitch);
  EXPECT_EQ(steps.calleesCalls, 1);
  EXPECT_EQ(steps.stackingCalls, 1);
  EXPECT_EQ(steps.attachCalls, 0);
  EXPECT_EQ(steps.adapterCalls, 0);
  EXPECT_FALSE(steps.adapterLive);
}

TEST_F(BindingTest, InstallOrderTurnsTheAdapterOffAgainWhenTheAttachFails) {
  ConeSteps steps;
  steps.attach = false;
  EXPECT_EQ(steps.Run(), buahb::ConeInstallResult::kRefusedAttach);
  EXPECT_EQ(steps.attachCalls, 1);
  // On for the attach's one attempt, off again after it: a live hook never runs without the adapter, and a refused one leaves no adapter on.
  EXPECT_TRUE(steps.adapterLiveAtAttach);
  EXPECT_EQ(steps.adapterCalls, 2);
  EXPECT_FALSE(steps.adapterLive);
}

TEST_F(BindingTest, InstallOrderEnablesTheAdapterBeforeTheAttachAndLeavesItOn) {
  ConeSteps steps;
  EXPECT_EQ(steps.Run(), buahb::ConeInstallResult::kInstalled);
  EXPECT_EQ(steps.calleesCalls, 1);
  EXPECT_EQ(steps.stackingCalls, 1);
  EXPECT_EQ(steps.attachCalls, 1);
  EXPECT_EQ(steps.adapterCalls, 1);
  EXPECT_TRUE(steps.adapterLiveAtAttach);
  EXPECT_TRUE(steps.adapterLive);
}

// The fixture's game object carries the PC net-game pointer at +0x8518, so the detour's first read is in bounds and answers the
// fixture's net game. An accessor offset change or a wrong stored pointer fails this.
TEST_F(BindingTest, TheWorldFixtureCarriesThePcGameLayout) {
  World world;
  const nrg::CR15Game* game = reinterpret_cast<const nrg::CR15Game*>(world.game.data());
  EXPECT_EQ(game->NetGameMT(), &world.net_game);
}

// The component virtuals the body calls (0x1c8 FACT; 0x1e0/0x1e8 Quest numbering minus 8, not checked on PC): with the install's flag set,
// each call reaches the object's PC vtable slot,
// 0x1c8 / 0x1e0 / 0x1e8, and not the Quest numbering's. The fake vtable is null except at those PC slots, so a call through any other slot
// (the Quest ones included) fails.
struct FakePcSystem : ne::CComponentSystem {
  void* slots[kFakeVtableSlots] = {};
};

int FakePcValid(const void*, std::uint32_t handle) { return handle == kFakePackedHandle ? kFakeValidAnswer : 0; }

ne::SActor* FakePcOwner(const void*, ne::SActor* out, std::uint32_t handle) {
  *out = ne::SActor{kFakeOwnerIndex, static_cast<std::uint16_t>(handle), 0, 0};
  return out;
}

ne::SActorGUID* FakePcOwnerGuid(const void*, ne::SActorGUID* out, std::uint32_t handle) {
  out->actor = ne::SActor{kFakeOwnerGuidIndex, static_cast<std::uint16_t>(handle), 0, 0};
  return out;
}

TEST_F(BindingTest, TheComponentVirtualsReachThePcSlotsNotTheQuestSlots) {
  FakePcSystem fake;
  *reinterpret_cast<void**>(&fake) = fake.slots;
  fake.slots[kFakePcSlot] = reinterpret_cast<void*>(&FakePcValid);
  fake.slots[kFakePcOwnerSlot] = reinterpret_cast<void*>(&FakePcOwner);
  fake.slots[kFakePcOwnerGuidSlot] = reinterpret_cast<void*>(&FakePcOwnerGuid);
  const ne::SCompactPoolHandle handle{kHandleIndex, 0};
  const std::uint32_t packed = static_cast<std::uint32_t>(kHandleIndex);

  buahb::SetPcVirtuals(true);
  EXPECT_EQ(fake.IsComponentValid(handle), kFakeValidAnswer);
  const ne::SActor owner = fake.ComponentOwner(handle);
  EXPECT_EQ(owner.index, kFakeOwnerIndex);
  EXPECT_EQ(owner.generation, static_cast<std::uint16_t>(packed));
  const ne::SActorGUID ownerGuid = fake.ComponentOwnerGUID(handle);
  EXPECT_EQ(ownerGuid.actor.index, kFakeOwnerGuidIndex);
  buahb::SetPcVirtuals(false);
  EXPECT_EQ(fake.IsComponentValid(handle), 0);
  EXPECT_EQ(fake.ComponentOwner(handle).index, 0);
}

// The data facts the binding carries from the tracked PC reads: the "Heal Mod" symbol, the two event names the body sends, and the
// net game's load offset. Each is a constant or a load with no game call, so the test reads them back directly.
TEST_F(BindingTest, ThePcDataFactsAreTheTrackedOnes) {
  EXPECT_EQ(nrg::CR15NetPropertyModifiersCS::kHealModifier.value, static_cast<std::int64_t>(kPcHealModifier));
  std::uint64_t healed = 0;
  std::uint64_t stopped = 0;
  std::memcpy(&healed, buahb::DAT_02cb19da, sizeof healed);
  std::memcpy(&stopped, buahb::DAT_02cb1a03, sizeof stopped);
  EXPECT_EQ(healed, kPcHealedEvent);
  EXPECT_EQ(stopped, kPcStoppedHealingEvent);
  alignas(8) std::array<char, kPcNetGameOffset + sizeof(void*)> game{};
  auto* const want = reinterpret_cast<nrg::CR15NetGame*>(game.data());
  *reinterpret_cast<nrg::CR15NetGame**>(game.data() + kPcNetGameOffset) = want;
  EXPECT_EQ(reinterpret_cast<const nrg::CR15Game*>(game.data())->NetGameMT(), want);
}

// ---- the simple PC adapters -----------------------------------------------------------------------------------------------------
// Each fake records what the adapter passed and answers the PC shape's return. The binding's g_pc is reset by the fixture.
namespace {
std::int64_t g_mt_id = 0;
ne::CncaGameSpaceMT* FakeGamespaceMT(const ne::CncaGameSpace* gs, std::int64_t id) {
  g_mt_id = id;
  return reinterpret_cast<ne::CncaGameSpaceMT*>(const_cast<ne::CncaGameSpace*>(gs));
}
ne::C3Vector g_ray_a{};
ne::C3Vector g_ray_b{};
int g_ray_calls = 0;
int FakeRaycast(const ne::CncaGameSpace*, const ne::C3Vector* a, const ne::C3Vector* b) {
  ++g_ray_calls;
  g_ray_a = *a;
  g_ray_b = *b;
  return 1;
}
std::int64_t g_event_symbol = 0;
std::uint64_t g_event_size = 0;
std::int64_t g_event_a4 = 0;
std::uint64_t g_event_a5 = 0;
void FakeSendEvent(const ne::CncaGameSpace*, std::int64_t symbol, const void*, std::uint64_t size, std::int64_t a4, std::uint64_t a5) {
  g_event_symbol = symbol;
  g_event_size = size;
  g_event_a4 = a4;
  g_event_a5 = a5;
}
std::uint64_t g_user_netid = 0;
nrg::SR15NetUserId* FakeUserId(const nrg::CR15NetGame*, nrg::SR15NetUserId* out, std::uint64_t netid) {
  g_user_netid = netid;
  out->value = 42;
  return out;
}
std::uint32_t g_primary_handle = 0;
ne::CPhTarget* FakePrimaryBody(const ne::CPhysicsCS*, ne::CPhTarget* out, std::uint32_t handle) {
  g_primary_handle = handle;
  return out;
}
ne::CPhBody g_body{};
ne::CPhBody* FakeResolveBody(const ne::CPhTarget*) { return &g_body; }
std::uint32_t g_hxform = 0;
ne::CTransfQ* FakeLocalToWorld(const ne::CTransformCS*, ne::CTransfQ* out, std::uint32_t hxform) {
  g_hxform = hxform;
  return out;
}
std::uint32_t g_value_handle = 0;
std::int64_t g_value_symbol = 0;
float g_value_def = 0;
float FakeValue(const nrg::CR15NetPropertyModifiersCS*, std::uint32_t handle, std::int64_t symbol, float def) {
  g_value_handle = handle;
  g_value_symbol = symbol;
  g_value_def = def;
  return 2.5f;
}
std::uint32_t g_shield_handle = 0;
float g_shield_amount = 0;
std::uint32_t g_shield_healer = 0;
void FakeAddShield(nrg::CR15NetDamageableCS*, std::uint32_t handle, float amount, std::uint32_t healer) {
  g_shield_handle = handle;
  g_shield_amount = amount;
  g_shield_healer = healer;
}
std::uint32_t g_outside_handle = 0;
bool g_outside_target = false;
void FakeSetTargetOutside(nrg::CR15NetHealBubbleCS*, std::uint32_t handle,
                          const ne::CComponentHandle<nrg::CR15NetHealBubbleTargetCS>* target) {
  g_outside_handle = handle;
  g_outside_target = target != nullptr;
}
}  // namespace

namespace {
std::int64_t g_balance_key = 0;
std::int64_t g_balance_flag = 0;
unsigned int g_balance_def = 0;
int FakeBalanceBoolean(std::int64_t key, std::int64_t flag, unsigned int def) {
  g_balance_key = key;
  g_balance_flag = flag;
  g_balance_def = def;
  return 1;
}
}  // namespace

namespace {
ne::SActor g_find_actor{};
ne::CncaGameSpaceMT* g_find_gs = nullptr;
std::int64_t g_find_name = 0;
void FakeFindTeam(void*, ne::CncaGameSpaceMT* gs, ne::SActor actor, ne::CSymbol64 name) {
  g_find_actor = actor;
  g_find_gs = gs;
  g_find_name = name.value;
}
const ne::SActorGUID* g_find_guid = nullptr;
void FakeFindDamageable(void*, ne::CncaGameSpaceMT*, const ne::SActorGUID* guid, ne::CSymbol64) { g_find_guid = guid; }
bool g_refresh_called = false;
void FakeRefresh(const void* handle) { g_refresh_called = handle != nullptr; }
}  // namespace

namespace {
std::int64_t g_find_target_index = 2;
std::uint32_t g_find_bubble_handle = 0;
std::uint32_t g_inside_system_marker = 0;
void* g_inside_system = nullptr;
std::uint32_t g_inside_target_handle = 0;
std::uint32_t g_inside_flag = 0;
std::uint8_t g_identity[24] = {};
std::int64_t FakeFindTargetEntry(nrg::CR15NetHealBubbleCS*, std::uint32_t bubbleHandle,
                                 const ne::CComponentHandle<nrg::CR15NetHealBubbleTargetCS>*) {
  g_find_bubble_handle = bubbleHandle;
  return g_find_target_index;
}
void FakeRefreshHandle(const void* target) {
  auto* const bytes = const_cast<std::uint8_t*>(static_cast<const std::uint8_t*>(target));
  *reinterpret_cast<void**>(bytes + 0x40) = &g_inside_system_marker;
  *reinterpret_cast<std::uint32_t*>(bytes + 0x48) = 77;
}
void FakeSetInside(void* system, std::uint32_t targetHandle, const void* identity, std::uint32_t inside) {
  g_inside_system = system;
  g_inside_target_handle = targetHandle;
  g_inside_flag = inside;
  std::memcpy(g_identity, identity, sizeof g_identity);
}
void FakeComponentGuid(const void*, void* out, std::uint32_t) { std::memset(out, 0x5a, 24); }
}  // namespace

// SetTargetInsideBubble's inlined sequence: the find answers an entry index, the position and self flag land in the entry's 0x60-byte
// target, the bubble's identity comes from the +0x1d0 slot, and the target system's inside setter gets (system, target handle, identity, 1).
TEST_F(BindingTest, TheSetTargetInsideAdapterWritesTheTargetEntry) {
  World world;
  void* vtable[64] = {};
  vtable[buahb::kPcComponentGuidSlot] = reinterpret_cast<void*>(&FakeComponentGuid);
  *reinterpret_cast<void**>(&world.first) = vtable;
  buahb::g_pc.find_target_entry = &FakeFindTargetEntry;
  buahb::g_pc.refresh_cache = &FakeRefreshHandle;
  buahb::g_pc.set_inside_bubble = &FakeSetInside;
  const ne::SCompactPoolHandle handle{kHandleIndex, 0};
  const ne::C3Vector position{11.0f, 22.0f, 33.0f};
  world.first.SetTargetInsideBubble(handle, ne::CComponentHandle<nrg::CR15NetHealBubbleTargetCS>{}, position, 9);
  EXPECT_EQ(g_find_bubble_handle, static_cast<std::uint32_t>(kHandleIndex));
  EXPECT_EQ(g_inside_system, static_cast<void*>(&g_inside_system_marker));
  EXPECT_EQ(g_inside_target_handle, 77u);
  EXPECT_EQ(g_inside_flag, 1u);
  EXPECT_EQ(g_identity[0], 0x5a);
  EXPECT_EQ(g_identity[23], 0x5a);
  const auto* const entry = reinterpret_cast<const std::uint8_t*>(&world.instances[kHandleSlot]);
  const std::size_t slot = buahb::kPcTargetListOffset + 2 * buahb::kPcTargetEntryStride;
  EXPECT_EQ(std::memcmp(entry + slot + buahb::kPcTargetPositionOffset, &position, sizeof position), 0);
  EXPECT_EQ(*reinterpret_cast<const std::uint32_t*>(entry + slot + buahb::kPcTargetSelfOffset), 9u);
}

// The six Find entry points write the handle; the by-actor variants take the guid's SActor, the by-GUID variants its address.
TEST_F(BindingTest, TheFindAdaptersUseThePcEntryPoints) {
  World world;
  auto* const gs = reinterpret_cast<ne::CncaGameSpaceMT*>(&world.first_space);
  const ne::SActorGUID guid{ne::CSymbol64{kSpaceFirst}, ne::SActor{7, 8, 9, 0}};
  buahb::g_pc.find_team = &FakeFindTeam;
  buahb::g_pc.find_damageable = &FakeFindDamageable;
  buahb::g_pc.refresh_cache = &FakeRefresh;
  const ne::CComponentHandle<ne::CTeamCS> team = nrg::FindHandle<ne::CTeamCS>(gs, guid, ne::CSymbol64{kComponentWanted});
  EXPECT_EQ(g_find_actor.index, 7);
  EXPECT_EQ(g_find_actor.uid, 9);
  EXPECT_EQ(g_find_gs, gs);
  EXPECT_EQ(g_find_name, kComponentWanted);
  nrg::FindHandle<nrg::CR15NetDamageableCS>(gs, guid, ne::CSymbol64{-1});
  EXPECT_EQ(g_find_guid, &guid);
  team.RefreshCache();
  EXPECT_TRUE(g_refresh_called);
}

// The body's own balance walk finds no entry in the zeroed lock/table, asks CJsonConfigCS::Json with the settings key, and the sentinel's
// Boolean calls the PC wrapper with the settings key, the flag and the default. The statics carry the PC values.
TEST_F(BindingTest, TheBalanceAdaptersCallThePcWrapper) {
  buahb::g_pc.balance_boolean = &FakeBalanceBoolean;
  EXPECT_EQ(nrg::BalanceJson(ne::CSymbol64{0x1234}), nullptr);
  ne::CJson* const json = nrg::BalanceJson(ne::CSymbol64{buahb::kPcBalanceSettingsKey});
  ASSERT_NE(json, nullptr);
  EXPECT_EQ(json->Boolean(ne::CSymbol64{static_cast<std::int64_t>(0xb63a88f5022867baULL)}, 0), 1);
  EXPECT_EQ(g_balance_key, buahb::kPcBalanceSettingsKey);
  EXPECT_EQ(g_balance_flag, static_cast<std::int64_t>(0xb63a88f5022867baULL));
  EXPECT_EQ(g_balance_def, 0u);
  EXPECT_EQ(nrg::BalanceBoolean(ne::CSymbol64{static_cast<std::int64_t>(0xb63a88f5022867baULL)}), 1);
  EXPECT_EQ(buahb::DAT_038af764.settingskey.value, buahb::kPcBalanceSettingsKey);
  EXPECT_EQ(buahb::DAT_038af764.occlusionflags[3].value, static_cast<std::int64_t>(0x6275f7f36adf4041ULL));
}

TEST_F(BindingTest, TheSimpleAdaptersCallThePcTable) {
  World world;
  buahb::g_pc.gamespace_mt = &FakeGamespaceMT;
  buahb::g_pc.static_raycast_occluded = &FakeRaycast;
  buahb::g_pc.send_event_global = &FakeSendEvent;
  buahb::g_pc.user_id_from_net_id = &FakeUserId;
  buahb::g_pc.primary_body = &FakePrimaryBody;
  buahb::g_pc.resolve_body = &FakeResolveBody;
  buahb::g_pc.local_to_world = &FakeLocalToWorld;
  buahb::g_pc.value = &FakeValue;
  buahb::g_pc.add_current_shield = &FakeAddShield;
  buahb::g_pc.set_target_outside_bubble = &FakeSetTargetOutside;

  EXPECT_EQ(world.first_space.GameSpaceMT(ne::CSymbol64{kSpaceFirst}), reinterpret_cast<ne::CncaGameSpaceMT*>(&world.first_space));
  EXPECT_EQ(g_mt_id, kSpaceFirst);

  const ne::C3Vector a{1.0f, 2.0f, 3.0f};
  const ne::C3Vector b{4.0f, 5.0f, 6.0f};
  EXPECT_EQ(world.first_space.StaticRaycastOccluded(a, b), 1);
  EXPECT_EQ(g_ray_calls, 1);
  EXPECT_FLOAT_EQ(g_ray_a.z, 3.0f);
  EXPECT_FLOAT_EQ(g_ray_b.x, 4.0f);

  const std::uint8_t data[16] = {};
  world.first_space.SendEventGlobal(ne::CSymbol64{kSpaceSecond}, data, sizeof data, ne::CSymbol64{-1}, 1);
  EXPECT_EQ(g_event_symbol, kSpaceSecond);
  EXPECT_EQ(g_event_size, 16u);
  EXPECT_EQ(g_event_a4, -1);
  EXPECT_EQ(g_event_a5, 1u);

  nrg::CR15NetGame net{};
  EXPECT_EQ(net.UserIdFromNetId(7).value, 42u);
  EXPECT_EQ(g_user_netid, 7u);

  const ne::SCompactPoolHandle handle{kHandleIndex, 0};
  EXPECT_EQ(world.physics.PrimaryBody(handle).raw[0], 0);  // the fake forwards the zeroed out value
  EXPECT_EQ(g_primary_handle, static_cast<std::uint32_t>(kHandleIndex));

  ne::CPhTarget target{};
  EXPECT_EQ(target.ResolveBody(), &g_body);

  ne::CTransformCS xform{};
  xform.ComputeLocalToWorldTransfQ(handle);
  EXPECT_EQ(g_hxform, static_cast<std::uint32_t>(kHandleIndex));

  nrg::CR15NetPropertyModifiersCS mods{};
  EXPECT_FLOAT_EQ(mods.Value(handle, nrg::CR15NetPropertyModifiersCS::kHealModifier, 1.0f), 2.5f);
  EXPECT_EQ(g_value_def, 1.0f);
  EXPECT_EQ(g_value_symbol, kPcHealModifier);

  nrg::CR15NetDamageableCS damageable{};
  damageable.AddCurrentShield(handle, 30.0f, nrg::SR15NetUserId{9});
  EXPECT_EQ(g_shield_handle, static_cast<std::uint32_t>(kHandleIndex));
  EXPECT_FLOAT_EQ(g_shield_amount, 30.0f);
  EXPECT_EQ(g_shield_healer, 9u);

  nrg::CR15NetHealBubbleCS bubble{};
  ne::CComponentHandle<nrg::CR15NetHealBubbleTargetCS> outside_target{};
  bubble.SetTargetOutsideBubble(handle, outside_target);
  EXPECT_EQ(g_outside_handle, static_cast<std::uint32_t>(kHandleIndex));
  EXPECT_TRUE(g_outside_target);
}

// The body with no PC function set, in a child process: with the null guard in place the stand-in returns an empty table and the
// child exits kRefusedExit; with the guard removed it calls through a null pointer and the child dies.
[[noreturn]] void DetourWithNoPcFunctionAndExit() {
  World world;
  buahb::UpdateActiveHealBubbleDetour(&world.first, ne::SCompactPoolHandle{kHandleIndex, 0}, kDt);
  std::_Exit(g_find.calls == 0 ? kRefusedExit : kCalledExit);
}

TEST_F(BindingTest, DetourWithNoPcFunctionVisitsNoTarget) {
  ASSERT_EXIT(DetourWithNoPcFunctionAndExit(), ::testing::ExitedWithCode(kRefusedExit), "");
}

}  // namespace
