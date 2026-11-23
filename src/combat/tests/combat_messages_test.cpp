// Tests for combat/combat_messages.h: each of the fifteen ids equals the literal hex of docs/adr/0050-combat-message-schema.md
// section 4 (recomputed for this test with the repository's Go hash, tools/internal/csymbol, not with the C++ hash under test),
// the fifteen are distinct, none is a type the host reserves, and every constant is a compile-time value.
#include "combat/combat_messages.h"

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>

#include "nevr/symbol_hash.h"

namespace nc = nevr_combat;

namespace {

// The ADR's ids, one literal each.
constexpr std::uint64_t kItemUseHex = 0x901a325648d9e307ULL;
constexpr std::uint64_t kVeilHex = 0xc20415287cb531f8ULL;
constexpr std::uint64_t kPointHex = 0x287dd9a66033b320ULL;
constexpr std::uint64_t kTeleportHex = 0x8d0b3b5e67c3e216ULL;
constexpr std::uint64_t kOverchargeHex = 0x4dc76acdb0cd3281ULL;
constexpr std::uint64_t kDroneKilledHex = 0x183e8372dfe2e8beULL;
constexpr std::uint64_t kMedigunBeamHex = 0xb18c5cafeb0d9eb9ULL;
constexpr std::uint64_t kMedigunStateHex = 0xd5200f5b944bddefULL;
constexpr std::uint64_t kRulesAskHex = 0x908a2fa7953c8a85ULL;
constexpr std::uint64_t kMapAskHex = 0x15a7a0fd4fc56f13ULL;
constexpr std::uint64_t kRulesHex = 0x287dd9a47a36b827ULL;
constexpr std::uint64_t kMapSwitchHex = 0x17b66ee6ea9eab66ULL;
constexpr std::uint64_t kOverchargeUseHex = 0xca2d2426e40a287fULL;
constexpr std::uint64_t kOverchargeLinkHex = 0x5b85e5a2088ca66fULL;
constexpr std::uint64_t kOverchargeUnlinkHex = 0x4d8806230b155c81ULL;

// The types the host keeps for its own messages: kCapabilitiesType, kPingType and kPongType of
// src/runtime/compat/peer_message_rules.h, whose PeerDispatch::Register answers kReservedType for them
// (src/runtime/compat/peer_dispatch_rules.h). That header needs the host's protobuf and JSON libraries, which a core test does
// not link, so the values are written here as literals (recomputed with the Go hash) and each is tied below to the name the
// host hashes it from; a host that renamed one would leave the literal naming a type no longer reserved, and the review of
// that change finds this comment.
constexpr std::uint64_t kReservedCapabilitiesHex = 0x968120b27659e86dULL;
constexpr std::uint64_t kReservedPingHex = 0xfd87bc91a26ade85ULL;
constexpr std::uint64_t kReservedPongHex = 0xfd87bc91a26cde85ULL;
static_assert(EchoVR::CSymbol64Hash("nevr_peer_capabilities") == kReservedCapabilitiesHex);
static_assert(EchoVR::CSymbol64Hash("nevr_peer_ping") == kReservedPingHex);
static_assert(EchoVR::CSymbol64Hash("nevr_peer_pong") == kReservedPongHex);

// The ids are compile-time values, so a table, a switch or a dispatch key can use them.
static_assert(nc::kItemUseType == kItemUseHex);
static_assert(nc::kRulesType == kRulesHex);

struct Row {
  const char* name;
  std::uint64_t actual;
  std::uint64_t expected;
};

constexpr std::size_t kMessageCount = 15;

constexpr std::array<Row, kMessageCount> kRows{{
    {"nevr_combat_item_use", nc::kItemUseType, kItemUseHex},
    {"nevr_combat_veil", nc::kVeilType, kVeilHex},
    {"nevr_combat_point", nc::kPointType, kPointHex},
    {"nevr_combat_teleport", nc::kTeleportType, kTeleportHex},
    {"nevr_combat_overcharge", nc::kOverchargeType, kOverchargeHex},
    {"nevr_combat_drone_killed", nc::kDroneKilledType, kDroneKilledHex},
    {"nevr_combat_medigun_beam", nc::kMedigunBeamType, kMedigunBeamHex},
    {"nevr_combat_medigun_state", nc::kMedigunStateType, kMedigunStateHex},
    {"nevr_combat_rules_ask", nc::kRulesAskType, kRulesAskHex},
    {"nevr_combat_map_ask", nc::kMapAskType, kMapAskHex},
    {"nevr_combat_rules", nc::kRulesType, kRulesHex},
    {"nevr_combat_map_switch", nc::kMapSwitchType, kMapSwitchHex},
    {"nevr_combat_overcharge_use", nc::kOverchargeUseType, kOverchargeUseHex},
    {"nevr_combat_overcharge_link", nc::kOverchargeLinkType, kOverchargeLinkHex},
    {"nevr_combat_overcharge_unlink", nc::kOverchargeUnlinkType, kOverchargeUnlinkHex},
}};

TEST(CombatMessages, EachIdIsTheLiteralOfTheAdr) {
  for (const Row& row : kRows) {
    EXPECT_EQ(row.actual, row.expected) << row.name;
  }
}

TEST(CombatMessages, TheFifteenAreDistinct) {
  for (std::size_t i = 0; i < kRows.size(); ++i) {
    for (std::size_t j = i + 1; j < kRows.size(); ++j) {
      EXPECT_NE(kRows[i].actual, kRows[j].actual) << kRows[i].name << " and " << kRows[j].name;
    }
  }
}

TEST(CombatMessages, NoneIsAHostReservedType) {
  for (const Row& row : kRows) {
    EXPECT_NE(row.actual, kReservedCapabilitiesHex) << row.name;
    EXPECT_NE(row.actual, kReservedPingHex) << row.name;
    EXPECT_NE(row.actual, kReservedPongHex) << row.name;
  }
}

TEST(CombatMessages, EachIsTheHashOfItsName) {
  for (const Row& row : kRows) {
    EXPECT_EQ(EchoVR::CSymbol64Hash(row.name), row.expected) << row.name;
  }
}

}  // namespace
