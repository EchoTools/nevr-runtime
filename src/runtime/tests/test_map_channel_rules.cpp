// The PC map channel's own decisions (content/map_channel_rules.h): the owners a mount grants, what the mount observer takes, what a
// server's group fetch does with each outcome, how the server's worker loops, and when the boot refuses a run. Fakes only: no Win32,
// no game, no cache.
#include "runtime/content/map_channel_rules.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <limits>
#include <string>
#include <vector>

#include "core/map_channel.h"

namespace {

using namespace nevr_map_channel::pc;

constexpr std::uint32_t kWaitMs = 20;
constexpr std::uint64_t kLevelA = 0x1A;
constexpr std::uint64_t kLevelB = 0xBEEF;
constexpr std::size_t kTwo = 2;
constexpr std::size_t kMaxChecks = 8;  // a bound so a loop that fetches nothing ends the test instead of hanging it

nevr_maps::MountReport Mounted(std::vector<std::string> ids) {
  nevr_maps::MountReport report;
  report.mounted = std::move(ids);
  return report;
}

nevr_maps::FetchReport Fetch(nevr_maps::FetchOutcome outcome, const std::string& reason = "") {
  nevr_maps::FetchReport report;
  report.group = "g";
  report.outcome = outcome;
  report.reason = reason;
  return report;
}

TEST(GrantedOwners, NamesOnlyTheMountedMapsWithTheOwnerPrefix) {
  nevr_maps::MountReport report = Mounted({"arena_a", "arena_b"});
  report.kept = {"arena_kept"};
  report.deferred = {"arena_deferred"};
  report.skipped = {"arena_skipped"};
  report.refused = {{"arena_refused", "bad"}};
  EXPECT_EQ(GrantedOwners(report), (std::vector<std::string>{"map:arena_a", "map:arena_b"}));
  EXPECT_TRUE(GrantedOwners(nevr_maps::MountReport{}).empty());
}

TEST(MountedOwners, ReadsTheMapOwnersAndTheirHexLevels) {
  const std::string report = R"([
    {"plugin":"map:arena_a","levels":["1a","BEEF"]},
    {"plugin":"some_plugin","levels":["ff"]},
    {"plugin":"map:arena_b"},
    {"plugin":"map:arena_c","levels":["zz",5,"2"]}
  ])";
  const nevr_config_alias::OwnerLevels owners = MountedOwners(report);
  ASSERT_EQ(owners.size(), 3u);
  EXPECT_EQ(owners[0].first, "map:arena_a");
  EXPECT_EQ(owners[0].second, (std::vector<std::uint64_t>{kLevelA, kLevelB}));
  EXPECT_EQ(owners[1].first, "map:arena_b");
  EXPECT_TRUE(owners[1].second.empty());
  EXPECT_EQ(owners[2].first, "map:arena_c");
  EXPECT_EQ(owners[2].second, (std::vector<std::uint64_t>{0, kTwo}));  // a non-hex string reads 0; a non-string level is skipped
}

TEST(MountedOwners, AReportThatIsNotAnArrayOfSetsNamesNoOwner) {
  EXPECT_TRUE(MountedOwners("").empty());
  EXPECT_TRUE(MountedOwners("not json").empty());
  EXPECT_TRUE(MountedOwners(R"({"plugin":"map:a"})").empty());
  EXPECT_TRUE(MountedOwners(R"(["map:a", 3, null, {"plugin":7}, {"nothing":1}])").empty());
}

// The ids whose sets a mount refused, which the observer hands the join hold (NoteMapsRefused): a map owner's refusal names its id,
// in the report's order; a plugin's refusal names none.
TEST(RefusedMapIds, NamesTheMapOwnersAMountRefusedInOrder) {
  nevr_resource_sets::MountReport report;
  report.refusals.push_back({"map:arena_b", "label", {}});
  report.refusals.push_back({"echo_plugin", "label", {}});
  report.refusals.push_back({"map:arena_a", "label", {}});
  EXPECT_EQ(nevr_resource_sets::RefusedMapIds(report), (std::vector<std::string>{"arena_b", "arena_a"}));
  EXPECT_TRUE(nevr_resource_sets::RefusedMapIds(nevr_resource_sets::MountReport()).empty());
}

