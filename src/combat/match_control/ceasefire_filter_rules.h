// ceasefire_filter_rules.h: the decision of the PAUSE cease-fire filter (brief 19 step A4b, #2869), with no game memory, no hook
// manager and no clock. The pins are ceasefire_filter_targets.h; the platform half that installs the detour is ceasefire_filter.h.
//
// Ported from he_is_the_cat's plugin/veilnet.cpp (heisthecat31/EchoCombat, branch nevr-pack, c3ff4b54), as the runtime carries it in
// src/runtime/combat/veilnet.cpp: HookedDCE's PAUSE branch, re-expressed from a read, not copied. HookedDCE's other work (MapSwitchEvent
// or WatchEvent) is not ported: MAP SWITCH is cut in this release, and the log-only watcher is a build option of the old file.
//
// WHAT IT DECIDES. While PAUSE is shown (the RULES mailbox's PAUSE byte, +0x2E, is not 0: on, or the 5 s resume countdown), the
// component events that would lift the cease fire are not delivered, so nothing can end the pause's cease fire early: the game-mode
// script's nevt_to_server_disable_combat_cease_fire, and the capture point's evt_disable_combat_local_cease_fire and
// evt_toggle_combat_local_cease_fire. Every other event, and these three while PAUSE is off, go to the game's function.
//
// THE OWN-RAISE FLAG. The pause's own raise of cease-fire-off (the A4 piece, #2868: ApplyPause lifts the cease fire when the resume
// countdown ends) must reach the game. The raiser constructs an OwnRaise on its stack around the one call that raises the event, as
// veilnet.cpp sets g_own_cease = 1 before and 0 after its dispatch. See OwnRaise below for the contract.
#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>

#include "combat/match_control/ceasefire_filter_targets.h"
#include "combat/match_control/match_control_announce_rules.h"

