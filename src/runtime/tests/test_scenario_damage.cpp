// The scenario op `damage`: its parse (scenario/scenario_protocol.h) and its rules (scenario/damage_op_rules.h), run on a fake damageable
// system laid out as process_damage_server_targets.h pins it. The fake's call stands in for ProcessDamageServer: it spends the first pool,
// then the second, and sets the dead flag, so the read-back is checked against a row that really changed.
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <string>

#include "runtime/combat/bindings/damageable_enable_pass_entry.h"
#include "runtime/combat/bindings/pass_through_slot.h"
#include "runtime/scenario/damage_op_rules.h"
#include "runtime/scenario/scenario_protocol.h"

namespace {

namespace proto = nevr_scenario_protocol;
namespace dmg = nevr_scenario_damage;
namespace targets = nevr_combat_overcharge;
namespace ov = nevr_combat::overcharge;

constexpr std::size_t kGameBytes = 0x200;
constexpr std::size_t kSystemBytes = 0x110;
constexpr std::size_t kHandleTableEntries = 4;
constexpr std::uint32_t kOccupiedSlot = 2;
constexpr std::uint32_t kEmptySlot = 3;
constexpr std::uint16_t kSlotGeneration = 7;
constexpr std::uint16_t kSlotValue = 5;
constexpr std::uint64_t kActor = 0x1122334455667788ULL;
constexpr std::uint64_t kPlayerSymbol = 0xc9dc08cfc2f5920fULL;  // "R14NetDamageable", the value of the word at 0x1416d9a58
constexpr std::uint32_t kHandle = 0x00030001;                    // index 1 in the handle table
constexpr std::uint16_t kRowIndex = 0;
constexpr float kShield = 40.0f;
constexpr float kHealth = 100.0f;
constexpr float kAmount = 25.0f;
constexpr float kBigAmount = 70.0f;
constexpr std::uint64_t kSource = 0x41d2d7311b3a020cULL;
constexpr std::uint64_t kOtherKind = 0x0123456789abcdefULL;
// The words read from echovr.exe in this change (damage_op_rules.h item 4): torso, head, arm, leg, and the player kind.
constexpr std::uint64_t kTorsoWord = 0xe32dc7ced69d57bfULL;
constexpr std::uint64_t kHeadWord = 0xc8c33e4832761fb4ULL;
constexpr std::uint64_t kArmWord = 0xc8e8d0b1a891f0e7ULL;
constexpr std::uint64_t kLegWord = 0xc8e8d0b1a89ce7edULL;
constexpr std::uint64_t kPlayerKindWord = 0x41d2d7311b3a020cULL;
constexpr std::uint64_t kTacModSymbol = 0xe32dc7c9d4804fb5ULL;
constexpr float kFractional = 12.5f;
constexpr std::uint32_t kGameSlotLimit = 0x10;  // CMP AX,0x10 at 0x140cc1310

// What the fake ProcessDamageServer saw.
struct Call {
  int count = 0;
  void* self = nullptr;
  std::uint64_t handle = 0;
  float damage = 0.0f;
  std::uint64_t source = 0;
  std::uint64_t part = 0;
};

struct Fake {
  std::array<std::uint8_t, kGameBytes> game{};
  std::array<std::uint8_t, kSystemBytes> system{};
  std::array<std::uint16_t, kHandleTableEntries> handleTable{};
  std::array<std::uint8_t, targets::kRowStride> row{};
  std::array<std::uint8_t, targets::kStatsStride> stats{};
  std::uint8_t* statsBase = nullptr;
  std::uint64_t playerSymbol = kPlayerSymbol;
  Call call;

  Fake() {
    for (std::uint32_t i = 0; i < dmg::kSlotCount; ++i) SetSlot(i, ov::kSlotGenNone, ov::kSlotValueNone);
    SetSlot(kOccupiedSlot, kSlotGeneration, kSlotValue);
    const std::uint8_t* gamePtr = game.data();
    std::memcpy(system.data() + targets::kThisGame, &gamePtr, sizeof gamePtr);
    statsBase = stats.data();
    std::uint8_t** statsBasePtr = &statsBase;
    std::memcpy(system.data() + targets::kThisStats, &statsBasePtr, sizeof statsBasePtr);
    const std::uint16_t* tablePtr = handleTable.data();
    std::memcpy(system.data() + targets::kThisHandleTable, &tablePtr, sizeof tablePtr);
    const std::uint8_t* rowsPtr = row.data();
    std::memcpy(system.data() + targets::kThisRows, &rowsPtr, sizeof rowsPtr);
    handleTable[kHandle & pass_index_mask()] = kRowIndex;
    SetPools(kShield, kHealth);
    SetKind(dmg::kPlayerKind);
  }

  static std::uint32_t pass_index_mask() { return nevr_combat::binding_process_damage_pass::kHandleIndexMask; }

