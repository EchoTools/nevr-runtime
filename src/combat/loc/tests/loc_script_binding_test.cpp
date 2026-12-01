// NEVR-NATIVE-UNIT-EXCLUDED: a Windows-only binding test (runtime/combat/bindings/loc_script.cpp includes <windows.h>) that runs under Wine (just test-auth-unit), so the host compile stops at the missing windows.h
// Tests for the PC binding of the translocator (src/runtime/combat/bindings/loc_script.cpp, #2242 H-LOC). The binding includes the
// pure rules (src/combat/loc/loc_script_rules.h) and the game-facing edge. The test checks the binding's two rows against the rules,
// runs the token claim on buffers with a stand-in detonator, and runs the install (RegisterAt) on a stand-in script hook table.
// The stand-ins below replace the runtime's drone_script functions, the script hook table's Register and Log, which this test does
// not link. Nothing here installs a hook or calls a detour: the detours are checked by identity, not run.

#include "runtime/combat/bindings/loc_script.cpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace binding = nevr_combat::loc_script_binding;
namespace rules = nevr_combat::loc_script_rules;

// Stand-ins for the drone script binding's functions the edge calls (runtime/combat/bindings/drone_script_surface.h). Each keeps its
// own counters, and the detonator the lookup returns is set by the case. ContextEnabled is the pure rule's (drone_script_rules.h).
namespace nevr_combat::binding_drone_script {
const std::uint8_t* g_stand_in_detonator = nullptr;
int g_detonator_lookups = 0;
int g_spawns = 0;
std::string g_calls;  // the effects' order: "spawn sound " per played effect
const std::uint8_t* DetonatorFor(const void* ctx) {
    static_cast<void>(ctx);
    ++g_detonator_lookups;
    return g_stand_in_detonator;
}
// Both stand-ins refuse without a pinned detonator, as the real functions do: each of them looks the detonator up first and returns
// when there is none (bindings/drone_script.cpp, DetonatorFor). Without that, a case that runs the effect with no detonator would
// count calls the real code never makes.
void SpawnEffect(void* ctx, const SpawnSpec& spec) {
    static_cast<void>(spec);
    if (DetonatorFor(ctx) == nullptr) return;
    ++g_spawns;
    g_calls += "spawn ";
}
int g_sounds = 0;
std::uint32_t g_last_event = 0;
void PlaySoundEffect(void* ctx, std::uint32_t event) {
    if (DetonatorFor(ctx) == nullptr) return;
    ++g_sounds;
    g_last_event = event;
    g_calls += "sound ";
}
}  // namespace nevr_combat::binding_drone_script

// Stand-in for the script hook table's row registration: it records each call.
namespace nevr_script_hooks {
int g_register_calls = 0;
std::size_t g_registered_rows = 0;
void Register(const Hook* rows, std::size_t count) {
    static_cast<void>(rows);
    ++g_register_calls;
    g_registered_rows = count;
}
}  // namespace nevr_script_hooks

// Stand-in for the runtime's Log: it keeps the last format and counts the lines.
int g_log_lines = 0;
std::string g_last_log_format;
VOID Log(EchoVR::LogLevel level, const CHAR* format, ...) {
    static_cast<void>(level);
    ++g_log_lines;
    g_last_log_format = format;
}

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
constexpr std::size_t kImageBytes = rules::kCounterRva + sizeof(std::int32_t);  // a stand-in exe image up to the use counter's end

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
    Put32(token.data() + rules::kTokenCount, count);
    Put64(token.data() + rules::kTokenExpiry, expiry);
    return token;
}

// A node context, enabled, its state zero.
std::vector<std::uint8_t> Node() {
    std::vector<std::uint8_t> node(kNodeBytes, 0);
    Put64(node.data() + rules::kNodeState, 0);
    return node;
}

