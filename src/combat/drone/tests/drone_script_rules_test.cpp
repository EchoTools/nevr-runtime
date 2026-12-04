// Tests for combat/drone/drone_script_rules.h and combat/drone/drone_script_pins.h: the drone's death explosion as the stock
// drone script's dispatcher row, the detonator's four pinned node functions, the spawn and sound node fields, the context guard
// and the death token's offsets (docs/adr/0050-combat-message-schema.md section 10 for the layout of a combat test). Each stock
// value is stated below once more and each rule constant is compared with it, so a changed constant fails here. The pins'
// sizes are compared with the numbers the pins header states; the pins header is the one copy of the pinned bytes.
// The DroneScriptRulesRevault cases check the rules against the disassembly in ReVault (project echovr): the pins sit at
// the VAs ReVault gives, and each offset the rules write is one the pinned instructions use.
// Nothing here calls a game function; the binding is the only code that does.
#include "combat/drone/drone_script_pins.h"
#include "combat/drone/drone_script_rules.h"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <vector>

#include "nevr/symbol_hash.h"


namespace rules = nevr_drone_script;

namespace {

// The stock values, stated a second time: a changed rule constant fails here.
constexpr std::uint64_t kStockScript = 0x221a0a3a2e56d247ULL;
constexpr std::uint64_t kStockDetonatorScript = 0x190ed14fe3da5ed1ULL;
constexpr std::uint32_t kStockDispatchRva = 0x5D74;
constexpr std::uint8_t kStockDispatchBytes[] = {0x48, 0x8b, 0x41, 0x10, 0xba, 0x48, 0x46, 0x5c, 0xca};
constexpr std::uint32_t kStockTokenRva = 0x2104D60;
constexpr std::uint32_t kStockTokenNodesRun = 0x18;
constexpr std::uint32_t kStockTokenLastCtx = 0x20;
constexpr std::uint32_t kStockTokenSpawnStub = 0x28;
constexpr std::uint32_t kStockTokenSoundStub = 0x30;
constexpr std::uint32_t kStockSpawnCtorRva = 0x2710;
constexpr std::uint32_t kStockSpawnExecRva = 0x2830;
constexpr std::uint32_t kStockSoundCtorRva = 0x3900;
constexpr std::uint32_t kStockSoundExecRva = 0x39B0;
constexpr std::uint32_t kStockCtxState = 0x18;
constexpr std::uint32_t kStockCtxDisabled = 0xDB;
constexpr std::size_t kStockNodeBufferBytes = 0x100;
constexpr std::uint32_t kStockSpawnAsset = 0x08;
constexpr std::uint32_t kStockSpawnDurationOn = 0x11;
constexpr std::uint32_t kStockSpawnDuration = 0x14;
constexpr std::uint32_t kStockSpawnKillAtEnd = 0x18;
constexpr std::uint32_t kStockSpawnActor = 0x20;
constexpr std::uint32_t kStockSpawnEmission = 0x44;
constexpr std::uint32_t kStockSpawnLife = 0x48;
constexpr std::uint32_t kStockSpawnColorR = 0x4C;
constexpr std::uint32_t kStockSpawnColorG = 0x50;
constexpr std::uint32_t kStockSpawnColorB = 0x54;
constexpr std::uint32_t kStockSpawnAlpha = 0x58;
constexpr std::uint32_t kStockSpawnRefPoint = 0x40;
constexpr std::uint32_t kStockSpawnParticle[] = {0x78, 0x7C, 0x80};
constexpr std::uint32_t kStockSpawnScale[] = {0xA8, 0xAC, 0xB0};
constexpr std::uint32_t kStockSpawnRing = 0x90;
constexpr std::uint32_t kStockSoundActor = 0x18;
constexpr std::uint32_t kStockSoundEvent = 0x28;
constexpr float kStockDeathScale = 0.5f;
constexpr float kStockDeathLife = 1.0f;
constexpr float kStockDeathDuration = 2.0f;
constexpr std::uint64_t kStockSelfSymbol = 0xC8C33E48297612B6ULL;
constexpr std::uint64_t kStockDeathAsset = 0xC9EB32D35038EB4CULL;
constexpr std::uint32_t kStockPointSoundEvent = 3404182162U;

// Literals the pins header states in its notes (drone_script_pins.h, the four comments).
constexpr std::size_t kLiteralSpawnCtorPinBytes = 274;
constexpr std::size_t kLiteralSpawnExecPinBytes = 1082;
constexpr std::size_t kLiteralSoundCtorPinBytes = 171;
constexpr std::size_t kLiteralSoundExecPinBytes = 399;
constexpr std::size_t kLiteralPinBytesTotal = 1926;
constexpr std::uint16_t kLiteralRefPointFlags = 0x0101;

// Buffer sizes: each covers every offset the rule can reach (a mutant that moves a write fails an EXPECT, not the sanitiser).
constexpr std::size_t kTokenBufferBytes = 0x40;
constexpr std::size_t kContextBufferBytes = 0x100;
constexpr std::size_t kDetonatorImageBytes = 0x3C00;
constexpr std::size_t kSpawnArrayLen = 3;  // kSpawnParticle and kSpawnScale: three floats each

constexpr std::uint8_t kFillByte = 0xAA;
constexpr std::uint8_t kFlipByte = 0xFF;
constexpr std::size_t kByteValues = 256;
constexpr std::size_t kFirstNonzeroByte = 1;
constexpr std::uint64_t kSentinelQword = 0x1122334455667788ULL;
constexpr std::uint64_t kSpecAsset = 0x0A0B0C0D0E0F1011ULL;
constexpr float kOne = 1.0f;
constexpr float kSpecLife = 3.0f;
constexpr float kSpecScale = 0.25f;
constexpr float kSpecDuration = 2.5f;
constexpr std::uint32_t kSoundEventA = 0x12345678U;
constexpr std::uint32_t kSoundEventB = 0x9ABCDEF0U;
constexpr std::size_t kRingOffsetA = 0x90;
constexpr std::size_t kRingOffsetB = 0x94;
constexpr std::size_t kRingOffsetC = 0x98;

// The ReVault facts the pins carry (190ed14fe3da5ed1.dll, image base 0x180000000), stated a second time.
constexpr std::uint64_t kRevaultImageBase = 0x180000000ULL;
constexpr std::uint64_t kRevaultSpawnCtorVa = 0x180002710ULL;
constexpr std::uint64_t kRevaultSpawnExecVa = 0x180002830ULL;
constexpr std::uint64_t kRevaultSoundCtorVa = 0x180003900ULL;
constexpr std::uint64_t kRevaultSoundExecVa = 0x1800039B0ULL;
constexpr std::uint32_t kRevaultDispatchNodeType = 0x10;

// x86-64 encodings the disassembly shows in the pinned functions (revault_disassemble, 190ed14fe3da5ed1.dll).
constexpr std::uint8_t kOpRet = 0xC3;
constexpr std::uint8_t kRexW = 0x48;
constexpr std::uint8_t kRexWR = 0x4C;
constexpr std::uint8_t kOpLea = 0x8D;
constexpr std::uint8_t kModRmR8RdiDisp8 = 0x47;    // LEA R8,[RDI+disp8]
constexpr std::uint8_t kModRmR8RdiDisp32 = 0x87;   // LEA R8,[RDI+disp32]
constexpr std::uint8_t kOpCmpImm8 = 0x83;
constexpr std::uint8_t kModRmCmpRdxDisp8 = 0x7A;   // CMP qword [RDX+disp8],imm8
constexpr std::uint8_t kOpMovImm32 = 0xC7;
constexpr std::uint8_t kModRmRcxDisp8 = 0x41;      // [RCX+disp8], reg field 0
constexpr std::uint8_t kOpMovStore = 0x89;
constexpr std::uint8_t kOpMovLoad = 0x8B;
constexpr std::uint8_t kModRmEdxRcxDisp8 = 0x51;   // MOV [RCX+disp8],EDX
constexpr std::uint8_t kOpGroup5 = 0xFF;
constexpr std::uint8_t kModRmJmpRipIndirect = 0x25; // JMP qword [rip+disp32]
constexpr std::uint8_t kAllOnes = 0xFF;
constexpr std::uint8_t kZero = 0x00;
constexpr std::size_t kExecCtxStateCheckAt = 10;   // both Execute functions: `48 83 7a 18 00` at +10 (0x18000283a, 0x1800039ba)
constexpr std::size_t kTailJmpBytes = 7;           // `48 ff 25 <disp32>`
constexpr std::uint32_t kDisp8Limit = 0x80;        // a LEA displacement below this is encoded as disp8
constexpr std::size_t kDwordBytes = 4;
constexpr std::size_t kByteBits = 8;

// Whether `needle` occurs in the `len` bytes at `hay`.
bool Contains(const std::uint8_t* hay, std::size_t len, const std::vector<std::uint8_t>& needle) {
  if (needle.size() > len) return false;
  for (std::size_t i = 0; i + needle.size() <= len; ++i) {
    if (std::memcmp(hay + i, needle.data(), needle.size()) == 0) return true;
  }
  return false;
}

// The encoding of `LEA R8,[RDI+off]` as the Execute functions write it.
std::vector<std::uint8_t> LeaR8Rdi(std::uint32_t off) {
  if (off < kDisp8Limit) return {kRexWR, kOpLea, kModRmR8RdiDisp8, static_cast<std::uint8_t>(off)};
  std::vector<std::uint8_t> enc{kRexWR, kOpLea, kModRmR8RdiDisp32};
  for (std::size_t k = 0; k < kDwordBytes; ++k) enc.push_back(static_cast<std::uint8_t>(off >> (k * kByteBits)));
  return enc;
}

// Writes one pinned function's bytes at its RVA in a detonator image.
void PlacePin(std::vector<std::uint8_t>& image, std::uint32_t rva, const std::uint8_t* pin, std::size_t len) {
  std::memcpy(image.data() + rva, pin, len);
}

// A detonator image holding the four pinned functions at their RVAs.
std::vector<std::uint8_t> StockDetonatorImage() {
  std::vector<std::uint8_t> image(kDetonatorImageBytes, 0);
  PlacePin(image, kStockSpawnCtorRva, rules::pins::kSpawnCtorPin, rules::pins::kSpawnCtorPinLen);
  PlacePin(image, kStockSpawnExecRva, rules::pins::kSpawnExecPin, rules::pins::kSpawnExecPinLen);
  PlacePin(image, kStockSoundCtorRva, rules::pins::kSoundCtorPin, rules::pins::kSoundCtorPinLen);
  PlacePin(image, kStockSoundExecRva, rules::pins::kSoundExecPin, rules::pins::kSoundExecPinLen);
  return image;
}

template <typename T>
T ReadAt(const std::vector<std::uint8_t>& buf, std::size_t off) {
  T value{};
  std::memcpy(&value, buf.data() + off, sizeof value);
  return value;
}

}  // namespace

