// cooldown_node_enter_test.cpp: the body of R15NetAbilityCooldownNode::Enter (src/combat/item_use/cooldown_node_enter.h) on fake
// memory. The node, its data and the chain the net-game context reads are host arrays; each game call is a recorded fake. Each case
// names the listing behaviour it proves (the instruction addresses are in cooldown_node_enter.h).

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "combat/item_use/cooldown_node_enter.h"

namespace {

namespace cn = nevr_combat_item_use::cooldown_node;

template <typename T>
void Put(std::uint8_t* base, std::size_t off, T value) {
  std::memcpy(base + off, &value, sizeof value);
}

template <typename T>
T Get(const std::uint8_t* base, std::size_t off) {
  T value{};
  std::memcpy(&value, base + off, sizeof value);
  return value;
}

void PutPtr(std::uint8_t* base, std::size_t off, const void* target) {
  Put<std::uintptr_t>(base, off, reinterpret_cast<std::uintptr_t>(target));
}

// The fake game world: a node whose vtable is a host array, its data, and the chain that GetNetGameFromContext's argument is read through:
// data+8 -> P, P+0 -> Q, Q+0x30 -> R, R+0 -> V, V+0x80 -> S, S+8 = the context value.
struct World {
  alignas(8) std::array<std::uint8_t, 0x100> node{};
  alignas(8) std::array<std::uint8_t, 0x40> data{};
  alignas(8) std::array<std::uint8_t, 0x100> vtable{};
  alignas(8) std::array<std::uint8_t, 0x10> p{};
  alignas(8) std::array<std::uint8_t, 0x40> q{};
  alignas(8) std::array<std::uint8_t, 0x10> r{};
  alignas(8) std::array<std::uint8_t, 0x100> v{};
  alignas(8) std::array<std::uint8_t, 0x20> s{};
  std::uint64_t context = 0xC0FFEE;

  World() {
    PutPtr(node.data(), 0, vtable.data());
    PutPtr(node.data(), 0xb0, data.data());
    PutPtr(data.data(), 8, p.data());
    PutPtr(p.data(), 0, q.data());
    PutPtr(q.data(), 0x30, r.data());
    PutPtr(r.data(), 0, v.data());
    PutPtr(v.data(), 0x80, s.data());
    Put<std::uint64_t>(s.data(), 8, context);
  }
  std::uint8_t* Node() { return node.data(); }
  void SetState(std::uint64_t value) { Put<std::uint64_t>(node.data(), 0x18, value); }
  std::uint64_t State() const { return Get<std::uint64_t>(node.data(), 0x18); }
  void SetLimit(std::int64_t value) { Put<std::int64_t>(node.data(), 0x38, value); }
  void SetFlag(std::uint8_t value) { node[0xd9] = value; }
  void SetVtableWord(std::int64_t value) { Put<std::int64_t>(vtable.data(), 0x58, value); }
  void SetHandle(std::uint32_t value) { Put<std::uint32_t>(data.data(), 0, value); }
  void SetCooldown(std::uint8_t value) { data[4] = value; }
  void SetMode(std::uint8_t value) { data[5] = value; }
  void SetActivated(std::uint8_t value) { data[6] = value; }
  void SetDataFlag(std::uint8_t value) { data[7] = value; }
};

// The recorded game: each call appends its name, in order, and keeps what it was given.
class FakeOps final : public cn::EnterOps {
 public:
  static constexpr const char* kText = "Cooldown node activate";

  std::vector<std::string> calls;
  std::uint8_t* net = nullptr;  // what GetNetGameFromContext returns
  std::uint64_t seenContext = 0;
  std::uint8_t* seenPeerNet = nullptr;
  std::uint64_t peer = 0xFEED;
  std::uint64_t global = 0x6170;
  std::uint8_t* initAt = nullptr;
  std::uint8_t* bindAt = nullptr;
  std::uint8_t* bindOwner = nullptr;
  std::int32_t logLevel = -1;
  std::int32_t logCategory = -1;
  const char* logText = nullptr;
  std::uint8_t* activateNet = nullptr;
  std::uint32_t activatePayload[2] = {0, 0};
  std::uint64_t activatePeer = 0;
  std::uint64_t activateGlobal = 0;
  std::uint8_t* cooldownNet = nullptr;
  std::uint32_t cooldownPayload[2] = {0, 0};
  std::uint64_t cooldownPeer = 0;
  std::uint64_t cooldownGlobal = 0;

