// The announcer callouts' seven lines (runtime/combat/announcer_callouts.h, #2242) against the announcer script's own event
// checks. The immediates below are read from the shipped script's disassembly, bin/win10/scripts/7c10e713aec2f12b.dll
// (sha256 952fa974b37cdb35...), where each event handler check is a `movabs rax, <event>` followed by a compare of the event
// with rax. The script's per-function export has no body for the handler at 0x180004b30, so the list is the shipped
// disassembly's, not the export's. The test needs no Windows header and calls no Windows function.

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <iterator>

#include "runtime/combat/announcer_callouts.h"

namespace announcer = nevr_combat::announcer;

namespace {

// The handler's first check: `movabs rax` at 0x180004b3a, compared with [rdx] at 0x180004b4a (the event is in rdx).
constexpr std::uint64_t kFirstCheckEvent = 0x19922d9df5e78395ULL;

// The nineteen checks that follow, in address order: each is `movabs rax` then `cmp [rbx], rax` at the address after it.
// Index 0 is the first check, so index 1 is the second check at 0x180004b8b.
constexpr std::uint64_t kStockChecks[] = {
    kFirstCheckEvent,
    0xfab7910180661e12ULL,  // 0x180004b8b: evt_vo_hra_equip_ability_sensor (kAbilitySensor in the mingw test)
    0xb7e12dfaa04f6828ULL,  // 0x180004bdf
    0x2c3f042b1463f54aULL,  // 0x180004c33: the PULSAR listener (node 0x72657a17, busy count at counters +0x0c)
    0x438791e81cd73f9bULL,  // 0x180004c87
    0xb7e12dfbaa467139ULL,  // 0x180004cdb
    0x43878ee618d22f82ULL,  // 0x180004d2f
    0xf834fd1a7760c5f8ULL,  // 0x180004d83
    0xb7e12deaab417432ULL,  // 0x180004dd7: the chain listener (node 0x9b7c22fb, busy count at counters +0x20)
    0xfab795168f7c0508ULL,  // 0x180004e2b
    0xc6013a370366fc13ULL,  // 0x180004e7f
    0xca583ac946ce565eULL,  // 0x180004ed3
    0xf22555fd1148a6beULL,  // 0x180004f27
    0x9868789d4ead65f0ULL,  // 0x180004f7b
    0xfab7910c87701d04ULL,  // 0x180004fcf
    0x2e9b0a11d4ef9170ULL,  // 0x180005023
    0x98333a36b28f3d0eULL,  // 0x180005077
    0xf834fd1a7765d2efULL,  // 0x1800050cb
    0xdc0d44c3eacd0ec4ULL,  // 0x18000511f
    0x2c3c1b390662fc4cULL,  // 0x180005173
};

constexpr std::size_t kStockCheckCount = std::size(kStockChecks);
constexpr std::size_t kChainCheckIndex = 8;           // 0x180004dd7
constexpr std::size_t kPulsarCheckIndex = 3;          // 0x180004c33
constexpr std::size_t kFirstLineWithoutListener = 0;  // translocator
constexpr std::size_t kLinesWithoutListener = announcer::kAddedNames;  // the first six lines
constexpr std::size_t kBlazarLine = announcer::kLineCount - 1;         // blazar is the last line
// The PULSAR listener's own event (0x180004c33), node and busy count (0x180004c4c, 0x180004c46).
constexpr std::uint64_t kStockPulsarListenerEvent = 0x2c3f042b1463f54aULL;
constexpr std::uint32_t kStockPulsarNode = 0x72657A17u;
constexpr std::uint32_t kStockPulsarCounterAt = 0x0Cu;
// The stock Wwise ids the script writes: PULSAR's at 0x180003b2b (mov dword [rbp-0x11], imm32), the chain node's at 0x1800040db.
constexpr std::uint32_t kStockPulsarWrite = 0x18A0F124u;
constexpr std::uint32_t kStockChainWrite = 0x5E486409u;
constexpr const char* kPulsarWwiseName = "vo_hra_gun_equip_pulsar";
constexpr const char* kBlazarWwiseName = "vo_hra_gun_equip_blazar";

bool IsStockCheck(std::uint64_t event) {
  for (std::uint64_t check : kStockChecks) {
    if (check == event) return true;
  }
  return false;
}

bool IsOurs(std::uint64_t event) {
  for (const announcer::Line& line : announcer::kLines) {
    if (line.game_event == event) return true;
  }
  return false;
}

}  // namespace