// The stock side: each constant the rules header defines equals the stock value above.

TEST(DroneScriptRulesStock, DispatchRowIsTheStockDispatcherHook) {
  EXPECT_EQ(rules::kDispatchRow.script, kStockScript);
  EXPECT_EQ(rules::kDispatchRow.rva, kStockDispatchRva);
  ASSERT_EQ(rules::kDispatchRow.len, sizeof kStockDispatchBytes);
  EXPECT_EQ(std::memcmp(rules::kDispatchRow.bytes, kStockDispatchBytes, rules::kDispatchRow.len), 0);
  EXPECT_STREQ(rules::kDispatchRow.name, "drone script dispatcher: death token context");
}

TEST(DroneScriptRulesStock, DetonatorIdentityAndFunctionRvasAreStock) {
  EXPECT_EQ(rules::kDetonatorScript, kStockDetonatorScript);
  EXPECT_EQ(rules::kSpawnCtorRva, kStockSpawnCtorRva);
  EXPECT_EQ(rules::kSpawnExecRva, kStockSpawnExecRva);
  EXPECT_EQ(rules::kSoundCtorRva, kStockSoundCtorRva);
  EXPECT_EQ(rules::kSoundExecRva, kStockSoundExecRva);
}

TEST(DroneScriptRulesStock, DeathTokenOffsetsAreStock) {
  EXPECT_EQ(rules::kTokenRva, kStockTokenRva);
  EXPECT_EQ(rules::kTokenNodesRun, kStockTokenNodesRun);
  EXPECT_EQ(rules::kTokenLastCtx, kStockTokenLastCtx);
  EXPECT_EQ(rules::kTokenSpawnStub, kStockTokenSpawnStub);
  EXPECT_EQ(rules::kTokenSoundStub, kStockTokenSoundStub);
}

