<!-- moved from ADR 0044, lines 55-63 (Q3): Python-to-Go library mapping an agent looks up when porting -->
The Python tools import four third-party libraries. Each has a Go counterpart:

| Python | Used for | Go |
| --- | --- | --- |
| PyYAML | `tools/scenario/run_scenario.py`, nine tests that read workflow files | `go.yaml.in/yaml/v3` (already in `tests/system/go.sum`) |
| `zstandard` | `tools/echomod/` only | not needed while echomod stays (table below) |
| `pywinrm` | `tools/winvm/systest.py`: a session to `http://<vm>:5985/wsman` with NTLM, `run_ps` with exit status, stdout and stderr, read and operation timeouts | `github.com/masterzen/winrm`: `ClientNTLM` transport, `NewEncryption("ntlm")` message encryption over HTTP, `RunPSWithContext` (stdout, stderr, exit code), timeouts in `Parameters` and `NewEndpoint` |
| `minidump` | `tools/winvm/dump_stacks.py`: modules (base, size, name), the full-memory ranges, each thread's id and `Rip`/`Rsp` | `github.com/go-delve/delve/pkg/proc/core/minidump` (MIT): `Open`, `Modules` (`BaseOfImage`, `SizeOfImage`, `Name`), `MemoryRanges` with `ReadMemory`, `Threads` (`ID`, `Context.Rip`, `Context.Rsp`) |
