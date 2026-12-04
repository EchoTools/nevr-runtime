// Tests for combat/drone/deferred_disable_component.cpp, the PC body of Component_Disable (echovr.exe VA 0x1409cb780,
// 93 bytes, RVA 0x9CB780; the image base is 0x140000000).
//
// Reconstruction: ReVault project echovr, binary echovr.exe (sha256 b6d08277e5846900c81004b64b298df6acba834b69700a640b758bda94a52043),
// node 100895208 (reconstructed, grade H, parent raw node 100080445), read from the listing of 0x1409cb780 (20 instructions).
// The body matches that listing; RecordLayoutIsTheNodesMemberFnRecord pins the 24-byte record the body builds to the node's
// MemberFnRecord. Names are inferred from the code; no PDB exists for this module.
//
// Every game call is a fake that records each argument in its own vector, so no case can read one argument through another.
// The test includes the body path-qualified from src/.

#include "combat/drone/deferred_disable_component.cpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

// Named literals of this file (AGENTS.md "No magic numbers"): each has the type of the literal it names.
constexpr auto kLit_8 = 8;
constexpr auto kLit_0xffffffffu = 0xffffffffu;
constexpr auto kLit_0xffffu = 0xffffu;

namespace {

constexpr std::size_t kGameSpaceOffset = 0x80;      // *(this+0x80), the game space (body: MOV RCX,[RCX+0x80])
constexpr std::size_t kQueueOffset = 0x170;         // the queue the body adds to: *(game space)+0x170
constexpr std::size_t kSystemBytes = 0x100;         // covers the game space pointer at +0x80
constexpr std::size_t kGameSpaceBytes = 0x200;      // covers the queue pointer at +0x170 with room past it
constexpr std::size_t kSystemCount = 2;             // two distinct systems: a receiver mutant reads the wrong one
constexpr std::uint32_t kArgA = 0x12345678u;        // distinct constants: a swapped argument fails by name
constexpr std::uint16_t kArgB = 0xbeefu;
constexpr std::uint32_t kOtherArgA = 0x9a3c5e71u;
constexpr std::uint16_t kOtherArgB = 0x2b7du;
constexpr std::size_t kBitsOfA = 32;
constexpr std::size_t kBitsOfB = 16;
constexpr std::int32_t kZeroDisplacement = 0;

// Fakes: one vector per recorded argument, and one vector for the calls the body must not make.
std::vector<void*> g_add_queue;
std::vector<void*> g_add_target;
std::vector<RadMemberFnPtr> g_add_method;
std::vector<std::uint32_t> g_add_a;
std::vector<std::uint16_t> g_add_b;
int g_vcall_calls = 0;

}  // namespace

extern "C" void CDeferredMethodQueue_Add(void* queue, void* target, const RadMemberFnPtr* method, uint32_t a, uint16_t b) {
  g_add_queue.push_back(queue);
  g_add_target.push_back(target);
  g_add_method.push_back(*method);
  g_add_a.push_back(a);
  g_add_b.push_back(b);
}

// Only its address is taken (the PMF's fn). The body never calls it; a call would be counted here.
extern "C" void VCall_0x208(void* /*self*/, uint32_t /*a*/, uint16_t /*b*/) { ++g_vcall_calls; }

namespace {

class DisableFixture : public ::testing::Test {
 protected:
  void SetUp() override {
    g_add_queue.clear();
    g_add_target.clear();
    g_add_method.clear();
    g_add_a.clear();
    g_add_b.clear();
    g_vcall_calls = 0;
    std::memset(system_, 0, sizeof system_);
    std::memset(game_space_, 0, sizeof game_space_);
    std::memset(system_b_, 0, sizeof system_b_);
    std::memset(game_space_b_, 0, sizeof game_space_b_);
    StorePointer(system_, kGameSpaceOffset, game_space_);
    StorePointer(system_b_, kGameSpaceOffset, game_space_b_);
  }

  static void StorePointer(std::byte* base, std::size_t offset, const void* value) {
    std::memcpy(base + offset, &value, sizeof value);
  }

  void Run(std::byte* system, std::uint32_t a, std::uint16_t b) {
    Component_Disable(reinterpret_cast<char*>(system), a, b);
  }

