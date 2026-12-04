#pragma once
// Drone bullet muzzle: where a drone's bullet starts, from the drone's transform and the shot velocity (#2337). This header is the whole
// rule, for both builds: the muzzle offset, the back-off cap, the running frame time and its clamp, and the spawn. It reads no memory and
// calls nothing of the game's, so it needs no Env. The hooks that feed it are runtime/combat/bindings/drone_observers.cpp on PC (FrameBefore, WorldTeleportHook)
// and quest/combat/dronemuzzle.cpp on Quest (the frame tick, the teleport continuation); each keeps its own clock, its own read of the pose
// and its own log lines. The PC GTest (runtime/tests/test_dronemuzzle_rules.cpp) and the Quest host test (quest/tests/dronemuzzle_test.cpp)
// both compile this one definition.
//
// What is the game's and what is ours. Each fact below with a game counterpart is cited to the ReVault reconstruction it rests on
// (project echovr, binary echovr.exe; node id and the grade of its submission, H, M or L); combat/drone/drone_muzzle_targets.h holds the
// same nodes as a table, and its GTest (combat/drone/tests/drone_muzzle_targets_test.cpp) checks MuzzleMove's aim basis against
// AttackTarget's arithmetic as node 100895213 gives it. Everything else in this header is our runtime's own value, said so where it is
// declared: the muzzle offset kMuzzle, the back-off cap kBackMax, the frame-time average FrameDt and its clamp ClampDt, and the 1e-4 guards.
//
// The game's code on this path, PC (echovr.exe, image base 0x140000000):
//   CR15NetAutoTargetCS::AttackTarget     0x140caf9b0, node 100895213 (M). Builds the aim basis from the unit direction f to its target
//                                         (0x140caffc2..0x140cb0022): row 0 is (fz, 0, -fx) unscaled, row 1 is (fy * -fx, fz*fz + fx*fx,
//                                         -(fz * fy)) divided by its length, row 2 is f. The shot velocity is speed * f (the speed at
//                                         [entry+0x74], 0x140cb0054..0x140cb0089), so v / |v| is f for a positive speed. Its frame delta is the
//                                         float at +0x3c of the clock [[this+0x80]+0x10], or, when that is 0, of GlobalClock 0x1404f3950's
//                                         [0x1420a00e8] (node 100895248, H) (0x140cb0027..0x140cb003c); it divides by both lengths with no
//                                         guard.
//   CR15NetAutoTargetCS::FireBulletLocal  0x140ce2550, node 100895215 (M) (cs, handle, velocity, remote). Its call at 0x140ce27e3 to `get`
//                                         0x1403c4470 (node 100895257, M) reads the bullet's spawn pose, which is the drone's root, and is not
//                                         changed. Its call at 0x140ce2806 to 0x140519e00 (node 100895255, M; a pose compose, the tree's name
//                                         WorldTeleport is KNOWN-WRONG #3002) takes a copy of that pose; bindings/drone_observers.cpp detours
//                                         that one call (WorldTeleportHook), which applies MuzzleMove to the copy's position. FireBulletLocal
//                                         then calls CR15NetBulletCS::FireBullet 0x140ce2020 (node 100895201, M) at 0x140ce286a.
//   CR15NetAutoTargetCS::FireBulletNetwork 0x140ce2a00, node 100895259 (M): the other caller of FireBulletLocal (fourth argument 1).
//   CR15NetFollowPlayerCS::Update         0x140d65cb0, node 100895207 (H): bindings/drone_observers.cpp's FrameBefore takes the host frame
//                                         interval there (QPC) and feeds FrameDt. Its call rate is NOT ESTABLISHED (no measurement exists;
//                                         combat/drone/drone_follow_targets.h, FREQUENCY).
//
// Not in the game's code on this path: an offset from the drone's root to a muzzle. FireBulletLocal hands FireBullet the pose `get`
// returned (drone_muzzle_targets.h), so the stock bullet starts at the root, and the offset exists only in our detour. Searched for the
// three kMuzzle values as instruction immediates (0x37c9539c, 0x3d9ae600, 0x3e16d15b): searched 1041 of 1041 binaries in project echovr,
// no hits. That search does not see a float loaded from data, and a muzzle position held in the drone gun's model data is not code, so
// whether the game holds these values is NOT ESTABLISHED; they stay our runtime's values, which a headset run measures.
//
// The guard `!(len >= 1e-4f)` leaves the pose alone for a NaN velocity as well as a short one (#2337: moving a pose by NaN is never
// gameplay); the game has no such guard (AttackTarget above).
//
// The game's code on this path, Quest (libr15.so, ReVault binary 576). Every address is a VA: libr15.so's ELF vaddr + 0x100000.
//   CR15NetAutoTargetCS::AttackTarget     VA 0x220b8c4. Builds the aim matrix at sp+0x28..0x48 from the unit aim: row 0 is (uz, 0, -ux)
//                                         unscaled, row 1 is Z x X / |X| (the division at 0x220bbdc), row 2 is Z. It calls FromRotationMatrix
//                                         through thunk 0x1005370 (call at 0x220bc08). ReVault names that thunk thunk_FUN_0140ad54; the
//                                         target was not resolved here. The drone's rotation is set at once (0x220bc40) when the flag at
//                                         [[this+0x130]+0x80]+0x368 is set, and queued otherwise (0x220bcdc).
//                                         Fire timer: the frame delta is the float at +0x3c of the clock object, read at 0x220bc60
//                                         (`ldr s0, [x0, #0x3c]`). It is added to the record's timer (+0x78) and compared with the fire rate
//                                         (+0x6c) at 0x220bc74. When the timer is reached it is cleared and FireBulletLocal is called (0x220bca8).
//                                         Speed: the record's speed (+0x74) multiplies the aim at 0x220bc88..0x220bca0, so the velocity is
//                                         speed times the unit aim. A negative speed reverses the velocity.
//   The drone's weapon record is 0x90 bytes: an ushort index from the table at [this+0xc8], the base at [this+0xf8]. The three setters write
//                                         the fields this module reads: SetFireRate (VA 0x220cde4) writes +0x6c, SetBulletDamage (VA 0x220cdbc)
//                                         writes +0x70, SetBulletSpeed (VA 0x220cd94) writes +0x74 (each has `mov w10, #0x90` and `madd`).
//   CR15NetAutoTargetCS::FireBulletLocal  VA 0x220bff8. Takes the velocity in s0..s2, stored at sp+0x1e0 and passed as x4 (0x220c268). The
//                                         drone's transform is read by the call at 0x220c208 (`bl 0x0103d910`, with x0 = this+0x130 and w1 = the
//                                         32-bit field at rec+0x7c), result at sp+0x108. WorldTeleport's pose argument (sp+0xe0) is a copy of
//                                         sp+0x108 (0x220c20c..0x220c224), and FireBullet's x3 is sp+0x108 too. The 32-byte pose passed to WorldTeleport is at sp+0xe0 (call 0x220c228, return
//                                         0x220c22c). FireBullet is called through PLT stub 0x1038c20 (call 0x220c2a0, return 0x220c2a4) with x3 =
//                                         sp+0x108 (read as a rotation at 0x220ca20), x4 = the velocity, x5 = 0 (`mov w5, wzr` at 0x220c270),
//                                         x6 = 0 (0x220c27c) and s0 = rec+0x70 (0x220c29c).
//   CR15NetBulletCS::FireBullet           VA 0x220c9c4. Tests x5 with cbz at 0x220ca44, and w22 (copied from w5 at 0x220ca10) with cbz at 0x220cacc.
//                                         w5 == 0 takes the path that reads this+0x1a0 and this+0x1a8 (0x220ca5c, 0x220cadc). That path is the
//                                         local player's, as those reads suggest; no symbol confirms it.
//                                         +0x134 is the bullet's spawn position: FireBullet stores the position of the pose that 0x0103d910
//                                         returns for the record's fields +0x30 and +0x38 (the call at 0x220cb34, the stores at 0x220cb40..0x220cb4c).
//                                         Where those fields are set was not traced, so it is not shown that they hold the pose WorldTeleport set.
//                                         FireBullet also writes rec+0xd0 = -1.0 (`mov w8, #0xbf800000` at 0x220ccb0, `str w8, [x24, #0xd0]` at
//                                         0x220cce8): the value UpdateMovement tests for a bullet's first step (see the clock note below).
//   CR15NetGunCS::ComputeMuzzleXF         VA 0x22529d0. Called at two sites, 0x2252f64 and 0x2255560 (xrefs of thunk 0x10136a0). Neither is on the
//                                         drone's chain: Update (VA 0x220aeb0) calls AttackTarget, and FireBulletLocal is called by AttackTarget and
//                                         by FireBulletNetwork (VA 0x220ac80). So it is not this rule.
//
// Not shown by the Quest code read: the three constants below, the back-off cap, and which gun the bullet's pose comes from. The drone record
// carries a CComponentHandle<CR15NetGunCS> copied at 0x220c250..0x220c298, so the drone gun's own transform may be the real muzzle. That is a
// lead, not a finding.
//
// The spawn rule, our runtime's. With v the shot velocity (FireBulletLocal's velocity):
//   Z = v / |v|
//   X = (z2, 0, -z0) / |(z2, 0, -z0)|: AttackTarget's row 0 (node 100895213) with its length divided out; (1, 0, 0), our guard, when
//       that length is <= 1e-4
//   Y = Z x X: AttackTarget's row 1 (node 100895213) for that X
//   spawn = root + kMuzzle[0] X + kMuzzle[1] Y + kMuzzle[2] Z - min(|v| dt, kBackMax) Z
// root is the pose's position. dt is the running average of host frame intervals (FrameDt and ClampDt below). The basis is built from v, not from the
// pose's quaternion, because the rotation write may be queued (0x220bcdc) and whether the queue drains before the pose is read (0x220c208) was
// not read.
//
// The Quest game reads its frame delta from the game space's clock: [[space+0x10]+0x3c], with space = [this+0x80] (AttackTarget 0x220bc44..0x220bc48,
// the float read at 0x220bc60). It calls GlobalClock() only when [space+0x10] is 0 (UpdateMovement 0x22242cc..0x22242e0). That call is the
// thunk at 0xfd4860, a GOT jump to 0x1907720, which loads `ldr x0, [0x386cb30]`. The time scale is read through one GOT word (VA 0x3812618,
// loaded at 0x22242f8; the float it points to is read at 0x2224318), and the step is the delta times the scale (0x2224414).
// The Quest module keeps main's clock on purpose and does not read the game's clock. It could read the delta from the `gs` that
// nevr_combat_dm_teleport already receives: FireBulletLocal passes [this+0x80] to WorldTeleport (x0 at 0x220c21c; the value comes through the
// thunk at 0xfe2f50, which jumps to GetST 0x18ff2fc, a bare ret), so no new address is needed. Switching to the game's clock is #2036's
// decision. dt here is a running average of host frame intervals (FrameDt, weights 0.9 and 0.1; 1/90 s until the second tick;
// CLOCK_MONOTONIC in dronemuzzle.cpp, QueryPerformanceCounter in bindings/drone_observers.cpp), clamped by ClampDt. kBackMax is our
// runtime's cap; the code read does not show one.
#include <math.h>