TEST(DroneScriptRulesStock, ContextAndNodeFieldOffsetsAreStock) {
  EXPECT_EQ(rules::kCtxState, kStockCtxState);
  EXPECT_EQ(rules::kCtxDisabled, kStockCtxDisabled);
  EXPECT_EQ(rules::kNodeBufferBytes, kStockNodeBufferBytes);
  EXPECT_EQ(rules::kSpawnAsset, kStockSpawnAsset);
  EXPECT_EQ(rules::kSpawnDurationOn, kStockSpawnDurationOn);
  EXPECT_EQ(rules::kSpawnDuration, kStockSpawnDuration);
  EXPECT_EQ(rules::kSpawnKillAtEnd, kStockSpawnKillAtEnd);
  EXPECT_EQ(rules::kSpawnActor, kStockSpawnActor);
  EXPECT_EQ(rules::kSpawnEmission, kStockSpawnEmission);
  EXPECT_EQ(rules::kSpawnLife, kStockSpawnLife);
  EXPECT_EQ(rules::kSpawnColorR, kStockSpawnColorR);
  EXPECT_EQ(rules::kSpawnColorG, kStockSpawnColorG);
  EXPECT_EQ(rules::kSpawnColorB, kStockSpawnColorB);
  EXPECT_EQ(rules::kSpawnAlpha, kStockSpawnAlpha);
  EXPECT_EQ(rules::kSpawnRefPoint, kStockSpawnRefPoint);
  EXPECT_EQ(rules::kSpawnRing, kStockSpawnRing);
  EXPECT_EQ(rules::kSoundActor, kStockSoundActor);
  EXPECT_EQ(rules::kSoundEvent, kStockSoundEvent);
  for (std::size_t k = 0; k < kSpawnArrayLen; ++k) {
    EXPECT_EQ(rules::kSpawnParticle[k], kStockSpawnParticle[k]);
    EXPECT_EQ(rules::kSpawnScale[k], kStockSpawnScale[k]);
  }
}

