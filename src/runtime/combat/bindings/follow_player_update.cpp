// PC binding of CR15NetFollowPlayerCS::Update (the per-frame driver, PC VA 0x140d65cb0, RVA 0xd65cb0), body
// src/combat/drone/follow_player_update.cpp. Step A of the drone cutover: compiled into nevr_runtime, nothing installs it. The install is
// step B, behind combat.drone, and it is a full replacement of a per-frame function (ADR 0038): its call-rate measurement is
// debt under ADR 0038 decision 4, recorded with the install.
//
// Status: UNPROVEN, written from the PC disassembly; its import source is not in this tree, so no second reading is kept here.
// The body is compiled under a recorded departure (the commit's Decisions section): ADR 0050 section 10 keeps an unproven
// reconstruction out of this repository. The callee 0x140CE4F10 is named 'Follow' here (inferred from Quest) and
// 'BuildEntityCreatePacket' in revault; the fallback clock getter is named 'ClockFallback' in the body and 'get' in revault.
// Neither name is confirmed. This binding carries the body's names, which its test seam needs.
//
// ADR 0050 section 10: the prelude is included before the namespace, and the body is included inside a namespace of its own.
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>

#include "combat/pipeline_prelude.h"
// The offsets live at file scope (::nevr_combat_drone), as the body's host test includes them; the body's own include of this
// header inside the namespace is then a no-op (#pragma once).
#include "combat/drone/drone_follow_targets.h"

namespace binding_follow_player_update {
#include "combat/drone/follow_player_update.cpp"
}  // namespace binding_follow_player_update
