<!-- moved from ADR 0026, lines 45-66 (Q3): reverse-engineering reference: how libr15 loads a provider, with addresses -->
## 1. How libr15 loads the provider, and the hook that stops pnsovr loading

`CR15Game::Initialize` (0x11f9b40) calls `CNSProvider::InitGlobals`, then `CNSProvider::Create(handle&, name, json,
callbacks)` for the platform provider (`"pnsovr"`, rodata 0x2ba11f7, or `"pnsdemo"` 0x2ba1215 when `-noovr` sets bit 27;
the APK has no `libpnsdemo.so`) and for `"pnsrad"` (0x2ba1233), always (ADR 0003, "Which provider serves what"). The
platform provider's json carries `appid`, `lobbyversion`, `headsettype`, `activity` and `javaenv`; the pnsrad call passes
none.

`CNSProvider::Create` (0x192f3e4) unloads a handle it is given non-zero (0x192f414), copies the name into a 512-byte
buffer and calls `CModuleLoader::Load` (0x192f4ac); on success it looks up `InitGlobals` (0x192f4cc) and calls it with the
broadcaster. `CModuleLoader::LoadExplicit` (0x2819d4c):

1. `CSysModule::FindModule(name)` (0x2819d74). A module already loaded is stored in the handle and the function returns 0
   (success) at once, without running any `RadPlugin*` entry again (0x2819d78-0x2819da0).
2. Otherwise `CSysModule::Load` (0x2819db4), which ends in `dlopen("lib" + name + ".so", RTLD_NOW)` (0x2a9e1ec), then
   the module's `RadPluginSetAllocator`, the Java environment, presence factory, file types and environment setters,
   `RadPluginInit`, and `RadPluginMain(json)` (0x2819e2c); a nonzero result shuts the module down, unloads it and zeroes
   the handle.

`CR15NetGame`'s constructor (0x1283db8) stores the handles: +0x8 game, +0x10 platform, +0x18 microphone, +0x20 RAD.
`echovr.exe`'s `ConfigureEngine` (0x140145e50) has the same layout.
