// test_load_and_apply_item: the proven body of CR15NetCustomizationCS::LoadAndApplyItem
// (src/combat/item_use/cr15_net_customization_cs_load_and_apply_item.cpp), run on fake objects laid out at the offsets the
// body reads. The body is included, not linked, so its inline and template code is instantiated in this translation unit.
// Every game function the body calls is defined below and records its call in g_events, in order, with its arguments and the
// object it was made on. The cases assert that order and those arguments.
//
// Not exercised: the context-null branch (`CMemoryContext::context == nullptr`): it writes a log line and executes
// __builtin_debugtrap(), which ends the process, so a case for it would test the trap, not the body. The cases below restore
// the memory context on every other exit; the fixture asserts it. Three null-pointer checks (the reward system, bracer A and
// bracer B) and the body component's null check have no case that a mutant removing them can fail by name: the check's
// absence dereferences null, which ends the process. Each has a case that drives the null, so the binary reports it as a crash.
#include <gtest/gtest.h>

#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <deque>
#include <string>
#include <utility>
#include <vector>

// The compile definition __builtin_debugtrap=__builtin_trap comes from the fragment (cr15_..._test.cmake), as it does for the
// test translation unit, which is the only one that compiles the body (no library object).
#include "combat/item_use/cr15_net_customization_cs_load_and_apply_item.cpp"

using namespace NRadEngine;
using namespace NRadEngine::NRadGame;

namespace {

// ---- Values the fakes use. The symbols are arbitrary distinct values; the tagged literals below hold values under 128,
// one byte each, because the body reads the literal's eight bytes as a little-endian symbol.
constexpr std::int64_t kNone = -1;  // the body's "no archive / no resource" value
constexpr std::uint32_t kCustomHandle = 3;  // the customization component's pool handle
constexpr std::uint16_t kCustomSlot = 1;    // its record in the pool
constexpr std::uint32_t kBodyHandle = 4;    // the body component's pool handle
constexpr std::uint16_t kBodySlot = 0;      // its record in its pool
constexpr std::uint32_t kBracerAHandle = 5;
constexpr std::uint32_t kBracerBHandle = 6;
constexpr std::size_t kHandleCount = 8;
constexpr std::size_t kRecordCount = 2;
constexpr std::size_t kBodySlots = 2;
constexpr std::size_t kBodyStride = 12;        // the body reads its flags at slot * 0xc + 4
constexpr std::size_t kBodyFlagsOffset = 4;
constexpr std::size_t kSlotRows = 4;
constexpr std::size_t kRewardRows = 8;
constexpr std::size_t kDataRows = 3;
constexpr std::size_t kTextureCount = 2;
constexpr std::size_t kAlternateArchiveOffset = 0x7ad8;  // the body reads the int32 flag at DAT_0386ce18 + this
constexpr std::size_t kSettingsBytes = kAlternateArchiveOffset + sizeof(std::int32_t);
constexpr std::int32_t kAlternateOn = -1;      // a negative int32 turns the alternate archives on
constexpr std::int32_t kAlternateOff = 0;
constexpr std::int32_t kAlternatePositive = 1;  // positive is not "on": the body tests for negative only
constexpr std::uint32_t kInstantOn = 1;
constexpr std::uint32_t kInstantOff = 0;
constexpr std::uint32_t kInstantTwo = 2;
constexpr std::uint32_t kInstantHigh = 0x80000000u;
constexpr std::int64_t kInfoLevel = 2;
constexpr std::int64_t kErrorLevel = 8;
constexpr int kTextureError = 0x77;            // what AddTexture returns for the texture the case names
constexpr std::uint16_t kAnyBodyType = 0xffff;
constexpr std::uint16_t kBodyTypeZero = 0;
constexpr std::uint16_t kBodyTypeOne = 1;
constexpr std::uint16_t kBodyTypeTwo = 2;
constexpr std::uint16_t kMaxGeneration = 0xffff;
constexpr std::uint16_t kNoPeer = 0xffff;
constexpr std::uint32_t kFlagsAllOnes = 0xffffffffu;
constexpr std::uint16_t kDisableCategory = 0x80;
constexpr std::uint32_t kFlagLoading = 1;
constexpr std::uint32_t kFlagWaiting = 2;
constexpr std::uint32_t kFlagInstant = 8;
constexpr std::uint32_t kFlagLoadingAndWaiting = kFlagLoading | kFlagWaiting;
constexpr std::uint32_t kBodyFlagsType0 = 1;
constexpr std::uint32_t kBodyFlagsType1 = 2;
constexpr std::uint16_t kNoFadeBit = 1;
constexpr std::uint32_t kLocalUserIndex = 2;
constexpr std::uint32_t kLocalGeneration = 5;
constexpr std::uint32_t kLocalPeer = 0;
constexpr std::uint16_t kRemoteUserIndex = 3;
constexpr std::uint16_t kRemoteGeneration = 6;
constexpr std::uint16_t kRemotePeer = 1;
constexpr std::uint16_t kLocalPeers = 1;
constexpr std::uint16_t kHighBitUserIndex = 8;      // bit 3 set: the mask 0xfff0 must still accept it
constexpr std::uint16_t kHighBitGeneration = 7;
constexpr std::uint32_t kSlotTableEntries = 16;       // the body's m_userSlots[16] (the mask 0xfff0 admits indexes 0..15)
constexpr std::uint16_t kOneUserIndex = 1;            // IsLocalUser's mask 0xfff0 must admit bit 0
constexpr std::uint16_t kFourUserIndex = 4;           // ... and bit 2
constexpr std::uint16_t kOverflowUserIndex = kSlotTableEntries;      // bit 4: the first index past the 16 slots
constexpr std::uint16_t kTopBitUserIndex = 0x8000;    // bit 15: the mask 0x7ff0 must refuse it too
constexpr std::uint16_t kOneGeneration = 9;
constexpr std::uint16_t kFourGeneration = 10;
constexpr std::uint16_t kOverflowGeneration = 11;
constexpr std::uint16_t kTopBitGeneration = 12;
// The fixture's user table past game_: index 0x8000's slot is at game_ + 0x138 + 4 * 0x8000, which is 0x1FFC0 bytes past
// game_'s end (0x178), and its 4 bytes end below this size. SetUp asserts that the tail starts exactly at game_'s end.
constexpr std::size_t kUserTailBytes = std::size_t{0x20000};
constexpr std::uint64_t kClockMicros = 4000000;
constexpr float kSecondsPerMicro = 1e-06f;   // the body's own conversion
constexpr float kDelay = 2.5f;               // the data row's delay, in seconds
constexpr float kOtherDelay = 9.0f;          // another data row's delay: a case that reads the wrong row sees it
constexpr float kNegativeDelay = -2.5f;
constexpr std::uint64_t kOwnerActorValue = 0x6004;
constexpr std::uint64_t kOwnerGuidId = 0x6001;
constexpr std::uint64_t kOwnerGuidGen = 0x6002;
constexpr std::int64_t kComponentNameSym = 0x6003;
constexpr std::int64_t kAppendOffset = 0x10;  // the value CSymbol64::Append returns, added to its base
constexpr std::uint64_t kDisableLo = 0x1122334455667788;  // the 16-byte constant the body copies into a disable functor
constexpr std::uint64_t kDisableHi = 0x99aabbccddeeff00;
constexpr std::uint32_t kIndexBits = 16;  // SCompactPoolHandle::Index keeps bits 0 to 15
constexpr std::size_t kHandleIndexCount = std::size_t{1} << kIndexBits;
constexpr std::uint32_t kHighHandleBit = std::uint32_t{1} << kIndexBits;
constexpr std::size_t kOddOffsets[] = {1, 3, 5, 7};  // the literal offsets a tagged symbol is read at

// Slot symbols (the body's DAT_038af8e8[0], [1], [2], [12]) and the standard items ([13], [14], [15]).
constexpr std::int64_t kChassisSlotSym = 0x1001;
constexpr std::int64_t kBracerSlotSym = 0x1002;
constexpr std::int64_t kBoosterSlotSym = 0x1003;
constexpr std::int64_t kGoalFxSlotSym = 0x100c;
constexpr std::int64_t kStdChassisSym = 0x100d;
constexpr std::int64_t kStdBoosterSym = 0x100e;
constexpr std::int64_t kStdBracerSym = 0x100f;
constexpr std::int64_t kUnknownSlotSym = 0x1fff;
// Items, archives, textures.
constexpr std::int64_t kChassisItemSym = 0x2001;
constexpr std::int64_t kBracerItemSym = 0x2002;
constexpr std::int64_t kBoosterItemSym = 0x2003;
constexpr std::int64_t kTrinketItemSym = 0x2004;
constexpr std::int64_t kGoalItemSym = 0x2005;
constexpr std::int64_t kTrinketTypeSym = 0x3001;
constexpr std::int64_t kOldItemSym = 0x3002;
constexpr std::int64_t kStaleSym = 0x3003;     // a pending item left over from an earlier request
constexpr std::int64_t kBaseMatSym = 0x4001;
constexpr std::int64_t kTexSymA = 0x4101;
constexpr std::int64_t kTexSymB = 0x4102;
constexpr std::int64_t kTexSymC = 0x4103;
constexpr std::size_t kWideTextureCount = 3;   // a stride case: three 8-byte symbols
constexpr std::uint32_t kFlagValueCount = 16;  // the flag byte's bits 0 to 3 take every value below 16
constexpr std::uint32_t kLoadPathClearMask = 0xc;  // line 576: flags &= ~0xc on the load path
constexpr std::int64_t kArchiveSym = 0x5001;
constexpr std::int64_t kSecondarySym = 0x5002;
constexpr std::int64_t kFpArchiveSym = 0x5003;
constexpr std::int64_t kFpSecondarySym = 0x5004;
constexpr std::int64_t kAltArchiveSym = 0x5005;
constexpr std::int64_t kAltSecondarySym = 0x5006;
constexpr std::int64_t kDefaultArchiveSym = 0x5007;  // archive[0], the default the override falls back to
constexpr std::int64_t kAltFpArchiveSym = 0x5008;
constexpr std::int64_t kAltFpSecondarySym = 0x5009;
// Tagged literals: one byte each, under 128 (see the note above).
constexpr std::int64_t kFlagTagSym = 0x21;      // "net_standard_chassis"
constexpr std::int64_t kTexCategorySym = 0x22;  // "CGTextureResource"
constexpr std::int64_t kEvChassis = 0x23;       // "delegate_OnChassisLoadBegin"
constexpr std::int64_t kEvBracer = 0x24;        // "delegate_OnBracerLoadBegin"
constexpr std::int64_t kEvBooster = 0x25;       // "delegate_OnBoosterLoadBegin"
constexpr std::int64_t kEvGoalFx = 0x26;        // "delegate_OnGoalFXLoadBegin"

// Reward rows: the row a FindItem call returns is the reward entry the case means.
constexpr std::size_t kRowChassis = 0;
constexpr std::size_t kRowBracer = 1;
constexpr std::size_t kRowBooster = 2;
constexpr std::size_t kRowTrinket = 3;
constexpr std::size_t kRowStdChassis = 4;
constexpr std::size_t kRowStdBooster = 5;
constexpr std::size_t kRowStdBracer = 6;
constexpr std::size_t kRowGoalFx = 7;
// Table rows, in key order.
constexpr std::size_t kChassisRow = 0;
constexpr std::size_t kBracerRow = 1;
constexpr std::size_t kBoosterRow = 2;
constexpr std::size_t kGoalRow = 3;

constexpr char kSymbolText[] = "symbol";
constexpr char kUserName[] = "player";
constexpr char kUnknownItemText[] = "[NETGAME] Unknown item %s is being applied";
constexpr char kUnknownSlotText[] = "[NETGAME] Unknown item slot %s";
constexpr char kLoadAndApplyText[] = "[NETGAME] Load and apply %s for user %s";

using Names = std::vector<std::string>;

// One recorded call of a fake: what it was, its arguments, the object it was made on, and any text. `args` holds the
// arguments a fake records as text: the resource flags of a load, the string arguments of a log line, joined by '|'.
struct Event {
  std::string what;
  std::int64_t a = 0;
  std::int64_t b = 0;
  std::int64_t c = 0;
  std::int64_t d = 0;
  const void* p = nullptr;
  std::string text;
  std::string args;
};

Event Ev(std::string what, std::int64_t a = 0, std::int64_t b = 0, std::int64_t c = 0, std::int64_t d = 0,
         const void* p = nullptr, std::string text = "") {
  return Event{std::move(what), a, b, c, d, p, std::move(text), std::string()};
}

std::vector<Event> g_events;
NRadEngine::CAllocator* g_currentAllocator = nullptr;
NRadEngine::CAllocator* g_allocatorSlot = nullptr;
char g_allocatorMarker = 0;
char g_previousMarker = 0;
NRadEngine::SClock g_globalClock{};
NRadGame::SRewardItemRef g_findResult{};
std::uint32_t g_flagResult = 0;
std::uint32_t g_itemLoaded = 0;
std::uint32_t g_loadResult = 1;
std::int64_t g_failTexture = kNone;
NRadGame::SR15NetUserId g_userId{};
std::uint64_t g_ownerGuid = kOwnerGuidId;
// Per-call load results: a load takes the next value here, or g_loadResult when the queue is empty.
std::deque<std::uint32_t> g_loadQueue;
// The model whose Visible() answers 0; every other model is visible. Each query is recorded by object.
const void* g_hiddenModel = nullptr;
std::vector<const void*> g_visibleQueries;
// The state whose flags a fake ApplyItem records when it runs (the immediate path calls it inside the body).
NRadGame::SR15NetCustomizationSlot* g_probe = nullptr;
// The handle table a case that drives every index bit uses; index 0 stays at the empty record.
NRadEngine::SHandleSlot g_handleTable[kHandleIndexCount];

std::uint32_t NextLoad() {
  if (g_loadQueue.empty()) {
    return g_loadResult;
  }
  const std::uint32_t next = g_loadQueue.front();
  g_loadQueue.pop_front();
  return next;
}

// The functors a case queues, one deque per functor type: a queued functor is written after QueueFunctor returns, so each
// one needs its own object, and the pointer must stay valid for the case.
// The body stores its 16-byte constant at functor + 8 with an aligned SSE store, so that address must be 16-byte aligned:
// each queued functor sits at 8 mod 16 inside a 16-aligned slot. (The game's queue has to meet the same rule.)
template <typename F>
struct alignas(16) Slot {
  std::uint8_t pad[8];
  F value;
};

template <typename F>
std::deque<Slot<F>>& Pool() {
  static std::deque<Slot<F>> pool;
  return pool;
}

using TApplyF = CDeferredMethodQueue::SFunctor4<void, CR15NetCustomizationCS, SCompactPoolHandle, CSymbol64, CSymbol64,
                                                unsigned int>;
using TDisableF = TDisableFunctor;

// The fakes. Each overrides only the virtuals the body calls on it; the base's are defined below.
class FakeCustomization : public CR15NetCustomizationCS {
 public:
  SComponentID ComponentID(SCompactPoolHandle) const override {
    return SComponentID{SActor{kOwnerActorValue}, CSymbol64{kComponentNameSym}};
  }
  SActorGUID ComponentOwnerGUID(SCompactPoolHandle) const override { return SActorGUID{g_ownerGuid, kOwnerGuidGen}; }
};

class FakeBody : public CComponentSystem {
 public:
  std::uint32_t IsComponentValid(SCompactPoolHandle) const override { return valid; }
  std::uint32_t valid = 1;
};

class FakeRewardItem : public CR15NetRewardItemCS {
 public:
  std::uint32_t IsComponentValid(SCompactPoolHandle) const override { return valid; }
  std::uint32_t valid = 1;
};

class FakeModel : public CModelCS {
 public:
  std::uint32_t IsComponentValid(SCompactPoolHandle) const override { return valid; }
  void DisableComponent(SCompactPoolHandle handle, EComponentEnableCategory category) override {
    g_events.push_back(Ev("disable", handle.value, static_cast<std::int64_t>(category), 0, 0, this));
  }
  std::uint32_t valid = 1;
};

}  // namespace