  void ScriptResourceInit(std::uint8_t* at) override {
    calls.push_back("init");
    initAt = at;
  }
  void NodeRefBind(std::uint8_t* at, std::uint8_t* owner) override {
    calls.push_back("bind");
    bindAt = at;
    bindOwner = owner;
  }
  std::uint8_t* GetNetGameFromContext(std::uint64_t context) override {
    calls.push_back("net");
    seenContext = context;
    return net;
  }
  std::uint64_t* GetAuthorityPeer(std::uint8_t* n, std::uint64_t* out) override {
    calls.push_back("peer");
    seenPeerNet = n;
    *out = peer;
    return out;
  }
  void WriteLog(std::int32_t level, std::int32_t category, const char* text) override {
    calls.push_back("log");
    logLevel = level;
    logCategory = category;
    logText = text;
  }
  const char* ActivateText() override { return kText; }
  std::uint64_t SendGlobal() override {
    calls.push_back("global");
    return global;
  }
  void SendActivate(std::uint8_t* n, const std::uint32_t* payload, std::uint64_t p, std::uint64_t g) override {
    calls.push_back("activate");
    activateNet = n;
    activatePayload[0] = payload[0];
    activatePayload[1] = payload[1];
    activatePeer = p;
    activateGlobal = g;
  }
  void SendCooldown(std::uint8_t* n, const std::uint32_t* payload, std::uint64_t p, std::uint64_t g) override {
    calls.push_back("cooldown");
    cooldownNet = n;
    cooldownPayload[0] = payload[0];
    cooldownPayload[1] = payload[1];
    cooldownPeer = p;
    cooldownGlobal = g;
  }
};

const std::vector<std::string> kNoCalls{};

// Init (state 0): the data is cleared (flag, handle, cooldown), the reference is initialised, the state is 1, and the status is -1.
TEST(CooldownNodeEnter, InitWritesTheDataBindsTheReferenceAndKeepsTheNodeInFrame) {
  World w;
  FakeOps ops;
  w.SetState(cn::kStateInit);
  w.SetHandle(0x12345678);
  w.SetCooldown(9);
  w.SetDataFlag(1);
  EXPECT_EQ(cn::Enter(w.Node(), ops), cn::kKeepInFrame);
  EXPECT_EQ(w.State(), cn::kStateSend);
  EXPECT_EQ(Get<std::uint32_t>(w.data.data(), 0), cn::kNoHandle);
  EXPECT_EQ(w.data[4], 0);
  EXPECT_EQ(w.data[7], 0);
  EXPECT_EQ(ops.initAt, w.data.data() + 8);
  EXPECT_EQ(ops.bindAt, w.data.data() + 8);
  EXPECT_EQ(ops.bindOwner, w.Node());
  EXPECT_EQ(ops.calls, (std::vector<std::string>{"init", "bind"}));
}

// Mode 0 (send, the activate path): the log line first, then the peer, then the activate send with {handle, activated}; the state
// becomes 2 and the call falls through to the wait state, which returns 0 with no flag and no limit.
TEST(CooldownNodeEnter, ModeZeroLogsThenSendsActivateWithTheHandleAndActivatedThenWaits) {
  World w;
  FakeOps ops;
  std::uint8_t netObject = 0;
  ops.net = &netObject;
  w.SetState(cn::kStateSend);
  w.SetMode(0);
  w.SetHandle(0xABCD1234u);
  w.SetActivated(1);
  w.SetCooldown(4);
  EXPECT_EQ(cn::Enter(w.Node(), ops), 0);
  EXPECT_EQ(w.State(), cn::kStateWait);
  EXPECT_EQ(ops.calls, (std::vector<std::string>{"net", "log", "global", "peer", "activate"}));
  EXPECT_EQ(ops.logLevel, cn::kActivateLogLevel);
  EXPECT_EQ(ops.logCategory, cn::kActivateLogCategory);
  EXPECT_EQ(ops.logText, FakeOps::kText);
  EXPECT_EQ(ops.activatePayload[0], 0xABCD1234u);
  EXPECT_EQ(ops.activatePayload[1], 1u);
  EXPECT_EQ(ops.activateNet, &netObject);
  EXPECT_EQ(ops.seenPeerNet, &netObject);
  EXPECT_EQ(ops.activatePeer, ops.peer);
  EXPECT_EQ(ops.activateGlobal, ops.global);
  EXPECT_EQ(ops.seenContext, w.context);
}

// Mode non-zero (send, the cooldown path): no log line; the cooldown send carries {handle, cooldown}.
TEST(CooldownNodeEnter, ModeNonZeroSendsCooldownWithTheHandleAndCooldownWithoutTheLog) {
  World w;
  FakeOps ops;
  std::uint8_t netObject = 0;
  ops.net = &netObject;
  w.SetState(cn::kStateSend);
  w.SetMode(1);
  w.SetHandle(0x00010002u);
  w.SetCooldown(7);
  w.SetActivated(1);
  EXPECT_EQ(cn::Enter(w.Node(), ops), 0);
  EXPECT_EQ(w.State(), cn::kStateWait);
  EXPECT_EQ(ops.calls, (std::vector<std::string>{"net", "global", "peer", "cooldown"}));
  EXPECT_EQ(ops.cooldownPayload[0], 0x00010002u);
  EXPECT_EQ(ops.cooldownPayload[1], 7u);
  EXPECT_EQ(ops.cooldownNet, &netObject);
  EXPECT_EQ(ops.cooldownPeer, ops.peer);
  EXPECT_EQ(ops.cooldownGlobal, ops.global);
}

// No net game: nothing is sent, nothing is logged, no peer is looked up; the state still becomes 2.
TEST(CooldownNodeEnter, NoNetGameSendsNothingAndStillMovesToWait) {
  World w;
  FakeOps ops;
  ops.net = nullptr;
  w.SetState(cn::kStateSend);
  w.SetMode(0);
  EXPECT_EQ(cn::Enter(w.Node(), ops), 0);
  EXPECT_EQ(w.State(), cn::kStateWait);
  EXPECT_EQ(ops.calls, (std::vector<std::string>{"net"}));
}

// The send happens once: a later call in the wait state (with a limit still in flight) stays in the frame loop and sends nothing.
TEST(CooldownNodeEnter, InitThenSendThenWaitStaysInFlightAndSendsOnce) {
  World w;
  FakeOps ops;
  std::uint8_t netObject = 0;
  ops.net = &netObject;
  EXPECT_EQ(cn::Enter(w.Node(), ops), cn::kKeepInFrame);  // init
  w.SetMode(0);
  w.SetLimit(3);
  w.SetVtableWord(1);
  // The send falls through to the wait: flag 0, limit 3, word 1 below it, so the status is -1 and the node is in flight.
  EXPECT_EQ(cn::Enter(w.Node(), ops), cn::kKeepInFrame);
  EXPECT_EQ(w.State(), cn::kStateWait);
  // The send happened once, on the first send call: init, bind, then the send's calls in order.
  EXPECT_EQ(ops.calls, (std::vector<std::string>{"init", "bind", "net", "log", "global", "peer", "activate"}));
  ops.calls.clear();
  EXPECT_EQ(cn::Enter(w.Node(), ops), cn::kKeepInFrame);  // a later wait, the word still below the limit
  EXPECT_EQ(ops.calls, kNoCalls);
}

// The wait state (2): the status is -1 while the vtable word is below the limit, and nothing is sent.
TEST(CooldownNodeEnter, WaitBelowTheLimitKeepsTheNodeInFrame) {
  World w;
  FakeOps ops;
  w.SetState(cn::kStateWait);
  w.SetLimit(5);
  w.SetVtableWord(3);
  EXPECT_EQ(cn::Enter(w.Node(), ops), cn::kKeepInFrame);
  EXPECT_EQ(ops.calls, kNoCalls);
}

// The wait state compares the word as signed (the game's JL): a negative word is below a positive limit, so the status is -1.
TEST(CooldownNodeEnter, WaitNegativeWordBelowAPositiveLimitKeepsTheNodeInFrame) {
  World w;
  FakeOps ops;
  w.SetState(cn::kStateWait);
  w.SetLimit(5);
  w.SetVtableWord(-1);
  EXPECT_EQ(cn::Enter(w.Node(), ops), cn::kKeepInFrame);
}

// The wait state: at the limit the word is not below it, so the status is 0.
TEST(CooldownNodeEnter, WaitAtTheLimitReturnsZero) {
  World w;
  FakeOps ops;
  w.SetState(cn::kStateWait);
  w.SetLimit(5);
  w.SetVtableWord(5);
  EXPECT_EQ(cn::Enter(w.Node(), ops), 0);
}

// The wait state: a nonzero flag returns 0 whatever the word says (the word would have said -1).
TEST(CooldownNodeEnter, WaitFlagSetReturnsZeroBeforeTheLimitIsRead) {
  World w;
  FakeOps ops;
  w.SetState(cn::kStateWait);
  w.SetFlag(1);
  w.SetLimit(5);
  w.SetVtableWord(0);
  EXPECT_EQ(cn::Enter(w.Node(), ops), 0);
}

// The wait state: a limit of zero or less returns 0 before the word is read (the word would have said -1 for 0 and -10).
TEST(CooldownNodeEnter, WaitNonPositiveLimitReturnsZeroBeforeTheWordIsRead) {
  World w;
  FakeOps ops;
  w.SetState(cn::kStateWait);
  w.SetLimit(0);
  w.SetVtableWord(-1);
  EXPECT_EQ(cn::Enter(w.Node(), ops), 0);
  w.SetLimit(-1);
  w.SetVtableWord(-10);
  EXPECT_EQ(cn::Enter(w.Node(), ops), 0);
}

// Any state other than 0, 1 and 2 is inert: the status is 0, the state is kept, nothing is called.
TEST(CooldownNodeEnter, OtherStatesReturnZeroAndChangeNothing) {
  World w;
  FakeOps ops;
  w.SetState(3);
  EXPECT_EQ(cn::Enter(w.Node(), ops), 0);
  EXPECT_EQ(w.State(), 3u);
  EXPECT_EQ(ops.calls, kNoCalls);
}

// The handle is written whole: both halves reach the payload (the activate path's {handle, activated}).
TEST(CooldownNodeEnter, PayloadCarriesBothHalvesOfTheHandle) {
  World w;
  FakeOps ops;
  std::uint8_t netObject = 0;
  ops.net = &netObject;
  w.SetState(cn::kStateSend);
  w.SetMode(0);
  w.SetHandle(0x0007BEEFu);
  w.SetActivated(0xA5);
  EXPECT_EQ(cn::Enter(w.Node(), ops), 0);
  EXPECT_EQ(ops.activatePayload[0], 0x0007BEEFu);
  EXPECT_EQ(ops.activatePayload[1], 0xA5u);
}

}  // namespace
