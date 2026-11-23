#pragma once

// The pins of the PC input path's one wrapper (S56, FINDING-S56a in the scratch directory of the seat): echovr.exe's
// fcn.141366220, the function the game's per-frame input poll calls (its one caller is fcn.14072eb50, at 0x14072edf4, which
// passes session 0x1420c77a0, controller mask 3 and the state at 0x1420c7ca0). The wrapper tail-calls the LibOVR export
// ovr_GetInputState through the slot 0x1420eb610, which the LibOVR loader fills (fcn.141360790 at 0x141361a19); while the slot
// is empty it zeroes the state and returns ovrResult 0xfffffc14.
//
// Read from the game's binary (ReVault echovr.exe, 2026-11-23): the 16 prologue bytes below and the 55-byte size with
// revault_read_memory 0x141366220 and revault_disassemble 0x141366220; the call and the slot's two xrefs in the finding.

#include <array>
#include <cstddef>
#include <cstdint>

namespace nevr_input::targets {

/// The wrapper's VA in the supported echovr.exe build (image base 0x140000000, so its RVA is 0x1366220).
inline constexpr std::uint64_t kOvrGetInputStateVa = 0x141366220;
/// The wrapper's size in bytes (revault_function: "size: 55").
inline constexpr std::size_t kOvrGetInputStateBytes = 55;
/// The slot the wrapper jumps through (MOV R9,[0x1420eb610]); the LibOVR loader writes it.
inline constexpr std::uint64_t kOvrGetInputStateSlotVa = 0x1420eb610;

/// The bytes checked before anything is written: SUB RSP,0x28 ; MOV R9,[slot] ; MOV RAX,R8 ; TEST R9,R9.
inline constexpr std::size_t kPrologueBytes = 16;
inline constexpr std::array<std::uint8_t, kPrologueBytes> kOvrGetInputStatePrologue = {
    0x48, 0x83, 0xec, 0x28, 0x4c, 0x8b, 0x0d, 0xe5, 0x53, 0xd8, 0x00, 0x49, 0x8b, 0xc0, 0x4d, 0x85};

}  // namespace nevr_input::targets
