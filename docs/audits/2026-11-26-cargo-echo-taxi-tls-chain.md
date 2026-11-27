<!-- moved from ADR 0045, lines 154-158 (Q3): TLS chain measurement for cargo.echo.taxi; evidence, pins live in data_host_roots.h -->
## Measured

- `cargo.echo.taxi` presents a leaf from Google Trust Services (WE1) chained to GTS Root R4. `curl --cacert` with only the
  self-signed GTS Root R4 PEM from `src/quest/data/data_host_roots.h` (SHA-256 `349dfa40...3c7d`, the pin there) verified the
  connection (`ssl_verify_result` 0), so the three-root set already pinned for the data host chains to it.
