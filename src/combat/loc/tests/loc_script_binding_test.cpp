// NEVR-NATIVE-UNIT-EXCLUDED: a Windows-only binding test (runtime/combat/bindings/loc_script.cpp includes <windows.h>) that runs under Wine (just test-auth-unit), so the host compile stops at the missing windows.h
// Tests for the PC binding of the translocator (src/runtime/combat/bindings/loc_script.cpp, #2242 H-LOC). The binding includes the
// pure rules (src/combat/loc/loc_script_rules.h) and the game-facing edge. The test checks the binding's two rows against the old
// file (runtime/combat/loc_script.h) byte for byte, and runs the token claim on buffers with a stand-in detonator. The stand-ins
// below replace the runtime's drone_script functions, which this test does not link. Nothing here installs a hook or calls a
// detour: the detours are checked by identity, not run.

#include "runtime/combat/bindings/loc_script.cpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

#include "runtime/combat/loc_script.h"

namespace loc = nevr_combat::loc_script;
namespace binding = nevr_combat::loc_script_binding;
namespace rules = nevr_combat::loc_script_rules;

// Stand-ins for the runtime's drone_script functions the edge calls. Each keeps its own counters, and the detonator the lookup
// returns is set by the case.
namespace nevr_combat::drone_script {
const std::uint8_t* g_stand_in_detonator = nullptr;
int g_detonator_lookups = 0;
int g_spawns = 0;
bool ContextEnabled(const std::uint8_t* ctx) { return ctx[kCtxDisabled] == 0; }
const std::uint8_t* DetonatorFor(const void* ctx) {
    static_cast<void>(ctx);
    ++g_detonator_lookups;
    return g_stand_in_detonator;
}
void SpawnEffect(void* ctx, const SpawnSpec& spec) {
    static_cast<void>(ctx);
    static_cast<void>(spec);
    ++g_spawns;
}
}  // namespace nevr_combat::drone_script

namespace {

// The values the cases use, named so each literal says what it is.
constexpr std::size_t kRowCount = 2;             // the teleport row and the dispatch row
constexpr std::size_t kTokenBytes = 0x20;        // the token block the cases write into
constexpr std::size_t kNodeBytes = 0x100;        // a node context: state at +0x18, disabled at +0xDB
constexpr std::int32_t kNoTokens = 0;            // no token held
constexpr std::int32_t kOneToken = 1;            // one token held
constexpr std::int32_t kTwoTokens = 2;           // two tokens held
constexpr std::int32_t kNoShown = 0;             // the shown count before a token is taken
constexpr std::int32_t kShownAfterOne = 1;       // after one token is taken
constexpr std::int32_t kShownAfterTwo = 2;       // after two
constexpr std::uint64_t kExpiry = 1000;          // the token's expiry, interrupt time (100 ns)
constexpr std::uint64_t kEarly = 0;              // a clock before any expiry
constexpr std::uint64_t kAtExpiry = 1000;        // at the expiry: not held

std::int32_t I32(const std::uint8_t* at) {
    std::int32_t v = 0;
    std::memcpy(&v, at, sizeof v);
    return v;
}
void Put32(std::uint8_t* at, std::int32_t v) { std::memcpy(at, &v, sizeof v); }
void Put64(std::uint8_t* at, std::uint64_t v) { std::memcpy(at, &v, sizeof v); }

// A token block with `count` tokens, `expiry` and nothing shown.
std::vector<std::uint8_t> Token(std::int32_t count, std::uint64_t expiry) {
    std::vector<std::uint8_t> token(kTokenBytes, 0);
    Put32(token.data() + loc::kTokenCount, count);
    Put64(token.data() + loc::kTokenExpiry, expiry);
    return token;
}

// A node context, enabled, its state zero.
std::vector<std::uint8_t> Node() {
    std::vector<std::uint8_t> node(kNodeBytes, 0);
    Put64(node.data() + loc::kNodeState, 0);
    return node;
}

class LocScriptBindingClaim : public ::testing::Test {
 protected:
    void SetUp() override {
        nevr_combat::drone_script::g_stand_in_detonator = nullptr;
        nevr_combat::drone_script::g_detonator_lookups = 0;
        nevr_combat::drone_script::g_spawns = 0;
    }
    void TearDown() override { nevr_combat::drone_script::g_stand_in_detonator = nullptr; }

    std::uint8_t detonator = 0;  // a non-null stand-in for the loaded detonator's base
};

}  // namespace