TEST(DroneScriptRulesStock, DeathSpawnAndConstantsAreStock) {
  EXPECT_EQ(rules::kDeathSpawn.asset, kStockDeathAsset);
  EXPECT_EQ(rules::kDeathSpawn.life, kStockDeathLife);
  EXPECT_EQ(rules::kDeathSpawn.scale, kStockDeathScale);
  EXPECT_EQ(rules::kDeathSpawn.duration, kStockDeathDuration);
  EXPECT_EQ(rules::kSelfSymbol, kStockSelfSymbol);
  EXPECT_EQ(rules::kPointSoundEvent, kStockPointSoundEvent);
}

// The pins' sizes are the numbers the pins header states.

TEST(DroneScriptRulesStock, PinnedFunctionsAreTheStockBytes) {
  ASSERT_EQ(rules::pins::kSpawnCtorPinLen, kLiteralSpawnCtorPinBytes);
  ASSERT_EQ(rules::pins::kSpawnExecPinLen, kLiteralSpawnExecPinBytes);
  ASSERT_EQ(rules::pins::kSoundCtorPinLen, kLiteralSoundCtorPinBytes);
  ASSERT_EQ(rules::pins::kSoundExecPinLen, kLiteralSoundExecPinBytes);
  const std::size_t total = rules::pins::kSpawnCtorPinLen + rules::pins::kSpawnExecPinLen + rules::pins::kSoundCtorPinLen +
                            rules::pins::kSoundExecPinLen;
  EXPECT_EQ(total, kLiteralPinBytesTotal);
}