// The mount observer's one summary line names every decision it made, so a held join can be followed from the log: what mounted,
// what was withdrawn, the aliases armed, the maps whose sets the mount refused (handed to the join hold) and the grants and server
// holds kept for the next mount. An empty list is "-".
TEST(MountSummaryFields, NameEveryDecisionOfTheMount) {
  nevr_map_channel::MountDecision decision;
  decision.mounted = {"map:arena_a", "map:arena_b"};
  decision.withdrawn = {"map:arena_w"};
  decision.armed = kTwo;
  GrantLedger::Taken taken;
  taken.kept_grants = {"map:arena_k"};
  taken.kept_holds = {"g1", "g2"};
  EXPECT_EQ(MountSummaryFields(decision, {"arena_r"}, taken),
            "mounted=2 withdrawn=map:arena_w armed=2 refused=arena_r kept=map:arena_k kept_holds=g1,g2");
  EXPECT_EQ(MountSummaryFields(nevr_map_channel::MountDecision(), {}, GrantLedger::Taken()),
            "mounted=0 withdrawn=- armed=0 refused=- kept=- kept_holds=-");
}

TEST(GrantLedger, TakeHandsOverEveryGrantAndHoldOnceAndEmptiesTheLedger) {
  GrantLedger ledger;
  ledger.Grant(Mounted({"a"}));
  ledger.Grant(Mounted({"b", "c"}));
  ledger.Hold("g1", Mounted({"a"}));
  GrantLedger::Taken first = ledger.Take();
  EXPECT_EQ(first.granted, (std::vector<std::string>{"map:a", "map:b", "map:c"}));
  ASSERT_EQ(first.holds.size(), 1u);
  EXPECT_EQ(first.holds[0].first, "g1");
  EXPECT_EQ(first.holds[0].second.mounted, std::vector<std::string>{"a"});
  const GrantLedger::Taken second = ledger.Take();
  EXPECT_TRUE(second.granted.empty());
  EXPECT_TRUE(second.holds.empty());
  ledger.Grant(Mounted({"d"}));
  EXPECT_EQ(ledger.Take().granted, std::vector<std::string>{"map:d"});
}

// A grant whose set is registered but waits for the next later mount (the worker registered it after the running mount took its
// sets) is not decided by the running mount's observer: it stays for the next Take, and so does the server hold whose mount granted
// it, so neither a withdrawal nor a release comes before the set is served. Ported from C-Luddy's AwaitsLaterMount (65abd5844).
TEST(GrantLedger, AGrantThatAwaitsTheNextLaterMountAndItsHoldStayForTheNextTake) {
  GrantLedger ledger;
  ledger.Grant(Mounted({"arena_a", "arena_b"}));
  ledger.Hold("g_b", Mounted({"arena_b"}));
  ledger.Hold("g_a", Mounted({"arena_a"}));
  const auto awaits_b = [](const std::string& owner) { return owner == "map:arena_b"; };
  const GrantLedger::Taken first = ledger.Take(awaits_b);
  EXPECT_EQ(first.granted, std::vector<std::string>{"map:arena_a"});
  ASSERT_EQ(first.holds.size(), 1u);
  EXPECT_EQ(first.holds[0].first, "g_a");

  EXPECT_EQ(first.kept_grants, std::vector<std::string>{"map:arena_b"}) << "what this mount left for the next is named";
  EXPECT_EQ(first.kept_holds, std::vector<std::string>{"g_b"});

  const GrantLedger::Taken second = ledger.Take([](const std::string&) { return false; });
  EXPECT_TRUE(second.kept_grants.empty());
  EXPECT_TRUE(second.kept_holds.empty());
  EXPECT_EQ(second.granted, std::vector<std::string>{"map:arena_b"});
  ASSERT_EQ(second.holds.size(), 1u);
  EXPECT_EQ(second.holds[0].first, "g_b");
  EXPECT_TRUE(ledger.Take([](const std::string&) { return false; }).granted.empty());
}

// The partial list a server's hold is told of (note_partial), kept by the fakes below.
using FailedMaps = std::vector<std::pair<std::string, std::string>>;

TEST(FinishServerGroup, AFailedFetchTellsTheHoldWithItsReasonAndMountsNothing) {
  GrantLedger ledger;
  std::vector<std::string> failed;
  int mounts = 0;
  int installs = 0;
  int partials = 0;
  const nevr_maps::FetchReport report = Fetch(nevr_maps::FetchOutcome::kFailed, "manifest_unreachable");
  const nevr_maps::FetchReport out = FinishServerGroup(
      "g", report, ledger, [&](const std::string& g, const std::string& why) { failed.push_back(g + ":" + why); },
      [&](const std::string&) {
        ++mounts;
        return nevr_maps::MountReport{};
      },
      [&](const nevr_maps::MountReport&) { ++installs; }, [&](const std::string&, const FailedMaps&) { ++partials; });
  EXPECT_EQ(failed, std::vector<std::string>{"g:manifest_unreachable"});
  EXPECT_EQ(mounts, 0);
  EXPECT_EQ(installs, 0);
  EXPECT_EQ(partials, 0);
  EXPECT_TRUE(ledger.Take().holds.empty());
  EXPECT_EQ(out.outcome, nevr_maps::FetchOutcome::kFailed);
  EXPECT_EQ(out.reason, "manifest_unreachable");
}

