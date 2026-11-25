// Test-only <intrin.h> for the host build (NEVR_HOST_UNIT_TESTS, `just test-native-unit`). The verbatim body
// combat/drone/attack_target.cpp includes the MSVC header for _InterlockedCompareExchange, which the host compiler does not
// have. src/combat/drone/tests/attack_target_test.cmake puts this directory on that one target's include path when
// NEVR_HOST_UNIT_TESTS is set; the MinGW build never does, so it keeps the compiler's own header. Nothing shipped includes it.
#pragma once

#include <cstdint>

// MSVC's `long` is 32 bits (the lock word the body CASes is a 4-byte field); the host's `long` is 64, so the exchange is done on
// the 32-bit word the pointer addresses, never on the eight bytes a host `long` would cover.
// Returns the value the destination held before the call; stores `exchange` only when that value equals `comparand`.
inline long _InterlockedCompareExchange(volatile long* destination, long exchange, long comparand)
{
    auto* word = reinterpret_cast<volatile std::int32_t*>(destination);
    auto expected = static_cast<std::int32_t>(comparand);
    __atomic_compare_exchange_n(word, &expected, static_cast<std::int32_t>(exchange), false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    return static_cast<long>(expected);
}
