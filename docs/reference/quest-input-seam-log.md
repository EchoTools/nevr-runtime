<!-- moved from ADR 0025, lines 197-201 (Q3): the host's input_seam record and its reasons: log reference looked up when a registration fails -->
The host logs one line for each registration, to the sentinel log:
`{"event":"input_seam","result":"installed|refused","reason":"ok|bad_argument|not_dev_build|owned|caps_unresolved|hook_refused","plugin":"<id>","slot":"vrapi_GetCurrentInputState"}`,
with `"status":"<GotStatus>"` when a GOT install ran and `"owned_by":"plugin:<id>"` on `owned`. `caps_unresolved` (the
capabilities slot did not resolve) is reported to the plugin as `hook_refused`.
