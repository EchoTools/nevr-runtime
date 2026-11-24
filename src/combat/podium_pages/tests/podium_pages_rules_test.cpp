// Tests for combat/podium_pages/podium_pages_rules.h: the podium terminal's rules page 2 (LOADOUTS), its page state, the page gate
// and the six-row plan. Each decision branch has a case that fails when the branch is changed: NEXT off the rules page is not ours,
// NEXT flips the page both ways and a payload map keeps it, MENU1 and RULES start the page from the payload map, BACK goes to page 1,
// the enable checks are true only on the rules page, and the plan names the six stock sites. The Windows binding (the detours and the
// registration, runtime/combat/podium_pages.cpp) is not built here; its proof is the live run.
#include "combat/podium_pages/podium_pages_rules.h"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <set>
#include <string_view>

namespace pp = nevr_combat::podium_pages;

namespace {

constexpr std::uint8_t kNoPayload = 0;
constexpr std::uint8_t kPayload = 3;
constexpr std::int32_t kOtherPage = 2;
constexpr std::int32_t kNoPage = 0;
constexpr std::size_t kExpectedRows = 6;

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

TEST(PodiumPagesRules, TheRowPlanNamesTheSixStockSitesOfTheTerminal) {
  ASSERT_EQ(pp::kRowCount, kExpectedRows);
  const std::uint32_t expectedRva[kExpectedRows] = {pp::kRestartRva,     pp::kMenu1Rva,      pp::kRulesCheckRva,
                                                    pp::kEnableCheckRva, pp::kMatchCheckRva, pp::kAlignCheckRva};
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
                                                            pp::kEnableCheckBytes, pp::kMatchCheckBytes, pp::kAlignCheckBytes};
  const std::size_t expectedSize[kExpectedRows] = {sizeof pp::kRestartBytes,     sizeof pp::kMenu1Bytes,      sizeof pp::kRulesCheckBytes,
                                                   sizeof pp::kEnableCheckBytes, sizeof pp::kMatchCheckBytes, sizeof pp::kAlignCheckBytes};
  for (std::size_t i = 0; i < kExpectedRows; ++i) {
    EXPECT_EQ(pp::kRowSpecs[i].bytes, expectedBytes[i]) << "row " << i << " points at another row's bytes";
    EXPECT_EQ(pp::kRowSpecs[i].size, expectedSize[i]) << "row " << i << " checks the wrong number of bytes";
  }
}
