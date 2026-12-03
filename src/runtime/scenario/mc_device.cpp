// mc_device.cpp: see mc_device.h. Test builds only (NEVR_SCENARIO_CONTROL, mingw-scenario preset).
#include "runtime/scenario/mc_device.h"

#include <atomic>
#include <cstdint>
#include <mutex>

#include "core/pch.h"
#include "abi/echovr.h"
#include "core/logging.h"
#include "nevr/pc/nevr_common.h"
#include "runtime/hook/patching.h"
#include "runtime/scenario/mc_device_rules.h"

namespace nevr_mc_device {
namespace {

// FACT (ReVault echovr.exe, 2 Dec 2026; revault_read_memory 0x141dc0d90, 88 bytes): the CMotionControllerInputDevice vtable is at
// 0x141dc0d90. Slot 1 (+0x08) holds 0x14154e190 (Valid, EAX), slot 4 (+0x20) 0x140f9b0b0 (InputID: RAX, the signed binary search of
// the name table at [0x1420dc358]+0x40, -1 when absent) and slot 7 (+0x38) 0x140f9b390 (InputState: RDX = index, 0.0 for index -1 or
// when Valid is false, else the float at this+0x28+4*index, returned in XMM0: `MOVSS XMM0, [RBX+RDI*4+0x28]` at 0x140f9b3b0).
// Each of the three functions is referenced from this vtable only (revault_xrefs on 0x140f9b0b0: one data reference, 0x141dc0db0), so
// the slot write and a detour on the function reach the same callers; the slot is the form ADR 0034 rule 1 gives for a vtable word.
//
// Hot-path rule (ADR 0038, ADR 0051 rule 3): these are test-build hooks that exist only under NEVR_SCENARIO_CONTROL, off until the op
// enables them. Neither ADR writes an exemption for a test build, and the calls per frame of the three slots are not measured (ADR 0052
// decision 6: a count is taken by a profiler, never by a counting hook); a handler does atomic loads and a two-entry compare.
constexpr std::uint64_t kVtableVA = 0x141DC0D90;
constexpr std::size_t kValidSlot = 1;
constexpr std::size_t kInputIdSlot = 4;
constexpr std::size_t kInputStateSlot = 7;
constexpr std::uint64_t kValidVA = 0x14154E190;
constexpr std::uint64_t kInputIdVA = 0x140F9B0B0;
constexpr std::uint64_t kInputStateVA = 0x140F9B390;

using ValidFn = std::uint32_t (*)(void* self);
using InputIdFn = std::uint64_t (*)(void* self, std::int64_t name);
using InputStateFn = float (*)(void* self, std::int64_t index);
ValidFn g_validOriginal = nullptr;
InputIdFn g_inputIdOriginal = nullptr;
InputStateFn g_inputStateOriginal = nullptr;

nevr_scenario_mc::McInputs g_inputs;

// One line the first time each handler answers for a scripted input, so a run shows whether the script reached the device at all
// without a line per call.
std::atomic_flag g_validSeen = ATOMIC_FLAG_INIT;
std::atomic_flag g_idSeen[nevr_scenario_mc::kInputCount] = {ATOMIC_FLAG_INIT, ATOMIC_FLAG_INIT};
std::atomic_flag g_stateSeen[nevr_scenario_mc::kInputCount] = {ATOMIC_FLAG_INIT, ATOMIC_FLAG_INIT};

const char* const kInputText[nevr_scenario_mc::kInputCount] = {"LeftIndexTriggerAnalog", "RightIndexTriggerAnalog"};

std::uint32_t ValidDetour(void* self) {
  const auto returnAddress = reinterpret_cast<std::uintptr_t>(__builtin_return_address(0));
  const bool fromScan = nevr_scenario_mc::IsDeviceScanCaller(returnAddress, reinterpret_cast<std::uintptr_t>(EchoVR::g_GameBaseAddress));
  if (g_inputs.Enabled() && !fromScan) {
    if (!g_validSeen.test_and_set()) {
      Log(EchoVR::LogLevel::Info, "[NEVR.SCENARIO] mc first Valid answered true (the scripted device is read by the game)");
    }
    return 1;
  }
  return g_validOriginal(self);
}

std::uint64_t InputIdDetour(void* self, std::int64_t name) {
  const std::uint64_t id = g_inputs.IdFor(name);
  if (id == nevr_scenario_mc::kNoId) return g_inputIdOriginal(self, name);
  const std::size_t input = static_cast<std::size_t>(id - nevr_scenario_mc::kTestIdBase);
  if (!g_idSeen[input].test_and_set()) {
    Log(EchoVR::LogLevel::Info, "[NEVR.SCENARIO] mc first InputID answered name=%s id=0x%llx (a script asked the scripted device for it)",
        kInputText[input], static_cast<unsigned long long>(id));
  }
  return id;
}

float InputStateDetour(void* self, std::int64_t index) {
  if (!g_inputs.Owns(index)) return g_inputStateOriginal(self, index);
  const std::size_t input = static_cast<std::size_t>(index) - nevr_scenario_mc::kTestIdBase;
  const float value = g_inputs.Value(index);
  if (!g_stateSeen[input].test_and_set()) {
    Log(EchoVR::LogLevel::Info, "[NEVR.SCENARIO] mc first InputState read name=%s value=%.3f (a script read the scripted value)",
        kInputText[input], static_cast<double>(value));
  }
  return value;
}

// One slot: it must hold the game's function, which becomes the handler's original.
template <typename Fn>
bool HookSlot(void** vtable, std::size_t slot, std::uint64_t functionVa, Fn* original, void* detour, const char* name) {
  void* expected = nevr::ResolveVA_Unchecked(reinterpret_cast<uintptr_t>(EchoVR::g_GameBaseAddress), functionVa);
  *original = reinterpret_cast<Fn>(expected);
  return PatchSlot(&vtable[slot], expected, detour, name) != FALSE;
}

}  // namespace

std::string Install() {
  static std::mutex lock;
  static bool validIn = false;
  static bool inputIdIn = false;
  static bool inputStateIn = false;
  std::lock_guard<std::mutex> guard(lock);
  void** vtable = static_cast<void**>(
      nevr::ResolveVA_Checked(reinterpret_cast<uintptr_t>(EchoVR::g_GameBaseAddress), kVtableVA));
  if (vtable == nullptr) {
    Log(EchoVR::LogLevel::Warning, "[NEVR.SCENARIO] mc device not installed va=0x%llx reason=vtable_not_resolved",
        static_cast<unsigned long long>(kVtableVA));
    return "mc_values: the motion-controller vtable did not resolve (see the [NEVR.SCENARIO] mc device line)";
  }
  // A slot already ours is not written again (a second write is refused by the manager), so a retry after a refusal installs only what is missing.
  const bool wasComplete = validIn && inputIdIn && inputStateIn;
  validIn = validIn || HookSlot(vtable, kValidSlot, kValidVA, &g_validOriginal, reinterpret_cast<void*>(&ValidDetour), "scenario mc Valid");
  inputIdIn = inputIdIn || HookSlot(vtable, kInputIdSlot, kInputIdVA, &g_inputIdOriginal, reinterpret_cast<void*>(&InputIdDetour),
                                    "scenario mc InputID");
  inputStateIn = inputStateIn || HookSlot(vtable, kInputStateSlot, kInputStateVA, &g_inputStateOriginal,
                                          reinterpret_cast<void*>(&InputStateDetour), "scenario mc InputState");
  const int hooked = (validIn ? 1 : 0) + (inputIdIn ? 1 : 0) + (inputStateIn ? 1 : 0);
  constexpr int kSlotCount = 3;
  if (!wasComplete) {
    Log(hooked == kSlotCount ? EchoVR::LogLevel::Info : EchoVR::LogLevel::Warning,
        "[NEVR.SCENARIO] mc device slots hooked=%d of %d (a refused slot is named by its [NEVR.PATCH] line; off until the op enables it)",
        hooked, kSlotCount);
  }
  if (hooked != kSlotCount) return "mc_values: a motion-controller vtable slot was refused (see the [NEVR.PATCH] slot lines)";
  return {};
}

std::string Control(const ControlArgs& args) {
  const bool was = g_inputs.Enable(args.enable);
  if (was != args.enable) {
    Log(EchoVR::LogLevel::Info, "[NEVR.SCENARIO] mc device %s (Valid, InputID and InputState %s)", args.enable ? "scripted" : "original",
        args.enable ? "answer for LeftIndexTriggerAnalog and RightIndexTriggerAnalog" : "pass to the game's own functions");
  }
  for (std::size_t i = 0; i < nevr_scenario_mc::kInputCount; ++i) {
    if (!args.hasValue[i]) continue;
    if (g_inputs.Set(i, args.value[i])) {
      Log(EchoVR::LogLevel::Info, "[NEVR.SCENARIO] mc value name=%s id=0x%llx value=%.3f", kInputText[i],
          static_cast<unsigned long long>(nevr_scenario_mc::kTestIdBase + i), static_cast<double>(args.value[i]));
    }
  }
  return {};
}

}  // namespace nevr_mc_device
