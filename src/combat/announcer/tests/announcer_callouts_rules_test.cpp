// The decision half of the announcer callouts (src/combat/announcer/announcer_callouts_rules.h): the gear lines and their events,
// the event list the query extends, the PULSAR decision of the handler, and the read's override. The header includes no Windows
// header and touches no game memory; the PC edge that calls it is src/runtime/combat/bindings/announcer_callouts.cpp, whose rows
// are tested by announcer_callouts_binding_test.cpp.
//
// The stock facts checked here are the ones the header and the binding's header comment state from the stock script's disassembly
// (7c10e713aec2f12b.dll): the Wwise ids of the PULSAR and blazar events, the event-list size and the handler's PULSAR branch; and
// the content-set gate: the bank record under the combat_content label, and what a boot set and a fetched set do.

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <set>
#include <string>
#include <vector>

#include "combat/announcer/announcer_callouts_rules.h"
#include "nevr/symbol_hash.h"

namespace {

namespace ac = nevr_combat::announcer_callouts;

// Named literals of this file (AGENTS.md "No magic numbers").
constexpr std::uint32_t kBlazarWwise = 0x5e486409u;       // the id the stock script writes for vo_hra_gun_equip_blazar
constexpr std::uint32_t kPulsarWwiseExpected = 0x18A0F124u;  // PULSAR's Wwise event (vo_hra_gun_equip_pulsar)
constexpr std::size_t kTableSizeExpected = 26;            // the game's 20 names plus our six
constexpr std::size_t kGameEventCountExpected = 20;
constexpr std::size_t kAddedNamesExpected = 6;
constexpr std::size_t kLineCountExpected = 7;
constexpr std::size_t kIndexTranslocator = 0;
constexpr std::size_t kIndexPoint = 5;
constexpr std::size_t kIndexBlazar = 6;
constexpr std::int32_t kIdleBusy = 0;
constexpr std::int32_t kJustBusy = 1;
constexpr std::int32_t kBusyBeyond = 2;
constexpr std::int32_t kBelowBusy = -1;
constexpr std::uint32_t kAnswerKnown = 1;
constexpr std::uint32_t kAnswerOther = 0;
constexpr std::uint32_t kCountShort = 19;
constexpr std::uint32_t kOtherEvent = 0x12345678u;
constexpr std::uint32_t kTakenEvent = 0x0badf00du;
constexpr std::uint32_t kNoTaken = 0;
constexpr std::uint64_t kOtherKey = 0x41d2c22b1f2d130cULL;
constexpr int kNoLine = -1;
constexpr std::uint64_t kBankTypeExpected = 0x6d358eef7bb85a98ULL;  // the bank's record type in the CDN manifest
constexpr std::uint64_t kBankNameExpected = 0x03f1464db1fe49b5ULL;  // the Wwise bank fix_vo.py's lines are added to
constexpr std::uint32_t kPostersIndex = 0;
constexpr std::uint32_t kCombatIndex = 1;
constexpr std::uint32_t kPastTheLabels = 2;
constexpr bool kHolds = true;
constexpr bool kLacks = false;
constexpr bool kBoot = true;
constexpr bool kFetched = false;
constexpr bool kYes = true;
constexpr bool kNo = false;

// The six names the query adds, in the order the header and the stock table hold them (the lines with no listener of their own).
constexpr const char* kAddedNames[] = {
    "evt_vo_hra_equip_grenade_loc", "evt_vo_hra_equip_grenade_dot", "evt_vo_hra_equip_grenade_drone",
    "evt_vo_hra_equip_ability_smoke", "evt_vo_hra_equip_ability_buff", "evt_vo_hra_equip_ability_point",
};

// The seven lines, in fix_vo.py's order: game event name, Wwise name.
constexpr const char* kLineNames[] = {"translocator", "dot_field", "drone", "umbral_veil", "overcharge", "point", "blazar"};
constexpr const char* kLineGameNames[] = {
    "evt_vo_hra_equip_grenade_loc",  "evt_vo_hra_equip_grenade_dot",   "evt_vo_hra_equip_grenade_drone",
    "evt_vo_hra_equip_ability_smoke", "evt_vo_hra_equip_ability_buff", "evt_vo_hra_equip_ability_point",
    "evt_vo_hra_equip_weapon_chain",
};

TEST(AnnouncerRulesFnv, BlazarWwiseIdIsTheStockOne) {
  EXPECT_EQ(ac::Fnv1("vo_hra_gun_equip_blazar"), kBlazarWwise);
}

TEST(AnnouncerRulesFnv, PulsarWwiseIdIsThePulsarEvent) {
  EXPECT_EQ(ac::Fnv1("vo_hra_gun_equip_pulsar"), kPulsarWwiseExpected);
  EXPECT_EQ(ac::kPulsarEvent, kPulsarWwiseExpected);
}

TEST(AnnouncerRulesFnv, HashIsOfTheLowerCaseName) {
  EXPECT_EQ(ac::Fnv1("VO_HRA_GUN_EQUIP_BLAZAR"), ac::Fnv1("vo_hra_gun_equip_blazar"));
}

TEST(AnnouncerRulesTable, SevenLinesInFixOrderWithTheirWwiseIds) {
  ASSERT_EQ(ac::kLineCount, kLineCountExpected);
  for (std::size_t i = 0; i < kLineCountExpected; ++i) {
    EXPECT_EQ(std::string(ac::kLines[i].name), std::string(kLineNames[i])) << "line " << i;
    EXPECT_EQ(std::string(ac::kLines[i].game_name), std::string(kLineGameNames[i])) << "line " << i;
  }
  EXPECT_EQ(ac::kLines[kIndexBlazar].wwise, kBlazarWwise);
}

TEST(AnnouncerRulesTable, EveryLineIsFoundByItsGameEvent) {
  for (std::size_t i = 0; i < kLineCountExpected; ++i) {
    EXPECT_EQ(ac::FindLine(EchoVR::CSymbol64Hash(kLineGameNames[i])), static_cast<int>(i)) << "line " << i;
  }
}

TEST(AnnouncerRulesTable, AnUnknownEventIsNoLine) {
  EXPECT_EQ(ac::FindLine(EchoVR::CSymbol64Hash("evt_vo_hra_equip_weapon_nothing")), kNoLine);
  EXPECT_EQ(ac::FindLine(kOtherKey), kNoLine);
}

TEST(AnnouncerRulesTable, LineNamesAreDistinct) {
  std::set<std::uint64_t> events;
  std::set<std::uint32_t> wwise;
  for (std::size_t i = 0; i < kLineCountExpected; ++i) {
    events.insert(ac::kLines[i].game_event);
    wwise.insert(ac::kLines[i].wwise);
  }
  EXPECT_EQ(events.size(), kLineCountExpected);
  EXPECT_EQ(wwise.size(), kLineCountExpected);
}

TEST(AnnouncerRulesNames, TableIsTheGameListPlusSixNames) {
  EXPECT_EQ(ac::kGameEventCount, kGameEventCountExpected);
  EXPECT_EQ(ac::kAddedNames, kAddedNamesExpected);
  EXPECT_EQ(ac::kTableSize, kTableSizeExpected);
}

TEST(AnnouncerRulesNames, AddedNamesAreTheSixLinesWithNoListener) {
  for (std::size_t i = 0; i < kAddedNamesExpected; ++i) {
    EXPECT_EQ(std::string(ac::AddedEventName(i)), std::string(kAddedNames[i])) << "added name " << i;
  }
  EXPECT_EQ(ac::AddedEventName(kIndexPoint), std::string(kAddedNames[kIndexPoint]));
  EXPECT_EQ(ac::AddedEventName(kIndexTranslocator), std::string(kAddedNames[kIndexTranslocator]));
}

TEST(AnnouncerRulesQuery, ExtendsOnlyTheEventsQueryWithTheGameCount) {
  EXPECT_TRUE(ac::IsEventsQuery(ac::kEventsKey, kAnswerKnown, static_cast<std::uint32_t>(kGameEventCountExpected)));
  EXPECT_FALSE(ac::IsEventsQuery(kOtherKey, kAnswerKnown, static_cast<std::uint32_t>(kGameEventCountExpected)))
      << "a different key is another query";
  EXPECT_FALSE(ac::IsEventsQuery(ac::kEventsKey, kAnswerOther, static_cast<std::uint32_t>(kGameEventCountExpected)))
      << "an unanswered query is not extended";
  EXPECT_FALSE(ac::IsEventsQuery(ac::kEventsKey, kAnswerKnown, kCountShort))
      << "a list of another length is not the game's list";
}

TEST(AnnouncerRulesHandle, IdlePulsarPlaysTheLine) {
  EXPECT_EQ(ac::DecideHandle(0, kIdleBusy), ac::HandleAction::kPlay);
  EXPECT_EQ(ac::DecideHandle(static_cast<int>(kIndexBlazar), kIdleBusy), ac::HandleAction::kPlay);
}

TEST(AnnouncerRulesHandle, BelowBusyStillPlays) {
  EXPECT_EQ(ac::DecideHandle(0, kBelowBusy), ac::HandleAction::kPlay);
}

TEST(AnnouncerRulesHandle, BusyPulsarDropsTheLineAndTakesTheEvent) {
  EXPECT_EQ(ac::DecideHandle(0, kJustBusy), ac::HandleAction::kDropPulsarBusy);
  EXPECT_EQ(ac::DecideHandle(0, kBusyBeyond), ac::HandleAction::kDropPulsarBusy);
}

TEST(AnnouncerRulesHandle, AnUnknownEventIsNotOurs) {
  EXPECT_EQ(ac::DecideHandle(kNoLine, kIdleBusy), ac::HandleAction::kNotOurs);
  EXPECT_EQ(ac::DecideHandle(kNoLine, kJustBusy), ac::HandleAction::kNotOurs)
      << "an unknown event goes to the stock handler whatever PULSAR is doing";
}

TEST(AnnouncerRulesRead, OnlyThePulsarEventTakesTheOverride) {
  EXPECT_TRUE(ac::PlaysOverride(ac::kPulsarEvent));
  EXPECT_FALSE(ac::PlaysOverride(kOtherEvent));
  EXPECT_FALSE(ac::PlaysOverride(ac::kLines[0].wwise));
}

TEST(AnnouncerRulesRead, AnOverrideReplacesThePulsarEvent) {
  EXPECT_EQ(ac::ReadEvent(ac::kPulsarEvent, kTakenEvent), kTakenEvent);
}

TEST(AnnouncerRulesRead, NoOverrideKeepsThePulsarEvent) {
  EXPECT_EQ(ac::ReadEvent(ac::kPulsarEvent, kNoTaken), ac::kPulsarEvent);
}

TEST(AnnouncerRulesRead, ANonPulsarEventIsNeverChanged) {
  EXPECT_EQ(ac::ReadEvent(kOtherEvent, kTakenEvent), kOtherEvent);
}

TEST(AnnouncerRulesGate, TheBankRecordIsTheCombatContentBank) {
  EXPECT_EQ(std::string(ac::kRecordsLabel), "combat_content");
  EXPECT_EQ(ac::kBankType, kBankTypeExpected);
  EXPECT_EQ(ac::kBankName, kBankNameExpected);
}

TEST(AnnouncerRulesGate, OnlyTheRecordsLabelsTagCounts) {
  const std::vector<std::string> labels = {"lobby_posters", "combat_content"};
  EXPECT_TRUE(ac::BankUnderRecordsLabel(kCombatIndex, labels));
  EXPECT_FALSE(ac::BankUnderRecordsLabel(kPostersIndex, labels)) << "the bank under another label";
  // The past-the-end tag is passed through a volatile. As a constant, it lets GCC 16 fold this call into the vector construction above
  // and report -Werror=array-bounds on an element the call never reads (fold batches 349 and 353). The value is the same.
  volatile std::uint32_t pastTheLabels = kPastTheLabels;
  EXPECT_FALSE(ac::BankUnderRecordsLabel(pastTheLabels, labels)) << "a tag with no label name";
  EXPECT_FALSE(ac::BankUnderRecordsLabel(kPostersIndex, {})) << "a set with no labels";
}

TEST(AnnouncerRulesGate, ASetWithoutTheBankDoesNothing) {
  EXPECT_EQ(ac::DecidePublished(kLacks, kBoot, kNo, kNo), ac::PublishAction::kNothing);
  EXPECT_EQ(ac::DecidePublished(kLacks, kFetched, kNo, kNo), ac::PublishAction::kNothing);
}

TEST(AnnouncerRulesGate, ABootSetWithTheBankRegisters) {
  EXPECT_EQ(ac::DecidePublished(kHolds, kBoot, kNo, kNo), ac::PublishAction::kRegister);
  EXPECT_EQ(ac::DecidePublished(kHolds, kBoot, kYes, kNo), ac::PublishAction::kRegister)
      << "a second boot set registers again, which Register's own guard makes a no-op";
}

TEST(AnnouncerRulesGate, AFetchedSetWithTheBankDefersOnceAndOnlyBeforeARegistration) {
  EXPECT_EQ(ac::DecidePublished(kHolds, kFetched, kNo, kNo), ac::PublishAction::kDefer);
  EXPECT_EQ(ac::DecidePublished(kHolds, kFetched, kNo, kYes), ac::PublishAction::kNothing) << "the line is said once";
  EXPECT_EQ(ac::DecidePublished(kHolds, kFetched, kYes, kNo), ac::PublishAction::kNothing)
      << "the boot set registered: a later set changes nothing";
}

}  // namespace
