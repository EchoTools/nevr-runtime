<!-- moved from ADR 0034, lines 64-68 (Q3): inventory of PC install sites recorded or not; looked up when fixing H2 hits -->
`src/runtime/lifecycle/initialize.cpp`, `src/runtime/log/builtin_filter.cpp`, `src/runtime/patch/resource_override.cpp`,
`src/runtime/patch/social_facade.cpp`, `src/runtime/hook/dll_load_hook.cpp`). Some install directly and are recorded
nowhere: the `BuildCmdLineSyntaxDefinitions` and `PreprocessCommandLine` hooks of `src/runtime/lifecycle/initialize.cpp`
(`Hooking::Attach`), the four hooks of
`src/modules/platform-compat/src/platform_compat.cpp` and `src/runtime/patch/plugin_assets.cpp` (`MH_CreateHook`). The