  void SetSlot(std::uint32_t index, std::uint16_t gen, std::uint16_t value) {
    const std::size_t entry = static_cast<std::size_t>(index) * ov::kSlotTableStride;
    std::memcpy(game.data() + ov::kSlotTableGen + entry, &gen, sizeof gen);
    std::memcpy(game.data() + ov::kSlotTableValue + entry, &value, sizeof value);
  }
  void SetPools(float shield, float health) {
    std::memcpy(row.data() + targets::kRowFirstPool, &shield, sizeof shield);
    std::memcpy(row.data() + targets::kRowSecondPool, &health, sizeof health);
  }
  void SetKind(std::uint64_t kind) { std::memcpy(stats.data() + dmg::kStatsKind, &kind, sizeof kind); }
  void SetDead() { row[targets::kRowFlags] |= targets::kFlagDead; }
};

Fake* g_fake = nullptr;

bool FakeSlotActor(const std::uint8_t* game, std::uint16_t value, std::uint64_t* actorOut) {
  if (game != g_fake->game.data() || value != kSlotValue) return false;
  *actorOut = kActor;
  return true;
}

bool FakeFindHandle(void* self, std::uint64_t actor, std::uint64_t symbol, std::uint32_t* out) {
  if (self != g_fake->system.data() || actor != kActor || symbol != kPlayerSymbol) return false;
  *out = kHandle;
  return true;
}

bool NoHandle(void*, std::uint64_t, std::uint64_t, std::uint32_t*) { return false; }

// The stock function's pool order (process_damage_server_targets.h item 4): the first pool, then the second, whose end is the death.
void FakeProcessDamage(void* self, std::uint64_t handle, float damage, std::uint64_t source, std::uint64_t part) {
  Call& c = g_fake->call;
  ++c.count;
  c.self = self;
  c.handle = handle;
  c.damage = damage;
  c.source = source;
  c.part = part;
  float shield = 0.0f;
  float health = 0.0f;
  std::memcpy(&shield, g_fake->row.data() + targets::kRowFirstPool, sizeof shield);
  std::memcpy(&health, g_fake->row.data() + targets::kRowSecondPool, sizeof health);
  const float fromShield = damage < shield ? damage : shield;
  shield -= fromShield;
  health -= damage - fromShield;
  if (health <= 0.0f) g_fake->row[targets::kRowFlags] |= targets::kFlagDead;
  g_fake->SetPools(shield, health);
}

dmg::Request RequestFor(std::uint32_t slot, float amount) {
  dmg::Request r;
  r.slot = slot;
  r.amount = amount;
  r.source = kSource;
  return r;
}

dmg::Outcome RunOn(Fake& fake, const dmg::Request& request, nevr_combat::binding_process_damage_pass::FindHandleEdge find = &FakeFindHandle) {
  g_fake = &fake;
  dmg::Outcome out;
  dmg::Run(fake.system.data(), &fake.playerSymbol, request, &FakeSlotActor, find, &FakeProcessDamage, &out);
  return out;
}

bool Parse(const std::string& line, proto::Command* cmd, std::string* error) { return proto::ParseCommand(line, cmd, error); }

}  // namespace

// ---- parse ---------------------------------------------------------------------------------------------------------------------------

TEST(ScenarioDamageParse, ReadsSlotAmountSourceAndTheTorsoDefault) {
  proto::Command cmd;
  std::string error;
  ASSERT_TRUE(Parse(R"({"op":"damage","slot":2,"amount":25,"source":"0x41d2d7311b3a020c"})", &cmd, &error)) << error;
  EXPECT_EQ(cmd.op, proto::Op::kDamage);
  EXPECT_EQ(cmd.damage.slot, kOccupiedSlot);
  EXPECT_FLOAT_EQ(cmd.damage.amount, kAmount);
  EXPECT_EQ(cmd.damage.source, kSource);
  EXPECT_EQ(cmd.damage.part, dmg::BodyPart::kTorso);
}

TEST(ScenarioDamageParse, ReadsANamedPartAndAFractionalAmount) {
  proto::Command cmd;
  std::string error;
  ASSERT_TRUE(Parse(R"({"op":"damage","slot":0,"amount":12.5,"source":"0x1","part":"head"})", &cmd, &error)) << error;
  EXPECT_EQ(cmd.damage.part, dmg::BodyPart::kHead);
  EXPECT_FLOAT_EQ(cmd.damage.amount, kFractional);
}

TEST(ScenarioDamageParse, TheLastSlotParsesAndTheSlotCountIsRefused) {
  proto::Command cmd;
  std::string error;
  EXPECT_TRUE(Parse(R"({"op":"damage","slot":15,"amount":1,"source":"0x1"})", &cmd, &error)) << error;
  EXPECT_FALSE(Parse(R"({"op":"damage","slot":16,"amount":1,"source":"0x1"})", &cmd, &error));
  EXPECT_NE(error.find("slot"), std::string::npos) << error;
}

TEST(ScenarioDamageParse, RefusesAMissingNegativeOrTextSlot) {
  proto::Command cmd;
  std::string error;
  EXPECT_FALSE(Parse(R"({"op":"damage","amount":1,"source":"0x1"})", &cmd, &error));
  EXPECT_FALSE(Parse(R"({"op":"damage","slot":-1,"amount":1,"source":"0x1"})", &cmd, &error));
  EXPECT_FALSE(Parse(R"({"op":"damage","slot":"0","amount":1,"source":"0x1"})", &cmd, &error));
  EXPECT_NE(error.find("slot"), std::string::npos) << error;
}

