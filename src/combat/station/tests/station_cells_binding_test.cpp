// Tests for the inert PC binding of the equipment station's icon grids (src/runtime/combat/bindings/station_cells.cpp). Three checks:
//  - its rows equal the rows the old registration (src/runtime/combat/station_cells.cpp, Register) installs, in every value they name:
//    the script, the RVA, the prologue bytes and their length. The names are string literals of the old .cpp, which no test can read:
//    they are copied verbatim and checked by review;
//  - the new decision (src/combat/station/station_cells_rules.h: Published, Count, OffCanvas) gives the same answers as the old
//    file's functions over the same inputs, every case of the table below;
//  - the constants both copies share are equal.
//
// The old file is included after the binding, at global scope, so its functions are defined here (its header is a plain include of
// the pure runtime/combat/station_cells.h). Its Log() call and its registration reach two edges, which this test defines itself
// below: they are never called by these checks, so the rows the old registration would install are not installed.
#include "runtime/combat/bindings/station_cells.cpp"
#include "combat/station/station_cells_rules.h"
#include "runtime/combat/station_cells.cpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>

// Test doubles for the two edges the old file reaches (its Log() and its registration). The old registration is not run by any test
// here; the definitions exist so the old file links into this test.
void Log(EchoVR::LogLevel level, const char* format, ...) {
  (void)level;
  (void)format;
}

namespace nevr_script_hooks {
void Register(const Hook* rows, std::size_t count) {
  (void)rows;
  (void)count;
}
}  // namespace nevr_script_hooks

namespace {

namespace old = nevr_combat::station_cells;
namespace rules = nevr_combat::station_cells_rules;
namespace targets = nevr_combat::station_cells_targets;
namespace binding = binding_station_cells;

constexpr std::size_t kRowCount = 2;
constexpr std::size_t kCountRow = 0;     // the count hook
constexpr std::size_t kPositionRow = 1;  // the position hook

constexpr std::size_t kCountsLen = 3;        // one count byte per gear type
constexpr std::uint8_t kPublishedFirst = 2;  // gear type 0's published count
constexpr std::uint8_t kUnpublished = 0;     // gear type 1: nothing published
constexpr std::uint8_t kPublishedThird = 5;  // gear type 2's published count
constexpr std::int32_t kTypeBelow = -1;
constexpr std::int32_t kTypeAbove = 3;  // one past the last gear type
constexpr std::int32_t kStock = 7;      // the game's own count for a grid
constexpr std::int32_t kMaxIcons = 12;  // the script's max_icons
constexpr std::int32_t kCellAtCount = 2;  // the cell at type 0's published count
constexpr std::int32_t kCellPastCount = 3;
constexpr std::int32_t kCellFarOut = 5;

// The bytes at `a` and `b` are the same: both present, the same length, the same content.
bool SameBytes(const std::uint8_t* a, std::size_t a_len, const std::uint8_t* b, std::size_t b_len) {
  return a != nullptr && b != nullptr && a_len == b_len && std::memcmp(a, b, a_len) == 0;
}

TEST(StationCellsBinding, TheRowCountIsTheOldRegistration) {
  EXPECT_EQ(std::size(binding::kRows), kRowCount);
}

TEST(StationCellsBinding, TheCountRowIsTheOldCountHook) {
  const auto& row = binding::kRows[kCountRow];
  EXPECT_EQ(row.script, old::kScript);
  EXPECT_EQ(row.rva, old::kCountRva);
  EXPECT_TRUE(SameBytes(row.expected, row.expected_len, old::kCountPrologue, sizeof old::kCountPrologue));
}

TEST(StationCellsBinding, ThePositionRowIsTheOldPositionHook) {
  const auto& row = binding::kRows[kPositionRow];
  EXPECT_EQ(row.script, old::kScript);
  EXPECT_EQ(row.rva, old::kPositionRva);
  EXPECT_TRUE(SameBytes(row.expected, row.expected_len, old::kPositionPrologue, sizeof old::kPositionPrologue));
}

TEST(StationCellsBinding, TheTargetsAreTheOldValues) {
  EXPECT_EQ(targets::kScript, old::kScript);
  EXPECT_EQ(targets::kCountRva, old::kCountRva);
  EXPECT_EQ(targets::kPositionRva, old::kPositionRva);
  EXPECT_EQ(targets::kThreadDataOffset, old::kThreadDataOffset);
  EXPECT_EQ(targets::kMaxIconsOffset, old::kMaxIconsOffset);
  EXPECT_TRUE(SameBytes(targets::kCountPrologue, sizeof targets::kCountPrologue, old::kCountPrologue, sizeof old::kCountPrologue));
  EXPECT_TRUE(SameBytes(targets::kPositionPrologue, sizeof targets::kPositionPrologue, old::kPositionPrologue,
                        sizeof old::kPositionPrologue));
}

TEST(StationCellsBinding, TheFarValueIsTheOldValue) {
  EXPECT_EQ(rules::kFar, old::kFar);
}

TEST(StationCellsBinding, PublishedGivesTheOldFunctionsAnswer) {
  volatile std::uint8_t counts[kCountsLen] = {kPublishedFirst, kUnpublished, kPublishedThird};
  for (const std::int32_t type : {kTypeBelow, 0, 1, 2, kTypeAbove}) {
    EXPECT_EQ(rules::Published(counts, type), old::Published(counts, type)) << "type " << type;
    EXPECT_EQ(rules::Published(nullptr, type), old::Published(nullptr, type)) << "type " << type << ", no counts";
  }
}

TEST(StationCellsBinding, CountGivesTheOldFunctionsAnswer) {
  volatile std::uint8_t counts[kCountsLen] = {kPublishedFirst, kUnpublished, kPublishedThird};
  for (const std::int32_t type : {kTypeBelow, 0, 1, 2, kTypeAbove}) {
    EXPECT_EQ(rules::Count(kStock, kMaxIcons, type, counts), old::Count(kStock, kMaxIcons, type, counts)) << "type " << type;
    EXPECT_EQ(rules::Count(kStock, kMaxIcons, type, nullptr), old::Count(kStock, kMaxIcons, type, nullptr))
        << "type " << type << ", no counts";
  }
}

TEST(StationCellsBinding, OffCanvasGivesTheOldFunctionsAnswer) {
  volatile std::uint8_t counts[kCountsLen] = {kPublishedFirst, kUnpublished, kPublishedThird};
  for (const std::int32_t type : {kTypeBelow, 0, 1, 2, kTypeAbove}) {
    for (const std::int32_t cell : {0, 1, kCellAtCount, kCellPastCount, kCellFarOut}) {
      EXPECT_EQ(rules::OffCanvas(type, cell, counts), old::OffCanvas(type, cell, counts)) << "type " << type << " cell " << cell;
      EXPECT_EQ(rules::OffCanvas(type, cell, nullptr), old::OffCanvas(type, cell, nullptr))
          << "type " << type << " cell " << cell << ", no counts";
    }
  }
}

}  // namespace
