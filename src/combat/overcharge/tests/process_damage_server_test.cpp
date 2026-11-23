// Tests for the imported body of CR15NetDamageableCS::ProcessDamageServer (src/combat/overcharge/process_damage_server.cpp, the
// nevr-giveyouup ACCEPT body at 61f2035f8f). The body is included by its path under src/. Every external call it makes is a fake
// defined below. Each fake records the object the call is made on (`self`) and its arguments in its own record, so a test can tell
// a call on the wrong object from a call with a wrong argument. The component's arrays are laid out as
// process_damage_server_targets.h records them.
//
// Two facts about the body that the tests rely on, both from reading it (not from running the game):
//  - The per-source table holds at most kR15MaxDamageTypes (16) entries: the body refuses an insert when count >= 16.
//  - A new table entry's `value` is read before any store (`table.data[slot].value += damage`), so its initial value is whatever
//    the local held. The tests take that initial value from the insert the fake recorded and check the result against it.
#include "combat/overcharge/process_damage_server_targets.h"
#include "combat/overcharge/process_damage_server.cpp"

#include <gtest/gtest.h>

#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <utility>
#include <vector>

namespace ne = NRadEngine;
namespace nrg = NRadEngine::NRadGame;
namespace oc = nevr_combat_overcharge;

namespace pds_fixture {

// ---- symbols: the DAT_ objects the body reads by address; symbol i has byte i set, so no two symbols are equal ----------------
constexpr std::int64_t kByteBits = 8;
constexpr std::int64_t SymbolValue(std::int64_t index) { return std::int64_t{1} << (kByteBits * index); }
constexpr std::int64_t kShieldBrokenEvent = SymbolValue(0);  // DAT_032cf5c4: the first pool (shield) reached 0
constexpr std::int64_t kDeathEvent = SymbolValue(1);         // DAT_032cf5f0: the second pool (health) reached 0
constexpr std::int64_t kKilledType = SymbolValue(2);         // DAT_032c9968: type of the kill event's payload
constexpr std::int64_t kKilledEvent = SymbolValue(3);        // DAT_02cb19b1: the kill event's payload
constexpr std::int64_t kDamagedType = SymbolValue(4);        // DAT_032c99b5: type of the damaged event's payload
constexpr std::int64_t kDamagedEvent = SymbolValue(5);       // DAT_02cb1987: the damaged event's payload
constexpr std::int64_t kPerHitEvent = SymbolValue(6);        // DAT_032cf611: sent once per call, last
constexpr std::int64_t kHeadshotPart = 0x7a1;                // DAT_038af970: the body part that makes a headshot
constexpr std::int64_t kOtherBodyPart = 0x2;                 // any other body part
constexpr std::int64_t kDamageType = 0x55;                   // the damage type the caller passes (the per-source table key)
constexpr std::int64_t kGunValue = 0x6a;                     // the last hit's weapon (CSymbol64 with a name)
constexpr std::int64_t kComponentType = SymbolValue(7);      // the component type ComponentID reports

// ---- the game space, the peers, the broadcaster, the clock and the logs ----------------------------------------------------
constexpr std::uint64_t kGameSpaceId = 0x1234;
constexpr std::uint64_t kAllPeersValue = 0x3;
constexpr std::uint64_t kReliableFlag = 0x1;
constexpr std::uint64_t kMaxDamageTypes = 16;                // kR15MaxDamageTypes
constexpr std::uint64_t kClockMicroseconds = 2500000;        // the game clock (CClock::microseconds)
constexpr float kSecondsPerMicrosecond = 1e-6f;              // the body's scale for lasthittimestamp
constexpr int kEventFlags = 1;                               // the flags of every component and send event
constexpr int kComponentValid = 1;
constexpr unsigned int kLevelWarning = 2;                    // NWriteLog::kWarning
constexpr unsigned int kLevelError = 4;                      // NWriteLog::kError
constexpr std::uint64_t kLogChannel = 0;

// ---- users: the victim is slot 0 at generation 1; the killer is slot 1 at generation 2 --------------------------------------
constexpr std::uint32_t kInvalidUserValue = 0xffffffffu;     // SR15NetUserId::kInvalid
constexpr int kUserGenerationShift = 16;
constexpr std::uint32_t kVictimSlot = 0;
constexpr std::uint32_t kVictimGeneration = 1;
constexpr std::uint32_t kVictimUser = (kVictimGeneration << kUserGenerationShift) | kVictimSlot;
constexpr std::uint32_t kKillerSlot = 1;
constexpr std::uint32_t kKillerGeneration = 2;
constexpr std::uint32_t kKillerUser = (kKillerGeneration << kUserGenerationShift) | kKillerSlot;
constexpr std::uint32_t kVictimMovedSlot = 3;                // a victim whose user slot is not its id's index
constexpr std::uint16_t kVictimTeam = 5;                     // the victim's m_users[kVictimSlot].teamslot
constexpr std::uint16_t kVictimMovedTeam = 9;                // the team of the slot a moved victim names
constexpr std::uint16_t kKillerHandle = 0x3c;                // the killer's handle, as the transform cache reports it
constexpr std::uint32_t kKillerMaskedIndex = 17;             // an index with a bit above the 4-bit field the body accepts
constexpr const char* kVictimName = "victim";
constexpr const char* kKillerName = "killer";
constexpr const char* kGunName = "gun";
constexpr const char* kBodyPartName = "body";

// The killer's actor: what UserActor returns for the killer's slot (a valid one unless a test replaces it).
constexpr std::int16_t kKillerActorIndex = 5;
constexpr std::uint16_t kKillerActorGeneration = 6;
constexpr std::uint32_t kKillerActorUid = 0x77;

// The component's own actor: what ComponentOwner returns, and the actor the owner lookup is keyed on.
constexpr std::int16_t kComponentIndex = 7;
constexpr std::uint16_t kComponentGeneration = 3;
constexpr std::uint32_t kComponentUid = 9;

// ---- the handle map, the rows and the stats records -----------------------------------------------------------------------
constexpr int kHandleGenerationShift = 16;
constexpr std::uint32_t kHandleIndex = 3;                    // the handle-table entry the body reads
constexpr std::uint32_t kHandleValue = (std::uint32_t{1} << kHandleGenerationShift) | kHandleIndex;
constexpr std::size_t kHandleCount = 4;
constexpr std::size_t kRowCount = 2;
constexpr std::size_t kRowIndex = 1;                         // the row the handle map names
constexpr std::size_t kOtherRowIndex = 0;                    // a row no call may touch
constexpr std::size_t kTableCapacity = kMaxDamageTypes + 1;  // one slot past the cap, so a mutant's insert stays in bounds
constexpr float kMaxHealth = 100.0f;
constexpr float kMaxShield = 50.0f;
constexpr float kStatsSecondMaxShield = 40.0f;               // the second stats record (dataidx 1)
constexpr float kStatsSecondMaxHealth = 80.0f;
constexpr float kOtherHealth = 7.0f;
constexpr float kOtherShield = 9.0f;
constexpr float kHitX = 1.5f;
constexpr float kHitY = 2.5f;
constexpr float kHitZ = 3.5f;
constexpr float kKillerX = 4.25f;
constexpr float kKillerY = 5.25f;
constexpr float kKillerZ = 6.25f;

// The body reads a whole SR15NetUserInfo array past the one the reconstruction declares (m_users[1]) and a whole SUserSlot array
// past its declared 16 entries (m_userSlots[17]); the harness gives the game object room for those reads.
constexpr std::size_t kNetStorageBytes = sizeof(nrg::CR15NetGame) + 16 * sizeof(nrg::SR15NetUserInfo);

// ---- damage amounts (distinct, so each expected value names its branch) ---------------------------------------------------
constexpr float kDamageTiny = 10.0f;
constexpr float kDamageSmall = 30.0f;
constexpr float kDamageDouble = 2.0f * kMaxShield;           // exactly twice the shield: the boundary of the overflow rule
constexpr float kDamageOverflow = 120.0f;
constexpr float kShieldOverfull = 80.0f;                     // a shield above its own maximum
constexpr float kHealthAtDeath = 30.0f;                      // health a hit of kDamageSmall takes to 0
constexpr float kHealthOverfull = 130.0f;                    // health above its own maximum

// ---- the recorder: fakes write here; `self` is kept apart from the arguments -----------------------------------------------
struct ComponentEventRecord {
  const void* self;
  std::int64_t event;
  ne::SActor actor;
  std::int64_t type;
  unsigned int flags;
};
struct SendEventRecord {
  const void* self;
  std::int64_t event;
  std::int64_t type;
  unsigned int flags;
  std::vector<unsigned char> payload;
};
struct BroadcastRecord {
  const void* self;
  std::uint64_t peer;
  std::uint64_t flags;
  std::vector<unsigned char> payload;
  const void* extra;
  unsigned long long extraSize;
};
struct LogRecord {
  unsigned int level;
  std::uint64_t channel;
  const char* format;
  const char* killerName;
  const char* victimName;
  int team;
  const char* gunName;
  double x;
  double y;
  double z;
};
struct ConstructRecord {
  const void* self;
  const void* space;
  ne::SActorGUID guid;
  std::int64_t name;
  int calls;
};
struct UserIdRecord {
  const void* self;
  ne::SActorGUID guid;
};
struct UserActorRecord {
  const void* self;
  unsigned short slot;
};
struct OwnerRecord {
  const void* self;
  std::uint32_t handle;
};
struct TransformRecord {
  const void* self;
  std::uint32_t handle;
};
struct InsertRecord {
  std::uint64_t index;
  std::uint64_t n;
  std::uint64_t countBefore;
  const void* items;
  std::int64_t key;
  std::uint32_t reservedAtInsert;
  float valueAtInsert;
};
struct FillRecord {
  const void* dst;
  unsigned char value;
  unsigned long long size;
};
struct Recorder {
  std::vector<ComponentEventRecord> componentEvents;
  std::vector<SendEventRecord> events;
  std::vector<BroadcastRecord> broadcasts;
  std::vector<LogRecord> logs;
  std::vector<UserIdRecord> userIds;
  std::vector<UserActorRecord> userActors;
  std::vector<OwnerRecord> owners;
  std::vector<TransformRecord> transforms;
  std::vector<InsertRecord> inserts;
  std::vector<FillRecord> fills;
  ConstructRecord construct{};
  int sortCalls = 0;
};
inline Recorder g_rec;

// The user the game says every actor belongs to (CR15NetGame::UserId returns it for every guid).
inline std::uint32_t g_userValue = kVictimUser;
// What CR15NetGame::UserActor returns for the killer's slot, and what the handle fake sees when a test makes the guard fail.
inline ne::SActorGUID g_userActor{};
inline int g_componentValid = kComponentValid;
inline bool g_constructNullSystem = false;
inline ne::CClock g_clock{};
inline ne::CTransformCS g_transform;

}  // namespace pds_fixture

