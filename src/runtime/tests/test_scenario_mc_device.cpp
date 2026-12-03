// The scenario op mc_values: its parse and the scripted motion controller's rules (runtime/scenario/mc_device_rules.h).
#include <gtest/gtest.h>

#include <cstdint>
#include <string>

#include "runtime/scenario/mc_device_rules.h"
#include "runtime/scenario/scenario_protocol.h"

namespace {
using nevr_scenario_mc::kNoId;
using nevr_scenario_mc::kTestIdBase;
using nevr_scenario_mc::McInputs;

constexpr std::int64_t kUnscriptedName = 0x7bfb5651553dd262;  // LeftIndexTrigger: the tac mod's script does not read it
// The two constants the tac mod's script loads (mp_combat_ability_core func_c150 and func_e6a0), the second as the decompiler's signed form.
constexpr std::uint64_t kScriptLeftName = 0x7e9eef8335491dbfULL;
constexpr std::int64_t kScriptRightNameSigned = -0x4962531d65a57b93LL;
constexpr float kHalfPull = 0.5f;
constexpr float kFullPull = 1.0f;
constexpr double kOverPull = 1.5;
constexpr double kNegativePull = -0.25;

std::int64_t Signed(std::uint64_t name) { return static_cast<std::int64_t>(name); }
std::string McJson(const std::string& fields) { return R"({"op":"mc_values")" + fields + "}"; }
}  // namespace

TEST(McInputs, AnswersOnlyTheTwoTriggerNamesAndOnlyWhileOn) {
  McInputs mc;
  EXPECT_EQ(mc.IdFor(Signed(nevr_scenario_mc::kLeftTriggerAnalogName)), kNoId);  // off: the game's own answer
  EXPECT_FALSE(mc.Enable(true));
  EXPECT_EQ(mc.IdFor(Signed(nevr_scenario_mc::kLeftTriggerAnalogName)), kTestIdBase);
  EXPECT_EQ(mc.IdFor(Signed(nevr_scenario_mc::kRightTriggerAnalogName)), kTestIdBase + 1);
  EXPECT_EQ(mc.IdFor(kUnscriptedName), kNoId);
  EXPECT_TRUE(mc.Enable(false));
  EXPECT_EQ(mc.IdFor(Signed(nevr_scenario_mc::kRightTriggerAnalogName)), kNoId);
}

TEST(McInputs, StateIsTheScriptedValueOfItsOwnIdOnly) {
  McInputs mc;
  EXPECT_FALSE(mc.Owns(static_cast<std::int64_t>(kTestIdBase)));  // off
  mc.Enable(true);
  EXPECT_TRUE(mc.Set(0, kFullPull));
  EXPECT_TRUE(mc.Set(1, kHalfPull));
  EXPECT_FALSE(mc.Set(1, kHalfPull));  // no change
  EXPECT_TRUE(mc.Owns(static_cast<std::int64_t>(kTestIdBase)));
  EXPECT_TRUE(mc.Owns(static_cast<std::int64_t>(kTestIdBase + 1)));
  EXPECT_EQ(mc.Value(static_cast<std::int64_t>(kTestIdBase)), kFullPull);
  EXPECT_EQ(mc.Value(static_cast<std::int64_t>(kTestIdBase + 1)), kHalfPull);
  EXPECT_FALSE(mc.Owns(static_cast<std::int64_t>(kTestIdBase - 1)));
  EXPECT_FALSE(mc.Owns(static_cast<std::int64_t>(kTestIdBase + nevr_scenario_mc::kInputCount)));
  EXPECT_FALSE(mc.Owns(-1));  // the game's "no input" index
}

TEST(McInputs, SetRefusesAnIndexPastTheScriptedInputs) {
  McInputs mc;
  mc.Enable(true);
  EXPECT_FALSE(mc.Set(nevr_scenario_mc::kInputCount, kFullPull));
}

TEST(McInputs, TheDeviceScanIsNotAnsweredTrue) {
  constexpr std::uintptr_t kBase = 0x7ff600000000ULL;
  constexpr std::uintptr_t kScan = kBase + (nevr_scenario_mc::kDeviceScanVA - nevr_scenario_mc::kPreferredImageBase);
  EXPECT_TRUE(nevr_scenario_mc::IsDeviceScanCaller(kScan, kBase));
  EXPECT_TRUE(nevr_scenario_mc::IsDeviceScanCaller(kScan + nevr_scenario_mc::kDeviceScanSize - 1, kBase));
  EXPECT_FALSE(nevr_scenario_mc::IsDeviceScanCaller(kScan - 1, kBase));
  EXPECT_FALSE(nevr_scenario_mc::IsDeviceScanCaller(kScan + nevr_scenario_mc::kDeviceScanSize, kBase));
}

TEST(McInputs, TheNamesAreTheOnesTheScriptLoads) {
  EXPECT_EQ(nevr_scenario_mc::kLeftTriggerAnalogName, kScriptLeftName);
  EXPECT_EQ(nevr_scenario_mc::kRightTriggerAnalogName, static_cast<std::uint64_t>(kScriptRightNameSigned));
}

TEST(McValuesOp, ParsesEnableAndTheGivenValues) {
  nevr_scenario_protocol::Command cmd;
  std::string error;
  ASSERT_TRUE(nevr_scenario_protocol::ParseCommand(McJson(R"(,"enable":true,"values":{"right_trigger":1.0})"), &cmd, &error)) << error;
  EXPECT_EQ(cmd.op, nevr_scenario_protocol::Op::kMcValues);
  EXPECT_TRUE(cmd.mcEnable);
  EXPECT_FALSE(cmd.mcHasValue[0]);
  EXPECT_TRUE(cmd.mcHasValue[1]);
  EXPECT_EQ(cmd.mcValue[1], kFullPull);
  ASSERT_TRUE(nevr_scenario_protocol::ParseCommand(McJson(R"(,"enable":false)"), &cmd, &error)) << error;
  EXPECT_FALSE(cmd.mcEnable);
}

TEST(McValuesOp, RefusesAMissingEnableAndBadValues) {
  nevr_scenario_protocol::Command cmd;
  std::string error;
  EXPECT_FALSE(nevr_scenario_protocol::ParseCommand(McJson(""), &cmd, &error));
  EXPECT_NE(error.find("enable"), std::string::npos) << error;
  EXPECT_FALSE(nevr_scenario_protocol::ParseCommand(McJson(R"(,"enable":true,"values":[1])"), &cmd, &error));
  EXPECT_FALSE(nevr_scenario_protocol::ParseCommand(McJson(R"(,"enable":true,"values":{"left_trigger":"1"})"), &cmd, &error));
  EXPECT_NE(error.find("left_trigger"), std::string::npos) << error;
  EXPECT_FALSE(nevr_scenario_protocol::ParseCommand(
      McJson(R"(,"enable":true,"values":{"left_trigger":)" + std::to_string(kOverPull) + "}"), &cmd, &error));
  EXPECT_FALSE(nevr_scenario_protocol::ParseCommand(
      McJson(R"(,"enable":true,"values":{"right_trigger":)" + std::to_string(kNegativePull) + "}"), &cmd, &error));
}
