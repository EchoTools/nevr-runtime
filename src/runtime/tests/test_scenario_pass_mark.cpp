// The scenario control op pass_mark (#2875, brief 20, B1 harness): its JSON parses to an edge and a pass index, a bad edge or
// index is refused, and its line is the text the harness reads ("pass start n=<k>" / "pass end n=<k>").

#include <gtest/gtest.h>

#include <cstdint>
#include <string>

#include "runtime/scenario/scenario_protocol.h"

namespace proto = nevr_scenario_protocol;

namespace {

constexpr std::uint32_t kPassIndex = 3;
constexpr std::uint32_t kFirstPass = 0;
constexpr std::uint64_t kOverTheBound = proto::kMaxPassIndex + 1;

}  // namespace

TEST(PassMark, ParsesAStartAndAnEndWithItsIndex) {
  proto::Command cmd;
  std::string error;
  ASSERT_TRUE(proto::ParseCommand(R"({"op":"pass_mark","edge":"start","n":3})", &cmd, &error)) << error;
  EXPECT_EQ(cmd.op, proto::Op::kPassMark);
  EXPECT_EQ(cmd.passEdge, "start");
  EXPECT_EQ(cmd.passIndex, kPassIndex);

  ASSERT_TRUE(proto::ParseCommand(R"({"op":"pass_mark","edge":"end","n":0})", &cmd, &error)) << error;
  EXPECT_EQ(cmd.passEdge, "end");
  EXPECT_EQ(cmd.passIndex, kFirstPass);
}

TEST(PassMark, RefusesAnEdgeThatIsNeitherStartNorEnd) {
  proto::Command cmd;
  std::string error;
  EXPECT_FALSE(proto::ParseCommand(R"({"op":"pass_mark","edge":"middle","n":3})", &cmd, &error));
  EXPECT_NE(error.find("edge"), std::string::npos) << error;
  EXPECT_FALSE(proto::ParseCommand(R"({"op":"pass_mark","n":3})", &cmd, &error));
}

TEST(PassMark, RefusesAnIndexThatIsMissingNegativeTextOrOverTheBound) {
  proto::Command cmd;
  std::string error;
  EXPECT_FALSE(proto::ParseCommand(R"({"op":"pass_mark","edge":"start"})", &cmd, &error));
  EXPECT_NE(error.find("\"n\""), std::string::npos) << error;
  EXPECT_FALSE(proto::ParseCommand(R"({"op":"pass_mark","edge":"start","n":-1})", &cmd, &error));
  EXPECT_FALSE(proto::ParseCommand(R"({"op":"pass_mark","edge":"start","n":"3"})", &cmd, &error));
  const std::string over = R"({"op":"pass_mark","edge":"start","n":)" + std::to_string(kOverTheBound) + "}";
  EXPECT_FALSE(proto::ParseCommand(over, &cmd, &error));
}

TEST(PassMark, AcceptsTheBoundItself) {
  proto::Command cmd;
  std::string error;
  const std::string atBound = R"({"op":"pass_mark","edge":"end","n":)" + std::to_string(proto::kMaxPassIndex) + "}";
  ASSERT_TRUE(proto::ParseCommand(atBound, &cmd, &error)) << error;
  EXPECT_EQ(cmd.passIndex, proto::kMaxPassIndex);
}

TEST(PassMark, ItsLineIsTheTextTheHarnessReads) {
  EXPECT_EQ(proto::PassMarkerText("start", kPassIndex), "pass start n=3");
  EXPECT_EQ(proto::PassMarkerText("end", kFirstPass), "pass end n=0");
}