#include <cstdint>

namespace nevr_dronemuzzle {

// The drone gun's muzzle offset, in the aim basis built from v: x along X, y along Y, z along Z, metres. Our runtime's values, not the
// game's: the game's code on this path has no muzzle offset (the stock bullet starts at the drone's root), and whether the game's data
// holds these values is NOT ESTABLISHED (see above). They put the bullet's start ahead of the drone's root, at its gun; they are kept as
// the runtime has them so a player sees no change, and a headset run measures the bullet's start against them.
constexpr float kMuzzle[3] = { 0.000024f, 0.075634f, 0.147283f };
// m a bullet may start behind the muzzle: our runtime's cap, not read from the game (the game's code on this path moves no pose back). It
// bounds the back-off below, so a fast shot on a slow frame cannot start the bullet inside or behind the drone.
constexpr float kBackMax = 0.25f;

// Our runtime's frame-time average, not the game's clock (the game reads its delta from a clock object, AttackTarget above): a host frame
// time in (1/240, 0.1) s feeds the running average 0.9 / 0.1; anything else (a stall, a duplicate tick) leaves it.
inline float FrameDt(float avg, float dt) { return dt > 1.0f / 240.0f && dt < 0.1f ? avg * 0.9f + dt * 0.1f : avg; }

// Our runtime's frame-time clamp, 1/120 s to 1/30 s: the back-off is one frame's travel at a rate between 30 and 120 frames a second.
inline float ClampDt(float dt) { return dt < 1.0f / 120.0f ? 1.0f / 120.0f : dt > 1.0f / 30.0f ? 1.0f / 30.0f : dt; }

// The spawn: the pose's position moved by kMuzzle in the aim basis (Z = aim, X = (z, 0, -x) / |..|, Y = Z x X), then back along the
// aim by min(|v| dt, kBackMax). dt is ClampDt(frameDt). False, with out left as it was, when |v| < 1e-4 or v is NaN.
inline bool MuzzleMove(const float* root, const float* v, float frameDt, float* out) {
    const float len = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (!(len >= 1e-4f)) return false;
    const float z[3] = { v[0] / len, v[1] / len, v[2] / len };
    const float xl = sqrtf(z[2] * z[2] + z[0] * z[0]);
    const float x[3] = { xl > 1e-4f ? z[2] / xl : 1.0f, 0.0f, xl > 1e-4f ? -z[0] / xl : 0.0f };
    const float y[3] = { z[1] * x[2] - z[2] * x[1], z[2] * x[0] - z[0] * x[2], z[0] * x[1] - z[1] * x[0] };
    const float dt = ClampDt(frameDt);
    const float back = len * dt > kBackMax ? kBackMax / len : dt;
    for (int i = 0; i < 3; ++i) {   // `p[i] += ...`: the offset summed first, then added (same float result)
        out[i] = root[i];
        out[i] += kMuzzle[0] * x[i] + kMuzzle[1] * y[i] + kMuzzle[2] * z[i] - v[i] * back;
    }
    return true;
}

// Whether the WorldTeleport detour moves the shot's pose: only at the one call inside FireBulletLocal (its return address,
// muzzleReturn), and only while a shot is in progress (velocity set by the FireBulletLocal hook). Another caller of WorldTeleport
// returns a different address, so it keeps its pose.
inline bool MuzzleShotGate(std::uintptr_t returnAddress, std::uintptr_t muzzleReturn, const float* velocity) {
    return returnAddress == muzzleReturn && velocity != nullptr;
}

}  // namespace nevr_dronemuzzle
