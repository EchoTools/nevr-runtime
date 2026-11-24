// Tests for combat/drone/follow_player_update.cpp, the PC body of CR15NetFollowPlayerCS::Update (echovr.exe 0x140d65cb0),
// written from the disassembly. A fake component is laid out at the offsets drone_follow_targets.h records; the fakes record
// `this`, each argument and the call order in their own fields.
//
// The fixture keeps every mutant of an offset, a width or a stride inside real memory, so it fails a named expectation and does
// not crash: every qword of the component, the holder and the clocks that the test does not set holds the address of a decoy
// block, and every qword of that block holds its own address. The compact table and the handle map are big enough for any
// 16-bit index. A loop that runs away (a count read wider than 16 bits) is stopped by the Follow fake, which clears the count
// after kRunawayCap calls and records that it did.
#include "combat/drone/follow_player_update.cpp"

#include "combat/drone/drone_follow_targets.h"

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace body = NRadEngine::nevr_drone;
namespace ft = nevr_combat_drone;

namespace {

// The disassembly's literals, written here on their own (the listing in the body's header), so a change to the targets header or
// to the body is compared with what the instructions say.
constexpr std::size_t kLSelfClockHolder = 0x80;   // MOV RCX,[RCX+0x80]
constexpr std::size_t kLHolderClock = 0x10;       // MOV RAX,[RCX+0x10]
constexpr std::size_t kLClockTime = 0x3c;         // MOV EAX,[RAX+0x3c]
constexpr std::size_t kLSelfTimeStamp = 0x198;    // MOV [RBX+0x198],EAX
constexpr std::size_t kLSelfCount = 0xf4;         // CMP DI,[RBX+0xf4]
constexpr std::size_t kLSelfCompact = 0xd8;       // MOV RAX,[RBX+0xd8]
constexpr std::size_t kLSelfHandles = 0xc8;       // MOV RAX,[RBX+0xc8]
constexpr std::size_t kLCompactStride = 2;        // MOVZX EDX,word [RAX+RCX*2]
constexpr std::size_t kLHandleStride = 4;         // MOVZX ECX,word [RAX+RDX*4+2]
constexpr std::size_t kLHandleSecondField = 2;    // the +2 of that load
constexpr std::uint32_t kLPairSecondShift = 16;   // MOV [RSP+0x30],DX ; MOV [RSP+0x32],CX ; MOV EDX,[RSP+0x30]

constexpr std::size_t kWordBytes = sizeof(std::uint64_t);
constexpr std::size_t kComponentBytes = 0x400;    // covers every offset above with room past +0x198
constexpr std::size_t kHolderBytes = 0x40;
constexpr std::size_t kClockBytes = 0x80;
constexpr std::size_t kDecoyBytes = 0x48000;      // above 0xffff * 4 + 2: any 16-bit index into it stays inside
constexpr std::size_t kIndexRange = 0x10000;      // every 16-bit value
constexpr std::size_t kHandleWords = kIndexRange * (kLHandleStride / sizeof(std::uint16_t));
constexpr std::size_t kHandleWordsPerEntry = kLHandleStride / sizeof(std::uint16_t);
constexpr std::size_t kHandleSecondWord = kLHandleSecondField / sizeof(std::uint16_t);
constexpr std::size_t kRunawayCap = kIndexRange + 0x10;  // more turns than any 16-bit count gives
constexpr std::size_t kTimeBits = 32;
constexpr std::size_t kIndexBits = 16;
constexpr std::size_t kCountBits = 16;

constexpr std::uint32_t kTime = 0xa1b2'c3d4;          // four distinct bytes
constexpr std::uint32_t kFallbackTime = 0x5e6f'7a8b;  // the fallback clock's word, distinct from kTime
constexpr std::uint16_t kCompactSeedStep = 7;         // compact[k] = k * 7 + 3: a table whose neighbours differ
constexpr std::uint16_t kCompactSeedBase = 3;
constexpr std::uint16_t kHandleFirstMark = 0xf000;    // the u16 at +0 of entry e is 0xf000 ^ e: never the second field
constexpr std::uint16_t kHandleSecondStep = 13;       // the u16 at +2 of entry e is e * 13 + 5
constexpr std::uint16_t kHandleSecondBase = 5;
constexpr std::uint16_t kAltCompactBase = 0x4000;     // the second compact table: compact2[k] = 0x4000 + k
constexpr std::uint16_t kAltSecondMark = 0x0a00;      // the second handle map's +2 fields: 0x0a00 ^ e
constexpr std::uint16_t kSmallCount = 5;
constexpr std::uint16_t kGrownCount = 7;
constexpr std::uint16_t kShrunkCount = 2;
constexpr std::uint16_t kFixedIndex = 5;
constexpr std::size_t kChangeAtCall = 1;  // the fake changes the component during the first Follow
// The two bytes above the 16-bit count (+0xf6): not zero, so a count read wider than 16 bits sees a different number.
constexpr std::uint16_t kCountNeighbour = 0x0101;
constexpr std::size_t kCountNeighbourOffset = kLSelfCount + sizeof(std::uint16_t);

// The hand-written turn table of LiteralPairsForAHandWrittenTable: three compact entries and the second fields they name.
constexpr std::array<std::uint16_t, 3> kHandCompact = {0x0003, 0x0001, 0x0002};
constexpr std::array<std::uint16_t, 4> kHandSecond = {0x1111, 0x2222, 0x3333, 0x4444};  // the +2 field of entries 0..3
constexpr std::array<std::uint32_t, 3> kHandPairs = {0x4444'0003, 0x2222'0001, 0x3333'0002};

class FollowUpdateFixture;
FollowUpdateFixture* g_active = nullptr;

enum class Event { kClockFallback, kFollow };

struct FollowCall {
  const void* self;
  std::uint32_t pair;
  std::uint32_t stamp_at_call;  // the component's +0x198 as the fake saw it
};

class FollowUpdateFixture : public ::testing::Test {
 public:  // the per-test lambdas change the component through a FollowUpdateFixture&
  struct RecordingOps : body::FollowUpdateOps {
    void* ClockFallback() override {
      ++g_active->fallback_calls_;
      g_active->events_.push_back(Event::kClockFallback);
      return g_active->fallback_clock_;
    }
    void Follow(void* self, std::uint32_t pair) override {
      FollowUpdateFixture& f = *g_active;
      std::uint32_t stamp = 0;
      std::memcpy(&stamp, f.component_ + kLSelfTimeStamp, sizeof stamp);
      f.follows_.push_back({self, pair, stamp});
      f.events_.push_back(Event::kFollow);
      if (f.follows_.size() == kChangeAtCall && f.on_first_follow_) f.on_first_follow_(f);
      if (f.follows_.size() >= kRunawayCap) {
        std::memset(f.component_ + kLSelfCount, 0, kWordBytes);
        f.runaway_ = true;
      }
    }
  };

  void SetUp() override {
    g_active = this;
    decoy_.assign(kDecoyBytes / kWordBytes, 0);
    for (auto& word : decoy_) word = DecoyAddress();
    FillWithDecoy(component_, sizeof component_);
    FillWithDecoy(holder_, sizeof holder_);
    FillWithDecoy(clock_, sizeof clock_);
    FillWithDecoy(fallback_clock_, sizeof fallback_clock_);

    compact_.assign(kIndexRange, 0);
    for (std::size_t k = 0; k < kIndexRange; ++k) {
      compact_[k] = static_cast<std::uint16_t>(k * kCompactSeedStep + kCompactSeedBase);
    }
    handles_.assign(kHandleWords, 0);
    for (std::size_t e = 0; e < kIndexRange; ++e) {
      handles_[e * kHandleWordsPerEntry] = static_cast<std::uint16_t>(kHandleFirstMark ^ e);
      handles_[e * kHandleWordsPerEntry + kHandleSecondWord] =
          static_cast<std::uint16_t>(e * kHandleSecondStep + kHandleSecondBase);
    }
    alt_compact_.assign(kIndexRange, 0);
    for (std::size_t k = 0; k < kIndexRange; ++k) alt_compact_[k] = static_cast<std::uint16_t>(kAltCompactBase + k);
    alt_handles_ = handles_;
    for (std::size_t e = 0; e < kIndexRange; ++e) {
      alt_handles_[e * kHandleWordsPerEntry + kHandleSecondWord] = static_cast<std::uint16_t>(kAltSecondMark ^ e);
    }

    StorePointer(component_, kLSelfClockHolder, holder_);
    StorePointer(holder_, kLHolderClock, clock_);
    StoreU32(clock_, kLClockTime, kTime);
    StoreU32(fallback_clock_, kLClockTime, kFallbackTime);
    StorePointer(component_, kLSelfCompact, compact_.data());
    StorePointer(component_, kLSelfHandles, handles_.data());
    std::memcpy(component_ + kCountNeighbourOffset, &kCountNeighbour, sizeof kCountNeighbour);
    SetCount(kSmallCount);
  }

  void TearDown() override { g_active = nullptr; }

  std::uint64_t DecoyAddress() const { return reinterpret_cast<std::uintptr_t>(decoy_.data()); }

  void FillWithDecoy(std::byte* base, std::size_t bytes) {
    const std::uint64_t address = DecoyAddress();
    for (std::size_t at = 0; at + kWordBytes <= bytes; at += kWordBytes) std::memcpy(base + at, &address, kWordBytes);
  }

  static void StorePointer(std::byte* base, std::size_t offset, const void* value) {
    std::memcpy(base + offset, &value, sizeof value);
  }
  static void StoreU32(std::byte* base, std::size_t offset, std::uint32_t value) {
    std::memcpy(base + offset, &value, sizeof value);
  }
  void SetCount(std::uint16_t count) { std::memcpy(component_ + kLSelfCount, &count, sizeof count); }

  std::uint32_t TimeStamp() const {
    std::uint32_t stamp = 0;
    std::memcpy(&stamp, component_ + kLSelfTimeStamp, sizeof stamp);
    return stamp;
  }

  // The pair the stock passes for turn i: the compact entry, and the +2 field of the handle entry it names.
  std::uint32_t ExpectedPair(const std::vector<std::uint16_t>& compact, const std::vector<std::uint16_t>& handles,
                             std::size_t turn) const {
    const std::uint16_t index = compact[turn];
    const std::uint16_t second = handles[std::size_t{index} * kHandleWordsPerEntry + kHandleSecondWord];
    return std::uint32_t{index} | (std::uint32_t{second} << kLPairSecondShift);
  }

  void Run() {
    follows_.clear();
    events_.clear();
    fallback_calls_ = 0;
    runaway_ = false;
    body::FollowPlayerUpdate(component_, ops_);
  }

  alignas(std::uint64_t) std::byte component_[kComponentBytes];
  alignas(std::uint64_t) std::byte holder_[kHolderBytes];
  alignas(std::uint64_t) std::byte clock_[kClockBytes];
  alignas(std::uint64_t) std::byte fallback_clock_[kClockBytes];
  std::vector<std::uint64_t> decoy_;
  std::vector<std::uint16_t> compact_;
  std::vector<std::uint16_t> handles_;
  std::vector<std::uint16_t> alt_compact_;
  std::vector<std::uint16_t> alt_handles_;
  std::vector<FollowCall> follows_;
  std::vector<Event> events_;
  int fallback_calls_ = 0;
  bool runaway_ = false;
  void (*on_first_follow_)(FollowUpdateFixture&) = nullptr;
  RecordingOps ops_;
};

TEST_F(FollowUpdateFixture, CopiesTheClockWordToTheTimeStamp) {
  Run();
  EXPECT_EQ(TimeStamp(), kTime) << "self+0x198 = [[self+0x80]+0x10]+0x3c";
  EXPECT_EQ(fallback_calls_, 0) << "a non-null clock skips the fallback call";
}

TEST_F(FollowUpdateFixture, TimeStampWritesExactlyFourBytesAtItsOffset) {
  std::array<std::byte, kComponentBytes> before{};
  std::memcpy(before.data(), component_, kComponentBytes);
  Run();
  EXPECT_EQ(TimeStamp(), kTime) << "the four bytes at +0x198 hold the clock word";
  for (std::size_t at = 0; at < kComponentBytes; ++at) {
    if (at >= kLSelfTimeStamp && at < kLSelfTimeStamp + sizeof(std::uint32_t)) continue;
    EXPECT_EQ(component_[at], before[at]) << "byte +0x" << std::hex << at << " is not the time stamp";
  }
}

TEST_F(FollowUpdateFixture, TimeStampCarriesEveryBitOfTheClockWord) {
  for (std::size_t bit = 0; bit < kTimeBits; ++bit) {
    SCOPED_TRACE(bit);
    const auto value = static_cast<std::uint32_t>(std::uint64_t{1} << bit);
    StoreU32(clock_, kLClockTime, value);
    Run();
    EXPECT_EQ(TimeStamp(), value);
  }
}

TEST_F(FollowUpdateFixture, NullClockTakesTheFallbackClockOnce) {
  StorePointer(holder_, kLHolderClock, nullptr);
  Run();
  EXPECT_EQ(fallback_calls_, 1);
  EXPECT_EQ(TimeStamp(), kFallbackTime) << "the fallback's +0x3c word";
}

TEST_F(FollowUpdateFixture, FallbackClockIsCalledBeforeAnyFollow) {
  StorePointer(holder_, kLHolderClock, nullptr);
  Run();
  ASSERT_EQ(events_.size(), std::size_t{kSmallCount} + 1);
  EXPECT_EQ(events_.front(), Event::kClockFallback);
  for (std::size_t i = 1; i < events_.size(); ++i) EXPECT_EQ(events_[i], Event::kFollow) << "event " << i;
}

TEST_F(FollowUpdateFixture, TimeStampIsWrittenBeforeTheFirstFollow) {
  Run();
  ASSERT_FALSE(follows_.empty());
  EXPECT_EQ(follows_.front().stamp_at_call, kTime);
}

TEST_F(FollowUpdateFixture, ZeroCountStillWritesTheTimeStampAndCallsNoFollow) {
  SetCount(0);
  Run();
  EXPECT_EQ(TimeStamp(), kTime);
  EXPECT_TRUE(follows_.empty());
}

TEST_F(FollowUpdateFixture, FollowIsCalledOncePerIdInCompactOrder) {
  Run();
  ASSERT_EQ(follows_.size(), std::size_t{kSmallCount});
  EXPECT_FALSE(runaway_) << "the count is a 16-bit word";
  for (std::size_t turn = 0; turn < follows_.size(); ++turn) {
    SCOPED_TRACE(turn);
    EXPECT_EQ(follows_[turn].pair, ExpectedPair(compact_, handles_, turn));
  }
}

TEST_F(FollowUpdateFixture, FollowReceivesTheComponentAsThis) {
  Run();
  ASSERT_EQ(follows_.size(), std::size_t{kSmallCount});
  for (const FollowCall& call : follows_) EXPECT_EQ(call.self, static_cast<const void*>(component_));
}

TEST_F(FollowUpdateFixture, LiteralPairsForAHandWrittenTable) {
  for (std::size_t k = 0; k < kHandCompact.size(); ++k) compact_[k] = kHandCompact[k];
  for (std::size_t e = 0; e < kHandSecond.size(); ++e) handles_[e * kHandleWordsPerEntry + kHandleSecondWord] = kHandSecond[e];
  SetCount(static_cast<std::uint16_t>(kHandCompact.size()));
  Run();
  ASSERT_EQ(follows_.size(), kHandPairs.size());
  for (std::size_t turn = 0; turn < kHandPairs.size(); ++turn) {
    EXPECT_EQ(follows_[turn].pair, kHandPairs[turn]) << "turn " << turn;
  }
}

TEST_F(FollowUpdateFixture, PairLowHalfCarriesEveryBitOfTheCompactIndex) {
  SetCount(1);
  for (std::size_t bit = 0; bit < kIndexBits; ++bit) {
    SCOPED_TRACE(bit);
    const auto index = static_cast<std::uint16_t>(1u << bit);
    compact_[0] = index;
    Run();
    ASSERT_EQ(follows_.size(), 1u);
    const std::uint16_t second = handles_[std::size_t{index} * kHandleWordsPerEntry + kHandleSecondWord];
    EXPECT_EQ(follows_[0].pair, std::uint32_t{index} | (std::uint32_t{second} << kLPairSecondShift));
  }
}

TEST_F(FollowUpdateFixture, PairHighHalfCarriesEveryBitOfTheHandleField) {
  SetCount(1);
  compact_[0] = kFixedIndex;
  for (std::size_t bit = 0; bit < kIndexBits; ++bit) {
    SCOPED_TRACE(bit);
    const auto second = static_cast<std::uint16_t>(1u << bit);
    handles_[std::size_t{kFixedIndex} * kHandleWordsPerEntry + kHandleSecondWord] = second;
    Run();
    ASSERT_EQ(follows_.size(), 1u);
    EXPECT_EQ(follows_[0].pair, std::uint32_t{kFixedIndex} | (std::uint32_t{second} << kLPairSecondShift));
  }
}

TEST_F(FollowUpdateFixture, CountIsReadAsSixteenBitsAndEveryBitCounts) {
  for (std::size_t bit = 0; bit < kCountBits; ++bit) {
    SCOPED_TRACE(bit);
    const auto count = static_cast<std::uint16_t>(1u << bit);
    SetCount(count);
    Run();
    EXPECT_FALSE(runaway_);
    EXPECT_EQ(follows_.size(), std::size_t{count});
  }
}

TEST_F(FollowUpdateFixture, CountIsReadAgainAfterEveryFollowWhenItGrows) {
  on_first_follow_ = [](FollowUpdateFixture& f) { f.SetCount(kGrownCount); };
  Run();
  EXPECT_EQ(follows_.size(), std::size_t{kGrownCount});
}

TEST_F(FollowUpdateFixture, CountIsReadAgainAfterEveryFollowWhenItShrinks) {
  on_first_follow_ = [](FollowUpdateFixture& f) { f.SetCount(kShrunkCount); };
  Run();
  EXPECT_EQ(follows_.size(), std::size_t{kShrunkCount});
}

TEST_F(FollowUpdateFixture, CompactTableIsReadAgainEveryTurn) {
  on_first_follow_ = [](FollowUpdateFixture& f) { StorePointer(f.component_, kLSelfCompact, f.alt_compact_.data()); };
  Run();
  ASSERT_EQ(follows_.size(), std::size_t{kSmallCount});
  EXPECT_EQ(follows_[0].pair, ExpectedPair(compact_, handles_, 0));
  for (std::size_t turn = 1; turn < follows_.size(); ++turn) {
    EXPECT_EQ(follows_[turn].pair, ExpectedPair(alt_compact_, handles_, turn)) << "turn " << turn;
  }
}

TEST_F(FollowUpdateFixture, HandleMapIsReadAgainEveryTurn) {
  on_first_follow_ = [](FollowUpdateFixture& f) { StorePointer(f.component_, kLSelfHandles, f.alt_handles_.data()); };
  Run();
  ASSERT_EQ(follows_.size(), std::size_t{kSmallCount});
  EXPECT_EQ(follows_[0].pair, ExpectedPair(compact_, handles_, 0));
  for (std::size_t turn = 1; turn < follows_.size(); ++turn) {
    EXPECT_EQ(follows_[turn].pair, ExpectedPair(compact_, alt_handles_, turn)) << "turn " << turn;
  }
}

TEST_F(FollowUpdateFixture, LayoutConstantsAreTheDisassemblysOffsets) {
  EXPECT_EQ(ft::kSelfClockHolder, kLSelfClockHolder);
  EXPECT_EQ(ft::kHolderClock, kLHolderClock);
  EXPECT_EQ(ft::kClockTime, kLClockTime);
  EXPECT_EQ(ft::kSelfTimeStamp, kLSelfTimeStamp);
  EXPECT_EQ(ft::kSelfCount, kLSelfCount);
  EXPECT_EQ(ft::kSelfCompactToSparse, kLSelfCompact);
  EXPECT_EQ(ft::kSelfHandleMap, kLSelfHandles);
  EXPECT_EQ(ft::kCompactEntrySize, kLCompactStride);
  EXPECT_EQ(ft::kHandleEntrySize, kLHandleStride);
  EXPECT_EQ(ft::kHandleEntrySecondField, kLHandleSecondField);
  EXPECT_EQ(body::kFollowPairSecondShift, kLPairSecondShift);
}

}  // namespace