// A group whose fetch failed only by maps of its own mounts what it stored (the server hosts the rest of the group), records the
// hold and installs as a clean fetch does, and names the maps that failed; the hold is not told the check failed. Ported from
// C-Luddy's FetchServerGroup (fdfd7346e).
TEST(FinishServerGroup, AGroupWhereOnlyAMapFailedMountsTheRestAndNamesTheFailedMap) {
  GrantLedger ledger;
  std::vector<std::string> order;
  std::vector<std::string> failed;
  nevr_maps::FetchReport report = Fetch(nevr_maps::FetchOutcome::kFailed, "piece_hash");
  report.only_maps_failed = true;
  report.failed_maps = {{"arena_b", "piece_hash"}};
  FailedMaps partial;
  FinishServerGroup(
      "g", report, ledger, [&](const std::string& g, const std::string&) { failed.push_back(g); },
      [&](const std::string& g) {
        order.push_back("mount " + g);
        return Mounted({"arena_a"});
      },
      [&](const nevr_maps::MountReport& m) { order.push_back("install " + m.mounted.front()); },
      [&](const std::string& g, const FailedMaps& maps) {
        order.push_back("partial " + g);
        partial = maps;
      });
  EXPECT_TRUE(failed.empty());
  EXPECT_EQ(order, (std::vector<std::string>{"mount g", "install arena_a", "partial g"}));
  EXPECT_EQ(partial, (FailedMaps{{"arena_b", "piece_hash"}}));
  EXPECT_EQ(ledger.Take().holds.size(), 1u);
}

TEST(FinishServerGroup, AFetchedOrCachedGroupMountsRecordsTheHoldThenInstalls) {
  for (const nevr_maps::FetchOutcome outcome : {nevr_maps::FetchOutcome::kFetched, nevr_maps::FetchOutcome::kCached}) {
    GrantLedger ledger;
    std::vector<std::string> order;
    std::vector<std::string> failed;
    const nevr_maps::FetchReport out = FinishServerGroup(
        "g", Fetch(outcome), ledger, [&](const std::string& g, const std::string&) { failed.push_back(g); },
        [&](const std::string& g) {
          order.push_back("mount " + g);
          return Mounted({"arena_a"});
        },
        [&](const nevr_maps::MountReport& m) {
          // The hold is recorded before the install runs.
          order.push_back("install " + m.mounted.front() + " holds=" + std::to_string(ledger.Take().holds.size()));
        },
        [&](const std::string& g, const FailedMaps&) { order.push_back("partial " + g); });
    EXPECT_TRUE(failed.empty());
    EXPECT_EQ(order, (std::vector<std::string>{"mount g", "install arena_a holds=1"})) << "a clean fetch names no partial";
    EXPECT_EQ(out.outcome, outcome);
  }
}

TEST(FinishServerGroup, TheHoldCarriesTheMountReportForTheObserver) {
  GrantLedger ledger;
  FinishServerGroup(
      "g", Fetch(nevr_maps::FetchOutcome::kFetched), ledger, [](const std::string&, const std::string&) {},
      [](const std::string&) { return Mounted({"arena_a", "arena_b"}); }, [](const nevr_maps::MountReport&) {},
      [](const std::string&, const FailedMaps&) {});
  const GrantLedger::Taken taken = ledger.Take();
  ASSERT_EQ(taken.holds.size(), 1u);
  EXPECT_EQ(taken.holds[0].first, "g");
  EXPECT_EQ(taken.holds[0].second.mounted, (std::vector<std::string>{"arena_a", "arena_b"}));
}

TEST(RunServerPass, RunsEachRequestedGroupInOrderAndStopsWhenKeepGoingTurnsFalse) {
  nevr_maps::GroupFetchQueue queue;
  std::vector<std::string> done;
  std::string reason;
  ASSERT_TRUE(queue.Request("aaaa", [&](const nevr_maps::FetchReport& r) { done.push_back("done " + r.group); }, &reason));
  ASSERT_TRUE(queue.Request("bbbb", [&](const nevr_maps::FetchReport& r) { done.push_back("done " + r.group); }, &reason));
  std::vector<std::string> fetched;
  std::size_t checks = 0;
  RunServerPass(
      queue,
      [&] {
        ++checks;
        return checks < kMaxChecks && (queue.Waiting() != 0 || checks == 1);  // the loop checks again after each group
      },
      kWaitMs,
      [&](const std::string& group) {
        fetched.push_back(group);
        nevr_maps::FetchReport report;
        report.group = group;
        return report;
      });
  EXPECT_EQ(fetched, (std::vector<std::string>{"aaaa", "bbbb"}));
  EXPECT_EQ(done, (std::vector<std::string>{"done aaaa", "done bbbb"}));
}

