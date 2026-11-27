// The scenario control op select_tac_mod: its JSON parses to the op and its symbol, and a bad symbol is refused
// before it reaches the game (scenario/scenario_protocol.h ParseCommand).

#include <gtest/gtest.h>

#include <string>

#include "runtime/scenario/scenario_protocol.h"

namespace proto = nevr_scenario_protocol;

TEST(SelectTacMod, ParsesTheSymbolFromItsHexString) {
  proto::Command cmd;
  std::string error;
  ASSERT_TRUE(proto::ParseCommand(R"({"op":"select_tac_mod","symbol":"0xe32dc7c9d4804fb5"})", &cmd, &error)) << error;
  EXPECT_EQ(cmd.op, proto::Op::kSelectTacMod);
  EXPECT_EQ(cmd.tacSymbol, 0xe32dc7c9d4804fb5ULL);
}

TEST(SelectTacMod, RefusesAMissingSymbol) {
  proto::Command cmd;
  std::string error;
  EXPECT_FALSE(proto::ParseCommand(R"({"op":"select_tac_mod"})", &cmd, &error));
  EXPECT_NE(error.find("symbol"), std::string::npos) << error;
}

TEST(SelectTacMod, RefusesANumberNotAHexString) {
  proto::Command cmd;
  std::string error;
  EXPECT_FALSE(proto::ParseCommand(R"({"op":"select_tac_mod","symbol":16175231283436412341})", &cmd, &error));
  EXPECT_NE(error.find("symbol"), std::string::npos) << error;
}

TEST(SelectTacMod, RefusesANonHexOrEmptyOrZeroSymbol) {
  proto::Command cmd;
  std::string error;
  EXPECT_FALSE(proto::ParseCommand(R"({"op":"select_tac_mod","symbol":"veil"})", &cmd, &error));
  EXPECT_FALSE(proto::ParseCommand(R"({"op":"select_tac_mod","symbol":"0x"})", &cmd, &error));
  EXPECT_FALSE(proto::ParseCommand(R"({"op":"select_tac_mod","symbol":"0x0"})", &cmd, &error));
  EXPECT_FALSE(proto::ParseCommand(R"({"op":"select_tac_mod","symbol":"0x1ffffffffffffffff"})", &cmd, &error));
  EXPECT_FALSE(proto::ParseCommand(R"({"op":"select_tac_mod","symbol":"0x12zz"})", &cmd, &error));
}
