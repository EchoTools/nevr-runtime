// Tests for the barrier copies' priming ShowModel node (src/combat/barrier/barrier_copies_rules.h): the stock node of the barrier
// script b87ba2039b049d5e.dll (FUN_1800065F0 and FUN_180007480), run on a fake execution thread with recording call slots. The
// expected values are written here as the stock listing gives them (barrier_copies_targets.h names the instruction of each), not
// read from the header under test, so a changed order, value or branch fails a named case.

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

#include "combat/barrier/barrier_copies_rules.h"
#include "combat/barrier/barrier_copies_targets.h"

namespace rules = nevr_combat::barrier_copies_rules;
namespace targets = nevr_combat::barrier_copies_targets;

namespace {

// The listing's values: the model symbols the two nodes store (0x18000665A and 0x1800074EA), and the show byte this tree sends.
constexpr std::uint64_t kModelA = 0x4aa624c591ce1ddaULL;
constexpr std::uint64_t kModelB = 0x24fc2eb812572ff7ULL;
constexpr std::uint8_t kShowSent = 0;
constexpr std::uint8_t kStockShow = 1;

// Distinct values for the fake config block (config+0x30, +0x38, +0x40), the param ids and Pull's results.
constexpr std::uint64_t kBlock0 = 0x1111111111111111ULL;
constexpr std::uint64_t kBlock1 = 0x2222222222222222ULL;
constexpr std::uint64_t kBlock2 = 0x3333333333333333ULL;
constexpr std::uint32_t kIdBlock = 0x51;
constexpr std::uint32_t kIdModel = 0x52;
constexpr std::uint32_t kIdShow = 0x53;
constexpr std::int64_t kPullDone = 7;
constexpr std::int64_t kPullAgain = -1;
constexpr std::int64_t kPullFinal = 42;
constexpr std::int64_t kPullUnplanned = -99;
constexpr std::int64_t kPending = 1;
constexpr std::int64_t kNotPending = 0;
constexpr std::size_t kBlockWords = 3;
constexpr std::size_t kSetCalls = 3;
// The listing's rip-relative operands, as RVAs: the four call slots and the three param ids (barrier_copies_targets.h).
constexpr std::uint32_t kPullSlot = 0xE0B8;   // call [rip+..] at 0x180006674 and 0x1800066D4
constexpr std::uint32_t kBlockSlot = 0xE0A0;  // call [rip+..] at 0x180006699
constexpr std::uint32_t kModelSlot = 0xE4C8;  // call [rip+..] at 0x1800066B1
constexpr std::uint32_t kShowSlot = 0xE3E0;   // call [rip+..] at 0x1800066C9
constexpr std::uint32_t kBlockId = 0xE2FC;    // mov edx,[rip+..] at 0x180006687
constexpr std::uint32_t kModelId = 0xE38C;    // at 0x18000669F
constexpr std::uint32_t kShowId = 0xE6AC;     // at 0x1800066B7
constexpr std::size_t kImageSize = 0x10000;
// The listing's offsets (barrier_copies_targets.h names each instruction).
constexpr std::size_t kPendingAt = 0x18;  // cmp qword [rbx+18h],0
constexpr std::size_t kSinkAt = 0xB0;     // mov rcx,[rbx+0B0h]
constexpr std::size_t kConfigAt = 0x68;   // mov rcx,[rax+68h]
constexpr std::size_t kBlockAt = 0x30;    // mov rax,[rcx+30h]
constexpr std::size_t kThird = 2;
constexpr std::size_t kFourth = 3;
constexpr std::size_t kFifth = 4;

// What the fake slots saw, in order.
enum class Call { kPull, kSetBlock, kSetModel, kSetShow };
struct Seen {
  Call call;
  void* first;
  std::uint32_t id;
  std::uint64_t value[kBlockWords];
};
std::vector<Seen> g_seen;
std::vector<std::int64_t> g_pull_results;

std::int64_t FakePull(rules::NodeThread* thread, std::int32_t edx) {
  g_seen.push_back({Call::kPull, thread, static_cast<std::uint32_t>(edx), {}});
  if (g_pull_results.empty()) return kPullUnplanned;  // a Pull the case did not plan: its count check names it
  const std::int64_t r = g_pull_results.front();
  g_pull_results.erase(g_pull_results.begin());
  return r;
}
void FakeSetBlock(void* sink, std::uint32_t id, const void* value) {
  Seen s{Call::kSetBlock, sink, id, {}};
  std::memcpy(s.value, value, sizeof s.value);
  g_seen.push_back(s);
}
void FakeSetModel(void* sink, std::uint32_t id, const void* value) {
  Seen s{Call::kSetModel, sink, id, {}};
  std::memcpy(&s.value[0], value, sizeof(std::uint64_t));
  g_seen.push_back(s);
}
void FakeSetShow(void* sink, std::uint32_t id, const void* value) {
  Seen s{Call::kSetShow, sink, id, {}};
  s.value[0] = *static_cast<const std::uint8_t*>(value);
  g_seen.push_back(s);
}

// A fake thread: thread+0x00 -> graph, graph+0x68 -> config, config+0x30.. the block, thread+0x18 pending, thread+0xB0 the sink.
struct Fake {
  alignas(std::uint64_t) std::uint8_t config[targets::kConfigBlockOffset + sizeof(std::uint64_t) * kBlockWords] = {};
  alignas(std::uint64_t) std::uint8_t graph[targets::kGraphConfigOffset + sizeof(void*)] = {};
  rules::NodeThread thread{};
  int sink = 0;