namespace NRadEngine {

const char* CSymbol64::String() const { return kSymbolText; }

CSymbol64 CSymbol64::Append(CSymbol64 base, const char* suffix, unsigned int separator, unsigned int lower) {
  g_events.push_back(Ev("append", base.value, separator, lower, 0, nullptr, suffix));
  return CSymbol64{base.value + kAppendOffset};
}

CAllocator** CMemoryContext::context = nullptr;

CAllocator* CMemoryContext::CurrentPtr() { return g_currentAllocator; }

void CMemoryContext::SetCurrent(CAllocator* allocator) {
  g_currentAllocator = allocator;
  g_events.push_back(Ev("setCurrent", 0, 0, 0, 0, allocator));
}

namespace NWriteLog {
// The string arguments the format asks for (one per "%s") are recorded in order, so a case can tell which is which.
void WriteLog(ELogLevel level, unsigned long long channel, const char* format, ...) {
  Event e = Ev("log", static_cast<std::int64_t>(level), static_cast<std::int64_t>(channel), 0, 0, nullptr, format);
  std::va_list args;
  va_start(args, format);
  std::string joined;
  for (const char* at = std::strstr(format, "%s"); at != nullptr; at = std::strstr(at + 2, "%s")) {
    if (!joined.empty()) {
      joined += "|";
    }
    joined += va_arg(args, const char*);
  }
  va_end(args);
  e.args = joined;
  g_events.push_back(e);
}
}  // namespace NWriteLog

int OutputError(int error, NWriteLog::ELogLevel level) {
  g_events.push_back(Ev("outErr", error, static_cast<std::int64_t>(level)));
  return error;
}

template <typename F>
F* CDeferredMethodQueue::QueueFunctor(void (*)(CDeferredMethodQueue&, char*)) {
  std::deque<Slot<F>>& pool = Pool<F>();
  pool.emplace_back();
  g_events.push_back(Ev("queue"));
  return &pool.back().value;
}

template <typename R, typename C, typename A1, typename A2>
void CDeferredMethodQueue::SFunctor2<R, C, A1, A2>::InvokeMethod(CDeferredMethodQueue&, char*) {}

template <typename R, typename C, typename A1, typename A2, typename A3, typename A4>
void CDeferredMethodQueue::SFunctor4<R, C, A1, A2, A3, A4>::InvokeMethod(CDeferredMethodQueue&, char*) {}

const SClock* CncaGameSpace::GlobalClock() const { return &g_globalClock; }

void CncaGameSpace::SendComponentEventGlobal(CSymbol64 event, SActor actor, CSymbol64 component, unsigned int global) {
  g_events.push_back(Ev("sendEvent", event.value, static_cast<std::int64_t>(actor.value), component.value, global));
}

CComponentSystem::~CComponentSystem() {}
void CComponentSystem::V02() {} void CComponentSystem::V03() {} void CComponentSystem::V04() {}
void CComponentSystem::V05() {} void CComponentSystem::V06() {} void CComponentSystem::V07() {}
void CComponentSystem::V08() {} void CComponentSystem::V09() {} void CComponentSystem::V10() {}
void CComponentSystem::V11() {} void CComponentSystem::V12() {} void CComponentSystem::V13() {}
void CComponentSystem::V14() {} void CComponentSystem::V15() {} void CComponentSystem::V16() {}
void CComponentSystem::V17() {} void CComponentSystem::V18() {} void CComponentSystem::V19() {}
void CComponentSystem::V20() {} void CComponentSystem::V21() {} void CComponentSystem::V22() {}
void CComponentSystem::V23() {} void CComponentSystem::V24() {} void CComponentSystem::V25() {}
void CComponentSystem::V26() {} void CComponentSystem::V27() {} void CComponentSystem::V28() {}
void CComponentSystem::V29() {} void CComponentSystem::V30() {} void CComponentSystem::V31() {}
void CComponentSystem::V32() {} void CComponentSystem::V33() {} void CComponentSystem::V34() {}
void CComponentSystem::V35() {} void CComponentSystem::V36() {} void CComponentSystem::V37() {}
void CComponentSystem::V38() {} void CComponentSystem::V39() {} void CComponentSystem::V40() {}
void CComponentSystem::V41() {} void CComponentSystem::V42() {} void CComponentSystem::V43() {}
void CComponentSystem::V44() {} void CComponentSystem::V45() {} void CComponentSystem::V46() {}
void CComponentSystem::V47() {} void CComponentSystem::V48() {} void CComponentSystem::V49() {}
void CComponentSystem::V50() {} void CComponentSystem::V51() {} void CComponentSystem::V52() {}
void CComponentSystem::V53() {} void CComponentSystem::V54() {} void CComponentSystem::V55() {}
void CComponentSystem::V56() {} void CComponentSystem::V57() {}
std::uint32_t CComponentSystem::IsComponentValid(SCompactPoolHandle) const { return 0; }
void CComponentSystem::V59() {}
SComponentID CComponentSystem::ComponentID(SCompactPoolHandle) const { return SComponentID{}; }
void CComponentSystem::V61() {}
SActorGUID CComponentSystem::ComponentOwnerGUID(SCompactPoolHandle) const { return SActorGUID{}; }
void CComponentSystem::V63() {} void CComponentSystem::V64() {} void CComponentSystem::V65() {}
void CComponentSystem::DisableComponent(SCompactPoolHandle, EComponentEnableCategory) {}

std::uint32_t CModelCS::Visible(SCompactPoolHandle) const {
  g_visibleQueries.push_back(this);
  return this == g_hiddenModel ? 0u : 1u;
}

void CResourceLoaderCS::LoadArchive(CSymbol64 archive, CSymbol64 type, unsigned int& loaded, unsigned int flags) {
  loaded = NextLoad();
  Event e = Ev("loadArchive", archive.value, type.value, flags, 0, this);
  e.args = std::to_string(flags);
  g_events.push_back(e);
}

void CResourceLoaderCS::LoadResource(const CPair<CSymbol64, CSymbol64>& resource, CSymbol64 type, unsigned int& loaded,
                                     void* user, unsigned int flags) {
  loaded = NextLoad();
  Event e = Ev("loadResource", resource.first.value, resource.second.value, type.value,
               static_cast<std::int64_t>(reinterpret_cast<std::uintptr_t>(user)), this);
  e.args = std::to_string(flags);
  g_events.push_back(e);
}

template <unsigned long long N, typename It, typename Cmp, typename Swap>
void Sort(It data, unsigned long long count, const Cmp& compare, const Swap& swap) {
  for (unsigned long long i = 1; i < count; ++i) {
    for (unsigned long long j = i; j > 0 && compare(data[j], data[j - 1]); --j) {
      swap(data, j, j - 1);
    }
  }
}

namespace NRadGame {

SR15NetUserId CR15NetGame::UserId(SActorGUID actor) const {
  g_events.push_back(Ev("userId", static_cast<std::int64_t>(actor.id)));
  return g_userId;
}

const char* CR15NetGame::UserName(SR15NetUserId user) const {
  g_events.push_back(Ev("userName", user.index));
  return kUserName;
}

std::uint32_t CR15NetVarCS::Flag(const CR15NetGameMT&, CSymbol64 name) {
  g_events.push_back(Ev("flag", name.value));
  return g_flagResult;
}

NRadGame::SRewardItemRef CR15NetRewardItemCS::FindItem(CSymbol64 item) {
  g_events.push_back(Ev("findItem", item.value));
  return g_findResult;
}

void CR15NetCustomizationCS::ApplyItem(SCompactPoolHandle handle, CSymbol64 item, CSymbol64 slot, unsigned int instant) {
  g_events.push_back(Ev("apply", handle.value, item.value, slot.value, instant, this));
  if (g_probe != nullptr) {
    g_events.push_back(Ev("applyFlags", g_probe->flags));
  }
}

std::uint32_t CR15NetCustomizationCS::ItemLoaded(SCompactPoolHandle, CSymbol64 item) const {
  g_events.push_back(Ev("itemLoaded", item.value));
  return g_itemLoaded;
}

int CR15NetCustomizationCS::AddTexture(CSymbol64 texture) {
  g_events.push_back(Ev("addTexture", texture.value));
  return texture.value == g_failTexture ? kTextureError : 0;
}

}  // namespace NRadGame
}  // namespace NRadEngine

// The game's data, defined here with the values the cases use. The tagged literals are eight bytes each, aligned as the body
// reads them.
#pragma GCC visibility push(hidden)
const NRadEngine::CSymbol64 DAT_038af8e8[16] = {
    {kChassisSlotSym}, {kBracerSlotSym}, {kBoosterSlotSym}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {kGoalFxSlotSym},
    {kStdChassisSym}, {kStdBoosterSym}, {kStdBracerSym}};
