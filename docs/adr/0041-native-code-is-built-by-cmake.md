---
# atwd read contract
read: whole
read_via: cat docs/adr/0041-native-code-is-built-by-cmake.md
audience: all
areas: [build-system]
summary: Native code is proposed to be built only by CMake presets and toolchain files, with recipes that only dispatch.
---

# ADR 0041: native code is built by CMake, not by scripts

Status: proposed. Applies to every native binary this repo builds, on PC and Quest. States the rule that the C++ Mingw Addendum in AGENTS.md gives in one line ("Do NOT write shell scripts for cross-compilation. Use CMakePresets + just."). Tracked by #2048. Rule 4 is amended by ADR 0044 where it names Python.

## Costs measured in the tree
- **Flags and toolchain are named once.** No compiler command is in `justfile` (`grep -cE 'g\+\+ -std=' justfile` prints 0): the flags live in CMake, and a preset names its toolchain once (`VCPKG_CHAINLOAD_TOOLCHAIN_FILE` in `src/quest/CMakePresets.json` and `CMakePresets.json`; `src/quest/combat_libs/CMakePresets.json` names the NDK's toolchain file).

- **The compiler cache and incremental builds are bypassed.** `justfile` sets `CMAKE_C_COMPILER_LAUNCHER` and `CMAKE_CXX_COMPILER_LAUNCHER` to ccache, which only a CMake build reads. A recipe's `g++` line recompiles every source each run (`tools/verify-parallel.sh`: each test-quest-* compiles its own host binary, so the serial wall clock was ~8 compiles back to back).

- **No compile database.** The root `CMakeLists.txt` sets `CMAKE_EXPORT_COMPILE_COMMANDS ON` and `tools/tests/test_werror_live.py` reads `build/mingw-release/compile_commands.json`; a recipe's `g++` line is in no database, so an IDE, clang-tidy and that test do not see its flags.

- **A script can merge without its compiler ever running.** #1853's PR body says "Not run: a real compile (no NDK, no libsrc)" and its tests used a stand-in compiler. The compiler must come from the CMake toolchain file of the NDK the game was built with (r21b), not from a path argument (#2047).

## Decision
1. **Compiling and linking native code is done by CMake targets.** Native code is C, C++ and assembly sources, and what they make: PC DLLs and EXEs, the Quest sentinel, the Quest plugins, the Quest script libraries, host tools the build runs (`quest_patch_libr15`), and test programs, including a program whose only job is a compile check.

2. **Configuration is a preset and a toolchain file.** The compiler, its version pin, the sysroot, the API level, the flags and the include paths a binary needs are in `CMakePresets.json` (root, `src/quest`, or beside the CMake project it configures, as `src/quest/combat_libs` does), a toolchain file, or the target's `CMakeLists.txt`. A toolchain the game's binaries require (the NDK that built them) is a toolchain file the preset names, never a compiler path passed to a script.

3. **Recipes dispatch.** A `justfile` recipe configures with `cmake --preset`, builds with `cmake --build --preset` (`--target` to build part), then runs, checks or packages what was built. A recipe, script or workflow step does not contain a compiler or linker command (`g++`, `gcc`, `clang`, `clang++`, `x86_64-w64-mingw32-*`, `aarch64-linux-android*-clang*`, `ld`, `ar`, `windres`, `ndk-build`), and does not compute a list of build steps and run them.

4. **What stays a script**, in the language ADR 0044 allows (Go by default, Python only with a recorded reason, shell for sequencing):
   - checks that read build output (`nm`, `objdump`, `readelf`, the ELF and PE verifiers, `compile_commands.json` readers);
   - tests that run a built program;
   - code generators that CMake runs through `add_custom_command` or `add_custom_target`, with their outputs declared;
   - packaging, repacking, zipping and signing of built files (the APK repack, `tools/package_release.py`, `tools/build_distribution.py`);
   - installing dependencies (`vcpkg install`).

5. **A language with its own build tool is built by it.** The Rust installer (`installer/`) is built by Cargo and the Go test modules (`tests/`) by `go`. This rule is about C, C++ and assembly.

6. **A step CMake cannot express** is allowed only with a PR that names the CMake mechanism it tried (`add_custom_command`, an object library, a toolchain file, `try_compile`) and why it failed. That a script was quicker to write is not a reason.

## Where the rule is not kept
Open rows, found by V1 as amended below (its variable form was missing before this change): `justfile:2720` (the `g++` recipe `quest-config-syntax`); `src/quest/combat/check/dronemuzzle.sh:33` and `:37`; `src/quest/combat/check/headset_gates.sh:31` and `:63`; `src/quest/combat/check/powerboost.sh:36`, `:78` and `:89`. Each names its compiler through a variable (`"$cxx"`) or by name, and each is a rule 3 violation until a CMake target or a rule 6 reason replaces it. The V1 grep below is the list of record. Invocations the inventory did not list (the MSVC plugin workflow, the installer tests' C compiles, two configures without a preset) are tracked by #2065, which adds their rows or their exemptions.

## Finding a violation
Scope: `justfile`, `tools/` (not `tools/tests/`, which quote compilers as test data), every `*.sh`, `.github/workflows/`, `cmake/`.
- **V1.** A compiler or linker command in a recipe, a script or a workflow step. The search:

  ```
  git grep -nE '((^|[^[:alnum:]_.+-])(g\+\+|gcc|clang\+\+|clang|ndk-build|windres|x86_64-w64-mingw32-(gcc|g\+\+|ld|ar|windres)|aarch64-linux-android[0-9]*-clang(\+\+)?)($|[^[:alnum:]_+-]))|("?\$\{?(CXX|CC|cxx|cc)\}?"?[[:space:]]+-[[:alpha:]])' -- justfile tools .github '*.sh' ':!tools/tests' ':!tools/internal/policy'
  ```

  A hit that only names the compiler (a `command -v g++` check, a comment, a package pin, a `--version` print) is read and not counted; any other hit is a violation.
- **V2.** `cmake -S ... -B ...` with `-DCMAKE_TOOLCHAIN_FILE=` or compiler options on the command line in a recipe, where a preset can hold them.
- **V3.** A script that runs `ninja`, `make` or `cmake --build` on a target list it computes.
- **V4.** A PR that adds a recipe or script with a V1 to V3 shape and does not name a rule 6 reason.

## Not claimed
- That the host test recipes are faster as CMake targets: no timing was taken.
- A `just verify` sensor for V1: the grep above is the check, because a sensor would fail on any row still open.
- That the Cargo and Go builds should change.

## References
- cmake-presets(7), https://cmake.org/cmake/help/latest/manual/cmake-presets.7.html: presets share settings for CI builds and for users who repeat the same build.
- cmake-toolchains(7), https://cmake.org/cmake/help/latest/manual/cmake-toolchains.7.html: in cross-compiling, a toolchain file carries compiler and utility paths; cmake-presets(7) can specify toolchain files.
- Android NDK, CMake guide, https://developer.android.com/ndk/guides/cmake: the NDK's toolchain file is `<NDK>/build/cmake/android.toolchain.cmake`.
