// cooldown_node_use_rules_test.cpp: the cooldown-node observer's pins and decisions (src/combat/item_use/cooldown_node_use_rules.h) on a
// fake game image: one flat byte buffer holds a node, its node data and the words the pins name, and a reader that copies from it stands
// in for the game's memory. Each case names the decision it proves. The pinned bytes and offsets are compared with an independent decode
// written here, not with the header. The binding that installs the detour is src/combat/item_use/cooldown_node_use.cpp (Windows only,
// installed in the game).

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "combat/item_use/cooldown_node_use_rules.h"
#include "combat/item_use/cooldown_node_use_targets.h"

namespace {

namespace cn = nevr_combat_item_use::cooldown_node;
namespace oc = nevr_combat::overcharge;

// ---- the fake image

constexpr std::uint64_t kBase = 0x100000;  // the address the buffer stands at
constexpr std::size_t kImageBytes = 0x1000;
constexpr std::uint64_t kNode = kBase;          // the node object
constexpr std::uint64_t kData = kBase + 0x400;  // the node data its pointer names
// The offsets as the game's instructions give them (MOV RAX,[RCX+0x18]; MOV RBX,[RCX+0xb0]; CMP byte [RBX+5],0; MOVZX EAX,byte [RBX+6]).
constexpr std::uint64_t kStateField = 0x18, kDataField = 0xb0, kHandleField = 0, kModeField = 5, kActivatedField = 6;

constexpr std::size_t kOriginalStep = 0, kLocalStep = 1, kSinkStep = 2;
constexpr std::size_t kChangedByte = 2;  // the byte the mismatch test changes
constexpr std::uint64_t kLoadedVa = 0x7ff79f1d8f40ull;  // the hooked address in a loaded image
constexpr std::uint8_t kFlipMask = 0xff;
constexpr std::size_t kStepCount = 3;  // original, local facts, sink
constexpr std::size_t kRefusalCount = 10;  // every Refusal value
constexpr std::size_t kPrologueBytes = 15;  // four whole instructions
constexpr std::uint32_t kExpectedRva = 0xdd8f40;  // 0x140dd8f40 minus the image base
constexpr std::uint64_t kSendState = 1;
constexpr std::uint64_t kWaitState = 2;
constexpr std::uint16_t kLocalSlot = 0;       // the local player's slot
constexpr std::uint16_t kLocalGeneration = 7;
constexpr unsigned kGenerationShift = 16;  // a handle's generation is its high 16 bits
constexpr std::uint32_t kLocalHandle = (static_cast<std::uint32_t>(kLocalGeneration) << kGenerationShift) | kLocalSlot;
constexpr std::uint32_t kOtherHandle = 3;     // another player's slot
constexpr std::uint32_t kOtherGeneration = 0x55;  // a generation the local slot is not under
constexpr std::uint8_t kCooldownMode = 1;     // any non-zero mode byte: the node sends the cooldown message
constexpr std::uint8_t kOddMode = 5;
constexpr std::uint8_t kOddActivated = 9;
constexpr std::uint32_t kHighIndexBits = 0x1234;  // bits above the index's 16
constexpr std::uint32_t kOwnDamageable = 10;  // the local player's damageable handle (the rig's: a hit on the player carried 0x0a)
constexpr std::uint32_t kFindNotFound = 0xffff;  // what the damageable system's find writes for an actor it holds nothing for
constexpr std::uint32_t kRigEquipmentIndex = 25;  // the equipment index the rig's use named instead
constexpr std::uint64_t kPowerBoost = 0xc8c33e48386618b6ULL;  // CSymbol64Hash("buff")
constexpr std::uint64_t kHeal = 0xc8c33e4832761fbcULL;        // CSymbol64Hash("heal")
constexpr std::uint64_t kSmoke = 0xe32dc7c9d4804fb5ULL;       // CSymbol64Hash("smoke"): UMBRAL VEIL
constexpr std::uint64_t kPoint = 0xe32dc7cad6864aa4ULL;       // CSymbol64Hash("point"): POINT

class Image {
 public:
  Image() : bytes_(kImageBytes, 0) {
    Put64(kNode + kDataField, kData);
    SetNode(kSendState, kLocalHandle, 0, 1);
  }
  void SetNode(std::uint64_t state, std::uint32_t handle, std::uint8_t mode, std::uint8_t activated) {
    Put64(kNode + kStateField, state);
    Put32(kData + kHandleField, handle);
    bytes_[kData - kBase + kModeField] = mode;
    bytes_[kData - kBase + kActivatedField] = activated;
  }
  void SetState(std::uint64_t state) { Put64(kNode + kStateField, state); }
  bool operator()(std::uint64_t address, void* out, std::size_t size) {
    ++reads;
    if (address < kBase || address - kBase + size > bytes_.size()) return false;
    std::memcpy(out, bytes_.data() + (address - kBase), size);
    return true;
  }
  std::size_t reads = 0;