TEST(ScenarioDamageParse, RefusesAnAmountThatIsNotAPositiveFiniteNumber) {
  proto::Command cmd;
  std::string error;
  EXPECT_FALSE(Parse(R"({"op":"damage","slot":0,"source":"0x1"})", &cmd, &error));
  EXPECT_FALSE(Parse(R"({"op":"damage","slot":0,"amount":0,"source":"0x1"})", &cmd, &error));
  EXPECT_FALSE(Parse(R"({"op":"damage","slot":0,"amount":-5,"source":"0x1"})", &cmd, &error));
  EXPECT_FALSE(Parse(R"({"op":"damage","slot":0,"amount":"5","source":"0x1"})", &cmd, &error));
  EXPECT_FALSE(Parse(R"({"op":"damage","slot":0,"amount":1e300,"source":"0x1"})", &cmd, &error));  // past a float: infinite
  EXPECT_NE(error.find("amount"), std::string::npos) << error;
}

TEST(ScenarioDamageParse, RefusesAnAmountBeyondTheFloatsRangeBeforeTheCast) {
  // 3.4028235e38 is above FLT_MAX (3.40282347e38) by less than half a float step, so a cast first would round it to FLT_MAX and accept
  // it; the range is checked on the double.
  proto::Command cmd;
  std::string error;
  EXPECT_FALSE(Parse(R"({"op":"damage","slot":0,"amount":3.4028235e38,"source":"0x1"})", &cmd, &error));
  EXPECT_NE(error.find("amount"), std::string::npos) << error;
  EXPECT_FALSE(Parse(R"({"op":"damage","slot":0,"amount":1e-60,"source":"0x1"})", &cmd, &error));  // positive, but 0 as a float
  ASSERT_TRUE(Parse(R"({"op":"damage","slot":0,"amount":3.4e38,"source":"0x1"})", &cmd, &error)) << error;
}

TEST(ScenarioDamageParse, RefusesASourceThatIsNotANonzeroHexSymbol) {
  proto::Command cmd;
  std::string error;
  EXPECT_FALSE(Parse(R"({"op":"damage","slot":0,"amount":1})", &cmd, &error));
  EXPECT_FALSE(Parse(R"({"op":"damage","slot":0,"amount":1,"source":12})", &cmd, &error));
  EXPECT_FALSE(Parse(R"({"op":"damage","slot":0,"amount":1,"source":"0x0"})", &cmd, &error));
  EXPECT_FALSE(Parse(R"({"op":"damage","slot":0,"amount":1,"source":"0x-1"})", &cmd, &error));
  EXPECT_FALSE(Parse(R"({"op":"damage","slot":0,"amount":1,"source":"0x 1"})", &cmd, &error));
  EXPECT_FALSE(Parse(R"({"op":"damage","slot":0,"amount":1,"source":"0x1ffffffffffffffff"})", &cmd, &error));
  EXPECT_NE(error.find("source"), std::string::npos) << error;
}

TEST(ScenarioDamageParse, RefusesAnUnknownPart) {
  proto::Command cmd;
  std::string error;
  EXPECT_FALSE(Parse(R"({"op":"damage","slot":0,"amount":1,"source":"0x1","part":"foot"})", &cmd, &error));
  EXPECT_FALSE(Parse(R"({"op":"damage","slot":0,"amount":1,"source":"0x1","part":4})", &cmd, &error));
  EXPECT_NE(error.find("part"), std::string::npos) << error;
}

TEST(ScenarioDamageParse, SelectTacModStillTakesItsSymbolThroughTheSharedHexReader) {
  proto::Command cmd;
  std::string error;
  ASSERT_TRUE(Parse(R"({"op":"select_tac_mod","symbol":"0xe32dc7c9d4804fb5"})", &cmd, &error)) << error;
  EXPECT_EQ(cmd.tacSymbol, kTacModSymbol);
  EXPECT_FALSE(Parse(R"({"op":"select_tac_mod","symbol":"0x-1"})", &cmd, &error));
}

// ---- rules ---------------------------------------------------------------------------------------------------------------------------

TEST(ScenarioDamageRules, APlayersPartArgumentIsTheWordApplyDamageAndNotifyPasses) {
  EXPECT_EQ(dmg::PartArgument(dmg::kPlayerKind, dmg::BodyPart::kTorso), kTorsoWord);
  EXPECT_EQ(dmg::PartArgument(dmg::kPlayerKind, dmg::BodyPart::kHead), kHeadWord);
  EXPECT_EQ(dmg::PartArgument(dmg::kPlayerKind, dmg::BodyPart::kArm), kArmWord);
  EXPECT_EQ(dmg::PartArgument(dmg::kPlayerKind, dmg::BodyPart::kLeg), kLegWord);
  EXPECT_EQ(dmg::kPlayerKind, kPlayerKindWord);
}

TEST(ScenarioDamageRules, AnotherKindPassesItselfWhateverThePart) {
  EXPECT_EQ(dmg::PartArgument(kOtherKind, dmg::BodyPart::kHead), kOtherKind);
  EXPECT_EQ(dmg::PartArgument(kOtherKind, dmg::BodyPart::kTorso), kOtherKind);
}