using pds_fixture::kHealthAtDeath;

// ---- fakes for the body's external calls ------------------------------------------------------------------------------------

namespace NRadEngine {

const char* CSymbol64::String() const {
  return value == ::pds_fixture::kGunValue ? ::pds_fixture::kGunName : ::pds_fixture::kBodyPartName;
}
const SPeer SPeer::kAllPeers = {::pds_fixture::kAllPeersValue};
const uint64_t CBroadcaster::kReliable = ::pds_fixture::kReliableFlag;
const uint64_t kR15MaxDamageTypes = ::pds_fixture::kMaxDamageTypes;

void CMemory::Fill(void* dst, unsigned char value, unsigned long long size) {
  ::pds_fixture::g_rec.fills.push_back({dst, value, size});
  std::memset(dst, value, size);
}

namespace NWriteLog {
void WriteLog(ELogLevel level, unsigned long long channel, const char* format, ...) {
  ::pds_fixture::LogRecord rec{};
  rec.level = static_cast<unsigned int>(level);
  rec.channel = channel;
  rec.format = format;
  if (format == DAT_032c997a) {
    va_list ap;
    va_start(ap, format);
    rec.killerName = va_arg(ap, const char*);
    rec.victimName = va_arg(ap, const char*);
    rec.team = va_arg(ap, int);
    rec.gunName = va_arg(ap, const char*);
    rec.x = va_arg(ap, double);
    rec.y = va_arg(ap, double);
    rec.z = va_arg(ap, double);
    va_end(ap);
  }
  ::pds_fixture::g_rec.logs.push_back(rec);
}
}  // namespace NWriteLog

template <unsigned long long N, typename P, typename C, typename Q>
void Sort(P, unsigned long long, const C&, const Q&) {
  ++::pds_fixture::g_rec.sortCalls;
}

// Inserts n items at `index` the way the table does: the entries from `index` on move up, then the items go in.
template <typename T>
void CTable<T>::Insert(unsigned long long index, const T* items, unsigned long long n) {
  ::pds_fixture::InsertRecord rec{};
  rec.index = index;
  rec.n = n;
  rec.countBefore = this->count;
  rec.items = items;
  rec.key = items[0].key.value;
  rec.reservedAtInsert = items[0].reserved;
  rec.valueAtInsert = items[0].value;
  ::pds_fixture::g_rec.inserts.push_back(rec);
  for (unsigned long long k = this->count; k > index; --k) data[k - 1 + n] = data[k - 1];
  for (unsigned long long k = 0; k < n; ++k) data[index + k] = items[k];
  this->count += n;
}

template <typename T>
void CComponentHandle<T>::RefreshCache() const {}

// The body's CComponentHandle<CTransformCS> is constructed through ConstructHandle, bound to the constructor's C2 symbol. The
// fake records its receiver, its game space, its actor guid and its name, and makes the handle name the killer's transform.
void ConstructHandle(CComponentHandle<CTransformCS>* self, CncaGameSpaceMT* space, const SActorGUID& guid, CSymbol64 name)
    __asm__("_ZN10NRadEngine16CComponentHandleINS_12CTransformCSEEC2EPNS_15CncaGameSpaceMTERKNS_10SActorGUIDENS_9CSymbol64E");
void ConstructHandle(CComponentHandle<CTransformCS>* self, CncaGameSpaceMT* space, const SActorGUID& guid, CSymbol64 name) {
  ::pds_fixture::g_rec.construct = {self, space, guid, name.value, ::pds_fixture::g_rec.construct.calls + 1};
  self->m_space = space;
  self->m_system = ::pds_fixture::g_constructNullSystem ? nullptr : &::pds_fixture::g_transform;
  self->m_handle = SCompactPoolHandle{::pds_fixture::kKillerHandle};
}

// CComponentSystem's virtual functions: the component's vtable is emitted here (v00 is its key function).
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
int CComponentSystem::IsComponentValid(SCompactPoolHandle) const { return ::pds_fixture::g_componentValid; }
void CComponentSystem::ComponentGUID() {}
SComponentID CComponentSystem::ComponentID(SCompactPoolHandle) const {
  return SComponentID{SActor{::pds_fixture::kComponentIndex, ::pds_fixture::kComponentGeneration, ::pds_fixture::kComponentUid},
                      CSymbol64{::pds_fixture::kComponentType}};
}
SActor CComponentSystem::ComponentOwner(SCompactPoolHandle hdamage) const {
  ::pds_fixture::g_rec.owners.push_back({this, hdamage.value});
  return SActor{::pds_fixture::kComponentIndex, ::pds_fixture::kComponentGeneration, ::pds_fixture::kComponentUid};
}

CTransformQ CTransformCS::ComputeLocalToWorldTransfQ(SCompactPoolHandle hdamage) const {
  ::pds_fixture::g_rec.transforms.push_back({this, hdamage.value});
  CTransformQ q{};
  q.position = C3Vector(::pds_fixture::kKillerX, ::pds_fixture::kKillerY, ::pds_fixture::kKillerZ);
  return q;
}

void CncaGameSpace::SendComponentEventGlobal(CSymbol64 event, SActor actor, CSymbol64 component, unsigned int flags) {
  ::pds_fixture::g_rec.componentEvents.push_back({this, event.value, actor, component.value, flags});
}

void CncaGameSpace::SendEventGlobal(CSymbol64 event, const void* data, unsigned long long size, CSymbol64 type,
                                    unsigned int flags) {
  const auto* bytes = static_cast<const unsigned char*>(data);
  ::pds_fixture::g_rec.events.push_back({this, event.value, type.value, flags, std::vector<unsigned char>(bytes, bytes + size)});
}

const CClock* CncaGameSpace::GlobalClock() const { return &::pds_fixture::g_clock; }

}  // namespace NRadEngine

namespace NRadEngine::NRadGame {

const SR15NetUserId SR15NetUserId::kInvalid = {::pds_fixture::kInvalidUserValue};

SR15NetUserId CR15NetGame::UserId(SActorGUID guid) const {
  ::pds_fixture::g_rec.userIds.push_back({this, guid});
  return SR15NetUserId{::pds_fixture::g_userValue};
}
SActorGUID CR15NetGame::UserActor(unsigned short slot) const {
  ::pds_fixture::g_rec.userActors.push_back({this, slot});
  return ::pds_fixture::g_userActor;
}
const char* CR15NetGame::UserName(SR15NetUserId id) const {
  return id.value == ::pds_fixture::kKillerUser ? ::pds_fixture::kKillerName : ::pds_fixture::kVictimName;
}

template <typename T>
void CR15NetGame::Broadcast(const T& message, const void* extra, unsigned long long extraSize, SPeer peer, unsigned long long flags) {
  const auto* bytes = reinterpret_cast<const unsigned char*>(&message);
  ::pds_fixture::BroadcastRecord rec{};
  rec.self = this;
  rec.peer = peer.value;
  rec.flags = flags;
  rec.payload = std::vector<unsigned char>(bytes, bytes + sizeof(T));
  rec.extra = extra;
  rec.extraSize = extraSize;
  ::pds_fixture::g_rec.broadcasts.push_back(rec);
}

}  // namespace NRadEngine::NRadGame

// The game's data symbols and globals the body reads by address (see the symbol constants above).
alignas(8) const char DAT_032cf5c4[8] = {1, 0, 0, 0, 0, 0, 0, 0};
alignas(8) const char DAT_032cf5f0[8] = {0, 1, 0, 0, 0, 0, 0, 0};
alignas(8) const char DAT_032c9968[8] = {0, 0, 1, 0, 0, 0, 0, 0};
alignas(8) const char DAT_02cb19b1[8] = {0, 0, 0, 1, 0, 0, 0, 0};
alignas(8) const char DAT_032c99b5[8] = {0, 0, 0, 0, 1, 0, 0, 0};
alignas(8) const char DAT_02cb1987[8] = {0, 0, 0, 0, 0, 1, 0, 0};
alignas(8) const char DAT_032cf611[8] = {0, 0, 0, 0, 0, 0, 1, 0};
const char DAT_032c997a[] = "kill";
const char DAT_032c99c8[] = "table full";
alignas(16) const NRadEngine::SActorGUID DAT_032c7650 = {};
const int64_t DAT_038af970 = pds_fixture::kHeadshotPart;

// ---- the harness ------------------------------------------------------------------------------------------------------------

