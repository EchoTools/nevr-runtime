// Tests for combat/podium_pages/podium_pages_rules.h: the podium terminal's rules page 2 (LOADOUTS), its page state, the page gate
// and the seven-row plan. Each decision branch has a case that fails when the branch is changed: NEXT off the rules page is not ours,
// NEXT flips the page both ways and a payload map keeps it, MENU1 and RULES start the page from the payload map, BACK goes to page 1,
// the enable checks are true only on the rules page, and the plan names the seven stock sites. The Windows binding (the detours and the
// registration, runtime/combat/podium_pages.cpp) is not built here; its proof is the live run.
#include "combat/podium_pages/podium_pages_rules.h"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <set>
#include <string_view>

namespace pp = nevr_combat::podium_pages;

namespace {

constexpr std::uint8_t kNoPayload = 0;
constexpr std::uint8_t kPayload = 3;
constexpr std::int32_t kOtherPage = 2;
constexpr std::int32_t kNoPage = 0;
constexpr std::size_t kExpectedRows = 7;
constexpr std::size_t kMailboxBytes = nevr_combat::rules::kMailboxSize;  // the mailbox: the payload map byte at +30h
constexpr std::uint8_t kStaleCount = 7;      // the count before a press
constexpr std::uint8_t kResumingShown = static_cast<std::uint8_t>(nevr_combat::rules::Pause::kResuming);
constexpr std::uint8_t kWrapCount = 0xFF;    // the largest count, one byte: the next press wraps it to 0
constexpr std::uint32_t kExpectedTeamReadyRva = 0x1D5E0;  // the TEAM READY node, the brief's ReVault read (E10)
constexpr std::uint64_t kExpectedTeamReadyEndFrom = 0x3D138079ULL;  // Cat's TEAM_READY_END_FROM (fix_rules_pages.py)
constexpr std::uint8_t kExpectedTeamReadyPin[] = {0x48, 0x83, 0xec, 0x58, 0x33, 0xd2};  // sub rsp, 58h; xor edx, edx

// A fake node context: ctx -> node -> data, with MenuPage at data + kMenuPage.
struct FakeContext {
  alignas(8) std::uint8_t data[0x200] = {};
  alignas(8) std::uint8_t node[0x80] = {};
  alignas(8) std::uint8_t ctx[0x20] = {};

  explicit FakeContext(std::int32_t menuPage) {
    std::memcpy(data + pp::kMenuPage, &menuPage, sizeof menuPage);
    const std::uint64_t dataAddr = reinterpret_cast<std::uintptr_t>(data);
    std::memcpy(node + pp::kDataPointer, &dataAddr, sizeof dataAddr);
    const std::uint64_t nodeAddr = reinterpret_cast<std::uintptr_t>(node);
    std::memcpy(ctx, &nodeAddr, sizeof nodeAddr);
  }
};

}  // namespace

TEST(PodiumPagesRules, MenuPageIsReadThroughTheContextNodeAndData) {
  const FakeContext rules(pp::kMenuPageRules);
  EXPECT_EQ(pp::MenuPageOf(rules.ctx), pp::kMenuPageRules);
  const FakeContext other(kOtherPage);
  EXPECT_EQ(pp::MenuPageOf(other.ctx), kOtherPage);
}

TEST(PodiumPagesRules, ANullPointerOnTheWayReadsAsNotTheRulesPage) {
  EXPECT_EQ(pp::MenuPageOf(nullptr), kNoPage);
  FakeContext nullNode(pp::kMenuPageRules);
  std::memset(nullNode.ctx, 0, sizeof(std::uint64_t));
  EXPECT_EQ(pp::MenuPageOf(nullNode.ctx), kNoPage);
  FakeContext nullData(pp::kMenuPageRules);
  std::memset(nullData.node + pp::kDataPointer, 0, sizeof(std::uint64_t));
  EXPECT_EQ(pp::MenuPageOf(nullData.ctx), kNoPage);
}

TEST(PodiumPagesRules, EnableAndNextAreOursOnlyOnTheRulesPage) {
  EXPECT_TRUE(pp::EnableShowsTrue(pp::kMenuPageRules));
  EXPECT_FALSE(pp::EnableShowsTrue(kNoPage));
  EXPECT_FALSE(pp::EnableShowsTrue(kOtherPage));
  EXPECT_TRUE(pp::RestartIsOurs(pp::kMenuPageRules));
  EXPECT_FALSE(pp::RestartIsOurs(kNoPage));
  EXPECT_FALSE(pp::RestartIsOurs(kOtherPage));
}

TEST(PodiumPagesRules, NextFlipsThePageBothWaysAndHidesOrShowsTheLabels) {
  pp::PageState state;
  EXPECT_EQ(pp::RestartNext(state, kNoPayload), pp::kHideFrom);
  EXPECT_EQ(state.page, pp::kPageTwo);
  EXPECT_EQ(pp::RestartNext(state, kNoPayload), pp::kShowFrom);
  EXPECT_EQ(state.page, pp::kPageOne);
  EXPECT_EQ(pp::RestartNext(state, kNoPayload), pp::kHideFrom);
  EXPECT_EQ(state.page, pp::kPageTwo);
}

