# The eight-weapons check

The criterion: the eight weapons that fired at 6.20.0-dev.156 keep firing — Pulsar, Nova, Comet, Meteor, Protostar, Quark, Blazar and Starburst. No piece in this release builds the eight-weapon set; the check is that it has not regressed. The smoke-checklist row is I19.

## The check

In a private combat match, with the loadout rule that lists all eight guns, fire each of the eight in turn and record, per gun, whether it fires and whether its impact shows. Then cycle the weapons and the tac-mod/ordnance slots and stand on a capture point — the other passes the dev.156 run made.

## Why this is a manual check

No test in the tree fires a weapon, and no runtime line proves a shot. The observation is the record; checklist rule 4 says so for a row whose proof cell names the observation. One runtime line corroborates the weapon list where the rule cuts it (below).

## Setup

- A PC client on the release build.
- A private combat match, map loaded.
- The loadout rule ALL. The runtime's RULES page 2 LOADOUTS rule limits each gear list: CLASSIC keeps its four stock items and NEW the newer ones; a server without the rule is ALL (`git show 9bf548e52^:src/runtime/combat/veilnet.cpp`, the RULES mailbox comment). Record the rule the match ran under and the `combat.*` settings.
- Read the equipment station's grids first (smoke row I18). A station that cannot change a slot does not block this check when the weapons can still be cycled, but it is recorded: the dev.156 run passed weapon cycling with the station unable to change a slot.

## Steps

1. Enter the match and confirm the weapon list holds the eight guns. The runtime writes `weapon list: <n> weapon(s) (MEDIGUN <...>, LOADOUTS <...>)` only when its rule changes the list (`MedigunListFor` in `git show 9bf548e52^:src/runtime/combat/veilnet.cpp`), so the line corroborates when present and its absence is not a failure.
2. For each weapon, in the dev.156 order — Pulsar, Nova, Comet, Meteor, Protostar, Quark, Blazar, Starburst — equip it, fire once at a visible surface, and record: fires (projectile or muzzle effect), impact (sound or effect at the hit).
3. Cycle through all weapons once.
4. Cycle the tac-mod/ordnance slots once.
5. Stand on a capture point.
6. Record the per-gun table, the build's version line, the configuration, the tester and the start and end time.

## Evidence to record

A per-gun table: weapon, fired, impact sound or effect, notes. The observation is the evidence for every shot: no runtime line records one. Where a shot kills, the game writes its own kill line through `NWriteLog::WriteLog` (the variadic wrapper at `0x1400ebe50`, `src/combat/item_use/load_and_apply_item_targets.h`); the built-in filter hooks `CLog::PrintfImpl` (`0x1400ebe70`, `sdk/include/nevr/pc/address_registry.h`), and whether the wrapper's line reaches that hook is not established by any run recorded in this tree. Record the kill line if it appears — it is corroboration, not the proof.

## Ground truth (6.20.0-dev.156)

The ground truth is the recorded pre-release session at build `6.20.0-dev.156`; its run record is not in this tree, so this document restates the facts it left. Passed in that run: launch; create or join a private combat match and load the map; move; aim; draw and holster a weapon; all eight guns fire; cycle weapons; cycle tac-mod/ordnance slots; stand on a capture point. The impact-sound pattern it recorded: no impact sound on Nova, Protostar and Blazar; impact on Quark, Starburst, Comet and Meteor; Pulsar's impact sound is not in the record.

## Pass and fail

- PASS: all eight fire; weapon cycling, tac-mod/ordnance cycling and the capture-point step work.
- FAIL: a weapon that fired at 6.20.0-dev.156 does not fire; a crash; weapon cycling regresses.
- Recorded, not judged here: the impact sound per gun. The ground-truth session has three weapons without it; whether this release intends to change them is not decided by this check, and a change either way is a finding to record.
- Not covered: damage values (the balance feature changes them; this check is that the guns exist and fire), the server side's handling of weapon damage, and the tac-mod selection (smoke rows I06 and I08).

## Open questions

1. The release's feature record has no harness scenario or proving line for the eight weapons. Whether a must-not-regress feature needs either, or whether the smoke row and this document are its record, is open; this document does not decide it.
2. The ground-truth session's three missing impact sounds: whether they are in the release's scope belongs to the feature that serves the combat content, not to this check.

Sources: the runtime sources cited above; the pre-release session at 6.20.0-dev.156, whose record is not in this tree.