// The pins against the disassembly: each pinned function is at its ReVault VA, and the offsets the rules write are the
// offsets its instructions use.

TEST(DroneScriptRulesRevault, PinsAreAtTheirReVaultAddresses) {
  EXPECT_EQ(rules::pins::kDetonatorImageBase, kRevaultImageBase);
  EXPECT_EQ(rules::pins::kSpawnCtorVa, kRevaultSpawnCtorVa);
  EXPECT_EQ(rules::pins::kSpawnExecVa, kRevaultSpawnExecVa);
  EXPECT_EQ(rules::pins::kSoundCtorVa, kRevaultSoundCtorVa);
  EXPECT_EQ(rules::pins::kSoundExecVa, kRevaultSoundExecVa);
  EXPECT_EQ(rules::pins::kSpawnCtorVa - rules::pins::kDetonatorImageBase, rules::kSpawnCtorRva);
  EXPECT_EQ(rules::pins::kSpawnExecVa - rules::pins::kDetonatorImageBase, rules::kSpawnExecRva);
  EXPECT_EQ(rules::pins::kSoundCtorVa - rules::pins::kDetonatorImageBase, rules::kSoundCtorRva);
  EXPECT_EQ(rules::pins::kSoundExecVa - rules::pins::kDetonatorImageBase, rules::kSoundExecRva);
}

TEST(DroneScriptRulesRevault, ConstructorsReturnAndExecutesTailJump) {
  EXPECT_EQ(rules::pins::kSpawnCtorPin[rules::pins::kSpawnCtorPinLen - 1], kOpRet);
  EXPECT_EQ(rules::pins::kSoundCtorPin[rules::pins::kSoundCtorPinLen - 1], kOpRet);
  const std::uint8_t* spawnJmp = rules::pins::kSpawnExecPin + rules::pins::kSpawnExecPinLen - kTailJmpBytes;
  const std::uint8_t* soundJmp = rules::pins::kSoundExecPin + rules::pins::kSoundExecPinLen - kTailJmpBytes;
  const std::vector<std::uint8_t> jmp{kRexW, kOpGroup5, kModRmJmpRipIndirect};
  for (const std::uint8_t* at : {spawnJmp, soundJmp}) {
    EXPECT_EQ(std::memcmp(at, jmp.data(), jmp.size()), 0);
  }
}

TEST(DroneScriptRulesRevault, ExecuteTestsTheContextStateFirst) {
  const std::vector<std::uint8_t> cmp{kRexW, kOpCmpImm8, kModRmCmpRdxDisp8, static_cast<std::uint8_t>(rules::kCtxState), kZero};
  EXPECT_EQ(std::memcmp(rules::pins::kSpawnExecPin + kExecCtxStateCheckAt, cmp.data(), cmp.size()), 0);
  EXPECT_EQ(std::memcmp(rules::pins::kSoundExecPin + kExecCtxStateCheckAt, cmp.data(), cmp.size()), 0);
}

