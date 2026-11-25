// equip_init_rules.h: the decisions of the EquipInit observer (seam S52), with no game memory and no hook manager.
// The pins are equip_init_targets.h; the platform half that installs the detour and reads game memory is equip_init.h.
// Ported from he_is_the_cat's plugin/veilnet.cpp (heisthecat31/EchoCombat, branch nevr-pack, c3ff4b54), as the runtime
// carries it in src/runtime/combat/veilnet.cpp: HookedEquipInit, LocalEntry and the local test of FilterSlot, re-expressed
// from a read, not copied.
//
// Two decisions:
//   * The EquipInit observer (ObserveCall): call the original, then read this machine's player index from the component and
//     hand the combat core one fact. A null component is never read through.
//   * The slot-setter filter's local test (IsLocalSlotSet): a slot setter's call (patch/equipment_refire.h runs the filter)
//     is this machine's own pick when it runs on the equipment system the observer saw fill the local player
//     (AfterInit keeps it) and its handle is that player's index.
//
// The Rule 6 lines are the words a hook install logs (docs/standards/logging.md, Rule 6 and Category G): a refused install
// names its expected and actual bytes, the first byte that differs and the consequence in words; an applied install names
// its VA and RVA. The tag is [NEVR.COMBAT] (its row in logging.md); the module field is the component's name, equip_init.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <string>

#include "combat/equipment/equip_init_targets.h"