TEST(ScenarioDamageRules, TheSlotCountIsTheShooterLookupsTable) {
  EXPECT_EQ(dmg::kSlotCount, kGameSlotLimit);
}

TEST(ScenarioDamageRules, OnlyTheGameLoopThreadOrAnUnknownLoopRunsTheOp) {
  constexpr unsigned long kLoop = 41;
  constexpr unsigned long kOther = 42;
  EXPECT_TRUE(dmg::OnLoopThread(kLoop, kLoop));
  EXPECT_FALSE(dmg::OnLoopThread(kLoop, kOther));
  EXPECT_TRUE(dmg::OnLoopThread(0, kOther));  // the loop thread is not known yet: nothing to refuse on
}

// The system the op uses (ChooseSystem): the one recorded when the game enabled it wins, so the op runs with no prior hit; the one the apply
// pass-through noted is used only when no enable was recorded; with neither, there is none and the op refuses kNoSystem.
TEST(ScenarioDamageRules, TheEnabledSystemWinsAndTheHitOneIsTheFallback) {
  int enabled = 0;
  int lastApplied = 0;
  EXPECT_EQ(dmg::ChooseSystem(&enabled, nullptr), &enabled);  // no hit yet: the enabled system alone is enough
  EXPECT_EQ(dmg::ChooseSystem(&enabled, &lastApplied), &enabled);
  EXPECT_EQ(dmg::ChooseSystem(nullptr, &lastApplied), &lastApplied);
  EXPECT_EQ(dmg::ChooseSystem(nullptr, nullptr), nullptr);
}

TEST(ScenarioDamageRules, PrecheckRefusesInOrderServerThreadSystemLookupCallable) {
  dmg::Environment env;
  EXPECT_EQ(dmg::Precheck(env), dmg::Refusal::kNotServer);
  env.server = true;
  EXPECT_EQ(dmg::Precheck(env), dmg::Refusal::kNotGameThread);
  env.gameThread = true;
  EXPECT_EQ(dmg::Precheck(env), dmg::Refusal::kNoSystem);
  env.haveSystem = true;
  EXPECT_EQ(dmg::Precheck(env), dmg::Refusal::kNoLookup);
  env.lookupReady = true;
  EXPECT_EQ(dmg::Precheck(env), dmg::Refusal::kNotCallable);
  env.callable = true;
  EXPECT_EQ(dmg::Precheck(env), dmg::Refusal::kNone);
  env.server = false;
  EXPECT_EQ(dmg::Precheck(env), dmg::Refusal::kNotServer);
}

TEST(ScenarioDamageRules, OccupiedSlotsNamesOnlyTheSlotsThatHoldAPlayer) {
  Fake fake;
  EXPECT_EQ(dmg::OccupiedSlots(fake.game.data()), "2");
  fake.SetSlot(0, kSlotGeneration, kSlotValue);
  fake.SetSlot(1, kSlotGeneration, ov::kSlotValueNone);  // a generation with no record is empty
  EXPECT_EQ(dmg::OccupiedSlots(fake.game.data()), "0,2");
  Fake none;
  none.SetSlot(kOccupiedSlot, ov::kSlotGenNone, kSlotValue);
  EXPECT_EQ(dmg::OccupiedSlots(none.game.data()), "none");
}

// ---- run -----------------------------------------------------------------------------------------------------------------------------

TEST(ScenarioDamageRun, CallsTheDamageOnceWithTheSlotsHandleAndReadsTheRowBack) {
  Fake fake;
  const dmg::Outcome out = RunOn(fake, RequestFor(kOccupiedSlot, kAmount));
  ASSERT_EQ(out.refusal, dmg::Refusal::kNone);
  EXPECT_EQ(fake.call.count, 1);
  EXPECT_EQ(fake.call.self, fake.system.data());
  EXPECT_EQ(fake.call.handle, kHandle);
  EXPECT_FLOAT_EQ(fake.call.damage, kAmount);
  EXPECT_EQ(fake.call.source, kSource);
  EXPECT_EQ(fake.call.part, kTorsoWord);
  EXPECT_EQ(out.slotWord, kOccupiedSlot | (static_cast<std::uint32_t>(kSlotGeneration) << ov::kSlotGenShift));
  EXPECT_EQ(out.damageable, kHandle);
  EXPECT_FLOAT_EQ(out.before.shield, kShield);
  EXPECT_FLOAT_EQ(out.before.health, kHealth);
  EXPECT_FLOAT_EQ(out.after.shield, kShield - kAmount);
  EXPECT_FLOAT_EQ(out.after.health, kHealth);
  EXPECT_FALSE(out.after.dead);
}

TEST(ScenarioDamageRun, ADamagePastTheShieldReachesHealthInTheReadBack) {
  Fake fake;
  const dmg::Outcome out = RunOn(fake, RequestFor(kOccupiedSlot, kBigAmount));
  ASSERT_EQ(out.refusal, dmg::Refusal::kNone);
  EXPECT_FLOAT_EQ(out.after.shield, 0.0f);
  EXPECT_FLOAT_EQ(out.after.health, kHealth - (kBigAmount - kShield));
}

