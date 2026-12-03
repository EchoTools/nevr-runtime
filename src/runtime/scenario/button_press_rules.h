// button_press_rules.h: the scenario op `press_buttons` (test builds only, mingw-scenario preset). A press sets the given
// ovrButton bits in the input state the game reads, for a number of input polls, then lets go. Pure: no game memory, no log and
// no lock, so the rules run in a native test. The filter that applies it to the game's ovr_GetInputState wrapper is registered
// by scenario_control.cpp through runtime/patch/input_filter_hook.h (the owner of the game's input, ADR 0039).
//
// Why an op of this kind: the stock tac-mod use starts from the player's own input, and the existing `ability_activate` op sends
// the use message from the client without the input path, so it never runs the ability script that ends in the game's heal-bubble
// activation, which combat.cpp NoticeLocalUse reads. A press through the input state does.
#pragma once

#include <atomic>
#include <cstdint>

#include "runtime/patch/input_filter_rules.h"

namespace nevr_scenario_button_press {

/// The most input polls one press holds. A poll is one successful ovr_GetInputState call (about one per frame), so this is a
/// few seconds; a longer hold is several ops. Bounded so a bad request cannot hold a button for the rest of the run.
inline constexpr std::uint32_t kMaxPressPolls = 600;

/// Why Arm refused, or kArmed.
enum class ArmResult { kArmed, kNoButtons, kNoPolls, kTooManyPolls };

/// One press at a time. Arm and Apply are safe across threads: the op arms on the control thread, the filter applies on the game
/// thread.
class ButtonPress {
 public:
  /// Holds `buttons` (ovrButton bits, nonzero) for `polls` polls (1 to kMaxPressPolls), replacing a press in progress.
  ArmResult Arm(std::uint32_t buttons, std::uint32_t polls) {
    if (buttons == 0) return ArmResult::kNoButtons;
    if (polls == 0) return ArmResult::kNoPolls;
    if (polls > kMaxPressPolls) return ArmResult::kTooManyPolls;
    buttons_.store(buttons);
    remaining_.store(polls);
    return ArmResult::kArmed;
  }

  /// Sets the held bits in the state and spends one poll. True when it changed the state.
  bool Apply(nevr_input::OvrInputState& state) {
    std::uint32_t left = remaining_.load();
    while (left != 0 && !remaining_.compare_exchange_weak(left, left - 1)) {
    }
    if (left == 0) return false;
    state.buttons |= buttons_.load();
    return true;
  }

  /// Polls still to hold.
  std::uint32_t Remaining() const { return remaining_.load(); }

 private:
  std::atomic<std::uint32_t> buttons_{0};
  std::atomic<std::uint32_t> remaining_{0};
};

}  // namespace nevr_scenario_button_press