  alignas(kLit_8) std::byte system_[kSystemBytes];
  alignas(kLit_8) std::byte game_space_[kGameSpaceBytes];
  alignas(kLit_8) std::byte system_b_[kSystemBytes];
  alignas(kLit_8) std::byte game_space_b_[kGameSpaceBytes];
};

// Decision 1 (NOTES, host test 1): forwarding. The game space's queue is the queue at +0x170, the target is the system,
// and the two arguments pass through unchanged.
TEST_F(DisableFixture, ForwardsTheSystemAndTheArgumentsToTheQueueAtOffset0x170) {
  Run(system_, kArgA, kArgB);
  ASSERT_EQ(g_add_queue.size(), 1u);
  EXPECT_EQ(g_add_queue[0], static_cast<void*>(game_space_ + kQueueOffset)) << "the queue is game space +0x170";
  EXPECT_EQ(g_add_target[0], static_cast<void*>(system_)) << "the target is the system the call was made on";
  EXPECT_EQ(g_add_a[0], kArgA) << "the first argument, passed through";
  EXPECT_EQ(g_add_b[0], kArgB) << "the second argument, passed through as a word";
  EXPECT_EQ(g_vcall_calls, 0) << "the body defers; it calls nothing itself";
}

// Decision 2 (NOTES, host test 2): the PMF. Its fn is the virtual thunk VCall_0x208 and its three displacements are zero.
// The pad word is not read: the NOTES say it is uninitialised in the original.
TEST_F(DisableFixture, PmfCarriesTheVirtualThunkAndZeroDisplacements) {
  Run(system_, kArgA, kArgB);
  ASSERT_EQ(g_add_method.size(), 1u);
  EXPECT_EQ(g_add_method[0].fn, reinterpret_cast<void*>(&VCall_0x208)) << "fn is the 0x208 thunk (0x1402b1e0c in the original)";
  EXPECT_EQ(g_add_method[0].mdisp, kZeroDisplacement) << "mdisp is zero";
  EXPECT_EQ(g_add_method[0].pdisp, kZeroDisplacement) << "pdisp is zero";
  EXPECT_EQ(g_add_method[0].vdisp, kZeroDisplacement) << "vdisp is zero";
}

// The receiver: two distinct systems with distinct game spaces. Each call takes its own queue and its own target; a mutant
// that reads the other system's game space or passes the wrong system as the target fails by name.
TEST_F(DisableFixture, EachCallUsesItsOwnSystemsGameSpaceAndItself) {
  Run(system_, kArgA, kArgB);
  Run(system_b_, kOtherArgA, kOtherArgB);
  ASSERT_EQ(g_add_queue.size(), kSystemCount);
  EXPECT_EQ(g_add_queue[0], static_cast<void*>(game_space_ + kQueueOffset));
  EXPECT_EQ(g_add_queue[1], static_cast<void*>(game_space_b_ + kQueueOffset));
  EXPECT_EQ(g_add_target[0], static_cast<void*>(system_));
  EXPECT_EQ(g_add_target[1], static_cast<void*>(system_b_));
  EXPECT_EQ(g_add_a[1], kOtherArgA);
  EXPECT_EQ(g_add_b[1], kOtherArgB);
}

// Trap 23(a): the argument a and the word b are forwarded over every single bit and the all-ones value. A mutant that
// clears, drops or truncates a bit fails the case for that bit.
TEST_F(DisableFixture, EveryBitOfAAndBIsForwarded) {
  for (std::size_t bit = 0; bit < kBitsOfA; ++bit) {
    SCOPED_TRACE(::testing::Message() << "bit of a: " << bit);
    g_add_a.clear();
    const auto a = static_cast<std::uint32_t>(std::uint64_t{1} << bit);
    Run(system_, a, kArgB);
    ASSERT_EQ(g_add_a.size(), 1u);
    EXPECT_EQ(g_add_a[0], a);
  }
  for (std::size_t bit = 0; bit < kBitsOfB; ++bit) {
    SCOPED_TRACE(::testing::Message() << "bit of b: " << bit);
    g_add_b.clear();
    const auto b = static_cast<std::uint16_t>(std::uint32_t{1} << bit);
    Run(system_, kArgA, b);
    ASSERT_EQ(g_add_b.size(), 1u);
    EXPECT_EQ(g_add_b[0], b);
  }
  g_add_a.clear();
  Run(system_, kLit_0xffffffffu, kLit_0xffffu);
  ASSERT_EQ(g_add_a.size(), 1u);
  EXPECT_EQ(g_add_a[0], kLit_0xffffffffu);
  EXPECT_EQ(g_add_b.back(), kLit_0xffffu);
}

TEST(ComponentDisableNode, RecordLayoutIsTheNodesMemberFnRecord) {
  constexpr std::size_t kRecordBytes = 0x18;    // one 16-byte MOVUPS plus one 8-byte MOVSD
  constexpr std::size_t kFnOffset = 0x00;       // 0x1409cb797: MOV qword [RSP+0x30], RCX
  constexpr std::size_t kMdispOffset = 0x08;    // 0x1409cb7a6: MOV qword [RSP+0x38], 0 (low dword)
  constexpr std::size_t kPdispOffset = 0x0c;    // 0x1409cb7a6: the same store (high dword)
  constexpr std::size_t kVdispOffset = 0x10;    // 0x1409cb7b0: MOV dword [RSP+0x40], 0
  constexpr std::size_t kPadOffset = 0x14;      // never written; copied by the MOVSD
  EXPECT_EQ(sizeof(RadMemberFnPtr), kRecordBytes);
  EXPECT_EQ(offsetof(RadMemberFnPtr, fn), kFnOffset);
  EXPECT_EQ(offsetof(RadMemberFnPtr, mdisp), kMdispOffset);
  EXPECT_EQ(offsetof(RadMemberFnPtr, pdisp), kPdispOffset);
  EXPECT_EQ(offsetof(RadMemberFnPtr, vdisp), kVdispOffset);
  EXPECT_EQ(offsetof(RadMemberFnPtr, pad), kPadOffset);
}

}  // namespace