TEST(ScenarioDamageRun, AnotherKindsRowGetsItsKindAsThePartArgument) {
  Fake fake;
  fake.SetKind(kOtherKind);
  dmg::Request request = RequestFor(kOccupiedSlot, kAmount);
  request.part = dmg::BodyPart::kHead;
  const dmg::Outcome out = RunOn(fake, request);
  ASSERT_EQ(out.refusal, dmg::Refusal::kNone);
  EXPECT_EQ(fake.call.part, kOtherKind);
  EXPECT_EQ(out.partArgument, kOtherKind);
}

TEST(ScenarioDamageRun, AnEmptySlotIsRefusedWithTheOccupiedSlotsAndNoCall) {
  Fake fake;
  const dmg::Outcome out = RunOn(fake, RequestFor(kEmptySlot, kAmount));
  EXPECT_EQ(out.refusal, dmg::Refusal::kEmptySlot);
  EXPECT_EQ(out.occupied, "2");
  EXPECT_EQ(fake.call.count, 0);
}

TEST(ScenarioDamageRun, ASlotWithNoDamageableIsRefusedWithNoCall) {
  Fake fake;
  const dmg::Outcome out = RunOn(fake, RequestFor(kOccupiedSlot, kAmount), &NoHandle);
  EXPECT_EQ(out.refusal, dmg::Refusal::kNoDamageable);
  EXPECT_EQ(fake.call.count, 0);
}

TEST(ScenarioDamageRun, ADeadTargetIsRefusedWithNoCall) {
  Fake fake;
  fake.SetDead();
  const dmg::Outcome out = RunOn(fake, RequestFor(kOccupiedSlot, kAmount));
  EXPECT_EQ(out.refusal, dmg::Refusal::kDead);
  EXPECT_TRUE(out.before.dead);
  EXPECT_EQ(fake.call.count, 0);
}

TEST(ScenarioDamageRun, ALethalDamageReadsBackDead) {
  Fake fake;
  constexpr float kLethal = kShield + kHealth + 1.0f;
  const dmg::Outcome out = RunOn(fake, RequestFor(kOccupiedSlot, kLethal));
  ASSERT_EQ(out.refusal, dmg::Refusal::kNone);
  EXPECT_TRUE(out.after.dead);
}

// ---- records and reply ---------------------------------------------------------------------------------------------------------------

TEST(ScenarioDamageRecord, TheAppliedRecordCarriesTheRequestAndThePoolsBeforeAndAfter) {
  Fake fake;
  const dmg::Request request = RequestFor(kOccupiedSlot, kAmount);
  const dmg::Outcome out = RunOn(fake, request);
  const std::string line = dmg::AppliedRecord(request, out, true);
  EXPECT_EQ(line.rfind("[NEVR.SCENARIO] damage applied ", 0), 0u) << line;
  for (const char* field : {"slot=2 ", "damageable=0x00030001 ", "amount=25.000 ", "source=0x41d2d7311b3a020c ", "part=torso ",
                            "part_symbol=0xe32dc7ced69d57bf ", "pass_through=on ", "shield_before=40.000 ", "health_before=100.000 ",
                            "shield_after=15.000 ", "health_after=100.000 ", "dead_after=false ", "occupied=2 "}) {
    EXPECT_NE(line.find(field), std::string::npos) << field << " in " << line;
  }
  EXPECT_NE(line.find("ProcessDamageServer took the damage"), std::string::npos) << line;
  EXPECT_NE(dmg::AppliedRecord(request, out, false).find("pass_through=off "), std::string::npos);
}

TEST(ScenarioDamageRecord, TheRefusedRecordNamesTheReasonAndTheOccupiedSlots) {
  Fake fake;
  const dmg::Request request = RequestFor(kEmptySlot, kAmount);
  const dmg::Outcome out = RunOn(fake, request);
  const std::string line = dmg::RefusedRecord(request, out);
  EXPECT_EQ(line.rfind("[NEVR.SCENARIO] damage refused slot=3 reason=empty_slot occupied=2 ", 0), 0u) << line;
  const std::string error = dmg::RefusalError(request, out);
  EXPECT_NE(error.find("occupied slots: 2"), std::string::npos) << error;
}

TEST(ScenarioDamageRecord, EveryRefusalHasItsOwnReasonToken) {
  EXPECT_STREQ(dmg::RefusalReason(dmg::Refusal::kNotServer), "not_server");
  EXPECT_STREQ(dmg::RefusalReason(dmg::Refusal::kNoSystem), "no_damageable_system");
  EXPECT_STREQ(dmg::RefusalReason(dmg::Refusal::kNoLookup), "lookup_not_installed");
  EXPECT_STREQ(dmg::RefusalReason(dmg::Refusal::kNotCallable), "prologue_mismatch");
  EXPECT_STREQ(dmg::RefusalReason(dmg::Refusal::kNoDamageable), "no_damageable");
  EXPECT_STREQ(dmg::RefusalReason(dmg::Refusal::kDead), "already_dead");
  EXPECT_STREQ(dmg::RefusalReason(dmg::Refusal::kFaulted), "faulted");
  EXPECT_STREQ(dmg::RefusalReason(dmg::Refusal::kNotGameThread), "not_game_thread");
}

