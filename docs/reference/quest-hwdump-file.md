<!-- moved from ADR 0006, lines 111-114 (Q3): leaf field format of the dump file -->
Every leaf is a field:
- `{"ok":true,"source":"<api>","value":…}` for a read that worked;
- `{"ok":false,"source":"<api>","error":"…"}` for one that failed.


<!-- moved from ADR 0006, lines 116-118 (Q3): top-level key list of the dump file -->
- `schema`, `stage`, `trigger`, `written_unix_ms`, `libr15_build_id` (the stock libr15's ID, the game build), `libr15_live_build_id` (the note of the libr15 mapped in the process, which is the build-time patcher's output, docs/adr/0021), `libr15_patched_build_id` (the ID this build expects that file to have), `notice`
- `jni`, `os`, `ndk`, `gpu.vulkan`, `gpu.gl`, `vrapi`, `openxr`, `libr15_queries`
