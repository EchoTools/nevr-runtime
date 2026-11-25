// PC binding of the announcer callouts (#2242). The decisions are in combat/announcer/announcer_callouts_rules.h; this file holds what
// only the PC build supplies: the thread start the handler calls, the stock functions the three rows return, the override the handler
// and the read share, the stock pins and the three rows.
//
// INERT: nothing calls Register() yet. The old registration (src/runtime/combat/announcer_callouts.cpp, called from cdn_start.cpp
// through its OnPublished) keeps running until the cutover removes it. Calling both would install the same three rows
// on the same entries (ADR 0039: one owner). The layouts and the rows are the ones src/runtime/combat/announcer_callouts.h states from
// the stock disassembly (7c10e713aec2f12b.dll), cited there.

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>

#include "combat/announcer/announcer_callouts_rules.h"
#include "core/logging.h"
#include "runtime/hook/script_hooks.h"

namespace binding_announcer_callouts {
namespace rules = nevr_combat::announcer_callouts;

// The stock script and its entries (the pins are checked against the stock bytes before anything is installed).
constexpr std::uint64_t kScript = 0x7c10e713aec2f12bULL;
constexpr std::uint32_t kHandlerRva = 0x4B30;      // FUN_180004b30: the event handler
constexpr std::uint32_t kStartThreadRva = 0x5BC0;  // init_node_entry: (script, node)
constexpr std::uint32_t kEventsQueryRva = 0x3230;  // the event-list query
constexpr std::uint32_t kReadContextRva = 0x17E0;  // read_sound_cc_context
constexpr std::uint32_t kPulsarNode = 0x72657A17;  // PULSAR's listener node
constexpr std::uintptr_t kPulsarCounter = 0x0C;    // the counters' dword that PULSAR's busy count lives in
constexpr std::size_t kHookRows = 3;               // the handler, the query and the read

// The stock bytes at each entry the rows replace.
constexpr std::uint8_t kHandlerPin[] = {0x48, 0x89, 0x5c, 0x24, 0x08, 0x57, 0x48, 0x83, 0xec, 0x20, 0x48, 0xb8,
                                        0x95, 0x83, 0xe7, 0xf5};
constexpr std::uint8_t kQueryPin[] = {0x48, 0xb8, 0x0d, 0x13, 0x2d, 0x1f, 0x2b, 0xc2, 0xd2, 0x41, 0x48, 0x3b,
                                      0xc8, 0x75, 0x17, 0x48, 0x8d, 0x05, 0xba, 0x6d, 0x00, 0x00, 0x48, 0x89,
                                      0x02, 0x41, 0xc7, 0x00, 0x14, 0x00, 0x00, 0x00};
constexpr std::uint8_t kReadPin[] = {0x48, 0x89, 0x5c, 0x24, 0x08, 0x57, 0x48, 0x83, 0xec, 0x20, 0x48, 0x83,
                                     0x7a, 0x18, 0x00, 0x48};

// The stock layouts the edge reads and writes.
constexpr std::uintptr_t kCountersAt = 0x68;     // the script context's pointer to the counters
constexpr std::uintptr_t kDataSlotAt = 0x08;     // the thread entry's pointer to its data slot
constexpr std::uintptr_t kThreadWordAt = 0x50;   // the thread entry's word from event+0x18
constexpr std::uintptr_t kThreadWord2At = 0x58;  // the thread entry's word from event+0x28
constexpr std::uintptr_t kCounterAddrAt = 0x70;  // the thread entry's pointer to the busy counter
constexpr std::size_t kEventSymbolIndex = 0;     // the event's CSymbol64 is its first qword
constexpr std::size_t kEventThreadWordIndex = 3;
constexpr std::size_t kEventThreadWord2Index = 5;
constexpr std::size_t kEventDataIndex = 6;       // event+0x30: the slot the thread's data pointer names
constexpr std::uintptr_t kOutputEventAt = 0x28;  // read_sound_cc_context's output state: the node's Wwise event

using StartRawFn = std::uint8_t* (*)(void* script, std::uint32_t node);
using StockHandler = void (*)(void* script, const std::uint64_t* event);
using StockQuery = std::uint32_t (*)(std::uint64_t key, const void** table, std::uint32_t* count);
using StockRead = std::uint64_t (*)(std::uint8_t* output, void* node);

StockHandler g_handler = nullptr;
StockQuery g_query = nullptr;
StockRead g_read = nullptr;
std::atomic_bool g_registered{false};
// The Wwise event PULSAR plays next, 0 for none. Written by the handler and read by the read, which the script runs on its own
// threads; the exchange in the read takes it once.
std::atomic<std::uint32_t> g_override{0};
// The table the query answers with: the game's names, then ours. Rewritten by each answer with the same content.
const void* g_scratch[rules::kTableSize] = {};

template <typename T>
T Load(const std::uint8_t* at) {
  T v{};
  std::memcpy(&v, at, sizeof v);
  return v;
}

template <typename T>
void Store(std::uint8_t* at, T v) {
  std::memcpy(at, &v, sizeof v);
}

std::uint8_t* StartThread(void* script, std::uint32_t node) {
  auto* base = static_cast<std::uint8_t*>(nevr_script_hooks::LoadedBase(kScript));
  return reinterpret_cast<StartRawFn>(base + kStartThreadRva)(script, node);
}

void HandlerDetour(void* script, const std::uint64_t* event) {
  const int line = rules::FindLine(event[kEventSymbolIndex]);
  std::int32_t* busy = nullptr;
  std::int32_t busy_count = 0;
  if (line >= 0) {
    auto* script_bytes = static_cast<std::uint8_t*>(script);
    auto* counters = Load<std::uint8_t*>(script_bytes + kCountersAt);
    busy = reinterpret_cast<std::int32_t*>(counters + kPulsarCounter);
    busy_count = *busy;
  }
  switch (rules::DecideHandle(line, busy_count)) {
    case rules::HandleAction::kNotOurs:
      g_handler(script, event);
      return;
    case rules::HandleAction::kDropPulsarBusy:
      Log(EchoVR::LogLevel::Debug, "[NEVR.COMBAT] announcer callout dropped line=%s reason=pulsar_busy",
          rules::kLines[line].name);
      return;
    case rules::HandleAction::kPlay: {
      g_override.store(rules::kLines[line].wwise, std::memory_order_relaxed);
      std::uint8_t* node = StartThread(script, kPulsarNode);
      // the thread data the stock PULSAR listener writes (FUN_180004b30's PULSAR block, in its order)
      Store(Load<std::uint8_t*>(node + kDataSlotAt), event[kEventDataIndex]);
      Store(node + kThreadWordAt, event[kEventThreadWordIndex]);
      Store(node + kThreadWord2At, event[kEventThreadWord2Index]);
      ++*busy;
      Store(node + kCounterAddrAt, reinterpret_cast<std::uintptr_t>(busy));
      return;
    }
  }
}

std::uint32_t QueryDetour(std::uint64_t key, const void** table, std::uint32_t* count) {
  const std::uint32_t answer = g_query(key, table, count);
  const std::uint32_t game_count = count != nullptr ? *count : 0;
  if (!rules::IsEventsQuery(key, answer, game_count)) return answer;
  const auto* game = static_cast<const void* const*>(*table);
  for (std::size_t i = 0; i < rules::kGameEventCount; ++i) g_scratch[i] = game[i];
  for (std::size_t i = 0; i < rules::kAddedNames; ++i) g_scratch[rules::kGameEventCount + i] = rules::AddedEventName(i);
  *table = g_scratch;
  *count = static_cast<std::uint32_t>(rules::kTableSize);
  return answer;
}

std::uint64_t ReadDetour(std::uint8_t* output, void* node) {
  if (rules::PlaysOverride(Load<std::uint32_t>(output + kOutputEventAt))) {
    const std::uint32_t taken = g_override.exchange(0, std::memory_order_relaxed);
    if (taken != 0) Store(output + kOutputEventAt, rules::ReadEvent(rules::kPulsarEvent, taken));
  }
  return g_read(output, node);
}

void OnFreed(std::uint64_t /*script*/) { g_override.store(0, std::memory_order_relaxed); }

/// Installs the three rows through the script hook table, and the free listener that clears the override. Once. Nothing calls
/// it yet (see the header note above).
void Register() {
  if (g_registered.exchange(true)) return;
  const nevr_script_hooks::Hook rows[kHookRows] = {
      {kScript, kHandlerRva, kHandlerPin, sizeof kHandlerPin, reinterpret_cast<void*>(&HandlerDetour),
       reinterpret_cast<void**>(&g_handler), "announcer callouts: event handler"},
      {kScript, kEventsQueryRva, kQueryPin, sizeof kQueryPin, reinterpret_cast<void*>(&QueryDetour),
       reinterpret_cast<void**>(&g_query), "announcer callouts: event list query"},
      {kScript, kReadContextRva, kReadPin, sizeof kReadPin, reinterpret_cast<void*>(&ReadDetour),
       reinterpret_cast<void**>(&g_read), "announcer callouts: sound context read"},
  };
  static_assert(sizeof rows / sizeof rows[0] == kHookRows);
  nevr_script_hooks::Register(rows, kHookRows);
  nevr_script_hooks::AddFreeListener(kScript, &OnFreed);
  Log(EchoVR::LogLevel::Info,
      "[NEVR.COMBAT] announcer callouts registered script=%016llx hooks=%zu lines=%zu (the gear lines with no announcer "
      "line play on PULSAR when equipped; the announcer script's rows apply from its next load)",
      static_cast<unsigned long long>(kScript), kHookRows, rules::kLineCount);
}

}  // namespace binding_announcer_callouts
