// PC binding of the announcer callouts (#2242). The decisions are in combat/announcer/announcer_callouts_rules.h; this file holds what
// only the PC build supplies: the thread start the handler calls, the stock functions the three rows return, the override the handler
// and the read share, the stock pins, the three rows, and the seam the CDN calls with each content set it publishes (OnPublished,
// called from src/runtime/lifecycle/cdn_start.cpp).
//
// Ported from he_is_the_cat's fix_vo.py patch() (heisthecat31/EchoCombat, read as text at 82ad7ba). fix_vo.py patches the script's
// bytes; this binding reaches the same three places through entry hooks in the script hook table, so no byte of the script is written
// by hand (script_hooks.h checks each pin before anything is installed).
//
// When an item is equipped, the equip script fires the event CSymbol64("evt_vo_hra_equip_<kind>_<gear>"). The announcer script
// (7c10e713aec2f12b) has a listener for twenty of those events. Each starts the PULSAR thread (node 0x72657a17), which plays the
// line's Wwise event from its own play node. Six lines have no listener of their own: translocator, dot field, drone, umbral veil,
// overcharge and point. The seventh, blazar, is the stock chain listener (its event is listed by the game, its node 0x9b7c22fb, busy
// count at +0x20, and the script writes Wwise 0x5e486409, the id of vo_hra_gun_equip_blazar, at 0x1800040db; that write is not
// traced to the chain node). This binding routes blazar to PULSAR instead, as fix_vo.py does: its handler returns before the stock
// listeners, "so chain's own listener does not also run" (fix_vo.py, patch()'s docstring). The stock chain path is therefore not
// taken for a blazar event.
//
// The pieces of the stock script the rows use:
//
//  * The event handler, FUN_180004b30 (.pdata 0x4b30..0x51d2). Before the stock listeners run, each of the seven events is checked.
//    A match stops there: when the PULSAR node is idle (its busy counter at the script's counters +0x0c is below 1), the line's
//    Wwise event becomes the override and the PULSAR thread starts with the thread data its own listener writes; when PULSAR is busy
//    the event is taken and nothing starts. Any other event goes to the stock handler.
//  * The event-list query at 0x3230 (a leaf, no .pdata). The game's key (0x41d2c22b1f2d130d) gets its 20-entry name table; the row
//    returns that table followed by six names of ours (blazar's name is in the game's list already).
//  * read_sound_cc_context, 0x17E0 (.pdata 0x17e0..0x196f): the script calls it from twenty sites, one after each of its twenty Wwise
//    event writes (the PULSAR node's is at 0x180003b32; which node each site belongs to is not traced), with the node's Wwise event in
//    the output state at +0x28. The PULSAR node's event is 0x18A0F124. When the override is set, that event becomes the override and
//    the override is cleared, as fix_vo.py does at PULSAR's play node. The nineteen other node events, and PULSAR's with no override,
//    reach the stock read unchanged.
//
// The stock release of a node thread (release_node_entry, 0x5fd0) decrements the busy counter at node+0x70, which the handler points
// at PULSAR's counter, so a thread that ends releases the counter whatever it played. execute_node_block (0x2bf0) runs the node
// dispatcher (0x32a0) for each of the script's twenty thread slots and releases the slot unless the node function returned -1. The
// PULSAR node (0x3a70, its dispatch from 0x32a0 not traced) writes the Wwise event at rbp-0x11, the output state's +0x28, and calls
// read_sound_cc_context; that returns the engine callback's result (the call through [0xA0E8] with (node, 0)). The script never looks
// the Wwise id up, so whether a thread playing an id with no sound object returns -1 is the engine callback's, not the script's: the
// disassembly of the script does not show that an unknown id completes the thread. The rows therefore register only where the id's
// record is mounted (OnPublished, below), and the stock chain listener for blazar is replaced by PULSAR's path only then; with the
// record absent the stock chain path runs as before.
//
// Sources of the stock facts above: the full disassembly of the shipped script (llvm-objdump -d -M intel of
// bin/win10/scripts/7c10e713aec2f12b.dll, read only, sha256 952fa974...318fe), cited for every function body. The per-function export
// of the script is mostly empty (the handler, the query and the PULSAR node have none), so the bodies come from the full disassembly.
// The three pins are that disassembly's bytes. The node dispatcher (0x32a0) does not show which function runs for node 0x72657a17 or
// 0x9b7c22fb, so the PULSAR node's dispatch and the chain node's write (0x1800040db) are not traced to those node ids. The handler's
// twenty stock event checks are pinned by src/runtime/tests/test_announcer_stock_listeners.cpp.
//
// The gate: the rows register only where the game holds the patched sound bank when it reads its sound resources. The bank record
// (rules::kBankType, rules::kBankName under the rules::kRecordsLabel label) must be in the set the CDN published at the boot mount,
// which is built from the store before the game reads its resources (Shadow::Find, tagged with the label's index). A label that
// mounted without that record does not count, and a set that first carries the bank from the mid-run fetch registers nothing this run:
// the game has already read the stock bank, so the callouts start at the next launch (one Info line says so). A dedicated server never
// feeds its sets here (cdn_start.cpp KeepServerSet), so it never registers these rows; it plays no announcer audio. Until the rows
// register, the stock announcer runs unchanged. The override is cleared when the announcer script is freed.
//
// KNOWN-WRONG #2789: the Quest has no announcer callouts (announcer_callouts_rules.h).

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "combat/announcer/announcer_callouts_rules.h"
#include "core/logging.h"
#include "core/resource_shadow.h"
#include "runtime/hook/script_hooks.h"