TEST(ScenarioDamageRecord, TheReplyCarriesThePoolsAsNumbers) {
  Fake fake;
  const dmg::Request request = RequestFor(kOccupiedSlot, kAmount);
  const dmg::Outcome out = RunOn(fake, request);
  const nlohmann::json reply = dmg::AppliedReply(request, out, true);
  EXPECT_TRUE(reply["ok"].get<bool>());
  EXPECT_EQ(reply["slot"].get<std::uint32_t>(), kOccupiedSlot);
  EXPECT_EQ(reply["damageable"].get<std::string>(), "0x00030001");
  EXPECT_EQ(reply["part_symbol"].get<std::string>(), "0xe32dc7ced69d57bf");
  EXPECT_TRUE(reply["pass_through"].get<bool>());
  EXPECT_FLOAT_EQ(reply["before"]["shield"].get<float>(), kShield);
  EXPECT_FLOAT_EQ(reply["after"]["shield"].get<float>(), kShield - kAmount);
  EXPECT_FALSE(reply["after"]["dead"].get<bool>());
  EXPECT_EQ(reply["occupied"].get<std::string>(), "2");
}

// The damageable system the op reads is recorded when the game enables it and forgotten when the game disables it
// (runtime/combat/bindings/damageable_enable_pass_entry.h), so the op needs no prior hit. The entries and the install order run here,
// natively, on fakes.
namespace {

// ---- the damageable enable pass-through (runtime/combat/bindings/damageable_enable_pass_entry.h): the system is recorded when the game
// enables it, the stock function runs with the same argument, and the install order is the shared one

namespace de = nevr_combat::binding_damageable_enable;
namespace slot = nevr_combat::binding_pass_through;

constexpr std::uint8_t kEnableFlipMask = 0xffu;  // XOR with this changes every bit of the byte it touches

constexpr std::uintptr_t kEnableStockResult = 0x5a5a;

struct EnableRecord {
  int calls = 0;
  void* system = nullptr;
  void* recordedDuringCall = nullptr;
};

EnableRecord g_enableRec;
int g_newSystemCalls = 0;
std::uint64_t g_newSystemEnables = 0;

std::uintptr_t FakeEnableStock(void* system) {
  ++g_enableRec.calls;
  g_enableRec.system = system;
  g_enableRec.recordedDuringCall = de::g_enabled_system.load();
  return kEnableStockResult;
}

void FakeNewSystem(std::uint64_t enables) {
  ++g_newSystemCalls;
  g_newSystemEnables = enables;
}

struct EnableGuard {
  EnableGuard() { Reset(&FakeEnableStock); }
  ~EnableGuard() { Reset(nullptr); }
  static void Reset(de::StockEnableFn stock) {
    g_enableRec = EnableRecord{};
    g_newSystemCalls = 0;
    g_newSystemEnables = 0;
    de::g_stock_enable = stock;
    de::g_enabled_system.store(nullptr);
    de::g_enables.store(0);
    de::g_on_new_system = stock == nullptr ? nullptr : &FakeNewSystem;
  }
};

TEST(DamageableEnablePassThrough, TheEnabledSystemIsRecordedBeforeTheStockCallWhichGetsTheSameArgumentAndItsResultIsReturned) {
  EnableGuard guard;
  int system = 0;
  EXPECT_EQ(de::DamageableEnablePassThroughEntry(&system), kEnableStockResult);
  EXPECT_EQ(g_enableRec.calls, 1);
  EXPECT_EQ(g_enableRec.system, static_cast<void*>(&system));
  EXPECT_EQ(g_enableRec.recordedDuringCall, static_cast<void*>(&system));
  EXPECT_EQ(de::g_enabled_system.load(), static_cast<void*>(&system));
}

TEST(DamageableEnablePassThrough, ANewSystemIsAnnouncedOnceWithTheEnableCountAndALaterEnableReplacesIt) {
  EnableGuard guard;
  int first = 0;
  int second = 0;
  de::DamageableEnablePassThroughEntry(&first);
  EXPECT_EQ(g_newSystemCalls, 1);
  EXPECT_EQ(g_newSystemEnables, 1u);
  de::DamageableEnablePassThroughEntry(&first);  // the same system enabled again: counted, not announced
  EXPECT_EQ(g_newSystemCalls, 1);
  EXPECT_EQ(de::g_enables.load(), 2u);
  de::DamageableEnablePassThroughEntry(&second);
  EXPECT_EQ(g_newSystemCalls, 2);
  EXPECT_EQ(g_newSystemEnables, 3u);
  EXPECT_EQ(de::g_enabled_system.load(), static_cast<void*>(&second));
}

TEST(DamageableEnablePassThrough, WithNoStockFunctionNothingIsRecorded) {
  EnableGuard guard;
  de::g_stock_enable = nullptr;
  int system = 0;
  EXPECT_EQ(de::DamageableEnablePassThroughEntry(&system), 0u);
  EXPECT_EQ(de::g_enabled_system.load(), nullptr);
  EXPECT_EQ(de::g_enables.load(), 0u);
  EXPECT_EQ(g_newSystemCalls, 0);
}

struct EnableInstallFake {
  targets::Prologue image{};
  bool attachResult = true;
  int attachCalls = 0;
  int refuseCalls = 0;
  std::uintptr_t slotValueAtAttach = 0;
  std::uintptr_t refusedTarget = 0;
};

EnableInstallFake EnablePinned() {
  EnableInstallFake e;
  e.image = targets::kDamageableEnablePrologue;
  return e;
}

bool EnableInstall(EnableInstallFake& e, void* resolved) {
  return slot::InstallPassThroughSlot(
      de::g_stock_enable,
      [resolved]() -> void* { return resolved; },
      [](void* at) -> bool { return de::FirstPrologueDifference(static_cast<const std::uint8_t*>(at), targets::kDamageableEnablePrologue) == targets::kPrologueBytes; },
      [&e](de::StockEnableFn* slot, const char* /*name*/) -> bool {
        ++e.attachCalls;
        e.slotValueAtAttach = reinterpret_cast<std::uintptr_t>(*slot);
        if (!e.attachResult) return false;
        *slot = &FakeEnableStock;
        return true;
      },
      [&e](void* at) {
        ++e.refuseCalls;
        e.refusedTarget = reinterpret_cast<std::uintptr_t>(at);
      },
      de::kEnableHookName);
}

// The pin is the 16 bytes read at 0x140d19080: seven register pushes (11 bytes), then the first five of LEA RBP,[RSP-0xe0].
TEST(DamageableEnableInstall, ThePinIsTheFunctionsSevenPushesAndTheStartOfItsFrameSetup) {
  constexpr std::uint64_t kEnableVaRead = 0x140d19080;
  constexpr std::uint8_t kPushes[] = {0x40, 0x55, 0x53, 0x56, 0x57, 0x41, 0x54, 0x41, 0x56, 0x41, 0x57};
  constexpr std::uint8_t kLeaRbpStart[] = {0x48, 0x8d, 0xac, 0x24, 0x20};
  static_assert(std::size(kPushes) + std::size(kLeaRbpStart) == targets::kPrologueBytes);
  EXPECT_EQ(targets::kDamageableEnable, kEnableVaRead);
  EXPECT_TRUE(std::equal(std::begin(kPushes), std::end(kPushes), targets::kDamageableEnablePrologue.begin()));
  EXPECT_TRUE(std::equal(std::begin(kLeaRbpStart), std::end(kLeaRbpStart), targets::kDamageableEnablePrologue.begin() + std::size(kPushes)));
}

TEST(DamageableEnableInstall, AChangedPrologueByteRefusesBeforeAnyAttach) {
  for (std::size_t i = 0; i < targets::kPrologueBytes; ++i) {
    SCOPED_TRACE(i);
    de::g_stock_enable = nullptr;
    EnableInstallFake e = EnablePinned();
    e.image[i] = static_cast<std::uint8_t>(e.image[i] ^ kEnableFlipMask);
    EXPECT_EQ(de::FirstPrologueDifference(e.image.data(), targets::kDamageableEnablePrologue), i);
    EXPECT_FALSE(EnableInstall(e, e.image.data()));
    EXPECT_EQ(e.attachCalls, 0);
    EXPECT_EQ(e.refuseCalls, 1);
    EXPECT_EQ(e.refusedTarget, reinterpret_cast<std::uintptr_t>(e.image.data()));
    EXPECT_TRUE(de::g_stock_enable == nullptr);
  }
  de::g_stock_enable = nullptr;
}

TEST(DamageableEnableInstall, ThePinnedPrologueIsPublishedBeforeTheAttachAndTheTrampolineIsKept) {
  de::g_stock_enable = nullptr;
  EnableInstallFake e = EnablePinned();
  EXPECT_TRUE(EnableInstall(e, e.image.data()));
  EXPECT_EQ(e.attachCalls, 1);
  EXPECT_EQ(e.refuseCalls, 0);
  EXPECT_EQ(e.slotValueAtAttach, reinterpret_cast<std::uintptr_t>(e.image.data()));
  EXPECT_TRUE(de::g_stock_enable == &FakeEnableStock);
  de::g_stock_enable = nullptr;
}

TEST(DamageableEnableInstall, ARefusedAttachClearsTheSlot) {
  de::g_stock_enable = nullptr;
  EnableInstallFake e = EnablePinned();
  e.attachResult = false;
  EXPECT_FALSE(EnableInstall(e, e.image.data()));
  EXPECT_EQ(e.attachCalls, 1);
  EXPECT_TRUE(de::g_stock_enable == nullptr);
}

// ---- the disable pass-through: the recorded system is forgotten before the stock call takes it down, another system is left alone, and
// every argument and the result pass through unchanged

constexpr std::uintptr_t kDisableStockResult = 0x6b6b;
constexpr std::uint64_t kDisableA2 = 0x22;
constexpr std::uint64_t kDisableA3 = 0x33;
constexpr std::uint64_t kDisableA4 = 0x44;

struct DisableRecord {
  int calls = 0;
  void* system = nullptr;
  std::uint64_t a2 = 0;
  std::uint64_t a3 = 0;
  std::uint64_t a4 = 0;
  void* recordedDuringCall = nullptr;
};

DisableRecord g_disableRec;

std::uintptr_t FakeDisableStock(void* system, std::uint64_t a2, std::uint64_t a3, std::uint64_t a4) {
  ++g_disableRec.calls;
  g_disableRec.system = system;
  g_disableRec.a2 = a2;
  g_disableRec.a3 = a3;
  g_disableRec.a4 = a4;
  g_disableRec.recordedDuringCall = de::g_enabled_system.load();
  return kDisableStockResult;
}

struct DisableGuard {
  DisableGuard() {
    g_disableRec = DisableRecord{};
    de::g_stock_disable = &FakeDisableStock;
    de::g_enabled_system.store(nullptr);
  }
  ~DisableGuard() {
    de::g_stock_disable = nullptr;
    de::g_enabled_system.store(nullptr);
  }
};

TEST(DamageableDisablePassThrough, TheRecordedSystemIsForgottenBeforeTheStockCallWhichGetsEveryArgumentAndItsResultIsReturned) {
  DisableGuard guard;
  int system = 0;
  de::g_enabled_system.store(&system);
  EXPECT_EQ(de::DamageableDisablePassThroughEntry(&system, kDisableA2, kDisableA3, kDisableA4), kDisableStockResult);
  EXPECT_EQ(g_disableRec.calls, 1);
  EXPECT_EQ(g_disableRec.system, static_cast<void*>(&system));
  EXPECT_EQ(g_disableRec.a2, kDisableA2);
  EXPECT_EQ(g_disableRec.a3, kDisableA3);
  EXPECT_EQ(g_disableRec.a4, kDisableA4);
  EXPECT_EQ(g_disableRec.recordedDuringCall, nullptr);
  EXPECT_EQ(de::g_enabled_system.load(), nullptr);
}

TEST(DamageableDisablePassThrough, AnotherSystemsDisableLeavesTheRecordedOneAlone) {
  DisableGuard guard;
  int recorded = 0;
  int other = 0;
  de::g_enabled_system.store(&recorded);
  de::DamageableDisablePassThroughEntry(&other, kDisableA2, kDisableA3, kDisableA4);
  EXPECT_EQ(g_disableRec.calls, 1);
  EXPECT_EQ(de::g_enabled_system.load(), static_cast<void*>(&recorded));
}

TEST(DamageableDisablePassThrough, WithNoStockFunctionNothingIsForgotten) {
  DisableGuard guard;
  de::g_stock_disable = nullptr;
  int system = 0;
  de::g_enabled_system.store(&system);
  EXPECT_EQ(de::DamageableDisablePassThroughEntry(&system, kDisableA2, kDisableA3, kDisableA4), 0u);
  EXPECT_EQ(de::g_enabled_system.load(), static_cast<void*>(&system));
}

// The disable's pin is the 16 bytes read at 0x140d18790: four whole instructions.
TEST(DamageableDisableInstall, ThePinIsPushRbxSubRspMovRbxRcxAndTheLoadOfThisPlus0x80) {
  constexpr std::uint64_t kDisableVaRead = 0x140d18790;
  constexpr std::uint8_t kPushRbx[] = {0x40, 0x53};
  constexpr std::uint8_t kSubRsp30[] = {0x48, 0x83, 0xec, 0x30};
  constexpr std::uint8_t kMovRbxRcx[] = {0x48, 0x8b, 0xd9};
  constexpr std::uint8_t kMovRcxThis80[] = {0x48, 0x8b, 0x89, 0x80, 0x00, 0x00, 0x00};
  static_assert(std::size(kPushRbx) + std::size(kSubRsp30) + std::size(kMovRbxRcx) + std::size(kMovRcxThis80) == targets::kPrologueBytes);
  EXPECT_EQ(targets::kDamageableDisable, kDisableVaRead);
  auto at = targets::kDamageableDisablePrologue.begin();
  EXPECT_TRUE(std::equal(std::begin(kPushRbx), std::end(kPushRbx), at));
  at += std::size(kPushRbx);
  EXPECT_TRUE(std::equal(std::begin(kSubRsp30), std::end(kSubRsp30), at));
  at += std::size(kSubRsp30);
  EXPECT_TRUE(std::equal(std::begin(kMovRbxRcx), std::end(kMovRbxRcx), at));
  at += std::size(kMovRbxRcx);
  EXPECT_TRUE(std::equal(std::begin(kMovRcxThis80), std::end(kMovRcxThis80), at));
}

TEST(DamageableDisableInstall, EachChangedPrologueByteIsTheFirstDifferenceAgainstTheDisablePin) {
  for (std::size_t i = 0; i < targets::kPrologueBytes; ++i) {
    SCOPED_TRACE(i);
    targets::Prologue image = targets::kDamageableDisablePrologue;
    image[i] = static_cast<std::uint8_t>(image[i] ^ kEnableFlipMask);
    EXPECT_EQ(de::FirstPrologueDifference(image.data(), targets::kDamageableDisablePrologue), i);
  }
  EXPECT_EQ(de::FirstPrologueDifference(targets::kDamageableDisablePrologue.data(), targets::kDamageableDisablePrologue),
            targets::kPrologueBytes);
}

}  // namespace
