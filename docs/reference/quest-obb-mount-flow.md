<!-- moved from ADR 0007, lines 18-25 (Q3): Init steps with disassembly addresses and poll timing; looked up when maintaining the hooks -->
1. `access()` on `/sdcard/Android/obb/com.readyatdawn.r15/main.<n>.com.readyatdawn.r15.obb` (`0xf853b8`); a missing file logs
   `OBB not found` and returns at once.
2. Clears the completion flag byte at `0x37623c0`, calls `AStorageManager_new` (`0xf8541c`), stores the manager at
   `0x37623e0`, then `AStorageManager_mountObb(mgr, path, "37c70a1635a1ad7a", CSysFile_OnObbStateChange, nullptr)`
   (`0xf85434`).
3. Polls for the flag: 100 ms sleeps until 20 s have passed, then up to 51 retries of the mount, 200 ms apart
   (nominal 30.2 s; measured request to engine initialization 30.225 s).
