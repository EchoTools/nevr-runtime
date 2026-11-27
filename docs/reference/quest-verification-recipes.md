<!-- moved from ADR 0004, lines 165-170 (Q3): planned recipe table with assertions; looked up when building the recipes -->
| Command | Assertions |
| --- | --- |
| `just test-quest-fixtures` | Exact hash and build ID, address conversion, call-site bytes, relocation, prologue and ABI fixtures. |
| `just test-quest-callbacks` | Production callback signature, arguments, returns, ownership, lifetime and frequency, and production hook install and rollback. |
| `just test-shared-networking` | Shared-source parity, URL, config, login, EVR and session tests with the scripted loopback peer. |
| `just test-quest-android` | Android artifact checks plus adapter, TLS and required Bionic harness assertions. |