NRadEngine::CSymbol64 const* const unused_placeholder_for_shape_check = DAT_038af8e8;
std::uint8_t* DAT_0386ce18 = nullptr;
alignas(8) const char DAT_032c8ed3[8] = {static_cast<char>(kFlagTagSym), 0, 0, 0, 0, 0, 0, 0};
alignas(8) const char DAT_02d4a15b[8] = {static_cast<char>(kTexCategorySym), 0, 0, 0, 0, 0, 0, 0};
alignas(8) const char DAT_032cf44d[8] = {static_cast<char>(kEvChassis), 0, 0, 0, 0, 0, 0, 0};
alignas(8) const char DAT_032cf479[8] = {static_cast<char>(kEvBracer), 0, 0, 0, 0, 0, 0, 0};
alignas(8) const char DAT_032cf4a4[8] = {static_cast<char>(kEvBooster), 0, 0, 0, 0, 0, 0, 0};
alignas(8) const char DAT_032cf4d0[8] = {static_cast<char>(kEvGoalFx), 0, 0, 0, 0, 0, 0, 0};
const SPackedPair DAT_02d376c0 = {kDisableLo, kDisableHi};
#pragma GCC visibility pop

namespace {

// The body calls OutputError after every AddTexture; a success (0) has no effect, so the sequence leaves it out. The error
// cases read the nonzero OutputError from Named("outErr") and assert it.
Names Sequence() {
  Names names;
  for (const Event& e : g_events) {
    if (e.what == "outErr" && e.a == 0) {
      continue;
    }
    names.push_back(e.what);
  }
  return names;
}

std::vector<Event> Named(const std::string& what) {
  std::vector<Event> found;
  for (const Event& e : g_events) {
    if (e.what == what) {
      found.push_back(e);
    }
  }
  return found;
}

// The first or last event of a kind. A missing event is a failure that names it, and yields an empty event: it never
// indexes past the recorded calls, so a broken body reports every failing case instead of ending the process.
Event FirstOf(const std::string& what) {
  const std::vector<Event> found = Named(what);
  if (found.empty()) {
    ADD_FAILURE() << "no \"" << what << "\" event was recorded";
    return Event{};
  }
  return found.front();
}

Event LastOf(const std::string& what) {
  const std::vector<Event> found = Named(what);
  if (found.empty()) {
    ADD_FAILURE() << "no \"" << what << "\" event was recorded";
    return Event{};
  }
  return found.back();
}

Names LogTexts() {
  Names texts;
  for (const Event& e : Named("log")) {
    texts.push_back(e.text);
  }
  return texts;
}

class LoadAndApplyItemTest : public ::testing::Test {
 protected:
  void SetUp() override {
    g_events.clear();
    g_flagResult = 0;
    g_itemLoaded = 0;
    g_loadResult = 1;
    g_loadQueue.clear();
    g_visibleQueries.clear();
    g_hiddenModel = nullptr;
    g_probe = nullptr;
    g_failTexture = kNone;
    g_ownerGuid = kOwnerGuidId;
    g_userId = NRadGame::SR15NetUserId{kRemoteUserIndex, kRemoteGeneration};
    Pool<TApplyF>().clear();
    Pool<TDisableF>().clear();

    g_allocatorSlot = reinterpret_cast<NRadEngine::CAllocator*>(&g_allocatorMarker);
    CMemoryContext::context = &g_allocatorSlot;
    g_currentAllocator = reinterpret_cast<NRadEngine::CAllocator*>(&g_previousMarker);

    // The customization component: its space, its owner, its handles, its record pool and its data rows.
    dataPtr_ = dataRows_;
    self_.m_space = &space_;
    self_.m_ownerB8 = &game_;
    self_.m_resource = &dataPtr_;
    self_.m_handles = handles_;
    self_.m_pool = reinterpret_cast<std::uint8_t*>(records_);
    handles_[kCustomHandle].slot = kCustomSlot;

    space_.m_clock = &clock_;
    space_.m_executeImmediately = 0;
    space_.m_flagsC40 = 0;
    clock_.microseconds = kClockMicros;
    dataRows_[0].delay = kDelay;
    dataRows_[1].delay = kOtherDelay;
    dataRows_[2].delay = kOtherDelay;

    SR15NetCustomizationRecord& rec = records_[kCustomSlot];
    rec.dataRow = 0;
    rec.bodyType = kAnyBodyType;
    rec.loader = &loader_;
    rec.body.system = &body_;
    rec.body.handle = SCompactPoolHandle{kBodyHandle};
    rec.bracerA.system = &bracerA_;
    rec.bracerA.handle = SCompactPoolHandle{kBracerAHandle};
    rec.bracerB.system = &bracerB_;
    rec.bracerB.handle = SCompactPoolHandle{kBracerBHandle};
    rec.slots.m_data = rows_;
    rec.slots.m_count = kSlotRows;
    rec.slots.m_flags = 0;

    body_.m_space = &space_;
    body_.m_handles = handles_;
    body_.m_pool = bodyPool_;
    handles_[kBodyHandle].slot = kBodySlot;
    SetBodyFlags(kBodyFlagsType0);
    bracerA_.m_space = &space_;
    bracerB_.m_space = &space_;

    // The reward components: handle and slot and data row are all the row number.
    reward_.m_space = &space_;
    reward_.m_handles = rewardHandles_;
    reward_.m_pool = reinterpret_cast<std::uint8_t*>(rewardComps_);
    rewardData_ = entries_;
    reward_.m_resource = &rewardData_;
    for (std::size_t row = 0; row < kRewardRows; ++row) {
      rewardHandles_[row].slot = static_cast<std::uint16_t>(row);
      rewardComps_[row].dataRow = static_cast<std::uint16_t>(row);
      entries_[row].textures = textureList_;
    }
    textureList_[0] = CSymbol64{kTexSymA};
    textureList_[1] = CSymbol64{kTexSymB};
    textureList_[2] = CSymbol64{kTexSymC};
    FillRewardRows();
    UseReward(kRowChassis);

    SetRow(kChassisRow, kChassisSlotSym);
    SetRow(kBracerRow, kBracerSlotSym);
    SetRow(kBoosterRow, kBoosterSlotSym);
    SetRow(kGoalRow, kGoalFxSlotSym);

    // The owner: a remote user by default, so the third-person archive is used.
    game_.m_localPeers = kLocalPeers;
    game_.m_userSlots[kLocalUserIndex].peer = kLocalPeer;
    game_.m_userSlots[kLocalUserIndex].generation = kLocalGeneration;
    game_.m_userSlots[kRemoteUserIndex].peer = kRemotePeer;
    game_.m_userSlots[kRemoteUserIndex].generation = kRemoteGeneration;
    game_.m_userSlots[kHighBitUserIndex].peer = kLocalPeer;
    game_.m_userSlots[kHighBitUserIndex].generation = kHighBitGeneration;
    SetUserSlot(kOneUserIndex, kLocalPeer, kOneGeneration);
    SetUserSlot(kFourUserIndex, kLocalPeer, kFourGeneration);
    SetUserSlot(kOverflowUserIndex, kLocalPeer, kOverflowGeneration);
    SetUserSlot(kTopBitUserIndex, kLocalPeer, kTopBitGeneration);
    ASSERT_EQ(reinterpret_cast<const std::uint8_t*>(&game_) + sizeof game_, static_cast<const std::uint8_t*>(userTail_));

    std::memset(settings_, 0, sizeof settings_);
    DAT_0386ce18 = settings_;
  }

  void TearDown() override {
    // Every case leaves the memory context where it found it.
    EXPECT_EQ(g_currentAllocator, reinterpret_cast<NRadEngine::CAllocator*>(&g_previousMarker));
    DAT_0386ce18 = nullptr;
    CMemoryContext::context = nullptr;
  }

  // Runs the body once on the customization component, then checks the memory context was bracketed.
  void Load(std::int64_t item, std::int64_t slot, std::uint32_t instant) {
    g_events.clear();
    self_.LoadAndApplyItem(SCompactPoolHandle{kCustomHandle}, CSymbol64{item}, CSymbol64{slot}, instant);
    const std::vector<Event> sets = Named("setCurrent");
    ASSERT_EQ(sets.size(), 2u);
    EXPECT_EQ(sets.front().p, &g_allocatorMarker);
    EXPECT_EQ(sets.back().p, &g_previousMarker);
  }

  // Puts the chassis slot in the state a load path needs: an old current item, no flags, nothing pending.
  SR15NetCustomizationSlot& ChassisIdle() {
    SR15NetCustomizationSlot& state = State(kChassisSlotSym);
    state.current = CSymbol64{kOldItemSym};
    state.pending = CSymbol64{kNone};
    state.flags = 0;
    return state;
  }

  // The archive the body loads first for a chassis item, when the owner is the given user.
  std::int64_t FirstArchiveFor(SR15NetUserId user) {
    g_userId = user;
    ChassisIdle();
    Load(kChassisItemSym, kChassisSlotSym, kInstantOn);
    return FirstOf("loadArchive").a;
  }

  // Writes one user slot. Indexes past the 16 entries land in userTail_, which SetUp checks follows game_ directly.
  void SetUserSlot(std::uint32_t index, std::uint16_t peer, std::uint16_t generation) {
    auto* slot = &game_.m_userSlots[0] + index;
    slot->peer = peer;
    slot->generation = generation;
  }

  void SetBodyFlags(std::uint32_t flags) {
    *reinterpret_cast<std::uint32_t*>(bodyPool_ + kBodySlot * kBodyStride + kBodyFlagsOffset) = flags;
  }

  void UseReward(std::size_t row, FakeRewardItem* system = nullptr) {
    g_findResult.system = system != nullptr ? system : &reward_;
    g_findResult.handle = SCompactPoolHandle{static_cast<std::uint32_t>(row)};
  }

  void SetRow(std::size_t index, std::int64_t sym) {
    rows_[index].key = CSymbol64{sym};
    rows_[index].value = SR15NetCustomizationSlot{};
    rows_[index].value.bodyType = kAnyBodyType;
    rows_[index].value.current = CSymbol64{kOldItemSym};
    rows_[index].value.pending = CSymbol64{kNone};
  }

  SR15NetCustomizationSlot& State(std::int64_t sym) {
    for (TSlotRow& row : rows_) {
      if (row.key.value == sym) {
        return row.value;
      }
    }
    ADD_FAILURE() << "no slot row for symbol " << sym;
    return rows_[kChassisRow].value;
  }

  SR15NetCustomizationRecord& Rec() { return records_[kCustomSlot]; }

  void FillRewardRows() {
    SetEntry(kRowChassis, kChassisSlotSym, kBaseMatSym, kArchiveSym, kSecondarySym);
    SetEntry(kRowBracer, kBracerSlotSym, kNone, kArchiveSym, kNone);
    SetEntry(kRowBooster, kBoosterSlotSym, kBaseMatSym, kArchiveSym, kSecondarySym);
    SetEntry(kRowTrinket, kTrinketTypeSym, kNone, kArchiveSym, kNone);
    SetEntry(kRowStdChassis, kChassisSlotSym, kNone, kArchiveSym, kNone);
    SetEntry(kRowStdBooster, kBoosterSlotSym, kNone, kArchiveSym, kNone);
    SetEntry(kRowStdBracer, kBracerSlotSym, kNone, kArchiveSym, kNone);
    SetEntry(kRowGoalFx, kGoalFxSlotSym, kNone, kArchiveSym, kNone);
  }

  void SetEntry(std::size_t row, std::int64_t type, std::int64_t base, std::int64_t archive, std::int64_t secondary) {
    NRadGame::SR15NetRewardItemEntry& e = entries_[row];
    e.type = CSymbol64{type};
    e.baseMaterial = CSymbol64{base};
    e.textureCount = 0;
    e.archive[0] = kNone;
    e.archive[1] = kNone;
    e.archive[2] = archive;
    e.secondary[0] = kNone;
    e.secondary[1] = secondary;
    e.fpArchive[0] = kNone;
    e.fpArchive[1] = kNone;
    e.fpArchive[2] = kFpArchiveSym;
    e.fpSecondary[0] = kNone;
    e.fpSecondary[1] = kFpSecondarySym;
  }

