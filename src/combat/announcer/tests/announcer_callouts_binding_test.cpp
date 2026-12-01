// Tests for the PC binding of the announcer callouts (src/runtime/combat/bindings/announcer_callouts.cpp): the three rows it installs
// (checked against this file's own copy of the stock bytes, so a wrong pin in the binding is not compared with itself), the handler's
// PULSAR thread start on a fake script, the event list the query extends, the override the read substitutes, the free listener, and
// the content-set gate (OnPublished) that registers the rows only for a boot set holding the sound bank. The rules the binding calls
// are tested by announcer_callouts_rules_test.cpp; the rows installed under MinHook on a fake image by
// src/runtime/tests/test_announcer_callouts.cpp.
//
// The binding is included as a source (the way the other bindings' tests do it), so it needs the runtime's script hook table and
// Log(). The test defines the ones it calls (Register, AddFreeListener, LoadedBase and Log): the test binary links no runtime code,
// and the fakes record what the binding gave them. The thread start is the binding's g_start, pointed at a fake here.

#include "runtime/combat/bindings/announcer_callouts.cpp"

#include <gtest/gtest.h>

#include <array>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace bann = nevr_combat::binding_announcer_callouts;
namespace ac = nevr_combat::announcer_callouts;

namespace {

// Named literals of this file (AGENTS.md "No magic numbers").
constexpr std::size_t kRowCount = 3;
constexpr std::size_t kHandlerRow = 0;
constexpr std::size_t kQueryRow = 1;
constexpr std::size_t kReadRow = 2;
constexpr std::size_t kLogBufferSize = 1024;

// The stock facts, the test's own copy (src/runtime/combat/bindings/announcer_callouts.cpp's header comment cites the disassembly of
// bin/win10/scripts/7c10e713aec2f12b.dll they come from).
constexpr std::uint64_t kStockScript = 0x7c10e713aec2f12bULL;
constexpr std::uint32_t kStockHandlerRva = 0x4B30;
constexpr std::uint32_t kStockQueryRva = 0x3230;
constexpr std::uint32_t kStockReadRva = 0x17E0;
// The stock PULSAR listener (0x180004c33): its node (edx at 0x180004c4c) and busy count (`cmp dword [rax+0xc], 1` at 0x180004c46).
constexpr std::uint32_t kStockPulsarNode = 0x72657A17u;
constexpr std::uint32_t kStockPulsarCounterAt = 0x0Cu;
constexpr std::uint8_t kStockHandlerBytes[] = {0x48, 0x89, 0x5c, 0x24, 0x08, 0x57, 0x48, 0x83, 0xec, 0x20, 0x48, 0xb8,
                                               0x95, 0x83, 0xe7, 0xf5};
constexpr std::uint8_t kStockQueryBytes[] = {0x48, 0xb8, 0x0d, 0x13, 0x2d, 0x1f, 0x2b, 0xc2, 0xd2, 0x41, 0x48, 0x3b,
                                             0xc8, 0x75, 0x17, 0x48, 0x8d, 0x05, 0xba, 0x6d, 0x00, 0x00, 0x48, 0x89,
                                             0x02, 0x41, 0xc7, 0x00, 0x14, 0x00, 0x00, 0x00};
constexpr std::uint8_t kStockReadBytes[] = {0x48, 0x89, 0x5c, 0x24, 0x08, 0x57, 0x48, 0x83, 0xec, 0x20, 0x48, 0x83,
                                            0x7a, 0x18, 0x00, 0x48};

// The fake script and thread entry the handler works on (the layouts of the binding's header comment).
constexpr std::size_t kEntrySize = 0x80;
constexpr std::size_t kEntryDataSlotAt = 0x08;
constexpr std::size_t kEntryWordAt = 0x50;
constexpr std::size_t kEntryWord2At = 0x58;
constexpr std::size_t kEntryCounterAddrAt = 0x70;
constexpr std::size_t kScriptCountersAt = 0x68;
constexpr std::size_t kScriptSize = 0x80;
constexpr std::size_t kCounterCount = 8;
constexpr std::size_t kCounterIndex = kStockPulsarCounterAt / sizeof(std::int32_t);
constexpr std::size_t kOutputSize = 0x40;
constexpr std::size_t kOutputEventAt = 0x28;
constexpr std::uint64_t kTestEventWord = 0x1800;   // event+0x18
constexpr std::uint64_t kTestEventWord2 = 0x2800;  // event+0x28
constexpr std::uint64_t kTestEventData = 0x3000;   // event+0x30
constexpr std::size_t kEventWordCount = 8;
constexpr std::size_t kEventThreadWordIndex = 3;
constexpr std::size_t kEventThreadWord2Index = 5;
constexpr std::size_t kEventDataIndex = 6;
constexpr std::size_t kFirstLine = 0;
constexpr std::size_t kSecondLine = 1;
constexpr std::size_t kBlazarLine = ac::kLineCount - 1;
// The stock immediate of the handler's second check (0x4B8B: movabs rax, evt_vo_hra_equip_ability_sensor): not one of the lines.
constexpr std::uint64_t kAbilitySensor = 0xFAB7910180661E12ULL;
constexpr std::uint32_t kOtherNodeEvent = 0xB25704D7u;  // one of the nineteen other node events (the node at 0x3b60)
constexpr std::uint32_t kSentinelOverride = 0x4242u;
constexpr std::uint32_t kUntouchedOverride = 0x1234u;
constexpr std::uint64_t kOtherKey = 0x41d2c22b1f2d130cULL;
constexpr std::uint32_t kStockQueryAnswer = 1;
constexpr std::uint64_t kStockReadResult = 7;
// A shadow's one record: the bank or another resource, tagged with a label index.
constexpr std::uint32_t kPostersLabelIndex = 0;  // labels[0] is lobby_posters, labels[1] is combat_content
constexpr std::uint32_t kCombatLabelIndex = 1;
constexpr std::uint64_t kOtherRecordType = 0x1111;
constexpr std::uint64_t kOtherRecordName = 0x2222;
constexpr std::uint32_t kTestRecordSize = 16;
constexpr std::uint32_t kTestChunkBytes = 64;
constexpr std::int64_t kTestPackageHandle = 0;
constexpr bool kBootSet = true;
constexpr bool kFetchedSet = false;

// What the fake hook table and the free listener record (one variable per fact; no two fakes share one).
struct FakeHookTable {
  int register_hook_calls = 0;
  std::vector<nevr_script_hooks::Hook> rows;
  std::vector<std::uint64_t> free_listener_scripts;
  nevr_script_hooks::FreeListener free_listener = nullptr;
};
FakeHookTable g_table;
std::vector<std::string> g_logged;

int Count(const std::string& needle) {
  int n = 0;
  for (const std::string& line : g_logged) n += line.find(needle) != std::string::npos ? 1 : 0;
  return n;
}

}  // namespace