namespace {

constexpr std::int16_t kOwnerPlayer = -1;  // the owner of a player's component: the player branch
constexpr std::int16_t kOwnerOther = 0;    // any other owner: the health-only branch
constexpr std::uint8_t kNoFlags = 0;

struct Scenario {
  std::uint8_t flags = kNoFlags;
  std::int16_t owner = kOwnerPlayer;
  float health = pds_fixture::kMaxHealth;
  float shield = pds_fixture::kMaxShield;
  std::uint64_t tableCount = 0;
  bool tableDirty = false;
  bool userValid = true;
  std::uint32_t killer = pds_fixture::kKillerUser;
  std::uint16_t dataidx = 0;
  std::vector<std::pair<std::int64_t, float>> entries;  // the table's keys and values, in order (count = their number)
};

// The scenario of a health death with the shield already broken: the kill payloads and the kill's log line are sent.
Scenario DeathScenario() {
  Scenario s;
  s.flags = oc::kFlagFirstPoolSpent;
  s.shield = 0.0f;
  s.health = kHealthAtDeath;
  return s;
}

class Harness {
 public:
  explicit Harness(const Scenario& s) : net_mem_(std::make_unique<unsigned char[]>(pds_fixture::kNetStorageBytes)) {
    pds_fixture::g_rec = pds_fixture::Recorder{};
    pds_fixture::g_clock.microseconds = pds_fixture::kClockMicroseconds;
    pds_fixture::g_userValue = s.userValid ? pds_fixture::kVictimUser : pds_fixture::kInvalidUserValue;
    pds_fixture::g_userActor = ne::SActorGUID{pds_fixture::kGameSpaceId,
                                              ne::SActor{pds_fixture::kKillerActorIndex, pds_fixture::kKillerActorGeneration,
                                                         pds_fixture::kKillerActorUid}};
    pds_fixture::g_componentValid = pds_fixture::kComponentValid;
    pds_fixture::g_constructNullSystem = false;

    net_ = reinterpret_cast<nrg::CR15NetGame*>(net_mem_.get());
    space_.id = pds_fixture::kGameSpaceId;
    net_->m_userSlots[pds_fixture::kVictimSlot] = nrg::SUserSlot{0, static_cast<std::uint16_t>(pds_fixture::kVictimGeneration)};
    net_->m_userSlots[pds_fixture::kKillerSlot] = nrg::SUserSlot{1, static_cast<std::uint16_t>(pds_fixture::kKillerGeneration)};
    net_->m_users[0].teamslot = pds_fixture::kVictimTeam;

    props_[0].maxshield = pds_fixture::kMaxShield;
    props_[0].maxhealth = pds_fixture::kMaxHealth;
    props_[1].maxshield = pds_fixture::kStatsSecondMaxShield;
    props_[1].maxhealth = pds_fixture::kStatsSecondMaxHealth;
    props_ptr_ = props_;

    handle_map_[pds_fixture::kHandleIndex].index = static_cast<std::uint16_t>(pds_fixture::kRowIndex);
    for (std::size_t i = 0; i < pds_fixture::kRowCount; ++i) {
      actors_[i].actor = ne::SActor{static_cast<std::int16_t>(i), 0, 0};
    }

    auto& row = rows_[pds_fixture::kRowIndex];
    row.dataidx = s.dataidx;
    row.flags = s.flags;
    row.owner = s.owner;
    row.currenthealth = s.health;
    row.currentshield = s.shield;
    row.lasthitshooter = nrg::SR15NetUserId{s.killer};
    row.lasthitguntype = ne::CSymbol64{pds_fixture::kGunValue};
    row.lasthitposition = ne::C3Vector(pds_fixture::kHitX, pds_fixture::kHitY, pds_fixture::kHitZ);
    row.dmgpertype.data = table_data_;
    for (std::size_t i = 0; i < s.entries.size(); ++i) {
      table_data_[i].key = ne::CSymbol64{s.entries[i].first};
      table_data_[i].value = s.entries[i].second;
      table_data_[i].reserved = 0;
    }
    row.dmgpertype.count = s.entries.empty() ? s.tableCount : s.entries.size();
    row.dmgpertype.flags = s.tableDirty ? 1u : 0u;

    auto& other = rows_[pds_fixture::kOtherRowIndex];
    other.currenthealth = pds_fixture::kOtherHealth;
    other.currentshield = pds_fixture::kOtherShield;

    component_.m_gameSpace = &space_;
    component_.m_netGame = net_;
    component_.m_props = &props_ptr_;
    component_.m_handleMap = handle_map_;
    component_.m_components = rows_;
    component_.m_actors = actors_;
  }

  // Each call is checked against the row no call may touch: after every hit the other row keeps its bytes.
  void Hit(float damage, std::int64_t bodyPart = pds_fixture::kOtherBodyPart, std::int64_t dmgtype = pds_fixture::kDamageType) {
    component_.ProcessDamageServer(ne::SCompactPoolHandle{pds_fixture::kHandleValue}, damage, ne::CSymbol64{dmgtype},
                                   ne::CSymbol64{bodyPart});
    const auto& other = OtherRow();
    EXPECT_FLOAT_EQ(other.currenthealth, pds_fixture::kOtherHealth);
    EXPECT_FLOAT_EQ(other.currentshield, pds_fixture::kOtherShield);
    EXPECT_EQ(other.flags, 0);
    EXPECT_EQ(other.dmgpertype.count, 0u);
  }

  const nrg::SR15NetDamageableCI& Row() const { return rows_[pds_fixture::kRowIndex]; }
  const nrg::SR15NetDamageableCI& OtherRow() const { return rows_[pds_fixture::kOtherRowIndex]; }
  const ne::CncaGameSpace* Space() const { return &space_; }
  const nrg::CR15NetDamageableCS* Component() const { return &component_; }
  nrg::CR15NetGame& Net() { return *net_; }
  const ne::CSimpleKey<float, ne::CSymbol64>* Table() const { return table_data_; }

 private:
  nrg::CR15NetDamageableCS component_{};
  ne::CncaGameSpace space_{};
  std::unique_ptr<unsigned char[]> net_mem_;
  nrg::CR15NetGame* net_ = nullptr;
  nrg::SR15NetDamageableCD::SProperties props_[2]{};
  nrg::SR15NetDamageableCD::SProperties* props_ptr_ = nullptr;
  nrg::SHandleSlot handle_map_[pds_fixture::kHandleCount]{};
  nrg::SR15NetDamageableCI rows_[pds_fixture::kRowCount]{};
  nrg::SR15NetDamageableActor actors_[pds_fixture::kRowCount]{};
  ne::CSimpleKey<float, ne::CSymbol64> table_data_[pds_fixture::kTableCapacity]{};
};

std::vector<pds_fixture::ComponentEventRecord> ComponentEventsWith(std::int64_t event) {
  std::vector<pds_fixture::ComponentEventRecord> out;
  for (const auto& e : pds_fixture::g_rec.componentEvents) {
    if (e.event == event) out.push_back(e);
  }
  return out;
}

std::size_t SendEventsWith(std::int64_t event) {
  std::size_t n = 0;
  for (const auto& e : pds_fixture::g_rec.events) {
    if (e.event == event) ++n;
  }
  return n;
}

const pds_fixture::SendEventRecord& OnlySendEvent(std::int64_t event) {
  static const pds_fixture::SendEventRecord kNone{};
  for (const auto& e : pds_fixture::g_rec.events) {
    if (e.event == event) return e;
  }
  return kNone;
}

template <typename T>
T PayloadAs(const std::vector<unsigned char>& payload) {
  T value{};
  if (payload.size() != sizeof(T)) return value;
  std::memcpy(&value, payload.data(), sizeof(T));
  return value;
}

bool SameGuid(const ne::SActorGUID& a, const ne::SActorGUID& b) {
  return a.gameSpace == b.gameSpace && a.actor.index == b.actor.index && a.actor.generation == b.actor.generation &&
         a.actor.uid == b.actor.uid;
}

}  // namespace

// ---- layout: the reconstruction's own structs carry the offsets and strides the targets header records -----------------------
constexpr std::size_t kRowGunOffset = 0xb0;  // lasthitguntype, the last field of the row record
constexpr std::size_t kRowFirstPoolFloat = 0x1c;

TEST(ProcessDamageServerLayout, ComponentMembersSitAtTheRecordedOffsets) {
  nrg::CR15NetDamageableCS component{};
  const auto* base = reinterpret_cast<const char*>(&component);
  EXPECT_EQ(reinterpret_cast<const char*>(&component.m_props) - base, static_cast<std::ptrdiff_t>(oc::kThisStats));
  EXPECT_EQ(reinterpret_cast<const char*>(&component.m_handleMap) - base, static_cast<std::ptrdiff_t>(oc::kThisHandleTable));
  EXPECT_EQ(reinterpret_cast<const char*>(&component.m_components) - base, static_cast<std::ptrdiff_t>(oc::kThisRows));
}

TEST(ProcessDamageServerLayout, RecordStridesAndFieldOffsetsMatchTheTargetsHeader) {
  EXPECT_EQ(sizeof(nrg::SR15NetDamageableCI), oc::kRowStride);
  EXPECT_EQ(sizeof(nrg::SR15NetDamageableCD::SProperties), oc::kStatsStride);
  EXPECT_EQ(sizeof(nrg::SHandleSlot), oc::kHandleStride);
  EXPECT_EQ(offsetof(nrg::SR15NetDamageableCI, dataidx), oc::kRowStatsIndex);
  EXPECT_EQ(offsetof(nrg::SR15NetDamageableCI, flags), oc::kRowFlags);
  EXPECT_EQ(offsetof(nrg::SR15NetDamageableCI, currentshield), oc::kRowFirstPool);
  EXPECT_EQ(offsetof(nrg::SR15NetDamageableCI, currenthealth), oc::kRowSecondPool);
  EXPECT_EQ(offsetof(nrg::SR15NetDamageableCI, lasthitguntype), kRowGunOffset);
  EXPECT_EQ(offsetof(nrg::SR15NetDamageableCD::SProperties, maxshield), oc::kStatsFirstPoolCap);
  EXPECT_EQ(offsetof(nrg::SR15NetDamageableCD::SProperties, maxhealth), oc::kStatsSecondPoolCap);
  EXPECT_EQ(kRowFirstPoolFloat, oc::kRowFirstPool);
}

// The Quest payloads the kill sends: SR15NetDamageablePlayerKilled is 24 bytes with the damage type at +8 (the PC layout is 16 bytes
// without it, per the body's comment); SR15NetPlayerKilledEvent is 48 bytes. The PC bind must map these, so they are pinned here.
TEST(ProcessDamageServerLayout, KillPayloadLayoutIsTheQuestLayout) {
  EXPECT_EQ(sizeof(nrg::SR15NetDamageablePlayerKilled), 24u);
  EXPECT_EQ(offsetof(nrg::SR15NetDamageablePlayerKilled, gamespace), 0u);
  EXPECT_EQ(offsetof(nrg::SR15NetDamageablePlayerKilled, dmgtype), 8u);
  EXPECT_EQ(offsetof(nrg::SR15NetDamageablePlayerKilled, killedid), 16u);
  EXPECT_EQ(offsetof(nrg::SR15NetDamageablePlayerKilled, killerid), 20u);
  EXPECT_EQ(sizeof(nrg::SR15NetPlayerKilledEvent), 48u);
  EXPECT_EQ(offsetof(nrg::SR15NetPlayerKilledEvent, killerid), 0u);
  EXPECT_EQ(offsetof(nrg::SR15NetPlayerKilledEvent, killedid), 4u);
  EXPECT_EQ(offsetof(nrg::SR15NetPlayerKilledEvent, killedlocation), 8u);
  EXPECT_EQ(offsetof(nrg::SR15NetPlayerKilledEvent, killerpos), 20u);
  EXPECT_EQ(offsetof(nrg::SR15NetPlayerKilledEvent, damageamt), 32u);
  EXPECT_EQ(offsetof(nrg::SR15NetPlayerKilledEvent, washeadshot), 36u);
  EXPECT_EQ(offsetof(nrg::SR15NetPlayerKilledEvent, killingweapon), 40u);
}

// ---- the dead bit and the other flag bits ---------------------------------------------------------------------------------

