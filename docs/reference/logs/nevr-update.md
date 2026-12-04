# `[NEVR.UPDATE]` records

This doc holds the records of the `[NEVR.UPDATE]` tag, and a new record of the tag is written here.

The runtime's half of PC self-update (`lifecycle/update_*.cpp`, ADR 0024 sections 3, 6 and 8, #1200): `update disabled reason=<dev_build\|flag\|config\|host_cannot_swap\|no_root>` once per run; one `update check` line per check with `channel` (always set: the `update.channel` the player named, else `stable`), `channel_source` (`config` when `update.channel` is a channel name, `default` when it is absent, empty or not a channel name, and the check then runs `stable`), `config_channel_rejected=true` in the last case, `current`, `target`, `direction`, `action` (`none`, `staged`, `blocked`, `failed`), `reason` and `elapsed_ms`; one Warning `update channel ignored` with `key=update.channel`, `reason=not_a_channel`, `channel=stable` and `consequence=runs_stable_channel` when `update.channel` is not a channel name (the value is never logged; an absent or empty value logs nothing); `update verify` per staged file with `path`, `version`, `ok` and the verifier's `reason`; `update published` with `version` and `files`; `update confirmed` with `version`, `after_ms` and `role`; `update confirm skipped` with the `reason`. A reason is a word; the core's own error text is never a field (Rule 4), it is in `logs\nevr-update.jsonl` (`[NEVR.INSTALL]`)

## Moved from ADR 0024 (the ADR cut, 2026-11-27)

<!-- moved from ADR 0024, lines 487-512 (Q3): Log record and field table of the update tags; reference for diagnosing logs -->
| Where | Event | Fields |
| --- | --- | --- |
| runtime | `update disabled` | `reason` (`dev_build`, `no_root` when `%LOCALAPPDATA%` is not set, `flag`, `config`, `host_cannot_swap`; `no_root` is a Warning, the rest Info) |
| Quest runtime | `update source` | Warning, once per launch and only when `update.base` or `update.pins` is in `config.yaml`: `outcome` (`used`: a dev build reads that base, with `base_host` (host and port only) and `pins` (the key count, or `builtin`); `ignored`: a release build does not use the key, `reason=release_build`; `rejected`: a dev build refused the value, with `key` and `reason`: `empty`, `too_long`, `control_character`, `not_http_or_https`, `credentials_query_or_fragment`, `no_host`, `pins_without_base`, `no_keys`, `malformed_line`, `malformed_key`), `source=config`, `consequence`. The `update check` line carries `source_override=true` when the check ran against the override |
| runtime | `update discard` | `version`, `recorded`, `reason` (`verify_failed`): the verifier refused a staged release and the core was told (Warning when it could not be recorded) |
| runtime | `update check` | `channel` (always set: `update.channel` or `stable`), `channel_source` (`config`, `default`), `current`, `target`, `direction`, `action` (`none`, `staged`, `blocked`, `failed`), `reason`, `config_channel_rejected` when `update.channel` is not a channel name, `elapsed_ms` |
| runtime | `update channel ignored` | Warning, once per check that finds `update.channel` set to a value that is not a channel name: `key`, `reason=not_a_channel`, `channel=stable`, `consequence=runs_stable_channel` (the value is not logged) |
| core | `manifest_check`, `release_selected`, `artifact_fetch` | as ADR 0023 section 5; a cut-off download is `artifact_fetch ok=false reason=short_body bytes=<n> size=<n>` |
| core | `stage_member` | `path`, `size`, `sha256`, `ok`, `reason` |
| core | `stage_end` | `version`, `files`, `ok`, `reason`, `elapsed_ms` |
| runtime | `update verify` | `path`, `version`, `ok`, `reason` (the verifier's text; `accepted` when it is; `path_unconvertible` when the staged file's path does not convert for the verifier, which is not a verdict on the bytes) |
| runtime | `update published` | `version`, `files` |
| core | `update_lock` | `ok`, `wait_ms`, `path`; on a failure `reason`, `detail`, `waited_ms` |
| core | `update_clear` | `name`, `path`, `outcome` (`removed`, `absent`, `link_removed`, `failed`), `reason` on a failure; one per thing a baseline looks at |
| core | `update_state` | `ok`, `channel`, `version`, `runtime_sha256`, `state_before` (`absent`, `read`, `rebuilt`), `rebuilt_reason`, `owned`, `quarantine`, `lock_wait_ms`; on a failure `reason` and `detail` |
| host | `update_swap` | `outcome` (`swapped`, `deferred`, `blocked`, `discarded`, `recovered`, `skipped`), `reason` (`skipped` has `root_unconvertible`: the runtime's root has no UTF-8 spelling and the start does no update work), `from`, `to`, `files` (path, sha256), `elapsed_ms` |
| host | `update_rollback` | `mode` (`in_process`, `next_start`), `reason`, `from` (the failed release), `to` (the restored one), `outcome` (`rolled_back`, `scheduled`, `deferred`, `failed`, `blocked`, `discarded`), `boot_attempts`, `files`, `elapsed_ms` |
| host | `update_trial` | one per start that loads a pending release without deciding a rollback (a rollback decision writes `update_rollback`), and on Quest a second one when a load the host refused gives the start's try back (`UncountTryIn`): `outcome` (`counted`, `not_counted`), `reason` (`try`, `runtime_in_use`, `swap_finished`, `runtime_not_writable`, `pending_write_failed`, and for the give-back `host_context_refused`, or `lock_timeout` and `pending_write_failed` when the try stays counted), `release` (absent on a give-back that could not take the lock: the record was not read), `boot_attempts` (after the start), `cause` and `win32_error` (a give-back that failed), `elapsed_ms` |
| host | `crash_marker` | `outcome` (`written`, `failed`), `win32_error`, `path`, `thread` |
| runtime | `update confirmed` | `version`, `after_ms`, `role` (`client`, `server`) |
| runtime | `update confirm skipped` | `reason` (`no_pending`, `not_the_pending_release`, `pending_unreadable`, `state_unreadable`, `lock_unavailable`, `write_failed`, `running_runtime_unreadable`, `internal_error`), `version` when the record named one |

The host's `versions` record (ADR 0012) already names what ran; a swapped start also carries `update_swap` ahead of it, so a
report shows both the move and its result. A start that falls back in process (R1) writes a second `versions` record after
the second verdict, with `update_rollback` between the two.