TEST(PodiumPagesRules, APayloadMapKeepsThePageAndOnlyHides) {
  pp::PageState onTwo;
  onTwo.page = pp::kPageTwo;
  EXPECT_EQ(pp::RestartNext(onTwo, kPayload), pp::kHideFrom);
  EXPECT_EQ(onTwo.page, pp::kPageTwo);
  pp::PageState onOne;
  EXPECT_EQ(pp::RestartNext(onOne, kPayload), pp::kHideFrom);
  EXPECT_EQ(onOne.page, pp::kPageOne) << "a payload map never flips the page";
}

TEST(PodiumPagesRules, TheRulesPageStartsOnPageOneOrOnPageTwoForAPayloadMap) {
  pp::PageState state;
  state.page = pp::kPageTwo;
  pp::MenuOneStarts(state, kNoPayload);
  EXPECT_EQ(state.page, pp::kPageOne);
  pp::MenuOneStarts(state, kPayload);
  EXPECT_EQ(state.page, pp::kPageTwo);
}

TEST(PodiumPagesRules, BackGoesToPageOneWithTheBackFlag) {
  pp::PageState state;
  state.page = pp::kPageTwo;
  pp::RulesPress(state, true, kPayload);
  EXPECT_EQ(state.page, pp::kPageOne) << "BACK ignores the payload map";
  EXPECT_EQ(state.press, pp::kPressBack);
}

TEST(PodiumPagesRules, RulesStartsThePageTheMapGivesWithTheRulesFlag) {
  pp::PageState state;
  state.page = pp::kPageTwo;
  pp::RulesPress(state, false, kNoPayload);
  EXPECT_EQ(state.page, pp::kPageOne);
  EXPECT_EQ(state.press, pp::kPressRules);
  pp::RulesPress(state, false, kPayload);
  EXPECT_EQ(state.page, pp::kPageTwo);
  EXPECT_EQ(state.press, pp::kPressRules);
}

TEST(PodiumPagesRules, RulesPressIsBackOnlyOnTheRulesPage) {
  EXPECT_TRUE(pp::RulesPressIsBack(pp::kMenuPageRules)) << "the rules page: the press is BACK";
  EXPECT_FALSE(pp::RulesPressIsBack(kNoPage)) << "page 0: the press is RULES";
  EXPECT_FALSE(pp::RulesPressIsBack(kOtherPage)) << "page 2: the press is RULES";
}

TEST(PodiumPagesRules, TheRowPlanNamesTheSevenStockSitesOfTheTerminal) {
  ASSERT_EQ(pp::kRowCount, kExpectedRows);
  const std::uint32_t expectedRva[kExpectedRows] = {pp::kRestartRva,     pp::kMenu1Rva,      pp::kRulesCheckRva,
                                                    pp::kEnableCheckRva, pp::kMatchCheckRva, pp::kAlignCheckRva,
                                                    pp::kTeamReadyRva};
  std::set<std::uint32_t> seen;
  for (std::size_t i = 0; i < kExpectedRows; ++i) {
    const pp::RowSpec& row = pp::kRowSpecs[i];
    EXPECT_EQ(row.rva, expectedRva[i]) << "row " << i;
    EXPECT_NE(row.bytes, nullptr) << "row " << i;
    EXPECT_GT(row.size, std::size_t{0}) << "row " << i << " checks at least one byte";
    EXPECT_FALSE(std::string_view(row.name).empty()) << "row " << i;
    EXPECT_TRUE(seen.insert(row.rva).second) << "two rows hook one function, rva " << row.rva;
  }
  EXPECT_EQ(pp::kRowSpecs[0].size, sizeof pp::kRestartBytes);
  EXPECT_EQ(pp::kRowSpecs[1].size, sizeof pp::kMenu1Bytes);
  EXPECT_EQ(pp::kRowSpecs[5].size, sizeof pp::kAlignCheckBytes);
  EXPECT_EQ(pp::kRowSpecs[0].bytes, pp::kRestartBytes);
  EXPECT_EQ(pp::kRowSpecs[5].bytes, pp::kAlignCheckBytes);
  // Every row names its own byte array and size, not another row's: a row pointed at the wrong array fails here.
  const std::uint8_t* const expectedBytes[kExpectedRows] = {pp::kRestartBytes,     pp::kMenu1Bytes,      pp::kRulesCheckBytes,
                                                            pp::kEnableCheckBytes, pp::kMatchCheckBytes, pp::kAlignCheckBytes,
                                                            pp::kTeamReadyBytes};
  const std::size_t expectedSize[kExpectedRows] = {sizeof pp::kRestartBytes,     sizeof pp::kMenu1Bytes,      sizeof pp::kRulesCheckBytes,
                                                   sizeof pp::kEnableCheckBytes, sizeof pp::kMatchCheckBytes, sizeof pp::kAlignCheckBytes,
                                                   sizeof pp::kTeamReadyBytes};
  for (std::size_t i = 0; i < kExpectedRows; ++i) {
    EXPECT_EQ(pp::kRowSpecs[i].bytes, expectedBytes[i]) << "row " << i << " points at another row's bytes";
    EXPECT_EQ(pp::kRowSpecs[i].size, expectedSize[i]) << "row " << i << " checks the wrong number of bytes";
  }
}