// The dead bit (flags bit 2, mask 4) returns before anything is read or written.
TEST(ProcessDamageServer, DeadBitReturnsWithNoEffect) {
  Scenario s;
  s.flags = oc::kFlagDead;
  Harness h(s);
  h.Hit(pds_fixture::kDamageSmall);
  EXPECT_TRUE(pds_fixture::g_rec.componentEvents.empty());
  EXPECT_TRUE(pds_fixture::g_rec.events.empty());
  EXPECT_TRUE(pds_fixture::g_rec.logs.empty());
  EXPECT_EQ(h.Row().flags, oc::kFlagDead);
  EXPECT_FLOAT_EQ(h.Row().currenthealth, pds_fixture::kMaxHealth);
  EXPECT_FLOAT_EQ(h.Row().currentshield, pds_fixture::kMaxShield);
  EXPECT_EQ(h.Row().dmgpertype.count, 0u);
}

// The first-spent bit (flags bit 1, mask 2) does not return: the hit runs, and the health pool is then the one reached.
TEST(ProcessDamageServer, ShieldBrokenBitAloneDoesNotReturn) {
  Scenario s;
  s.flags = oc::kFlagFirstPoolSpent;
  Harness h(s);
  h.Hit(pds_fixture::kDamageSmall);
  EXPECT_FLOAT_EQ(h.Row().currentshield, pds_fixture::kMaxShield - pds_fixture::kDamageSmall);
  EXPECT_FLOAT_EQ(h.Row().currenthealth, pds_fixture::kMaxHealth);
  EXPECT_EQ(h.Row().flags, oc::kFlagFirstPoolSpent);
  EXPECT_EQ(pds_fixture::g_rec.componentEvents.size(), 1u);  // the per-hit event only
}

// Every flag byte without the dead bit: the hit runs, and what comes out is the byte with bit 0 cleared and every other bit kept.
TEST(ProcessDamageServer, EveryFlagByteWithoutTheDeadBitKeepsAllBitsButBitZero) {
  constexpr std::uint32_t kByteValues = 256;
  for (std::uint32_t value = 0; value < kByteValues; ++value) {
    if ((value & oc::kFlagDead) != 0) continue;
    Scenario s;
    s.flags = static_cast<std::uint8_t>(value);
    Harness h(s);
    h.Hit(pds_fixture::kDamageSmall);
    EXPECT_EQ(h.Row().flags, static_cast<std::uint8_t>(value & ~std::uint32_t{1})) << "flags in " << value;
  }
}

// Every flag byte with the dead bit: the hit returns with the byte unchanged.
TEST(ProcessDamageServer, EveryFlagByteWithTheDeadBitIsUnchanged) {
  constexpr std::uint32_t kByteValues = 256;
  for (std::uint32_t value = 0; value < kByteValues; ++value) {
    if ((value & oc::kFlagDead) == 0) continue;
    Scenario s;
    s.flags = static_cast<std::uint8_t>(value);
    Harness h(s);
    h.Hit(pds_fixture::kDamageSmall);
    EXPECT_EQ(h.Row().flags, static_cast<std::uint8_t>(value)) << "flags in " << value;
    EXPECT_TRUE(pds_fixture::g_rec.events.empty()) << "flags in " << value;
  }
}

// Bit 0 is cleared at the end of every call that gets past the dead check.
TEST(ProcessDamageServer, BitZeroIsClearedAtTheEnd) {
  constexpr std::uint8_t kBit0AndBit3 = 0x09;
  Scenario s;
  s.flags = kBit0AndBit3;
  Harness h(s);
  h.Hit(pds_fixture::kDamageSmall);
  EXPECT_EQ(h.Row().flags, std::uint8_t{0x08});
}

// ---- the branch that chooses between the player path and the health-only path ---------------------------------------------

// The player path asks the game for the owner of the component's actor and for the owner of the component itself, each on the
// game object, keyed on the game space: the first lookup is the row's actor, the second is ComponentOwner(hdamage).
TEST(ProcessDamageServer, OwnerLookupsUseTheGameSpaceAndTheComponentsActors) {
  Harness h(Scenario{});
  h.Hit(pds_fixture::kDamageSmall);
  ASSERT_EQ(pds_fixture::g_rec.userIds.size(), 2u);
  EXPECT_EQ(pds_fixture::g_rec.userIds[0].self, static_cast<const void*>(&h.Net()));
  EXPECT_TRUE(SameGuid(pds_fixture::g_rec.userIds[0].guid,
                       ne::SActorGUID{pds_fixture::kGameSpaceId, ne::SActor{1, 0, 0}}));  // the row's own actor (row index 1)
  EXPECT_EQ(pds_fixture::g_rec.userIds[1].self, static_cast<const void*>(&h.Net()));
  EXPECT_TRUE(SameGuid(pds_fixture::g_rec.userIds[1].guid,
                       ne::SActorGUID{pds_fixture::kGameSpaceId,
                                      ne::SActor{pds_fixture::kComponentIndex, pds_fixture::kComponentGeneration,
                                                 pds_fixture::kComponentUid}}));
  ASSERT_EQ(pds_fixture::g_rec.owners.size(), 1u);
  EXPECT_EQ(pds_fixture::g_rec.owners[0].self, static_cast<const void*>(static_cast<const ne::CComponentSystem*>(h.Component())));
  EXPECT_EQ(pds_fixture::g_rec.owners[0].handle, pds_fixture::kHandleValue);
}

// An owner other than -1 takes the health-only branch: the shield is not read, no damaged event, the raw damage goes to the table.
TEST(ProcessDamageServer, OwnerOtherThanMinusOneTakesTheHealthOnlyBranch) {
  Scenario s;
  s.owner = kOwnerOther;
  Harness h(s);
  h.Hit(pds_fixture::kDamageSmall);
  EXPECT_FLOAT_EQ(h.Row().currenthealth, pds_fixture::kMaxHealth - pds_fixture::kDamageSmall);
  EXPECT_FLOAT_EQ(h.Row().currentshield, pds_fixture::kMaxShield);
  EXPECT_TRUE(pds_fixture::g_rec.events.empty());
  // The owner lookup runs before the branch is chosen; only the victim lookup (the player path's second call) is skipped.
  ASSERT_EQ(pds_fixture::g_rec.userIds.size(), 1u);
  EXPECT_TRUE(SameGuid(pds_fixture::g_rec.userIds[0].guid, ne::SActorGUID{pds_fixture::kGameSpaceId, ne::SActor{1, 0, 0}}));
  EXPECT_TRUE(pds_fixture::g_rec.owners.empty());
  EXPECT_EQ(pds_fixture::g_rec.componentEvents.size(), 1u);
  ASSERT_EQ(h.Row().dmgpertype.count, 1u);
  EXPECT_EQ(h.Table()[0].key.value, pds_fixture::kDamageType);
  EXPECT_EQ(h.Table()[0].value, pds_fixture::g_rec.inserts[0].valueAtInsert + pds_fixture::kDamageSmall);
}

// A player-looking row whose user id is invalid takes the same health-only branch.
TEST(ProcessDamageServer, InvalidUserTakesTheHealthOnlyBranch) {
  Scenario s;
  s.userValid = false;
  Harness h(s);
  h.Hit(pds_fixture::kDamageSmall);
  EXPECT_FLOAT_EQ(h.Row().currenthealth, pds_fixture::kMaxHealth - pds_fixture::kDamageSmall);
  EXPECT_FLOAT_EQ(h.Row().currentshield, pds_fixture::kMaxShield);
  EXPECT_TRUE(pds_fixture::g_rec.events.empty());
}

// On the health-only branch, health reaching 0 sends the death event once with the component's actor, type and flags, and sets bit 2;
// no kill payload is sent.
TEST(ProcessDamageServer, HealthOnlyDeathSendsTheDeathEventAndSetsBit2) {
  Scenario s;
  s.owner = kOwnerOther;
  s.health = kHealthAtDeath - pds_fixture::kDamageTiny;
  Harness h(s);
  h.Hit(pds_fixture::kDamageSmall);
  const auto deaths = ComponentEventsWith(pds_fixture::kDeathEvent);
  ASSERT_EQ(deaths.size(), 1u);
  EXPECT_EQ(deaths[0].self, static_cast<const void*>(h.Space()));
  EXPECT_EQ(deaths[0].actor.index, pds_fixture::kComponentIndex);
  EXPECT_EQ(deaths[0].actor.generation, pds_fixture::kComponentGeneration);
  EXPECT_EQ(deaths[0].actor.uid, pds_fixture::kComponentUid);
  EXPECT_EQ(deaths[0].type, pds_fixture::kComponentType);
  EXPECT_EQ(deaths[0].flags, static_cast<unsigned int>(pds_fixture::kEventFlags));
  EXPECT_FLOAT_EQ(h.Row().currenthealth, 0.0f);
  EXPECT_EQ(h.Row().flags, oc::kFlagDead);
  EXPECT_TRUE(pds_fixture::g_rec.events.empty());
  EXPECT_TRUE(pds_fixture::g_rec.broadcasts.empty());
}

// ---- the shield (first pool, +0x1c, bit 1, event DAT_032cf5c4) ----------------------------------------------------------

// A hit the shield covers takes the damage off the shield, sends the damaged event with the dealt amount and its flags, and leaves
// health alone.
TEST(ProcessDamageServer, ShieldAbsorbsAPartialHit) {
  Harness h(Scenario{});
  h.Hit(pds_fixture::kDamageSmall);
  EXPECT_FLOAT_EQ(h.Row().currentshield, pds_fixture::kMaxShield - pds_fixture::kDamageSmall);
  EXPECT_FLOAT_EQ(h.Row().currenthealth, pds_fixture::kMaxHealth);
  EXPECT_EQ(h.Row().flags, 0);
  EXPECT_TRUE(ComponentEventsWith(pds_fixture::kShieldBrokenEvent).empty());
  EXPECT_TRUE(ComponentEventsWith(pds_fixture::kDeathEvent).empty());
  EXPECT_EQ(pds_fixture::g_rec.componentEvents.size(), 1u);  // the per-hit event
  ASSERT_EQ(pds_fixture::g_rec.events.size(), 1u);
  const auto& sent = OnlySendEvent(pds_fixture::kDamagedEvent);
  EXPECT_EQ(sent.type, pds_fixture::kDamagedType);
  EXPECT_EQ(sent.flags, static_cast<unsigned int>(pds_fixture::kEventFlags));
  EXPECT_EQ(sent.self, static_cast<const void*>(h.Space()));
  const auto damaged = PayloadAs<nrg::SR15NetPlayerDamagedEvent>(sent.payload);
  EXPECT_FLOAT_EQ(damaged.damagedealt, pds_fixture::kDamageSmall);
  EXPECT_EQ(damaged.damagedid.value, pds_fixture::kVictimUser);
  EXPECT_EQ(damaged.shooterid.value, pds_fixture::kKillerUser);
  EXPECT_FLOAT_EQ(damaged.damagedlocation.x, pds_fixture::kHitX);
  EXPECT_FLOAT_EQ(damaged.damagedlocation.y, pds_fixture::kHitY);
  EXPECT_FLOAT_EQ(damaged.damagedlocation.z, pds_fixture::kHitZ);
  EXPECT_EQ(damaged.weapondamagedby.value, pds_fixture::kGunValue);
  // The per-source table takes the damage the shield absorbed (the dealt amount), keyed by the damage type. The new entry's
  // initial value is the one the insert recorded; the body adds the dealt amount to it.
  ASSERT_EQ(h.Row().dmgpertype.count, 1u);
  ASSERT_EQ(pds_fixture::g_rec.inserts.size(), 1u);
  EXPECT_EQ(h.Table()[0].key.value, pds_fixture::kDamageType);
  EXPECT_EQ(h.Table()[0].value, pds_fixture::g_rec.inserts[0].valueAtInsert + pds_fixture::kDamageSmall);
}

