#pragma once

// The decision half of the announcer callouts (#2242). The gear lines with no announcer line play their Wwise event on PULSAR
// when they are equipped. This header holds the decisions: the line table (the seven lines, their events and Wwise ids), the
// event list the query extends, the handler's PULSAR decision, the read's override and the gate on the published content set
// (the sound bank record that must be in the boot set). It is pure: no Windows header, no game memory, no log write. The PC edge
// that binds these decisions to the stock announcer script is src/runtime/combat/bindings/announcer_callouts.cpp, whose header
// comment states the stock facts (the entries, the layouts and the pins) with their source in the script's disassembly
// (7c10e713aec2f12b.dll, sha256 952fa974...318fe).
//
// Ported from he_is_the_cat's fix_vo.py patch(), fnv1() and vo_lines() (heisthecat31/EchoCombat, read as text at 82ad7ba): the
// line order, the six names the event list gains, the PULSAR branch and the override at PULSAR's play node are that file's.
//
// KNOWN-WRONG #2789: the Quest has no announcer callouts. This header is the PC decision; the Quest twin is not filed here.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "nevr/symbol_hash.h"

namespace nevr_combat::announcer_callouts {

inline constexpr std::uint64_t kEventsKey = 0x41d2c22b1f2d130dULL;  // the query's key for its event list
inline constexpr std::size_t kGameEventCount = 20;                   // the game's list
inline constexpr std::size_t kAddedNames = 6;                        // ours: the lines' names the game's list does not hold
inline constexpr std::size_t kTableSize = kGameEventCount + kAddedNames;
inline constexpr std::size_t kLineCount = 7;
inline constexpr std::uint32_t kQueryAnswered = 1;                   // the query's answer when its key is known
inline constexpr std::int32_t kBusy = 1;                             // PULSAR's busy count at or past this is busy
inline constexpr std::uint32_t kPulsarEvent = 0x18A0F124;            // PULSAR's Wwise event (vo_hra_gun_equip_pulsar)

// FNV-1 (32-bit) constants, the Wwise id hash (fix_vo.py's fnv1: the lower-case name).
inline constexpr std::uint32_t kFnvOffsetBasis = 2166136261u;
inline constexpr std::uint32_t kFnvPrime = 16777619u;
inline constexpr char kAsciiUpperFirst = 'A';
inline constexpr char kAsciiUpperLast = 'Z';
inline constexpr char kAsciiCaseOffset = 'a' - 'A';

/// FNV-1 (32-bit) of the lower-case name: Wwise's id for a name.
constexpr std::uint32_t Fnv1(const char* name) {
  std::uint32_t h = kFnvOffsetBasis;
  for (const char* p = name; *p != '\0'; ++p) {
    char c = *p;
    if (c >= kAsciiUpperFirst && c <= kAsciiUpperLast) c = static_cast<char>(c + kAsciiCaseOffset);
    h = h * kFnvPrime;
    h ^= static_cast<std::uint8_t>(c);
  }
  return h;
}

/// One line. `game_name` is the event the equip script fires, evt_vo_hra_equip_<kind>_<gear>, and `game_event` its CSymbol64.
/// `wwise_name` is the Wwise event the line plays, and `wwise` its id.
struct Line {
  const char* name;
  const char* game_name;
  const char* wwise_name;
  std::uint64_t game_event;
  std::uint32_t wwise;
};

constexpr Line MakeLine(const char* name, const char* game_name, const char* wwise_name) {
  return Line{name, game_name, wwise_name, EchoVR::CSymbol64Hash(game_name), Fnv1(wwise_name)};
}

/// The lines, in fix_vo.py's order (translocator, dot_field, drone, umbral_veil, overcharge, point, blazar). The first six have no
/// listener of their own in the stock script; blazar's event is in the game's list already.
inline constexpr Line kLines[kLineCount] = {
    MakeLine("translocator", "evt_vo_hra_equip_grenade_loc", "vo_hra_grenade_equip_translocator"),
    MakeLine("dot_field", "evt_vo_hra_equip_grenade_dot", "vo_hra_grenade_equip_dot_field"),
    MakeLine("drone", "evt_vo_hra_equip_grenade_drone", "vo_hra_grenade_equip_drone"),
    MakeLine("umbral_veil", "evt_vo_hra_equip_ability_smoke", "vo_hra_ability_equip_umbral_veil"),
    MakeLine("overcharge", "evt_vo_hra_equip_ability_buff", "vo_hra_ability_equip_overcharge"),
    MakeLine("point", "evt_vo_hra_equip_ability_point", "vo_hra_ability_equip_point"),
    MakeLine("blazar", "evt_vo_hra_equip_weapon_chain", "vo_hra_gun_equip_blazar"),
};

/// The index of the line whose game event is `symbol`, or -1.
inline constexpr int FindLine(std::uint64_t symbol) {
  for (std::size_t i = 0; i < kLineCount; ++i) {
    if (kLines[i].game_event == symbol) return static_cast<int>(i);
  }
  return -1;
}

/// The name the query adds at `index` (0 <= index < kAddedNames): the game event of line `index`.
inline constexpr const char* AddedEventName(std::size_t index) { return kLines[index].game_name; }

/// What the handler does with one event. kNotOurs: the stock handler runs it. kDropPulsarBusy: PULSAR is playing, so the event
/// is taken and nothing starts. kPlay: the line becomes the override and PULSAR's thread starts.
enum class HandleAction : std::uint8_t { kNotOurs, kDropPulsarBusy, kPlay };

/// The handler's decision for the line at `line` (FindLine's result) with PULSAR's busy count `pulsar_busy`.
inline constexpr HandleAction DecideHandle(int line, std::int32_t pulsar_busy) {
  if (line < 0) return HandleAction::kNotOurs;
  return pulsar_busy >= kBusy ? HandleAction::kDropPulsarBusy : HandleAction::kPlay;
}

/// Whether the event-list query is extended: its key is the events key, it answered kQueryAnswered and it holds the game's count.
inline constexpr bool IsEventsQuery(std::uint64_t key, std::uint32_t answer, std::uint32_t count) {
  return key == kEventsKey && answer == kQueryAnswered && count == kGameEventCount;
}

/// Whether a read of output state event `output_event` takes the override (the event is PULSAR's).
inline constexpr bool PlaysOverride(std::uint32_t output_event) { return output_event == kPulsarEvent; }

/// The event the read puts in the output state: `taken` (the override, when non-zero) replaces PULSAR's event; otherwise
/// `output_event` stays.
inline constexpr std::uint32_t ReadEvent(std::uint32_t output_event, std::uint32_t taken) {
  if (!PlaysOverride(output_event)) return output_event;
  return taken != 0 ? taken : output_event;
}

/// The label of the content set that holds the callouts' sound bank (cdn_plan.cpp: on by default).
inline constexpr const char* kRecordsLabel = "combat_content";
/// The bank's resource record in the CDN manifest (combat_content, platform windows-x86_64): its type and its name, the Wwise
/// bank 03f1464db1fe49b5 that fix_vo.py's companion veil_sound.py adds the lines to.
inline constexpr std::uint64_t kBankType = 0x6d358eef7bb85a98ULL;
inline constexpr std::uint64_t kBankName = 0x03f1464db1fe49b5ULL;

/// Whether a bank record found with user tag `user` was mounted under kRecordsLabel (`labels` is the set's label names, indexed by
/// the record's user tag). A tag with no label name does not count.
inline bool BankUnderRecordsLabel(std::uint32_t user, const std::vector<std::string>& labels) {
  // Walks the names rather than indexing them: GCC 16 (-Werror=array-bounds) reports `labels[user]` in the test's inlined calls.
  std::uint32_t index = 0;
  for (const std::string& name : labels) {
    if (index == user) return name == kRecordsLabel;
    ++index;
  }
  return false;
}

/// What one published content set does. kNothing: no registration and no line. kRegister: the three rows are registered (the boot
/// set holds the bank, so the game reads the patched bank when it reads its sound resources). kDefer: the bank first arrived in a
/// set fetched after boot, so the game has read the stock bank already; the callouts start at the next launch, which one Info line
/// says, once.
enum class PublishAction : std::uint8_t { kNothing, kRegister, kDefer };

/// The decision for a set: `holds_bank` (the bank record under kRecordsLabel), `boot` (the set the boot mount published, before
/// the game reads its resources), `registered` (the rows are registered already) and `deferred` (the deferral line is written
/// already).
inline constexpr PublishAction DecidePublished(bool holds_bank, bool boot, bool registered, bool deferred) {
  if (!holds_bank) return PublishAction::kNothing;
  if (boot) return PublishAction::kRegister;
  if (registered || deferred) return PublishAction::kNothing;
  return PublishAction::kDefer;
}

}  // namespace nevr_combat::announcer_callouts