  // The slot's state is what the body leaves behind; these check the parts of it a case names.
  void ExpectSlotUnchanged(std::int64_t sym, const SR15NetCustomizationSlot& before) {
    const SR15NetCustomizationSlot& now = State(sym);
    EXPECT_EQ(now.flags, before.flags);
    EXPECT_EQ(now.current.value, before.current.value);
    EXPECT_EQ(now.previous.value, before.previous.value);
    EXPECT_EQ(now.pending.value, before.pending.value);
  }

  NRadGame::CR15NetCustomizationCS* Self() { return &self_; }

  FakeCustomization self_{};
  NRadEngine::CncaGameSpace space_{};
  NRadEngine::SClock clock_{};
  NRadGame::CR15NetGame game_{};
  std::uint8_t userTail_[kUserTailBytes] = {};  // holds the user slots at indexes past 15 (SetUserSlot)
  NRadEngine::CResourceLoaderCS loader_{};
  FakeBody body_{};
  FakeModel bracerA_{};
  FakeModel bracerB_{};
  FakeRewardItem reward_{};
  NRadEngine::SHandleSlot handles_[kHandleCount]{};
  NRadEngine::SHandleSlot rewardHandles_[kRewardRows]{};
  NRadGame::SR15NetCustomizationRecord records_[kRecordCount]{};
  NRadGame::SR15NetRewardItemComponent rewardComps_[kRewardRows]{};
  NRadGame::SR15NetRewardItemEntry entries_[kRewardRows]{};
  NRadGame::SR15NetCustomizationData dataRows_[kDataRows]{};
  NRadEngine::CSymbol64 textureList_[kWideTextureCount]{};
  NRadGame::TSlotRow rows_[kSlotRows]{};
  alignas(8) std::uint8_t bodyPool_[kBodySlots * kBodyStride]{};
  alignas(8) std::uint8_t settings_[kSettingsBytes]{};
  void* dataPtr_ = nullptr;
  void* rewardData_ = nullptr;
};

}  // namespace

// ---- Cases. Each names the branch it exercises, and asserts the calls in order.

TEST_F(LoadAndApplyItemTest, UnknownItemIsLoggedAndNothingChanges) {
  UseReward(kRowChassis, nullptr);
  g_findResult.system = nullptr;
  const SR15NetCustomizationSlot before = State(kChassisSlotSym);
  Load(kChassisItemSym, kChassisSlotSym, kInstantOn);
  EXPECT_EQ(LogTexts(), Names{kUnknownItemText});
  ASSERT_EQ(Named("log").size(), 1u);
  EXPECT_EQ(FirstOf("log").a, kErrorLevel);
  EXPECT_EQ(FirstOf("log").args, std::string(kSymbolText));
  EXPECT_EQ(Sequence(), (Names{"setCurrent", "flag", "findItem", "log", "setCurrent"}));
  ExpectSlotUnchanged(kChassisSlotSym, before);
}

TEST_F(LoadAndApplyItemTest, RewardItemThatIsNotValidIsRefused) {
  reward_.valid = 0;
  const SR15NetCustomizationSlot before = State(kChassisSlotSym);
  Load(kChassisItemSym, kChassisSlotSym, kInstantOn);
  EXPECT_EQ(LogTexts(), Names{kUnknownItemText});
  EXPECT_EQ(Sequence(), (Names{"setCurrent", "flag", "findItem", "log", "setCurrent"}));
  ExpectSlotUnchanged(kChassisSlotSym, before);
}

TEST_F(LoadAndApplyItemTest, UnknownSlotIsLoggedAndNothingChanges) {
  Load(kChassisItemSym, kUnknownSlotSym, kInstantOn);
  EXPECT_EQ(LogTexts(), Names{kUnknownSlotText});
  EXPECT_EQ(Sequence(), (Names{"setCurrent", "flag", "findItem", "log", "setCurrent"}));
  EXPECT_EQ(Named("loadArchive").size(), 0u);
  EXPECT_EQ(Named("queue").size(), 0u);
}

TEST_F(LoadAndApplyItemTest, BodyTypeOfTheSlotMismatchStopsBeforeAnyChange) {
  State(kChassisSlotSym).bodyType = kBodyTypeZero;
  SetBodyFlags(kBodyFlagsType1);  // the body component says type 1; the slot wants type 0
  const SR15NetCustomizationSlot before = State(kChassisSlotSym);
  Load(kChassisItemSym, kChassisSlotSym, kInstantOn);
  EXPECT_EQ(Sequence(), (Names{"setCurrent", "flag", "findItem", "setCurrent"}));
  EXPECT_EQ(State(kChassisSlotSym).bodyType, before.bodyType);
  ExpectSlotUnchanged(kChassisSlotSym, before);
}

TEST_F(LoadAndApplyItemTest, BodyTypeReadsTheSlotItsHandleNamesNotSlotZero) {
  // Slot 1 holds type 0 (flags 1) and slot 0 holds type 1 (flags 2). The handle names slot 1, so the slot that wants type 0
  // passes the check and the load goes on. A stride of 8 reads an empty slot and stops; a read of slot 0 sees type 1 and stops.
  handles_[kBodyHandle].slot = 1;
  *reinterpret_cast<std::uint32_t*>(bodyPool_ + kBodyStride + kBodyFlagsOffset) = kBodyFlagsType0;
  *reinterpret_cast<std::uint32_t*>(bodyPool_ + kBodyFlagsOffset) = kBodyFlagsType1;
  State(kChassisSlotSym).bodyType = kBodyTypeZero;
  Load(kChassisItemSym, kChassisSlotSym, kInstantOn);
  EXPECT_EQ(State(kChassisSlotSym).current.value, kChassisItemSym);
  EXPECT_EQ(Named("loadArchive").size(), 2u);
  handles_[kBodyHandle].slot = kBodySlot;
}

TEST_F(LoadAndApplyItemTest, OwnBodyTypeOfTheRecordIsUsedOnlyWhenItNamesOneOfTheTwoTypes) {
  // Each row: the record's own body type, the type the slot wants, whether the load goes on past the check, and the body
  // component's flags. The body flags name the opposite type to the record's own, so a body-path read gives the wrong answer.
  struct Row {
    std::uint16_t own;
    std::uint16_t wants;
    bool proceeds;
    std::uint32_t bodyFlags;
  };
  const Row rows[] = {
      {kBodyTypeZero, kBodyTypeZero, true, kBodyFlagsType1},
      {kBodyTypeOne, kBodyTypeOne, true, kBodyFlagsType0},
      {kBodyTypeOne, kBodyTypeZero, false, kBodyFlagsType0},
      {kBodyTypeTwo, kBodyTypeTwo, false, kBodyFlagsType0},
      {kBodyTypeZero, kBodyTypeOne, false, kBodyFlagsType1},
      {kBodyTypeTwo, kBodyTypeZero, false, kBodyFlagsType1},
  };
  for (const Row& row : rows) {
    SCOPED_TRACE(::testing::Message() << "own=" << row.own << " wants=" << row.wants);
    Rec().bodyType = row.own;
    SetBodyFlags(row.bodyFlags);
    SR15NetCustomizationSlot& state = ChassisIdle();
    state.bodyType = row.wants;
    Load(kChassisItemSym, kChassisSlotSym, kInstantOn);
    if (row.proceeds) {
      EXPECT_EQ(Named("loadArchive").size(), 2u);
    } else {
      EXPECT_EQ(Sequence(), (Names{"setCurrent", "flag", "findItem", "setCurrent"}));
    }
  }
  Rec().bodyType = kAnyBodyType;
}

TEST_F(LoadAndApplyItemTest, BodyFlagsOfAllOnesAreNotAType) {
  SetBodyFlags(kFlagsAllOnes);
  State(kChassisSlotSym).bodyType = kBodyTypeZero;
  Load(kChassisItemSym, kChassisSlotSym, kInstantOn);
  EXPECT_EQ(Sequence(), (Names{"setCurrent", "flag", "findItem", "setCurrent"}));
}

TEST_F(LoadAndApplyItemTest, BodyComponentThatIsNotValidIsNotAType) {
  body_.valid = 0;
  State(kChassisSlotSym).bodyType = kBodyTypeZero;  // the body's flags say type 0; an invalid body says nothing
  Load(kChassisItemSym, kChassisSlotSym, kInstantOn);
  EXPECT_EQ(Sequence(), (Names{"setCurrent", "flag", "findItem", "setCurrent"}));
  body_.valid = 1;
}

TEST_F(LoadAndApplyItemTest, NoBodyComponentIsNotAType) {
  // A null body is a crash for a mutant that drops the check; the correct body stops here.
  Rec().body.system = nullptr;
  State(kChassisSlotSym).bodyType = kBodyTypeZero;
  Load(kChassisItemSym, kChassisSlotSym, kInstantOn);
  EXPECT_EQ(Sequence(), (Names{"setCurrent", "flag", "findItem", "setCurrent"}));
  Rec().body.system = &body_;
}

TEST_F(LoadAndApplyItemTest, CurrentItemThatIsLoadedIsQueuedAndInstantIsSet) {
  State(kChassisSlotSym).current = CSymbol64{kChassisItemSym};
  g_itemLoaded = 1;
  Load(kChassisItemSym, kChassisSlotSym, kInstantOn);
  EXPECT_EQ(Sequence(), (Names{"setCurrent", "flag", "findItem", "itemLoaded", "queue", "setCurrent"}));
  ASSERT_EQ(Pool<TApplyF>().size(), 1u);
  const TApplyF& apply = Pool<TApplyF>().back().value;
  EXPECT_EQ(apply.object, Self());
  EXPECT_TRUE(apply.method == &CR15NetCustomizationCS::ApplyItem);
  EXPECT_EQ(apply.arg1.value, kCustomHandle);
  EXPECT_EQ(apply.arg2.value, kChassisItemSym);
  EXPECT_EQ(apply.arg3.value, kChassisSlotSym);
  EXPECT_EQ(apply.arg4, kInstantOn);
  EXPECT_EQ(State(kChassisSlotSym).flags, kFlagInstant);
  EXPECT_EQ(State(kChassisSlotSym).pending.value, kNone);
}

TEST_F(LoadAndApplyItemTest, CurrentItemThatIsNotLoadedIsNotQueuedAndInstantIsCleared) {
  State(kChassisSlotSym).current = CSymbol64{kChassisItemSym};
  State(kChassisSlotSym).flags = kFlagInstant;
  g_itemLoaded = 0;
  Load(kChassisItemSym, kChassisSlotSym, kInstantOff);
  EXPECT_EQ(Sequence(), (Names{"setCurrent", "flag", "findItem", "itemLoaded", "setCurrent"}));
  EXPECT_EQ(Pool<TApplyF>().size(), 0u);
  EXPECT_EQ(State(kChassisSlotSym).flags, 0u);
}

TEST_F(LoadAndApplyItemTest, ItemAskedForWhileLoadingIsRememberedAsPending) {
  State(kChassisSlotSym).flags = kFlagLoading;
  const SR15NetCustomizationSlot before = State(kChassisSlotSym);
  Load(kChassisItemSym, kChassisSlotSym, kInstantOn);
  EXPECT_EQ(Sequence(), (Names{"setCurrent", "flag", "findItem", "setCurrent"}));
  EXPECT_EQ(State(kChassisSlotSym).pending.value, kChassisItemSym);
  EXPECT_EQ(State(kChassisSlotSym).flags, kFlagLoading | kFlagInstant);
  EXPECT_EQ(State(kChassisSlotSym).current.value, before.current.value);
}

TEST_F(LoadAndApplyItemTest, StalePendingIsClearedOnTheCurrentAndLoadPaths) {
  // Line 561 (current path) and line 575 (load path) each set pending to -1. Every other case starts with pending already -1,
  // so this one starts each path with a stale pending item.
  State(kChassisSlotSym).current = CSymbol64{kChassisItemSym};
  State(kChassisSlotSym).pending = CSymbol64{kStaleSym};
  g_itemLoaded = 1;
  Load(kChassisItemSym, kChassisSlotSym, kInstantOn);
  EXPECT_EQ(State(kChassisSlotSym).pending.value, kNone);
  g_itemLoaded = 0;
  ChassisIdle().pending = CSymbol64{kStaleSym};
  Load(kChassisItemSym, kChassisSlotSym, kInstantOn);
  EXPECT_EQ(State(kChassisSlotSym).pending.value, kNone);
}

