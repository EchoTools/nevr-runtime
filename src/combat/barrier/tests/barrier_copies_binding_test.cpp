// NEVR-NATIVE-UNIT-EXCLUDED: needs the PC binding of the barrier copies (barrier_copies.cpp), which includes <windows.h> for GetModuleHandleW and InterlockedIncrement, fatal error windows.h No such file
// Tests for the PC binding of the barrier copies (src/runtime/combat/bindings/barrier_copies.cpp). The binding's Register hands its rows
// to the script hook table; this file stubs that table (the real one is src/runtime/hook/script_hooks.cpp, which is not linked here) and
// records each row. The expected rows are written out here from src/runtime/combat/barrier_copies.cpp (the module this replaces), so the
// binding is compared with the old file byte for byte, not with the constants it was built from.

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

#include "runtime/patch/ec_rules.h"
#include "runtime/hook/script_hooks.h"

#include "runtime/combat/bindings/barrier_copies.cpp"

namespace {

namespace binding = nevr_combat::binding_barrier_copies;
namespace sh = nevr_script_hooks;
namespace targets = nevr_combat::barrier_copies_targets;

// The old module's rows (src/runtime/combat/barrier_copies.cpp, Register and its constants in barrier_copies.h).
namespace old {
constexpr std::uint64_t kSmokeScript = 0x94ba7ca09dcf7b0bULL;
constexpr std::uint64_t kPointScript = 0x94ba7ca39fc97e1aULL;
constexpr std::uint32_t kParamSymbolRva = 0x63FD;
constexpr std::uint32_t kPrimingShowRvaA = 0x6668;
constexpr std::uint32_t kPrimingShowRvaB = 0x74F8;
constexpr std::uint32_t kSendRva = 0x22A0;
constexpr std::uint32_t kVeilUseRva = 0x2104F00;
constexpr std::uint32_t kPointUseRva = 0x2104F80;
constexpr std::uint8_t kStockSymbol[8] = {0x48, 0xc7, 0x45, 0xd7, 0xff, 0xff, 0xff, 0xff};
constexpr std::uint8_t kSmokeSymbol[8] = {0x48, 0xc7, 0x45, 0xd7, 0x4b, 0x4f, 0x4d, 0x53};
constexpr std::uint8_t kPointSymbol[8] = {0x48, 0xc7, 0x45, 0xd7, 0x50, 0x4f, 0x49, 0x4e};
constexpr std::uint8_t kShowOn[5] = {0xc6, 0x44, 0x24, 0x48, 0x01};
constexpr std::uint8_t kShowOff[5] = {0xc6, 0x44, 0x24, 0x48, 0x00};
constexpr std::uint8_t kSendBytes[18] = {0x48, 0x89, 0x5c, 0x24, 0x08, 0x57, 0x48, 0x83, 0xec, 0x20,
                                         0x48, 0x83, 0x7a, 0x18, 0x00, 0x48, 0x8b, 0xda};
constexpr std::size_t kOldPatchCount = 6;
constexpr std::size_t kOldHookCount = 2;
}  // namespace old

// What the stubbed table received, and how many times it was called (each Register call is one count).
std::vector<sh::Hook> g_hooks;
std::vector<sh::Patch> g_patches;
std::size_t g_hook_calls = 0;
std::size_t g_patch_calls = 0;

}  // namespace