TEST(LocScriptBindingRows, TheTwoRowsAreTheOldFilesRowsByteForByte) {
    const auto rows = binding::Rows();
    ASSERT_EQ(rows.size(), kRowCount);

    EXPECT_EQ(rows[0].script, loc::kScript);
    EXPECT_EQ(rows[0].rva, loc::kTeleportRva);
    ASSERT_EQ(rows[0].expected_len, sizeof loc::kTeleportBytes);
    EXPECT_EQ(std::memcmp(rows[0].expected, loc::kTeleportBytes, rows[0].expected_len), 0);
    EXPECT_EQ(rows[0].detour, reinterpret_cast<void*>(&binding::TeleportHook));
    EXPECT_EQ(rows[0].original, reinterpret_cast<void**>(&binding::g_teleport));
    EXPECT_NE(rows[0].name, nullptr);

    EXPECT_EQ(rows[1].script, loc::kScript);
    EXPECT_EQ(rows[1].rva, loc::kDispatchRva);
    ASSERT_EQ(rows[1].expected_len, sizeof loc::kDispatchBytes);
    EXPECT_EQ(std::memcmp(rows[1].expected, loc::kDispatchBytes, rows[1].expected_len), 0);
    EXPECT_EQ(rows[1].detour, reinterpret_cast<void*>(&binding::DispatchHook));
    EXPECT_EQ(rows[1].original, reinterpret_cast<void**>(&binding::g_dispatch));
    EXPECT_NE(rows[1].name, nullptr);
}

TEST(LocScriptBindingCells, RulesCellsNodeFieldsAndBurstAreTheOldFilesOnes) {
    EXPECT_EQ(rules::kTokenRva, loc::kTokenRva);
    EXPECT_EQ(rules::kCounterRva, loc::kCounterRva);
    EXPECT_EQ(rules::kTokenCount, loc::kTokenCount);
    EXPECT_EQ(rules::kTokenExpiry, loc::kTokenExpiry);
    EXPECT_EQ(rules::kTokenShown, loc::kTokenShown);
    EXPECT_EQ(rules::kNodeState, loc::kNodeState);
    EXPECT_EQ(rules::kNodeDisabled, loc::kNodeDisabled);
    EXPECT_EQ(rules::kLocSpawn.asset, loc::kLocSpawn.asset);
    EXPECT_EQ(rules::kLocSpawn.life, loc::kLocSpawn.life);
    EXPECT_EQ(rules::kLocSpawn.scale, loc::kLocSpawn.scale);
    EXPECT_EQ(rules::kLocSpawn.duration, loc::kLocSpawn.duration);
}

TEST_F(LocScriptBindingClaim, ClaimsWhenATokenAndAPinnedDetonatorAreThere) {
    nevr_combat::drone_script::g_stand_in_detonator = &detonator;
    auto token = Token(kOneToken, kExpiry);
    auto node = Node();
    EXPECT_TRUE(binding::ClaimEffect(node.data(), token.data(), kEarly));
    EXPECT_EQ(I32(token.data() + loc::kTokenCount), kNoTokens);
    EXPECT_EQ(I32(token.data() + loc::kTokenShown), kShownAfterOne);
}

TEST_F(LocScriptBindingClaim, RefusesWithoutADetonatorAndKeepsTheToken) {
    auto token = Token(kOneToken, kExpiry);
    auto node = Node();
    EXPECT_FALSE(binding::ClaimEffect(node.data(), token.data(), kEarly));
    EXPECT_EQ(I32(token.data() + loc::kTokenCount), kOneToken);
    EXPECT_EQ(I32(token.data() + loc::kTokenShown), kNoShown);
    EXPECT_EQ(nevr_combat::drone_script::g_detonator_lookups, 1);
}

TEST_F(LocScriptBindingClaim, NoDetonatorLookupWhenNoTokenIsHeld) {
    nevr_combat::drone_script::g_stand_in_detonator = &detonator;
    auto token = Token(kNoTokens, kExpiry);
    auto node = Node();
    EXPECT_FALSE(binding::ClaimEffect(node.data(), token.data(), kEarly));
    EXPECT_EQ(nevr_combat::drone_script::g_detonator_lookups, 0);
}

TEST_F(LocScriptBindingClaim, RefusesAnExpiredTokenWithoutALookup) {
    nevr_combat::drone_script::g_stand_in_detonator = &detonator;
    auto token = Token(kOneToken, kExpiry);
    auto node = Node();
    EXPECT_FALSE(binding::ClaimEffect(node.data(), token.data(), kAtExpiry));
    EXPECT_EQ(I32(token.data() + loc::kTokenCount), kOneToken);
    EXPECT_EQ(nevr_combat::drone_script::g_detonator_lookups, 0);
}

TEST_F(LocScriptBindingClaim, TwoTokensTakeTwoEffectsThenNone) {
    nevr_combat::drone_script::g_stand_in_detonator = &detonator;
    auto token = Token(kTwoTokens, kExpiry);
    auto node = Node();
    EXPECT_TRUE(binding::ClaimEffect(node.data(), token.data(), kEarly));
    EXPECT_TRUE(binding::ClaimEffect(node.data(), token.data(), kEarly));
    EXPECT_FALSE(binding::ClaimEffect(node.data(), token.data(), kEarly));
    EXPECT_EQ(I32(token.data() + loc::kTokenShown), kShownAfterTwo);
    EXPECT_EQ(I32(token.data() + loc::kTokenCount), kNoTokens);
}
