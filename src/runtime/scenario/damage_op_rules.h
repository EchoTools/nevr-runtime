#pragma once

// The rules of the scenario op `damage` (test builds only): one player on the dedicated server takes a named amount of damage from a
// named source, through the game's own CR15NetDamageableCS::ProcessDamageServer (echovr.exe 0x140d29770), never by a write to the pools.
// Pure: no Windows, no game. The op (scenario/damage_op.cpp) supplies the damageable system, the lookup edges and the call; the tests
// (tests/test_scenario_damage.cpp) run every rule here on a fake system.
//
// What was read, in ReVault (project echovr, echovr.exe), and its grade. FACT = read in the disassembly or the bytes in this change;
// INFERRED = reasoned from reads, the basis named; NOT MEASURED = needs a live run.
//
// 1. How the game's callers reach the call (FACT, revault_disassemble 0x140cc10b0, revault_function 0x140d12730, 0x140cb5d50,
//    0x140cae0f0). ProcessDamageServer has one caller, ApplyDamageAndNotify 0x140cc10b0, at 0x140cc1272: RCX = the damageable system
//    (`this`), EDX = the damageable's handle, XMM2 = the damage after ComputeDamageMultiplier (0x140cb2c90, called at 0x140cc114e),
//    R9 = ApplyDamageAndNotify's eighth argument, and the fifth argument (stack +0x20) = the body-part symbol below. R8 is not set.
//    ApplyDamageAndNotify's three callers take `this` as the damageable system itself (the message handlers 0x140d12730 "bullet
//    collision" and 0x140cb5d50 "client damage cb" are its methods; 0x140cae0f0, the explosion path, gets it as its fourth argument).
// 2. The target's handle (FACT, 0x140d12730 and 0x140cb5d50, the same sequence in both): the message carries a player slot, index in
//    the low 16 bits (refused when >= 0x10) and generation in the high 16. The game object is [this+0xb8]; the slot is used only when its
//    generation (u16 at game+0x13a+index*4) matches and its value (u16 at game+0x138+index*4) is not 0xffff. The slot's actor is the
//    upper 8 bytes of CPlayerSlot::GetPosition 0x1401c76b0's record, and the handle is the virtual call [vtable+0x1b0](this, &out,
//    {actor, 0xc9dc08cfc2f5920f}). That is exactly the shooter lookup's chain (combat/overcharge/shooter_slot.h SlotDamageable, edges in
//    runtime/combat/bindings/process_damage_pass_entry.h), which this op reuses: g_slot_actor, g_find_handle and the player symbol word
//    0x1416d9a58 (0xc9dc08cfc2f5920f is "R14NetDamageable", docs/reference/overcharge-heal-bubble-pc-body.md).
// 3. The source (FACT): ApplyDamageAndNotify passes its eighth argument as R9 unchanged. The bullet path passes the message's first
//    word, which it names as "Shot from source %s" through CResourceID_GetName; the client-damage path the message's +0x18 word; the
//    explosion path its own eighth argument. ProcessDamageServer keys its per-source damage table (row+0x70) on it
//    (process_damage_server_targets.h item 3). Which values the game's weapons send is NOT MEASURED; any nonzero symbol is accepted.
// 4. The body part (FACT, 0x140cc120d to 0x140cc1262): the fifth argument is the stats record's u64 at +0x30 (the damageable's kind),
//    except when that kind equals the word [0x1420d3080]; then ApplyDamageAndNotify's hit byte (seventh argument) picks one of four
//    words: 6 keeps the kind, 5 [0x1420d3618], 4 [0x1420d35f0], 2 and 3 [0x1420d39f0], 0 and 1 [0x1420d3638], 7 and above
//    [0x1420d35f0]. The five words are .bss, each filled by a static initializer that copies 8 bytes out of .rdata (FACT, bytes read at
//    0x1400c3cc0, 0x1400c5190, 0x1400c6110, 0x1400c4d30, 0x1400c52b0, and the .rdata words they load): [0x1420d3080] = 0x41d2d7311b3a020c
//    "Player", [0x1420d3618] = 0xc8c33e4832761fb4 "head", [0x1420d35f0] = 0xe32dc7ced69d57bf "torso", [0x1420d39f0] = 0xc8e8d0b1a891f0e7
//    "arm", [0x1420d3638] = 0xc8e8d0b1a89ce7ed "leg" (names: src/runtime/log/symcache_data.cpp). The op's default part is torso, the
//    value hit bytes 4 and 7 and above give. Whether ProcessDamageServer reads its fifth argument is NOT ESTABLISHED (the first 140
//    instructions do not, process_damage_server_targets.h item 3).
// 5. The pools (FACT, process_damage_server_targets.h item 4): the row's first pool (+0x1c) is spent first, the second (+0x20) ends in
//    the death, flag 4 (+2) is dead. RowVitals calls them shield and health, as the tree does; the game's own names are NOT ESTABLISHED.
//    ApplyDamageAndNotify skips a dead row (TEST [RBP+2],4 at 0x140cc10ff) unless the stats byte +0x18 has bit 0x40: the op refuses a dead
//    target always.
//
// Where ApplyDamageAndNotify does not call ProcessDamageServer at all (FACT, revault_disassemble 0x140cc10b0); the op calls it in both:
//  - a damage of 2^-21 (4.7683716e-07) or less in magnitude, after ComputeDamageMultiplier: ANDPS XMM0,[0x1416d5a90] (the mask
//    7fffffff, absolute value) and COMISS XMM0,[0x1416e6acc] (the float 0x35000000 = 2^-21), JBE 0x140cc1383 at 0x140cc115f to
//    0x140cc116d, which jumps to the epilogue. The op's amount is above 0 but may be below 2^-21.
//  - a stats record whose byte +0x18 has bit 0x10: TEST byte ptr [RDX+RCX+0x18],0x10 at 0x140cc11b6, JNZ 0x140cc12a3, a branch that
//    sends an event through 0x140c562f0 (DispatchEvent) and never reaches the call at 0x140cc1272. INFERRED: such a damageable takes its
//    damage by event, not through the pools; whether a player's stats record ever has the bit is NOT MEASURED, so the op does not refuse
//    on it and the record's before and after pools show what happened.
//
// What the op does not do that ApplyDamageAndNotify does (INFERRED from the reads above; the rig shows the effect):
//  - ComputeDamageMultiplier is not called: the amount is the damage ProcessDamageServer receives, before OVERCHARGE's pass-through.
//  - The row's attacker fields are not written (row+3 the hit byte, row+4 the shooter's slot, row+0xb0 the source, row+0x34 and
//    row+0x40 the vectors, written at 0x140cc11ca to 0x140cc120a while the second pool is above zero): a death the op causes is credited
//    to whatever those fields held.
//  - After the call ApplyDamageAndNotify sets [this+0x15c] = 1 when 0x140d09db0 answers nonzero, else calls 0x140d43c70
//    (0x140cc1277 to 0x140cc1299). The op does neither, so whether a client sees the new pools before the row's next sync is NOT MEASURED.
//
// The system (ChooseSystem): the op takes the damageable system the game last enabled and has not disabled since
// (binding_damageable_enable::g_enabled_system, recorded and forgotten by the enable and disable pass-throughs, which a scenario build
// installs), and, when none is recorded (a pass-through refused, the system was enabled before the install, or it was disabled), the one
// the apply pass-through last ran on (binding_apply_damage_pass::g_last_system, the one the OVERCHARGE self-cost uses, noted by a real hit).
//  - That the enable's `this` is the system ApplyDamageAndNotify takes: FACT for the two handlers it registers, INFERRED for the
//    broadcaster's dispatch (the grades at process_damage_server_targets.h kDamageableEnable).
//  - That the enable runs before the first hit of the match, and once per enable, not per frame: INFERRED (damageable_enable_pass_entry.h);
//    NOT MEASURED live. The `damageable system enabled` Info line counts the enables.
//  - The enabled system wins over the hit one: after a new enable the hit one is the older. That within a match the two are the same
//    object is NOT ESTABLISHED: it rests on one CR15NetDamageableCS per level, which was not read.
// INFERRED that either is the current match's: a dedicated server exits when its session ends (lifecycle/state_machine.cpp, in game then
// Lobby -> PerformGracefulShutdown), so one process holds one match's system.
//
// OVERCHARGE: calling 0x140d29770 enters the pass-through when it is installed (its first bytes are then the hook's jump), so the target's
// OVERCHARGE reduction and cheat death apply as for a real hit (FACT, process_damage_adjust.h AdjustedDamage); the shooter's bonus does not,
// because the call is outside an apply (ShooterDamageable: no apply, no shooter).

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <optional>
#include <string>