// The per-hit event is sent last, once, with the game space as its receiver, and the hit time is the clock in seconds.
TEST(ProcessDamageServer, PerHitEventIsTheLastComponentEventAndTheTimeIsTheClock) {
  Harness h(Scenario{});
  h.Hit(pds_fixture::kDamageSmall);
  ASSERT_FALSE(pds_fixture::g_rec.componentEvents.empty());
  const auto& last = pds_fixture::g_rec.componentEvents.back();
  EXPECT_EQ(last.event, pds_fixture::kPerHitEvent);
  EXPECT_EQ(last.self, static_cast<const void*>(h.Space()));
  EXPECT_EQ(last.flags, static_cast<unsigned int>(pds_fixture::kEventFlags));
  EXPECT_EQ(last.actor.index, pds_fixture::kComponentIndex);
  EXPECT_EQ(last.type, pds_fixture::kComponentType);
  EXPECT_FLOAT_EQ(h.Row().lasthittimestamp,
                  static_cast<float>(pds_fixture::kClockMicroseconds) * pds_fixture::kSecondsPerMicrosecond);
}

// A hit that breaks the shield sends the shield event once, sets bit 1, and the overflow goes to health.
TEST(ProcessDamageServer, ShieldBreakSpillsTheOverflowIntoHealth) {
  Harness h(Scenario{});
  h.Hit(pds_fixture::kDamageOverflow);
  const auto first = ComponentEventsWith(pds_fixture::kShieldBrokenEvent);
  ASSERT_EQ(first.size(), 1u);
  EXPECT_EQ(first[0].self, static_cast<const void*>(h.Space()));
  EXPECT_EQ(first[0].actor.index, pds_fixture::kComponentIndex);
  EXPECT_EQ(first[0].type, pds_fixture::kComponentType);
  EXPECT_EQ(first[0].flags, static_cast<unsigned int>(pds_fixture::kEventFlags));
  EXPECT_TRUE(ComponentEventsWith(pds_fixture::kDeathEvent).empty());
  EXPECT_FLOAT_EQ(h.Row().currentshield, 0.0f);
  // Overflow = 120 - 50 = 70 comes off health: 100 - 70 = 30 left.
  EXPECT_FLOAT_EQ(h.Row().currenthealth, pds_fixture::kMaxHealth - (pds_fixture::kDamageOverflow - pds_fixture::kMaxShield));
  EXPECT_EQ(h.Row().flags, oc::kFlagFirstPoolSpent);
  const auto damaged = PayloadAs<nrg::SR15NetPlayerDamagedEvent>(OnlySendEvent(pds_fixture::kDamagedEvent).payload);
  EXPECT_FLOAT_EQ(damaged.damagedealt, pds_fixture::kDamageOverflow);
  ASSERT_EQ(h.Row().dmgpertype.count, 1u);
  EXPECT_EQ(h.Table()[0].value, pds_fixture::g_rec.inserts[0].valueAtInsert + pds_fixture::kDamageOverflow);
}

// A hit of exactly twice the shield is the boundary of the overflow rule: the whole overflow reaches health.
TEST(ProcessDamageServer, DoubleShieldBoundaryReachesHealth) {
  Harness h(Scenario{});
  h.Hit(pds_fixture::kDamageDouble);
  EXPECT_EQ(ComponentEventsWith(pds_fixture::kShieldBrokenEvent).size(), 1u);
  EXPECT_FLOAT_EQ(h.Row().currentshield, 0.0f);
  EXPECT_FLOAT_EQ(h.Row().currenthealth, pds_fixture::kMaxHealth - (pds_fixture::kDamageDouble - pds_fixture::kMaxShield));
  EXPECT_EQ(h.Row().flags, oc::kFlagFirstPoolSpent);
}

// A hit between the shield and twice the shield breaks the shield but spills nothing into health.
TEST(ProcessDamageServer, ShieldBreakBelowTheDoubleBoundarySpillsNothing) {
  Harness h(Scenario{});
  h.Hit(pds_fixture::kDamageSmall + pds_fixture::kMaxShield);
  EXPECT_EQ(ComponentEventsWith(pds_fixture::kShieldBrokenEvent).size(), 1u);
  EXPECT_FLOAT_EQ(h.Row().currentshield, 0.0f);
  EXPECT_FLOAT_EQ(h.Row().currenthealth, pds_fixture::kMaxHealth);
  // The shield event sets bit 1 whether or not anything spills: the break is what the bit records.
  EXPECT_EQ(h.Row().flags, oc::kFlagFirstPoolSpent);
  const auto damaged = PayloadAs<nrg::SR15NetPlayerDamagedEvent>(OnlySendEvent(pds_fixture::kDamagedEvent).payload);
  EXPECT_FLOAT_EQ(damaged.damagedealt, pds_fixture::kMaxShield);
}

// A shield already spent (bit 1) takes everything into health, and no shield event is sent.
TEST(ProcessDamageServer, SpentShieldSendsEverythingToHealth) {
  Scenario s;
  s.flags = oc::kFlagFirstPoolSpent;
  s.shield = 0.0f;
  Harness h(s);
  h.Hit(pds_fixture::kDamageSmall);
  EXPECT_TRUE(ComponentEventsWith(pds_fixture::kShieldBrokenEvent).empty());
  EXPECT_FLOAT_EQ(h.Row().currenthealth, pds_fixture::kMaxHealth - pds_fixture::kDamageSmall);
  EXPECT_FLOAT_EQ(h.Row().currentshield, 0.0f);
  EXPECT_EQ(h.Row().flags, oc::kFlagFirstPoolSpent);
  const auto damaged = PayloadAs<nrg::SR15NetPlayerDamagedEvent>(OnlySendEvent(pds_fixture::kDamagedEvent).payload);
  EXPECT_FLOAT_EQ(damaged.damagedealt, pds_fixture::kDamageSmall);
}

// No shield and bit 1 clear: nothing is taken, no shield event, and the damaged payload deals nothing.
TEST(ProcessDamageServer, ZeroShieldUnbrokenTakesNothing) {
  Scenario s;
  s.shield = 0.0f;
  Harness h(s);
  h.Hit(pds_fixture::kDamageSmall);
  EXPECT_TRUE(ComponentEventsWith(pds_fixture::kShieldBrokenEvent).empty());
  EXPECT_FLOAT_EQ(h.Row().currenthealth, pds_fixture::kMaxHealth);
  EXPECT_EQ(h.Row().flags, 0);
  const auto damaged = PayloadAs<nrg::SR15NetPlayerDamagedEvent>(OnlySendEvent(pds_fixture::kDamagedEvent).payload);
  EXPECT_FLOAT_EQ(damaged.damagedealt, 0.0f);
}

// A shield broken at entry (bit 1), with a partial hit: health is read once and clamped to its own maximum, and the damage that
// reaches it is zero, so health does not move.
TEST(ProcessDamageServer, BrokenShieldAtEntryDoesNotDoubleHealth) {
  Scenario s;
  s.flags = oc::kFlagFirstPoolSpent;
  s.health = 60.0f;
  Harness h(s);
  h.Hit(pds_fixture::kDamageSmall);
  EXPECT_FLOAT_EQ(h.Row().currentshield, pds_fixture::kMaxShield - pds_fixture::kDamageSmall);
  EXPECT_FLOAT_EQ(h.Row().currenthealth, 60.0f);
  const auto damaged = PayloadAs<nrg::SR15NetPlayerDamagedEvent>(OnlySendEvent(pds_fixture::kDamagedEvent).payload);
  EXPECT_FLOAT_EQ(damaged.damagedealt, pds_fixture::kDamageSmall);
  EXPECT_TRUE(ComponentEventsWith(pds_fixture::kDeathEvent).empty());
}

// A shield above its maximum is clamped to the shield's maximum (not the health's).
TEST(ProcessDamageServer, ShieldIsCappedAtItsMaximum) {
  Scenario s;
  s.shield = pds_fixture::kShieldOverfull;
  Harness h(s);
  h.Hit(pds_fixture::kDamageTiny);
  EXPECT_FLOAT_EQ(h.Row().currentshield, pds_fixture::kMaxShield);
  EXPECT_FLOAT_EQ(h.Row().currenthealth, pds_fixture::kMaxHealth);
  const auto damaged = PayloadAs<nrg::SR15NetPlayerDamagedEvent>(OnlySendEvent(pds_fixture::kDamagedEvent).payload);
  EXPECT_FLOAT_EQ(damaged.damagedealt, pds_fixture::kShieldOverfull - pds_fixture::kMaxShield);
}

// ---- health (second pool, +0x20, bit 2, event DAT_032cf5f0) ---------------------------------------------------------------

// Health reaching exactly 0 is a death (the test is "not above 0").
TEST(ProcessDamageServer, HealthReachingExactlyZeroKills) {
  Harness h(DeathScenario());
  h.Hit(pds_fixture::kDamageSmall);
  EXPECT_EQ(ComponentEventsWith(pds_fixture::kDeathEvent).size(), 1u);
  EXPECT_FLOAT_EQ(h.Row().currenthealth, 0.0f);
  EXPECT_EQ(h.Row().flags, oc::kFlagFirstPoolSpent | oc::kFlagDead);
  EXPECT_EQ(pds_fixture::g_rec.broadcasts.size(), 1u);
}

