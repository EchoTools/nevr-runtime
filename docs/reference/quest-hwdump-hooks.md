<!-- moved from ADR 0006, lines 49-74 (Q3): hook prototype table with slots and call-site evidence, plus ovrJava/ovrInitParms layout -->
The prototypes are the register use at every one of the 48 `bl`/`b` call sites of these imports in libr15:

| Import | Slot | Prototype as libr15 calls it | Evidence |
|---|---|---|---|
| `__system_property_get` | `0x36ee730` | `int (const char*, char* /*92-byte buffer*/)` | `0xf874ac`, `0xf87500`, `0xf87600` |
| `sysconf` | `0x36e4de0` | `long (int)` | `0xfba950`, `0xfe3288`, `0xfe34f0`, `0x10fcdd4` |
| `uname` | `0x36f25a0` | `int (struct utsname*)` | `0xfba9e0`, `0xfcd61c` |
| `gethostname` | `0x36e3bf8` | `int (char*, size_t)` | `0xf98aec` and `0xf98bd4` (len 0x40); `0x10351e0` (caller's len) |
| `AConfiguration_getLanguage` | `0x36fc3b0` | `void (AConfiguration*, char* /*2 bytes, no NUL*/)` | `0xf78bd4`, `0xf799c0` |
| `AConfiguration_getCountry` | `0x36dd9c8` | `void (AConfiguration*, char* /*2 bytes, no NUL*/)` | `0xf78be0`, `0xf799cc` |
| `vrapi_Initialize` | `0x36d69f8` | `int (const ovrInitParms* /*0x30 bytes*/)` | `0x1a6f010`. The struct is built at `0x1a6eff8`–`0x1a6f00c` |
| `vrapi_GetSystemPropertyInt` | `0x36fa728` | `int (const ovrJava*, int id)`. IDs 0, 5, 6, 7, 8, 0xf, 0x40 | 8 sites, `0x1a6f024`–`0x1a71cec` |
| `vrapi_GetSystemPropertyFloat` | `0x36c06f8` | `float (const ovrJava*, int id)`; result in `s0`. ID 4 only, **per frame** (hand-velocity divisor) | 11 sites, `0x1a6ff84`–`0x1a72034` |
| `vrapi_GetSystemPropertyFloatArray` | `0x36dffa0` | `int (const ovrJava*, int id, float*, int count)`. ID 0x41; count from ID 0x40, bounded to 1..31 | `0x1a71d28` |
| `vrapi_GetSystemStatusInt` | `0x36fad60` | `int (const ovrJava*, int id)`. ID 1, per frame | `0x1a71ed4` |
| `vrapi_GetPropertyInt` | `0x36c1988` | `int (const ovrJava*, int id, int* out)`; bit 0 of `w0` says `*out` is set. ID 0x20 | `0x1a70ca8` |
| `vrapi_SetPropertyInt` | `0x36ffcf0` | `int (const ovrJava*, int id, int value)`; the result is unused at the `bl` sites | 5 sites |
| `vrapi_SetDisplayRefreshRate` | `0x36ec5f0` | `int (ovrMobile*, float rate)`; rate in `s0` | `0x1a71de8` |
| `vrapi_SetClockLevels` | `0x36c75f0` | `int (ovrMobile*, int cpu, int gpu)`; called with (5,5) or (2,2) | `0x1a71cc8` |
| `vrapi_SetExtraLatencyMode` | `0x36fdec0` | `int (ovrMobile*, int mode)`; called with 1 | `0x1a71e50` |
| `vrapi_GetInstanceExtensionsVulkan` | `0x36c9d60` | `int (char* names, uint32_t* size /*in/out*/)` | `0x1a73e00` |
| `vrapi_GetDeviceExtensionsVulkan` | `0x36dd440` | `int (char* names, uint32_t* size /*in/out*/)` | `0x1a73dd4` |

**`ovrJava` and `ovrInitParms`.**
- `ovrJava` is `{JavaVM* Vm; JNIEnv* Env; jobject ActivityObject}`. `InitInternal` (`0x1a6eda8`) fills libr15's copy at `0x37a3550` from `ANativeActivity+0x8` (vm) and `+0x18` (clazz, a global reference).
- `ovrInitParms` carries that same `ovrJava` at `+0x18`.
