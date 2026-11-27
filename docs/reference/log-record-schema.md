<!-- moved from ADR 0027, lines 215-229 (Q3): Record key table with types and who sets each key; looked up when writing encoder or reader -->
| Key | JSON type | Meaning | Set by |
| --- | --- | --- | --- |
| `schema` | number | the record schema version, `1`; a change of a header key's meaning or type raises it | the encoder |
| `ts` | string | UTC time of the call, ISO 8601 with milliseconds and `Z`; always set, whatever the console shows | the encoder |
| `run` | string | the run id, `GetRunId()` (N80) | the encoder |
| `level` | string | `debug`, `info`, `warn` or `error` (the spellings the run log uses now) | the call |
| `tag` | string | the subsystem, a row of the standard's table, without brackets (`NEVR.WS`); `EVR` on a game line | the call; the sink, from the text's leading tag, for a printf call |
| `event` | string | the class of event, snake_case; `text` for a printf call; `game_line` for a game line | the call |
| `msg` | string, optional | a literal sentence that states the consequence (Category G); the formatted text of a printf call; the text of a game line | the call |
| `src` | string, optional | `boot` on a record the boot tee wrote in the boot phase | the boot tee |
| `plugin` | string, optional | the plugin's id, the `name` of its `config.yaml` entry: on every plugin record, and on a loader record about one plugin | the host; a loader call |
| `fields_dropped`, `fields_truncated` | number, optional | fields refused (a reserved key, over the record cap) and string values cut | the encoder |
| `record_error` | string, optional | `record_too_large` when the record did not fit: the header, the event and this key only | the encoder |
| every other key | string, number or bool | a field of the event, snake_case ASCII | the call |