namespace nevr_combat::binding_announcer_callouts {
namespace rules = nevr_combat::announcer_callouts;

// The stock script and its entries (the pins are checked against the stock bytes before anything is installed).
constexpr std::uint64_t kScript = 0x7c10e713aec2f12bULL;
constexpr std::uint32_t kHandlerRva = 0x4B30;      // FUN_180004b30: the event handler
constexpr std::uint32_t kStartThreadRva = 0x5BC0;  // init_node_entry (.pdata 0x5bc0..0x5d26): (script, node)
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

// The stock thread start, init_node_entry, in the loaded script.
std::uint8_t* StartThread(void* script, std::uint32_t node) {
  auto* base = static_cast<std::uint8_t*>(nevr_script_hooks::LoadedBase(kScript));
  return reinterpret_cast<StartRawFn>(base + kStartThreadRva)(script, node);
}

StockHandler g_handler = nullptr;
StockQuery g_query = nullptr;
StockRead g_read = nullptr;
// The thread start the handler calls: StartThread in the game; the binding's test points it at a fake start.
StartRawFn g_start = &StartThread;
std::atomic_bool g_registered{false};
// Whether the deferred-to-next-launch line has been written (once a process).
std::atomic_bool g_deferred{false};
// The Wwise event PULSAR plays next, 0 for none. Written by the handler and read by the read, which the script runs on its own
// threads; the exchange in the read takes it once.
std::atomic<std::uint32_t> g_override{0};
// The table the query answers with: the game's names, then ours. Rewritten by each answer with the same content.
const void* g_scratch[rules::kTableSize] = {};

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
      std::uint8_t* node = g_start(script, kPulsarNode);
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

/// Installs the three rows through the script hook table, and the free listener that clears the override. Once.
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

/// Whether a published set holds the bank record, tagged with the records label (`labels` is the set's label names, indexed by the
/// record's user tag).
bool HoldsBank(const nevr_shadow::Shadow* shadow, const std::vector<std::string>& labels) {
  if (shadow == nullptr) return false;
  nevr_shadow::Found found;
  std::uint32_t user = 0;
  if (!shadow->Find(rules::kBankType, rules::kBankName, &found, &user)) return false;
  return rules::BankUnderRecordsLabel(user, labels);
}

/// The seam the CDN calls with each set it publishes on a client (cdn_start.cpp PublishSet). `boot` is true for the set the boot
/// mount published, before the game reads its resources. Registers the rows when a boot set holds the bank; a later set that first
/// holds it registers nothing and logs once that the callouts start at the next launch; a set without it does nothing.
void OnPublished(const nevr_shadow::Shadow* shadow, const std::vector<std::string>& labels, bool boot) {
  switch (rules::DecidePublished(HoldsBank(shadow, labels), boot, g_registered.load(), g_deferred.load())) {
    case rules::PublishAction::kNothing:
      return;
    case rules::PublishAction::kRegister:
      Register();
      return;
    case rules::PublishAction::kDefer:
      if (g_deferred.exchange(true)) return;  // a second set racing the first says nothing
      Log(EchoVR::LogLevel::Info,
          "[NEVR.COMBAT] announcer callouts deferred reason=bank_arrived_after_boot bank=%016llx (the game read its sound bank "
          "before the fetch brought the patched one; the callouts start at the next launch)",
          static_cast<unsigned long long>(rules::kBankName));
      return;
  }
}

}  // namespace nevr_combat::binding_announcer_callouts
