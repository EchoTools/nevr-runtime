// Tests for the PC binding of the equipment station's icon grids (src/runtime/combat/bindings/station_cells.cpp): the pins of its two rows,
// the registration, and the two detours on a fake station context. The binding is included whole, so the detours are compiled from the
// same source the PC build compiles; its two edges (Log and the script hook table's Register) are doubles defined below. Native: no Windows
// header and no Wine; the hooks installed under MinHook on a fake script are test_station_cells (Wine).
#include "runtime/combat/bindings/station_cells.cpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <string>
#include <vector>

namespace {

// The edges the binding reaches. Each double keeps its own record.
std::vector<std::string> g_logged;
std::vector<nevr_script_hooks::Hook> g_registered_rows;

}  // namespace

void Log(EchoVR::LogLevel level, const char* format, ...) {
  (void)level;
  g_logged.emplace_back(format);
}

namespace nevr_script_hooks {
void Register(const Hook* rows, std::size_t count) {
  for (std::size_t i = 0; i < count; ++i) g_registered_rows.push_back(rows[i]);
}
}  // namespace nevr_script_hooks

namespace {

namespace rules = nevr_combat::station_cells_rules;
namespace targets = nevr_combat::station_cells_targets;
namespace binding = nevr_combat::binding_station_cells;

// The values the binding must carry, pinned as literals: the tests below read the constants by name too, so a changed constant would move
// their expectations with it, and a changed value fails here. Each is the stock script's (the comments of station_cells.cpp give the reads).
constexpr std::uint64_t kScriptHash = 0xe0fdfda9a944e8ffULL;  // scripts\e0fdfda9a944e8ff.dll
constexpr std::uint32_t kCountRvaValue = 0x16710;
constexpr std::uint32_t kPositionRvaValue = 0x1D130;
constexpr std::uintptr_t kThreadDataOffsetValue = 0xc8;
constexpr std::uintptr_t kScriptDataOffsetValue = 0x68;
constexpr std::uintptr_t kMaxIconsOffsetValue = 0xb0;
constexpr float kFarValue = 100000.0F;
constexpr std::size_t kCountPrologueLen = 16;
constexpr std::size_t kPositionPrologueLen = 15;
constexpr std::uint8_t kCountPrologueBytes[kCountPrologueLen] = {0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x6c,
                                                                 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x57};
constexpr std::uint8_t kPositionPrologueBytes[kPositionPrologueLen] = {0x48, 0x89, 0x5c, 0x24, 0x08, 0x4c, 0x89, 0x44,
                                                                       0x24, 0x18, 0x57, 0x48, 0x83, 0xec, 0x70};

constexpr std::size_t kRowCount = 2;
constexpr std::size_t kCountRow = 0;
constexpr std::size_t kPositionRow = 1;
constexpr std::int32_t kStock = 3;       // the game's own count
constexpr std::int32_t kMaxIcons = 8;    // the script's max_icons
constexpr std::int32_t kWeapons = 1;     // a published gear type
constexpr std::int32_t kOtherType = 0;   // a type nothing published
constexpr std::uint8_t kPublished = 4;
constexpr std::uint8_t kNeighbour = 9;   // the next type's count: nonzero, so a wider read of the weapons' count shows
constexpr std::int32_t kCellInUse = 3;
constexpr std::int32_t kCellAtCount = 4;
constexpr std::int32_t kCellFar = 7;
constexpr std::size_t kContextSlots = 0x20;
constexpr std::size_t kThreadSlot = 0x19;  // ctx[0x19]: the thread data (offset 0xc8)
constexpr std::size_t kDataHolderBytes = 0x80;
constexpr std::size_t kScriptDataBytes = 0x100;
constexpr std::size_t kDataPointerOffset = 0x68;  // [ctx[0]] + 0x68: the script's data

bool SameBytes(const std::uint8_t* a, std::size_t a_len, const std::uint8_t* b, std::size_t b_len) {
  return a != nullptr && b != nullptr && a_len == b_len && std::memcmp(a, b, a_len) == 0;
}

// The stock functions the detours call, as fakes: the count returns kStock; newposition writes (1.0, 2.0) to its first argument and returns it.
std::int32_t FakeCount(std::int64_t*) { return kStock; }
std::uint64_t* FakePosition(std::uint64_t* out, std::int64_t*) {
  const float stock[2] = {1.0F, 2.0F};
  std::memcpy(out, stock, sizeof stock);
  return out;
}

class StationCellsBinding : public ::testing::Test {
 protected:
  void SetUp() override {
    g_logged.clear();
    g_registered_rows.clear();
    binding::g_count = &FakeCount;
    binding::g_position = &FakePosition;
    binding::g_registered = false;
    rules::GameCellCounts().Reset();
    std::memset(data_, 0, sizeof data_);
    std::memset(holder_, 0, sizeof holder_);
    std::memcpy(data_ + targets::kMaxIconsOffset, &kMaxIcons, sizeof kMaxIcons);
    void* data = data_;
    std::memcpy(holder_ + kDataPointerOffset, &data, sizeof data);
    ctx_[0] = reinterpret_cast<std::int64_t>(holder_);
    ctx_[kThreadSlot] = reinterpret_cast<std::int64_t>(thread_);
  }
  void TearDown() override {
    binding::g_count = nullptr;
    binding::g_position = nullptr;
    binding::g_registered = false;
    rules::GameCellCounts().Reset();
  }
  std::int32_t RunCount(std::int32_t type) {
    thread_[0] = type;
    return binding::CountHook(ctx_);
  }
  std::pair<float, float> RunPosition(std::int32_t type, std::int32_t cell) {
    thread_[0] = type;
    thread_[1] = cell;
    float out[2] = {0, 0};
    binding::PositionHook(reinterpret_cast<std::uint64_t*>(out), ctx_);
    return {out[0], out[1]};
  }
  alignas(8) std::uint8_t data_[kScriptDataBytes] = {};
  alignas(8) std::uint8_t holder_[kDataHolderBytes] = {};
  std::int32_t thread_[2] = {};
  std::int64_t ctx_[kContextSlots] = {};
};

TEST(StationCellsPins, TheTargetsAreTheStockScriptsValues) {
  EXPECT_EQ(targets::kScript, kScriptHash);
  EXPECT_EQ(targets::kCountRva, kCountRvaValue);
  EXPECT_EQ(targets::kPositionRva, kPositionRvaValue);
  EXPECT_EQ(targets::kThreadDataOffset, kThreadDataOffsetValue);
  EXPECT_EQ(targets::kScriptDataOffset, kScriptDataOffsetValue);
  EXPECT_EQ(targets::kMaxIconsOffset, kMaxIconsOffsetValue);
  EXPECT_EQ(rules::kFar, kFarValue);
  EXPECT_TRUE(SameBytes(targets::kCountPrologue, sizeof targets::kCountPrologue, kCountPrologueBytes, sizeof kCountPrologueBytes));
  EXPECT_TRUE(
      SameBytes(targets::kPositionPrologue, sizeof targets::kPositionPrologue, kPositionPrologueBytes, sizeof kPositionPrologueBytes));
}

TEST_F(StationCellsBinding, RegisterInstallsTheCountRowAndThePositionRowOnce) {
  binding::Register();
  ASSERT_EQ(g_registered_rows.size(), kRowCount);
  const nevr_script_hooks::Hook& count = g_registered_rows[kCountRow];
  EXPECT_EQ(count.script, kScriptHash);
  EXPECT_EQ(count.rva, kCountRvaValue);
  EXPECT_TRUE(SameBytes(count.expected, count.expected_len, kCountPrologueBytes, sizeof kCountPrologueBytes));
  EXPECT_EQ(count.detour, reinterpret_cast<void*>(&binding::CountHook));
  EXPECT_EQ(count.original, reinterpret_cast<void**>(&binding::g_count));
  const nevr_script_hooks::Hook& position = g_registered_rows[kPositionRow];
  EXPECT_EQ(position.script, kScriptHash);
  EXPECT_EQ(position.rva, kPositionRvaValue);
  EXPECT_TRUE(SameBytes(position.expected, position.expected_len, kPositionPrologueBytes, sizeof kPositionPrologueBytes));
  EXPECT_EQ(position.detour, reinterpret_cast<void*>(&binding::PositionHook));
  EXPECT_EQ(position.original, reinterpret_cast<void**>(&binding::g_position));
  EXPECT_EQ(g_logged.size(), 1u);
  binding::Register();
  EXPECT_EQ(g_registered_rows.size(), kRowCount) << "a second Register adds no rows";
  EXPECT_EQ(g_logged.size(), 1u);
}

// With nothing published every grid keeps the game's count and positions.
TEST_F(StationCellsBinding, NothingPublishedLeavesTheStockLayout) {
  EXPECT_EQ(RunCount(kWeapons), kStock);
  EXPECT_EQ(RunPosition(kWeapons, kCellFar), std::make_pair(1.0F, 2.0F));
}

// A published type: every cell is positioned, and the cells past the count go off the canvas. The next type's count is nonzero, so a wider
// read of the weapons' count would show.
TEST_F(StationCellsBinding, APublishedColumnPositionsEveryCellAndMovesTheRestOffTheCanvas) {
  rules::GameCellCounts().Set(kWeapons, kPublished);
  rules::GameCellCounts().Set(kWeapons + 1, kNeighbour);
  EXPECT_EQ(RunCount(kWeapons), kMaxIcons);
  EXPECT_EQ(RunPosition(kWeapons, kCellInUse), std::make_pair(1.0F, 2.0F)) << "a cell in use keeps the game's position";
  EXPECT_EQ(RunPosition(kWeapons, kCellAtCount), std::make_pair(rules::kFar, rules::kFar));
  EXPECT_EQ(RunPosition(kWeapons, kCellFar), std::make_pair(rules::kFar, rules::kFar));
  EXPECT_EQ(RunCount(kOtherType), kStock) << "another type, not published, is untouched";
  EXPECT_EQ(RunPosition(kOtherType, kCellFar), std::make_pair(1.0F, 2.0F));
}

// No thread data (the script is not laying out a grid): the game's result stands.
TEST_F(StationCellsBinding, NoThreadDataLeavesTheGamesResult) {
  rules::GameCellCounts().Set(kWeapons, kPublished);
  ctx_[kThreadSlot] = 0;
  EXPECT_EQ(binding::CountHook(ctx_), kStock);
  float out[2] = {0, 0};
  binding::PositionHook(reinterpret_cast<std::uint64_t*>(out), ctx_);
  EXPECT_EQ(out[0], 1.0F);
}

// max_icons is a dword at +0xB0: the dword after it is nonzero, so a wider read shows.
TEST_F(StationCellsBinding, MaxIconsIsReadAsADword) {
  const std::uint32_t next = 0x5a5a5a5a;
  std::memcpy(data_ + targets::kMaxIconsOffset + sizeof(std::int32_t), &next, sizeof next);
  rules::GameCellCounts().Set(kWeapons, kPublished);
  EXPECT_EQ(RunCount(kWeapons), kMaxIcons);
}

}  // namespace
