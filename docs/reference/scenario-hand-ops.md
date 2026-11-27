<!-- moved from ADR 0052, lines 285-297 (Q3): hand op semantics and addresses (hand_pose, mc_values, team_ready, vr_hands); lookup reference -->
- `hand_pose` pins or logs the hand input of the game's single mouse-driven hand and masks the mouse while it pins
  (hand_pose.cpp); its `track` fields write the pose the two VR pose readers (`0x14072C6D0`
  orientation, `0x14072C780` position) return, and its `bind` field binds the motion-controller input device at index 0;
- `mc_values` sets the values the motion-controller device's `InputState` answers for its six input names
  (mc_device.cpp). The hand's own grip and trigger reads do not go through that array: they look up
  `FUN_14049D990`'s container (echovr.exe, read in ReVault), and with bit 20 set the grip getter `FUN_14073FB30` returns 1.0
  when `[rec+0x6A4]` is nonzero, which is the word `hand_pose`'s `grip` field writes;
- `team_ready` sends the team's ready event on the game's broadcaster, which a combat round needs to go live.
- `vr_hands: true` with `vr_hands_stage: 1 | 2 | 3` (cumulative) patches the hand path's tests of bit 20 so that those functions
  read the game as in VR while the renderer, the init and every other reader see bit 20 set (vr_hands.cpp,
  16 sites, each applied through `nevr_checked_patch`: bytes checked, a mismatch skipped and logged, one line per site and an N of
  M). The site list and its bytes are a read of echovr.exe's listing, each byte string confirmed with a memory read in ReVault; the
  replacement bytes are derived from them, not read.
