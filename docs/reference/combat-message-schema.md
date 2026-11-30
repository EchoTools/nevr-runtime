<!-- moved from ADR 0050, lines 107-111 (Q3): Direction legend for the message table -->
### 4. The fifteen messages

Direction: C to S is client to server; S to all is the server to every peer of its match (`MatchView::peers`); S to
others is the same, without the peer whose request it answers (Cat's `Relay` skips `from`).


<!-- moved from ADR 0050, lines 116-133 (Q3): The fifteen-message table: ids, direction, sender rule, size -->
| # | Name | CSymbol64 | Replaces | Direction | Sender rule | Largest body (bytes) |
| --- | --- | --- | --- | --- | --- | --- |
| 1 | `nevr_combat_item_use` | `0x901a325648d9e307` | 'V' 'P' 'T' 'O', up | C to S | a client in the match, once its server states EchoCombat (`gate::SendAllowed`, `nevr_server_features`) | 37 |
| 2 | `nevr_combat_veil` | `0xc20415287cb531f8` | 'V', relayed | S to others | the server, for an item use it took | 17 |
| 3 | `nevr_combat_point` | `0x287dd9a66033b320` | 'P', relayed | S to others | as #2 | 17 |
| 4 | `nevr_combat_teleport` | `0x8d0b3b5e67c3e216` | 'T', relayed | S to others | as #2 | 17 |
| 5 | `nevr_combat_overcharge` | `0x4dc76acdb0cd3281` | 'O', relayed | S to others | as #2 | 17 |
| 6 | `nevr_combat_drone_killed` | `0x183e8372dfe2e8be` | 'K' | S to all | the server, when a drone's health runs out (Cat's `VeilNet_DroneKilled`, not in this tree; here `combat/drone/drone_killed.h`) | 28 |
| 7 | `nevr_combat_medigun_beam` | `0xb18c5cafeb0d9eb9` | 'M', up | C to S | a client holding MEDIGUN; the server takes it only with `combat.medigun` on (`g_medigun_on_server`), else `medigun_off` | 34 |
| 8 | `nevr_combat_medigun_state` | `0xd5200f5b944bddef` | 'M', relayed | S to others | the server, for a beam message it took; a client acts on it only while its server states MEDIGUN (`MedigunAllowedNow`) | 34 |
| 9 | `nevr_combat_rules_ask` | `0x908a2fa7953c8a85` | 'C' with a RULES or PAUSE ask | C to S | a client; the server takes it only with `combat.match_control` on (`g_match_control`), else `match_control_off`, and only in a private match (`SessionPrivacy`), else `not_private` | 38 |
| 10 | `nevr_combat_map_ask` | `0x15a7a0fd4fc56f13` | 'C' with `WANT_MAP` | C to S | as #9 | 9 |
| 11 | `nevr_combat_rules` | `0x287dd9a47a36b827` | 'G' and 'R' | S to all on a change; S to one peer when the server greets it | the server | 207 |
| 12 | `nevr_combat_map_switch` | `0x17b66ee6ea9eab66` | 'L' | S to all | the server, for a map ask it took | 9 |
| 13 | `nevr_combat_overcharge_use` | `0xca2d2426e40a287f` | the use marker, `[1e6, 2e6)` (+ rez) | C to S | a client whose player used POWER BOOST | 69 |
| 14 | `nevr_combat_overcharge_link` | `0x5b85e5a2088ca66f` | the link marker, `[2e6, 3e6)` (+ rez) | C to S | a client with a POWER BOOST use of its own within `kUseWindowMs`; the server refuses with `not_active` when the peer has no open use window and `table_full` for a 65th distinct target | 69 |
| 15 | `nevr_combat_overcharge_unlink` | `0x4d8806230b155c81` | the unlink marker, `[6e6, 7e6)` | C to S | as #14 | 25 |