TEST(AnnouncerStockListeners, TheHandlerChecksTwentyEventsAndTheCountMatchesTheHeader) {
  EXPECT_EQ(kStockCheckCount, announcer::kGameEventCount);
}

TEST(AnnouncerStockListeners, TheChainCheckIsBlazarsLineAndNoOtherCheckIsOurs) {
  EXPECT_EQ(kStockChecks[kChainCheckIndex], announcer::kLines[kBlazarLine].game_event);
  // every other stock check is not one of the seven lines, so the chain line is the only one the script listens for
  int ours = 0;
  for (std::uint64_t check : kStockChecks) {
    for (const announcer::Line& line : announcer::kLines) ours += check == line.game_event ? 1 : 0;
  }
  EXPECT_EQ(ours, 1);
}

TEST(AnnouncerStockListeners, TheSixLinesWithNoStockListenerAreNotChecked) {
  for (std::size_t i = kFirstLineWithoutListener; i < kFirstLineWithoutListener + kLinesWithoutListener; ++i) {
    EXPECT_FALSE(IsStockCheck(announcer::kLines[i].game_event)) << announcer::kLines[i].name;
  }
}

TEST(AnnouncerStockListeners, TheFirstCheckIsNotOneOfOurs) {
  // the handler's hook runs our checks before the stock checks, so this holds only if the first stock check is not a line
  for (const announcer::Line& line : announcer::kLines) EXPECT_NE(kFirstCheckEvent, line.game_event) << line.name;
}

TEST(AnnouncerStockListeners, ThePulsarCheckIsTheStockPulsarListenerAndNotOneOfOurs) {
  // 0x180004c33 compares the event with 0x2c3f042b1463f54a and starts node 0x72657a17 (edx at 0x180004c4c), whose busy count is
  // at counters +0x0c (`cmp dword [rax+0xc], 1` at 0x180004c46): the same node and counter the announcer hook uses.
  EXPECT_EQ(kStockChecks[kPulsarCheckIndex], kStockPulsarListenerEvent);
  EXPECT_FALSE(IsOurs(kStockPulsarListenerEvent));
  EXPECT_EQ(announcer::kPulsarNode, kStockPulsarNode);
  EXPECT_EQ(announcer::kPulsarCounter, kStockPulsarCounterAt);
}

TEST(AnnouncerStockListeners, TheSevenLinesAreDistinct) {
  for (std::size_t i = 0; i < announcer::kLineCount; ++i) {
    for (std::size_t j = i + 1; j < announcer::kLineCount; ++j) {
      EXPECT_NE(announcer::kLines[i].game_event, announcer::kLines[j].game_event) << announcer::kLines[i].name;
      EXPECT_NE(announcer::kLines[i].wwise, announcer::kLines[j].wwise) << announcer::kLines[i].name;
    }
  }
}

TEST(AnnouncerStockWwise, PulsarAndBlazarIdsAreTheStockWrites) {
  EXPECT_EQ(announcer::Fnv1(kPulsarWwiseName), kStockPulsarWrite);
  EXPECT_EQ(announcer::kPulsarEvent, kStockPulsarWrite);
  EXPECT_EQ(announcer::Fnv1(kBlazarWwiseName), kStockChainWrite);
  EXPECT_EQ(announcer::kLines[kBlazarLine].wwise, kStockChainWrite);
}