  explicit Fake(std::int64_t pending) {
    const std::uint64_t block[kBlockWords] = {kBlock0, kBlock1, kBlock2};
    std::memcpy(config + targets::kConfigBlockOffset, block, sizeof block);
    const std::uint8_t* c = config;
    std::memcpy(graph + targets::kGraphConfigOffset, &c, sizeof c);
    thread.graph = graph;
    thread.pending = pending;
    thread.sink = &sink;
  }
};

rules::NodeSlots Slots() {
  rules::NodeSlots s{};
  s.pull = &FakePull;
  s.setBlock = &FakeSetBlock;
  s.setModel = &FakeSetModel;
  s.setShow = &FakeSetShow;
  s.idBlock = kIdBlock;
  s.idModel = kIdModel;
  s.idShow = kIdShow;
  return s;
}

void Reset(std::vector<std::int64_t> pulls) {
  g_seen.clear();
  g_pull_results = std::move(pulls);
}

}  // namespace

// The decision this tree makes: the node sends show = 0 where the stock node stores 1 at 0x180006668 and 0x1800074F8.
TEST(BarrierCopiesNode, TheShowByteSentIsZeroWhereTheStockNodeSendsOne) {
  EXPECT_EQ(rules::kPrimingShow, kShowSent);
  EXPECT_NE(rules::kPrimingShow, kStockShow);
}

// With a pending count (> 0, the `jg` at 0x18000666D) the node sends its three params, in the stock order, to the thread's sink,
// then calls Pull(thread, 0) once and returns its result.
TEST(BarrierCopiesNode, APendingNodeSendsTheBlockTheModelAndShowZeroThenReturnsPull) {
  Reset({kPullFinal});
  Fake f(kPending);
  const std::int64_t r = rules::PrimingShowNodeEvaluate(&f.thread, Slots(), kModelA);
  EXPECT_EQ(r, kPullFinal);
  ASSERT_EQ(g_seen.size(), kSetCalls + 1);
  EXPECT_EQ(g_seen[0].call, Call::kSetBlock);
  EXPECT_EQ(g_seen[0].first, &f.sink);
  EXPECT_EQ(g_seen[0].id, kIdBlock);
  EXPECT_EQ(g_seen[0].value[0], kBlock0);
  EXPECT_EQ(g_seen[0].value[1], kBlock1);
  EXPECT_EQ(g_seen[0].value[kThird], kBlock2);
  EXPECT_EQ(g_seen[1].call, Call::kSetModel);
  EXPECT_EQ(g_seen[1].first, &f.sink);
  EXPECT_EQ(g_seen[1].id, kIdModel);
  EXPECT_EQ(g_seen[1].value[0], kModelA);
  EXPECT_EQ(g_seen[kThird].call, Call::kSetShow);
  EXPECT_EQ(g_seen[kThird].first, &f.sink);
  EXPECT_EQ(g_seen[kThird].id, kIdShow);
  EXPECT_EQ(g_seen[kThird].value[0], kShowSent);
  EXPECT_EQ(g_seen[kFourth].call, Call::kPull);
  EXPECT_EQ(g_seen[kFourth].first, &f.thread);
  EXPECT_EQ(g_seen[kFourth].id, 0U);
}

