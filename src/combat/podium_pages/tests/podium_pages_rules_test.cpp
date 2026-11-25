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
// node ends its thread. Cat's cave (fix_rules_pages.py, its TEAM READY row) writes the ask as (paused ^ 1) | 0x20; the value bit is taken as
// (paused ^ 1) & 1, which the server reads (veilnet.cpp, Handle: bit 0 is the value, bit 1 is not a flag); the client's reader, in veilnet.cpp's Tick, takes the same bit.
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

// ---- S3: TEAM READY grey, the shared node body of the six Cat sites (team_ready_grey.cpp) ------------------------------------------
// Each case fails when the body it names changes: the PAUSE choice at the store, the owner reference, the wait block, the child index
// arithmetic, the pending count, the follow call and the finished mark. The full-table hazard is kept, and a death test pins it.
// The body is included inside its own namespace, as the binding does, and this test defines the two externs it declares.
namespace grey_test_binding {
#include "combat/podium_pages/team_ready_grey.cpp"
using FollowFn = std::int64_t (*)(std::uint8_t* node_entry);
FollowFn g_followImpl = nullptr;
const volatile std::uint8_t* pause_allowed = nullptr;
extern "C" std::int64_t follow_node_chain(std::uint8_t* node_entry) { return g_followImpl(node_entry); }
}  // namespace grey_test_binding
namespace grey = grey_test_binding;

namespace {

constexpr std::size_t kGreyTableBytes = grey::kEntryCount * grey::kEntryStride;
constexpr std::uint64_t kGreyGeneration = 0x1122334455667788ULL;
constexpr std::uint64_t kGreyArgument = 0x0102030405060708ULL;
constexpr std::uint64_t kGreyInheritD0 = 0x2A2B2C2D2E2F3031ULL;
constexpr std::uint64_t kGreyInheritB8 = 0x3A3B3C3D3E3F4041ULL;
constexpr std::int32_t kGreyOwnerRefs = 4;
constexpr std::uint8_t kPauseOff = 0;
constexpr std::uint8_t kPauseOn = 1;
constexpr std::uint8_t kPauseOnOther = 2;
constexpr std::size_t kBusyBeforeSpawn = 3;
constexpr std::int64_t kFinishedMark = -2;
constexpr std::int64_t kNotPending = 0;
constexpr std::int32_t kPendingOnSpawnValue = 1;
constexpr std::uintptr_t kChildNodeOffset = grey::kEntryNode;

struct GreyFollow {
  int calls = 0;
  std::uint8_t* last = nullptr;
  std::int64_t childEnds = 0;  // 1: the chain ends (the child's node becomes -1)
};

GreyFollow g_greyFollow;

std::int64_t FakeFollow(std::uint8_t* entry) {
  ++g_greyFollow.calls;
  g_greyFollow.last = entry;
  if (g_greyFollow.childEnds != 0) grey::Store<std::int64_t>(entry, kChildNodeOffset, grey::kFreeEntry);
  return 0;
}

// Host memory laid out as the game lays the records: a context, its data, a table of entries, an owner, a wait block and self.
constexpr std::size_t kGreyCtxBytes = 0x100;
constexpr std::size_t kGreyOwnerBytes = 0x10;
constexpr std::size_t kGreyWaitBytes = 0x40;
constexpr std::size_t kGreyDataBytes = grey::kDataArgument + grey::kSlotSize + grey::kSlotSize;

struct GreyWorld {
  alignas(8) std::uint8_t ctx[kGreyCtxBytes] = {};
  alignas(8) std::uint8_t data[kGreyDataBytes] = {};
  alignas(8) std::uint8_t table[kGreyTableBytes] = {};
  alignas(8) std::uint8_t owner[kGreyOwnerBytes] = {};
  alignas(8) std::uint8_t wait[kGreyWaitBytes] = {};
  alignas(8) std::uint8_t self[grey::kEntryStride] = {};
  volatile std::uint8_t pause = kPauseOff;

