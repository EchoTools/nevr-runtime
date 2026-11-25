// Tests for the PC binding of ProcessDamageServer (src/runtime/combat/bindings/process_damage_server.cpp). The binding includes the
// body (process_damage_server.cpp, kept byte for byte) and defines what the PC build supplies: the symbol and string data, the
// out-of-line calls, and the install gate. Each test names the PC listing its value comes from (3-D1-pc.md, the answer read from
// echovr.exe sha256 b6d08277e5846900c81004b64b298df6acba834b69700a640b758bda94a52043).
#include "runtime/combat/bindings/process_damage_server.cpp"

#include <gtest/gtest.h>

#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "nevr/symbol_hash.h"

namespace bpds = binding_process_damage_server;
namespace ne = bpds::NRadEngine;
namespace nrg = ne::NRadGame;
namespace pl = bpds::pc_layout;

// ---- the virtual functions of CComponentSystem: the test objects need a vtable, and the binding defines none ----------------
namespace binding_process_damage_server::NRadEngine {
void CComponentSystem::v00() {} void CComponentSystem::v01() {} void CComponentSystem::v02() {} void CComponentSystem::v03() {}
void CComponentSystem::v04() {} void CComponentSystem::v05() {} void CComponentSystem::v06() {} void CComponentSystem::v07() {}
void CComponentSystem::v08() {} void CComponentSystem::v09() {} void CComponentSystem::v10() {} void CComponentSystem::v11() {}
void CComponentSystem::v12() {} void CComponentSystem::v13() {} void CComponentSystem::v14() {} void CComponentSystem::v15() {}
void CComponentSystem::v16() {} void CComponentSystem::v17() {} void CComponentSystem::v18() {} void CComponentSystem::v19() {}
void CComponentSystem::v20() {} void CComponentSystem::v21() {} void CComponentSystem::v22() {} void CComponentSystem::v23() {}
void CComponentSystem::v24() {} void CComponentSystem::v25() {} void CComponentSystem::v26() {} void CComponentSystem::v27() {}
void CComponentSystem::v28() {} void CComponentSystem::v29() {} void CComponentSystem::v30() {} void CComponentSystem::v31() {}
void CComponentSystem::v32() {} void CComponentSystem::v33() {} void CComponentSystem::v34() {} void CComponentSystem::v35() {}
void CComponentSystem::v36() {} void CComponentSystem::v37() {} void CComponentSystem::v38() {} void CComponentSystem::v39() {}
void CComponentSystem::v40() {} void CComponentSystem::v41() {} void CComponentSystem::v42() {} void CComponentSystem::v43() {}
void CComponentSystem::v44() {} void CComponentSystem::v45() {} void CComponentSystem::v46() {} void CComponentSystem::v47() {}
void CComponentSystem::v48() {} void CComponentSystem::v49() {} void CComponentSystem::v50() {} void CComponentSystem::v51() {}
void CComponentSystem::v52() {} void CComponentSystem::v53() {} void CComponentSystem::v54() {} void CComponentSystem::v55() {}
void CComponentSystem::v56() {} void CComponentSystem::v57() {}
int CComponentSystem::IsComponentValid(SCompactPoolHandle) const { return 1; }
void CComponentSystem::ComponentGUID() {}
SComponentID CComponentSystem::ComponentID(SCompactPoolHandle) const { return SComponentID{}; }
SActor CComponentSystem::ComponentOwner(SCompactPoolHandle) const { return SActor{}; }
}  // namespace binding_process_damage_server::NRadEngine

