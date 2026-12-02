// The scenario op press_buttons: its parse and its rules (runtime/scenario/button_press_rules.h).
#include <gtest/gtest.h>

#include <string>

#include "runtime/scenario/button_press_rules.h"
#include "runtime/scenario/scenario_protocol.h"

namespace {
using nevr_scenario_button_press::ArmResult;
using nevr_scenario_button_press::ButtonPress;
using nevr_input::OvrInputState;

constexpr std::uint32_t kFaceBits = 0x0300;
constexpr std::uint32_t kOtherBit = 0x0001;
constexpr std::uint32_t kThreePolls = 3;
constexpr std::uint32_t kParsedPolls = 30;
constexpr std::uint32_t kFewPolls = 5;

std::string PressJson(const std::string& fields) { return R"({"op":"press_buttons")" + fields + "}"; }
std::string ButtonsField(std::uint64_t buttons) { return R"(,"buttons":)" + std::to_string(buttons); }
std::string PollsField(std::uint64_t polls) { return R"(,"polls":)" + std::to_string(polls); }
}  // namespace

TEST(ButtonPress, HoldsTheBitsForTheArmedPollsThenLetsGo) {
  ButtonPress press;
  ASSERT_EQ(press.Arm(kFaceBits, kThreePolls), ArmResult::kArmed);
  for (std::uint32_t i = 0; i < kThreePolls; ++i) {
    OvrInputState state{};
    state.buttons = kOtherBit;
    EXPECT_TRUE(press.Apply(state));
    EXPECT_EQ(state.buttons, kOtherBit | kFaceBits);
  }
  OvrInputState after{};
  EXPECT_FALSE(press.Apply(after));
  EXPECT_EQ(after.buttons, 0u);
  EXPECT_EQ(press.Remaining(), 0u);
}

TEST(ButtonPress, RefusesAnEmptyMaskNoPollsAndTooManyPolls) {
  ButtonPress press;
  EXPECT_EQ(press.Arm(0, 1), ArmResult::kNoButtons);
  EXPECT_EQ(press.Arm(kFaceBits, 0), ArmResult::kNoPolls);
  EXPECT_EQ(press.Arm(kFaceBits, nevr_scenario_button_press::kMaxPressPolls + 1), ArmResult::kTooManyPolls);
  EXPECT_EQ(press.Remaining(), 0u);
}

TEST(ButtonPress, TheOpParsesItsMaskAndPollsAndRefusesBadOnes) {
  nevr_scenario_protocol::Command cmd;
  std::string error;
  ASSERT_TRUE(nevr_scenario_protocol::ParseCommand(PressJson(ButtonsField(kFaceBits) + PollsField(kParsedPolls)), &cmd, &error)) << error;
  EXPECT_EQ(cmd.op, nevr_scenario_protocol::Op::kPressButtons);
  EXPECT_EQ(cmd.number, kFaceBits);
  EXPECT_EQ(cmd.polls, kParsedPolls);
  EXPECT_FALSE(nevr_scenario_protocol::ParseCommand(PressJson(PollsField(kParsedPolls)), &cmd, &error));
  EXPECT_NE(error.find("buttons"), std::string::npos) << error;
  EXPECT_FALSE(nevr_scenario_protocol::ParseCommand(PressJson(ButtonsField(kFaceBits)), &cmd, &error));
  EXPECT_NE(error.find("polls"), std::string::npos) << error;
  EXPECT_FALSE(nevr_scenario_protocol::ParseCommand(PressJson(ButtonsField(0) + PollsField(kFewPolls)), &cmd, &error));
  EXPECT_FALSE(nevr_scenario_protocol::ParseCommand(
      PressJson(ButtonsField(kFaceBits) + PollsField(nevr_scenario_button_press::kMaxPressPolls + 1)), &cmd, &error));
}
