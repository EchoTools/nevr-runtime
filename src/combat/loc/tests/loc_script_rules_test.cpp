// Tests for the translocator's pure rules (src/combat/loc/loc_script_rules.h, #2242 H-LOC): the token gate, the teleport node's
// first-run gate, the dispatch decision, and the pinned stock values (the script, the RVAs, the bytes the hooks replace, the EC
// cells, the node fields and the burst). Every rule takes values, so the cases run on numbers and touch no OS call and no hook. The
// binding's rows are tested in loc_script_binding_test.cpp.

#include "combat/loc/loc_script_rules.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <cstring>

namespace rules = nevr_combat::loc_script_rules;

namespace {

// The values the cases use, named so each literal says what it is.
constexpr std::uint64_t kExpiry = 1000;        // the token's expiry, interrupt time (100 ns)
constexpr std::uint64_t kBeforeExpiry = 999;   // one unit before the expiry: still held
constexpr std::uint64_t kAfterExpiry = 1001;   // one unit after it: not held
constexpr std::uint64_t kEarly = 0;            // a clock before any expiry
constexpr std::int32_t kNoTokens = 0;          // no token held
constexpr std::int32_t kNegativeCount = -1;    // a count below zero is not a token
constexpr std::int32_t kOneToken = 1;          // one token held
constexpr std::int32_t kTwoTokens = 2;         // two tokens held
constexpr std::uint64_t kStateFirstRun = 0;    // the teleport node's state on its first run
constexpr std::uint64_t kStateRan = 1;         // the state after the node has run

// The stock values, as loc_script_rules.h names their sources: the script, the RVAs, the bytes the hooks are written against, the
// EC page's LOC cells, the node fields and the burst.
constexpr std::uint8_t kStockTeleportBytes[] = {0x4c, 0x8b, 0xdc, 0x49, 0x89, 0x5b, 0x08, 0x57};
constexpr std::uint8_t kStockDispatchBytes[] = {0x48, 0x8b, 0x41, 0x10, 0xba, 0x35, 0xee, 0x39, 0xe0};
constexpr std::uint64_t kExpectedScript = 0x9398a165c004a9c0ULL;
constexpr std::uint32_t kExpectedTeleportRva = 0x7040;
constexpr std::uint32_t kExpectedDispatchRva = 0x5910;
constexpr std::uint32_t kExpectedTokenRva = 0x2104D20;
constexpr std::uint32_t kExpectedCounterRva = 0x2104D40;
constexpr std::uint32_t kExpectedTokenCount = 0x00;
constexpr std::uint32_t kExpectedTokenExpiry = 0x08;
constexpr std::uint32_t kExpectedTokenShown = 0x10;
constexpr std::uint32_t kExpectedNodeState = 0x18;
constexpr std::uint32_t kExpectedNodeDisabled = 0xDB;
constexpr std::uint64_t kExpectedLocAsset = 0x4CE12AE42C1B6269ULL;
constexpr float kExpectedScale = 2.0f;
constexpr float kExpectedLife = 2.5f;
constexpr float kExpectedDuration = 2.5f;
constexpr std::uint32_t kExpectedLocSoundEvent = 2819690668U;  // LOC_EVENT (veil_sound.py): FNV-1 of "play_echocombat_translocate"

}  // namespace

TEST(LocScriptRulesToken, HeldBeforeTheExpiryAndRefusedAtOrAfterIt) {
    EXPECT_TRUE(rules::TokenHeld(kOneToken, kExpiry, kBeforeExpiry));
    EXPECT_FALSE(rules::TokenHeld(kOneToken, kExpiry, kExpiry));
    EXPECT_FALSE(rules::TokenHeld(kOneToken, kExpiry, kAfterExpiry));
}

TEST(LocScriptRulesToken, NoTokenAndANegativeCountAreNotHeld) {
    EXPECT_FALSE(rules::TokenHeld(kNoTokens, kExpiry, kEarly));
    EXPECT_FALSE(rules::TokenHeld(kNegativeCount, kExpiry, kEarly));
}

TEST(LocScriptRulesToken, TwoTokensAreHeld) { EXPECT_TRUE(rules::TokenHeld(kTwoTokens, kExpiry, kEarly)); }

TEST(LocScriptRulesTeleport, DueOnlyOnTheFirstRunOfAnEnabledNode) {
    EXPECT_TRUE(rules::TeleportEffectDue(true, kStateFirstRun));
    EXPECT_FALSE(rules::TeleportEffectDue(true, kStateRan));
    EXPECT_FALSE(rules::TeleportEffectDue(false, kStateFirstRun));
    EXPECT_FALSE(rules::TeleportEffectDue(false, kStateRan));
}

TEST(LocScriptRulesDispatch, RunsOnlyWithATokenAndADetonator) {
    EXPECT_TRUE(rules::DispatchEffectDue(true, true));
    EXPECT_FALSE(rules::DispatchEffectDue(true, false));
    EXPECT_FALSE(rules::DispatchEffectDue(false, true));
    EXPECT_FALSE(rules::DispatchEffectDue(false, false));
}

// A change to either set is a change to the stock script, and must be reviewed against its disassembly.
TEST(LocScriptRulesPins, StockBytesAreTheOnesTheHooksReplace) {
    ASSERT_EQ(sizeof rules::kTeleportBytes, sizeof kStockTeleportBytes);
    EXPECT_EQ(std::memcmp(rules::kTeleportBytes, kStockTeleportBytes, sizeof kStockTeleportBytes), 0);
    ASSERT_EQ(sizeof rules::kDispatchBytes, sizeof kStockDispatchBytes);
    EXPECT_EQ(std::memcmp(rules::kDispatchBytes, kStockDispatchBytes, sizeof kStockDispatchBytes), 0);
}

TEST(LocScriptRulesPins, CellsNodeFieldsAndBurstAreTheStockOnes) {
    EXPECT_EQ(rules::kScript, kExpectedScript);
    EXPECT_EQ(rules::kTeleportRva, kExpectedTeleportRva);
    EXPECT_EQ(rules::kDispatchRva, kExpectedDispatchRva);
    EXPECT_EQ(rules::kTokenRva, kExpectedTokenRva);
    EXPECT_EQ(rules::kCounterRva, kExpectedCounterRva);
    EXPECT_EQ(rules::kTokenCount, kExpectedTokenCount);
    EXPECT_EQ(rules::kTokenExpiry, kExpectedTokenExpiry);
    EXPECT_EQ(rules::kTokenShown, kExpectedTokenShown);
    EXPECT_EQ(rules::kNodeState, kExpectedNodeState);
    EXPECT_EQ(rules::kNodeDisabled, kExpectedNodeDisabled);
    EXPECT_EQ(rules::kLocSpawn.asset, kExpectedLocAsset);
    EXPECT_EQ(rules::kLocSpawn.scale, kExpectedScale);
    EXPECT_EQ(rules::kLocSpawn.life, kExpectedLife);
    EXPECT_EQ(rules::kLocSpawn.duration, kExpectedDuration);
}

// The teleport's sound event is Cat's LOC_EVENT: the value the port plays, so a change to it is a change to what the pack must
// carry.
TEST(LocScriptRulesPins, TheTeleportSoundEventIsCatsLocEvent) {
    EXPECT_EQ(rules::kLocSoundEvent, kExpectedLocSoundEvent);
}
