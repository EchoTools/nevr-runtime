// Tests for combat/tests/native_include/intrin.h, the host build's stand-in for MSVC's _InterlockedCompareExchange: it returns
// the value the destination held, and stores the new value only when that value equals the comparand.
#include "combat/tests/native_include/intrin.h"

#include <cstdint>

#include <gtest/gtest.h>

namespace {

constexpr long kOldValue = 7;
constexpr long kNewValue = 9;
constexpr long kOtherValue = 5;           // a comparand that differs from kOldValue
constexpr long kAllOnes = -1;             // 0xffffffff as the body's lock word: the 32-bit all-ones pattern
constexpr std::int32_t kNeighbourValue = 0x1234567;  // the word beside the target, which a 64-bit exchange would disturb
constexpr long kFreeLock = 0;

// Two adjacent 32-bit words in one 8-byte object: the exchange covers the first and must leave the second alone.
struct alignas(8) Words {
    std::int32_t target;
    std::int32_t neighbour;
};

TEST(IntrinShim, MatchReturnsOldValueAndStoresNew)
{
    Words w{static_cast<std::int32_t>(kOldValue), kNeighbourValue};
    const long returned = _InterlockedCompareExchange(reinterpret_cast<volatile long*>(&w.target), kNewValue, kOldValue);
    EXPECT_EQ(returned, kOldValue);
    EXPECT_EQ(w.target, static_cast<std::int32_t>(kNewValue));
}

TEST(IntrinShim, MismatchReturnsOldValueAndStoresNothing)
{
    Words w{static_cast<std::int32_t>(kOldValue), kNeighbourValue};
    const long returned = _InterlockedCompareExchange(reinterpret_cast<volatile long*>(&w.target), kNewValue, kOtherValue);
    EXPECT_EQ(returned, kOldValue);
    EXPECT_EQ(w.target, static_cast<std::int32_t>(kOldValue));
}

TEST(IntrinShim, ExchangeLeavesTheNeighbouringWordAlone)
{
    Words w{static_cast<std::int32_t>(kOldValue), kNeighbourValue};
    _InterlockedCompareExchange(reinterpret_cast<volatile long*>(&w.target), kNewValue, kOldValue);
    EXPECT_EQ(w.neighbour, kNeighbourValue);
}

TEST(IntrinShim, TakesTheLockTheBodyTakes)
{
    Words w{static_cast<std::int32_t>(kFreeLock), kNeighbourValue};
    const long first = _InterlockedCompareExchange(reinterpret_cast<volatile long*>(&w.target), kAllOnes, kFreeLock);
    EXPECT_EQ(first, kFreeLock);
    const long second = _InterlockedCompareExchange(reinterpret_cast<volatile long*>(&w.target), kAllOnes, kFreeLock);
    EXPECT_EQ(second, kAllOnes);  // the lock is held: the sign-extended all-ones word comes back, and the retry loop spins
}

}  // namespace