  GreyWorld() {
    g_greyFollow = GreyFollow{};
    for (std::size_t n = 0; n < grey::kEntryCount; ++n) {
      grey::Store<std::int64_t>(table, n * grey::kEntryStride + kChildNodeOffset, grey::kFreeEntry);
    }
    grey::Store<std::int64_t>(ctx, grey::kCtxGeneration, static_cast<std::int64_t>(kGreyGeneration));
    grey::Store<std::uint8_t*>(ctx, grey::kCtxData, data);
    grey::Store<std::uint8_t*>(ctx, grey::kCtxTable, table);
    grey::Store<std::uint64_t>(data, grey::kDataArgument, kGreyArgument);
    grey::Store<std::int32_t>(owner, grey::kOwnerRefCount, kGreyOwnerRefs);
    grey::Store<std::uint8_t*>(self, grey::kSelfContext, ctx);
    grey::Store<std::uint8_t*>(self, grey::kEntryOwner, owner);
    grey::Store<std::uint8_t*>(self, grey::kEntryWaitBlock, wait);
    grey::Store<std::int64_t>(self, grey::kEntryChild, grey::kNoChild);
    grey::Store<std::int64_t>(self, grey::kEntryInheritD0, static_cast<std::int64_t>(kGreyInheritD0));
    grey::Store<std::int64_t>(self, grey::kEntryInherit, static_cast<std::int64_t>(kGreyInheritB8));
  }

  std::uint8_t* Child(std::size_t index) { return table + index * grey::kEntryStride; }

  std::int64_t Run(grey::FollowFn follow = &FakeFollow) {
    grey::g_followImpl = follow;
    grey::pause_allowed = &pause;
    return grey::script_node_0b1a2557_run_disable_button(self);
  }
};

}  // namespace

TEST(TeamReadyGrey, AnEmptyPauseByteStartsDisableButtonInTheChild) {
  GreyWorld w;
  w.pause = kPauseOff;
  w.Run();
  EXPECT_EQ(grey::Load<std::uint64_t>(w.Child(0), kChildNodeOffset), grey::kDisableButtonNode);
}

TEST(TeamReadyGrey, AnyNonzeroPauseByteStartsEnableButtonInTheChild) {
  for (std::uint8_t byte : {kPauseOn, kPauseOnOther}) {
    GreyWorld w;
    w.pause = byte;
    w.Run();
    EXPECT_EQ(grey::Load<std::uint64_t>(w.Child(0), kChildNodeOffset), grey::kEnableButtonNode) << "byte " << int{byte};
  }
}

TEST(TeamReadyGrey, AMissingPauseByteReadsAsNotAllowed) {
  EXPECT_EQ(grey::StartNodeFor(nullptr), grey::kDisableButtonNode);
  const volatile std::uint8_t off = kPauseOff;
  const volatile std::uint8_t on = kPauseOn;
  EXPECT_EQ(grey::StartNodeFor(&off), grey::kDisableButtonNode);
  EXPECT_EQ(grey::StartNodeFor(&on), grey::kEnableButtonNode);
}

TEST(TeamReadyGrey, ASpawnTakesTheOwnerWaitBlockAndTheArgumentAsTheOriginalDoes) {
  GreyWorld w;
  w.Run();
  auto* child = w.Child(0);
  EXPECT_EQ(grey::Load<std::uint8_t*>(child, grey::kEntryOwner), w.owner);
  EXPECT_EQ(grey::Load<std::int32_t>(w.owner, grey::kOwnerRefCount), kGreyOwnerRefs + 1);
  EXPECT_EQ(grey::Load<std::uint8_t*>(child, grey::kEntryWait), w.wait);
  EXPECT_EQ(grey::Load<std::int32_t>(w.wait, grey::kWaitPending), kPendingOnSpawnValue);
  EXPECT_EQ(grey::Load<std::uint64_t>(w.wait, grey::kWaitTag), grey::kWaitBlockTag);
  EXPECT_EQ(grey::Load<std::uint64_t>(w.wait, grey::kWaitArgument), kGreyArgument);
  EXPECT_EQ(grey::Load<std::uint8_t*>(child, grey::kEntryArgPointer), w.wait + grey::kWaitArgument);
  EXPECT_EQ(grey::Load<std::uint8_t>(child, grey::kEntryFlag), 1);
  EXPECT_EQ(grey::Load<std::int64_t>(child, grey::kEntryInheritD0), static_cast<std::int64_t>(kGreyInheritD0));
  EXPECT_EQ(grey::Load<std::int64_t>(child, grey::kEntryInherit), static_cast<std::int64_t>(kGreyInheritB8));
  EXPECT_EQ(grey::Load<std::int64_t>(child, grey::kEntryC0), grey::kUnset);
  EXPECT_EQ(grey::Load<std::int32_t>(child, grey::kEntryIndex), 0);
  EXPECT_EQ(grey::Load<std::int64_t>(child, grey::kEntryStamp), static_cast<std::int64_t>(kGreyGeneration));
}