// Health at 0 already, with the shield broken: nothing is sent and the dead bit is not set.
TEST(ProcessDamageServer, DeadHealthWithBrokenShieldSendsNothing) {
  Scenario s;
  s.flags = oc::kFlagFirstPoolSpent;
  s.shield = 0.0f;
  s.health = 0.0f;
  Harness h(s);
  h.Hit(pds_fixture::kDamageSmall);
  EXPECT_TRUE(ComponentEventsWith(pds_fixture::kDeathEvent).empty());
  EXPECT_TRUE(pds_fixture::g_rec.broadcasts.empty());
  EXPECT_EQ(h.Row().flags, oc::kFlagFirstPoolSpent);
  EXPECT_FLOAT_EQ(h.Row().currenthealth, 0.0f);
}

// A health death with the shield broken: every field of the two kill payloads, the broadcast and the damaged event is set from its own
// source, and each is checked on its own (distinct values throughout).
TEST(ProcessDamageServer, KillPayloadFieldsAreEachTheirOwnValue) {
  Harness h(DeathScenario());
  h.Hit(pds_fixture::kDamageSmall, pds_fixture::kOtherBodyPart, pds_fixture::kDamageType);

  // The death event: the component's own actor, type and flags, sent on the game space.
  const auto deaths = ComponentEventsWith(pds_fixture::kDeathEvent);
  ASSERT_EQ(deaths.size(), 1u);
  EXPECT_EQ(deaths[0].self, static_cast<const void*>(h.Space()));
  EXPECT_EQ(deaths[0].actor.index, pds_fixture::kComponentIndex);
  EXPECT_EQ(deaths[0].actor.generation, pds_fixture::kComponentGeneration);
  EXPECT_EQ(deaths[0].actor.uid, pds_fixture::kComponentUid);
  EXPECT_EQ(deaths[0].type, pds_fixture::kComponentType);
  EXPECT_EQ(deaths[0].flags, static_cast<unsigned int>(pds_fixture::kEventFlags));

  // The kill event payload.
  ASSERT_EQ(SendEventsWith(pds_fixture::kKilledEvent), 1u);
  const auto& killed = OnlySendEvent(pds_fixture::kKilledEvent);
  EXPECT_EQ(killed.self, static_cast<const void*>(h.Space()));
  EXPECT_EQ(killed.type, pds_fixture::kKilledType);
  EXPECT_EQ(killed.flags, static_cast<unsigned int>(pds_fixture::kEventFlags));
  const auto evt = PayloadAs<nrg::SR15NetPlayerKilledEvent>(killed.payload);
  EXPECT_EQ(evt.killerid.value, pds_fixture::kKillerUser);
  EXPECT_EQ(evt.killedid.value, pds_fixture::kVictimUser);
  EXPECT_FLOAT_EQ(evt.killedlocation.x, pds_fixture::kHitX);
  EXPECT_FLOAT_EQ(evt.killedlocation.y, pds_fixture::kHitY);
  EXPECT_FLOAT_EQ(evt.killedlocation.z, pds_fixture::kHitZ);
  EXPECT_FLOAT_EQ(evt.killerpos.x, pds_fixture::kKillerX);
  EXPECT_FLOAT_EQ(evt.killerpos.y, pds_fixture::kKillerY);
  EXPECT_FLOAT_EQ(evt.killerpos.z, pds_fixture::kKillerZ);
  EXPECT_EQ(evt.killingweapon.value, pds_fixture::kGunValue);
  EXPECT_EQ(evt.washeadshot, 0u);
  EXPECT_FLOAT_EQ(evt.damageamt, kHealthAtDeath);

  // The broadcast: the net object is the broadcaster, to all peers, reliable, with no extra bytes.
  ASSERT_EQ(pds_fixture::g_rec.broadcasts.size(), 1u);
  const auto& broadcast = pds_fixture::g_rec.broadcasts[0];
  EXPECT_EQ(broadcast.self, static_cast<const void*>(&h.Net()));
  EXPECT_EQ(broadcast.peer, pds_fixture::kAllPeersValue);
  EXPECT_EQ(broadcast.flags, pds_fixture::kReliableFlag);
  EXPECT_EQ(broadcast.extra, nullptr);
  EXPECT_EQ(broadcast.extraSize, 0u);
  const auto killedPlayer = PayloadAs<nrg::SR15NetDamageablePlayerKilled>(broadcast.payload);
  EXPECT_EQ(killedPlayer.gamespace, pds_fixture::kGameSpaceId);
  EXPECT_EQ(killedPlayer.dmgtype.value, pds_fixture::kDamageType);
  EXPECT_EQ(killedPlayer.killedid.value, pds_fixture::kVictimUser);
  EXPECT_EQ(killedPlayer.killerid.value, pds_fixture::kKillerUser);

  // The damaged event sent before the kill's last step: its own flags, type and every field.
  const auto& damagedSend = OnlySendEvent(pds_fixture::kDamagedEvent);
  EXPECT_EQ(damagedSend.flags, static_cast<unsigned int>(pds_fixture::kEventFlags));
  EXPECT_EQ(damagedSend.type, pds_fixture::kDamagedType);
  const auto damaged = PayloadAs<nrg::SR15NetPlayerDamagedEvent>(damagedSend.payload);
  EXPECT_EQ(damaged.damagedid.value, pds_fixture::kVictimUser);
  EXPECT_EQ(damaged.shooterid.value, pds_fixture::kKillerUser);
  EXPECT_FLOAT_EQ(damaged.damagedealt, kHealthAtDeath);
  EXPECT_FLOAT_EQ(damaged.damagedlocation.x, pds_fixture::kHitX);
  EXPECT_FLOAT_EQ(damaged.damagedlocation.y, pds_fixture::kHitY);
  EXPECT_FLOAT_EQ(damaged.damagedlocation.z, pds_fixture::kHitZ);
  EXPECT_EQ(damaged.weapondamagedby.value, pds_fixture::kGunValue);
}

// A health death on the health-only branch: its death event has flags 1 and the component's actor, the same as the player path.
TEST(ProcessDamageServer, HealthOnlyDeathEventHasTheSameFlagsAndActorAsThePlayerPath) {
  Scenario s;
  s.owner = kOwnerOther;
  s.health = kHealthAtDeath - pds_fixture::kDamageTiny;
  Harness h(s);
  h.Hit(pds_fixture::kDamageSmall);
  const auto deaths = ComponentEventsWith(pds_fixture::kDeathEvent);
  ASSERT_EQ(deaths.size(), 1u);
  EXPECT_EQ(deaths[0].flags, static_cast<unsigned int>(pds_fixture::kEventFlags));
  EXPECT_EQ(deaths[0].actor.index, pds_fixture::kComponentIndex);
  EXPECT_EQ(deaths[0].actor.generation, pds_fixture::kComponentGeneration);
  EXPECT_EQ(deaths[0].actor.uid, pds_fixture::kComponentUid);
}

// A death in the same hit that breaks the shield: the kill payload's damage is everything dealt in the hit (the shield's 10 and the
// health's 20), not the health the victim started with (20). The two differ, so the payload's damage is pinned to the dealt amount.
TEST(ProcessDamageServer, DeathAfterAShieldBreakReportsTheWholeDamageDealt) {
  constexpr float kShieldBeforeBreak = 10.0f;
  constexpr float kHealthBeforeBreak = 20.0f;
  constexpr float kOverflowHit = 35.0f;  // breaks the 10 shield (overflow 25), then 25 is more than the 20 health
  Scenario s;
  s.shield = kShieldBeforeBreak;
  s.health = kHealthBeforeBreak;
  Harness h(s);
  h.Hit(kOverflowHit);
  EXPECT_EQ(ComponentEventsWith(pds_fixture::kDeathEvent).size(), 1u);
  EXPECT_EQ(ComponentEventsWith(pds_fixture::kShieldBrokenEvent).size(), 1u);
  const auto evt = PayloadAs<nrg::SR15NetPlayerKilledEvent>(OnlySendEvent(pds_fixture::kKilledEvent).payload);
  EXPECT_FLOAT_EQ(evt.damageamt, kShieldBeforeBreak + kHealthBeforeBreak);
  EXPECT_NE(evt.damageamt, kHealthBeforeBreak);
}

// The death's log line names the killer, the victim, the victim's team slot, the weapon and the hit place, on channel 0 at Warning.
TEST(ProcessDamageServer, WriteLogCarriesKillerVictimTeamAndWeapon) {
  Harness h(DeathScenario());
  h.Hit(pds_fixture::kDamageSmall);
  ASSERT_EQ(pds_fixture::g_rec.logs.size(), 1u);
  const auto& line = pds_fixture::g_rec.logs[0];
  EXPECT_EQ(line.format, DAT_032c997a);
  EXPECT_EQ(line.level, pds_fixture::kLevelWarning);
  EXPECT_EQ(line.channel, pds_fixture::kLogChannel);
  EXPECT_STREQ(line.killerName, pds_fixture::kKillerName);
  EXPECT_STREQ(line.victimName, pds_fixture::kVictimName);
  EXPECT_EQ(line.team, static_cast<int>(pds_fixture::kVictimTeam));
  EXPECT_STREQ(line.gunName, pds_fixture::kGunName);
  EXPECT_DOUBLE_EQ(line.x, static_cast<double>(pds_fixture::kHitX));
  EXPECT_DOUBLE_EQ(line.y, static_cast<double>(pds_fixture::kHitY));
  EXPECT_DOUBLE_EQ(line.z, static_cast<double>(pds_fixture::kHitZ));
}

// The victim's team is read from the slot the table names for the victim's id, which need not be the index in the id.
TEST(ProcessDamageServer, VictimTeamIsReadFromTheSlotTheTableNames) {
  Harness h(DeathScenario());
  h.Net().m_userSlots[pds_fixture::kVictimSlot] =
      nrg::SUserSlot{static_cast<std::uint16_t>(pds_fixture::kVictimMovedSlot),
                     static_cast<std::uint16_t>(pds_fixture::kVictimGeneration)};
  (h.Net().m_users + pds_fixture::kVictimMovedSlot)->teamslot = pds_fixture::kVictimMovedTeam;  // past the declared [1]
  h.Hit(pds_fixture::kDamageSmall);
  ASSERT_EQ(pds_fixture::g_rec.logs.size(), 1u);
  EXPECT_EQ(pds_fixture::g_rec.logs[0].team, static_cast<int>(pds_fixture::kVictimMovedTeam));
}