TEST_F(LoadAndApplyItemTest, AnyNonzeroInstantSetsTheInstantBitOnBothWaitingPaths) {
  // Line 562 and line 570 test instant != 0, not instant == 1: 2 and a high bit set the instant bit too.
  for (const std::uint32_t instant : {kInstantOn, kInstantTwo, kInstantHigh}) {
    SCOPED_TRACE(::testing::Message() << "instant=" << instant);
    State(kChassisSlotSym).current = CSymbol64{kChassisItemSym};
    State(kChassisSlotSym).flags = 0;
    g_itemLoaded = 0;
    Load(kChassisItemSym, kChassisSlotSym, instant);
    EXPECT_EQ(State(kChassisSlotSym).flags, kFlagInstant);
    ChassisIdle().flags = kFlagLoading;
    Load(kChassisItemSym, kChassisSlotSym, instant);
    EXPECT_EQ(State(kChassisSlotSym).flags, kFlagLoading | kFlagInstant);
  }
}

TEST_F(LoadAndApplyItemTest, QueuedApplyCarriesTheInstantOnBothQueuePaths) {
  // Line 564 (current path) and line 689 (load path) pass the request's own instant to the queued apply.
  for (const std::uint32_t instant : {kInstantOff, kInstantOn}) {
    SCOPED_TRACE(::testing::Message() << "current path instant=" << instant);
    Pool<TApplyF>().clear();
    State(kChassisSlotSym).current = CSymbol64{kChassisItemSym};
    State(kChassisSlotSym).flags = 0;
    g_itemLoaded = 1;
    Load(kChassisItemSym, kChassisSlotSym, instant);
    ASSERT_EQ(Pool<TApplyF>().size(), 1u);
    EXPECT_EQ(Pool<TApplyF>().back().value.arg4, instant);
  }
  g_itemLoaded = 0;
  dataRows_[0].delay = 0;
  for (const std::uint32_t instant : {kInstantOff, kInstantOn}) {
    SCOPED_TRACE(::testing::Message() << "load path instant=" << instant);
    Pool<TApplyF>().clear();
    ChassisIdle();
    Load(kChassisItemSym, kChassisSlotSym, instant);
    ASSERT_EQ(Pool<TApplyF>().size(), 1u);
    EXPECT_EQ(Pool<TApplyF>().back().value.arg4, instant);
  }
  dataRows_[0].delay = kDelay;
}

TEST_F(LoadAndApplyItemTest, ApplyIsQueuedBeforeTheLoadingBitIsCleared) {
  // The immediate path runs the apply inside the body, at line 689; the loading bit is still set there and cleared at 690.
  space_.m_executeImmediately = 1;
  dataRows_[0].delay = 0;
  g_probe = &State(kChassisSlotSym);
  ChassisIdle();
  Load(kChassisItemSym, kChassisSlotSym, kInstantOn);
  EXPECT_EQ(FirstOf("applyFlags").a, kFlagLoading);
  EXPECT_EQ(State(kChassisSlotSym).flags, 0u);
  g_probe = nullptr;
  dataRows_[0].delay = kDelay;
}

TEST_F(LoadAndApplyItemTest, ThirdPersonBodyPartLoadsItsArchivesThenSendsBeginAndWaitsForTheDelay) {
  const SR15NetCustomizationSlot before = State(kChassisSlotSym);
  Load(kChassisItemSym, kChassisSlotSym, kInstantOn);
  EXPECT_EQ(Sequence(), (Names{"setCurrent", "flag", "findItem", "userId", "userName", "log", "userId", "loadArchive",
                               "append", "loadArchive", "sendEvent", "addTexture", "setCurrent"}));
  EXPECT_EQ(LogTexts(), Names{kLoadAndApplyText});
  const Event log = FirstOf("log");
  EXPECT_EQ(log.a, kInfoLevel);
  EXPECT_EQ(log.args, std::string("symbol|player"));
  EXPECT_EQ(FirstOf("userId").a, static_cast<std::int64_t>(kOwnerGuidId));
  EXPECT_EQ(FirstOf("userName").a, kRemoteUserIndex);
  const std::vector<Event> archives = Named("loadArchive");
  ASSERT_EQ(archives.size(), 2u);
  EXPECT_EQ(archives[0].a, kArchiveSym);
  EXPECT_EQ(archives[0].b, kChassisSlotSym);
  EXPECT_EQ(archives[0].c, 0);
  EXPECT_EQ(archives[0].args, std::string("0"));
  EXPECT_EQ(archives[1].a, kSecondarySym);
  EXPECT_EQ(archives[1].b, kChassisSlotSym + kAppendOffset);
  EXPECT_EQ(archives[1].c, 0);
  EXPECT_EQ(archives[1].args, std::string("0"));
  const Event append = FirstOf("append");
  EXPECT_EQ(append.text, "secondary");
  EXPECT_EQ(append.b, 1);
  EXPECT_EQ(append.c, 1);
  const Event send = FirstOf("sendEvent");
  EXPECT_EQ(send.a, kEvChassis);
  EXPECT_EQ(send.b, static_cast<std::int64_t>(kOwnerActorValue));
  EXPECT_EQ(send.c, kComponentNameSym);
  EXPECT_EQ(send.d, 1);
  const SR15NetCustomizationSlot& now = State(kChassisSlotSym);
  EXPECT_EQ(now.current.value, kChassisItemSym);
  EXPECT_EQ(now.previous.value, before.current.value);
  EXPECT_EQ(now.flags, kFlagLoadingAndWaiting);
  EXPECT_FLOAT_EQ(now.delay, kDelay);
  EXPECT_FLOAT_EQ(now.startTime, static_cast<float>(kClockMicros) * kSecondsPerMicro);
  EXPECT_EQ(Pool<TApplyF>().size(), 0u);
}

TEST_F(LoadAndApplyItemTest, ZeroDelayQueuesTheApplyAndClearsLoading) {
  dataRows_[0].delay = 0;
  Load(kChassisItemSym, kChassisSlotSym, kInstantOn);
  EXPECT_EQ(Sequence(), (Names{"setCurrent", "flag", "findItem", "userId", "userName", "log", "userId", "loadArchive",
                               "append", "loadArchive", "sendEvent", "addTexture", "queue", "setCurrent"}));
  ASSERT_EQ(Pool<TApplyF>().size(), 1u);
  EXPECT_TRUE(Pool<TApplyF>().back().value.method == &CR15NetCustomizationCS::ApplyItem);
  EXPECT_EQ(State(kChassisSlotSym).flags, 0u);
  EXPECT_FLOAT_EQ(State(kChassisSlotSym).delay, 0.0f);
}

TEST_F(LoadAndApplyItemTest, NegativeDelayIsNotAWait) {
  // Line 686 waits only for a delay above zero; a negative one queues the apply at once.
  dataRows_[0].delay = kNegativeDelay;
  Load(kChassisItemSym, kChassisSlotSym, kInstantOn);
  EXPECT_EQ(Sequence(), (Names{"setCurrent", "flag", "findItem", "userId", "userName", "log", "userId", "loadArchive",
                               "append", "loadArchive", "sendEvent", "addTexture", "queue", "setCurrent"}));
  EXPECT_EQ(State(kChassisSlotSym).flags, 0u);
  dataRows_[0].delay = kDelay;
}

TEST_F(LoadAndApplyItemTest, DelayIsReadFromTheDataRowTheRecordNames) {
  // Line 588 reads DataRows()[rec.dataRow]: row 1 holds the delay this case expects, rows 0 and 2 hold other values.
  Rec().dataRow = 1;
  dataRows_[0].delay = kOtherDelay;
  dataRows_[1].delay = kDelay;
  Load(kChassisItemSym, kChassisSlotSym, kInstantOn);
  EXPECT_FLOAT_EQ(State(kChassisSlotSym).delay, kDelay);
  Rec().dataRow = 0;
  dataRows_[0].delay = kDelay;
}

TEST_F(LoadAndApplyItemTest, NoFadeFlagOfTheSpaceSkipsTheDelay) {
  space_.m_flagsC40 = kNoFadeBit;
  Load(kChassisItemSym, kChassisSlotSym, kInstantOn);
  EXPECT_EQ(Sequence(), (Names{"setCurrent", "flag", "findItem", "userId", "userName", "log", "userId", "loadArchive",
                               "append", "loadArchive", "sendEvent", "addTexture", "queue", "setCurrent"}));
  EXPECT_FLOAT_EQ(State(kChassisSlotSym).delay, 0.0f);
  EXPECT_EQ(State(kChassisSlotSym).flags, 0u);
}

TEST_F(LoadAndApplyItemTest, OnlyBitZeroOfTheSpaceByteSkipsTheDelay) {
  // Line 587 tests bit 0 of the byte, not the byte: an even value with other bits set keeps the delay.
  for (std::uint32_t bits = 0; bits < 256; bits += 1) {
    SCOPED_TRACE(::testing::Message() << "m_flagsC40=" << bits);
    space_.m_flagsC40 = static_cast<std::uint8_t>(bits);
    ChassisIdle();
    g_events.clear();
    self_.LoadAndApplyItem(SCompactPoolHandle{kCustomHandle}, CSymbol64{kChassisItemSym}, CSymbol64{kChassisSlotSym},
                           kInstantOn);
    const float expected = (bits & kNoFadeBit) != 0 ? 0.0f : kDelay;
    EXPECT_FLOAT_EQ(State(kChassisSlotSym).delay, expected);
    Pool<TApplyF>().clear();
  }
  space_.m_flagsC40 = 0;
}

TEST_F(LoadAndApplyItemTest, NonBodyPartItemHasNoDelayNoLogAndNoBeginEvent) {
  UseReward(kRowTrinket);
  Load(kTrinketItemSym, kGoalFxSlotSym, kInstantOn);
  EXPECT_EQ(Sequence(), (Names{"setCurrent", "flag", "findItem", "userId", "loadArchive", "queue", "setCurrent"}));
  EXPECT_EQ(FirstOf("loadArchive").a, kArchiveSym);
  EXPECT_EQ(LogTexts().size(), 0u);
  EXPECT_FLOAT_EQ(State(kGoalFxSlotSym).delay, 0.0f);
  EXPECT_EQ(State(kGoalFxSlotSym).flags, 0u);
}

TEST_F(LoadAndApplyItemTest, BoosterBodyPartLogsDelaysAndSendsItsBeginEvent) {
  // Type [2] is a body part: it logs, takes the delay, and sends the booster's begin event.
  UseReward(kRowBooster);
  Load(kBoosterItemSym, kBoosterSlotSym, kInstantOn);
  EXPECT_EQ(Sequence(), (Names{"setCurrent", "flag", "findItem", "userId", "userName", "log", "userId", "loadArchive",
                               "append", "loadArchive", "sendEvent", "addTexture", "setCurrent"}));
  EXPECT_EQ(FirstOf("log").a, kInfoLevel);
  EXPECT_EQ(FirstOf("sendEvent").a, kEvBooster);
  EXPECT_FLOAT_EQ(State(kBoosterSlotSym).delay, kDelay);
  EXPECT_EQ(State(kBoosterSlotSym).flags, kFlagLoadingAndWaiting);
}

TEST_F(LoadAndApplyItemTest, GoalFxItemSendsItsBeginEventAndIsNotABodyPart) {
  // Type [12] is not a body part: no log, no delay, no user lookup for the log. Its begin event is still sent.
  UseReward(kRowGoalFx);
  Load(kGoalItemSym, kGoalFxSlotSym, kInstantOn);
  EXPECT_EQ(Sequence(), (Names{"setCurrent", "flag", "findItem", "userId", "loadArchive", "sendEvent", "queue", "setCurrent"}));
  EXPECT_EQ(FirstOf("sendEvent").a, kEvGoalFx);
  EXPECT_EQ(LogTexts().size(), 0u);
  EXPECT_FLOAT_EQ(State(kGoalFxSlotSym).delay, 0.0f);
}

