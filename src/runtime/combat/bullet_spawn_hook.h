#pragma once

// The one detour on the bullet system's spawn, CR15NetBulletCS::FireBullet (echovr.exe 0x140ce2020; the name is
// quest/combat/bullet_velocity_guard_targets.h's PC note), which the combat module's drone observers need (#2336).
// Revault reconstructs the function as node 100895201 (confidence M, 277 instructions). The facts in the comments on Call and on
// the filters are that node's read. Its unresolved parts are the virtual calls at slots 0x1d8 and 0x200, and two callees known
// only by a generic name.
//
// The drone observers (bindings/drone_observers.cpp) set the After filter. That file is outside the node's read, so this header
// does not say what the filter writes. The After filter runs after the game's whole function. The record the spawn made is found
// through the system's table at sys+0xC8 (the node's cs), keyed by (index & 0xffff). Whether the spawn's event dispatch or its tail
// call changes that record before the After filter runs is not checked.
//
// Every combat write passes the write gate (write_gate.h), which refuses a second detour on bytes HookGuard already records.
// So the detour is installed once, by whichever module asks first. Each kind of filter is one slot: a set replaces the filter in
// it, and a clear empties it. A drop filter that returns true skips the game's FireBullet (its record write, its event dispatch and
// its tail call) and the After filter.

#include <cstdint>

namespace nevr_combat::bullet_spawn {

/// FireBullet's RVA in the supported echovr.exe build, and the first bytes the detour checks before it writes (MOV
/// [RSP+0x10],RBX; PUSH RBP,RSI,RDI,R12,R13); the node's read finds these bytes at the address.
inline constexpr std::uintptr_t kRva = 0xce2020;
inline constexpr std::uint8_t kPrologue[12] = {0x48, 0x89, 0x5c, 0x24, 0x10, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55};

/// One call's arguments, as the game's FireBullet reads them (the node's read; see the file's top comment).
struct Call {
  std::uint8_t* sys;      // the bullet component system (the node's cs)
  std::uint64_t index;    // the spawn's index: its low 16 bits key the record through the table at sys+0xC8, with no bound check there;
                          // the virtual calls use its low 32 bits
  void* ref;              // the spawn reads 0x4C bytes from it
  float speed;
  const void* pose;       // the spawn reads 16 bytes from it
  const float* velocity;  // the spawn reads 3 floats and normalises them; the game's code has no zero guard there
  int remote;             // the spawn branches on zero and non-zero; it stores only bit 0 of remote, as flag bit 1
  std::uint32_t flags;    // the spawn reads only bit 0
};

/// Before the game's spawn: true drops the bullet. The game's FireBullet is then not called, so its record write, its event
/// dispatch and its tail call are skipped, and no After filter runs.
using DropFilter = bool (*)(const Call& call);
/// After the game's spawn.
using AfterFilter = void (*)(const Call& call);

/// Sets (or, with null, clears) the filter. The first set installs the detour at gameBase + kRva: it checks kPrologue and
/// the write gate first, and on either failure installs nothing and returns false, with a Warning that names why. A set
/// while the detour is in place only stores the filter. `module` names the caller in the log line. Clearing the last
/// filter removes the detour.
bool SetDrop(std::uintptr_t gameBase, DropFilter filter, const char* module);
bool SetAfter(std::uintptr_t gameBase, AfterFilter filter, const char* module);

/// True while the detour is in place.
bool Installed();

}  // namespace nevr_combat::bullet_spawn