TEST(TeamReadyGrey, TheChildIndexIsTheEntryOffsetFromTheTable) {
  GreyWorld w;
  for (std::size_t n = 0; n < kBusyBeforeSpawn; ++n) grey::Store<std::int64_t>(w.Child(n), kChildNodeOffset, 1);
  w.Run();
  EXPECT_EQ(grey::Load<std::int64_t>(w.self, grey::kEntryChild), static_cast<std::int64_t>(kBusyBeforeSpawn));
  EXPECT_EQ(grey::Load<std::uint8_t*>(w.Child(kBusyBeforeSpawn), grey::kEntryWait), w.wait);
  EXPECT_EQ(grey::Load<std::int32_t>(w.Child(kBusyBeforeSpawn), grey::kEntryIndex), static_cast<std::int32_t>(kBusyBeforeSpawn));
}

TEST(TeamReadyGrey, ALaterEntryRunsTheChildWithoutSpawningAgain) {
  GreyWorld w;
  w.Run();
  EXPECT_EQ(g_greyFollow.calls, 1);
  EXPECT_EQ(g_greyFollow.last, w.Child(0));
  const std::int32_t refs = grey::Load<std::int32_t>(w.owner, grey::kOwnerRefCount);
  const std::int64_t rc = w.Run();
  EXPECT_EQ(rc, grey::kSuspend) << "the wait block is still pending, so the node suspends";
  EXPECT_EQ(g_greyFollow.calls, 2);
  EXPECT_EQ(grey::Load<std::int32_t>(w.owner, grey::kOwnerRefCount), refs) << "no second spawn takes a second reference";
  EXPECT_EQ(grey::Load<std::uint64_t>(w.Child(0), kChildNodeOffset), grey::kDisableButtonNode) << "the start node is not rewritten";
}

TEST(TeamReadyGrey, ChildEndingMarksItFinishedAndTheNodeContinuesWhenNothingIsPending) {
  GreyWorld w;
  g_greyFollow.childEnds = 1;
  EXPECT_EQ(w.Run(), grey::kSuspend);
  EXPECT_EQ(grey::Load<std::int64_t>(w.self, grey::kEntryChild), kFinishedMark);
  grey::Store<std::int32_t>(w.wait, grey::kWaitPending, kNotPending);
  EXPECT_EQ(w.Run(), 0) << "finished child and no pending count: continue on output 0";
  EXPECT_EQ(g_greyFollow.calls, 1) << "a finished child is not run again";
}

TEST(TeamReadyGrey, ASpawnThatWasNotPendingDoesNotSuspend) {
  GreyWorld w;
  g_greyFollow.childEnds = 1;
  w.Run();
  grey::Store<std::int32_t>(w.wait, grey::kWaitPending, kNotPending);
  EXPECT_EQ(w.Run(), 0);
}

TEST(TeamReadyGrey, AFullTableWritesThroughTheNullChildAsTheOriginalDoes) {
  // Kept hazard (kept faithful to the reconstruction; the owner has not decided it): with every entry busy, the start node is written to address 0x10.
  GreyWorld w;
  for (std::size_t n = 0; n < grey::kEntryCount; ++n) grey::Store<std::int64_t>(w.Child(n), kChildNodeOffset, 1);
  EXPECT_DEATH(w.Run(), "");
}

