<!-- moved from ADR 0009, lines 58-59 (Q3): predicted first-run logcat heading; moves with steps 2-4 (the line-60 step is cut by CONFLICT row 0009-a) -->

**Predicted logcat on a fresh install, first launch, when it passes.**

<!-- moved from ADR 0009, lines 61-65 (Q3): predicted first-run logcat steps 2-4 and the install line; the procedure a headset run is checked against (step 1, line 60, cut by CONFLICT row 0009-a) -->
2. `NEVR-Sentinel` line `{"event":"permission_wait","state":"waiting","permissions":2}`, then repeated `RAD: Checking android permission: 'android.permission.READ_EXTERNAL_STORAGE' (Result: -1)` every 500 ms (the game's own CheckPermission logs each probe; one probe checks READ first and stops at the first denial), during which `GrantPermissionsActivity` starts (about 100-300 ms after the request) and the user grants.
3. The probes turn to `READ_EXTERNAL_STORAGE (Result: 0)` followed by `WRITE_EXTERNAL_STORAGE (Result: 0)`, then `{"event":"permission_wait","state":"granted","waited_ms":N}` with N about the time the user takes (seconds).
4. Then the normal path: `Checking ... WRITE_EXTERNAL_STORAGE (Result: 0)` from CreateLogFile, no `Failed to find package manifest file`, no `Initialization Error`, no `wm_finish_activity ... app-request`, and `Displayed com.readyatdawn.r15/...MainActivity`, then the main menu.
Install line at start: `{"event":"permission_wait_install","result":"installed"}` and `install_permission_wait` ok in the constructor report (steps_ok 20 where it was 19).
