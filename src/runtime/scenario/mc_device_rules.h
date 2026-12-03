// mc_device_rules.h: the scripted motion controller 'mc' of the scenario op `mc_values` (test builds only, mingw-scenario preset).
// Pure: no game memory, no log and no lock, so the rules run in a native test. mc_device.cpp applies them to the game's own
// motion-controller device object.
//
// Why this exists. In a -windowed boot the game never polls the OVR input state (CR15Game::ConfigureClocks 0x14012796f skips the
// one caller of ovr_GetInputState, ADR 0052 "The input path"), so `press_buttons` cannot reach a script. A script reads the hand
// through a CInputExpression on the device named 'mc' (0x313d0759bc6b8129): mp_combat_ability_core (4b65d1b009973281.dll; the tac
// mod's script) builds one per read in ten functions (func_c150, func_c660, func_d510, func_eaa0, func_ee80, func_2990, func_e6a0,
// func_f920, func_0900, func_1920; the search returned exactly these), asking for LeftIndexTriggerAnalog or RightIndexTriggerAnalog and comparing the
// float with a threshold in its own state (revault_search_code on 0x313d0759bc6b8129 in that binary, 2 Dec; func_c150 picks the
// hand by the byte at state+0x11c and compares against the float at state+0xd0). The device is unbound in -windowed (+0x18 = -1),
// so Valid is false and InputState answers 0.0; the scripted device answers the op's values for those two names.
#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace nevr_scenario_mc {

/// CSymbol64 of the two inputs the tac mod's script reads (src/runtime/log/symcache_data.cpp). They are the constants the script's
/// functions load: 0x7e9eef8335491dbf and, written by the decompiler as -0x4962531d65a57b93, 0xb69dace29a5a846d.
inline constexpr std::uint64_t kLeftTriggerAnalogName = 0x7e9eef8335491dbfULL;
inline constexpr std::uint64_t kRightTriggerAnalogName = 0xb69dace29a5a846dULL;

/// The scripted inputs, in the order of the op's "left_trigger" and "right_trigger".
inline constexpr std::size_t kInputCount = 2;
inline constexpr std::array<std::uint64_t, kInputCount> kInputNames = {kLeftTriggerAnalogName, kRightTriggerAnalogName};

/// The ids InputID answers for them. They are ours, never an index into the game's table: InputState answers them from the op's
/// values and nothing else reads them.
inline constexpr std::uint64_t kTestIdBase = 0x7000;

/// What InputID answers for a name the device does not script (the game's own "no such input").
inline constexpr std::uint64_t kNoId = UINT64_MAX;

/// The game's input device scan, FUN_140f98580 (ReVault echovr.exe, plate comment "input device scan", 662 bytes). For each device of
/// an array it calls Valid (vtable slot 1); a device that answers true is appended to the manager's vector and its index [device+0x18]
/// selects a bit of an on-stack bitmap with `index >> 5` (crash site 0x140f9863b). The unbound 'mc' device has index -1, so a true
/// answer there reads 0x1FFFFFFFFFFFFFFC bytes past the bitmap: the rig run of 2 Dec 2026 crashed with 0xC0000005 at 0x140f9863b a few
/// seconds after the op forced Valid true. The scan therefore gets the game's own answer.
inline constexpr std::uint64_t kPreferredImageBase = 0x140000000ULL;
inline constexpr std::uint64_t kDeviceScanVA = 0x140F98580ULL;
inline constexpr std::uint64_t kDeviceScanSize = 662;

/// True when a return address lies inside the device scan (the caller of Valid that must not be answered true).
inline bool IsDeviceScanCaller(std::uintptr_t returnAddress, std::uintptr_t imageBase) {
  const std::uintptr_t begin = imageBase + static_cast<std::uintptr_t>(kDeviceScanVA - kPreferredImageBase);
  return returnAddress >= begin && returnAddress < begin + static_cast<std::uintptr_t>(kDeviceScanSize);
}

class McInputs {
 public:
  /// Turns the scripted device on or off; returns whether it was on.
  bool Enable(bool on) { return enabled_.exchange(on); }
  bool Enabled() const { return enabled_.load(); }

  /// Sets one input's value; returns whether it changed.
  bool Set(std::size_t input, float value) {
    if (input >= kInputCount) return false;
    return values_[input].exchange(value) != value;
  }

  /// The test id for a name, or kNoId when the device is off or the name is not scripted.
  std::uint64_t IdFor(std::int64_t name) const {
    if (!enabled_.load()) return kNoId;
    for (std::size_t i = 0; i < kInputCount; ++i) {
      if (static_cast<std::uint64_t>(name) == kInputNames[i]) return kTestIdBase + i;
    }
    return kNoId;
  }

  /// Whether InputState's index is one of our ids (and the device is on).
  bool Owns(std::int64_t id) const {
    return enabled_.load() && id >= static_cast<std::int64_t>(kTestIdBase) &&
           id < static_cast<std::int64_t>(kTestIdBase + kInputCount);
  }

  /// The value for an id Owns accepted.
  float Value(std::int64_t id) const { return values_[static_cast<std::size_t>(id) - kTestIdBase].load(); }

 private:
  std::atomic<bool> enabled_{false};
  std::array<std::atomic<float>, kInputCount> values_{};
};

}  // namespace nevr_scenario_mc