namespace nevr_combat_equipment::equip_init {

// What CheckPrologue reports when every pinned byte matches: no first difference.
inline constexpr std::size_t kNoDifference = kEquipInitPrologueSize;

// Hex text: two lowercase digits per byte, nibble by nibble.
inline constexpr char kHexDigits[] = "0123456789abcdef";
inline constexpr std::size_t kHexDigitsPerByte = 2;
inline constexpr std::size_t kBitsPerNibble = 4;
inline constexpr std::uint8_t kNibbleMask = 0xF;

// The index is a 16-bit field of the record: only its low word names a player (veilnet.cpp masks with 0xffff).
inline constexpr std::uint32_t kIndexMask = 0xFFFF;

// The buffer for one 64-bit hex field of a log line ("0x" plus at most 16 digits).
inline constexpr std::size_t kHexBufferSize = 32;

// The log line's module field and the hook's name (HookGuard's name for the detour).
inline constexpr const char* kModule = "equip_init";
inline constexpr const char* kHookName = "EquipInit";

// What the player's run loses when the hook is not installed (Category G).
inline constexpr const char* kRefusedConsequence = "combat does not see equipment init on this run";

using Prologue = std::array<std::uint8_t, kEquipInitPrologueSize>;

struct PrologueVerdict {
  bool matched;
  std::size_t firstDifference;  // the first pinned byte that differs, or kNoDifference
};

// The check a hook makes before it writes anything (AGENTS.md "Binary patches require prologue validation").
inline PrologueVerdict CheckPrologue(const Prologue& actual) {
  for (std::size_t i = 0; i < kEquipInitPrologueSize; ++i) {
    if (actual[i] != kEquipInitPrologue[i]) return {false, i};
  }
  return {true, kNoDifference};
}

template <std::size_t N>
std::string HexBytes(const std::array<std::uint8_t, N>& bytes) {
  std::string out;
  out.reserve(N * kHexDigitsPerByte);
  for (std::size_t i = 0; i < N; ++i) {
    out.push_back(kHexDigits[(bytes[i] >> kBitsPerNibble) & kNibbleMask]);
    out.push_back(kHexDigits[bytes[i] & kNibbleMask]);
  }
  return out;
}

inline std::string Hex64(std::uint64_t value) {
  char buffer[kHexBufferSize];
  std::snprintf(buffer, sizeof buffer, "0x%llx", static_cast<unsigned long long>(value));
  return std::string(buffer);
}

// The fields every install line starts with: the tag, the event, the module, the hook, and where it is.
inline std::string Head(const char* event, std::uint64_t va) {
  return std::string("[NEVR.COMBAT] ") + event + " module=" + kModule + " name=" + kHookName + " va=" + Hex64(va) +
         " rva=" + Hex64(kEquipInitRva);
}

// The one Warning a refused install writes when the bytes are not the pinned ones (Rule 6). `va` is where the check read.
inline std::string RefusedLine(std::uint64_t va, const Prologue& actual, const PrologueVerdict& verdict) {
  return Head("hook refused", va) + " expected=" + HexBytes(kEquipInitPrologue) + " actual=" + HexBytes(actual) +
         " first_difference=" + std::to_string(verdict.firstDifference) + " reason=prologue_mismatch consequence=\"" +
         kRefusedConsequence + "\"";
}

// The Warning a refused install writes when the bytes matched but the install did not go ahead: `reason` is `overlap` (the
// runtime already hooked or wrote these bytes) or `detour_failed` (the hook manager refused; `status` is its stage).
inline std::string RefusedLine(std::uint64_t va, const char* reason, const char* status) {
  std::string line = Head("hook refused", va) + " reason=" + reason;
  if (status != nullptr) line += std::string(" status=") + status;
  return line + " consequence=\"" + kRefusedConsequence + "\"";
}

// The Info an applied install writes.
inline std::string AppliedLine(std::uint64_t va) { return Head("hook applied", va); }

// One call's arguments, as the game passes them (undefined8, undefined8, undefined8, longlong *, undefined4).
struct Args {
  std::uint64_t cs;
  std::uint64_t entry;
  std::uint64_t data;
  std::uint64_t* ref;
  std::uint32_t index;
};

// The fact the combat core gets for each call: the component, the index the call was given, the original's result and
// whether the call filled this machine's own player.
struct Fact {
  std::uint64_t cs;
  std::uint32_t index;
  std::uint64_t result;
  bool localPlayer;
};

// noexcept: the sink runs inside the detour, on the game's thread, and nothing may unwind out of it.
using FactSink = void (*)(const Fact&) noexcept;

// The local player's test, after the original ran. The record's index is read from cs + kEquipInitLocalIndexOffset by the
// caller; a record that holds kNoPlayerIndex has no local player, and otherwise both values are compared in their low word.
inline bool IsLocalPlayer(std::uint32_t recordIndex, std::uint32_t index) {
  const std::uint32_t own = recordIndex & kIndexMask;
  if (own == kNoPlayerIndex) return false;
  return own == (index & kIndexMask);
}

// The observer's body: call the original first, read the record's index after it returns, hand one fact to the sink, and
// return the original's result unchanged. A null component (veilnet.cpp's LocalEntry refuses it too) is not read: its fact
// says no local player. A null sink is allowed: nothing is handed and the result still comes back.
template <typename Original, typename ReadRecordIndex>
std::uint64_t ObserveCall(const Args& args, Original&& original, ReadRecordIndex&& readRecordIndex, FactSink sink) {
  const std::uint64_t result = original(args);
  const bool local = args.cs != 0 && IsLocalPlayer(readRecordIndex(args.cs), args.index);
  if (sink != nullptr) {
    const Fact fact{args.cs, args.index, result, local};
    sink(fact);
  }
  return result;
}

// The equipment system the local player's record is in, as the observer last saw it (veilnet.cpp's g_equip_cs). Zero: none
// seen yet.
struct LocalEquipment {
  std::uint64_t cs = 0;
};

// After one observed call: a call that filled this machine's own player names the system; any other call keeps the last one.
inline LocalEquipment AfterInit(LocalEquipment state, const Fact& fact) {
  if (fact.localPlayer) state.cs = fact.cs;
  return state;
}

// The slot-setter filter's local test: a setter called on `component` with `handle` sets this machine's own pick when the
// component is the system AfterInit kept and the handle is the player index the component holds now. A null component, or
// one that is not the kept system, is not read. A record with no player is nobody's pick.
template <typename ReadRecordIndex>
bool IsLocalSlotSet(const LocalEquipment& state, std::uint64_t component, std::uint32_t handle, ReadRecordIndex&& read) {
  if (component == 0 || component != state.cs) return false;
  return IsLocalPlayer(read(component), handle);
}

// The record of a player index (the locator, relayed from nevr-pm): the u16 map at cs + kEquipCsMapOffset names a record of the
// entries at cs + kEquipCsEntriesOffset, kEquipCsEntryStride bytes each, one map entry of kEquipCsMapEntryStride bytes per player
// index. 0 when there is no record: a null component, the no-player index, or a null map or entries pointer. Only the three words
// it names are read; `read64(address)` reads a pointer, `read16(address)` a map entry.
template <typename Read64, typename Read16>
std::uint64_t RecordAddressOf(std::uint64_t cs, std::uint32_t index, Read64&& read64, Read16&& read16) {
  if (cs == 0) return 0;
  const std::uint32_t idx = index & kIndexMask;
  if (idx == kNoPlayerIndex) return 0;
  const std::uint64_t map = read64(cs + kEquipCsMapOffset);
  const std::uint64_t entries = read64(cs + kEquipCsEntriesOffset);
  if (map == 0 || entries == 0) return 0;
  const std::uint16_t record = read16(map + idx * kEquipCsMapEntryStride);
  return entries + static_cast<std::uint64_t>(record) * kEquipCsEntryStride;
}

// The selected tac mod the local player's record holds after EquipInit ran (the selection input of ADR 0051 rule 1: equipment
// state, not a log line). `recordOf(cs, index)` is the caller's lookup of the record (the binding's job); `readWord(address)`
// reads the 64-bit slot. Nothing is looked up for a call that did not fill this machine's own player, and nothing is read through
// a null record. nullopt: no selection from this call; a value is the selection, and 0 is a selection of none.
template <typename RecordOf, typename ReadWord>
std::optional<std::uint64_t> LocalTacModAfterInit(const Fact& fact, RecordOf&& recordOf, ReadWord&& readWord) {
  if (!fact.localPlayer) return std::nullopt;
  const std::uint64_t record = recordOf(fact.cs, fact.index);
  if (record == 0) return std::nullopt;
  return readWord(record + kEquipRecordTacModOffset);
}

// The selection a later slot setter makes on this machine's own player: the tac mod setter (slot kEquipTacModSlot) on the kept
// system, with the local player's handle, sets `item`. nullopt: not this machine's own tac mod pick (another slot, another system,
// another player, or no system kept yet); a value is the pick, and 0 is a clear.
template <typename ReadRecordIndex>
std::optional<std::uint64_t> LocalTacModFromSlotSet(const LocalEquipment& state, int slot, std::uint64_t component,
                                                    std::uint32_t handle, std::uint64_t item, ReadRecordIndex&& read) {
  if (slot != kEquipTacModSlot) return std::nullopt;
  if (!IsLocalSlotSet(state, component, handle, read)) return std::nullopt;
  return item;
}

// The selected tac mod, read from equipment state (brief 18, P2; ADR 0051 rule 1, ADR 0039). The player's record holds its
// tac mod in the slot at +0x20 (src/runtime/patch/equipment_refire_rules.h, kRecordValueOffset[1]), and EquipInit fills that
// slot from the client profile. The caller reads the slot after the call and passes its value here: the selection is that
// value for this machine's own record, and 0 (none) for any other record. The record's value is the only input, so the
// profile's log line, which the runtime no longer reads, cannot choose a tac mod.
inline constexpr std::size_t kRecordTacModOffset = 0x20;
inline std::uint64_t SelectionAfterInit(const Fact& fact, std::uint64_t recordTacMod) {
  return fact.localPlayer ? recordTacMod : 0;
}

}  // namespace nevr_combat_equipment::equip_init
