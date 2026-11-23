// Proves the host test binaries are compiled as C++23. The target standard is set in CMakeLists.txt; this file
// fails to compile under C++17, because <expected> and std::expected exist only from C++23 on, and the
// static_assert on __cplusplus names the same standard in the preprocessor.

#include <expected>

#include <gtest/gtest.h>

namespace {

// __cplusplus of a C++23 translation unit (ISO/IEC 14882:2024, 202302L).
constexpr long kCxx23 = 202302L;
// A value the test returns through std::expected.
constexpr int kProbeValue = 7;

static_assert(__cplusplus >= kCxx23, "the runtime test tree must compile as C++23");

template <class T>
concept Addable = requires(T a, T b) { a + b; };

static_assert(Addable<int>, "a C++20 concept must be usable");

std::expected<int, int> Probe(int value) {
    if (value < 0) {
        return std::unexpected(value);
    }
    return value;
}

}  // namespace

TEST(CxxStandard, ExpectedCarriesAValue) {
    std::expected<int, int> result = Probe(kProbeValue);
    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(result.value(), kProbeValue);
}
