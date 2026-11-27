<!-- moved from ADR 0004, lines 120-132 (Q3): list of shared behavior cases; looked up when writing shared tests -->
- Config precedence and URL rewriting give identical decisions on both builds for the same
  URL, path and query inputs.
- Login profile transformation and escaping, by JSON parse round trip, with synthetic identity
  values only.
- EVR frame production, consumption and routing through a small independent reader, preserving
  the EVR marker, message symbols and payload semantics; no Quest-only framing and no protobuf
  matchmaking frame.
- Connection state with distinct config/login and matchmaking game sockets: authenticated login
  association, one login per session, the matchmaking socket sharing that session, close and
  reconnect ordering, stale identifiers, malformed and oversized messages, unknown symbols.
- Auth-route selection and secret redaction with synthetic tokens and credentials; no secret or
  serial value enters a log.