// The headshot flag is set exactly when the body-part argument equals the local body part; the damage type never sets it.
TEST(ProcessDamageServer, HeadshotFlagFollowsTheBodyPartArgument) {
  for (const auto& [bodyPart, expected] :
       {std::pair<std::int64_t, std::uint32_t>{pds_fixture::kHeadshotPart, 1u},
        std::pair<std::int64_t, std::uint32_t>{pds_fixture::kOtherBodyPart, 0u}}) {
    Harness h(DeathScenario());
    h.Hit(pds_fixture::kDamageSmall, bodyPart, pds_fixture::kHeadshotPart + pds_fixture::kDamageType);
    const auto evt = PayloadAs<nrg::SR15NetPlayerKilledEvent>(OnlySendEvent(pds_fixture::kKilledEvent).payload);
    EXPECT_EQ(evt.washeadshot, expected) << "body part " << bodyPart;
    const auto killedPlayer = PayloadAs<nrg::SR15NetDamageablePlayerKilled>(pds_fixture::g_rec.broadcasts[0].payload);
    EXPECT_EQ(killedPlayer.dmgtype.value, pds_fixture::kHeadshotPart + pds_fixture::kDamageType);
  }
}

// ---- the killer's place: every guard of KillerPosition, and every argument it passes on -------------------------------------

// The killer's place is the transform of the killer's actor, read through a handle the body constructs for it. Each argument is
// checked against its own value: the slot to UserActor, the guid to ConstructHandle, the handle to ComputeLocalToWorldTransfQ.
TEST(ProcessDamageServer, KillerPositionReadsTheKillersActorAndHandle) {
  Harness h(DeathScenario());
  h.Hit(pds_fixture::kDamageSmall);
  ASSERT_EQ(pds_fixture::g_rec.userActors.size(), 1u);
  EXPECT_EQ(pds_fixture::g_rec.userActors[0].self, static_cast<const void*>(&h.Net()));
  EXPECT_EQ(pds_fixture::g_rec.userActors[0].slot, pds_fixture::kKillerSlot);
  EXPECT_EQ(pds_fixture::g_rec.construct.calls, 1);
  EXPECT_EQ(pds_fixture::g_rec.construct.space, static_cast<const void*>(h.Space()));
  EXPECT_EQ(pds_fixture::g_rec.construct.name, std::int64_t{-1});
  EXPECT_TRUE(SameGuid(pds_fixture::g_rec.construct.guid, pds_fixture::g_userActor));
  ASSERT_EQ(pds_fixture::g_rec.transforms.size(), 1u);
  EXPECT_EQ(pds_fixture::g_rec.transforms[0].self, static_cast<const void*>(&pds_fixture::g_transform));
  EXPECT_EQ(pds_fixture::g_rec.transforms[0].handle, pds_fixture::kKillerHandle);
  const auto evt = PayloadAs<nrg::SR15NetPlayerKilledEvent>(OnlySendEvent(pds_fixture::kKilledEvent).payload);
  EXPECT_FLOAT_EQ(evt.killerpos.x, pds_fixture::kKillerX);
  EXPECT_FLOAT_EQ(evt.killerpos.y, pds_fixture::kKillerY);
  EXPECT_FLOAT_EQ(evt.killerpos.z, pds_fixture::kKillerZ);
}

// Guard 1: a killer whose generation is 0xffff takes no position, even with a slot-table generation that matches it.
TEST(ProcessDamageServerKillerPosition, GenerationAllOnesTakesNoPosition) {
  Scenario s = DeathScenario();
  s.killer = (std::uint32_t{0xffff} << pds_fixture::kUserGenerationShift) | pds_fixture::kKillerSlot;
  Harness h(s);
  h.Net().m_userSlots[pds_fixture::kKillerSlot].generation = 0xffff;
  h.Hit(pds_fixture::kDamageSmall);
  EXPECT_TRUE(pds_fixture::g_rec.userActors.empty());
  EXPECT_EQ(pds_fixture::g_rec.construct.calls, 0);
  EXPECT_TRUE(pds_fixture::g_rec.transforms.empty());
  const auto evt = PayloadAs<nrg::SR15NetPlayerKilledEvent>(OnlySendEvent(pds_fixture::kKilledEvent).payload);
  EXPECT_FLOAT_EQ(evt.killerpos.x, 0.0f);
  EXPECT_FLOAT_EQ(evt.killerpos.y, 0.0f);
  EXPECT_FLOAT_EQ(evt.killerpos.z, 0.0f);
}

// Guard 2: a killer whose slot-table entry names slot 0xffff takes no position.
TEST(ProcessDamageServerKillerPosition, SlotFFFFTakesNoPosition) {
  Harness h(DeathScenario());
  h.Net().m_userSlots[pds_fixture::kKillerSlot].slot = 0xffff;
  h.Hit(pds_fixture::kDamageSmall);
  EXPECT_TRUE(pds_fixture::g_rec.userActors.empty());
  EXPECT_EQ(pds_fixture::g_rec.construct.calls, 0);
  const auto evt = PayloadAs<nrg::SR15NetPlayerKilledEvent>(OnlySendEvent(pds_fixture::kKilledEvent).payload);
  EXPECT_FLOAT_EQ(evt.killerpos.x, 0.0f);
}

// Guard 3: a killer id with a bit above the 4-bit field takes no position, even when the slot table has an entry at that index.
TEST(ProcessDamageServerKillerPosition, IdBitsAboveTheMaskTakeNoPosition) {
  Scenario s = DeathScenario();
  s.killer = (pds_fixture::kKillerGeneration << pds_fixture::kUserGenerationShift) | pds_fixture::kKillerMaskedIndex;
  Harness h(s);
  // Past the declared 16 entries: the body indexes the slot table by the id's low 16 bits.
  auto* slot = reinterpret_cast<nrg::SUserSlot*>(reinterpret_cast<std::uintptr_t>(h.Net().m_userSlots) +
                                                 pds_fixture::kKillerMaskedIndex * sizeof(nrg::SUserSlot));
  *slot = nrg::SUserSlot{static_cast<std::uint16_t>(pds_fixture::kKillerSlot), static_cast<std::uint16_t>(pds_fixture::kKillerGeneration)};
  h.Hit(pds_fixture::kDamageSmall);
  EXPECT_TRUE(pds_fixture::g_rec.userActors.empty());
  EXPECT_EQ(pds_fixture::g_rec.construct.calls, 0);
}

// Guard 4: a killer whose generation does not match the slot table's generation takes no position.
TEST(ProcessDamageServerKillerPosition, GenerationMustMatchTheSlotTable) {
  Harness h(DeathScenario());
  h.Net().m_userSlots[pds_fixture::kKillerSlot].generation = static_cast<std::uint16_t>(pds_fixture::kKillerGeneration + 1);
  h.Hit(pds_fixture::kDamageSmall);
  EXPECT_TRUE(pds_fixture::g_rec.userActors.empty());
  EXPECT_EQ(pds_fixture::g_rec.construct.calls, 0);
}

// Guard 5: a UserActor result in no game space (~0) takes no position.
TEST(ProcessDamageServerKillerPosition, NoGameSpaceTakesNoPosition) {
  Harness h(DeathScenario());
  pds_fixture::g_userActor.gameSpace = ~0ull;
  h.Hit(pds_fixture::kDamageSmall);
  EXPECT_EQ(pds_fixture::g_rec.userActors.size(), 1u);
  EXPECT_EQ(pds_fixture::g_rec.construct.calls, 0);
  EXPECT_TRUE(pds_fixture::g_rec.transforms.empty());
}

// Guard 6: a UserActor result with actor index -1 takes no position, with the game space valid.
TEST(ProcessDamageServerKillerPosition, NoActorIndexTakesNoPosition) {
  Harness h(DeathScenario());
  pds_fixture::g_userActor.actor.index = -1;
  h.Hit(pds_fixture::kDamageSmall);
  EXPECT_EQ(pds_fixture::g_rec.userActors.size(), 1u);
  EXPECT_EQ(pds_fixture::g_rec.construct.calls, 0);
  EXPECT_TRUE(pds_fixture::g_rec.transforms.empty());
}

// Guard 7: a handle that the game reports as not valid takes no position: the transform is not read.
TEST(ProcessDamageServerKillerPosition, InvalidComponentTakesNoPosition) {
  Harness h(DeathScenario());
  pds_fixture::g_componentValid = 0;
  h.Hit(pds_fixture::kDamageSmall);
  EXPECT_EQ(pds_fixture::g_rec.construct.calls, 1);
  EXPECT_TRUE(pds_fixture::g_rec.transforms.empty());
  const auto evt = PayloadAs<nrg::SR15NetPlayerKilledEvent>(OnlySendEvent(pds_fixture::kKilledEvent).payload);
  EXPECT_FLOAT_EQ(evt.killerpos.x, 0.0f);
}

// Guard 8: a handle with no system takes no position, and the call does not dereference it.
TEST(ProcessDamageServerKillerPosition, NullSystemTakesNoPosition) {
  Harness h(DeathScenario());
  pds_fixture::g_constructNullSystem = true;
  h.Hit(pds_fixture::kDamageSmall);
  EXPECT_EQ(pds_fixture::g_rec.construct.calls, 1);
  EXPECT_TRUE(pds_fixture::g_rec.transforms.empty());
  const auto evt = PayloadAs<nrg::SR15NetPlayerKilledEvent>(OnlySendEvent(pds_fixture::kKilledEvent).payload);
  EXPECT_FLOAT_EQ(evt.killerpos.x, 0.0f);
}

// ---- the per-source damage table ------------------------------------------------------------------------------------------

// The search finds an existing key in the middle of a sorted table and adds to that entry only: the other entries keep their values.
TEST(ProcessDamageServerTable, SearchFindsAnExistingKeyInTheMiddle) {
  Scenario s;
  s.owner = kOwnerOther;
  s.entries = {{0x10, 1.0f}, {0x20, 2.0f}, {0x30, 3.0f}, {0x40, 4.0f}, {0x50, 5.0f}};
  Harness h(s);
  h.Hit(7.0f, pds_fixture::kOtherBodyPart, 0x20);
  ASSERT_EQ(h.Row().dmgpertype.count, 5u);
  EXPECT_TRUE(pds_fixture::g_rec.inserts.empty());
  EXPECT_EQ(h.Table()[1].key.value, 0x20);
  EXPECT_EQ(h.Table()[1].value, 2.0f + 7.0f);
  EXPECT_EQ(h.Table()[0].value, 1.0f);
  EXPECT_EQ(h.Table()[2].value, 3.0f);
  EXPECT_EQ(h.Table()[3].value, 4.0f);
  EXPECT_EQ(h.Table()[4].value, 5.0f);
}