TEST(TeamReadyGrey, TheConstantsAreTheReconstructionsValues) {
  // The expected values, each declared once here: the reconstruction's own numbers.
  constexpr std::uint64_t kExpectedDisableButton = 0xD7552910ULL;
  constexpr std::uint64_t kExpectedEnableButton = 0x9252F6F0ULL;
  constexpr std::uint64_t kExpectedWaitTag = 0x7B363F6A0DA42070ULL;
  constexpr std::uintptr_t kExpectedFollowRva = 0xA020;
  constexpr std::uint32_t kExpectedEntryCount = 0x41;
  constexpr std::uint32_t kExpectedEntryStride = 0xE0;
  constexpr std::uintptr_t kExpectedCtxTable = 0x70;
  constexpr std::uintptr_t kExpectedDataArgument = 0x478;
  constexpr std::uintptr_t kExpectedEntryNode = 0x10;
  constexpr std::uintptr_t kExpectedEntryChild = 0x48;
  constexpr std::uintptr_t kExpectedEntryWaitBlock = 0xB0;
  constexpr std::uintptr_t kExpectedEntryArgPointer = 0xC8;
  constexpr std::uintptr_t kExpectedWaitArgument = 0x10;
  EXPECT_EQ(grey::kDisableButtonNode, kExpectedDisableButton);
  EXPECT_EQ(grey::kEnableButtonNode, kExpectedEnableButton);
  EXPECT_EQ(grey::kWaitBlockTag, kExpectedWaitTag);
  EXPECT_EQ(grey::kFollowNodeChainRva, kExpectedFollowRva);
  EXPECT_EQ(grey::kEntryCount, kExpectedEntryCount);
  EXPECT_EQ(grey::kEntryStride, kExpectedEntryStride);
  EXPECT_EQ(grey::kCtxTable, kExpectedCtxTable);
  EXPECT_EQ(grey::kDataArgument, kExpectedDataArgument);
  EXPECT_EQ(grey::kEntryNode, kExpectedEntryNode);
  EXPECT_EQ(grey::kEntryChild, kExpectedEntryChild);
  EXPECT_EQ(grey::kEntryWaitBlock, kExpectedEntryWaitBlock);
  EXPECT_EQ(grey::kEntryArgPointer, kExpectedEntryArgPointer);
  EXPECT_EQ(grey::kWaitArgument, kExpectedWaitArgument);
}

// The review's gaps (B1, B2): the reset of a claimed entry is observable, and the pin ends at the DisableButton store.
TEST(TeamReadyGrey, ThePinEndsAtTheDisableButtonStoreItNames) {
  constexpr std::size_t kPinLength = 105;
  constexpr std::size_t kStoreAt = 0x60;
  constexpr std::uint8_t kStoreBytes[] = {0xb8, 0x10, 0x29, 0x55, 0xd7, 0x48, 0x89, 0x41, 0x10};
  ASSERT_EQ(sizeof grey::kPin, kPinLength);
  EXPECT_EQ(std::memcmp(grey::kPin + kStoreAt, kStoreBytes, sizeof kStoreBytes), 0);
}

TEST(TeamReadyGrey, ClaimingADirtyFreeEntryResetsEveryFieldTheOriginalResets) {
  constexpr std::uint8_t kDirty = 0xAA;
  constexpr std::uint8_t kFlagLowByteSet = 1;
  GreyWorld w;
  std::memset(w.Child(0), kDirty, grey::kEntryStride);
  grey::Store<std::int64_t>(w.Child(0), kChildNodeOffset, grey::kFreeEntry);
  w.Run();
  auto* child = w.Child(0);
  const auto gen = static_cast<std::int64_t>(kGreyGeneration);
  EXPECT_EQ(grey::Load<std::int64_t>(child, grey::kEntryScratch), 0);
  EXPECT_EQ(grey::Load<std::int64_t>(child, grey::kEntryStampCopy), gen);
  EXPECT_EQ(grey::Load<std::int64_t>(child, grey::kEntryStampOwn), gen);
  EXPECT_EQ(grey::Load<std::int64_t>(child, grey::kEntryField38), 0);
  EXPECT_EQ(grey::Load<std::int64_t>(child, grey::kEntryField40), grey::kUnset);
  EXPECT_EQ(grey::Load<std::int64_t>(child, grey::kEntryChild), grey::kNoChild);
  for (std::uintptr_t off = grey::kEntryZeroFirst; off <= grey::kEntryZeroLast; off += grey::kSlotSize) {
    if (off == grey::kEntryWait) continue;  // set to the wait block below
    EXPECT_EQ(grey::Load<std::int64_t>(child, off), 0) << "offset " << off;
  }
  EXPECT_EQ(grey::Load<std::uint8_t*>(child, grey::kEntryWait), w.wait);
  EXPECT_EQ(grey::Load<std::int32_t>(child, grey::kEntryFlag), static_cast<std::int32_t>(kFlagLowByteSet));
  EXPECT_EQ(grey::Load<std::int32_t>(child, grey::kEntryIndex), 0);
}