TEST_F(LoadAndApplyItemTest, ArchiveAbsentLoadsTheBaseMaterialThenEachTexture) {
  NRadGame::SR15NetRewardItemEntry& e = entries_[kRowChassis];
  e.archive[2] = kNone;
  e.textureCount = kTextureCount;
  Load(kChassisItemSym, kChassisSlotSym, kInstantOn);
  EXPECT_EQ(Sequence(), (Names{"setCurrent", "flag", "findItem", "userId", "userName", "log", "userId", "loadResource",
                               "loadResource", "loadResource", "addTexture", "addTexture", "addTexture", "setCurrent"}));
  const std::vector<Event> res = Named("loadResource");
  ASSERT_EQ(res.size(), 3u);
  EXPECT_EQ(res[0].a, kTexCategorySym);
  EXPECT_EQ(res[0].b, kBaseMatSym);
  EXPECT_EQ(res[0].c, kChassisSlotSym);
  EXPECT_EQ(res[0].d, 0);
  EXPECT_EQ(res[0].args, std::string("0"));
  EXPECT_EQ(res[1].a, kTexCategorySym);
  EXPECT_EQ(res[1].b, kTexSymA);
  EXPECT_EQ(res[1].d, static_cast<std::int64_t>(kInstantOn));
  EXPECT_EQ(res[1].args, std::string("0"));
  EXPECT_EQ(res[2].b, kTexSymB);
  EXPECT_EQ(res[2].d, static_cast<std::int64_t>(kInstantOn));
  EXPECT_EQ(res[2].args, std::string("0"));
  EXPECT_EQ(Named("loadArchive").size(), 0u);
  EXPECT_EQ(State(kChassisSlotSym).flags, kFlagLoadingAndWaiting);
}

TEST_F(LoadAndApplyItemTest, ArchiveAbsentWithoutBaseMaterialOrTexturesLoadsNothing) {
  NRadGame::SR15NetRewardItemEntry& e = entries_[kRowChassis];
  e.archive[2] = kNone;
  e.baseMaterial = CSymbol64{kNone};
  e.textureCount = 0;
  Load(kChassisItemSym, kChassisSlotSym, kInstantOn);
  EXPECT_EQ(Sequence(), (Names{"setCurrent", "flag", "findItem", "userId", "userName", "log", "userId", "setCurrent"}));
  EXPECT_EQ(State(kChassisSlotSym).flags, kFlagLoadingAndWaiting);
}

TEST_F(LoadAndApplyItemTest, TextureCountZeroSkipsTheTextureLoop) {
  NRadGame::SR15NetRewardItemEntry& e = entries_[kRowChassis];
  e.archive[2] = kNone;
  e.textureCount = 0;
  Load(kChassisItemSym, kChassisSlotSym, kInstantOn);
  EXPECT_EQ(Sequence(), (Names{"setCurrent", "flag", "findItem", "userId", "userName", "log", "userId", "loadResource",
                               "addTexture", "setCurrent"}));
  EXPECT_EQ(Named("loadResource").size(), 1u);
}

TEST_F(LoadAndApplyItemTest, FailedBaseMaterialLoadLeavesTheItemLoadingAndAddsNoTexture) {
  NRadGame::SR15NetRewardItemEntry& e = entries_[kRowChassis];
  e.archive[2] = kNone;
  e.textureCount = kTextureCount;
  g_loadResult = 0;
  Load(kChassisItemSym, kChassisSlotSym, kInstantOn);
  EXPECT_EQ(Sequence(), (Names{"setCurrent", "flag", "findItem", "userId", "userName", "log", "userId", "loadResource",
                               "loadResource", "loadResource", "setCurrent"}));
  EXPECT_EQ(State(kChassisSlotSym).flags, kFlagLoading);
  EXPECT_EQ(Pool<TApplyF>().size(), 0u);
}

TEST_F(LoadAndApplyItemTest, FailedBaseMaterialStaysFailedWhenTheTexturesLoad) {
  // Base material fails, then both textures load: the item must still not be added, because the loaded flag is an AND.
  NRadGame::SR15NetRewardItemEntry& e = entries_[kRowChassis];
  e.archive[2] = kNone;
  e.textureCount = kTextureCount;
  g_loadQueue = {0u, 1u, 1u};
  Load(kChassisItemSym, kChassisSlotSym, kInstantOn);
  EXPECT_EQ(Sequence(), (Names{"setCurrent", "flag", "findItem", "userId", "userName", "log", "userId", "loadResource",
                               "loadResource", "loadResource", "setCurrent"}));
  EXPECT_EQ(State(kChassisSlotSym).flags, kFlagLoading);
}

TEST_F(LoadAndApplyItemTest, TextureLoadsCarryTheInstantOfTheRequest) {
  // Line 641 passes the request's instant as the texture load's user pointer, so an instant of 0 reaches the load as 0.
  NRadGame::SR15NetRewardItemEntry& e = entries_[kRowChassis];
  e.archive[2] = kNone;
  e.baseMaterial = CSymbol64{kNone};
  e.textureCount = kTextureCount;
  Load(kChassisItemSym, kChassisSlotSym, kInstantOff);
  const std::vector<Event> res = Named("loadResource");
  ASSERT_EQ(res.size(), kTextureCount);
  EXPECT_EQ(res[0].d, 0);
  EXPECT_EQ(res[1].d, 0);
}

TEST_F(LoadAndApplyItemTest, TextureErrorReportsAndStopsTheTextureLoop) {
  NRadGame::SR15NetRewardItemEntry& e = entries_[kRowChassis];
  e.archive[2] = kNone;
  e.textureCount = kTextureCount;
  g_failTexture = kTexSymA;
  Load(kChassisItemSym, kChassisSlotSym, kInstantOn);
  EXPECT_EQ(Sequence(), (Names{"setCurrent", "flag", "findItem", "userId", "userName", "log", "userId", "loadResource",
                               "loadResource", "loadResource", "addTexture", "addTexture", "outErr", "setCurrent"}));
  const Event err = LastOf("outErr");
  EXPECT_EQ(err.a, kTextureError);
  EXPECT_EQ(err.b, kErrorLevel);
  EXPECT_EQ(State(kChassisSlotSym).flags, kFlagLoading);
}

TEST_F(LoadAndApplyItemTest, BaseMaterialErrorReportsAndStopsBeforeTheTextures) {
  NRadGame::SR15NetRewardItemEntry& e = entries_[kRowChassis];
  e.archive[2] = kNone;
  e.textureCount = kTextureCount;
  g_failTexture = kBaseMatSym;
  Load(kChassisItemSym, kChassisSlotSym, kInstantOn);
  EXPECT_EQ(Sequence(), (Names{"setCurrent", "flag", "findItem", "userId", "userName", "log", "userId", "loadResource",
                               "loadResource", "loadResource", "addTexture", "outErr", "setCurrent"}));
  const Event err = LastOf("outErr");
  EXPECT_EQ(err.a, kTextureError);
  EXPECT_EQ(err.b, kErrorLevel);
  EXPECT_EQ(State(kChassisSlotSym).flags, kFlagLoading);
}

TEST_F(LoadAndApplyItemTest, BracerAWithoutAValidBracerStopsBeforeLoading) {
  bracerA_.valid = 0;
  const SR15NetCustomizationSlot before = State(kBracerSlotSym);
  UseReward(kRowBracer);
  Load(kBracerItemSym, kBracerSlotSym, kInstantOn);
  EXPECT_EQ(Sequence(), (Names{"setCurrent", "flag", "findItem", "userId", "userName", "log", "setCurrent"}));
  EXPECT_EQ(State(kBracerSlotSym).flags, 0u);
  EXPECT_FLOAT_EQ(State(kBracerSlotSym).delay, kDelay);
  // The body sets current and previous before the bracer checks (lines 573-576), so a bracer-path stop keeps the new item.
  const SR15NetCustomizationSlot& now = State(kBracerSlotSym);
  EXPECT_EQ(now.current.value, kBracerItemSym);
  EXPECT_EQ(now.previous.value, before.current.value);
  EXPECT_EQ(now.pending.value, kNone);
  EXPECT_EQ(now.flags, 0u);
}

TEST_F(LoadAndApplyItemTest, BracerBWithoutAValidBracerStopsBeforeLoading) {
  // Only bracer B is invalid: line 599 must check B on its own, not A.
  bracerB_.valid = 0;
  UseReward(kRowBracer);
  Load(kBracerItemSym, kBracerSlotSym, kInstantOn);
  EXPECT_EQ(Sequence(), (Names{"setCurrent", "flag", "findItem", "userId", "userName", "log", "setCurrent"}));
  EXPECT_EQ(State(kBracerSlotSym).flags, 0u);
  bracerB_.valid = 1;
}

TEST_F(LoadAndApplyItemTest, BracerANullStopsBeforeLoading) {
  // Crash-only for a mutant that drops the null check: the call on null ends the process.
  Rec().bracerA.system = nullptr;
  UseReward(kRowBracer);
  Load(kBracerItemSym, kBracerSlotSym, kInstantOn);
  EXPECT_EQ(Sequence(), (Names{"setCurrent", "flag", "findItem", "userId", "userName", "log", "setCurrent"}));
  EXPECT_EQ(State(kBracerSlotSym).flags, 0u);
  Rec().bracerA.system = &bracerA_;
}

TEST_F(LoadAndApplyItemTest, BracerBNullStopsBeforeLoading) {
  // Crash-only for a mutant that drops the null check: the call on null ends the process.
  Rec().bracerB.system = nullptr;
  UseReward(kRowBracer);
  Load(kBracerItemSym, kBracerSlotSym, kInstantOn);
  EXPECT_EQ(Sequence(), (Names{"setCurrent", "flag", "findItem", "userId", "userName", "log", "setCurrent"}));
  EXPECT_EQ(State(kBracerSlotSym).flags, 0u);
  Rec().bracerB.system = &bracerB_;
}

TEST_F(LoadAndApplyItemTest, StandardBracerItemDisablesBothBracersAtOnceWhenExecutingNow) {
  space_.m_executeImmediately = 1;
  UseReward(kRowStdBracer);
  Load(kStdBracerSym, kBracerSlotSym, kInstantOn);
  EXPECT_EQ(Sequence(), (Names{"setCurrent", "flag", "findItem", "userId", "userName", "log", "disable", "disable",
                               "setCurrent"}));
  const std::vector<Event> dis = Named("disable");
  ASSERT_EQ(dis.size(), 2u);
  EXPECT_EQ(dis[0].p, &bracerA_);
  EXPECT_EQ(dis[0].a, kBracerAHandle);
  EXPECT_EQ(dis[0].b, kDisableCategory);
  EXPECT_EQ(dis[1].p, &bracerB_);
  EXPECT_EQ(dis[1].a, kBracerBHandle);
  EXPECT_EQ(dis[1].b, kDisableCategory);
  EXPECT_EQ(State(kBracerSlotSym).flags, 0u);
}

TEST_F(LoadAndApplyItemTest, StandardBracerItemQueuesBothDisablesWhenNotExecutingNow) {
  UseReward(kRowStdBracer);
  Load(kStdBracerSym, kBracerSlotSym, kInstantOn);
  EXPECT_EQ(Sequence(), (Names{"setCurrent", "flag", "findItem", "userId", "userName", "log", "queue", "queue",
                               "setCurrent"}));
  ASSERT_EQ(Pool<TDisableF>().size(), 2u);
  const TDisableF& first = Pool<TDisableF>()[0].value;
  const TDisableF& second = Pool<TDisableF>()[1].value;
  EXPECT_EQ(first.object, static_cast<CComponentSystem*>(&bracerA_));
  EXPECT_EQ(second.object, static_cast<CComponentSystem*>(&bracerB_));
  EXPECT_EQ(first.arg1.value, kBracerAHandle);
  EXPECT_EQ(second.arg1.value, kBracerBHandle);
  EXPECT_EQ(static_cast<std::uint16_t>(first.arg2), kDisableCategory);
  EXPECT_EQ(std::memcmp(&first.method, &DAT_02d376c0, sizeof first.method), 0);
}

TEST_F(LoadAndApplyItemTest, HiddenSecondBracerZeroesTheDelayAndSendsNoBracerBegin) {
  // Bracer B answers Visible() with 0, bracer A with 1. Both queries must be made on bracer B.
  g_hiddenModel = &bracerB_;
  UseReward(kRowBracer);
  Load(kBracerItemSym, kBracerSlotSym, kInstantOn);
  EXPECT_EQ(Sequence(), (Names{"setCurrent", "flag", "findItem", "userId", "userName", "log", "userId", "loadArchive",
                               "queue", "setCurrent"}));
  EXPECT_FLOAT_EQ(State(kBracerSlotSym).delay, 0.0f);
  EXPECT_EQ(g_visibleQueries, (std::vector<const void*>{&bracerB_, &bracerB_}));
}