#include <nlohmann/json.hpp>

#include "combat/overcharge/process_damage_server_targets.h"
#include "combat/overcharge/shooter_slot.h"
#include "runtime/combat/bindings/process_damage_pass_entry.h"

namespace nevr_scenario_damage {

namespace targets = nevr_combat_overcharge;
namespace ov = nevr_combat::overcharge;
namespace pass = nevr_combat::binding_process_damage_pass;

// A player slot's index is below 16 (FACT: CMP AX,0x10 at 0x140cc1310; `uVar1 < 0x10` in 0x140d12730). One home: the shooter lookup's.
inline constexpr std::uint32_t kSlotCount = static_cast<std::uint32_t>(ov::kSlotEntries);

// The stats record's damageable kind (FACT: MOV RAX,[R15+0x30] at 0x140cc120d, R15 = the stats record).
inline constexpr std::size_t kStatsKind = 0x30;

// The kind a player's damageable carries ([0x1420d3080], item 4).
inline constexpr std::uint64_t kPlayerKind = 0x41d2d7311b3a020cULL;  // "Player"

enum class BodyPart : std::uint8_t { kTorso, kHead, kArm, kLeg };

struct PartRow {
  const char* name;
  BodyPart part;
  std::uint64_t symbol;  // the word ApplyDamageAndNotify passes for a player (item 4)
};

inline constexpr std::size_t kPartCount = 4;
inline constexpr PartRow kParts[kPartCount] = {
    {"torso", BodyPart::kTorso, 0xe32dc7ced69d57bfULL},  // [0x1420d35f0], hit byte 4 and 7 and above
    {"head", BodyPart::kHead, 0xc8c33e4832761fb4ULL},    // [0x1420d3618], hit byte 5
    {"arm", BodyPart::kArm, 0xc8e8d0b1a891f0e7ULL},      // [0x1420d39f0], hit bytes 2 and 3
    {"leg", BodyPart::kLeg, 0xc8e8d0b1a89ce7edULL},      // [0x1420d3638], hit bytes 0 and 1
};

/// The part named `name`, or false for any other text.
inline bool ParseBodyPart(const std::string& name, BodyPart* part) {
  for (const PartRow& row : kParts) {
    if (name == row.name) {
      *part = row.part;
      return true;
    }
  }
  return false;
}

inline const PartRow& PartRowOf(BodyPart part) {
  for (const PartRow& row : kParts) {
    if (row.part == part) return row;
  }
  return kParts[0];
}

/// The fifth argument ApplyDamageAndNotify would pass for this part: the part's word for a player's damageable, the kind itself for any other.
inline std::uint64_t PartArgument(std::uint64_t statsKind, BodyPart part) {
  return statsKind == kPlayerKind ? PartRowOf(part).symbol : statsKind;
}

// ---- the slot table of the game object ([system+0xb8]) -------------------------------------------------------------------------------

inline std::uint16_t SlotU16(const std::uint8_t* game, std::size_t at) {
  std::uint16_t v = 0;
  std::memcpy(&v, game + at, sizeof v);
  return v;
}

/// True when slot `index` holds a player: its generation is set and its value names a record (the condition of 0x140d12730).
inline bool SlotOccupied(const std::uint8_t* game, std::uint32_t index) {
  if (index >= kSlotCount) return false;
  const std::size_t entry = static_cast<std::size_t>(index) * ov::kSlotTableStride;
  return SlotU16(game, ov::kSlotTableGen + entry) != ov::kSlotGenNone && SlotU16(game, ov::kSlotTableValue + entry) != ov::kSlotValueNone;
}

/// The slot word the lookup takes: the index in the low 16 bits, the slot's current generation above it.
inline std::uint32_t SlotWord(const std::uint8_t* game, std::uint32_t index) {
  const std::size_t entry = static_cast<std::size_t>(index) * ov::kSlotTableStride;
  return index | (static_cast<std::uint32_t>(SlotU16(game, ov::kSlotTableGen + entry)) << ov::kSlotGenShift);
}

/// The occupied slots as "0,3", or "none".
inline std::string OccupiedSlots(const std::uint8_t* game) {
  std::string out;
  for (std::uint32_t i = 0; i < kSlotCount; ++i) {
    if (!SlotOccupied(game, i)) continue;
    if (!out.empty()) out += ",";
    out += std::to_string(i);
  }
  return out.empty() ? std::string("none") : out;
}

// ---- the request, the checks and the run -----------------------------------------------------------------------------------------------

struct Request {
  std::uint32_t slot = 0;
  float amount = 0.0f;
  std::uint64_t source = 0;
  BodyPart part = BodyPart::kTorso;
};

enum class Refusal : std::uint8_t {
  kNone,
  kNotServer,
  kNoSystem,
  kNoLookup,
  kNotCallable,
  kEmptySlot,
  kNoDamageable,
  kDead,
  kFaulted,
  kNotGameThread,
};

/// True when the frame queue runs on the game-loop thread: `loop` is GameLoopThreadId() (0 before the game's main wrapper has run, when
/// no thread is known and none is refused) and `current` the calling thread's id. The per-frame dispatcher that drains the queue is
/// driven from the game's clock hooks (patch/binary_bug_fixes.cpp, frame/tick.cpp DispatchPerFrameWork), which other threads call too.
inline bool OnLoopThread(unsigned long loop, unsigned long current) { return loop == 0 || loop == current; }

/// The damageable system the op uses: the one recorded when the game enabled it, else the one the apply pass-through last ran on, else
/// null (see "The system" above).
inline void* ChooseSystem(void* enabled, void* lastApplied) { return enabled != nullptr ? enabled : lastApplied; }

/// What the process must have before the op reads anything.
struct Environment {
  bool server = false;       // the dedicated server's process (g_isServer)
  bool gameThread = false;   // the queue is being drained on the game-loop thread (OnLoopThread)
  bool haveSystem = false;   // a damageable system is known (ChooseSystem: recorded at its enable, or noted by a hit)
  bool lookupReady = false;  // the shooter lookup's edges and guard are installed (combat overcharge started on the server)
  bool callable = false;     // 0x140d29770 resolved, and either the pass-through holds it or its pinned 16 bytes match
};

/// The first precondition that fails, in this order, or kNone.
inline Refusal Precheck(const Environment& env) {
  if (!env.server) return Refusal::kNotServer;
  if (!env.gameThread) return Refusal::kNotGameThread;
  if (!env.haveSystem) return Refusal::kNoSystem;
  if (!env.lookupReady) return Refusal::kNoLookup;
  if (!env.callable) return Refusal::kNotCallable;
  return Refusal::kNone;
}

/// The refusal's token, as the record writes it.
inline const char* RefusalReason(Refusal refusal) {
  switch (refusal) {
    case Refusal::kNone: return "none";
    case Refusal::kNotServer: return "not_server";
    case Refusal::kNoSystem: return "no_damageable_system";
    case Refusal::kNoLookup: return "lookup_not_installed";
    case Refusal::kNotCallable: return "prologue_mismatch";
    case Refusal::kEmptySlot: return "empty_slot";
    case Refusal::kNoDamageable: return "no_damageable";
    case Refusal::kDead: return "already_dead";
    case Refusal::kFaulted: return "faulted";
    case Refusal::kNotGameThread: return "not_game_thread";
  }
  return "faulted";
}

/// What the refusal means for the person who sent the op.
inline const char* RefusalMeaning(Refusal refusal) {
  switch (refusal) {
    case Refusal::kNone: return "nothing was refused";
    case Refusal::kNotServer: return "this process is not the dedicated server, which owns the damage";
    case Refusal::kNoSystem:
      return "the damageable system is not known: the game has not enabled it since the enable pass-through was installed and no damage has "
             "run through the server's apply pass-through (combat overcharge must be on)";
    case Refusal::kNoLookup: return "the shooter lookup that finds a slot's damageable is not installed (combat overcharge did not start)";
    case Refusal::kNotCallable: return "ProcessDamageServer's bytes are not the pinned build's and no pass-through holds it";
    case Refusal::kEmptySlot: return "no player is in that slot";
    case Refusal::kNoDamageable: return "the slot's player has no damageable component";
    case Refusal::kDead: return "the target is already dead";
    case Refusal::kFaulted: return "a read or the call faulted; whether any damage was applied is unknown";
    case Refusal::kNotGameThread:
      return "no frame drained the request on the game-loop thread within the wait; the damage path runs there, so nothing was read";
  }
  return "a read or the call faulted";
}

struct Outcome {
  Refusal refusal = Refusal::kFaulted;
  std::uint32_t slotWord = 0;
  std::uint32_t damageable = ov::kSlotNone;
  std::uint64_t partArgument = 0;
  ov::Vitals before{};
  ov::Vitals after{};
  std::string occupied = "none";
};

// The row of `handle` in `system`, read as the pass-through reads it (RowFor, process_damage_server_targets.h items 3 and 4).
inline const std::uint8_t* RowOf(const std::uint8_t* system, std::uint32_t handle) {
  const std::uint8_t* rows = nullptr;
  const std::uint8_t* handleTable = nullptr;
  std::memcpy(&rows, system + targets::kThisRows, sizeof rows);
  std::memcpy(&handleTable, system + targets::kThisHandleTable, sizeof handleTable);
  return pass::RowFor(rows, handleTable, handle);
}

// The damageable kind of a row: the stats record [[system+0xc0]] + u16(row+0) * 0x38, its u64 at +0x30.
inline std::uint64_t KindOf(const std::uint8_t* system, const std::uint8_t* row) {
  const std::uint8_t* const* statsBase = nullptr;
  std::memcpy(&statsBase, system + targets::kThisStats, sizeof statsBase);
  std::uint16_t index = 0;
  std::memcpy(&index, row + targets::kRowStatsIndex, sizeof index);
  const std::uint8_t* stats = *statsBase + static_cast<std::size_t>(index) * targets::kStatsStride;
  std::uint64_t kind = 0;
  std::memcpy(&kind, stats + kStatsKind, sizeof kind);
  return kind;
}

/// One damage: finds the slot's damageable through the shooter lookup's edges, reads its row, refuses a dead one, calls `apply` once (the
/// game's ProcessDamageServer, or a test's fake) with (system, handle, amount, source, part argument), and reads the row back. The
/// outcome's refusal is set last, so a fault inside leaves it kFaulted. Every read goes through the system's pointers: the caller runs
/// this under the fault guard.
inline void Run(void* system, const std::uint64_t* playerSymbolWord, const Request& request, pass::SlotActorEdge slotActor,
                pass::FindHandleEdge findHandle, pass::StockProcessDamageFn apply, Outcome* out) {
  const auto* object = static_cast<const std::uint8_t*>(system);
  std::uint8_t* game = nullptr;
  std::memcpy(&game, object + targets::kThisGame, sizeof game);
  out->occupied = OccupiedSlots(game);
  if (!SlotOccupied(game, request.slot)) {
    out->refusal = Refusal::kEmptySlot;
    return;
  }
  out->slotWord = SlotWord(game, request.slot);
  auto actorOf = [game, slotActor](std::uint16_t value) -> std::optional<std::uint64_t> {
    std::uint64_t actor = 0;
    if (!slotActor(game, value, &actor)) return std::nullopt;
    return actor;
  };
  auto handleOf = [system, findHandle](std::uint64_t actor, std::uint64_t symbol) -> std::optional<std::uint32_t> {
    std::uint32_t handle = 0;
    if (!findHandle(system, actor, symbol, &handle)) return std::nullopt;
    return handle;
  };
  out->damageable = ov::SlotDamageable(game, out->slotWord, *playerSymbolWord, actorOf, handleOf);
  if (out->damageable == ov::kSlotNone) {
    out->refusal = Refusal::kNoDamageable;
    return;
  }
  const std::uint8_t* row = RowOf(object, out->damageable);
  out->before = pass::RowVitals(row);
  if (out->before.dead) {
    out->refusal = Refusal::kDead;
    return;
  }
  out->partArgument = PartArgument(KindOf(object, row), request.part);
  apply(system, out->damageable, request.amount, request.source, out->partArgument);
  out->after = pass::RowVitals(RowOf(object, out->damageable));
  out->refusal = Refusal::kNone;
}

// ---- the records and the reply ---------------------------------------------------------------------------------------------------------

inline constexpr std::size_t kNumberTextBytes = 48;

inline std::string Fixed3(float value) {
  char text[kNumberTextBytes] = {};
  std::snprintf(text, sizeof text, "%.3f", static_cast<double>(value));
  return text;
}

inline std::string Hex64(std::uint64_t value) {
  char text[kNumberTextBytes] = {};
  std::snprintf(text, sizeof text, "0x%016llx", static_cast<unsigned long long>(value));
  return text;
}

inline std::string Hex32(std::uint32_t value) {
  char text[kNumberTextBytes] = {};
  std::snprintf(text, sizeof text, "0x%08x", static_cast<unsigned>(value));
  return text;
}

inline const char* TrueFalse(bool value) { return value ? "true" : "false"; }

/// The Info record of an applied damage (tag NEVR.SCENARIO).
inline std::string AppliedRecord(const Request& request, const Outcome& out, bool passThrough) {
  return std::string("[NEVR.SCENARIO] damage applied slot=") + std::to_string(request.slot) + " damageable=" + Hex32(out.damageable) +
         " amount=" + Fixed3(request.amount) + " source=" + Hex64(request.source) + " part=" + PartRowOf(request.part).name +
         " part_symbol=" + Hex64(out.partArgument) + " pass_through=" + (passThrough ? "on" : "off") +
         " shield_before=" + Fixed3(out.before.shield) + " health_before=" + Fixed3(out.before.health) +
         " shield_after=" + Fixed3(out.after.shield) + " health_after=" + Fixed3(out.after.health) +
         " dead_after=" + TrueFalse(out.after.dead) + " occupied=" + out.occupied +
         " (the server's own ProcessDamageServer took the damage; the drop from before to after is what the player lost, after any "
         "OVERCHARGE reduction the pass-through applied)";
}

/// The Warning record of a refused damage (tag NEVR.SCENARIO).
inline std::string RefusedRecord(const Request& request, const Outcome& out) {
  return std::string("[NEVR.SCENARIO] damage refused slot=") + std::to_string(request.slot) + " reason=" + RefusalReason(out.refusal) +
         " occupied=" + out.occupied + " (nothing was applied unless the reason is faulted: " + RefusalMeaning(out.refusal) + ")";
}

/// The reply's error text for a refusal.
inline std::string RefusalError(const Request& request, const Outcome& out) {
  std::string text = std::string("damage refused (") + RefusalReason(out.refusal) + "): " + RefusalMeaning(out.refusal);
  if (out.refusal == Refusal::kEmptySlot) text += "; slot " + std::to_string(request.slot) + " is empty, occupied slots: " + out.occupied;
  return text;
}

inline nlohmann::json VitalsJson(const ov::Vitals& v) {
  return {{"shield", v.shield}, {"health", v.health}, {"dead", v.dead}};
}

/// The reply of an applied damage.
inline nlohmann::json AppliedReply(const Request& request, const Outcome& out, bool passThrough) {
  return {{"ok", true},
          {"slot", request.slot},
          {"damageable", Hex32(out.damageable)},
          {"amount", request.amount},
          {"source", Hex64(request.source)},
          {"part", PartRowOf(request.part).name},
          {"part_symbol", Hex64(out.partArgument)},
          {"pass_through", passThrough},
          {"before", VitalsJson(out.before)},
          {"after", VitalsJson(out.after)},
          {"occupied", out.occupied}};
}

}  // namespace nevr_scenario_damage
