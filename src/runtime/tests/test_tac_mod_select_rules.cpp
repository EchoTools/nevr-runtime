// The tac-mod selection op's rules (scenario/tac_mod_select_rules.h), on fake inputs: which symbols are tac mods,
// and when a request may run.

#include <gtest/gtest.h>

#include <cstdint>
#include <string>

#include "runtime/scenario/tac_mod_select_rules.h"

namespace rules = nevr_scenario_tac_mod;

namespace {

constexpr std::uint64_t kNotATacMod = 0x1234;        // any symbol that is not one of the three
constexpr std::uint64_t kKnownComponent = 0x1000;    // a component some EquipInit has returned
constexpr std::uint32_t kKnownIndex = 25;            // the index the live run read (cs+0x130)
constexpr std::uint32_t kReleaseSetterRva = 0xD43F00;  // the tac mod slot's RVA as the release line writes it

}  // namespace

TEST(TacModSelectRules, OnlyTheThreeTacModsAreTacMods) {
  EXPECT_TRUE(rules::IsTacModSymbol(rules::kUmbralVeil));
  EXPECT_TRUE(rules::IsTacModSymbol(rules::kPoint));
  EXPECT_TRUE(rules::IsTacModSymbol(rules::kOvercharge));
  EXPECT_FALSE(rules::IsTacModSymbol(0));
  EXPECT_FALSE(rules::IsTacModSymbol(rules::kUmbralVeil - 1));  // one off the veil hash is not the veil
  EXPECT_FALSE(rules::IsTacModSymbol(kNotATacMod));
}

TEST(TacModSelectRules, ARequestRunsOnlyForATacModAndAKnownLocalRecord) {
  EXPECT_EQ(rules::RefusalFor(rules::kUmbralVeil, kKnownComponent, kKnownIndex), "");
  EXPECT_EQ(rules::RefusalFor(rules::kPoint, kKnownComponent, kKnownIndex), "");
  EXPECT_EQ(rules::RefusalFor(rules::kOvercharge, kKnownComponent, kKnownIndex), "");
}

TEST(TacModSelectRules, ASymbolThatIsNotATacModIsRefusedWithItsReason) {
  const std::string why = rules::RefusalFor(kNotATacMod, kKnownComponent, kKnownIndex);
  EXPECT_NE(why.find("not a tac mod"), std::string::npos) << why;
}

TEST(TacModSelectRules, ANoComponentIsRefusedWithItsReason) {
  // EquipInit has not run for this player, so there is no readable record for the setter to write.
  const std::string why = rules::RefusalFor(rules::kPoint, 0, kKnownIndex);
  EXPECT_NE(why.find("EquipInit"), std::string::npos) << why;
}

TEST(TacModSelectRules, ANoLocalPlayerRecordIsRefusedWithItsReason) {
  // A component whose index is FFFFh holds no player of this machine: the setter would index past its map.
  const std::string why = rules::RefusalFor(rules::kPoint, kKnownComponent, rules::kNoPlayerIndex);
  EXPECT_NE(why.find("no player"), std::string::npos) << why;
}

TEST(TacModSelectRules, TheSymbolIsCheckedBeforeTheComponentAndTheIndex) {
  const std::string why = rules::RefusalFor(kNotATacMod, 0, rules::kNoPlayerIndex);
  EXPECT_NE(why.find("not a tac mod"), std::string::npos) << why;
}

TEST(TacModSelectRules, TheSetterIsTheTacModSlotAtItsRva) {
  EXPECT_EQ(rules::kSetAbilitySlotRva, kReleaseSetterRva);
}