TEST(DroneScriptRulesRevault, EverySpawnFieldIsOneExecuteReads) {
  std::vector<std::uint32_t> offsets{rules::kSpawnAsset,  rules::kSpawnDurationOn, rules::kSpawnDuration,
                                     rules::kSpawnKillAtEnd, rules::kSpawnActor,  rules::kSpawnEmission,
                                     rules::kSpawnLife,   rules::kSpawnColorR,     rules::kSpawnColorG,
                                     rules::kSpawnColorB, rules::kSpawnAlpha,      rules::kSpawnRefPoint,
                                     rules::kSpawnRefPoint + 1};
  for (std::uint32_t off : rules::kSpawnParticle) offsets.push_back(off);
  for (std::uint32_t off : rules::kSpawnScale) offsets.push_back(off);
  for (std::size_t k = 0; k < rules::kRingEntries; ++k) {
    offsets.push_back(rules::kSpawnRing + static_cast<std::uint32_t>(k * rules::kRingStride));
  }
  for (std::uint32_t off : offsets) {
    SCOPED_TRACE(off);
    EXPECT_TRUE(Contains(rules::pins::kSpawnExecPin, rules::pins::kSpawnExecPinLen, LeaR8Rdi(off)));
  }
}

TEST(DroneScriptRulesRevault, SoundFieldsAreTheConstructorsAndTheEventIsRead) {
  const std::vector<std::uint8_t> actor{kRexW, kOpMovImm32, kModRmRcxDisp8, static_cast<std::uint8_t>(rules::kSoundActor),
                                        kAllOnes, kAllOnes, kAllOnes, kAllOnes};
  const std::vector<std::uint8_t> event{kOpMovStore, kModRmEdxRcxDisp8, static_cast<std::uint8_t>(rules::kSoundEvent)};
  EXPECT_TRUE(Contains(rules::pins::kSoundCtorPin, rules::pins::kSoundCtorPinLen, actor));
  EXPECT_TRUE(Contains(rules::pins::kSoundCtorPin, rules::pins::kSoundCtorPinLen, event));
  EXPECT_TRUE(Contains(rules::pins::kSoundExecPin, rules::pins::kSoundExecPinLen, LeaR8Rdi(rules::kSoundEvent)));
}

TEST(DroneScriptRulesRevault, DispatchRowLoadsTheNodeType) {
  EXPECT_EQ(rules::kDispatchNodeTypeOffset, kRevaultDispatchNodeType);
  // `48 8b 41 10`: MOV RAX,[RCX+0x10], the first instruction the row covers.
  const std::vector<std::uint8_t> load{kRexW, kOpMovLoad, kModRmRcxDisp8, static_cast<std::uint8_t>(rules::kDispatchNodeTypeOffset)};
  EXPECT_EQ(std::memcmp(rules::kDispatchRow.bytes, load.data(), load.size()), 0);
}

TEST(DroneScriptRulesRevault, SelfSymbolIsTheHashOfSelf) {
  EXPECT_EQ(EchoVR::CSymbol64Hash("self"), rules::kSelfSymbol);
}

// BuildSpawnNode writes every field of the spawn node the stock spawn stub writes after the constructor.

TEST(DroneScriptRulesSpawnNode, WritesEveryFieldOfTheSpawnNode) {
  std::vector<std::uint8_t> node(kContextBufferBytes, 0);
  const rules::SpawnSpec spec{kSpecAsset, kSpecLife, kSpecScale, kSpecDuration};
  rules::BuildSpawnNode(node.data(), spec);
  EXPECT_EQ(ReadAt<std::uint8_t>(node, rules::kSpawnDurationOn), 1);
  EXPECT_EQ(ReadAt<float>(node, rules::kSpawnDuration), kSpecDuration);
  EXPECT_EQ(ReadAt<std::uint8_t>(node, rules::kSpawnKillAtEnd), 1);
  EXPECT_EQ(ReadAt<std::uint64_t>(node, rules::kSpawnAsset), kSpecAsset);
  EXPECT_EQ(ReadAt<std::uint64_t>(node, rules::kSpawnActor), kStockSelfSymbol);
  EXPECT_EQ(ReadAt<std::uint16_t>(node, rules::kSpawnRefPoint), kLiteralRefPointFlags);
  EXPECT_EQ(ReadAt<float>(node, rules::kSpawnEmission), kOne);
  EXPECT_EQ(ReadAt<float>(node, rules::kSpawnLife), kSpecLife);
  EXPECT_EQ(ReadAt<float>(node, rules::kSpawnColorR), kOne);
  EXPECT_EQ(ReadAt<float>(node, rules::kSpawnColorG), kOne);
  EXPECT_EQ(ReadAt<float>(node, rules::kSpawnColorB), kOne);
  EXPECT_EQ(ReadAt<float>(node, rules::kSpawnAlpha), kOne);
  for (std::size_t k = 0; k < kSpawnArrayLen; ++k) {
    EXPECT_EQ(ReadAt<float>(node, rules::kSpawnParticle[k]), kSpecScale);
    EXPECT_EQ(ReadAt<float>(node, rules::kSpawnScale[k]), kSpecScale);
  }
  EXPECT_EQ(ReadAt<std::uint32_t>(node, kRingOffsetA), 0U);
  EXPECT_EQ(ReadAt<std::uint32_t>(node, kRingOffsetB), 0U);
  EXPECT_EQ(ReadAt<std::uint32_t>(node, kRingOffsetC), 0U);
}

