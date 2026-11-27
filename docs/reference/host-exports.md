<!-- moved from ADR 0008, lines 38-49 (Q3): Export-to-caller-to-owner table; looked up when adding or moving an export -->
Export ownership, from the callers in the repository, `sdk/` and `src/extension/`:

| Export | Caller | Owner |
| --- | --- | --- |
| nine `MiniDmpSender` methods | `echovr.exe` | host; `createReport` writes the minidump |
| `DetoursExportPlaceholder` | suspended-process loaders | host |
| `MiniDumpWriteDump` | none in the game binary; compatibility export | host |
| `NEVR_SetGameModule` | an external launcher | host |
| `NEVR_RegisterResourceOverride`, `NEVR_ResetResourceOverrides`, `NEVR_DeregisterResourceOverrides` | plugins, through `sdk/include/nevr/pc/resource_registry.h` | runtime; the host forwards |
| `NEVR_GetUPnPConfig`, `NEVR_ScheduleReturnToLobby` | no caller in the repository | runtime; the host forwards |
| `platform_compat_*`, `token_auth_*`, `TokenAuth_*` | `src/runtime/lifecycle/boot.cpp` and `test_token_auth` inside one image | runtime |