TEST_F(LoadAndApplyItemTest, VisibleSecondBracerSendsTheBracerBeginEvent) {
  // Bracer A is hidden: a begin event that checks A instead of B sends nothing, and the delay checks B too.
  g_hiddenModel = &bracerA_;
  UseReward(kRowBracer);
  Load(kBracerItemSym, kBracerSlotSym, kInstantOn);
  const std::vector<Event> sends = Named("sendEvent");
  ASSERT_EQ(sends.size(), 1u);
  EXPECT_EQ(sends[0].a, kEvBracer);
  EXPECT_EQ(State(kBracerSlotSym).flags, kFlagLoadingAndWaiting);
  EXPECT_FLOAT_EQ(State(kBracerSlotSym).delay, kDelay);
  EXPECT_EQ(g_visibleQueries, (std::vector<const void*>{&bracerB_, &bracerB_}));
}

TEST_F(LoadAndApplyItemTest, NetStandardChassisFlagSubstitutesTheStandardItemPerSlot) {
  g_flagResult = 1;
  Load(kChassisItemSym, kChassisSlotSym, kInstantOn);
  EXPECT_EQ(FirstOf("findItem").a, kStdChassisSym);
  EXPECT_EQ(FirstOf("flag").a, kFlagTagSym);

  Load(kBracerItemSym, kBracerSlotSym, kInstantOn);
  EXPECT_EQ(FirstOf("findItem").a, kStdBracerSym);

  Load(kBoosterItemSym, kBoosterSlotSym, kInstantOn);
  EXPECT_EQ(FirstOf("findItem").a, kStdBoosterSym);

  Load(kTrinketItemSym, kGoalFxSlotSym, kInstantOn);
  EXPECT_EQ(FirstOf("findItem").a, kTrinketItemSym);
}

TEST_F(LoadAndApplyItemTest, NetStandardChassisFlagOffKeepsTheItem) {
  g_flagResult = 0;
  Load(kBoosterItemSym, kBoosterSlotSym, kInstantOn);
  EXPECT_EQ(FirstOf("findItem").a, kBoosterItemSym);
}

TEST_F(LoadAndApplyItemTest, FirstPersonBodyPartUsesTheFirstPersonArchives) {
  g_userId = NRadGame::SR15NetUserId{kLocalUserIndex, kLocalGeneration};
  Load(kChassisItemSym, kChassisSlotSym, kInstantOn);
  const std::vector<Event> archives = Named("loadArchive");
  ASSERT_EQ(archives.size(), 2u);
  EXPECT_EQ(archives[0].a, kFpArchiveSym);
  EXPECT_EQ(archives[1].a, kFpSecondarySym);
}

TEST_F(LoadAndApplyItemTest, FirstPersonNonBodyPartStillUsesTheThirdPersonArchive) {
  g_userId = NRadGame::SR15NetUserId{kLocalUserIndex, kLocalGeneration};
  UseReward(kRowTrinket);
  Load(kTrinketItemSym, kGoalFxSlotSym, kInstantOn);
  ASSERT_EQ(Named("loadArchive").size(), 1u);
  EXPECT_EQ(FirstOf("loadArchive").a, kArchiveSym);
}

TEST_F(LoadAndApplyItemTest, UserSlotDecidesWhetherTheFirstPersonArchivesLoad) {
  // The local user (index 2, generation 5, peer 0 below one local peer) gets the first-person archive.
  EXPECT_EQ(FirstArchiveFor(SR15NetUserId{kLocalUserIndex, kLocalGeneration}), kFpArchiveSym);
  // Index 8 has bit 3 set: the body's mask 0xfff0 accepts it, so the slot is read and this user is local.
  EXPECT_EQ(FirstArchiveFor(SR15NetUserId{kHighBitUserIndex, kHighBitGeneration}), kFpArchiveSym);
  // Generation 0xffff is never a valid user, even when the slot holds the same generation.
  game_.m_userSlots[kLocalUserIndex].generation = kMaxGeneration;
  EXPECT_EQ(FirstArchiveFor(SR15NetUserId{kLocalUserIndex, kMaxGeneration}), kArchiveSym);
  game_.m_userSlots[kLocalUserIndex].generation = kLocalGeneration;
  // A generation that differs from the slot's is not this user.
  EXPECT_EQ(FirstArchiveFor(SR15NetUserId{kLocalUserIndex, kLocalGeneration + 1}), kArchiveSym);
  // A peer of 0xffff is no local peer.
  game_.m_userSlots[kLocalUserIndex].peer = kNoPeer;
  EXPECT_EQ(FirstArchiveFor(SR15NetUserId{kLocalUserIndex, kLocalGeneration}), kArchiveSym);
  game_.m_userSlots[kLocalUserIndex].peer = kLocalPeer;
  // A peer equal to the local peer count is remote.
  EXPECT_EQ(FirstArchiveFor(SR15NetUserId{kRemoteUserIndex, kRemoteGeneration}), kArchiveSym);
  // The roster for the mask 0xfff0: the local users at indexes 1 and 4 (bits 0 and 2) load the first-person archive.
  EXPECT_EQ(FirstArchiveFor(SR15NetUserId{kOneUserIndex, kOneGeneration}), kFpArchiveSym);
  EXPECT_EQ(FirstArchiveFor(SR15NetUserId{kFourUserIndex, kFourGeneration}), kFpArchiveSym);
  // Indexes 16 and 0x8000 have matching, local slots, and the mask refuses them: they load the third-person archive.
  EXPECT_EQ(FirstArchiveFor(SR15NetUserId{kOverflowUserIndex, kOverflowGeneration}), kArchiveSym);
  EXPECT_EQ(FirstArchiveFor(SR15NetUserId{kTopBitUserIndex, kTopBitGeneration}), kArchiveSym);
}

TEST_F(LoadAndApplyItemTest, AlternateArchiveFlagMustBeNegativeToUseTheAlternate) {
  // The int32 at settings + 0x7ad8 turns the alternate archives on only when it is negative.
  NRadGame::SR15NetRewardItemEntry& e = entries_[kRowChassis];
  e.archive[1] = kAltArchiveSym;
  for (const std::int32_t flag : {kAlternateOff, kAlternatePositive}) {
    SCOPED_TRACE(::testing::Message() << "alternate flag=" << flag);
    *reinterpret_cast<std::int32_t*>(settings_ + kAlternateArchiveOffset) = flag;
    ChassisIdle();
    Load(kChassisItemSym, kChassisSlotSym, kInstantOn);
    EXPECT_EQ(FirstOf("loadArchive").a, kArchiveSym);
  }
}

TEST_F(LoadAndApplyItemTest, AlternateArchivesUseTheAlternateArchiveAndSecondary) {
  *reinterpret_cast<std::int32_t*>(settings_ + kAlternateArchiveOffset) = kAlternateOn;
  NRadGame::SR15NetRewardItemEntry& e = entries_[kRowChassis];
  e.archive[1] = kAltArchiveSym;
  e.secondary[0] = kAltSecondarySym;
  Load(kChassisItemSym, kChassisSlotSym, kInstantOn);
  const std::vector<Event> archives = Named("loadArchive");
  ASSERT_EQ(archives.size(), 2u);
  EXPECT_EQ(archives[0].a, kAltArchiveSym);
  EXPECT_EQ(archives[1].a, kAltSecondarySym);
}

TEST_F(LoadAndApplyItemTest, AlternateWithoutAnAlternateArchiveUsesTheDefaultAndItsSecondary) {
  // With the alternate on but archive[1] absent, the default archive[2] and its secondary[1] are used.
  *reinterpret_cast<std::int32_t*>(settings_ + kAlternateArchiveOffset) = kAlternateOn;
  entries_[kRowChassis].archive[1] = kNone;
  Load(kChassisItemSym, kChassisSlotSym, kInstantOn);
  const std::vector<Event> archives = Named("loadArchive");
  ASSERT_EQ(archives.size(), 2u);
  EXPECT_EQ(archives[0].a, kArchiveSym);
  EXPECT_EQ(archives[1].a, kSecondarySym);
}

TEST_F(LoadAndApplyItemTest, DefaultArchiveFallsBackToArchiveZeroWhenTheOverrideIsAbsent) {
  // archive[2] is -1, so the default is archive[0], and the secondary is archive[0] too: the body reads that field, not
  // secondary[1].
  NRadGame::SR15NetRewardItemEntry& e = entries_[kRowChassis];
  e.archive[2] = kNone;
  e.archive[0] = kDefaultArchiveSym;
  Load(kChassisItemSym, kChassisSlotSym, kInstantOn);
  const std::vector<Event> archives = Named("loadArchive");
  ASSERT_EQ(archives.size(), 2u);
  EXPECT_EQ(archives[0].a, kDefaultArchiveSym);
  EXPECT_EQ(archives[1].a, kDefaultArchiveSym);
}

TEST_F(LoadAndApplyItemTest, AbsentSecondaryLoadsOnlyTheArchive) {
  entries_[kRowChassis].secondary[1] = kNone;
  Load(kChassisItemSym, kChassisSlotSym, kInstantOn);
  EXPECT_EQ(Sequence(), (Names{"setCurrent", "flag", "findItem", "userId", "userName", "log", "userId", "loadArchive",
                               "sendEvent", "addTexture", "setCurrent"}));
}

TEST_F(LoadAndApplyItemTest, FailedArchiveStaysFailedWhenTheSecondaryLoads) {
  // The archive fails and the secondary loads: the item must not be added (the loaded flag is an AND, line 654).
  g_loadQueue = {0u, 1u};
  Load(kChassisItemSym, kChassisSlotSym, kInstantOn);
  EXPECT_EQ(Sequence(), (Names{"setCurrent", "flag", "findItem", "userId", "userName", "log", "userId", "loadArchive",
                               "append", "loadArchive", "sendEvent", "setCurrent"}));
  EXPECT_EQ(State(kChassisSlotSym).flags, kFlagLoading);
}

TEST_F(LoadAndApplyItemTest, SecondaryArchiveFailureKeepsTheItemLoading) {
  g_loadQueue = {1u, 0u};
  Load(kChassisItemSym, kChassisSlotSym, kInstantOn);
  EXPECT_EQ(Sequence(), (Names{"setCurrent", "flag", "findItem", "userId", "userName", "log", "userId", "loadArchive",
                               "append", "loadArchive", "sendEvent", "setCurrent"}));
  EXPECT_EQ(State(kChassisSlotSym).flags, kFlagLoading);
}

TEST_F(LoadAndApplyItemTest, FirstPersonAlternateArchivesUseTheAlternateArchiveAndSecondary) {
  *reinterpret_cast<std::int32_t*>(settings_ + kAlternateArchiveOffset) = kAlternateOn;
  g_userId = NRadGame::SR15NetUserId{kLocalUserIndex, kLocalGeneration};
  NRadGame::SR15NetRewardItemEntry& e = entries_[kRowChassis];
  e.fpArchive[1] = kAltFpArchiveSym;
  e.fpSecondary[0] = kAltFpSecondarySym;
  Load(kChassisItemSym, kChassisSlotSym, kInstantOn);
  const std::vector<Event> archives = Named("loadArchive");
  ASSERT_EQ(archives.size(), 2u);
  EXPECT_EQ(archives[0].a, kAltFpArchiveSym);
  EXPECT_EQ(archives[1].a, kAltFpSecondarySym);
}

TEST_F(LoadAndApplyItemTest, FirstPersonAlternateWithoutAnAlternateUsesTheFirstPersonDefault) {
  *reinterpret_cast<std::int32_t*>(settings_ + kAlternateArchiveOffset) = kAlternateOn;
  g_userId = NRadGame::SR15NetUserId{kLocalUserIndex, kLocalGeneration};
  entries_[kRowChassis].fpArchive[1] = kNone;
  Load(kChassisItemSym, kChassisSlotSym, kInstantOn);
  const std::vector<Event> archives = Named("loadArchive");
  ASSERT_EQ(archives.size(), 2u);
  EXPECT_EQ(archives[0].a, kFpArchiveSym);
  EXPECT_EQ(archives[1].a, kFpSecondarySym);
}

TEST_F(LoadAndApplyItemTest, FirstPersonArchiveFlagOffIgnoresTheAlternate) {
  g_userId = NRadGame::SR15NetUserId{kLocalUserIndex, kLocalGeneration};
  entries_[kRowChassis].fpArchive[1] = kAltFpArchiveSym;
  entries_[kRowChassis].fpSecondary[0] = kAltFpSecondarySym;
  Load(kChassisItemSym, kChassisSlotSym, kInstantOn);
  const std::vector<Event> archives = Named("loadArchive");
  ASSERT_EQ(archives.size(), 2u);
  EXPECT_EQ(archives[0].a, kFpArchiveSym);
  EXPECT_EQ(archives[1].a, kFpSecondarySym);
}

