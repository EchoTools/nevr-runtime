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
- `damage` (dedicated server only; `slot`: the target's player slot, 0 to 15; `amount`: a finite number above 0; `source`: the damage
  source's symbol, a nonzero `"0x..."` hex string; `part`: optional, `torso` (default), `head`, `arm` or `leg`) gives one player that
  damage through the game's own `CR15NetDamageableCS::ProcessDamageServer` (`0x140d29770`), on the game thread, never by a write to the
  pools (`scenario/damage_op.cpp`; the rules and the disassembly reads, graded, in `scenario/damage_op_rules.h`). It goes to the
  server's control endpoint (the server's own `[NEVR.SCENARIO] control listening on 127.0.0.1:<port>` line), for example
  `tools/scenario/control.py --port <port> '{"op":"damage","slot":0,"amount":25,"source":"0x41d2d7311b3a020c"}'`.
  - **Naming the target.** `slot` is the index in the game object's player-slot table (`+0x138`, 16 entries), the slot the game's damage
    handlers resolve a hit's target from. No other log line names that index, so every reply and record of the op carries `occupied`,
    the slots that hold a player: send a slot that is empty (15, in a small match) first, and its refusal lists the occupied ones
    without applying anything.
  - **What runs.** The slot's damageable is found the way the game's handlers find it, through the shooter lookup's edges
    (`CPlayerSlot::GetPosition`, then the damageable system's virtual lookup with `R14NetDamageable`), and the system is the one the
    game last enabled and has not disabled since (`CR15NetDamageableCS::OnEnabledAfterComponents` and `OnDisabledBeforeComponents`,
    recorded and forgotten by their pass-throughs, which only a scenario build installs), else the one the apply
    pass-through last ran on, so the op needs `combat.overcharge` on the server and no prior hit. The call
    enters OVERCHARGE's pass-through when it is installed, so the target's reduction and cheat death apply as for a real hit; the
    shooter's bonus, `ComputeDamageMultiplier`, the row's attacker fields and `ApplyDamageAndNotify`'s sync step after the call are not
    applied, and the op calls the function where `ApplyDamageAndNotify` would not: for a damage of 2^-21 or less, and for a stats record
    whose byte `+0x18` has bit `0x10`. The fifth argument is the part's word as `ApplyDamageAndNotify` passes it for a player (`torso` `0xe32dc7ced69d57bf`, `head`
    `0xc8c33e4832761fb4`, `arm` `0xc8e8d0b1a891f0e7`, `leg` `0xc8e8d0b1a89ce7ed`), the damageable's kind for any other.
  - **Reply.** `{"ok":true,"slot":0,"damageable":"0x<8 hex>","amount":25.0,"source":"0x<16 hex>","part":"torso",
    "part_symbol":"0x<16 hex>","pass_through":true,"before":{"shield":<f>,"health":<f>,"dead":false},
    "after":{"shield":<f>,"health":<f>,"dead":<bool>},"occupied":"0"}`, or `{"ok":false,"error":"damage refused (<reason>): <meaning>"}`.
  - **Records**, tag `NEVR.SCENARIO`. Info `damage applied slot=<n> damageable=0x<8 hex> amount=<f> source=0x<16 hex> part=<name>
    part_symbol=0x<16 hex> pass_through=on|off shield_before=<f> health_before=<f> shield_after=<f> health_after=<f>
    dead_after=true|false occupied=<slots> (...)`, the pools read back from the row (`shield` is the row's first pool, `+0x1c`, `health`
    its second, `+0x20`, as `RowVitals` names them; the game's own names are not established). Warning `damage refused slot=<n>
    reason=<token> occupied=<slots|none> (...)`, reasons `not_server`, `not_game_thread` (in the reply only, after the 120 s wait: the
    frame queue is drained by whichever thread reaches the per-frame dispatcher, and the op asks again until the game-loop thread runs
    it), `no_damageable_system`, `lookup_not_installed`,
    `prologue_mismatch`, `empty_slot`, `no_damageable`, `already_dead`, and `faulted` (a read or the call faulted: whether damage was
    applied is unknown).