// The second node is the same body with its own model symbol (0x1800074EA).
TEST(BarrierCopiesNode, TheSecondNodeSendsItsOwnModel) {
  Reset({kPullFinal});
  Fake f(kPending);
  rules::PrimingShowNodeEvaluate(&f.thread, Slots(), kModelB);
  ASSERT_EQ(g_seen.size(), kSetCalls + 1);
  EXPECT_EQ(g_seen[1].value[0], kModelB);
  EXPECT_EQ(g_seen[kThird].value[0], kShowSent);
}

// No pending count and Pull >= 0 (the `js` at 0x18000667D not taken): the node returns 0 and sends nothing.
TEST(BarrierCopiesNode, NoPendingCountAndANonNegativePullReturnsZeroAndSendsNothing) {
  Reset({kPullDone});
  Fake f(kNotPending);
  const std::int64_t r = rules::PrimingShowNodeEvaluate(&f.thread, Slots(), kModelA);
  EXPECT_EQ(r, 0);
  ASSERT_EQ(g_seen.size(), 1U);
  EXPECT_EQ(g_seen[0].call, Call::kPull);
}

// No pending count and Pull < 0: the node sends its params and returns the second Pull's result.
TEST(BarrierCopiesNode, NoPendingCountAndANegativePullSendsThenPullsAgain) {
  Reset({kPullAgain, kPullFinal});
  Fake f(kNotPending);
  const std::int64_t r = rules::PrimingShowNodeEvaluate(&f.thread, Slots(), kModelA);
  EXPECT_EQ(r, kPullFinal);
  ASSERT_EQ(g_seen.size(), kSetCalls + 1 + 1);
  EXPECT_EQ(g_seen[0].call, Call::kPull);
  EXPECT_EQ(g_seen[1].call, Call::kSetBlock);
  EXPECT_EQ(g_seen[kFourth].call, Call::kSetShow);
  EXPECT_EQ(g_seen[kFourth].value[0], kShowSent);
  EXPECT_EQ(g_seen[kFifth].call, Call::kPull);
}

// The slots and param ids are read out of a loaded image at the RVAs the stock listing's rip-relative operands name.
TEST(BarrierCopiesNode, TheSlotsAreReadFromTheImageAtTheListingsRvas) {
  std::vector<std::uint8_t> image(kImageSize, 0);
  const auto put = [&](std::uint32_t rva, const void* v, std::size_t n) { std::memcpy(image.data() + rva, v, n); };
  const rules::PullFn pull = &FakePull;
  const rules::SetParamFn block = &FakeSetBlock;
  const rules::SetParamFn model = &FakeSetModel;
  const rules::SetParamFn show = &FakeSetShow;
  put(kPullSlot, &pull, sizeof pull);
  put(kBlockSlot, &block, sizeof block);
  put(kModelSlot, &model, sizeof model);
  put(kShowSlot, &show, sizeof show);
  put(kBlockId, &kIdBlock, sizeof kIdBlock);
  put(kModelId, &kIdModel, sizeof kIdModel);
  put(kShowId, &kIdShow, sizeof kIdShow);
  const rules::NodeSlots s = rules::SlotsFromImage(image.data());
  EXPECT_EQ(s.pull, pull);
  EXPECT_EQ(s.setBlock, block);
  EXPECT_EQ(s.setModel, model);
  EXPECT_EQ(s.setShow, show);
  EXPECT_EQ(s.idBlock, kIdBlock);
  EXPECT_EQ(s.idModel, kIdModel);
  EXPECT_EQ(s.idShow, kIdShow);
}

// The thread and config offsets the body reads are the listing's.
TEST(BarrierCopiesNode, TheOffsetsAreTheListings) {
  EXPECT_EQ(offsetof(rules::NodeThread, pending), kPendingAt);
  EXPECT_EQ(offsetof(rules::NodeThread, sink), kSinkAt);
  EXPECT_EQ(targets::kGraphConfigOffset, kConfigAt);
  EXPECT_EQ(targets::kConfigBlockOffset, kBlockAt);
}