namespace {

// ---- named values -----------------------------------------------------------------------------------------------------------
// The head symbol: CSymbol64("head") and the PC value at 0x1420d3618 (3-D1-pc.md section 2, both 0xc8c33e4832761fb4).
constexpr std::uint64_t kListedHeadSymbol = 0xc8c33e4832761fb4ull;
// The event and type symbols (3-D1-pc.md section 2): the PC address each value is read from is named in the binding.
constexpr std::uint64_t kListedShieldDestroyed = 0x056e33d8cedc6a80ull;
constexpr std::uint64_t kListedDeath = 0xa4c9beeed373373eull;
constexpr std::uint64_t kListedFinal = 0xd7c8d476f727e09aull;
constexpr std::uint64_t kListedKilledType = 0x39e39f1e25f38162ull;
constexpr std::uint64_t kListedDamagedType = 0x4cb6adb3f92330beull;
constexpr std::uint64_t kListedKilledEvent = 0xafe628092d712412ull;
constexpr std::uint64_t kListedDamagedEvent = 0x943402535a6dae4cull;
constexpr std::uint64_t kListedMaxDamageTypes = 0x10;
constexpr std::size_t kSymbolBytes = 8;
constexpr std::uint8_t kAllOnes = 0xff;
constexpr std::uint8_t kZeroByte = 0x00;
constexpr std::size_t kInvalidGuidOnes = 14;

// The listing's address offset of user slot 0's team slot in the net game (0x63558 + 0x94, 0x140d29b57).
constexpr std::size_t kListedSlotZeroTeamOffset = 0x635ec;
constexpr std::uint64_t kKilledSize = pl::kKilledEventBytes;
constexpr std::uint64_t kDamagedSize = pl::kDamagedEventBytes;
constexpr std::int64_t kDamageTypeKey = 0x55;
constexpr std::int64_t kBodyPartKey = 0x2;
constexpr std::uint64_t kSendFlags = 1;
constexpr std::uint32_t kUserId = 0x00010002;
constexpr float kHealth = 100.0f;
constexpr float kMaxHealth = 100.0f;
constexpr float kDamage = 30.0f;
constexpr float kHealthAfter = 70.0f;
constexpr std::uint32_t kHandleIndexValue = 3;
constexpr std::uint16_t kTeam = 5;
constexpr int kTeamAsVararg = 5;
constexpr double kX = 1.5;
constexpr double kY = 2.5;
constexpr double kZ = 3.5;
constexpr unsigned int kWarningLevel = 2;
constexpr unsigned int kErrorLevel = 4;
constexpr std::size_t kRowCount = 1;
constexpr std::uint64_t kNoChannel = 0;
constexpr std::uint8_t kDeadFlag = 4;
// Exit codes of the null-guard tests' child processes: the guard refused (no call, empty name), or the adapter called through.
constexpr int kRefusedExit = 0;
constexpr int kCalledExit = 1;

// ---- fake PC functions: each records its arguments, in the order the PC ABI passes them -----------------------------------
struct SendRecord {
  const void* self;
  std::uint64_t event;
  const void* data;
  std::uint64_t size;
  std::uint64_t type;
  unsigned int flags;
};
std::vector<SendRecord> g_sends;
void FakeSendEventGlobal(void* self, std::uint64_t event, const void* data, std::uint64_t size, std::uint64_t type,
                         unsigned int flags) {
  g_sends.push_back({self, event, data, size, type, flags});
}

struct LogRecord {
  unsigned int level = 0;
  std::uint64_t channel = 0;
  const char* format = nullptr;
  std::string killer;
  std::string victim;
  int team = 0;
  std::string gun;
  double x = 0;
  double y = 0;
  double z = 0;
  int calls = 0;
};
LogRecord g_log;
void FakeWriteLog(unsigned int level, std::uint64_t channel, const char* format, ...) {
  g_log.level = level;
  g_log.channel = channel;
  g_log.format = format;
  ++g_log.calls;
  if (format == bpds::DAT_032c997a) {
    va_list args;
    va_start(args, format);
    g_log.killer = va_arg(args, const char*);
    g_log.victim = va_arg(args, const char*);
    g_log.team = va_arg(args, int);
    g_log.gun = va_arg(args, const char*);
    g_log.x = va_arg(args, double);
    g_log.y = va_arg(args, double);
    g_log.z = va_arg(args, double);
    va_end(args);
  }
}

const void* g_user_self = nullptr;
std::uint32_t g_user_id = 0;
const char* FakeUserName(const void* self, std::uint32_t id) {
  g_user_self = self;
  g_user_id = id;
  return "name";
}

class BindingTest : public ::testing::Test {
 protected:
  void SetUp() override {
    bpds::g_pc = {};
    g_sends.clear();
    g_log = {};
    g_user_self = nullptr;
    g_user_id = 0;
  }
  void TearDown() override { bpds::g_pc = {}; }
};

template <typename S, typename F>
std::size_t OffsetOf(const S* s, const F* f) {
  return static_cast<std::size_t>(reinterpret_cast<const char*>(f) - reinterpret_cast<const char*>(s));
}

// ---- the symbol and string data the body reads ------------------------------------------------------------------------------
std::uint64_t ReadSymbol(const char* p) {
  std::uint64_t v = 0;
  std::memcpy(&v, p, kSymbolBytes);
  return v;
}

TEST_F(BindingTest, HeadSymbolIsTheHashOfHeadAndThePcValue) {
  // The hash function (sdk/include/nevr/symbol_hash.h) gives the PC's CSymbol64("head"); the PC global at 0x1420d3618 holds it.
  EXPECT_EQ(EchoVR::CSymbol64Hash("head"), kListedHeadSymbol);
  EXPECT_EQ(static_cast<std::uint64_t>(bpds::DAT_038af970), kListedHeadSymbol);
  EXPECT_EQ(static_cast<std::uint64_t>(bpds::kHeadSymbolValue), kListedHeadSymbol);
}

TEST_F(BindingTest, EventAndTypeSymbolsHoldTheListedPcValues) {
  // DAT_032cf5c4, DAT_032cf5f0, DAT_032cf611, DAT_032c9968, DAT_032c99b5, DAT_02cb19b1, DAT_02cb1987 (3-D1-pc.md section 2).
  EXPECT_EQ(ReadSymbol(bpds::DAT_032cf5c4), kListedShieldDestroyed);
  EXPECT_EQ(ReadSymbol(bpds::DAT_032cf5f0), kListedDeath);
  EXPECT_EQ(ReadSymbol(bpds::DAT_032cf611), kListedFinal);
  EXPECT_EQ(ReadSymbol(bpds::DAT_032c9968), kListedKilledType);
  EXPECT_EQ(ReadSymbol(bpds::DAT_032c99b5), kListedDamagedType);
  EXPECT_EQ(ReadSymbol(bpds::DAT_02cb19b1), kListedKilledEvent);
  EXPECT_EQ(ReadSymbol(bpds::DAT_02cb1987), kListedDamagedEvent);
}

TEST_F(BindingTest, FormatStringsAreTheListedText) {
  // DAT_032c997a at PC 0x141cb3ea0 and DAT_032c99c8 at 0x141cb3f00 (3-D1-pc.md section 2, the same bytes on both builds).
  EXPECT_STREQ(bpds::DAT_032c997a, "[DAMAGEABLE][DEATH][%s][%s][%d][%s][%.2f,%.2f,%.2f]");
  EXPECT_STREQ(bpds::DAT_032c99c8, "[CR15NetDamageableCS](ProcessDamageServer): Max damage types exceeded");
}

TEST_F(BindingTest, InvalidActorGuidIsFourteenOnesAndTwoZeros) {
  // DAT_032c7650: the PC builds these 16 bytes by immediates at 0x1401c776c..0x1401c777d (3-D1-pc.md section 2).
  unsigned char bytes[sizeof(ne::SActorGUID)];
  std::memcpy(bytes, &bpds::DAT_032c7650, sizeof(bytes));
  for (std::size_t i = 0; i < kInvalidGuidOnes; ++i) {
    EXPECT_EQ(bytes[i], kAllOnes) << "byte " << i;
  }
  EXPECT_EQ(bytes[kInvalidGuidOnes], kZeroByte);
  EXPECT_EQ(bytes[kInvalidGuidOnes + 1], kZeroByte);
}

TEST_F(BindingTest, MaxDamageTypesIsTheListedValue) {
  // kR15MaxDamageTypes at PC 0x1416cc1c8, a qword of 0x10 (3-D1-pc.md section 2).
  EXPECT_EQ(ne::kR15MaxDamageTypes, kListedMaxDamageTypes);
}

// ---- the layouts the body reads, against the PC listing -----------------------------------------------------------------------

TEST_F(BindingTest, RowLayoutMatchesTheListing) {
  // The row (CI): stride 0xb8, flags at +2, shield +0x1c, health +0x20, timestamp +0x24, the table at +0x70 with count +0xa0, the
  // last hit's gun at +0xb0 (3-D1-pc.md section 1, the instructions named there).
  EXPECT_EQ(sizeof(nrg::SR15NetDamageableCI), pl::kRowStride);
  nrg::SR15NetDamageableCI row{};
  EXPECT_EQ(OffsetOf(&row, &row.flags), pl::kRowFlags);
  EXPECT_EQ(OffsetOf(&row, &row.currentshield), pl::kRowShield);
  EXPECT_EQ(OffsetOf(&row, &row.currenthealth), pl::kRowHealth);
  EXPECT_EQ(OffsetOf(&row, &row.lasthittimestamp), pl::kRowTimestamp);
  EXPECT_EQ(OffsetOf(&row, &row.dmgpertype), pl::kRowDamageTable);
  EXPECT_EQ(OffsetOf(&row, &row.dmgpertype.count), pl::kRowDamageTableCount);
  EXPECT_EQ(OffsetOf(&row, &row.lasthitguntype), pl::kRowLastHitGun);
}

TEST_F(BindingTest, StatsLayoutMatchesTheListing) {
  // The stats record (CD): stride 0x38 (0x140d297c0); the caps at +0x20 and +0x24.
  EXPECT_EQ(sizeof(nrg::SR15NetDamageableCD::SProperties), pl::kStatsStride);
  nrg::SR15NetDamageableCD::SProperties stats{};
  EXPECT_EQ(OffsetOf(&stats, &stats.maxshield), pl::kStatsMaxShield);
  EXPECT_EQ(OffsetOf(&stats, &stats.maxhealth), pl::kStatsMaxHealth);
}

TEST_F(BindingTest, ComponentFieldsMatchTheListing) {
  // [this+0x80] m_gameSpace, [this+0xb8] m_netGame, [this+0xc0] m_props, [this+0xd0] the handle table, [this+0x100] the rows.
  auto comp = std::make_unique<nrg::CR15NetDamageableCS>();
  EXPECT_EQ(OffsetOf(comp.get(), &comp->m_gameSpace), pl::kThisGameSpace);
  EXPECT_EQ(OffsetOf(comp.get(), &comp->m_netGame), pl::kThisNetGame);
  EXPECT_EQ(OffsetOf(comp.get(), &comp->m_props), pl::kThisProps);
  EXPECT_EQ(OffsetOf(comp.get(), &comp->m_handleMap), pl::kThisHandleTable);
  EXPECT_EQ(OffsetOf(comp.get(), &comp->m_components), pl::kThisRows);
}

TEST_F(BindingTest, UserRecordLayoutMatchesTheListing) {
  // m_users starts at 0x63558, the team slot is +0x94 of a 0xa8-byte record, so slot 0's team is at 0x635ec (0x140d29b57).
  EXPECT_EQ(sizeof(nrg::SR15NetUserInfo), pl::kUserRecordBytes);
  nrg::SR15NetUserInfo info{};
  EXPECT_EQ(OffsetOf(&info, &info.teamslot), pl::kUserTeamSlot);
  EXPECT_EQ(pl::kUsersBase + pl::kUserTeamSlot, kListedSlotZeroTeamOffset);
  auto net = std::make_unique<nrg::CR15NetGame>();
  EXPECT_EQ(OffsetOf(net.get(), &net->m_users[0]), pl::kUsersBase);
}

TEST_F(BindingTest, EventLayoutMatchesTheListing) {
  // The killed event is 0x30 bytes with washeadshot at +0x24 (the store at RBP-0x24); the damaged event is 0x20 bytes.
  EXPECT_EQ(sizeof(nrg::SR15NetPlayerKilledEvent), kKilledSize);
  nrg::SR15NetPlayerKilledEvent killed{};
  EXPECT_EQ(OffsetOf(&killed, &killed.washeadshot), pl::kKilledWasHeadshot);
  EXPECT_EQ(sizeof(nrg::SR15NetPlayerDamagedEvent), kDamagedSize);
}

// ---- the adapters: each one's PC call, read from the listing --------------------------------------------------------------

TEST_F(BindingTest, SendEventGlobalPassesThePcArgumentsInOrder) {
  // Win64: RCX this (the game space), RDX event, R8 data, R9 size, [RSP+0x20] type, [RSP+0x28] flags (0x140d29aa5, 0x140d29c87).
  bpds::g_pc.send_event_global = &FakeSendEventGlobal;
  ne::CncaGameSpace space;
  nrg::SR15NetPlayerKilledEvent killed{};
  space.SendEventGlobal(ne::CSymbol64{static_cast<std::int64_t>(kListedKilledEvent)}, &killed, sizeof(killed),
                        ne::CSymbol64{static_cast<std::int64_t>(kListedKilledType)}, static_cast<unsigned int>(kSendFlags));
  ASSERT_EQ(g_sends.size(), 1u);
  EXPECT_EQ(g_sends[0].self, &space);
  EXPECT_EQ(g_sends[0].event, kListedKilledEvent);
  EXPECT_EQ(g_sends[0].data, &killed);
  EXPECT_EQ(g_sends[0].size, kKilledSize);
  EXPECT_EQ(g_sends[0].type, kListedKilledType);
  EXPECT_EQ(g_sends[0].flags, kSendFlags);
}

// The three null-guard tests run the adapter in a child process (ASSERT_EXIT, as test_config_yaml_choice.cpp does). With the guard
// in place the child returns from the adapter and exits kRefusedExit. With the guard removed, the child calls through a null
// pointer and dies, so the parent's assertion fails and names this test. In process, that crash would end the whole binary.
[[noreturn]] void SendEventGlobalWithNoPcFunctionAndExit() {
  ne::CncaGameSpace space;
  nrg::SR15NetPlayerDamagedEvent damaged{};
  space.SendEventGlobal(ne::CSymbol64{0}, &damaged, sizeof(damaged), ne::CSymbol64{0}, 1);
  std::_Exit(g_sends.empty() ? kRefusedExit : kCalledExit);
}

TEST_F(BindingTest, SendEventGlobalWithNoPcFunctionDoesNothing) {
  ASSERT_EXIT(SendEventGlobalWithNoPcFunctionAndExit(), ::testing::ExitedWithCode(kRefusedExit), "");
}

TEST_F(BindingTest, WriteLogDeathShapeReachesThePcCallInTheBodysOrder) {
  // The DEATH line: level 2, channel 0, the format, then killer, victim, team, gun, x, y, z (0x140d29bea).
  bpds::g_pc.write_log = &FakeWriteLog;
  ne::NWriteLog::WriteLog(ne::NWriteLog::kWarning, kNoChannel, bpds::DAT_032c997a, "killer", "victim",
                            static_cast<std::uint16_t>(kTeam), "gun", kX, kY, kZ);
  EXPECT_EQ(g_log.calls, 1);
  EXPECT_EQ(g_log.level, kWarningLevel);
  EXPECT_EQ(g_log.channel, kNoChannel);
  EXPECT_EQ(g_log.format, bpds::DAT_032c997a);
  EXPECT_EQ(g_log.killer, "killer");
  EXPECT_EQ(g_log.victim, "victim");
  EXPECT_EQ(g_log.team, kTeamAsVararg);
  EXPECT_EQ(g_log.gun, "gun");
  EXPECT_EQ(g_log.x, kX);
  EXPECT_EQ(g_log.y, kY);
  EXPECT_EQ(g_log.z, kZ);
}

TEST_F(BindingTest, WriteLogMaxTypesShapeCarriesNoArguments) {
  // The table-full line: level 4, the format alone (0x140d29d07).
  bpds::g_pc.write_log = &FakeWriteLog;
  ne::NWriteLog::WriteLog(ne::NWriteLog::kError, kNoChannel, bpds::DAT_032c99c8);
  EXPECT_EQ(g_log.calls, 1);
  EXPECT_EQ(g_log.level, kErrorLevel);
  EXPECT_EQ(g_log.format, bpds::DAT_032c99c8);
}

// The table-full line, with no PC function set, in a child process (see SendEventGlobalWithNoPcFunctionAndExit).
[[noreturn]] void WriteLogWithNoPcFunctionAndExit() {
  ne::NWriteLog::WriteLog(ne::NWriteLog::kWarning, kNoChannel, bpds::DAT_032c99c8);
  std::_Exit(g_log.calls == 0 ? kRefusedExit : kCalledExit);
}

TEST_F(BindingTest, WriteLogWithNoPcFunctionDoesNothing) {
  ASSERT_EXIT(WriteLogWithNoPcFunctionAndExit(), ::testing::ExitedWithCode(kRefusedExit), "");
}

TEST_F(BindingTest, WriteLogWithAnotherFormatIsRefused) {
  bpds::g_pc.write_log = &FakeWriteLog;
  static const char kOther[] = "not one of the body's two lines";
  ne::NWriteLog::WriteLog(ne::NWriteLog::kWarning, kNoChannel, kOther);
  EXPECT_EQ(g_log.calls, 0);
}

TEST_F(BindingTest, UserNameAdapterPassesThisAndTheIdAndReturnsTheName) {
  // CR15NetGame::UserName: RCX this (the net game), EDX the user id, RAX the name (0x140d29b0c, 0x140d29b78).
  bpds::g_pc.user_name = &FakeUserName;
  auto net = std::make_unique<nrg::CR15NetGame>();
  nrg::SR15NetUserId id{kUserId};
  EXPECT_STREQ(net->UserName(id), "name");
  EXPECT_EQ(g_user_self, net.get());
  EXPECT_EQ(g_user_id, kUserId);
}

// The name lookup with no PC function set, in a child process (see SendEventGlobalWithNoPcFunctionAndExit).
[[noreturn]] void UserNameWithNoPcFunctionAndExit() {
  auto net = std::make_unique<nrg::CR15NetGame>();
  const bool refused = std::strcmp(net->UserName(nrg::SR15NetUserId{kUserId}), "") == 0;
  std::_Exit(refused ? kRefusedExit : kCalledExit);
}

TEST_F(BindingTest, UserNameWithNoPcFunctionIsEmpty) {
  ASSERT_EXIT(UserNameWithNoPcFunctionAndExit(), ::testing::ExitedWithCode(kRefusedExit), "");
}

// ---- the install gate --------------------------------------------------------------------------------------------------------

std::array<std::uint8_t, nevr_combat_overcharge::kPrologueBytes> ExpectedPrologue() {
  return nevr_combat_overcharge::kProcessDamageServerPrologue;
}

TEST_F(BindingTest, GateInstallsOnlyWhenThePrologueMatchesAndEveryCalleeIsEstablished) {
  auto live = ExpectedPrologue();
  auto check = bpds::CheckInstall(live.data(), 0);
  EXPECT_EQ(check.result, bpds::InstallResult::kInstall);
  EXPECT_EQ(check.first_difference, bpds::kPrologueBytesChecked);
}

TEST_F(BindingTest, GateRefusesAChangedPrologueByteAndNamesIt) {
  constexpr std::size_t kChanged = 7;
  auto live = ExpectedPrologue();
  live[kChanged] ^= 0x01;
  auto check = bpds::CheckInstall(live.data(), 0);
  EXPECT_EQ(check.result, bpds::InstallResult::kPrologueMismatch);
  EXPECT_EQ(check.first_difference, kChanged);
}

TEST_F(BindingTest, GateRefusesWhileAnyCalleeIsUnestablished) {
  auto live = ExpectedPrologue();
  auto check = bpds::CheckInstall(live.data(), bpds::kUnestablishedCallees.size());
  EXPECT_EQ(check.result, bpds::InstallResult::kUnestablished);
  EXPECT_EQ(bpds::kUnestablishedCallees.size(), bpds::kUnestablishedCalleeCount);
}

// ---- the detour: a full replacement, so the body runs and nothing else does -----------------------------------------------

TEST_F(BindingTest, DetourRunsTheBodyOnTheObject) {
  // A row on the stock path: owner 0 (not a player), no shield, 100 health, 30 damage: the body takes health to 70 and clears
  // bit 0 of the flags. A table at its cap takes the table-full line, so no table insert runs. With no PC functions set, the
  // SendComponentEventGlobal and GlobalClock stand-ins do nothing, so the health is the only thing the body writes.
  auto comp = std::make_unique<nrg::CR15NetDamageableCS>();
  auto net = std::make_unique<nrg::CR15NetGame>();
  auto space = std::make_unique<ne::CncaGameSpace>();
  nrg::SHandleSlot handles[kHandleIndexValue + 1] = {};
  handles[kHandleIndexValue].index = 0;
  nrg::SR15NetDamageableCI rows[kRowCount] = {};
  rows[0].dataidx = 0;
  rows[0].flags = 0;
  rows[0].owner = 0;
  rows[0].currenthealth = kHealth;
  rows[0].currentshield = 0.0f;
  rows[0].dmgpertype.count = kListedMaxDamageTypes;
  nrg::SR15NetDamageableActor actors[kRowCount] = {};
  nrg::SR15NetDamageableCD::SProperties props{};
  props.maxhealth = kMaxHealth;
  nrg::SR15NetDamageableCD::SProperties* props_base = &props;
  comp->m_gameSpace = space.get();
  comp->m_netGame = net.get();
  comp->m_props = &props_base;
  comp->m_handleMap = handles;
  comp->m_components = rows;
  comp->m_actors = actors;

  bpds::ProcessDamageServerDetour(comp.get(), ne::SCompactPoolHandle{kHandleIndexValue}, kDamage,
                                  ne::CSymbol64{kDamageTypeKey}, ne::CSymbol64{kBodyPartKey});
  EXPECT_EQ(rows[0].currenthealth, kHealthAfter);
  EXPECT_EQ(rows[0].flags & kDeadFlag, 0);
}

}  // namespace
