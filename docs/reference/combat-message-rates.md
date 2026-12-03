<!-- moved from ADR 0050, lines 229-244 (Q3): When each message is sent: frequency table -->
### 7. How often, and the host's bound

| Message | When it is sent |
| --- | --- |
| `item_use` | once per local use (the relay's `OnFrame` reads only the teleport counter, once per frame; the veil's and the point's uses come from the cooldown node, one call per use); the real rate is the tac mods' cooldowns, not read |
| `veil`, `point`, `teleport`, `overcharge` | once per `item_use` the server took, to each other peer |
| `drone_killed` | once per drone death on the server |
| `medigun_beam` | on each beam on and off, and once per 1000 ms while on (the trigger's resend); a beam unheard for 2500 ms ends (`OwnerOn`) |
| `medigun_state` | once per `medigun_beam` the server took, to each other peer |
| `rules_ask` | once per podium press (the mailbox's request count changes) |
| `map_ask` | at most once per 1500 ms (`MapSwitchEvent`) |
| `rules` | on each change of the server's state (a taken ask, a PAUSE step such as the end of `RESUME_MS`, a payload-map change, a new session's `ResetRules`) and once to each peer the server greets (`GreetBook`) |
| `map_switch` | once per switch (`g_map_announce` is cleared after one send) |
| `overcharge_use` | once per POWER BOOST use |
| `overcharge_link`, `overcharge_unlink` | when a target's linked state flips, at most once per `kLinkMinMs` (250 ms) per target, only within `kUseWindowMs` (30 s) of the client's own use (`ConeDecide`, `LinkMarker`); the targets are those of `ConeTable`, `kBubbles` (8) bubbles of `kLinksPerBubble` (8) each, 64 in all, and `ConeFilter` fills it for every POWER BOOST bubble the client's game checks, not only the client's own |