// The TEAM READY press (the seventh row, TEAM_READY_NODE 0x1D5E0): while the match is live it asks PAUSE of the server, and the
// node ends its thread. Cat's cave (fix_rules_pages.py:56-77) writes the ask as (paused ^ 1) | 0x20; the value bit is taken as
// (paused ^ 1) & 1, which the server reads (veilnet.cpp:846: bit 0 is the value, bit 1 is not a flag); the client's reader takes the same bit at veilnet.cpp:2348.
namespace {

// The mailbox bytes the press reads and writes, one buffer per case (volatile as the binding passes them, the pure decision takes it).
struct FakeMailbox {
  volatile std::uint8_t bytes[kMailboxBytes] = {};
  volatile std::uint8_t* get() { return bytes; }
};

}  // namespace

TEST(PodiumPagesRules, TeamReadyPressBeforeTheMatchIsLiveRunsStock) {
  FakeMailbox m;
  m.bytes[pp::kMatchLive] = 0;
  m.bytes[pp::kAskCount] = kStaleCount;
  EXPECT_FALSE(pp::TeamReadyPress(m.get()).has_value()) << "not live: the stock TeamReady body runs";
  EXPECT_EQ(m.bytes[pp::kAskCount], kStaleCount) << "not live: no ask is counted";
  EXPECT_EQ(m.bytes[pp::kAskValue], 0) << "not live: no ask value is written";
}

TEST(PodiumPagesRules, TeamReadyPressWhileLiveAsksPauseOnAndEndsTheThread) {
  FakeMailbox m;
  m.bytes[pp::kMatchLive] = 1;
  m.bytes[pp::kPausedShown] = 0;
  m.bytes[pp::kAskCount] = 0;
  const std::optional<std::uint64_t> next = pp::TeamReadyPress(m.get());
  ASSERT_TRUE(next.has_value()) << "live: the press is ours";
  EXPECT_EQ(*next, pp::kTeamReadyEndFrom) << "the node returns the thread's end";
  EXPECT_EQ(m.bytes[pp::kAskValue], pp::kWantPause | 1) << "not paused: the ask is PAUSE on";
  EXPECT_EQ(m.bytes[pp::kAskCount], 1) << "the count the server reads moves once";
}

TEST(PodiumPagesRules, TeamReadyPressWhilePausedAsksPauseOff) {
  FakeMailbox m;
  m.bytes[pp::kMatchLive] = 1;
  m.bytes[pp::kPausedShown] = 1;
  ASSERT_TRUE(pp::TeamReadyPress(m.get()).has_value());
  EXPECT_EQ(m.bytes[pp::kAskValue], pp::kWantPause) << "paused: the ask is PAUSE off (value bit 0)";
}

TEST(PodiumPagesRules, TeamReadyPressWhileResumingAsksPauseOn) {
  FakeMailbox m;
  m.bytes[pp::kMatchLive] = 1;
  m.bytes[pp::kPausedShown] = kResumingShown;
  ASSERT_TRUE(pp::TeamReadyPress(m.get()).has_value());
  // The whole byte, not two bits: Cat's unmasked (paused ^ 1) | 0x20 writes 0x23 here, and the masked form writes 0x21.
  EXPECT_EQ(m.bytes[pp::kAskValue], pp::kWantPause | 1) << "resuming: the value bit is on, the PAUSE flag is set, no bit 1";
}

TEST(PodiumPagesRules, TeamReadyPressCountsEachPressAndWrapsAtAByte) {
  FakeMailbox m;
  m.bytes[pp::kMatchLive] = 1;
  m.bytes[pp::kAskCount] = kWrapCount;
  ASSERT_TRUE(pp::TeamReadyPress(m.get()).has_value());
  EXPECT_EQ(m.bytes[pp::kAskCount], 0) << "the count is one byte, as the server's reader expects";
  ASSERT_TRUE(pp::TeamReadyPress(m.get()).has_value());
  EXPECT_EQ(m.bytes[pp::kAskCount], 1);
}

TEST(PodiumPagesRules, TeamReadyPressWithoutAMailboxRunsStock) {
  EXPECT_FALSE(pp::TeamReadyPress(nullptr).has_value()) << "no mailbox: the stock body runs and nothing is written";
}

// The TEAM READY constants are compared with independent values, not with themselves: a changed value fails here on the host.
TEST(PodiumPagesRules, TeamReadyConstantsAreTheStockValues) {
  EXPECT_EQ(pp::kTeamReadyRva, kExpectedTeamReadyRva);
  EXPECT_EQ(pp::kTeamReadyEndFrom, kExpectedTeamReadyEndFrom);
  ASSERT_EQ(sizeof pp::kTeamReadyBytes, sizeof kExpectedTeamReadyPin);
  EXPECT_EQ(std::memcmp(pp::kTeamReadyBytes, kExpectedTeamReadyPin, sizeof kExpectedTeamReadyPin), 0);
}