namespace nevr_combat::match_control::ceasefire_filter {

/// Which event a decision dropped; kNone is a pass.
enum class Drop : std::uint8_t { kNone, kCeaseFireOff, kLocalCeaseFireOff, kLocalCeaseFireToggle };

/// The decision, as HookedDCE's condition states it: drop when the event is one of the three, the call is not the pause's own
/// raise, and PAUSE is shown (any state but kOff, a value outside the three included, as the old test is `!= PAUSE_OFF`).
inline Drop Decide(std::uint64_t event, PauseState paused, bool ownRaise) {
  Drop which = Drop::kNone;
  if (event == kEventCeaseFireOff) {
    which = Drop::kCeaseFireOff;
  } else if (event == kEventLocalCeaseFireOff) {
    which = Drop::kLocalCeaseFireOff;
  } else if (event == kEventLocalCeaseFireToggle) {
    which = Drop::kLocalCeaseFireToggle;
  }
  if (which == Drop::kNone || ownRaise || paused == PauseState::kOff) return Drop::kNone;
  return which;
}

/// The event's name in the log (the names veilnet.cpp's "PAUSE: dropped" line uses); empty for a pass.
inline const char* DropName(Drop which) {
  switch (which) {
    case Drop::kCeaseFireOff:
      return "nevt_to_server_disable_combat_cease_fire";
    case Drop::kLocalCeaseFireOff:
      return "evt_disable_combat_local_cease_fire";
    case Drop::kLocalCeaseFireToggle:
      return "evt_toggle_combat_local_cease_fire";
    case Drop::kNone:
      break;
  }
  return "";
}

namespace detail {
// Process-wide, like veilnet.cpp's g_own_cease (a volatile LONG): the dispatch the raiser makes runs on the thread that made the
// OwnRaise, but the flag does not depend on it. A depth, so nested scopes end in order.
inline std::atomic<int> g_ownRaiseDepth{0};
}  // namespace detail

/// True while any OwnRaise is alive.
inline bool OwnRaiseActive() { return detail::g_ownRaiseDepth.load(std::memory_order_acquire) > 0; }

/// The contract the A4 piece (#2868) uses. Construct one on the stack immediately before the call that raises
/// nevt_to_server_disable_combat_cease_fire (or either local event) on purpose, and let it go out of scope right after: for the
/// length of its life the filter lets those three events through while PAUSE is shown. It is not copyable and not movable. Any
/// other event is not affected by it, and an OwnRaise alive across more than the one raise lets a game-raised cease-fire-off
/// through too, which is the leak the pause exists to prevent: keep the scope to the one call.
class OwnRaise {
 public:
  OwnRaise() { detail::g_ownRaiseDepth.fetch_add(1, std::memory_order_acq_rel); }
  ~OwnRaise() { detail::g_ownRaiseDepth.fetch_sub(1, std::memory_order_acq_rel); }
  OwnRaise(const OwnRaise&) = delete;
  OwnRaise& operator=(const OwnRaise&) = delete;
  OwnRaise(OwnRaise&&) = delete;
  OwnRaise& operator=(OwnRaise&&) = delete;
};

// ---- the install check and the log lines (docs/standards/logging.md Rule 6 and Category G) -------------------------------------

// What CheckPrologue reports when every pinned byte matches: no first difference.
inline constexpr std::size_t kNoDifference = kPrologueSize;

inline constexpr const char* kModule = "ceasefire_filter";
inline constexpr const char* kHookName = "DispatchComponentEvent";

// What the run loses when the hook is not installed, and what a drop keeps (Category G).
inline constexpr const char* kRefusedConsequence = "nothing stops a component event from lifting the cease fire during PAUSE";
inline constexpr const char* kDropConsequence = "the pause's cease fire stays on";

inline constexpr std::size_t kHexBufferSize = 32;  // "0x" and 16 hex digits fit
inline constexpr std::size_t kByteTextSize = 3;    // two digits and the terminator

using Prologue = std::array<std::uint8_t, kPrologueSize>;

struct PrologueVerdict {
  bool matched;
  std::size_t firstDifference;  // the first pinned byte that differs, or kNoDifference
};

/// The check a hook makes before it writes anything (AGENTS.md "Binary patches require prologue validation").
inline PrologueVerdict CheckPrologue(const Prologue& actual) {
  for (std::size_t i = 0; i < kPrologueSize; ++i) {
    if (actual[i] != kPrologue[i]) return {false, i};
  }
  return {true, kNoDifference};
}

inline std::string HexBytes(const Prologue& bytes) {
  std::string out;
  for (const std::uint8_t byte : bytes) {
    char text[kByteTextSize];
    std::snprintf(text, sizeof text, "%02x", static_cast<unsigned>(byte));
    out += text;
  }
  return out;
}

inline std::string Hex64(std::uint64_t value) {
  char buffer[kHexBufferSize];
  std::snprintf(buffer, sizeof buffer, "0x%llx", static_cast<unsigned long long>(value));
  return std::string(buffer);
}

/// The fields every install line starts with: the tag, the event, the module, the hook, and where it is.
inline std::string Head(const char* event, std::uint64_t va) {
  return std::string("[NEVR.COMBAT] ") + event + " module=" + kModule + " name=" + kHookName + " va=" + Hex64(va) +
         " rva=" + Hex64(kDispatchRva);
}

/// The Warning a refused install writes when the bytes are not the pinned ones (Rule 6). `va` is where the check read.
inline std::string RefusedLine(std::uint64_t va, const Prologue& actual, const PrologueVerdict& verdict) {
  return Head("hook refused", va) + " expected=" + HexBytes(kPrologue) + " actual=" + HexBytes(actual) +
         " first_difference=" + std::to_string(verdict.firstDifference) + " reason=prologue_mismatch consequence=\"" +
         kRefusedConsequence + "\"";
}

/// The Warning a refused install writes when the bytes matched but the install did not go ahead: `reason` is `overlap` (the runtime
/// already hooked or wrote these bytes), `unresolved` or `detour_failed` (the hook manager refused; `status` is its stage).
inline std::string RefusedLine(std::uint64_t va, const char* reason, const char* status) {
  std::string line = Head("hook refused", va) + " reason=" + reason;
  if (status != nullptr) line += std::string(" status=") + status;
  return line + " consequence=\"" + kRefusedConsequence + "\"";
}

/// The Info an applied install writes.
inline std::string AppliedLine(std::uint64_t va) { return Head("hook applied", va); }

/// The Debug line for one dropped event: which event, and the PAUSE byte that held it.
inline std::string DropLine(Drop which, PauseState paused) {
  return std::string("[NEVR.COMBAT] component event dropped module=") + kModule + " event=" + DropName(which) +
         " pause=" + std::to_string(static_cast<unsigned>(paused)) + " consequence=\"" + kDropConsequence + "\"";
}

/// The Info summary of the drops (Rule 13): one line with the count, written when the hook is removed or the caller asks.
inline std::string SummaryLine(std::uint64_t dropped) {
  return std::string("[NEVR.COMBAT] component event drops summary module=") + kModule + " dropped=" + std::to_string(dropped) +
         " consequence=\"each was a cease-fire-off event held back while PAUSE was shown\"";
}

}  // namespace nevr_combat::match_control::ceasefire_filter
