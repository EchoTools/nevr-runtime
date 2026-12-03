<!-- moved from ADR 0052, lines 285-297 (Q3): hand op semantics and addresses (hand_pose, mc_values, team_ready, vr_hands); lookup reference -->
- `hand_pose` pins or logs the hand input of the game's single mouse-driven hand and masks the mouse while it pins
  (hand_pose.cpp); its `track` fields write the pose the two VR pose readers (`0x14072C6D0`
  orientation, `0x14072C780` position) return, and its `bind` field binds the motion-controller input device at index 0;
- `mc_values` (`enable`: required boolean; `values`: optional `left_trigger` and `right_trigger`, numbers from 0 to 1) scripts the
  motion-controller device 'mc' (`scenario/mc_device.cpp`, rules in `scenario/mc_device_rules.h`). The op installs three handlers on
  its first use, in the class's own vtable `0x141DC0D90` through `PatchSlot` (ADR 0034): Valid (slot 1, `0x14154E190`), InputID (slot 4,
  `0x140F9B0B0`) and InputState (slot 7, `0x140F9B390`, which returns its float in XMM0). A slot that does not hold the game's function is
  refused. Enabled, Valid is true for every caller except the game's input device scan (`0x140F98580`, 662 bytes: it indexes a bitmap with the device's index, `-1` for the unbound 'mc', and crashes at `0x140F9863B`), which gets the game's own answer. InputID answers test ids `0x7000` and `0x7001` for `LeftIndexTriggerAnalog` (`0x7e9eef8335491dbf`) and
  `RightIndexTriggerAnalog` (`0xb69dace29a5a846d`), the two names the tac mod's script `mp_combat_ability_core`
  (`4b65d1b009973281`) reads from 'mc', and InputState returns the op's values for them. Disabled, every call passes to the game's own
  function. It logs `[NEVR.SCENARIO] mc device slots hooked=3 of 3`, one line per enable change and per value change, and once the
  first Valid, InputID and InputState answer for each name, so a run shows whether the script reached the device. The hand's own
  grip and trigger reads of the mouse-driven hand do not go through the device: they look up `FUN_14049D990`'s container (echovr.exe, read
  in ReVault), and with bit 20 set the grip getter `FUN_14073FB30` returns 1.0 when `[rec+0x6A4]` is nonzero, which is the word
  `hand_pose`'s `grip` field writes;
- `team_ready` sends the team's ready event on the game's broadcaster, which a combat round needs to go live.
- `vr_hands: true` with `vr_hands_stage: 1 | 2 | 3` (cumulative) patches the hand path's tests of bit 20 so that those functions
  read the game as in VR while the renderer, the init and every other reader see bit 20 set (vr_hands.cpp,
  16 sites, each applied through `nevr_checked_patch`: bytes checked, a mismatch skipped and logged, one line per site and an N of
  M). The site list and its bytes are a read of echovr.exe's listing, each byte string confirmed with a memory read in ReVault; the
  replacement bytes are derived from them, not read.
- `press_buttons` (`buttons`: a nonzero 32-bit ovrButton mask, `polls`: 1 to 600) sets those bits in the input state the game reads from
  `ovr_GetInputState`, for that many successful polls (about one per frame), then lets go (`scenario/button_press_rules.h`). It
  installs the one input filter hook (`patch/input_filter_hook.h`) on its first use and logs
  `[NEVR.SCENARIO] press_buttons armed buttons=0x<mask> polls=<n>`. It is the path a real press takes, so it can move the game's use
  counters that `ability_activate` (which sends the use message and skips the input) cannot. It reaches no script in a `-windowed` boot, where the poll never runs (ADR 0052 "The input path"); use `mc_values` there.