// The PC build's script hook table, as the binding calls it. The binding installs through the Hook overload only.
namespace nevr_script_hooks {
void Register(const Hook* rows, std::size_t count) {
  g_table.register_hook_calls += 1;
  g_table.rows.assign(rows, rows + count);
}
void AddFreeListener(std::uint64_t script, FreeListener listener) {
  g_table.free_listener_scripts.push_back(script);
  g_table.free_listener = listener;
}
void* LoadedBase(std::uint64_t) { return nullptr; }
}  // namespace nevr_script_hooks

// The PC build's Log(): the line is kept so the deferral and registration lines can be counted.
VOID Log(EchoVR::LogLevel, const CHAR* format, ...) {
  char buffer[kLogBufferSize];
  va_list args;
  va_start(args, format);
  std::vsnprintf(buffer, sizeof buffer, format, args);
  va_end(args);
  g_logged.emplace_back(buffer);
}

namespace {

// Every test starts from a binding that has registered nothing, said nothing and holds no override.
void ResetBinding() {
  g_table = FakeHookTable{};
  g_logged.clear();
  bann::g_registered = false;
  bann::g_deferred = false;
  bann::g_override.store(0);
  bann::g_handler = nullptr;
  bann::g_query = nullptr;
  bann::g_read = nullptr;
}

// The fake thread start: records its call and returns a node entry whose +8 points at a data slot.
struct FakeStart {
  int calls = 0;
  std::uint32_t node = 0;
  void* script = nullptr;
  std::uint64_t data_slot = 0;
  std::array<std::uint8_t, kEntrySize> entry{};
  void Reset() {
    calls = 0;
    node = 0;
    script = nullptr;
    data_slot = 0;
    entry.fill(0);
    const std::uintptr_t slot = reinterpret_cast<std::uintptr_t>(&data_slot);
    std::memcpy(entry.data() + kEntryDataSlotAt, &slot, sizeof slot);
  }
};
FakeStart g_start;

std::uint8_t* FakeStartFn(void* script, std::uint32_t node) {
  ++g_start.calls;
  g_start.node = node;
  g_start.script = script;
  return g_start.entry.data();
}

// The fake script: its counters pointer at kScriptCountersAt, the counters are kCounterCount dwords.
struct FakeScript {
  std::array<std::uint8_t, kScriptSize> script{};
  std::array<std::int32_t, kCounterCount> counters{};
  FakeScript() {
    const std::uintptr_t c = reinterpret_cast<std::uintptr_t>(counters.data());
    std::memcpy(script.data() + kScriptCountersAt, &c, sizeof c);
  }
  void* ptr() { return script.data(); }
};

std::array<std::uint64_t, kEventWordCount> MakeEvent(std::uint64_t symbol) {
  std::array<std::uint64_t, kEventWordCount> e{};
  e[0] = symbol;
  e[kEventThreadWordIndex] = kTestEventWord;
  e[kEventThreadWord2Index] = kTestEventWord2;
  e[kEventDataIndex] = kTestEventData;
  return e;
}

template <typename T>
T ReadAt(const std::uint8_t* at) {
  T v{};
  std::memcpy(&v, at, sizeof v);
  return v;
}

// The stock functions the detours call through: they record what they were given.
struct StockRecord {
  int handler_calls = 0;
  std::uint64_t handler_event = 0;
  int query_calls = 0;
  std::array<const void*, ac::kGameEventCount> game{};
  std::array<std::uint8_t, ac::kGameEventCount> marks{};
  int read_calls = 0;
  std::uint32_t read_event = 0;
};
StockRecord g_stock;

void StockHandlerFn(void* /*script*/, const std::uint64_t* event) {
  ++g_stock.handler_calls;
  g_stock.handler_event = event[0];
}

std::uint32_t StockQueryFn(std::uint64_t /*key*/, const void** table, std::uint32_t* count) {
  ++g_stock.query_calls;
  for (std::size_t i = 0; i < g_stock.game.size(); ++i) g_stock.game[i] = &g_stock.marks[i];
  *table = g_stock.game.data();
  *count = static_cast<std::uint32_t>(ac::kGameEventCount);
  return kStockQueryAnswer;
}

std::uint64_t StockReadFn(std::uint8_t* output, void* /*node*/) {
  ++g_stock.read_calls;
  g_stock.read_event = ReadAt<std::uint32_t>(output + kOutputEventAt);
  return kStockReadResult;
}

// The detours bound to the fakes, as the table binds them to the trampolines.
void BindFakes() {
  g_stock = StockRecord{};
  g_start.Reset();
  bann::g_handler = &StockHandlerFn;
  bann::g_query = &StockQueryFn;
  bann::g_read = &StockReadFn;
  bann::g_start = &FakeStartFn;
}

// The label names a published set carries, and a shadow whose one record is the bank (tagged with `user`) or another resource.
const std::vector<std::string> kLabels = {"lobby_posters", ac::kRecordsLabel};

std::unique_ptr<nevr_shadow::Shadow> MakeShadow(bool bank, std::uint32_t user) {
  nevr_shadow::Input input;
  nevr_shadow::Record rec;
  rec.type = bank ? ac::kBankType : kOtherRecordType;
  rec.name = bank ? ac::kBankName : kOtherRecordName;
  rec.size = kTestRecordSize;
  rec.user = user;
  input.records.push_back(rec);
  nevr_shadow::Chunk chunk;
  chunk.decompressed = kTestChunkBytes;
  input.chunks.push_back(chunk);
  input.handles.push_back(kTestPackageHandle);
  std::unique_ptr<nevr_shadow::Shadow> shadow;
  EXPECT_EQ(nevr_shadow::Shadow::Build(input, &shadow), nevr_shadow::Status::kOk);
  return shadow;
}

TEST(AnnouncerBinding, RegisterInstallsTheThreeStockRows) {
  ResetBinding();
  bann::Register();
  ASSERT_EQ(g_table.register_hook_calls, 1);
  ASSERT_EQ(g_table.rows.size(), kRowCount);

  const auto& handler = g_table.rows[kHandlerRow];
  const auto& query = g_table.rows[kQueryRow];
  const auto& read = g_table.rows[kReadRow];

  EXPECT_EQ(handler.script, kStockScript) << "the handler row's script";
  EXPECT_EQ(handler.rva, kStockHandlerRva) << "the handler row's RVA";
  ASSERT_EQ(handler.expected_len, sizeof kStockHandlerBytes) << "the handler row's pin length";
  EXPECT_EQ(std::memcmp(handler.expected, kStockHandlerBytes, handler.expected_len), 0) << "the handler row's pin bytes";

  EXPECT_EQ(query.script, kStockScript) << "the query row's script";
  EXPECT_EQ(query.rva, kStockQueryRva) << "the query row's RVA";
  ASSERT_EQ(query.expected_len, sizeof kStockQueryBytes) << "the query row's pin length";
  EXPECT_EQ(std::memcmp(query.expected, kStockQueryBytes, query.expected_len), 0) << "the query row's pin bytes";

  EXPECT_EQ(read.script, kStockScript) << "the read row's script";
  EXPECT_EQ(read.rva, kStockReadRva) << "the read row's RVA";
  ASSERT_EQ(read.expected_len, sizeof kStockReadBytes) << "the read row's pin length";
  EXPECT_EQ(std::memcmp(read.expected, kStockReadBytes, read.expected_len), 0) << "the read row's pin bytes";

  EXPECT_EQ(Count("announcer callouts registered script=7c10e713aec2f12b hooks=3 lines=7"), 1);
}

TEST(AnnouncerBinding, EachRowBindsItsOwnDetourToItsOwnOriginal) {
  ResetBinding();
  bann::Register();
  ASSERT_EQ(g_table.rows.size(), kRowCount);
  EXPECT_EQ(g_table.rows[kHandlerRow].detour, reinterpret_cast<void*>(&bann::HandlerDetour));
  EXPECT_EQ(g_table.rows[kHandlerRow].original, reinterpret_cast<void**>(&bann::g_handler));
  EXPECT_EQ(g_table.rows[kQueryRow].detour, reinterpret_cast<void*>(&bann::QueryDetour));
  EXPECT_EQ(g_table.rows[kQueryRow].original, reinterpret_cast<void**>(&bann::g_query));
  EXPECT_EQ(g_table.rows[kReadRow].detour, reinterpret_cast<void*>(&bann::ReadDetour));
  EXPECT_EQ(g_table.rows[kReadRow].original, reinterpret_cast<void**>(&bann::g_read));
  for (std::size_t i = 0; i < kRowCount; ++i) EXPECT_NE(g_table.rows[i].name, nullptr) << "row " << i;
}

TEST(AnnouncerBinding, FreeListenerIsRegisteredForTheSameScriptAndClearsTheOverride) {
  ResetBinding();
  bann::Register();
  ASSERT_EQ(g_table.free_listener_scripts.size(), 1u);
  EXPECT_EQ(g_table.free_listener_scripts[0], kStockScript);
  ASSERT_NE(g_table.free_listener, nullptr);
  bann::g_override.store(kSentinelOverride);
  g_table.free_listener(kStockScript);
  EXPECT_EQ(bann::g_override.load(), 0u) << "an unplayed override does not outlive the script";
}

TEST(AnnouncerBinding, RegisterInstallsOnlyOnce) {
  ResetBinding();
  bann::Register();
  bann::Register();
  EXPECT_EQ(g_table.register_hook_calls, 1) << "a second call installs nothing";
  EXPECT_EQ(Count("announcer callouts registered"), 1);
}

TEST(AnnouncerBinding, ThePulsarNodeAndCounterAreTheStockListeners) {
  EXPECT_EQ(bann::kPulsarNode, kStockPulsarNode);
  EXPECT_EQ(bann::kPulsarCounter, kStockPulsarCounterAt);
}

TEST(AnnouncerBindingHandler, AnIdleLineStartsPulsarWithTheLineAsTheOverride) {
  ResetBinding();
  BindFakes();
  FakeScript s;
  auto e = MakeEvent(ac::kLines[kFirstLine].game_event);
  bann::HandlerDetour(s.ptr(), e.data());
  EXPECT_EQ(g_stock.handler_calls, 0) << "a line is taken: the stock listeners do not run";
  EXPECT_EQ(g_start.calls, 1);
  EXPECT_EQ(g_start.node, kStockPulsarNode);
  EXPECT_EQ(g_start.script, s.ptr());
  EXPECT_EQ(bann::g_override.load(), ac::kLines[kFirstLine].wwise);
  // the thread data the stock listener writes: *(node+8) <- event+0x30, node+0x50 <- event+0x18, node+0x58 <- event+0x28
  EXPECT_EQ(g_start.data_slot, kTestEventData);
  EXPECT_EQ(ReadAt<std::uint64_t>(g_start.entry.data() + kEntryWordAt), kTestEventWord);
  EXPECT_EQ(ReadAt<std::uint64_t>(g_start.entry.data() + kEntryWord2At), kTestEventWord2);
  // the PULSAR busy counter goes up by one, and the node's +0x70 points at it
  EXPECT_EQ(s.counters[kCounterIndex], 1);
  EXPECT_EQ(ReadAt<std::uint64_t>(g_start.entry.data() + kEntryCounterAddrAt),
            reinterpret_cast<std::uintptr_t>(&s.counters[kCounterIndex]));
}

TEST(AnnouncerBindingHandler, EveryLineStartsPulsarWithItsOwnOverride) {
  for (std::size_t i = 0; i < ac::kLineCount; ++i) {
    ResetBinding();
    BindFakes();
    FakeScript s;
    auto e = MakeEvent(ac::kLines[i].game_event);
    bann::HandlerDetour(s.ptr(), e.data());
    EXPECT_EQ(bann::g_override.load(), ac::kLines[i].wwise) << ac::kLines[i].name;
    EXPECT_EQ(g_start.calls, 1) << ac::kLines[i].name;
    EXPECT_EQ(g_stock.handler_calls, 0) << ac::kLines[i].name;
  }
}

TEST(AnnouncerBindingHandler, ABusyPulsarTakesTheEventAndStartsNothing) {
  ResetBinding();
  BindFakes();
  FakeScript s;
  s.counters[kCounterIndex] = ac::kBusy;
  bann::g_override.store(kUntouchedOverride);
  auto e = MakeEvent(ac::kLines[kBlazarLine].game_event);
  bann::HandlerDetour(s.ptr(), e.data());
  EXPECT_EQ(g_start.calls, 0);
  EXPECT_EQ(g_stock.handler_calls, 0) << "blazar is taken: the stock chain listener does not run";
  EXPECT_EQ(bann::g_override.load(), kUntouchedOverride);
  EXPECT_EQ(s.counters[kCounterIndex], ac::kBusy);
}

TEST(AnnouncerBindingHandler, AnotherEventGoesToTheStockHandlerOnce) {
  ResetBinding();
  BindFakes();
  FakeScript s;
  bann::g_override.store(kUntouchedOverride);
  auto e = MakeEvent(kAbilitySensor);
  bann::HandlerDetour(s.ptr(), e.data());
  EXPECT_EQ(g_stock.handler_calls, 1);
  EXPECT_EQ(g_stock.handler_event, kAbilitySensor);
  EXPECT_EQ(g_start.calls, 0);
  EXPECT_EQ(bann::g_override.load(), kUntouchedOverride);
  EXPECT_EQ(s.counters[kCounterIndex], 0);
}

TEST(AnnouncerBindingQuery, TheEventsKeyGetsOurSixNamesAfterTheGamesTwenty) {
  ResetBinding();
  BindFakes();
  const void* table = nullptr;
  std::uint32_t count = 0;
  EXPECT_EQ(bann::QueryDetour(ac::kEventsKey, &table, &count), kStockQueryAnswer);
  EXPECT_EQ(g_stock.query_calls, 1);
  EXPECT_EQ(count, ac::kTableSize);
  ASSERT_EQ(table, static_cast<const void*>(bann::g_scratch));
  for (std::size_t i = 0; i < ac::kGameEventCount; ++i) EXPECT_EQ(bann::g_scratch[i], g_stock.game[i]) << "game name " << i;
  for (std::size_t i = 0; i < ac::kAddedNames; ++i) {
    EXPECT_EQ(std::string(static_cast<const char*>(bann::g_scratch[ac::kGameEventCount + i])), ac::kLines[i].game_name);
  }
}

TEST(AnnouncerBindingQuery, AnotherKeyLeavesTheGamesTable) {
  ResetBinding();
  BindFakes();
  const void* table = nullptr;
  std::uint32_t count = 0;
  bann::QueryDetour(kOtherKey, &table, &count);
  EXPECT_EQ(g_stock.query_calls, 1);
  EXPECT_EQ(table, static_cast<const void*>(g_stock.game.data()));
  EXPECT_EQ(count, ac::kGameEventCount);
}

TEST(AnnouncerBindingRead, PulsarIsSubstitutedBeforeTheStockReadSeesItAndTheOverrideIsTakenOnce) {
  ResetBinding();
  BindFakes();
  std::array<std::uint8_t, kOutputSize> out{};
  std::memcpy(out.data() + kOutputEventAt, &ac::kPulsarEvent, sizeof ac::kPulsarEvent);
  bann::g_override.store(kSentinelOverride);
  EXPECT_EQ(bann::ReadDetour(out.data(), nullptr), kStockReadResult);
  EXPECT_EQ(g_stock.read_calls, 1);
  EXPECT_EQ(g_stock.read_event, kSentinelOverride);
  EXPECT_EQ(bann::g_override.load(), 0u);
  // the next PULSAR read plays PULSAR's own event
  std::memcpy(out.data() + kOutputEventAt, &ac::kPulsarEvent, sizeof ac::kPulsarEvent);
  bann::ReadDetour(out.data(), nullptr);
  EXPECT_EQ(g_stock.read_event, ac::kPulsarEvent);
}

TEST(AnnouncerBindingRead, EveryOtherNodeEventReachesTheStockReadUntouched) {
  ResetBinding();
  BindFakes();
  std::array<std::uint8_t, kOutputSize> out{};
  std::memcpy(out.data() + kOutputEventAt, &kOtherNodeEvent, sizeof kOtherNodeEvent);
  bann::g_override.store(kSentinelOverride);
  bann::ReadDetour(out.data(), nullptr);
  EXPECT_EQ(g_stock.read_event, kOtherNodeEvent);
  EXPECT_EQ(bann::g_override.load(), kSentinelOverride) << "the override waits for PULSAR's read";
}

TEST(AnnouncerBindingGate, OnlyTheBankRecordUnderTheRecordsLabelCounts) {
  EXPECT_TRUE(bann::HoldsBank(MakeShadow(true, kCombatLabelIndex).get(), kLabels));
  EXPECT_FALSE(bann::HoldsBank(MakeShadow(false, kCombatLabelIndex).get(), kLabels)) << "another record";
  EXPECT_FALSE(bann::HoldsBank(MakeShadow(true, kPostersLabelIndex).get(), kLabels)) << "the bank under another label";
  EXPECT_FALSE(bann::HoldsBank(MakeShadow(true, kCombatLabelIndex).get(), {})) << "a tag with no label name";
  EXPECT_FALSE(bann::HoldsBank(nullptr, kLabels));
}

TEST(AnnouncerBindingGate, ASetWithoutTheBankRegistersNothing) {
  ResetBinding();
  auto shadow = MakeShadow(false, kCombatLabelIndex);
  bann::OnPublished(shadow.get(), kLabels, kBootSet);
  EXPECT_EQ(g_table.register_hook_calls, 0);
  EXPECT_FALSE(bann::g_deferred.load());
  EXPECT_TRUE(g_logged.empty());
}

TEST(AnnouncerBindingGate, TheBankInTheBootSetRegistersAndALaterFetchedSetSaysNothing) {
  ResetBinding();
  auto shadow = MakeShadow(true, kCombatLabelIndex);
  bann::OnPublished(shadow.get(), kLabels, kBootSet);
  EXPECT_EQ(g_table.register_hook_calls, 1);
  bann::OnPublished(shadow.get(), kLabels, kFetchedSet);
  EXPECT_EQ(g_table.register_hook_calls, 1);
  EXPECT_FALSE(bann::g_deferred.load());
  EXPECT_EQ(Count("announcer callouts deferred"), 0);
}

TEST(AnnouncerBindingGate, TheBankOnlyInAFetchedSetRegistersNothingAndSaysSoOnce) {
  ResetBinding();
  auto shadow = MakeShadow(true, kCombatLabelIndex);
  bann::OnPublished(shadow.get(), kLabels, kFetchedSet);
  bann::OnPublished(shadow.get(), kLabels, kFetchedSet);
  EXPECT_EQ(g_table.register_hook_calls, 0);
  EXPECT_TRUE(bann::g_deferred.load());
  EXPECT_EQ(Count("announcer callouts deferred reason=bank_arrived_after_boot bank=03f1464db1fe49b5"), 1)
      << "one line, not one a set";
  EXPECT_EQ(Count("start at the next launch"), 1);
}

}  // namespace
