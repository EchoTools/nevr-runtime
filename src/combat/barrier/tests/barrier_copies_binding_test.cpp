// Tests for the PC binding of the barrier copies (src/runtime/combat/bindings/barrier_copies.cpp). The binding's Register hands its rows
// to the script hook table; this file stubs that table (the real one is src/runtime/hook/script_hooks.cpp, which is not linked here) and
// records each row. The expected rows are written out here from src/runtime/combat/barrier_copies.cpp (the module this replaces), so the
// binding is compared with the old file byte for byte, not with the constants it was built from.

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

#include "runtime/hook/script_hooks.h"

#include "runtime/combat/bindings/barrier_copies.cpp"

namespace {

namespace binding = nevr_combat::binding_barrier_copies;
namespace sh = nevr_script_hooks;

// The old module's rows (src/runtime/combat/barrier_copies.cpp, Register and its constants in barrier_copies.h).
namespace old {
constexpr std::uint64_t kSmokeScript = 0x94ba7ca09dcf7b0bULL;
constexpr std::uint64_t kPointScript = 0x94ba7ca39fc97e1aULL;
constexpr std::uint32_t kParamSymbolRva = 0x63FD;
constexpr std::uint32_t kPrimingShowRvaA = 0x6668;
constexpr std::uint32_t kPrimingShowRvaB = 0x74F8;
constexpr std::uint8_t kStockSymbol[8] = {0x48, 0xc7, 0x45, 0xd7, 0xff, 0xff, 0xff, 0xff};
constexpr std::uint8_t kSmokeSymbol[8] = {0x48, 0xc7, 0x45, 0xd7, 0x4b, 0x4f, 0x4d, 0x53};
constexpr std::uint8_t kPointSymbol[8] = {0x48, 0xc7, 0x45, 0xd7, 0x50, 0x4f, 0x49, 0x4e};
constexpr std::uint8_t kShowOn[5] = {0xc6, 0x44, 0x24, 0x48, 0x01};
constexpr std::uint8_t kShowOff[5] = {0xc6, 0x44, 0x24, 0x48, 0x00};
constexpr std::size_t kOldPatchCount = 6;
}  // namespace old

// What the stubbed table received, and how many times it was called (each Register call is one count).
std::vector<sh::Patch> g_patches;
std::size_t g_patch_calls = 0;

}  // namespace

namespace nevr_script_hooks {
void Register(const Patch* rows, std::size_t count) {
  ++g_patch_calls;
  g_patches.insert(g_patches.end(), rows, rows + count);
}
}  // namespace nevr_script_hooks

namespace {

void ExpectSameBytes(const std::uint8_t* got, const std::uint8_t* want, std::size_t len, const char* what) {
  ASSERT_NE(got, nullptr) << what;
  ASSERT_NE(want, nullptr) << what;
  EXPECT_EQ(std::memcmp(got, want, len), 0) << what;
}

}  // namespace

// The binding's Register, called twice (the second call is a no-op: the table keeps one owner per site), adds the six value rows,
// each with the script, RVA, bytes and name the old file gives.
TEST(BarrierCopiesBinding, RegistersTheOldFilesRowsByteForByte) {
  binding::Register();
  binding::Register();

  ASSERT_EQ(g_patch_calls, 1U);
  ASSERT_EQ(g_patches.size(), old::kOldPatchCount);

  struct Want {
    std::uint64_t script;
    std::uint32_t rva;
    const std::uint8_t* expected;
    const std::uint8_t* patched;
    std::size_t len;
    const char* name;
  };
  const Want want[old::kOldPatchCount] = {
      {old::kSmokeScript, old::kParamSymbolRva, old::kStockSymbol, old::kSmokeSymbol, sizeof old::kStockSymbol,
       "BARRIER COPY: UMBRAL VEIL marker SMOK (param node symbol)"},
      {old::kSmokeScript, old::kPrimingShowRvaA, old::kShowOn, old::kShowOff, sizeof old::kShowOn,
       "BARRIER COPY: UMBRAL VEIL priming hologram off (ShowModel at 0x6668)"},
      {old::kSmokeScript, old::kPrimingShowRvaB, old::kShowOn, old::kShowOff, sizeof old::kShowOn,
       "BARRIER COPY: UMBRAL VEIL priming hologram off (ShowModel at 0x74F8)"},
      {old::kPointScript, old::kParamSymbolRva, old::kStockSymbol, old::kPointSymbol, sizeof old::kStockSymbol,
       "BARRIER COPY: NEUTRON marker POIN (param node symbol)"},
      {old::kPointScript, old::kPrimingShowRvaA, old::kShowOn, old::kShowOff, sizeof old::kShowOn,
       "BARRIER COPY: NEUTRON priming hologram off (ShowModel at 0x6668)"},
      {old::kPointScript, old::kPrimingShowRvaB, old::kShowOn, old::kShowOff, sizeof old::kShowOn,
       "BARRIER COPY: NEUTRON priming hologram off (ShowModel at 0x74F8)"},
  };
  for (std::size_t i = 0; i < old::kOldPatchCount; ++i) {
    SCOPED_TRACE(::testing::Message() << "row " << i);
    const sh::Patch& got = g_patches[i];
    EXPECT_EQ(got.script, want[i].script);
    EXPECT_EQ(got.rva, want[i].rva);
    ASSERT_EQ(got.len, want[i].len);
    ExpectSameBytes(got.expected, want[i].expected, want[i].len, "expected bytes");
    ExpectSameBytes(got.patched, want[i].patched, want[i].len, "patched bytes");
    EXPECT_STREQ(got.name, want[i].name);
  }
}