TEST(DroneScriptRulesSpawnNode, ZeroDurationMeansNeverKilled) {
  std::vector<std::uint8_t> node(kContextBufferBytes, 0);
  rules::BuildSpawnNode(node.data(), rules::SpawnSpec{kSpecAsset, kSpecLife, kSpecScale, 0.0f});
  EXPECT_EQ(ReadAt<std::uint8_t>(node, rules::kSpawnDurationOn), 0);
  EXPECT_EQ(ReadAt<float>(node, rules::kSpawnDuration), 0.0f);
}

TEST(DroneScriptRulesSpawnNode, DeathSpawnCarriesTheStockConfig) {
  std::vector<std::uint8_t> node(kContextBufferBytes, 0);
  rules::BuildSpawnNode(node.data(), rules::kDeathSpawn);
  EXPECT_EQ(ReadAt<std::uint64_t>(node, rules::kSpawnAsset), kStockDeathAsset);
  EXPECT_EQ(ReadAt<float>(node, rules::kSpawnLife), kStockDeathLife);
  EXPECT_EQ(ReadAt<float>(node, rules::kSpawnDuration), kStockDeathDuration);
  EXPECT_EQ(ReadAt<float>(node, rules::kSpawnParticle[0]), kStockDeathScale);
}

TEST(DroneScriptRulesSoundNode, WritesActorAndEvent) {
  std::vector<std::uint8_t> node(kContextBufferBytes, 0);
  rules::BuildSoundNode(node.data(), kSoundEventA);
  EXPECT_EQ(ReadAt<std::uint64_t>(node, rules::kSoundActor), kStockSelfSymbol);
  EXPECT_EQ(ReadAt<std::uint32_t>(node, rules::kSoundEvent), kSoundEventA);
  rules::BuildSoundNode(node.data(), kSoundEventB);
  EXPECT_EQ(ReadAt<std::uint32_t>(node, rules::kSoundEvent), kSoundEventB);
}

// The pin comparison: every byte of the pin is compared, and a changed byte anywhere fails it.

TEST(DroneScriptRulesPins, PinnedBytesMatchEveryByteAndRefusesAnyChange) {
  std::vector<std::uint8_t> at(rules::pins::kSoundCtorPinLen);
  std::memcpy(at.data(), rules::pins::kSoundCtorPin, at.size());
  EXPECT_TRUE(rules::PinnedBytesMatch(at.data(), rules::pins::kSoundCtorPin, at.size()));
  for (std::size_t i = 0; i < at.size(); ++i) {
    SCOPED_TRACE(i);
    const std::uint8_t saved = at[i];
    at[i] = static_cast<std::uint8_t>(saved ^ kFlipByte);
    EXPECT_FALSE(rules::PinnedBytesMatch(at.data(), rules::pins::kSoundCtorPin, at.size()));
    at[i] = saved;
  }
}

TEST(DroneScriptRulesPins, NullBytesDoNotMatch) {
  EXPECT_FALSE(rules::PinnedBytesMatch(nullptr, rules::pins::kSoundCtorPin, rules::pins::kSoundCtorPinLen));
}

