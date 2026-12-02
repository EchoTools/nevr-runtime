// mc_device.h: the motion-controller device 'mc' answering the scenario's scripted values (test builds only, mingw-scenario
// preset, NEVR_SCENARIO_CONTROL); never shipped. The rules are mc_device_rules.h. Every line it writes carries [NEVR.SCENARIO].
#pragma once

#include <string>

#include "runtime/scenario/mc_device_rules.h"

namespace nevr_mc_device {

/// The op's request: enable turns the scripted device on (off = the game's own answers again); each value is set only when given.
struct ControlArgs {
  bool enable = false;
  bool hasValue[nevr_scenario_mc::kInputCount] = {false, false};  // left_trigger, right_trigger
  float value[nevr_scenario_mc::kInputCount] = {0.0f, 0.0f};
};

/// Puts the three handlers in the motion-controller class's own vtable (ADR 0034 rule 1, PatchSlot): Valid (slot 1), InputID
/// (slot 4) and InputState (slot 7). Each slot is written only while it holds the game's function, so a slot holding anything
/// else is refused and logged. Only mc objects reach the handlers; the functions the slots point to are referenced from this vtable only. Idempotent. "" when all three are in, else why not.
std::string Install();

/// Applies the request. "" when applied, else why not.
std::string Control(const ControlArgs& args);

}  // namespace nevr_mc_device