 private:
  void Put32(std::uint64_t a, std::uint32_t v) { std::memcpy(bytes_.data() + (a - kBase), &v, sizeof v); }
  void Put64(std::uint64_t a, std::uint64_t v) { std::memcpy(bytes_.data() + (a - kBase), &v, sizeof v); }
  std::vector<std::uint8_t> bytes_;
};

cn::LocalFacts Local(std::uint64_t tac = kPowerBoost) {
  cn::LocalFacts facts;
  facts.slotHandle = kLocalHandle;
  facts.tacMod = tac;
  facts.damageable = kOwnDamageable;
  return facts;
}

cn::Decision DecideFor(Image& image, const cn::LocalFacts& local) {
  return cn::DecideLocalUse(cn::ReadNode(image, kNode), local);
}

// ---- the pins

TEST(CooldownNodePins, AddressAndPrologueAreTheOnesRead) {
  EXPECT_EQ(cn::kEnterRva, kExpectedRva);
  EXPECT_EQ(cn::kEnterVa, 0x140dd8f40ull);
  // The bytes at 0x140dd8f40 as ReVault's disassembly printed them: four whole instructions, 15 bytes.
  const std::array<std::uint8_t, kPrologueBytes> read = {0x48, 0x89, 0x5c, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x20, 0x57, 0x48, 0x83, 0xec, 0x30};
  EXPECT_EQ(cn::kPrologueSize, read.size());
  EXPECT_EQ(cn::kPrologue, read);
  EXPECT_TRUE(cn::CheckPrologue(read).matched);
}

TEST(CooldownNodePins, OneChangedByteIsAMismatchAtThatByte) {
  cn::Prologue wrong = cn::kPrologue;
  wrong[cn::kPrologueSize - 1] ^= kFlipMask;
  const cn::PrologueVerdict verdict = cn::CheckPrologue(wrong);
  EXPECT_FALSE(verdict.matched);
  EXPECT_EQ(verdict.firstDifference, cn::kPrologueSize - 1);
}

TEST(CooldownNodePins, TheNodeOffsetsAreTheOnesTheInstructionsGive) {
  EXPECT_EQ(cn::kNodeStateOffset, kStateField);
  EXPECT_EQ(cn::kNodeDataPointer, kDataField);
  EXPECT_EQ(cn::kNodeDataHandleOffset, kHandleField);
  EXPECT_EQ(cn::kNodeDataModeOffset, kModeField);
  EXPECT_EQ(cn::kNodeDataActivatedOffset, kActivatedField);
  EXPECT_EQ(cn::kStateSend, kSendState);
  EXPECT_EQ(cn::kModeActivate, 0u);
}

TEST(CooldownNodePins, ThePowerBoostTacModIsTheBuffSymbol) { EXPECT_EQ(cn::kPowerBoostTacMod, kPowerBoost); }

TEST(CooldownNodePins, TheUmbralVeilAndPointTacModsAreTheSmokeAndPointSymbols) {
  EXPECT_EQ(cn::kUmbralVeilTacMod, kSmoke);
  EXPECT_EQ(cn::kPointTacMod, kPoint);
}

TEST(CooldownNodePins, EachTrackedTacModNamesItsOwnAbilityAndAnyOtherNamesNone) {
  EXPECT_EQ(cn::AbilityOfTacMod(kPowerBoost), cn::Ability::kOvercharge);
  EXPECT_EQ(cn::AbilityOfTacMod(kSmoke), cn::Ability::kVeil);
  EXPECT_EQ(cn::AbilityOfTacMod(kPoint), cn::Ability::kPoint);
  EXPECT_EQ(cn::AbilityOfTacMod(kHeal), cn::Ability::kNone);
  EXPECT_EQ(cn::AbilityOfTacMod(0), cn::Ability::kNone);
}

// ---- the node

TEST(CooldownNodeRead, ASendStateNodeGivesItsHandleModeAndActivatedByte) {
  Image image;
  image.SetNode(kSendState, kOtherHandle, kOddMode, kOddActivated);
  const std::optional<cn::Node> node = cn::ReadNode(image, kNode);
  ASSERT_TRUE(node.has_value());
  EXPECT_EQ(node->state, kSendState);
  EXPECT_EQ(node->handle, kOtherHandle);
  EXPECT_EQ(node->mode, kOddMode);
  EXPECT_EQ(node->activated, kOddActivated);
}

TEST(CooldownNodeRead, ANodeInAnyOtherStateIsReadForItsStateOnly) {
  Image image;
  image.SetState(kWaitState);
  image.reads = 0;
  const std::optional<cn::Node> node = cn::ReadNode(image, kNode);
  ASSERT_TRUE(node.has_value());
  EXPECT_EQ(node->state, kWaitState);
  EXPECT_EQ(image.reads, 1u);  // the state word, nothing of the node data
}

TEST(CooldownNodeRead, ANullNodeOrAnUnreadableOneIsNullopt) {
  Image image;
  EXPECT_FALSE(cn::ReadNode(image, 0).has_value());
  EXPECT_FALSE(cn::ReadNode(image, kBase + kImageBytes).has_value());
}

TEST(CooldownNodeRead, ANodeWhoseDataPointerIsNullIsNullopt) {
  Image broken;
  // A node whose data pointer reads as zero.
  struct Zeroed {
    Image& base;
    bool operator()(std::uint64_t address, void* out, std::size_t size) {
      if (address == kNode + kDataField && size == sizeof(std::uint64_t)) {
        std::memset(out, 0, size);
        return true;
      }
      return base(address, out, size);
    }
  } read{broken};
  EXPECT_FALSE(cn::ReadNode(read, kNode).has_value());
}

// ---- the decision

TEST(CooldownNodeDecision, TheLocalPlayersPowerBoostActivationIsAUse) {
  Image image;
  const cn::Decision decision = DecideFor(image, Local());
  ASSERT_EQ(decision.refusal, cn::Refusal::kNone);
  EXPECT_EQ(decision.ability, cn::Ability::kOvercharge);
  EXPECT_EQ(decision.use.damageable, kOwnDamageable);
  EXPECT_EQ(decision.use.seconds, cn::kPowerBoostSeconds);
  EXPECT_EQ(decision.use.drPermille, oc::kServerDamageReductionPermille);
  EXPECT_FALSE(decision.use.rez);
}

TEST(CooldownNodeDecision, TheLocalPlayersUmbralVeilActivationIsAVeilUse) {
  Image image;
  const cn::Decision decision = DecideFor(image, Local(kSmoke));
  ASSERT_EQ(decision.refusal, cn::Refusal::kNone);
  EXPECT_EQ(decision.ability, cn::Ability::kVeil);
}

TEST(CooldownNodeDecision, TheLocalPlayersPointActivationIsAPointUse) {
  Image image;
  const cn::Decision decision = DecideFor(image, Local(kPoint));
  ASSERT_EQ(decision.refusal, cn::Refusal::kNone);
  EXPECT_EQ(decision.ability, cn::Ability::kPoint);
}

TEST(CooldownNodeDecision, AVeilOrPointUseNeedsNoLocalDamageableButAPowerBoostUseDoes) {
  for (const std::uint64_t tac : {kSmoke, kPoint}) {
    Image image;
    cn::LocalFacts local = Local(tac);
    local.damageable.reset();
    EXPECT_EQ(DecideFor(image, local).refusal, cn::Refusal::kNone);
  }
}

TEST(CooldownNodeDecision, AVeilOrPointCallIsStillRefusedWhenItIsNotTheLocalPlayersActivation) {
  for (const std::uint64_t tac : {kSmoke, kPoint}) {
    Image image;
    image.SetNode(kSendState, kOtherHandle, 0, 1);
    EXPECT_EQ(DecideFor(image, Local(tac)).refusal, cn::Refusal::kNotLocal);
    image.SetNode(kSendState, kLocalHandle, kCooldownMode, 1);
    EXPECT_EQ(DecideFor(image, Local(tac)).refusal, cn::Refusal::kNotActivate);
    image.SetNode(kSendState, kLocalHandle, 0, 0);
    EXPECT_EQ(DecideFor(image, Local(tac)).refusal, cn::Refusal::kNotActive);
  }
}

// Issue #2966: the rig's use named the equipment index (25) while a hit on the same player carried the damageable handle 0x0a, so the server's
// window never matched. The use names the handle the lookup gave, whatever the equipment index is.
TEST(CooldownNodeDecision, ThePowerBoostUseNamesTheLocalDamageableHandleAndNotTheEquipmentIndex) {
  Image image;
  cn::LocalFacts local = Local();
  local.damageable = kOwnDamageable | (kHighIndexBits << kGenerationShift);  // the whole handle: index and generation
  const cn::Decision decision = DecideFor(image, local);
  ASSERT_EQ(decision.refusal, cn::Refusal::kNone);
  EXPECT_EQ(decision.use.damageable, *local.damageable);
  EXPECT_NE(decision.use.damageable, kRigEquipmentIndex);
}

TEST(CooldownNodeDecision, TheUseIsInsideTheCodecsRange) {
  EXPECT_GE(cn::kPowerBoostSeconds, oc::kMinLinkSeconds);
  EXPECT_LE(cn::kPowerBoostSeconds, oc::kMaxSeconds);
}

TEST(CooldownNodeDecision, ANodeNotInItsSendStateIsNotAUse) {
  Image image;
  image.SetState(kWaitState);
  EXPECT_EQ(DecideFor(image, Local()).refusal, cn::Refusal::kNotSend);
  image.SetState(0);
  EXPECT_EQ(DecideFor(image, Local()).refusal, cn::Refusal::kNotSend);
}

TEST(CooldownNodeDecision, TheCooldownModeIsNotAnActivation) {
  Image image;
  image.SetNode(kSendState, kLocalHandle, kCooldownMode, 1);
  EXPECT_EQ(DecideFor(image, Local()).refusal, cn::Refusal::kNotActivate);
}

TEST(CooldownNodeDecision, AnActivationThatSwitchesTheAbilityOffIsNotAUse) {
  Image image;
  image.SetNode(kSendState, kLocalHandle, 0, 0);
  EXPECT_EQ(DecideFor(image, Local()).refusal, cn::Refusal::kNotActive);
}

TEST(CooldownNodeDecision, AnotherPlayersSlotIsNotThisMachinesUse) {
  Image image;
  image.SetNode(kSendState, kOtherHandle, 0, 1);
  EXPECT_EQ(DecideFor(image, Local()).refusal, cn::Refusal::kNotLocal);
}

TEST(CooldownNodeDecision, TheSlotDecidesAndTheGenerationDoesNot) {
  Image image;
  image.SetNode(kSendState, (kOtherGeneration << kGenerationShift) | kLocalSlot, 0, 1);  // the local slot under another generation
  EXPECT_EQ(DecideFor(image, Local()).refusal, cn::Refusal::kNone);
}

TEST(CooldownNodeDecision, NoLocalSlotHandleIsNotAUse) {
  Image image;
  cn::LocalFacts local = Local();
  local.slotHandle.reset();
  EXPECT_EQ(DecideFor(image, local).refusal, cn::Refusal::kNoLocalHandle);
}

TEST(CooldownNodeDecision, NoReadableTacModIsNotAUse) {
  Image image;
  cn::LocalFacts local = Local();
  local.tacMod.reset();
  EXPECT_EQ(DecideFor(image, local).refusal, cn::Refusal::kNoTacMod);
}

TEST(CooldownNodeDecision, AnAbilityTheRuntimeDoesNotTrackIsNotAUse) {
  Image image;
  EXPECT_EQ(DecideFor(image, Local(kHeal)).refusal, cn::Refusal::kNotTracked);
}

TEST(CooldownNodeDecision, NoLocalDamageableIsNotAUse) {
  Image image;
  cn::LocalFacts local = Local();
  local.damageable.reset();
  EXPECT_EQ(DecideFor(image, local).refusal, cn::Refusal::kNoLocalDamageable);
  local.damageable = oc::kNoDamageable;  // the lookup's ~0 for an empty slot
  EXPECT_EQ(DecideFor(image, local).refusal, cn::Refusal::kNoLocalDamageable);
  local.damageable = kFindNotFound;  // the game's find writes 32-bit 0xffff when it holds no damageable (echovr.exe 0x1402d4e19)
  EXPECT_EQ(DecideFor(image, local).refusal, cn::Refusal::kNoLocalDamageable);
  local.damageable = (kHighIndexBits << kGenerationShift) | kFindNotFound;  // whatever its generation bits
  EXPECT_EQ(DecideFor(image, local).refusal, cn::Refusal::kNoLocalDamageable);
}

TEST(CooldownNodeDecision, AnUnreadableNodeIsNotAUse) {
  EXPECT_EQ(cn::DecideLocalUse(std::nullopt, Local()).refusal, cn::Refusal::kUnreadable);
}

TEST(CooldownNodeDecision, EveryRefusalHasItsOwnName) {
  const std::array<cn::Refusal, kRefusalCount> all = {cn::Refusal::kNone,        cn::Refusal::kUnreadable,   cn::Refusal::kNotSend,
                                           cn::Refusal::kNotActivate, cn::Refusal::kNotActive,    cn::Refusal::kNoLocalHandle,
                                           cn::Refusal::kNotLocal,    cn::Refusal::kNoTacMod,     cn::Refusal::kNotTracked,
                                           cn::Refusal::kNoLocalDamageable};
  std::vector<std::string> names;
  for (const cn::Refusal why : all) names.emplace_back(cn::RefusalName(why));
  for (std::size_t i = 0; i < names.size(); ++i) {
    EXPECT_NE(names[i], "unknown");
    for (std::size_t j = i + 1; j < names.size(); ++j) EXPECT_NE(names[i], names[j]);
  }
}

TEST(CooldownNodeDecision, OnlyANotSendCallIsOrdinary) {
  EXPECT_TRUE(cn::IsOrdinaryRefusal(cn::Refusal::kNotSend));
  EXPECT_FALSE(cn::IsOrdinaryRefusal(cn::Refusal::kNotLocal));
  EXPECT_FALSE(cn::IsOrdinaryRefusal(cn::Refusal::kUnreadable));
}

TEST(CooldownNodeDecision, AUseIsKeptOverALaterRefusalAndAnythingElseIsReplaced) {
  cn::Decision use;
  use.refusal = cn::Refusal::kNone;
  cn::Decision refusal;
  refusal.refusal = cn::Refusal::kNotTracked;
  EXPECT_FALSE(cn::ReplacesStored(use, refusal));
  EXPECT_TRUE(cn::ReplacesStored(use, use));
  EXPECT_TRUE(cn::ReplacesStored(refusal, use));
  EXPECT_TRUE(cn::ReplacesStored(refusal, refusal));
}

// ---- the observer

constexpr std::int64_t kStatus = -1;  // the node's status word: Enter's init path returns -1 (0x140dd90d6)

TEST(CooldownNodeObserve, TheGamesCallRunsFirstTheStateIsReadBeforeItAndTheSinkGetsTheDecisionAfterIt) {
  static std::vector<std::string> order;
  static cn::Decision seen;
  static cn::Node seenNode;
  order.clear();
  Image image;
  cn::UseSink sink = [](const cn::Node& node, const cn::LocalFacts&, const cn::Decision& decision) noexcept {
    order.push_back("sink");
    seen = decision;
    seenNode = node;
  };
  const std::int64_t result = cn::ObserveCall(
      kNode,
      [&] {
        order.push_back("original");
        image.SetState(kWaitState);  // the game's send moves the node on, as 0x140dd9071 does
        return kStatus;
      },
      image,
      [&] {
        order.push_back("local");
        return Local();
      },
      sink);
  ASSERT_EQ(order.size(), kStepCount);
  EXPECT_EQ(order[kOriginalStep], "original");  // the game's call is never delayed by the observer
  EXPECT_EQ(order[kLocalStep], "local");     // the player's records are read after the call, as EquipInit's observer reads its record
  EXPECT_EQ(order[kSinkStep], "sink");
  EXPECT_EQ(result, kStatus);       // the game's own return value
  EXPECT_EQ(seen.refusal, cn::Refusal::kNone);  // decided from the state read BEFORE the call, which had moved it to 2 by now
  EXPECT_EQ(seenNode.state, kSendState);
  EXPECT_EQ(seen.use.seconds, cn::kPowerBoostSeconds);
}

TEST(CooldownNodeObserve, ACallInTheWaitStateHandsNothingAndReadsNoLocalFacts) {
  static int sinks;
  sinks = 0;
  Image image;
  image.SetState(kWaitState);
  int locals = 0;
  const std::int64_t result = cn::ObserveCall(
      kNode, [&] { return std::int64_t{0}; }, image,
      [&] {
        ++locals;
        return Local();
      },
      [](const cn::Node&, const cn::LocalFacts&, const cn::Decision&) noexcept { ++sinks; });
  EXPECT_EQ(result, 0);
  EXPECT_EQ(sinks, 0);
  EXPECT_EQ(locals, 0);
}

TEST(CooldownNodeObserve, ANullSinkStillRunsTheOriginalReturnsItsResultAndReadsNothing) {
  Image image;
  int calls = 0;
  const std::int64_t result = cn::ObserveCall(
      kNode,
      [&] {
        ++calls;
        return kStatus;
      },
      image, [] { return Local(); }, nullptr);
  EXPECT_EQ(calls, 1);
  EXPECT_EQ(result, kStatus);
  EXPECT_EQ(image.reads, 0u);
}

TEST(CooldownNodeObserve, ANullNodeStillRunsTheOriginalAndTheSinkSaysUnreadable) {
  static cn::Refusal refusal;
  refusal = cn::Refusal::kNone;
  Image image;
  int calls = 0;
  const std::int64_t result = cn::ObserveCall(
      0,
      [&] {
        ++calls;
        return kStatus;
      },
      image, [] { return Local(); },
      [](const cn::Node&, const cn::LocalFacts&, const cn::Decision& d) noexcept { refusal = d.refusal; });
  EXPECT_EQ(calls, 1);
  EXPECT_EQ(result, kStatus);
  EXPECT_EQ(refusal, cn::Refusal::kUnreadable);
}

// ---- the install lines (Rule 6)

TEST(CooldownNodeLines, TheAppliedLineNamesTheHookItsAddressAndItsRva) {
  const std::string line = cn::AppliedLine(kLoadedVa);
  EXPECT_NE(line.find("[NEVR.COMBAT] hook applied"), std::string::npos);
  EXPECT_NE(line.find("module=cooldown_node_use"), std::string::npos);
  EXPECT_NE(line.find("name=AbilityCooldownNodeEnter"), std::string::npos);
  EXPECT_NE(line.find("va=0x7ff79f1d8f40"), std::string::npos);
  EXPECT_NE(line.find("rva=0xdd8f40"), std::string::npos);
}

TEST(CooldownNodeLines, AMismatchLineCarriesTheExpectedAndTheActualBytesAndTheConsequence) {
  cn::Prologue actual = cn::kPrologue;
  actual[kChangedByte] = 0x00;
  const std::string line = cn::RefusedLine(kLoadedVa, actual, cn::CheckPrologue(actual));
  EXPECT_NE(line.find("hook refused"), std::string::npos);
  EXPECT_NE(line.find("expected=48895c24104889742420574883ec30"), std::string::npos);
  EXPECT_NE(line.find("actual=48890024104889742420574883ec30"), std::string::npos);
  EXPECT_NE(line.find("first_difference=" + std::to_string(kChangedByte)), std::string::npos);
  EXPECT_NE(line.find("reason=prologue_mismatch"), std::string::npos);
  EXPECT_NE(line.find("OVERCHARGE does not see this client's own use"), std::string::npos);
}

TEST(CooldownNodeLines, ARefusalWithAStatusNamesIt) {
  const std::string line = cn::RefusedLine(kLoadedVa, "detour_failed", "MH_ERROR_ALREADY_CREATED");
  EXPECT_NE(line.find("reason=detour_failed"), std::string::npos);
  EXPECT_NE(line.find("status=MH_ERROR_ALREADY_CREATED"), std::string::npos);
}

}  // namespace
