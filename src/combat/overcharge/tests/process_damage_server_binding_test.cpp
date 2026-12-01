// Tests for the PC binding of ProcessDamageServer (src/runtime/combat/bindings/process_damage_server.cpp). The binding includes the
// body (process_damage_server.cpp, kept byte for byte) and defines what the PC build supplies: the symbol and string data, the
// out-of-line calls, the slot proxy that takes the body's virtual calls to the PC slots, and the install gate. Each test names the
// PC address its value comes from, read off-tree from echovr.exe (sha256
// b6d08277e5846900c81004b64b298df6acba834b69700a640b758bda94a52043) at that address, not checked in this tree.
// The binding defines CComponentSystem's virtuals itself (the proxy's), so this file defines none.
#include "runtime/combat/bindings/process_damage_server.cpp"

#include <gtest/gtest.h>

#include <array>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <new>
#include <string>
#include <vector>

#include "nevr/symbol_hash.h"

namespace bpds = nevr_combat::binding_process_damage_server;
namespace ne = bpds::NRadEngine;
namespace nrg = ne::NRadGame;
namespace pl = bpds::pc_layout;

namespace {

// ---- named values -----------------------------------------------------------------------------------------------------------
// The head symbol: CSymbol64("head") and the PC value at 0x1420d3618 (both 0xc8c33e4832761fb4; read off-tree from echovr.exe at
// 0x1420d3618, not checked in this tree).
constexpr std::uint64_t kListedHeadSymbol = 0xc8c33e4832761fb4ull;
// The event and type symbols: the binding names the PC address each value was read off-tree from echovr.exe at (not checked in
// this tree).
constexpr std::uint64_t kListedShieldDestroyed = 0x056e33d8cedc6a80ull;
constexpr std::uint64_t kListedDeath = 0xa4c9beeed373373eull;
constexpr std::uint64_t kListedFinal = 0xd7c8d476f727e09aull;
constexpr std::uint64_t kListedKilledType = 0x39e39f1e25f38162ull;
constexpr std::uint64_t kListedDamagedType = 0x4cb6adb3f92330beull;
constexpr std::uint64_t kListedKilledEvent = 0xafe628092d712412ull;
constexpr std::uint64_t kListedDamagedEvent = 0x943402535a6dae4cull;
constexpr std::uint64_t kListedMaxDamageTypes = 0x10;
// The peer, reliability and invalid-user constants (read off-tree from echovr.exe at 0x142025f28, 0x141ccfb90, 0x141ffcea0).
constexpr std::uint64_t kListedAllPeers = 0xFFFFFFFFFFFFFFFDull;
constexpr std::uint64_t kListedReliable = 0xFFFFFFFFFFFFFFFFull;
constexpr std::uint32_t kListedInvalidUserId = 0xFFFFFFFFu;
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
// Exit codes of the child processes. A null-guard child exits kRefusedExit when the guard refused (no call, the stand-in
// returned) and kCalledExit when the adapter called through. The stock-path detour child exits kPassedExit when every check
// it makes held and kFailedExit when one did not.
constexpr int kRefusedExit = 0;
constexpr int kCalledExit = 1;
constexpr int kPassedExit = 0;
constexpr int kFailedExit = 1;

// The PC vtable slots (read off-tree from echovr.exe: 0x140128b4c, 0x140ccffcb, 0x140d2981e) and a fake vtable large enough to
// hold every slot the body's numbering or the PC's reaches.
constexpr std::size_t kListedSlotIsComponentValid = 0x1c8;
constexpr std::size_t kListedSlotComponentID = 0x1d8;
constexpr std::size_t kListedSlotComponentOwner = 0x1e0;
constexpr std::size_t kSlotBytes = 8;
constexpr std::size_t kFakeVtableEntries = 64;
// The layouts read off-tree: the user slots at +0x138 of the net game; the 0x18-byte broadcast message; ComponentID's type at +8;
// the transform handle's system at +0x40 and index at +0x48; the 0x20-byte transform with its position at +0x10.
constexpr std::size_t kListedUserSlots = 0x138;
constexpr std::size_t kListedPlayerKilledBytes = 0x18;
constexpr std::size_t kListedPlayerKilledDamageType = 0x8;
constexpr std::size_t kListedPlayerKilledKilledId = 0x10;
constexpr std::size_t kListedPlayerKilledKillerId = 0x14;
constexpr std::size_t kListedComponentIdType = 0x8;
constexpr std::size_t kListedHandleSystem = 0x40;
constexpr std::size_t kListedHandleIndex = 0x48;
constexpr std::size_t kListedTransformBytes = 0x20;
constexpr std::size_t kListedTransformPosition = 0x10;

// The kill fixture: distinct values, so a value sent to the wrong place fails by name.
constexpr std::uint64_t kGameSpaceId = 0x1122334455667788ull;
constexpr std::uint32_t kKillerId = 0x00010002;   // user slot index 2, generation 1
constexpr std::uint32_t kVictimId = 0x00010003;   // user slot index 3, generation 1
constexpr std::size_t kKillerSlotIndex = 2;
constexpr std::size_t kVictimSlotIndex = 3;
constexpr std::uint16_t kSlotGeneration = 1;
constexpr std::uint16_t kUserRecord = 0;            // the net game holds one user record
constexpr std::uint8_t kShieldBrokenFlag = 2;       // bit 1 of the row's flags
constexpr std::int16_t kNoOwner = -1;
constexpr std::int16_t kOwnedByComponent = 0;
constexpr float kKillHealth = 30.0f;
constexpr float kKillDamage = 30.0f;
constexpr std::int64_t kGunSymbol = 0x6789;
constexpr std::int16_t kOwnerActorIndex = 7;
constexpr std::uint16_t kOwnerActorGeneration = 8;
constexpr std::uint32_t kOwnerActorUid = 9;
constexpr std::int16_t kIdActorIndex = 11;
constexpr std::uint16_t kIdActorGeneration = 12;
constexpr std::uint32_t kIdActorUid = 13;
constexpr std::int64_t kIdType = 0x4242;
constexpr std::uint32_t kTransformHandle = 0x00050006;
constexpr float kKillerX = 10.0f;
constexpr float kKillerY = 20.0f;
constexpr float kKillerZ = 30.0f;
constexpr std::uint64_t kClockMicros = 2500000;
constexpr float kClockSeconds = 2.5f;
constexpr std::size_t kComponentEventsOnKill = 2;     // EmitOnDeath, then the per-hit event
constexpr int kComponentIdCallsOnKill = 4;            // two per component event
constexpr int kUserIdCallsOnServerPath = 2;           // the owner check, then the damaged user
constexpr int kLogCallsOnKill = 2;                    // the DEATH line, then the table-full line
constexpr int kValidAnswer = 1;
// The virtuals the body never calls that AVirtualTheBodyDoesNotCallIsCountedAndReachesNoPcSlot calls: v00 and ComponentGUID.
constexpr std::uint32_t kUnexpectedCallsMade = 2;
// The handle index the PC constructor writes for an invalid handle (+0x48 = 0xffff, 0x140141ea9..0x140141ec1, read off-tree).
constexpr std::uint32_t kListedInvalidHandleIndex = 0xffff;
// The clock's counter at +0x28 (MOV RCX,[RAX+0x28] at 0x140d29e46, read off-tree).
constexpr std::size_t kListedClockCounter = 0x28;

// ---- a fake PC object: its first word points at a fake PC vtable whose every entry is the decoy except the slots a test sets --
int g_decoy_calls = 0;
void Decoy() { ++g_decoy_calls; }

struct FakePcObject {
  void* const* vptr;
};

struct FakeVtable {
  std::array<void*, kFakeVtableEntries> entries{};
  FakeVtable() { entries.fill(reinterpret_cast<void*>(&Decoy)); }
  template <typename Fn>
  void Set(std::size_t slot, Fn fn) {
    entries[slot / kSlotBytes] = reinterpret_cast<void*>(fn);
  }
};

struct SlotCall {
  const void* self = nullptr;
  std::uint32_t handle = 0;
  int calls = 0;
};
SlotCall g_valid;
SlotCall g_id;
SlotCall g_owner;

int FakeIsComponentValid(const void* self, std::uint32_t handle) {
  g_valid.self = self;
  g_valid.handle = handle;
  ++g_valid.calls;
  return kValidAnswer;
}

void* FakeComponentID(const void* self, void* out, std::uint32_t handle) {
  g_id.self = self;
  g_id.handle = handle;
  ++g_id.calls;
  ne::SComponentID result{};
  result.actor = ne::SActor{kIdActorIndex, kIdActorGeneration, kIdActorUid};
  result.type = ne::CSymbol64{kIdType};
  std::memcpy(out, &result, sizeof(result));
  return out;
}

void* FakeComponentOwner(const void* self, void* out, std::uint32_t handle) {
  g_owner.self = self;
  g_owner.handle = handle;
  ++g_owner.calls;
  const ne::SActor result{kOwnerActorIndex, kOwnerActorGeneration, kOwnerActorUid};
  std::memcpy(out, &result, sizeof(result));
  return out;
}

// ---- fakes of the newly established PC functions -------------------------------------------------------------------------
struct UserIdCall {
  const void* self;
  ne::SActorGUID guid;
};
std::vector<UserIdCall> g_user_id_calls;
std::uint32_t g_user_id_answer = 0;
std::uint32_t* FakeUserId(const void* self, std::uint32_t* out, const void* guid) {
  UserIdCall call{self, {}};
  std::memcpy(&call.guid, guid, sizeof(call.guid));
  g_user_id_calls.push_back(call);
  *out = g_user_id_answer;
  return out;
}

struct BroadcastRecord {
  const void* self = nullptr;
  std::array<unsigned char, kListedPlayerKilledBytes> message{};
  const void* extra = nullptr;
  std::uint64_t extra_size = 0;
  std::uint64_t peer = 0;
  std::uint64_t flags = 0;
  int calls = 0;
};
BroadcastRecord g_broadcast;
void FakeBroadcast(void* self, const void* message, const void* extra, std::uint64_t extra_size, std::uint64_t peer,
                   std::uint64_t flags) {
  g_broadcast.self = self;
  std::memcpy(g_broadcast.message.data(), message, g_broadcast.message.size());
  g_broadcast.extra = extra;
  g_broadcast.extra_size = extra_size;
  g_broadcast.peer = peer;
  g_broadcast.flags = flags;
  ++g_broadcast.calls;
}

struct ComponentEventRecord {
  const void* self;
  std::uint64_t event;
  std::uint64_t actor;
  std::uint64_t type;
  unsigned int flags;
};
std::vector<ComponentEventRecord> g_component_events;
void FakeSendComponentEventGlobal(void* self, std::uint64_t event, std::uint64_t actor, std::uint64_t type, unsigned int flags) {
  g_component_events.push_back({self, event, actor, type, flags});
}

struct FakeClock {
  std::array<unsigned char, sizeof(ne::CClock)> bytes{};
};
FakeClock g_clock;
const void* g_clock_self = nullptr;
const void* FakeGlobalClock(const void* self) {
  g_clock_self = self;
  return &g_clock;
}

const void* g_string_symbol = nullptr;
const char* FakeSymbolString(const void* symbol) {
  g_string_symbol = symbol;
  return "gun";
}

struct HandleCall {
  void* handle = nullptr;
  void* space = nullptr;
  ne::SActorGUID guid{};
  std::uint64_t name = 0;
  int calls = 0;
};
HandleCall g_construct;
void* FakeConstructHandle(void* handle, void* space, const void* guid, std::uint64_t name) {
  g_construct.handle = handle;
  g_construct.space = space;
  std::memcpy(&g_construct.guid, guid, sizeof(g_construct.guid));
  g_construct.name = name;
  ++g_construct.calls;
  auto* h = static_cast<ne::CComponentHandle<ne::CTransformCS>*>(handle);
  h->m_space = space;
  h->m_system = nullptr;
  return handle;
}

// The refresh fills the handle from the fake transform object, as the PC refresh fills +0x40 and +0x48. It records the system
// pointer it was given, so a test can see that the proxy was taken out before it ran.
void* g_refresh_transform = nullptr;
std::vector<void*> g_refresh_saw_system;
void FakeRefreshCache(void* handle) {
  auto* h = static_cast<ne::CComponentHandle<ne::CTransformCS>*>(handle);
  g_refresh_saw_system.push_back(h->m_system);
  h->m_system = static_cast<ne::CTransformCS*>(g_refresh_transform);
  h->m_handle = ne::SCompactPoolHandle{kTransformHandle};
}

const void* g_compute_self = nullptr;
std::uint32_t g_compute_handle = 0;
void* FakeComputeLocalToWorld(const void* self, void* out, std::uint32_t handle) {
  g_compute_self = self;
  g_compute_handle = handle;
  ne::CTransformQ result{};
  result.position = ne::C3Vector(kKillerX, kKillerY, kKillerZ);
  std::memcpy(out, &result, sizeof(result));
  return out;
}

const char* FakeUserNameById(const void*, std::uint32_t id) { return id == kKillerId ? "killer" : "victim"; }

// ---- fake PC functions: each records its arguments, in the order the PC ABI passes them -----------------------------------
struct SendRecord {
  const void* self;
  std::uint64_t event;
  const void* data;
  std::uint64_t size;
  std::uint64_t type;
  unsigned int flags;
  std::vector<unsigned char> bytes;  // the payload as it was at the call (the body's events are its stack locals)
};
std::vector<SendRecord> g_sends;
void FakeSendEventGlobal(void* self, std::uint64_t event, const void* data, std::uint64_t size, std::uint64_t type,
                         unsigned int flags) {
  const auto* first = static_cast<const unsigned char*>(data);
  g_sends.push_back({self, event, data, size, type, flags, std::vector<unsigned char>(first, first + size)});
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
    g_decoy_calls = 0;
    g_valid = {};
    g_id = {};
    g_owner = {};
    g_user_id_calls.clear();
    g_user_id_answer = 0;
    g_broadcast = {};
    g_component_events.clear();
    g_clock = {};
    g_clock_self = nullptr;
    g_string_symbol = nullptr;
    g_construct = {};
    g_refresh_transform = nullptr;
    g_refresh_saw_system.clear();
    g_compute_self = nullptr;
    g_compute_handle = 0;
    bpds::g_unexpected_virtual_calls.store(0);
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
  // DAT_032cf5c4, DAT_032cf5f0, DAT_032cf611, DAT_032c9968, DAT_032c99b5, DAT_02cb19b1, DAT_02cb1987: each value read off-tree
  // from echovr.exe at the address the binding names beside it, not checked in this tree.
  EXPECT_EQ(ReadSymbol(bpds::DAT_032cf5c4), kListedShieldDestroyed);
  EXPECT_EQ(ReadSymbol(bpds::DAT_032cf5f0), kListedDeath);
  EXPECT_EQ(ReadSymbol(bpds::DAT_032cf611), kListedFinal);
  EXPECT_EQ(ReadSymbol(bpds::DAT_032c9968), kListedKilledType);
  EXPECT_EQ(ReadSymbol(bpds::DAT_032c99b5), kListedDamagedType);
  EXPECT_EQ(ReadSymbol(bpds::DAT_02cb19b1), kListedKilledEvent);
  EXPECT_EQ(ReadSymbol(bpds::DAT_02cb1987), kListedDamagedEvent);
}

TEST_F(BindingTest, FormatStringsAreTheListedText) {
  // DAT_032c997a at PC 0x141cb3ea0 and DAT_032c99c8 at 0x141cb3f00 (read off-tree from echovr.exe at those addresses, not checked
  // in this tree).
  EXPECT_STREQ(bpds::DAT_032c997a, "[DAMAGEABLE][DEATH][%s][%s][%d][%s][%.2f,%.2f,%.2f]");
  EXPECT_STREQ(bpds::DAT_032c99c8, "[CR15NetDamageableCS](ProcessDamageServer): Max damage types exceeded");
}

TEST_F(BindingTest, InvalidActorGuidIsFourteenOnesAndTwoZeros) {
  // DAT_032c7650: the PC builds these 16 bytes by immediates at 0x1401c776c..0x1401c777d (read off-tree from echovr.exe there,
  // not checked in this tree).
  unsigned char bytes[sizeof(ne::SActorGUID)];
  std::memcpy(bytes, &bpds::DAT_032c7650, sizeof(bytes));
  for (std::size_t i = 0; i < kInvalidGuidOnes; ++i) {
    EXPECT_EQ(bytes[i], kAllOnes) << "byte " << i;
  }
  EXPECT_EQ(bytes[kInvalidGuidOnes], kZeroByte);
  EXPECT_EQ(bytes[kInvalidGuidOnes + 1], kZeroByte);
}

TEST_F(BindingTest, AllPeersIsThePcValue) {
  // SPeer::kAllPeers: the qword at PC 0x142025f28, the peer the PC passes to Broadcast at 0x140d29af9 (read off-tree from
  // echovr.exe, not in this tree). ~0 is the invalid peer, which the PC Broadcast refuses to send to.
  EXPECT_EQ(ne::SPeer::kAllPeers.value, kListedAllPeers);
}

TEST_F(BindingTest, ReliableIsThePcValue) {
  // CBroadcaster::kReliable: the qword at PC 0x141ccfb90, all ones (read off-tree from echovr.exe, not in this tree).
  EXPECT_EQ(ne::CBroadcaster::kReliable, kListedReliable);
}

TEST_F(BindingTest, InvalidUserIdIsThePcValue) {
  // SR15NetUserId::kInvalid: the dword at PC 0x141ffcea0, all ones (read off-tree from echovr.exe, not in this tree).
  EXPECT_EQ(nrg::SR15NetUserId::kInvalid.value, kListedInvalidUserId);
}

TEST_F(BindingTest, MaxDamageTypesIsTheListedValue) {
  // kR15MaxDamageTypes at PC 0x1416cc1c8, a qword of 0x10 (read off-tree from echovr.exe at 0x1416cc1c8, not checked in this tree).
  EXPECT_EQ(ne::kR15MaxDamageTypes, kListedMaxDamageTypes);
}

// ---- the layouts the body reads, against the PC listing -----------------------------------------------------------------------

TEST_F(BindingTest, RowLayoutMatchesTheListing) {
  // The row (CI): stride 0xb8, flags at +2, shield +0x1c, health +0x20, timestamp +0x24, the table at +0x70 with count +0xa0, the
  // last hit's gun at +0xb0 (read off-tree from echovr.exe at the instructions pc_layout names, not checked in this tree).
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

TEST_F(BindingTest, UserSlotsSitWhereThePcReadsThem) {
  // m_userSlots at +0x138 of the net game: the slot word at +0x138 and the generation at +0x13a (0x140d29b48, 0x140d29b3d).
  EXPECT_EQ(pl::kNetGameUserSlots, kListedUserSlots);
  auto net = std::make_unique<nrg::CR15NetGame>();
  EXPECT_EQ(OffsetOf(net.get(), &net->m_userSlots[0]), kListedUserSlots);
}

TEST_F(BindingTest, BroadcastMessageLayoutMatchesThePc) {
  // The 0x18-byte message stored before 0x140d29af9: game space id +0, damage type +8, killed +0x10, killer +0x14. The body's
  // comment at its line 216 says the PC message has no damage type; the PC stores one (KNOWN-WRONG #2852, in the gate table).
  EXPECT_EQ(pl::kPlayerKilledBytes, kListedPlayerKilledBytes);
  EXPECT_EQ(sizeof(nrg::SR15NetDamageablePlayerKilled), kListedPlayerKilledBytes);
  nrg::SR15NetDamageablePlayerKilled msg{};
  EXPECT_EQ(OffsetOf(&msg, &msg.dmgtype), kListedPlayerKilledDamageType);
  EXPECT_EQ(OffsetOf(&msg, &msg.killedid), kListedPlayerKilledKilledId);
  EXPECT_EQ(OffsetOf(&msg, &msg.killerid), kListedPlayerKilledKillerId);
  EXPECT_EQ(pl::kPlayerKilledDamageType, kListedPlayerKilledDamageType);
  EXPECT_EQ(pl::kPlayerKilledKilledId, kListedPlayerKilledKilledId);
  EXPECT_EQ(pl::kPlayerKilledKillerId, kListedPlayerKilledKillerId);
}

TEST_F(BindingTest, ComponentIdAndHandleAndTransformLayoutsMatchThePc) {
  ne::SComponentID id{};
  EXPECT_EQ(OffsetOf(&id, &id.type), kListedComponentIdType);
  EXPECT_EQ(pl::kComponentIdType, kListedComponentIdType);
  ne::CComponentHandle<ne::CTransformCS> handle{};
  EXPECT_EQ(OffsetOf(&handle, &handle.m_system), kListedHandleSystem);
  EXPECT_EQ(OffsetOf(&handle, &handle.m_handle), kListedHandleIndex);
  EXPECT_EQ(pl::kHandleSystem, kListedHandleSystem);
  EXPECT_EQ(pl::kHandleIndex, kListedHandleIndex);
  EXPECT_EQ(sizeof(ne::CTransformQ), kListedTransformBytes);
  ne::CTransformQ xf{};
  EXPECT_EQ(OffsetOf(&xf, &xf.position), kListedTransformPosition);
  EXPECT_EQ(pl::kTransformBytes, kListedTransformBytes);
  EXPECT_EQ(pl::kTransformPosition, kListedTransformPosition);
  ne::CClock clock{};
  EXPECT_EQ(OffsetOf(&clock, &clock.microseconds), kListedClockCounter);
}

// ---- the slot proxy: the body's virtual calls reach the PC slot of the game object's vtable ---------------------------------

TEST_F(BindingTest, SlotConstantsAreThePcSlots) {
  EXPECT_EQ(bpds::kPcSlotIsComponentValid, kListedSlotIsComponentValid);
  EXPECT_EQ(bpds::kPcSlotComponentID, kListedSlotComponentID);
  EXPECT_EQ(bpds::kPcSlotComponentOwner, kListedSlotComponentOwner);
}

TEST_F(BindingTest, IsComponentValidOnAProxyCallsPcSlot1c8OfTheGameObject) {
  FakeVtable vtable;
  vtable.Set(kListedSlotIsComponentValid, &FakeIsComponentValid);
  FakePcObject real{vtable.entries.data()};
  bpds::SlotProxy<ne::CTransformCS> proxy{};
  proxy.real = &real;
  const ne::CTransformCS* system = new (proxy.object) ne::CTransformCS;
  EXPECT_EQ(system->IsComponentValid(ne::SCompactPoolHandle{kTransformHandle}), kValidAnswer);
  EXPECT_EQ(g_valid.calls, 1);
  EXPECT_EQ(g_valid.self, &real);
  EXPECT_EQ(g_valid.handle, kTransformHandle);
  EXPECT_EQ(g_decoy_calls, 0);
}

TEST_F(BindingTest, ComponentIdOnAProxyCallsPcSlot1d8OfTheGameObject) {
  FakeVtable vtable;
  vtable.Set(kListedSlotComponentID, &FakeComponentID);
  FakePcObject real{vtable.entries.data()};
  bpds::SlotProxy<nrg::CR15NetDamageableCS> proxy{};
  proxy.real = &real;
  const nrg::CR15NetDamageableCS* comp = new (proxy.object) nrg::CR15NetDamageableCS;
  const ne::SComponentID id = comp->ComponentID(ne::SCompactPoolHandle{kHandleIndexValue});
  EXPECT_EQ(g_id.calls, 1);
  EXPECT_EQ(g_id.self, &real);
  EXPECT_EQ(g_id.handle, kHandleIndexValue);
  EXPECT_EQ(id.actor.index, kIdActorIndex);
  EXPECT_EQ(id.actor.generation, kIdActorGeneration);
  EXPECT_EQ(id.actor.uid, kIdActorUid);
  EXPECT_EQ(id.type.value, kIdType);
  EXPECT_EQ(g_decoy_calls, 0);
}

TEST_F(BindingTest, AVirtualTheBodyDoesNotCallIsCountedAndReachesNoPcSlot) {
  FakeVtable vtable;
  FakePcObject real{vtable.entries.data()};
  bpds::SlotProxy<ne::CTransformCS> proxy{};
  proxy.real = &real;
  ne::CTransformCS* system = new (proxy.object) ne::CTransformCS;
  system->v00();
  system->ComponentGUID();
  EXPECT_EQ(bpds::g_unexpected_virtual_calls.load(), kUnexpectedCallsMade);
  EXPECT_EQ(g_decoy_calls, 0);
}

TEST_F(BindingTest, ComponentOwnerOnAProxyCallsPcSlot1e0OfTheGameObject) {
  FakeVtable vtable;
  vtable.Set(kListedSlotComponentOwner, &FakeComponentOwner);
  FakePcObject real{vtable.entries.data()};
  bpds::SlotProxy<nrg::CR15NetDamageableCS> proxy{};
  proxy.real = &real;
  const nrg::CR15NetDamageableCS* comp = new (proxy.object) nrg::CR15NetDamageableCS;
  const ne::SActor owner = comp->ComponentOwner(ne::SCompactPoolHandle{kHandleIndexValue});
  EXPECT_EQ(g_owner.calls, 1);
  EXPECT_EQ(g_owner.self, &real);
  EXPECT_EQ(g_owner.handle, kHandleIndexValue);
  EXPECT_EQ(owner.index, kOwnerActorIndex);
  EXPECT_EQ(owner.generation, kOwnerActorGeneration);
  EXPECT_EQ(owner.uid, kOwnerActorUid);
  EXPECT_EQ(g_decoy_calls, 0);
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

TEST_F(BindingTest, CountIsTheNumberOfOpenEntries) {
  // std::array value-fills an entry the table does not write, so a count above the table leaves an empty entry: each entry
  // must name what is open and why.
  std::size_t written = 0;
  for (const auto& entry : bpds::kUnestablishedCallees) {
    if (entry.what != nullptr && entry.reason != nullptr && entry.what[0] != '\0' && entry.reason[0] != '\0') {
      ++written;
    }
  }
  EXPECT_EQ(written, bpds::kUnestablishedCalleeCount);
}

TEST_F(BindingTest, TableMarksTheTwoWrongBodyCommentsKnownWrong) {
  // The body's comments at its lines 216 and 247 state PC facts the PC binary refutes; the body is kept byte for byte, so the
  // table carries them, each marked KNOWN-WRONG #2852 with its file:line.
  const std::string comment216 = "KNOWN-WRONG #2852: src/combat/overcharge/process_damage_server.cpp:216";
  const std::string comment247 = "KNOWN-WRONG #2852: src/combat/overcharge/process_damage_server.cpp:247";
  int found216 = 0;
  int found247 = 0;
  for (const auto& entry : bpds::kUnestablishedCallees) {
    found216 += comment216 == entry.what ? 1 : 0;
    found247 += comment247 == entry.what ? 1 : 0;
  }
  EXPECT_EQ(found216, 1);
  EXPECT_EQ(found247, 1);
}

// ---- the detour: a full replacement, so the body runs on a proxy and nothing else does --------------------------------------

// One damageable row, its game objects and the fake PC vtables. `comp` is the game object: its first word is the fake PC
// vtable, so the body's virtual calls reach the fakes only through the PC slots.
struct DamageFixture {
  std::unique_ptr<nrg::CR15NetDamageableCS> comp = std::make_unique<nrg::CR15NetDamageableCS>();
  std::unique_ptr<nrg::CR15NetGame> net = std::make_unique<nrg::CR15NetGame>();
  std::unique_ptr<ne::CncaGameSpace> space = std::make_unique<ne::CncaGameSpace>();
  nrg::SHandleSlot handles[kHandleIndexValue + 1] = {};
  nrg::SR15NetDamageableCI rows[kRowCount] = {};
  nrg::SR15NetDamageableActor actors[kRowCount] = {};
  nrg::SR15NetDamageableCD::SProperties props{};
  nrg::SR15NetDamageableCD::SProperties* props_base = &props;
  FakeVtable damageable_vtable;
  FakeVtable transform_vtable;
  FakePcObject transform{nullptr};

  DamageFixture() {
    handles[kHandleIndexValue].index = 0;
    rows[0].owner = kOwnedByComponent;
    rows[0].currenthealth = kHealth;
    rows[0].dmgpertype.count = kListedMaxDamageTypes;  // at the cap: the table-full line, no insert
    props.maxhealth = kMaxHealth;
    comp->m_gameSpace = space.get();
    comp->m_netGame = net.get();
    comp->m_props = &props_base;
    comp->m_handleMap = handles;
    comp->m_components = rows;
    comp->m_actors = actors;
    damageable_vtable.Set(kListedSlotComponentID, &FakeComponentID);
    damageable_vtable.Set(kListedSlotComponentOwner, &FakeComponentOwner);
    void* const* vptr = damageable_vtable.entries.data();
    std::memcpy(static_cast<void*>(comp.get()), &vptr, sizeof(vptr));
    transform_vtable.Set(kListedSlotIsComponentValid, &FakeIsComponentValid);
    transform.vptr = transform_vtable.entries.data();
  }

  void Run(float damage) {
    bpds::ProcessDamageServerDetour(comp.get(), ne::SCompactPoolHandle{kHandleIndexValue}, damage, ne::CSymbol64{kDamageTypeKey},
                                    ne::CSymbol64{kBodyPartKey});
  }
};

// A row on the stock path: owner 0 (not a player), no shield, 100 health, 30 damage: the body takes health to 70 and clears
// bit 0 of the flags. A table at its cap takes the table-full line, so no table insert runs. With no PC functions set, every
// adapter on the path (UserId, SendComponentEventGlobal, GlobalClock, WriteLog) takes its stand-in, so the health is the only
// thing the body writes. The one virtual call on this path (ComponentID, twice for the per-hit event) reaches PC slot 0x1d8 of
// the game object. It runs in a child process (see SendEventGlobalWithNoPcFunctionAndExit): a stand-in that calls through a null
// pointer, or a proxy that lost the game object's fields, kills the child and fails this case by name.
constexpr int kComponentIdCallsOnHit = 2;
[[noreturn]] void DetourOnTheStockPathAndExit() {
  DamageFixture f;
  f.Run(kDamage);
  const bool ok = f.rows[0].currenthealth == kHealthAfter && (f.rows[0].flags & kDeadFlag) == 0 &&
                  g_id.calls == kComponentIdCallsOnHit && g_id.self == f.comp.get() && g_owner.calls == 0 &&
                  g_decoy_calls == 0 && bpds::g_unexpected_virtual_calls.load() == 0;
  std::_Exit(ok ? kPassedExit : kFailedExit);
}

TEST_F(BindingTest, DetourRunsTheBodyOnTheObject) {
  ASSERT_EXIT(DetourOnTheStockPathAndExit(), ::testing::ExitedWithCode(kPassedExit), "");
}

TEST_F(BindingTest, OwnerCheckTakesTheClientPathForAnInvalidUser) {
  // The body's inline owner check decides as the PC call 0x140d09db0 does (read off-tree): UserId first, then the server path
  // only for a row with no owner (-1) whose actor is a user. UserId says no user here, so ComponentOwner is never called.
  bpds::g_pc.user_id = &FakeUserId;
  bpds::g_pc.send_component_event_global = &FakeSendComponentEventGlobal;
  bpds::g_pc.global_clock = &FakeGlobalClock;
  g_user_id_answer = kListedInvalidUserId;
  DamageFixture f;
  f.rows[0].owner = kNoOwner;
  f.Run(kDamage);
  EXPECT_EQ(g_user_id_calls.size(), 1u);
  EXPECT_EQ(g_owner.calls, 0);
  EXPECT_EQ(f.rows[0].currenthealth, kHealthAfter);
}

TEST_F(BindingTest, OwnerCheckTakesTheClientPathForAnOwnedRow) {
  bpds::g_pc.user_id = &FakeUserId;
  bpds::g_pc.send_component_event_global = &FakeSendComponentEventGlobal;
  bpds::g_pc.global_clock = &FakeGlobalClock;
  g_user_id_answer = kVictimId;
  DamageFixture f;
  f.rows[0].owner = kOwnedByComponent;
  f.Run(kDamage);
  EXPECT_EQ(g_user_id_calls.size(), 1u);
  EXPECT_EQ(g_owner.calls, 0);
}

TEST_F(BindingTest, KillOnTheServerPathReachesEveryPcCallInItsPcShape) {
  // A player's row (owner -1, its actor a user) takes 30 damage at 30 health: the server path, the kill path and the table-full
  // line. Every PC callee the path makes is a fake, so each argument the binding passes is read back here.
  bpds::g_pc.send_event_global = &FakeSendEventGlobal;
  bpds::g_pc.write_log = &FakeWriteLog;
  bpds::g_pc.user_name = &FakeUserNameById;
  bpds::g_pc.user_id = &FakeUserId;
  bpds::g_pc.broadcast = &FakeBroadcast;
  bpds::g_pc.send_component_event_global = &FakeSendComponentEventGlobal;
  bpds::g_pc.global_clock = &FakeGlobalClock;
  bpds::g_pc.symbol_string = &FakeSymbolString;
  bpds::g_pc.construct_handle = &FakeConstructHandle;
  bpds::g_pc.refresh_cache = &FakeRefreshCache;
  bpds::g_pc.compute_local_to_world = &FakeComputeLocalToWorld;
  g_user_id_answer = kVictimId;
  std::memcpy(g_clock.bytes.data() + kListedClockCounter, &kClockMicros, sizeof(kClockMicros));

  DamageFixture f;
  g_refresh_transform = &f.transform;
  f.space->id = kGameSpaceId;
  f.rows[0].owner = kNoOwner;
  f.rows[0].flags = kShieldBrokenFlag;  // no shield left, so the damage goes to health
  f.rows[0].currenthealth = kKillHealth;
  f.rows[0].lasthitshooter = nrg::SR15NetUserId{kKillerId};
  f.rows[0].lasthitguntype = ne::CSymbol64{kGunSymbol};
  f.rows[0].lasthitposition = ne::C3Vector(static_cast<float>(kX), static_cast<float>(kY), static_cast<float>(kZ));
  f.net->m_userSlots[kKillerSlotIndex] = nrg::SUserSlot{kUserRecord, kSlotGeneration};
  f.net->m_userSlots[kVictimSlotIndex] = nrg::SUserSlot{kUserRecord, kSlotGeneration};
  f.net->m_users[kUserRecord].teamslot = kTeam;
  f.Run(kKillDamage);

  // The slots: ComponentOwner (PC 0x1e0) once on the server path, ComponentID (PC 0x1d8) twice per component event,
  // IsComponentValid (PC 0x1c8) once on the transform system; each on the game object, never on the proxy.
  EXPECT_EQ(g_owner.calls, 1);
  EXPECT_EQ(g_owner.self, f.comp.get());
  EXPECT_EQ(g_owner.handle, kHandleIndexValue);
  EXPECT_EQ(g_id.calls, kComponentIdCallsOnKill);
  EXPECT_EQ(g_id.self, f.comp.get());
  EXPECT_EQ(g_valid.calls, 1);
  EXPECT_EQ(g_valid.self, &f.transform);
  EXPECT_EQ(g_valid.handle, kTransformHandle);
  EXPECT_EQ(g_decoy_calls, 0);
  EXPECT_EQ(bpds::g_unexpected_virtual_calls.load(), 0u);

  // UserId: the owner check's actor, then the owner ComponentOwner gave, each in a GUID with the game space id.
  ASSERT_EQ(g_user_id_calls.size(), static_cast<std::size_t>(kUserIdCallsOnServerPath));
  EXPECT_EQ(g_user_id_calls[0].self, f.net.get());
  EXPECT_EQ(g_user_id_calls[1].guid.gameSpace, kGameSpaceId);
  EXPECT_EQ(g_user_id_calls[1].guid.actor.index, kOwnerActorIndex);
  EXPECT_EQ(g_user_id_calls[1].guid.actor.generation, kOwnerActorGeneration);
  EXPECT_EQ(g_user_id_calls[1].guid.actor.uid, kOwnerActorUid);

  // SendComponentEventGlobal: EmitOnDeath then the per-hit event, each with ComponentID's actor and type and flags 1.
  ASSERT_EQ(g_component_events.size(), kComponentEventsOnKill);
  const ne::SActor id_actor{kIdActorIndex, kIdActorGeneration, kIdActorUid};
  std::uint64_t id_actor_bits = 0;
  std::memcpy(&id_actor_bits, &id_actor, sizeof(id_actor_bits));
  EXPECT_EQ(g_component_events[0].self, f.space.get());
  EXPECT_EQ(g_component_events[0].event, kListedDeath);
  EXPECT_EQ(g_component_events[1].event, kListedFinal);
  for (const auto& event : g_component_events) {
    EXPECT_EQ(event.actor, id_actor_bits);
    EXPECT_EQ(event.type, static_cast<std::uint64_t>(kIdType));
    EXPECT_EQ(event.flags, kSendFlags);
  }

  // The killer's position: the handle constructed on the game space with CSymbol64{-1}, refreshed with the proxy taken out
  // (the PC refresh never sees it), and the transform computed on the game's transform system.
  EXPECT_EQ(g_construct.calls, 1);
  EXPECT_EQ(g_construct.space, f.space.get());
  EXPECT_EQ(g_construct.name, ~std::uint64_t{0});
  EXPECT_FALSE(g_refresh_saw_system.empty());
  for (void* seen : g_refresh_saw_system) {
    EXPECT_TRUE(seen == nullptr || seen == &f.transform);
  }
  EXPECT_EQ(g_compute_self, &f.transform);
  EXPECT_EQ(g_compute_handle, kTransformHandle);
  ASSERT_FALSE(g_sends.empty());
  nrg::SR15NetPlayerKilledEvent killed{};
  ASSERT_EQ(g_sends[0].bytes.size(), sizeof(killed));
  std::memcpy(&killed, g_sends[0].bytes.data(), sizeof(killed));
  EXPECT_EQ(killed.killerpos.x, kKillerX);
  EXPECT_EQ(killed.killerpos.y, kKillerY);
  EXPECT_EQ(killed.killerpos.z, kKillerZ);
  EXPECT_EQ(killed.killedid.value, kVictimId);
  EXPECT_EQ(killed.killerid.value, kKillerId);

  // Broadcast: the net game, the 0x18-byte message, no extra bytes, kAllPeers (-3) and kReliable (~0).
  EXPECT_EQ(g_broadcast.calls, 1);
  EXPECT_EQ(g_broadcast.self, f.net.get());
  EXPECT_EQ(g_broadcast.extra, nullptr);
  EXPECT_EQ(g_broadcast.extra_size, 0u);
  EXPECT_EQ(g_broadcast.peer, kListedAllPeers);
  EXPECT_EQ(g_broadcast.flags, kListedReliable);
  std::uint64_t gamespace = 0;
  std::int64_t dmgtype = 0;
  std::uint32_t killed_id = 0;
  std::uint32_t killer_id = 0;
  std::memcpy(&gamespace, g_broadcast.message.data(), sizeof(gamespace));
  std::memcpy(&dmgtype, g_broadcast.message.data() + kListedPlayerKilledDamageType, sizeof(dmgtype));
  std::memcpy(&killed_id, g_broadcast.message.data() + kListedPlayerKilledKilledId, sizeof(killed_id));
  std::memcpy(&killer_id, g_broadcast.message.data() + kListedPlayerKilledKillerId, sizeof(killer_id));
  EXPECT_EQ(gamespace, kGameSpaceId);
  EXPECT_EQ(dmgtype, kDamageTypeKey);
  EXPECT_EQ(killed_id, kVictimId);
  EXPECT_EQ(killer_id, kKillerId);

  // The DEATH line: the names by id, the victim's team, the gun's text from CSymbol64::String on the row's symbol.
  EXPECT_EQ(g_log.calls, kLogCallsOnKill);
  EXPECT_EQ(g_log.killer, "killer");
  EXPECT_EQ(g_log.victim, "victim");
  EXPECT_EQ(g_log.team, kTeamAsVararg);
  EXPECT_EQ(g_log.gun, "gun");
  EXPECT_EQ(g_string_symbol, &f.rows[0].lasthitguntype);

  // The clock: the game's clock, asked with the game space, its counter at +0x28 scaled by 1e-6.
  EXPECT_EQ(g_clock_self, f.space.get());
  EXPECT_EQ(f.rows[0].lasthittimestamp, kClockSeconds);
  EXPECT_NE(f.rows[0].flags & kDeadFlag, 0);
}

// Every adapter this change added, with no PC function set, in a child process (see SendEventGlobalWithNoPcFunctionAndExit):
// each returns its stand-in without a call, and the child exits kRefusedExit.
[[noreturn]] void NewAdaptersWithNoPcFunctionAndExit() {
  auto net = std::make_unique<nrg::CR15NetGame>();
  ne::CncaGameSpace space;
  bool refused = true;
  refused = refused && net->UserId(ne::SActorGUID{}).value == nrg::SR15NetUserId::kInvalid.value;
  net->Broadcast(nrg::SR15NetDamageablePlayerKilled{}, nullptr, 0, ne::SPeer::kAllPeers, ne::CBroadcaster::kReliable);
  space.SendComponentEventGlobal(ne::CSymbol64{0}, ne::SActor{}, ne::CSymbol64{0}, 1);
  refused = refused && space.GlobalClock() != nullptr && space.GlobalClock()->microseconds == 0;
  const ne::CSymbol64 symbol{kGunSymbol};
  refused = refused && std::strcmp(symbol.String(), "") == 0;
  // The handle starts with stale fields, so the stand-in's writes of the PC's invalid handle are seen.
  ne::CComponentHandle<ne::CTransformCS> handle{};
  bpds::SlotProxy<ne::CTransformCS> stale{};
  handle.m_space = &space;
  handle.m_system = new (stale.object) ne::CTransformCS;
  handle.m_handle = ne::SCompactPoolHandle{kTransformHandle};
  ne::ConstructHandle(&handle, &space, ne::SActorGUID{}, ne::CSymbol64{-1});
  refused = refused && handle.m_system == nullptr && handle.m_space == nullptr &&
            handle.m_handle.value == kListedInvalidHandleIndex;
  handle.RefreshCache();
  refused = refused && handle.m_system == nullptr;
  bpds::SlotProxy<ne::CTransformCS> proxy{};
  const ne::CTransformCS* system = new (proxy.object) ne::CTransformCS;
  refused = refused && system->ComputeLocalToWorldTransfQ(ne::SCompactPoolHandle{0}).position.x == 0.0f;
  std::_Exit(refused ? kRefusedExit : kCalledExit);
}

TEST_F(BindingTest, NewAdaptersWithNoPcFunctionDoNothing) {
  ASSERT_EXIT(NewAdaptersWithNoPcFunctionAndExit(), ::testing::ExitedWithCode(kRefusedExit), "");
}

}  // namespace