class LocScriptBindingClaim : public ::testing::Test {
 protected:
    void SetUp() override {
        nevr_combat::binding_drone_script::g_stand_in_detonator = nullptr;
        nevr_combat::binding_drone_script::g_detonator_lookups = 0;
        nevr_combat::binding_drone_script::g_spawns = 0;
        nevr_combat::binding_drone_script::g_sounds = 0;
        nevr_combat::binding_drone_script::g_last_event = 0;
        nevr_combat::binding_drone_script::g_calls.clear();
    }
    void TearDown() override { nevr_combat::binding_drone_script::g_stand_in_detonator = nullptr; }

    std::uint8_t detonator = 0;  // a non-null stand-in for the loaded detonator's base
};

}  // namespace

TEST(LocScriptBindingRows, TheTwoRowsCarryTheRulesScriptRvasAndBytes) {
    const auto rows = binding::Rows();
    ASSERT_EQ(rows.size(), kRowCount);

    EXPECT_EQ(rows[0].script, rules::kScript);
    EXPECT_EQ(rows[0].rva, rules::kTeleportRva);
    ASSERT_EQ(rows[0].expected_len, sizeof rules::kTeleportBytes);
    EXPECT_EQ(std::memcmp(rows[0].expected, rules::kTeleportBytes, rows[0].expected_len), 0);
    EXPECT_EQ(rows[0].detour, reinterpret_cast<void*>(&binding::TeleportHook));
    EXPECT_EQ(rows[0].original, reinterpret_cast<void**>(&binding::g_teleport));
    EXPECT_NE(rows[0].name, nullptr);

    EXPECT_EQ(rows[1].script, rules::kScript);
    EXPECT_EQ(rows[1].rva, rules::kDispatchRva);
    ASSERT_EQ(rows[1].expected_len, sizeof rules::kDispatchBytes);
    EXPECT_EQ(std::memcmp(rows[1].expected, rules::kDispatchBytes, rows[1].expected_len), 0);
    EXPECT_EQ(rows[1].detour, reinterpret_cast<void*>(&binding::DispatchHook));
    EXPECT_EQ(rows[1].original, reinterpret_cast<void**>(&binding::g_dispatch));
    EXPECT_NE(rows[1].name, nullptr);
}

TEST_F(LocScriptBindingClaim, ClaimsWhenATokenAndAPinnedDetonatorAreThere) {
    nevr_combat::binding_drone_script::g_stand_in_detonator = &detonator;
    auto token = Token(kOneToken, kExpiry);
    auto node = Node();
    EXPECT_TRUE(binding::ClaimEffect(node.data(), token.data(), kEarly));
    EXPECT_EQ(I32(token.data() + rules::kTokenCount), kNoTokens);
    EXPECT_EQ(I32(token.data() + rules::kTokenShown), kShownAfterOne);
}

TEST_F(LocScriptBindingClaim, RefusesWithoutADetonatorAndKeepsTheToken) {
    auto token = Token(kOneToken, kExpiry);
    auto node = Node();
    EXPECT_FALSE(binding::ClaimEffect(node.data(), token.data(), kEarly));
    EXPECT_EQ(I32(token.data() + rules::kTokenCount), kOneToken);
    EXPECT_EQ(I32(token.data() + rules::kTokenShown), kNoShown);
    EXPECT_EQ(nevr_combat::binding_drone_script::g_detonator_lookups, 1);
}

TEST_F(LocScriptBindingClaim, NoDetonatorLookupWhenNoTokenIsHeld) {
    nevr_combat::binding_drone_script::g_stand_in_detonator = &detonator;
    auto token = Token(kNoTokens, kExpiry);
    auto node = Node();
    EXPECT_FALSE(binding::ClaimEffect(node.data(), token.data(), kEarly));
    EXPECT_EQ(nevr_combat::binding_drone_script::g_detonator_lookups, 0);
}

TEST_F(LocScriptBindingClaim, RefusesAnExpiredTokenWithoutALookup) {
    nevr_combat::binding_drone_script::g_stand_in_detonator = &detonator;
    auto token = Token(kOneToken, kExpiry);
    auto node = Node();
    EXPECT_FALSE(binding::ClaimEffect(node.data(), token.data(), kAtExpiry));
    EXPECT_EQ(I32(token.data() + rules::kTokenCount), kOneToken);
    EXPECT_EQ(nevr_combat::binding_drone_script::g_detonator_lookups, 0);
}

