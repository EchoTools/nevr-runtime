<!-- moved from ADR 0050, lines 142-170 (Q3): Per-key field tables: type, bound, source -->
### 5. The fields

`id` (#1 to #5) is the request id the client draws (`item_use_rules.h` `DrawRequestId`, the mix re-expressed from `nevr_ec::WatchUses`: tick, process id, use count and kind mixed).
It is 1 to 4294967295: Cat's ring is zero-filled, so an id of 0 is never "first" and has no effect (`FirstTime`).

| Message | Key | Type | Bound | Source |
| --- | --- | --- | --- | --- |
| `item_use` | `item` | word | `veil`, `point`, `teleport`, `overcharge` | the item-use relay's carried items (`item_use_rules.h` `kItems`, the "VPTO" set) |
| `item_use` | `id` | integer | 1 to 4294967295 | `DrawRequestId`, `FirstTime` |
| `veil`, `point`, `teleport`, `overcharge` | `id` | integer | 1 to 4294967295; the id of the `item_use` it answers | the item-use server's outcome for a use it took (`item_use_rules.h` `ServerRule`) |
| `drone_killed` | `kill` | integer | 0 to 65535: the server's kill count, low 16 bits | Cat's `VeilNet_DroneKilled` (`g_kills << 16`; not in this tree) |
| `drone_killed` | `drone` | integer | 0 to 65535: the drone's damageable index | Cat's `VeilNet_DroneKilled` (`index & 0xffff`; not in this tree), `ClientResult::drone` |
| `medigun_beam`, `medigun_state` | `slot` | integer | 0 to 15: the beam owner's heal-bubble slot | `SlotOfBubble` (16 slots), `g_local_slot` |
| `medigun_beam`, `medigun_state` | `on` | flag | | `SendMedigun` (bit 16 of Cat's id) |
| `medigun_beam`, `medigun_state` | `seq` | integer | 0 to 32767 | `SendMedigun` (`g_seq & 0x7fff`, bits 17 to 31) |
| `rules_ask` | `rule` | word | `loadout`, `series10_only`, `rate`, `pause` | `Tick`'s ask: `WANT_CHASSIS`, `WANT_RATE`, `WANT_PAUSE`, else a LOADOUTS value |
| `rules_ask` (`rule` `loadout`) | `loadout` | word | `all`, `classic`, `new` | `kLoadoutAll`, `kLoadoutClassic`, `kLoadoutNew` |
| `rules_ask` (`rule` `series10_only`, `pause`) | `on` | flag | | bit 0 of the ask (`WANT_CHASSIS`, `WANT_PAUSE`) |
| `rules_ask` (`rule` `rate`) | `quarters` | integer | 1 to 10, the steps of `kRateSteps` | `RateStep`, `Handle`'s check against `kRateSteps` |
| `map_ask`, `map_switch` | `map` | integer | 0 to 3, below `kMapCount`: DYSON, COMBUSTION, FISSION, SURGE (`kMapNames`) | `MapIndexValid`, `WANT_MAP` |
| `rules` | see the next table | | | `match_control::RulesWord`, `kRoundTotal` |
| `overcharge_use` | `damageable` | integer | 0 to 4294967294: the sender's own player's damageable handle (slot index in the low 16 bits, its generation above), the one the use marker is a heal of; 4294967295 is refused (`out_of_range`) | `Hooked_Heal` (`g_self_index = index & 0xffff`), `SlotDamageable` |
| `overcharge_link`, `overcharge_unlink` | `damageable` | integer | 0 to 4294967294: the TARGET's damageable handle, the teammate the cone linked or let go; 4294967295 is refused (`out_of_range`) | `ConeFilter`, `LinkState(dcs, index, linked)` |
| `overcharge_use` | `dr_permille` | integer | 0 to 999 | `Marker::drPermille` (`v / 1000`, `v` at most `kValueMax`) |
| `overcharge_use` | `seconds` | integer | 0 to 999 | `Marker::seconds` (`v % 1000`) |
| `overcharge_link` | `dr_permille` | integer | 0 to 999 | `UseState::drPermille`, `LinkMarker` |
| `overcharge_link` | `seconds` | integer | 1 to 999: the use's seconds left | `LeftSeconds` (at least 1) |
| `overcharge_use`, `overcharge_link` | `rez` | flag | | the rez flag, `kRezFlag` |


<!-- moved from ADR 0050, lines 187-198 (Q3): rules key table with Cat's bit positions -->
| Key | Type | Bound | Cat's 'G' bits | Source |
| --- | --- | --- | --- | --- |
| `loadout` | word | `all`, `classic`, `new` | 0 to 1 | `kLoadoutMask`; Cat reads 3 as ALL, this record refuses it |
| `series10_only` | flag | | 2 | `kChassisShift` |
| `pause` | word | `off`, `on`, `resuming` | 3 to 4 | `kPauseShift`, `kPauseMask`, `rules::Pause`; Cat reads 3 as off, this record refuses it |
| `payload_map` | flag | | 5 | `payload_speed::kMapShift` |
| `driving_to_checkpoint` | flag | | 6 | `kSkipShift` (`RulesWord::skipping`) |
| `pause_queued` | flag | | 7 | `kPauseQueuedShift` |
| `point_rate` | integer | 1 to 10 (quarters) | 8 to 15 | `kRateShift`; the server holds a `kRateSteps` value, `rules::kRateDefault` after `ResetRules` |
| `payload_speed` | integer | 1 to 10 (quarters) | 16 to 23 | `payload_speed::kSpeedShift`; as `point_rate` |
| `round_total_s` | number | finite, 0 to `kMaxRoundSeconds` (1.0e6), and exactly a 32-bit float | Cat's 'R' `id`, the float's bits | `rules::kRoundTotal`, `match_control::Parts` |


<!-- moved from ADR 0050, lines 204-209 (Q3): round_total_s meaning and float conversion rule -->

`round_total_s` is the RULES page's T, POINT UNLOCK in minutes times 60 plus CAPTURE TIME in seconds; 0 is unset, the
map's own (the comment above `g_rules_total`). The server writes the float's value; a receiver converts the number to a
float and refuses one that does not convert back to the same number. A client applies the message as Cat's client
applies 'G' and 'R' (`match_control::Apply`, `ApplyRoundTotal`).