TEST(RunServerPass, AnIdleQueueFetchesNothingAndStillChecksForAStop) {
  nevr_maps::GroupFetchQueue queue;
  int fetches = 0;
  int checks = 0;
  RunServerPass(
      queue, [&] { return ++checks <= static_cast<int>(kTwo); }, kWaitMs,
      [&](const std::string&) {
        ++fetches;
        return nevr_maps::FetchReport{};
      });
  EXPECT_EQ(fetches, 0);
  EXPECT_EQ(checks, static_cast<int>(kTwo) + 1);
}

TEST(PreflightRefusal, OnlyARunTheCoreDecidedToStartCanBeRefused) {
  bool asked = false;
  const auto supported = [&] {
    asked = true;
    return false;
  };
  for (const nevr_map_channel::Start start : {nevr_map_channel::Start::kOff, nevr_map_channel::Start::kRefused}) {
    EXPECT_EQ(PreflightRefusal(start, supported, /*root_empty=*/true), BootRefusal::kNone);
  }
  EXPECT_FALSE(asked);  // the game build is not even looked at
}

TEST(PreflightRefusal, AnUnsupportedGameBuildIsRefusedBeforeAMissingRoot) {
  EXPECT_EQ(PreflightRefusal(nevr_map_channel::Start::kRun, [] { return false; }, /*root_empty=*/true),
            BootRefusal::kUnsupportedGameBuild);
  EXPECT_EQ(PreflightRefusal(nevr_map_channel::Start::kRun, [] { return false; }, /*root_empty=*/false),
            BootRefusal::kUnsupportedGameBuild);
}

TEST(PreflightRefusal, ASupportedBuildWithNoRootIsRefusedAndOtherwiseTheRunGoesOn) {
  EXPECT_EQ(PreflightRefusal(nevr_map_channel::Start::kRun, [] { return true; }, /*root_empty=*/true), BootRefusal::kNoRoot);
  EXPECT_EQ(PreflightRefusal(nevr_map_channel::Start::kRun, [] { return true; }, /*root_empty=*/false), BootRefusal::kNone);
}

// The maps.boot_budget_ms read (core/map_channel.cpp, #2801): a whole number of milliseconds from 0 to UINT32's maximum is the
// budget; anything else is the default, 0 (no limit). Only the budget and the base URL that enables the read are set.
nevr_map_channel::Settings BootBudgetSettings(const std::string& text) {
  const nevr_map_channel::ScalarLookup scalars = [&text](const char* key) -> std::string {
    if (std::string(key) == "maps_base_url") return "https://maps.test";
    if (std::string(key) == "maps_boot_budget_ms") return text;
    return "";
  };
  const nevr_map_channel::ListLookup lists = [](const char*) { return std::vector<std::string>(); };
  return nevr_map_channel::ReadSettings(scalars, lists, {});
}

// #2801: a value past UINT32's range, or a negative one, was read through strtoul, which on the PC target is a 32-bit unsigned
// long: "5000000000" and "-1" came back as ULONG_MAX, a budget, where the default is no limit.
TEST(BootBudgetMs, ANegativeOrPastRangeValueIsNoLimitAndNeverACut) {
  constexpr std::uint32_t kNoLimit = 0;
  EXPECT_EQ(BootBudgetSettings("-1").boot_budget_ms, kNoLimit);
  EXPECT_EQ(BootBudgetSettings("4294967296").boot_budget_ms, kNoLimit);
  EXPECT_EQ(BootBudgetSettings("5000000000").boot_budget_ms, kNoLimit);
}

// Control, green on the parent by design: the budget in range is kept, and text that is no number is no limit.
TEST(BootBudgetMs, AWholeNumberInUInt32IsTheBudgetAndTextIsNoLimit) {
  constexpr std::uint32_t kNoLimit = 0;
  constexpr std::uint32_t kBudget = 2500;
  constexpr std::uint32_t kUInt32Max = std::numeric_limits<std::uint32_t>::max();
  EXPECT_EQ(BootBudgetSettings("2500").boot_budget_ms, kBudget);
  EXPECT_EQ(BootBudgetSettings(std::to_string(kUInt32Max)).boot_budget_ms, kUInt32Max);
  EXPECT_EQ(BootBudgetSettings("abc").boot_budget_ms, kNoLimit);
  EXPECT_EQ(BootBudgetSettings("").boot_budget_ms, kNoLimit);
}

}  // namespace
