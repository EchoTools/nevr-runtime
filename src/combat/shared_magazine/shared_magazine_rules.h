#pragma once

// The decisions of the shared magazine script fix (#600, brief 13 item 1, DOT FIELD; he_is_the_cat's fix_shared_frisbee.py, read
// as text, reconstructed as hooks on the shared magazine script, 190ed14fe6c74dd3, mp_combat_grenade_core). ADR 0050 section 10:
// this header includes no runtime header and calls no Windows function, so the host build runs its tests
// (src/combat/shared_magazine/tests). The PC binding that installs the hooks and calls these decisions is
// src/runtime/combat/bindings/shared_magazine.cpp; the game addresses are in shared_magazine_targets.h.
//
// The frisbee condition. On every throw the script runs node 93def80d, "magazine type != arc", and when it holds node e8657155
// enables the magazine's R14Frisbee. The arc is left out on purpose (without the frisbee its dampener slows it to a stop). The DOT
// FIELD and the drone fly like the arc and have no frisbee component, so each throw of either logged "Scriptnode can't find
// actor/component ... Target Component: 0x84C65832F0B8B181". The condition becomes "type is not arc, dot or drone": the binding
// wraps the condition to mark the thread (TypeRecord), and replaces the accessor slot with one that, inside the condition and for
// the type field only, records the qword type the engine wrote (ReadField); after the condition returns, a recorded dot or drone
// makes the result false (Enables). The symbols are compared whole: his patch compared their low 16 bits, which are distinct
// among the seven ordnance types.
//
// The frisbee disable. Node 849d6789 runs when a thrown grenade explodes (the thread the event 0xd15af7a86bf42202 starts, through
// the state switch's "Exploded" case, behind node 5cb3552e and node 258fdd79). Its executor, FUN_180011f00 at RVA 0x11F00, asks
// the engine to disable the R14Frisbee component on the magazine's actor (enable flag 0). The DOT FIELD and the drone have no
// such component, so each explode logged "Scriptnode can't find actor/component ... Node UUID: 849d6789 ... Target Component:
// 0x84C65832F0B8B181". The condition that gates the node (node 5cb3552e, func_2230 at RVA 0x22230, "magazine type != arc")
// starts with the same 14 bytes as the frisbee condition at 0x1F290 (kConditionPrologue, in shared_magazine_targets.h); the rest
// of the function is not compared, and the twin's own offsets differ. So the executor asks it for the type: it reads the type
// through the accessor slot the fix already replaces, for the node entry the executor itself receives (RunFrisbeeDisable).

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace nevr_combat::shared_magazine {

inline constexpr std::uint64_t kArc = 0xc8e8d0b1a891f0e9ULL;    // CSymbol64("arc")
inline constexpr std::uint64_t kDot = 0xc8e8d0b1a894edfeULL;    // CSymbol64("dot")
inline constexpr std::uint64_t kDrone = 0xe32dc7decb804ab5ULL;  // CSymbol64("drone")

/// Node 849d6789's executor, `std::uint64_t (void* node_entry)` (rcx in, rax out). The script's dispatcher tail-jumps to it.
inline constexpr std::uint32_t kFrisbeeDisableRva = 0x11F00;
inline constexpr std::uint64_t kFrisbeeDisableNode = 0x849d6789ULL;

/// Node 5cb3552e's condition, func_2230: `bool (node entry)`, "type != arc", the twin of the condition at kConditionRva
/// (the same 14 first bytes, kConditionPrologue; the rest is not compared). The executor calls it to read the type;
/// it is pinned, not hooked.
inline constexpr std::uint32_t kExplodedConditionRva = 0x22230;

/// CSymbol64 of R14Frisbee, the component the executor disables.
inline constexpr std::uint64_t kFrisbeeComponent = 0x84c65832f0b8b181ULL;

/// What the executor returns for a node that is done: the value read_context_variables returns on a stock success, which
/// resolve_next_node(849d6789, .) turns into the chain's end (0x1849d6789).
inline constexpr std::uint64_t kNodeDone = 0;

/// The executor's first 0x39 bytes, through `mov r8, kFrisbeeComponent`: the component the skip exists for is part of
/// the check. Neither of the first two instructions (`mov r11, rsp; sub rsp, 0x58`, 7 bytes) is rip-relative, so
/// MinHook moves them as they are.
inline constexpr std::uint8_t kFrisbeeDisablePrologue[] = {
    0x4c, 0x8b, 0xdc, 0x48, 0x83, 0xec, 0x58, 0x48, 0x8b, 0x01, 0x49, 0xc7, 0x43, 0xd0, 0xff, 0xff, 0xff, 0xff, 0x49,
    0xc7, 0x43, 0xe8, 0xff, 0xff, 0xff, 0xff, 0x49, 0xc7, 0x43, 0xc8, 0x00, 0x00, 0x00, 0x00, 0x49, 0xc7, 0x43, 0xd8,
    0xff, 0xff, 0xff, 0xff, 0xc6, 0x44, 0x24, 0x48, 0x00, 0x49, 0xb8, 0x81, 0xb1, 0xb8, 0xf0, 0x32, 0x58, 0xc6, 0x84};

/// The engine's field accessor the script calls through its slot: `(context, field id, out)`, the value written to `out`.
using AccessorFn = std::uint64_t (*)(void* ctx, std::uint64_t field, void* out);
/// The frisbee condition and its twin: `bool (thread or node entry)`.
using ConditionFn = bool (*)(void* thread);
/// Node 849d6789's executor: `std::uint64_t (node entry)`.
using ExecutorFn = std::uint64_t (*)(void* node_entry);

/// Whether the frisbee is enabled: the game's answer (type != arc), and not for a dot or a drone.
inline bool Enables(bool stock, bool type_seen, std::uint64_t type) {
  if (!stock || !type_seen) return stock;
  return type != kDot && type != kDrone;
}

/// Whether node 849d6789 is skipped: its actor's magazine type was read and is a dot or a drone, which carry no frisbee
/// component. A type that was not read (the condition did not reach the type field) keeps the stock executor.
inline bool SkipsFrisbeeDisable(bool type_seen, std::uint64_t type) {
  return type_seen && (type == kDot || type == kDrone);
}

/// Whether the accessor's read is the one to record: inside a condition, for the type field (compared on the low dword: the
/// condition loads the id as a dword, `mov edx, dword [rip]`, so the register's upper half is not the id), with somewhere to
/// read the value from.
inline bool RecordsField(bool in_condition, std::uint32_t type_field, std::uint64_t field, const void* out) {
  return in_condition && static_cast<std::uint32_t>(field) == type_field && out != nullptr;
}

/// One thread's state: how deep it is inside a condition, and the type the last condition recorded. The binding keeps one per
/// thread (thread_local); a test keeps its own.
struct TypeRecord {
  int depth = 0;
  bool seen = false;
  std::uint64_t type = 0;
};

/// Marks the thread as inside a condition for its lifetime, and forgets what an earlier condition recorded.
class ConditionScope {
 public:
  explicit ConditionScope(TypeRecord& record) : record_(record) {
    ++record_.depth;
    record_.seen = false;
  }
  ~ConditionScope() { --record_.depth; }
  ConditionScope(const ConditionScope&) = delete;
  ConditionScope& operator=(const ConditionScope&) = delete;

 private:
  TypeRecord& record_;
};

/// What the replaced accessor does around the engine's: it calls the engine, and when RecordsField holds it records the qword the
/// engine wrote (the condition compares it in full). It returns the engine's value.
inline std::uint64_t ReadField(AccessorFn engine, std::uint32_t type_field, TypeRecord& record, void* ctx, std::uint64_t field,
                               void* out) {
  const std::uint64_t r = engine(ctx, field, out);
  if (RecordsField(record.depth > 0, type_field, field, out)) {
    std::memcpy(&record.type, out, sizeof record.type);
    record.seen = true;
  }
  return r;
}

/// The wrapped frisbee condition: the game's condition runs inside a ConditionScope, then Enables decides on what it recorded.
inline bool RunCondition(ConditionFn stock, void* thread, TypeRecord& record) {
  bool answer = false;
  {
    const ConditionScope scope(record);
    answer = stock(thread);
  }
  return Enables(answer, record.seen, record.type);
}

/// The wrapped executor of node 849d6789. It runs once per explode (an event, not a frame; ADR 0038). With the script's own
/// condition for node 5cb3552e (`exploded`, null when the slot is not replaced), it asks that condition for the magazine type of the
/// node entry it was given, inside a ConditionScope so the replaced accessor records it; a dot or a drone has no frisbee component to
/// disable, so the node is done at once (kNodeDone, as a stock success), `*skipped` is set, and the engine is never asked. Anything
/// else, and any run where the type was not read or there is no condition to ask, runs the stock executor.
inline std::uint64_t RunFrisbeeDisable(ConditionFn exploded, ExecutorFn stock, void* entry, TypeRecord& record, bool* skipped) {
  *skipped = false;
  if (exploded != nullptr) {
    {
      const ConditionScope scope(record);
      (void)exploded(entry);
    }
    if (SkipsFrisbeeDisable(record.seen, record.type)) {
      *skipped = true;
      return kNodeDone;
    }
  }
  return stock(entry);
}

}  // namespace nevr_combat::shared_magazine