// A key between two existing keys is inserted at the sorted position and the entries above it move up by one.
TEST(ProcessDamageServerTable, InsertGoesToTheSortedPositionAndShiftsTheRest) {
  Scenario s;
  s.owner = kOwnerOther;
  s.entries = {{0x10, 1.0f}, {0x20, 2.0f}, {0x40, 4.0f}, {0x50, 5.0f}, {0x60, 6.0f}};
  Harness h(s);
  h.Hit(7.0f, pds_fixture::kOtherBodyPart, 0x30);
  ASSERT_EQ(pds_fixture::g_rec.inserts.size(), 1u);
  EXPECT_EQ(pds_fixture::g_rec.inserts[0].index, 2u);
  EXPECT_EQ(pds_fixture::g_rec.inserts[0].n, 1u);
  EXPECT_EQ(pds_fixture::g_rec.inserts[0].key, 0x30);
  ASSERT_EQ(h.Row().dmgpertype.count, 6u);
  EXPECT_EQ(h.Table()[0].key.value, 0x10);
  EXPECT_EQ(h.Table()[1].key.value, 0x20);
  EXPECT_EQ(h.Table()[2].key.value, 0x30);
  EXPECT_EQ(h.Table()[3].key.value, 0x40);
  EXPECT_EQ(h.Table()[4].key.value, 0x50);
  EXPECT_EQ(h.Table()[5].key.value, 0x60);
  EXPECT_EQ(h.Table()[0].value, 1.0f);
  EXPECT_EQ(h.Table()[1].value, 2.0f);
  EXPECT_EQ(h.Table()[3].value, 4.0f);
  EXPECT_EQ(h.Table()[4].value, 5.0f);
  EXPECT_EQ(h.Table()[5].value, 6.0f);
  EXPECT_EQ(h.Table()[2].value, pds_fixture::g_rec.inserts[0].valueAtInsert + 7.0f);
}

// A key below every existing key is inserted at index 0 and the entry stored is that key (the insert index is the search result).
TEST(ProcessDamageServerTable, InsertBelowEveryKeyGoesToIndexZero) {
  Scenario s;
  s.owner = kOwnerOther;
  s.entries = {{0x20, 2.0f}, {0x40, 4.0f}};
  Harness h(s);
  h.Hit(7.0f, pds_fixture::kOtherBodyPart, 0x10);
  ASSERT_EQ(pds_fixture::g_rec.inserts.size(), 1u);
  EXPECT_EQ(pds_fixture::g_rec.inserts[0].index, 0u);
  EXPECT_EQ(h.Table()[0].key.value, 0x10);
  EXPECT_EQ(h.Table()[1].key.value, 0x20);
  EXPECT_EQ(h.Table()[2].key.value, 0x40);
  EXPECT_EQ(h.Table()[1].value, 2.0f);
  EXPECT_EQ(h.Table()[2].value, 4.0f);
}

// A second hit of the same damage type adds to the one entry: the table holds one key and the two amounts.
TEST(ProcessDamageServerTable, RepeatDamageTypeAccumulatesInOneEntry) {
  Scenario s;
  s.owner = kOwnerOther;
  Harness h(s);
  h.Hit(pds_fixture::kDamageSmall);
  h.Hit(pds_fixture::kDamageSmall);
  ASSERT_EQ(h.Row().dmgpertype.count, 1u);
  ASSERT_EQ(pds_fixture::g_rec.inserts.size(), 1u);
  const float afterFirst = pds_fixture::g_rec.inserts[0].valueAtInsert + pds_fixture::kDamageSmall;
  EXPECT_EQ(h.Table()[0].value, afterFirst + pds_fixture::kDamageSmall);
  EXPECT_FLOAT_EQ(h.Row().currenthealth, pds_fixture::kMaxHealth - 2.0f * pds_fixture::kDamageSmall);
}

// The table takes its sixteenth distinct key (the body's cap is 16 entries) and refuses the seventeenth, which is logged at error.
TEST(ProcessDamageServerTable, SixteenthEntryIsAcceptedAndTheSeventeenthRefused) {
  Scenario s;
  s.owner = kOwnerOther;
  for (int i = 0; i < 15; ++i) s.entries.emplace_back(0x20 * (i + 1), static_cast<float>(i + 1));
  Harness h(s);
  h.Hit(7.0f, pds_fixture::kOtherBodyPart, 0x10);
  EXPECT_EQ(h.Row().dmgpertype.count, 16u);
  EXPECT_TRUE(pds_fixture::g_rec.logs.empty());
  ASSERT_EQ(pds_fixture::g_rec.inserts.size(), 1u);
  EXPECT_EQ(pds_fixture::g_rec.inserts[0].index, 0u);
  h.Hit(7.0f, pds_fixture::kOtherBodyPart, 0x30);
  EXPECT_EQ(h.Row().dmgpertype.count, 16u);
  ASSERT_EQ(pds_fixture::g_rec.logs.size(), 1u);
  EXPECT_EQ(pds_fixture::g_rec.logs[0].format, DAT_032c99c8);
  EXPECT_EQ(pds_fixture::g_rec.logs[0].level, pds_fixture::kLevelError);
  EXPECT_EQ(pds_fixture::g_rec.logs[0].channel, pds_fixture::kLogChannel);
  EXPECT_EQ(pds_fixture::g_rec.inserts.size(), 1u);
}

// A new entry's reserved word is zeroed through CMemory::Fill on the entry the body inserts (the fake records the destination).
TEST(ProcessDamageServerTable, InsertedEntryIsZeroReservedThroughFill) {
  Scenario s;
  s.owner = kOwnerOther;
  Harness h(s);
  h.Hit(pds_fixture::kDamageSmall);
  ASSERT_EQ(pds_fixture::g_rec.inserts.size(), 1u);
  ASSERT_EQ(pds_fixture::g_rec.fills.size(), 1u);
  using Entry = ne::CSimpleKey<float, ne::CSymbol64>;
  const auto* entryReserved = static_cast<const char*>(pds_fixture::g_rec.inserts[0].items) + offsetof(Entry, reserved);
  EXPECT_EQ(pds_fixture::g_rec.fills[0].dst, static_cast<const void*>(entryReserved));
  EXPECT_EQ(pds_fixture::g_rec.fills[0].value, 0);
  EXPECT_EQ(pds_fixture::g_rec.fills[0].size, sizeof(std::uint32_t));
  EXPECT_EQ(pds_fixture::g_rec.inserts[0].reservedAtInsert, 0u);
}

// A table marked dirty is sorted once, and the mark is cleared.
TEST(ProcessDamageServerTable, DirtyTableIsSortedOnceAndTheMarkIsCleared) {
  Scenario s;
  s.owner = kOwnerOther;
  s.tableCount = 1;
  s.tableDirty = true;
  Harness h(s);
  h.Hit(pds_fixture::kDamageSmall);
  EXPECT_EQ(pds_fixture::g_rec.sortCalls, 1);
  EXPECT_EQ(h.Row().dmgpertype.flags, 0u);
}

// ---- the caps and the stats record -----------------------------------------------------------------------------------------

// Health above its own maximum is brought back to the maximum on the health-only path.
TEST(ProcessDamageServerCaps, HealthAboveItsMaximumIsCappedOnTheHealthOnlyPath) {
  Scenario s;
  s.owner = kOwnerOther;
  s.health = pds_fixture::kHealthOverfull;
  Harness h(s);
  h.Hit(pds_fixture::kDamageTiny);
  EXPECT_FLOAT_EQ(h.Row().currenthealth, pds_fixture::kMaxHealth);
}

// Health above its own maximum is brought back to the maximum on the player path (a broken shield, so the hit reaches health).
TEST(ProcessDamageServerCaps, HealthAboveItsMaximumIsCappedOnThePlayerPath) {
  Scenario s;
  s.flags = oc::kFlagFirstPoolSpent;
  s.shield = 0.0f;
  s.health = pds_fixture::kHealthOverfull;
  Harness h(s);
  h.Hit(pds_fixture::kDamageTiny);
  EXPECT_FLOAT_EQ(h.Row().currenthealth, pds_fixture::kMaxHealth);
  EXPECT_TRUE(ComponentEventsWith(pds_fixture::kDeathEvent).empty());
}

// The row's stats record is the one its dataidx names: record 1 caps the shield at its own maximum (40), not record 0's (50).
TEST(ProcessDamageServerCaps, StatsRecordIsTheOneTheRowNames_Shield) {
  Scenario s;
  s.dataidx = 1;
  s.shield = 60.0f;
  Harness h(s);
  h.Hit(pds_fixture::kDamageTiny);
  EXPECT_FLOAT_EQ(h.Row().currentshield, pds_fixture::kStatsSecondMaxShield);
  EXPECT_FLOAT_EQ(h.Row().currenthealth, pds_fixture::kMaxHealth);
}

// The same record on the health-only path: 110 after the hit, capped at record 1's 80 (record 0's 100 would leave 100).
TEST(ProcessDamageServerCaps, StatsRecordIsTheOneTheRowNames_Health) {
  Scenario s;
  s.dataidx = 1;
  s.owner = kOwnerOther;
  s.health = 120.0f;
  Harness h(s);
  h.Hit(pds_fixture::kDamageTiny);
  EXPECT_FLOAT_EQ(h.Row().currenthealth, pds_fixture::kStatsSecondMaxHealth);
}

// ---- the owner and victim lookups that the kill and the log read ------------------------------------------------------------

// The victim's id is the damaged user's; the kill payload names it, and the broadcast names it too.
TEST(ProcessDamageServerLookups, KilledIdIsTheDamagedUser) {
  Harness h(DeathScenario());
  h.Hit(pds_fixture::kDamageSmall);
  const auto evt = PayloadAs<nrg::SR15NetPlayerKilledEvent>(OnlySendEvent(pds_fixture::kKilledEvent).payload);
  EXPECT_EQ(evt.killedid.value, pds_fixture::kVictimUser);
  ASSERT_EQ(pds_fixture::g_rec.userIds.size(), 2u);
  EXPECT_TRUE(SameGuid(pds_fixture::g_rec.userIds[1].guid,
                       ne::SActorGUID{pds_fixture::kGameSpaceId,
                                      ne::SActor{pds_fixture::kComponentIndex, pds_fixture::kComponentGeneration,
                                                 pds_fixture::kComponentUid}}));
}