TEST(DroneScriptRulesPins, DetonatorWithTheStockFunctionsIsPinned) {
  std::vector<std::uint8_t> image = StockDetonatorImage();
  EXPECT_TRUE(rules::DetonatorPinned(image.data()));
}

TEST(DroneScriptRulesPins, DetonatorRefusesAChangeInEachPinnedFunction) {
  struct Function {
    const char* name;
    std::uint32_t rva;
    std::size_t len;
  };
  const Function functions[] = {
      {"spawn ctor", kStockSpawnCtorRva, rules::pins::kSpawnCtorPinLen},
      {"spawn exec", kStockSpawnExecRva, rules::pins::kSpawnExecPinLen},
      {"sound ctor", kStockSoundCtorRva, rules::pins::kSoundCtorPinLen},
      {"sound exec", kStockSoundExecRva, rules::pins::kSoundExecPinLen},
  };
  for (const Function& fn : functions) {
    SCOPED_TRACE(fn.name);
    std::vector<std::uint8_t> image = StockDetonatorImage();
    const std::size_t first = fn.rva;
    const std::size_t last = fn.rva + fn.len - 1;
    const std::uint8_t firstSaved = image[first];
    image[first] = static_cast<std::uint8_t>(firstSaved ^ kFlipByte);
    EXPECT_FALSE(rules::DetonatorPinned(image.data()));
    image[first] = firstSaved;
    const std::uint8_t lastSaved = image[last];
    image[last] = static_cast<std::uint8_t>(lastSaved ^ kFlipByte);
    EXPECT_FALSE(rules::DetonatorPinned(image.data()));
  }
}

TEST(DroneScriptRulesPins, NullDetonatorIsNotPinned) {
  EXPECT_FALSE(rules::DetonatorPinned(nullptr));
}

// The context guard: only the disabled byte's zero value enables the stubs.

TEST(DroneScriptRulesContext, EnabledOnlyWhenTheDisabledByteIsZero) {
  std::vector<std::uint8_t> ctx(kContextBufferBytes, 0);
  EXPECT_TRUE(rules::ContextEnabled(ctx.data()));
  for (std::size_t v = kFirstNonzeroByte; v < kByteValues; ++v) {
    SCOPED_TRACE(v);
    ctx[rules::kCtxDisabled] = static_cast<std::uint8_t>(v);
    EXPECT_FALSE(rules::ContextEnabled(ctx.data()));
  }
}

TEST(DroneScriptRulesContext, NullContextIsNotEnabled) {
  EXPECT_FALSE(rules::ContextEnabled(nullptr));
}

// The dispatcher's record and the spawn's state clear: each writes its own field and nothing else.

TEST(DroneScriptRulesRecord, StoreLastContextWritesOnlyItsPointer) {
  std::vector<std::uint8_t> token(kTokenBufferBytes, kFillByte);
  std::uint64_t marker = kSentinelQword;
  rules::StoreLastContext(token.data(), &marker);
  std::uint64_t stored = 0;
  std::memcpy(&stored, token.data() + rules::kTokenLastCtx, sizeof stored);
  EXPECT_EQ(stored, static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(&marker)));
  for (std::size_t i = 0; i < token.size(); ++i) {
    if (i >= rules::kTokenLastCtx && i < rules::kTokenLastCtx + sizeof stored) continue;
    EXPECT_EQ(token[i], kFillByte) << "byte " << i;
  }
}

TEST(DroneScriptRulesRecord, ClearContextStateZeroesOnlyTheStateQword) {
  std::vector<std::uint8_t> ctx(kContextBufferBytes, kFillByte);
  rules::ClearContextState(ctx.data());
  for (std::size_t i = 0; i < ctx.size(); ++i) {
    const bool inState = i >= rules::kCtxState && i < rules::kCtxState + sizeof(std::uint64_t);
    EXPECT_EQ(ctx[i], inState ? 0 : kFillByte) << "byte " << i;
  }
}