TEST_F(LoadAndApplyItemTest, FirstPersonDefaultFallsBackToItsArchiveZero) {
  g_userId = NRadGame::SR15NetUserId{kLocalUserIndex, kLocalGeneration};
  NRadGame::SR15NetRewardItemEntry& e = entries_[kRowChassis];
  e.fpArchive[2] = kNone;
  e.fpArchive[0] = kDefaultArchiveSym;
  e.fpArchive[1] = kNone;
  Load(kChassisItemSym, kChassisSlotSym, kInstantOn);
  const std::vector<Event> archives = Named("loadArchive");
  ASSERT_EQ(archives.size(), 2u);
  EXPECT_EQ(archives[0].a, kDefaultArchiveSym);
  EXPECT_EQ(archives[1].a, kDefaultArchiveSym);
}

TEST_F(LoadAndApplyItemTest, ArchivePathAddsItsTexturesWithoutLoadingThem) {
  NRadGame::SR15NetRewardItemEntry& e = entries_[kRowChassis];
  e.baseMaterial = CSymbol64{kNone};
  e.secondary[1] = kNone;
  e.textureCount = kTextureCount;
  Load(kChassisItemSym, kChassisSlotSym, kInstantOn);
  EXPECT_EQ(Sequence(), (Names{"setCurrent", "flag", "findItem", "userId", "userName", "log", "userId", "loadArchive",
                               "sendEvent", "addTexture", "addTexture", "setCurrent"}));
  EXPECT_EQ(Named("loadResource").size(), 0u);
}

// ---- Exhaustive bit cases. The body's flag byte uses bit 0 (loading, 0x1), bit 1 (waiting, 0x2), bits 2 and 3 (cleared by
// 0xc), and bit 3 (instant, 0x8). Every one of the sixteen starting values is run on each path, both instant settings, with
// the expected byte written out for that path.

TEST_F(LoadAndApplyItemTest, CurrentItemPathSetsOrClearsInstantOverEverySixteenStartingFlags) {
  for (std::uint32_t start = 0; start < kFlagValueCount; ++start) {
    for (std::uint32_t instant = 0; instant <= 1; ++instant) {
      SCOPED_TRACE(::testing::Message() << "start=" << start << " instant=" << instant);
      SR15NetCustomizationSlot& state = State(kChassisSlotSym);
      state.current = CSymbol64{kChassisItemSym};
      state.pending = CSymbol64{kNone};
      state.flags = start;
      g_itemLoaded = 0;
      Load(kChassisItemSym, kChassisSlotSym, instant);
      // Line 562: instant != 0 sets 0x8, else clears it. No other bit moves.
      const std::uint32_t expected = instant != 0 ? (start | kFlagInstant) : (start & ~kFlagInstant);
      EXPECT_EQ(State(kChassisSlotSym).flags, expected);
      EXPECT_EQ(State(kChassisSlotSym).pending.value, kNone);
    }
  }
}

TEST_F(LoadAndApplyItemTest, PendingPathSetsOrClearsInstantOverEveryLoadingStartingFlags) {
  // Line 568 takes the loading branch when bit 0 is set: the item becomes pending, current is not touched.
  for (std::uint32_t start = 0; start < kFlagValueCount; start += 2) {
    for (std::uint32_t instant = 0; instant <= 1; ++instant) {
      const std::uint32_t loadingStart = start | kFlagLoading;
      SCOPED_TRACE(::testing::Message() << "start=" << loadingStart << " instant=" << instant);
      SR15NetCustomizationSlot& state = State(kChassisSlotSym);
      state.current = CSymbol64{kOldItemSym};
      state.pending = CSymbol64{kNone};
      state.flags = loadingStart;
      Load(kChassisItemSym, kChassisSlotSym, instant);
      const std::uint32_t expected = instant != 0 ? (loadingStart | kFlagInstant) : (loadingStart & ~kFlagInstant);
      EXPECT_EQ(State(kChassisSlotSym).flags, expected);
      EXPECT_EQ(State(kChassisSlotSym).pending.value, kChassisItemSym);
      EXPECT_EQ(State(kChassisSlotSym).current.value, kOldItemSym);
    }
  }
}

TEST_F(LoadAndApplyItemTest, LoadPathClearsBitsTwoAndThreeAndSetsItsOwnOverEveryIdleStartingFlags) {
  // Bit 0 clear: the load path runs. Line 576 clears 0xc; line 612 sets 0x1; with a delay line 687 sets 0x2 and the loading
  // bit stays; without one, line 690 clears 0x1 after the apply is queued. The instant bit 0x8 never survives this path.
  for (std::uint32_t start = 0; start < kFlagValueCount; start += 2) {
    for (int withDelay = 0; withDelay <= 1; ++withDelay) {
      for (std::uint32_t instant = 0; instant <= 1; ++instant) {
        SCOPED_TRACE(::testing::Message() << "start=" << start << " withDelay=" << withDelay << " instant=" << instant);
        dataRows_[0].delay = withDelay != 0 ? kDelay : 0.0f;
        SR15NetCustomizationSlot& state = State(kChassisSlotSym);
        state.current = CSymbol64{kOldItemSym};
        state.pending = CSymbol64{kNone};
        state.flags = start;
        Pool<TApplyF>().clear();
        Load(kChassisItemSym, kChassisSlotSym, instant);
        const std::uint32_t base = start & ~kLoadPathClearMask;
        const std::uint32_t expected = withDelay != 0 ? (base | kFlagLoadingAndWaiting) : (base & ~kFlagLoading);
        EXPECT_EQ(State(kChassisSlotSym).flags, expected);
        EXPECT_EQ(State(kChassisSlotSym).current.value, kChassisItemSym);
        EXPECT_EQ(State(kChassisSlotSym).pending.value, kNone);
        EXPECT_EQ(Named("queue").size(), withDelay != 0 ? 0u : 1u);
      }
    }
  }
  dataRows_[0].delay = kDelay;
}

TEST_F(LoadAndApplyItemTest, HandleIndexUsesEveryBitBelow0x10000) {
  // SCompactPoolHandle::Index keeps bits 0 to 15. Each bit is driven alone: the handle for index 1 << bit names the customization
  // record, and index 0 names the empty record (no slot table), so a mask that drops the bit lands there and the load stops.
  self_.m_handles = g_handleTable;
  for (std::uint32_t bit = 0; bit < kIndexBits; ++bit) {
    const std::uint32_t index = std::uint32_t{1} << bit;
    g_handleTable[index].slot = kCustomSlot;
    for (const std::uint32_t high : {std::uint32_t{0}, kHighHandleBit}) {
      SCOPED_TRACE(::testing::Message() << "index=" << index << " high=" << high);
      g_events.clear();
      ChassisIdle();
      self_.LoadAndApplyItem(SCompactPoolHandle{index | high}, CSymbol64{kChassisItemSym}, CSymbol64{kChassisSlotSym},
                             kInstantOn);
      EXPECT_EQ(State(kChassisSlotSym).current.value, kChassisItemSym);
      EXPECT_EQ(Named("loadArchive").size(), 2u);
    }
    g_handleTable[index].slot = 0;
  }
  self_.m_handles = handles_;
}

TEST_F(LoadAndApplyItemTest, HandleIndexIgnoresEveryHighBitAbove0xffff) {
  // SCompactPoolHandle::Index masks 0xffff (src/combat/item_use/cr15_net_customization_cs_load_and_apply_item.cpp). The same record must be reached for handles that
  // differ only above that mask.
  for (std::uint32_t high = 0; high < 4; ++high) {
    const std::uint32_t handleValue = kCustomHandle | (high << kIndexBits);
    SCOPED_TRACE(::testing::Message() << "handle=" << handleValue);
    g_events.clear();
    ChassisIdle();
    self_.LoadAndApplyItem(SCompactPoolHandle{handleValue}, CSymbol64{kChassisItemSym}, CSymbol64{kChassisSlotSym},
                           kInstantOn);
    EXPECT_EQ(State(kChassisSlotSym).current.value, kChassisItemSym);
    EXPECT_EQ(State(kChassisSlotSym).flags, kFlagLoadingAndWaiting);
    EXPECT_EQ(Named("loadArchive").size(), 2u);
  }
}

TEST_F(LoadAndApplyItemTest, ThreeTexturesStrideEightAndAreLoadedAndAddedInOrder) {
  NRadGame::SR15NetRewardItemEntry& e = entries_[kRowChassis];
  e.archive[2] = kNone;
  e.baseMaterial = CSymbol64{kNone};
  e.textureCount = kWideTextureCount;
  textureList_[2] = CSymbol64{kTexSymC};
  Load(kChassisItemSym, kChassisSlotSym, kInstantOn);
  const std::vector<Event> res = Named("loadResource");
  ASSERT_EQ(res.size(), kWideTextureCount);
  EXPECT_EQ(res[0].b, kTexSymA);
  EXPECT_EQ(res[1].b, kTexSymB);
  EXPECT_EQ(res[2].b, kTexSymC);
  const std::vector<Event> added = Named("addTexture");
  ASSERT_EQ(added.size(), kWideTextureCount);
  EXPECT_EQ(added[0].a, kTexSymA);
  EXPECT_EQ(added[1].a, kTexSymB);
  EXPECT_EQ(added[2].a, kTexSymC);
}

TEST_F(LoadAndApplyItemTest, TaggedSymbolReadsTheAlignedBlockUnderAnOddLiteral) {
  // A game literal sits at an odd address; TaggedSymbol reads the aligned eight bytes that hold its symbol. The block is a
  // stand-in for those eight bytes, and each odd offset into it must give the same symbol.
  alignas(8) char block[8 + kOddOffsets[3]] = {};
  const std::int64_t symbol = 0x0123456789abcdef;
  std::memcpy(block, &symbol, sizeof symbol);
  for (const std::size_t offset : kOddOffsets) {
    SCOPED_TRACE(::testing::Message() << "offset=" << offset);
    EXPECT_EQ(NRadEngine::TaggedSymbol(block + offset).value, symbol);
  }
}

TEST_F(LoadAndApplyItemTest, EveryExitRestoresThePreviousMemoryContext) {
  // M14 check: the body's last call is SetCurrent(previous) on every exit. Each exit here is run and its final SetCurrent
  // is compared with the previous context by name.
  UseReward(kRowChassis);
  g_findResult.system = nullptr;  // unknown item: exit at the reward check
  Load(kChassisItemSym, kChassisSlotSym, kInstantOn);
  EXPECT_EQ(LastOf("setCurrent").p, &g_previousMarker);
  reward_.valid = 1;
  UseReward(kRowChassis);
  State(kChassisSlotSym).bodyType = kBodyTypeZero;
  SetBodyFlags(kBodyFlagsType1);  // body-type exit
  Load(kChassisItemSym, kChassisSlotSym, kInstantOn);
  EXPECT_EQ(LastOf("setCurrent").p, &g_previousMarker);
  SetBodyFlags(kBodyFlagsType0);
  State(kChassisSlotSym).bodyType = kAnyBodyType;
  g_failTexture = kBaseMatSym;  // texture-error exit
  entries_[kRowChassis].archive[2] = kNone;
  entries_[kRowChassis].textureCount = kTextureCount;
  Load(kChassisItemSym, kChassisSlotSym, kInstantOn);
  EXPECT_EQ(LastOf("setCurrent").p, &g_previousMarker);
  g_failTexture = kNone;
  entries_[kRowChassis].archive[2] = kArchiveSym;
  entries_[kRowChassis].textureCount = 0;
  ChassisIdle();
  Load(kChassisItemSym, kChassisSlotSym, kInstantOn);  // normal exit
  EXPECT_EQ(LastOf("setCurrent").p, &g_previousMarker);
}

TEST_F(LoadAndApplyItemTest, SecondDelayCaseKeepsTheCurrentItemWhenTheBodyTypeMatches) {
  // The slot wants type 0 and the body component says type 0: the load goes on past the body-type check.
  State(kChassisSlotSym).bodyType = kBodyTypeZero;
  Load(kChassisItemSym, kChassisSlotSym, kInstantOn);
  EXPECT_EQ(State(kChassisSlotSym).current.value, kChassisItemSym);
  EXPECT_EQ(State(kChassisSlotSym).flags, kFlagLoadingAndWaiting);
}
