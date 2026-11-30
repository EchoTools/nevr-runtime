// The DOT trigger script's eight stock-byte pins (src/combat/dot_field/dot_trigger_targets.h): the bytes of Cat's eight patch sites in the
// stock detonator script, which the copy must hold before any hook is installed (fix_dot_trigger.py:94-114 checks each one
// and refuses the whole copy on a mismatch). The literal bytes below are read from the stock detonator script itself,
// 190ed14fe3da5ed1.dll (sha256 9f2ea50b1fed927406d802308ea16de94135b8e21b20e3dca8385cdc0703c36e, the pin in
// src/cdn/combat_script_bundle.h), with `objdump -d` on its PE image (image base 0x180000000); the comment on each names the
// instruction. Header only: no Windows header is compiled, so this runs on the host (`just test-native-unit`).

#include <cstddef>
#include <cstdint>
#include <cstring>

#include <gtest/gtest.h>

#include "combat/dot_field/dot_trigger_rules.h"
#include "combat/dot_field/dot_trigger_targets.h"

namespace {

namespace dt = nevr_combat::dot_field::dot_trigger_targets;
namespace dr = nevr_combat::dot_field::dot_trigger;

constexpr unsigned kBitsPerByte = 8;
constexpr std::size_t kExpectedEventSites = 3;
constexpr std::size_t kExpectedNodeSites = 5;
constexpr std::size_t kExpectedPins = 8;
constexpr std::size_t kEventImmBytes = 8;
constexpr std::size_t kNodeSiteBytes = 6;
constexpr std::size_t kNodeSiteLastByte = kNodeSiteBytes - 1;
constexpr std::uint8_t kRet = 0xc3;

// The three event immediates, objdump: movabs at 18000ba9a, 18000bb22, 18000bbaa (the immediate is at rva+2).
constexpr std::uint32_t kRvaSpawnedRemote = 0xBA9A;
constexpr std::uint32_t kRvaDeposited = 0xBB22;
constexpr std::uint32_t kRvaTypeChanged = 0xBBAA;
constexpr std::uint64_t kEvSpawnedRemote = 0x0360ce7dfc51dd43ULL;
constexpr std::uint64_t kEvDeposited = 0x088725a83299f252ULL;
constexpr std::uint64_t kEvTypeChanged = 0x71b428190a37733eULL;
constexpr std::uint8_t kStockSpawnedRemote[kEventImmBytes] = {0x43, 0xdd, 0x51, 0xfc, 0x7d, 0xce, 0x60, 0x03};  // 48 b8 43dd51fc7dce6003
constexpr std::uint8_t kStockDeposited[kEventImmBytes] = {0x52, 0xf2, 0x99, 0x32, 0xa8, 0x25, 0x87, 0x08};     // 48 b8 52f29932a8258708
constexpr std::uint8_t kStockTypeChanged[kEventImmBytes] = {0x3e, 0x73, 0x37, 0x0a, 0x19, 0x28, 0xb4, 0x71};   // 48 b8 3e7337 0a1928b471

// The five node sites, objdump: mov $<stock next>,%eax; ret.
constexpr std::uint32_t kRvaOnSpawnedLocal = 0xC3C1;  // 18000c3c1
constexpr std::uint32_t kRvaAutorun = 0xCD59;         // 18000cd59
constexpr std::uint32_t kRvaServerState = 0xC658;     // 18000c658
constexpr std::uint32_t kRvaClientActivated = 0xC8F1; // 18000c8f1
constexpr std::uint32_t kRvaClientExploded = 0xC927;  // 18000c927
constexpr std::uint32_t kNextOnSpawnedLocal = 0x70415af5;
constexpr std::uint32_t kNextAutorun = 0x7fd4b29c;
constexpr std::uint32_t kNextServerState = 0x6521d5a6;
constexpr std::uint32_t kNextClientActivated = 0xac4df5ec;
constexpr std::uint32_t kNextClientExploded = 0xcabf6a85;
constexpr std::uint8_t kStockOnSpawnedLocal[kNodeSiteBytes] = {0xb8, 0xf5, 0x5a, 0x41, 0x70, 0xc3};
constexpr std::uint8_t kStockAutorun[kNodeSiteBytes] = {0xb8, 0x9c, 0xb2, 0xd4, 0x7f, 0xc3};
constexpr std::uint8_t kStockServerState[kNodeSiteBytes] = {0xb8, 0xa6, 0xd5, 0x21, 0x65, 0xc3};
constexpr std::uint8_t kStockClientActivated[kNodeSiteBytes] = {0xb8, 0xec, 0xf5, 0x4d, 0xac, 0xc3};
constexpr std::uint8_t kStockClientExploded[kNodeSiteBytes] = {0xb8, 0x85, 0x6a, 0xbf, 0xca, 0xc3};

// Little-endian bytes to an integer, the width N.
template <std::size_t N>
std::uint64_t LittleEndian(const std::uint8_t* b) {
  std::uint64_t v = 0;
  for (std::size_t i = N; i-- > 0;) v = (v << kBitsPerByte) | b[i];
  return v;
}

TEST(DotTriggerSites, ThereAreEightPinsThreeEventSitesAndFiveNodeSites) {
  EXPECT_EQ(dt::kEventSiteCount, kExpectedEventSites);
  EXPECT_EQ(dt::kNodeSiteCount, kExpectedNodeSites);
  EXPECT_EQ(dt::kSitePinCount, kExpectedPins);
}

TEST(DotTriggerSites, EventSitesHoldTheStockImmediatesOfTheThreeEvents) {
  EXPECT_EQ(dt::kEventSiteRva[0], kRvaSpawnedRemote) << "delegate_onspawnedremote";
  EXPECT_EQ(0, std::memcmp(dt::kEventSiteBytes[0], kStockSpawnedRemote, sizeof kStockSpawnedRemote));
  EXPECT_EQ(dt::kEventSiteRva[1], kRvaDeposited) << "delegate_ondeposited";
  EXPECT_EQ(0, std::memcmp(dt::kEventSiteBytes[1], kStockDeposited, sizeof kStockDeposited));
  EXPECT_EQ(dt::kEventSiteRva[2], kRvaTypeChanged) << "delegate_ontypechanged";
  EXPECT_EQ(0, std::memcmp(dt::kEventSiteBytes[2], kStockTypeChanged, sizeof kStockTypeChanged));
}

TEST(DotTriggerSites, TheEventImmediatesAreTheEventsTheDispatcherIsGivenNoEventFor) {
  EXPECT_EQ(dr::kOnSpawnedRemote, kEvSpawnedRemote);
  EXPECT_EQ(dr::kOnDeposited, kEvDeposited);
  EXPECT_EQ(dr::kOnTypeChanged, kEvTypeChanged);
  EXPECT_EQ(LittleEndian<kEventImmBytes>(dt::kEventSiteBytes[0]), kEvSpawnedRemote);
  EXPECT_EQ(LittleEndian<kEventImmBytes>(dt::kEventSiteBytes[1]), kEvDeposited);
  EXPECT_EQ(LittleEndian<kEventImmBytes>(dt::kEventSiteBytes[2]), kEvTypeChanged);
}

TEST(DotTriggerSites, TheImmediateFollowsTheTwoByteMovabsOpcode) {
  // objdump: 48 b8 is `movabs $imm64,%rax` (REX.W, opcode B8), so the imm64 starts two bytes after the instruction.
  constexpr std::uint32_t kMovabsOpcodeBytes = 2;
  EXPECT_EQ(dt::kMovabsImmOffset, kMovabsOpcodeBytes);
}

TEST(DotTriggerSites, TheEventImmediatesSitInsideTheDispatcher) {
  for (std::size_t i = 0; i < dt::kEventSiteCount; ++i) {
    const std::uint32_t imm = dt::kEventSiteRva[i] + dt::kMovabsImmOffset;
    EXPECT_GE(dt::kEventSiteRva[i], dt::kDispatchRva) << "site " << i;
    EXPECT_LT(imm + sizeof dt::kEventSiteBytes[i] - 1, dt::kNextNodeRva) << "site " << i << " ends past the dispatcher";
  }
}

TEST(DotTriggerSites, NodeSitesHoldTheStockMovEaxRetOfEachRewire) {
  EXPECT_EQ(dt::kNodeSiteRva[0], kRvaOnSpawnedLocal) << "onspawnedlocal";
  EXPECT_EQ(0, std::memcmp(dt::kNodeSiteBytes[0], kStockOnSpawnedLocal, sizeof kStockOnSpawnedLocal));
  EXPECT_EQ(dt::kNodeSiteRva[1], kRvaAutorun) << "autorun";
  EXPECT_EQ(0, std::memcmp(dt::kNodeSiteBytes[1], kStockAutorun, sizeof kStockAutorun));
  EXPECT_EQ(dt::kNodeSiteRva[2], kRvaServerState) << "server onstatechanged";
  EXPECT_EQ(0, std::memcmp(dt::kNodeSiteBytes[2], kStockServerState, sizeof kStockServerState));
  EXPECT_EQ(dt::kNodeSiteRva[3], kRvaClientActivated) << "client onstatechanged, activated";
  EXPECT_EQ(0, std::memcmp(dt::kNodeSiteBytes[3], kStockClientActivated, sizeof kStockClientActivated));
  EXPECT_EQ(dt::kNodeSiteRva[4], kRvaClientExploded) << "client onstatechanged, Exploded";
  EXPECT_EQ(0, std::memcmp(dt::kNodeSiteBytes[4], kStockClientExploded, sizeof kStockClientExploded));
}

TEST(DotTriggerSites, TheNodeImmediatesAreTheStockNextNodesCatRewires) {
  constexpr std::size_t kImmOffset = 1;  // after the mov's opcode
  constexpr std::size_t kImmBytes = 4;
  EXPECT_EQ(LittleEndian<kImmBytes>(dt::kNodeSiteBytes[0] + kImmOffset), kNextOnSpawnedLocal);
  EXPECT_EQ(LittleEndian<kImmBytes>(dt::kNodeSiteBytes[1] + kImmOffset), kNextAutorun);
  EXPECT_EQ(LittleEndian<kImmBytes>(dt::kNodeSiteBytes[2] + kImmOffset), kNextServerState);
  EXPECT_EQ(LittleEndian<kImmBytes>(dt::kNodeSiteBytes[3] + kImmOffset), kNextClientActivated);
  EXPECT_EQ(LittleEndian<kImmBytes>(dt::kNodeSiteBytes[4] + kImmOffset), kNextClientExploded);
  EXPECT_EQ(dt::kNodeSiteBytes[0][kNodeSiteLastByte], kRet) << "each site ends in ret";
}

TEST(DotTriggerSites, TheNodeSitesSitInsideResolveNextNode) {
  for (std::size_t i = 0; i < dt::kNodeSiteCount; ++i) {
    EXPECT_GE(dt::kNodeSiteRva[i], dt::kNextNodeRva) << "site " << i;
    EXPECT_LT(dt::kNodeSiteRva[i] + sizeof dt::kNodeSiteBytes[i] - 1, dt::kNextNodeEndRva) << "site " << i;
  }
}

}  // namespace
