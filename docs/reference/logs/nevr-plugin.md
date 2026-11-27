# `[NEVR.PLUGIN]` records

This doc holds the records of the `[NEVR.PLUGIN]` tag, and a new record of the tag is written here.

Plugin loader (discovery, lifecycle) and the lines plugins log through the host (`plugin=<id>`, Rule 15); one Warning `plugin_load plugin=<name> entry=<config entry name> file=<file> outcome=refused reason=<built_in\|blocked\|superseded> [replaced_by=<combat.* keys>] required=<bool>` per config entry that names a DLL the runtime refuses by name, matched after the OS's own name rules (trailing dots and spaces dropped, `.dll` appended to a name with no extension): the external EchoCombat DLLs `DroneFix.dll`, `PowerBoost.dll`, `VeilNet.dll` with `reason=built_in`; `NvrAssetPatches.dll`, `NvrXmlHttpFix.dll`, `NvrGpuRating.dll` with `reason=blocked` (refused until integrated), no `replaced_by`; `EchoCombatContent.dll` and `NvrContentOverlay.dll` with `reason=superseded` (built-in content pack and cargo labels replace them), no `replaced_by`; and `log_filter.dll` / `log-filter.dll` (N89, `reason=superseded`: built-in code replaces them), whose record keeps its older form `SKIPPED <file> - superseded by the built-in log filter. ...`; one table in `ext/builtin_plugin_table.h`; written at Warning before `LoadLibrary` and never fatal, even for a required entry; the login's plugin report carries the reason (`built_in: replaced by <keys>`, `blocked` or `superseded by the built-in log filter`) as that entry's `error`; one Warning `plugin_load entry=<config entry name> file=<file> outcome=refused reason=reserved_name owner=<combat|map> required=<bool>` per config entry whose `name` is an owner id the runtime's own code registers under (the combat core's `combat`, `nevr_combat::kCombatPluginId`; a map's `map:<id>`, `nevr_resource_sets::IsMapOwner`), because a plugin's name is the owner of its broadcast listeners and resource sets: written before `LoadLibrary`, so the DLL is never mapped, followed by the loader's failure line (`ServerFatal` for a required entry on a dedicated server), and the login's plugin report carries `reserved_name` as that entry's `error`; the plugin API v10 broadcast calls (`ext/plugin_broadcast.cpp`, `docs/reference/plugin-broadcast.md`): one Info `plugin=<id> broadcast listen type=0x<hex16> result=<ok\|empty_owner\|zero_type\|null_handler\|reserved_type\|duplicate_type>` per `broadcast_listen` call (a plugin registers a bounded set at its init, and a final result is not retried), one Info `plugin=<id> broadcast listeners removed count=<n>` each time a plugin's handlers are removed (before its shutdown at unload, and after a failed init; `count=0` says it ran), and one Warning `plugin=<id> broadcast <listen\|send\|authority_peer\|remove_listeners> threw reason=exception result=<n>` when a call caught a standard exception and answered `result` instead (`plugin=unknown` for `authority_peer`, which has no id; the exception's text is never logged, Rule 4); a message body is never logged, and the send path's own records are `[NEVR.PEER]`

## Moved from ADR 0025 (the ADR cut, 2026-11-27)

<!-- moved from ADR 0025, lines 180-196 (Q3): the plugin's record table and field meanings: reference an operator looks up; logging.md says a tag's records live in docs/reference/logs/<tag>.md -->

| message | level | when | fields |
| --- | --- | --- | --- |
| `route_loaded` | Info | init | `route` (the path), `name`, `sha256` of the file bytes, `steps`, `repeat`, `planned_s`, `start_after_s`, `start` (`first_frame` or `start_file`), `drives` (`left`, `right`, `left+right` or `none`) |
| `route_refused` | Error | init | `route`, `line` (0 for the args, the file or a whole-file limit), `reason` |
| `input_filter` | Info/Error | init | `result`: `registered`, the host's refusal token (`bad_argument`, `not_dev_build`, `owned`, `hook_refused`), or `no_host_api` (a context without `quest`), `no_wake_fd` or `no_reporter_thread` (each with `errno`) |
| `start_file_seen` | Info | the start file exists | `start_file`, `realtime_ms` |
| `route_start` | Info | first step | `name`, `realtime_ms` (`CLOCK_REALTIME`, Unix ms), `monotonic_ns`, `boottime_ns` |
| `route_step` | Debug | each step | `index`, `pass`, `realtime_ms`, `monotonic_ns` |
| `route_end` | Info | end | `name`, `realtime_ms`, `monotonic_ns`, `boottime_ns`, `planned_s`, `measured_s`, `frames_left`, `frames_right`, `frames_unknown_hand`, `frames_driven_left`, `frames_driven_right`, `max_frame_gap_ms`, `events_dropped` |
| `route_stopped` | Warning | shutdown before the end | `name`, `started`, `realtime_ms`, `frames_driven_left`, `frames_driven_right` |
| `reporter_end` | Debug | the reporter thread returns | `reason`: `route_end` or `stopped` |

`frames_*` count the polls inside the route, from its first step to its end; a hand the route never names is counted
and not driven. `measured_s` runs from `route_start` to `route_end`; `max_frame_gap_ms` is the longest time between two
polls of one hand inside the route.