TEST_F(LocScriptBindingClaim, TwoTokensTakeTwoEffectsThenNone) {
    nevr_combat::binding_drone_script::g_stand_in_detonator = &detonator;
    auto token = Token(kTwoTokens, kExpiry);
    auto node = Node();
    EXPECT_TRUE(binding::ClaimEffect(node.data(), token.data(), kEarly));
    EXPECT_TRUE(binding::ClaimEffect(node.data(), token.data(), kEarly));
    EXPECT_FALSE(binding::ClaimEffect(node.data(), token.data(), kEarly));
    EXPECT_EQ(I32(token.data() + rules::kTokenShown), kShownAfterTwo);
    EXPECT_EQ(I32(token.data() + rules::kTokenCount), kNoTokens);
}

TEST_F(LocScriptBindingClaim, ANullTokenBlockTakesNothing) {
    nevr_combat::binding_drone_script::g_stand_in_detonator = &detonator;
    auto node = Node();
    EXPECT_FALSE(binding::ClaimEffect(node.data(), nullptr, kEarly));
    EXPECT_FALSE(binding::TakeToken(nullptr, kEarly));
    EXPECT_EQ(nevr_combat::binding_drone_script::g_detonator_lookups, 0);
}

// The effect both hooks run: the burst, then the teleport's sound with LOC_EVENT, in Cat's order (his spawn and sound stubs run
// back to back).
TEST_F(LocScriptBindingClaim, TheEffectIsTheBurstThenTheSoundWithTheLocEvent) {
    nevr_combat::binding_drone_script::g_stand_in_detonator = &detonator;
    auto node = Node();
    binding::RunLocEffect(node.data());
    EXPECT_EQ(nevr_combat::binding_drone_script::g_spawns, 1);
    EXPECT_EQ(nevr_combat::binding_drone_script::g_sounds, 1);
    EXPECT_EQ(nevr_combat::binding_drone_script::g_last_event, rules::kLocSoundEvent);
    EXPECT_EQ(nevr_combat::binding_drone_script::g_calls, "spawn sound ");
}

TEST_F(LocScriptBindingClaim, NoEffectWithoutAPinnedDetonator) {
    auto node = Node();
    binding::RunLocEffect(node.data());
    EXPECT_EQ(nevr_combat::binding_drone_script::g_spawns, 0);
    EXPECT_EQ(nevr_combat::binding_drone_script::g_sounds, 0);
    EXPECT_EQ(nevr_combat::binding_drone_script::g_calls, "");
}

// The install: a null image does nothing; the first call binds the cells to the image, hands both rows over and logs once; a second
// call does nothing. One case, because the once-per-process flag is process state.
TEST(LocScriptBindingRegister, BindsTheCellsHandsBothRowsOverAndLogsOnceThenDoesNothing) {
    nevr_script_hooks::g_register_calls = 0;
    g_log_lines = 0;
    binding::RegisterAt(nullptr);
    EXPECT_EQ(nevr_script_hooks::g_register_calls, 0);
    EXPECT_EQ(g_log_lines, 0);

    // An image that holds both cells, so the pointers the install forms point into it.
    std::vector<std::uint8_t> image(kImageBytes, 0);
    binding::RegisterAt(image.data());
    EXPECT_EQ(binding::g_token, image.data() + rules::kTokenRva);
    EXPECT_EQ(binding::g_counter, reinterpret_cast<volatile std::int32_t*>(image.data() + rules::kCounterRva));
    EXPECT_EQ(nevr_script_hooks::g_register_calls, 1);
    EXPECT_EQ(nevr_script_hooks::g_registered_rows, kRowCount);
    EXPECT_EQ(g_log_lines, 1);
    EXPECT_NE(g_last_log_format.find("[NEVR.COMBAT] LOC translocator fix registered"), std::string::npos);

    binding::RegisterAt(image.data());
    EXPECT_EQ(nevr_script_hooks::g_register_calls, 1);
    EXPECT_EQ(g_log_lines, 1);
    binding::g_token = nullptr;
    binding::g_counter = nullptr;
}
