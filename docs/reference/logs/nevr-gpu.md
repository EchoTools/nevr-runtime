# `[NEVR.GPU]` records

This doc holds the records of the `[NEVR.GPU]` tag, and a new record of the tag is written here.

The GPU-hung notice (`log/gpu_hung_notice.h`, #553, #1846): once per run, when the game reports `DXGI_ERROR_DEVICE_HUNG`, one Warning `the game's graphics device stopped responding` line, also written to the crash record, with `gpu` and `driver`: the game's own System Info values when it printed them first, else the adapter and driver the runtime read for its first `render_config` line (`log/runtime_adapter_note.h`), else `unknown`. A client also shows one dialog; a server or headless run never does