namespace nevr_script_hooks {
void Register(const Hook* rows, std::size_t count) {
  ++g_hook_calls;
  g_hooks.insert(g_hooks.end(), rows, rows + count);
}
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

// The binding's Register, called twice (the second call is a no-op: the table keeps one owner per site), adds two hook rows (one
// send per copy) and six value rows, each with the script, RVA, bytes and name the old file gives.
TEST(BarrierCopiesBinding, RegistersTheOldFilesRowsByteForByte) {
  binding::Register();
  binding::Register();

  ASSERT_EQ(g_hook_calls, 1U);
  ASSERT_EQ(g_patch_calls, 1U);
  ASSERT_EQ(g_hooks.size(), old::kOldHookCount);
  ASSERT_EQ(g_patches.size(), old::kOldPatchCount);

  const struct {
    std::uint64_t script;
    void** original;
    const char* name;
  } sends[] = {
      {old::kSmokeScript, reinterpret_cast<void**>(&binding::g_send), "BARRIER COPY: UMBRAL VEIL use counter (SendCustomParams)"},
      {old::kPointScript, reinterpret_cast<void**>(&binding::g_point_send), "BARRIER COPY: NEUTRON use counter (SendCustomParams)"},
  };
  for (std::size_t i = 0; i < old::kOldHookCount; ++i) {
    SCOPED_TRACE(::testing::Message() << "hook " << i);
    const sh::Hook& hook = g_hooks[i];
    EXPECT_EQ(hook.script, sends[i].script);
    EXPECT_EQ(hook.rva, old::kSendRva);
    ASSERT_EQ(hook.expected_len, sizeof old::kSendBytes);
    ExpectSameBytes(hook.expected, old::kSendBytes, sizeof old::kSendBytes, "send bytes");
    EXPECT_NE(hook.detour, nullptr);
    EXPECT_EQ(hook.original, sends[i].original);
    EXPECT_STREQ(hook.name, sends[i].name);
  }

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

// The send's detour counts each call once, adds nothing else, and returns what the original returns with the block and node it was
// given. The original and the counter are this test's own objects, so a mutant that counts twice or drops the call fails a named EXPECT.
TEST(BarrierCopiesBinding, SendDetourCountsEachUseOnceAndPassesTheCallThrough) {
  constexpr std::int64_t kFakeResult = 0x5a5a;
  constexpr std::int64_t kOtherResult = 0x3c3c;
  static int first_calls = 0;
  static void* first_block = nullptr;
  static void* first_node = nullptr;
  static int other_calls = 0;
  static void* other_block = nullptr;
  static void* other_node = nullptr;
  static char block_marker = 0;
  static char node_marker = 0;

  // Each fake records into its own variables (no variable is shared).
  struct Fakes {
    static std::int64_t Original(void* block, void* node) {
      ++first_calls;
      first_block = block;
      first_node = node;
      return kFakeResult;
    }
    static std::int64_t Other(void* block, void* node) {
      ++other_calls;
      other_block = block;
      other_node = node;
      return kOtherResult;
    }
  };

  binding::Register();
  ASSERT_EQ(g_hooks.size(), old::kOldHookCount);
  const auto detour = reinterpret_cast<binding::SendFn>(g_hooks[0].detour);

  volatile std::int32_t counter = 0;
  binding::g_use_counter = &counter;
  binding::g_send = &Fakes::Original;
  const std::int64_t first = detour(&block_marker, &node_marker);
  EXPECT_EQ(first, kFakeResult);
  EXPECT_EQ(static_cast<int>(counter), 1);
  EXPECT_EQ(first_calls, 1);
  EXPECT_EQ(first_block, static_cast<void*>(&block_marker));
  EXPECT_EQ(first_node, static_cast<void*>(&node_marker));

  binding::g_send = &Fakes::Other;
  const std::int64_t second = detour(&node_marker, &block_marker);
  EXPECT_EQ(second, kOtherResult);
  EXPECT_EQ(static_cast<int>(counter), 2);
  EXPECT_EQ(other_calls, 1);
  EXPECT_EQ(other_block, static_cast<void*>(&node_marker));
  EXPECT_EQ(other_node, static_cast<void*>(&block_marker));
  EXPECT_EQ(first_calls, 1);

  // The NEUTRON send's detour counts in its own cell, not the veil cell.
  const auto point_detour = reinterpret_cast<binding::SendFn>(g_hooks[1].detour);
  volatile std::int32_t point_counter = 5;
  binding::g_point_use_counter = &point_counter;
  binding::g_point_send = &Fakes::Original;
  first_calls = 0;
  EXPECT_EQ(point_detour(&block_marker, &node_marker), kFakeResult);
  EXPECT_EQ(static_cast<int>(point_counter), 6);
  EXPECT_EQ(static_cast<int>(counter), 2);
  EXPECT_EQ(first_calls, 1);
}

// The counters the detours bump are the EC page's cells that the item-use relay reads. The targets header's numbers are the
// numbers ec_rules.h names, and their sums are the old file's cells.
static_assert(targets::kEcPageRva == nevr_ec::kPageRva, "the EC page's RVA is the one ec_rules.h names");
static_assert(targets::kEcVeilUseOffset == nevr_ec::kVeilUse, "the veil use cell's offset is the one ec_rules.h names");
static_assert(targets::kEcPointUseOffset == nevr_ec::kPointUse, "the point use cell's offset is the one ec_rules.h names");
static_assert(targets::kVeilUseRva == old::kVeilUseRva, "the veil use cell is the old file's 0x2104F00");
static_assert(targets::kPointUseRva == old::kPointUseRva, "the point use cell is 0x2104F80");
