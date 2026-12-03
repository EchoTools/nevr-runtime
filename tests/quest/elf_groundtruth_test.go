// Ground-truth tests for the Quest crash-reporter .so.
//
// On-device runtime needs a headset, so the automatable ground truth is the
// ELF shape of the built artifact. Each test traces to one of the acceptance criteria numbered
// BAC-1..5 in docs/design/2026-07-13-quest-crash-reporter-injection.md or to the hook contract in
// docs/adr/0003-quest-networking-port.md, and shells to
// readelf/nm on the real output (success derives from the artifact, not a
// proxy). The test FAILS (not skips) when the .so is absent — build it first:
//
//	just build-android
package quest

import (
	"os"
	"os/exec"
	"path"
	"path/filepath"
	"regexp"
	"strconv"
	"strings"
	"testing"
)

// Path to the built shim, relative to this test package (tests/quest).
const soRelPath = "../../build/android-arm64/sentinel/libovrplatformloader.so"

func soPath(t *testing.T) string {
	t.Helper()
	p, err := filepath.Abs(soRelPath)
	if err != nil {
		t.Fatalf("resolve path: %v", err)
	}
	return p
}

// run executes a tool and returns combined output, failing the test on error.
func run(t *testing.T, name string, args ...string) string {
	t.Helper()
	out, err := exec.Command(name, args...).CombinedOutput()
	if err != nil {
		t.Fatalf("%s %s: %v\n%s", name, strings.Join(args, " "), err, out)
	}
	return string(out)
}

// requireArtifact fails with an actionable message when the .so is missing,
// giving the RED->GREEN contract its RED state.
func requireArtifact(t *testing.T) string {
	t.Helper()
	p := soPath(t)
	out, err := exec.Command("readelf", "-h", p).CombinedOutput()
	if err != nil {
		t.Fatalf("crash-reporter .so not found or unreadable at %s (run `just build-android`): %v\n%s", p, err, out)
	}
	return string(out)
}

// BAC-1: the artifact is an ELF64 AArch64 shared object.
func TestBAC1_ELFShapeArm64(t *testing.T) {
	hdr := requireArtifact(t)
	for _, want := range []string{"ELF64", "AArch64", "DYN (Shared object file)"} {
		if !strings.Contains(hdr, want) {
			t.Errorf("readelf -h missing %q\n%s", want, hdr)
		}
	}
}

// BAC-2: the sentinel marker export is present (our code is in the artifact).
func TestBAC2_SentinelMarkerExported(t *testing.T) {
	requireArtifact(t)
	dyn := run(t, "nm", "-D", soPath(t))
	if !strings.Contains(dyn, "nevr_sentinel_marker") {
		t.Errorf("nm -D missing exported nevr_sentinel_marker\n%s", dyn)
	}
}

// BAC-3: forward-to-original is wired — DT_NEEDED libovrplatformloader_orig.so.
func TestBAC3_ForwardsToRenamedOriginal(t *testing.T) {
	requireArtifact(t)
	dyn := run(t, "readelf", "-d", soPath(t))
	if !strings.Contains(dyn, "libovrplatformloader_orig.so") {
		t.Errorf("readelf -d missing NEEDED libovrplatformloader_orig.so (forwarding not wired)\n%s", dyn)
	}
}

// BAC-4: the shim takes the hijacked name (SONAME libovrplatformloader.so).
func TestBAC4_SonameHijacksLoader(t *testing.T) {
	requireArtifact(t)
	dyn := run(t, "readelf", "-d", soPath(t))
	if !strings.Contains(dyn, "Library soname: [libovrplatformloader.so]") {
		t.Errorf("readelf -d SONAME is not libovrplatformloader.so\n%s", dyn)
	}
}

// BAC-5: it arms early — exports JNI_OnLoad and has a non-empty .init_array
// (the ELF constructor).
func TestBAC5_EarlyArmHooks(t *testing.T) {
	requireArtifact(t)
	dyn := run(t, "nm", "-D", soPath(t))
	if !strings.Contains(dyn, "JNI_OnLoad") {
		t.Errorf("nm -D missing exported JNI_OnLoad\n%s", dyn)
	}
	sections := run(t, "readelf", "-S", soPath(t))
	if !strings.Contains(sections, ".init_array") {
		t.Errorf("readelf -S missing .init_array (no load-time constructor)\n%s", sections)
	}
}

// Guard: breakpad's internal symbols must not leak from our export set
// (--exclude-libs,ALL). Not a numbered BAC but a quality gate.
func TestExportHygiene_NoBreakpadLeak(t *testing.T) {
	requireArtifact(t)
	dyn := run(t, "nm", "-D", soPath(t))
	for _, line := range strings.Split(dyn, "\n") {
		low := strings.ToLower(line)
		if strings.Contains(low, "breakpad") || strings.Contains(low, "minidump") {
			t.Errorf("breakpad/minidump symbol leaked into dynamic exports: %s", line)
		}
	}
}

// Only the two entry points the loader needs and the EC script libraries' page are exported. Everything else,
// including the hook API and its test seams, is hidden (-fvisibility=hidden). re33_ec_page is a data symbol: the EC
// script libraries find it with dlsym(RTLD_DEFAULT, "re33_ec_page") (src/quest/sentinel/ec_page.h, #2187).
func TestExportAllowlist(t *testing.T) {
	requireArtifact(t)
	allowed := map[string]bool{"nevr_sentinel_marker": true, "JNI_OnLoad": true, "re33_ec_page": true}
	dyn := run(t, "nm", "-D", "--defined-only", soPath(t))
	for _, line := range strings.Split(dyn, "\n") {
		fields := strings.Fields(line)
		if len(fields) < 3 {
			continue
		}
		if name := fields[len(fields)-1]; !allowed[name] {
			t.Errorf("unexpected dynamic export %q (allowed: nevr_sentinel_marker, JNI_OnLoad, re33_ec_page)", name)
		}
	}
}

// The Quest runtime library (src/quest/sentinel/CMakeLists.txt, target nevr_quest_runtime). NEVR_QUEST_RUNTIME_SO names another
// copy of it: the justfile check passes the copy in its own build tree.
const runtimeSoRelPath = "../../build/android-arm64/sentinel/libnevr-runtime.so"

// runtimeSoPath is the runtime library the export allowlist reads: NEVR_QUEST_RUNTIME_SO when it is set, else the build
// tree's copy. The file must exist: the test fails, it does not skip.
func runtimeSoPath(t *testing.T) string {
	t.Helper()
	p := os.Getenv("NEVR_QUEST_RUNTIME_SO")
	if p == "" {
		p = runtimeSoRelPath
	}
	abs, err := filepath.Abs(p)
	if err != nil {
		t.Fatalf("resolve path: %v", err)
	}
	if _, err := os.Stat(abs); err != nil {
		t.Fatalf("runtime library not found at %s (run `just build-android`, or set NEVR_QUEST_RUNTIME_SO): %v", abs, err)
	}
	return abs
}

// The runtime library's dynamic exports are NEVR_GetRuntimeApi, the one entry core/quest_runtime_abi.h names, and the EC script
// libraries' page re33_ec_page (src/quest/sentinel/ec_page.h), and nothing else. It is the sentinel's sources built without the
// sentinel's entry points (NEVR_QUEST_RUNTIME_LIBRARY), so its exports are checked here on their own.
//
// runtimeExportFaults is that rule on the names a library exports: each name outside the list, and a library without the entry.
func runtimeExportFaults(exported []string) []string {
	allowed := map[string]bool{"NEVR_GetRuntimeApi": true, "re33_ec_page": true}
	var faults []string
	seen := map[string]bool{}
	for _, name := range exported {
		seen[name] = true
		if !allowed[name] {
			faults = append(faults, "unexpected dynamic export "+strconv.Quote(name)+" (allowed: NEVR_GetRuntimeApi, re33_ec_page)")
		}
	}
	if !seen["NEVR_GetRuntimeApi"] {
		faults = append(faults, "NEVR_GetRuntimeApi is not a dynamic export")
	}
	return faults
}

// TestRuntimeExportAllowlist reads the runtime library's dynamic exports (nm -D --defined-only) and applies the rule.
func TestRuntimeExportAllowlist(t *testing.T) {
	p := runtimeSoPath(t)
	dyn := run(t, "nm", "-D", "--defined-only", p)
	var names []string
	for _, line := range strings.Split(dyn, "\n") {
		fields := strings.Fields(line)
		if len(fields) >= 3 {
			names = append(names, fields[len(fields)-1])
		}
	}
	for _, fault := range runtimeExportFaults(names) {
		t.Errorf("%s: %s", p, fault)
	}
}

// TestRuntimeExportRule applies the same rule to names given in the test, with no library: the two names the list allows pass,
// an export beyond the list is one fault, and a library without the entry is one fault.
func TestRuntimeExportRule(t *testing.T) {
	if faults := runtimeExportFaults([]string{"NEVR_GetRuntimeApi", "re33_ec_page"}); len(faults) != 0 {
		t.Errorf("the two allowed names: want no fault, got %v", faults)
	}
	if faults := runtimeExportFaults([]string{"NEVR_GetRuntimeApi", "re33_ec_page", "leaked_symbol"}); len(faults) != 1 {
		t.Errorf("an export beyond the list: want 1 fault, got %v", faults)
	}
	if faults := runtimeExportFaults([]string{"re33_ec_page"}); len(faults) != 1 {
		t.Errorf("a library without the entry: want 1 fault, got %v", faults)
	}
}

// The EC script libraries' page is exported as data: 4096 bytes in .bss (src/quest/sentinel/ec_page.h, #2187). A page that is
// missing, or exported as a function or with another size, is a page the scripts cannot use as echovr.exe's image base.
func TestEcPageIsAnExportedDataPage(t *testing.T) {
	requireArtifact(t)
	dyn := run(t, "nm", "-D", "--defined-only", "-S", soPath(t))
	found := false
	for _, line := range strings.Split(dyn, "\n") {
		fields := strings.Fields(line)
		if len(fields) != 4 || fields[3] != "re33_ec_page" {
			continue
		}
		found = true
		if fields[1] != "0000000000001000" {
			t.Errorf("re33_ec_page has size %s, want 0x1000: %s", fields[1], line)
		}
		if fields[2] != "B" && fields[2] != "b" {
			t.Errorf("re33_ec_page is not a .bss data symbol (type %s): %s", fields[2], line)
		}
		if !strings.HasSuffix(fields[0], "000") {
			t.Errorf("re33_ec_page is not 4096-aligned: %s", line)
		}
	}
	if !found {
		t.Errorf("re33_ec_page is not a dynamic export of the sentinel")
	}
}

// The sentinel keeps no thread_local state of its own: with the API 26 toolchain
// thread_local is emulated (__emutls_v.*) and its first use on a thread allocates,
// which must not happen inside a hooked libc function. The only emulated-TLS
// symbol allowed is libc++abi's own exception-globals slot.
//
// Both libraries are read: the shim, and the runtime library it maps, which installs and runs the hooks (the shim calls its
// initialize: "Quest runtime library" in src/quest/sentinel/CMakeLists.txt).
func TestNoEmulatedTLSInHookPath(t *testing.T) {
	requireArtifact(t)
	for _, path := range []string{soPath(t), runtimeSoPath(t)} {
		syms := run(t, "nm", path)
		seen := 0
		for _, line := range strings.Split(syms, "\n") {
			if !strings.Contains(line, "__emutls_v.") {
				continue
			}
			seen++
			if !strings.Contains(line, "__cxxabiv1") {
				t.Errorf("%s: emulated TLS variable that is not libc++abi's: %s", path, line)
			}
		}
		if seen == 0 {
			t.Errorf("%s: no __emutls_v.* symbol at all: the allowlist is not looking at what it thinks it is", path)
		}
	}
}

var (
	cieRe = regexp.MustCompile(`^([0-9a-f]{8}) [0-9a-f]{16} [0-9a-f]{8} CIE$`)
	fdeRe = regexp.MustCompile(`^[0-9a-f]{8} [0-9a-f]{16} [0-9a-f]{8} FDE cie=([0-9a-f]{8}) pc=([0-9a-f]+)\.\.([0-9a-f]+)`)
	augRe = regexp.MustCompile(`^\s+Augmentation:\s+("[^"]*")`)
)

// Rule (callback_thunk.h, "What the contract is"): a frame that is live while game code
// runs under a hook must carry no personality routine and no LSDA, i.e. sit under the "zR"
// CIE. A "zPLR" CIE names the sentinel's own personality, and a game exception unwinding
// through such a frame would hand libc++_shared's _Unwind_Context to it.
//
// Live frames are the thunk's Entry, every handler, and every sentinel function a handler
// can have on the stack when it calls `original`. A static check cannot tell "before/after
// the call" from "across the call", so it is conservative: it starts from every hook and
// follows direct bl/b edges through the library, failing on any reachable function under a
// personality-bearing CIE. There is no allowlist: a hook does not log, so no logging code is
// reachable from it. Indirect calls (function pointers, virtual calls, std::function) are not
// followed: that part of the rule is a rule, not a check (callback_thunk.h, item 5).
//
// A hook is a record in the nevr_hook_records output section, emitted by NEVR_HOOK_RECORD:
// {entry, handler}, two function pointers that the dynamic linker relocates (R_AARCH64_RELATIVE),
// so they are read from the relocation addends. Every thunk Entry must have exactly one
// record, so a thunk whose handler is not recorded (and therefore not walked) fails. A reviewed
// assembly entry (NEVR_ASM_ENTRY_RECORD) is a record of {entry, continuation} in the same section.
type elfFunc struct {
	addr, size uint64
	name       string
	section    string
}

var (
	secRe   = regexp.MustCompile(`^\s*\[\s*(\d+)\]\s+(\S+)`)
	secFull = regexp.MustCompile(`^\s*\[\s*\d+\]\s+(\S+)\s+\S+\s+([0-9a-f]+)\s+[0-9a-f]+\s+([0-9a-f]+)`)
	relRe   = regexp.MustCompile(`^([0-9a-f]+)\s+[0-9a-f]+\s+R_AARCH64_RELATIVE\s+([0-9a-f]+)\s*$`)
	symRe   = regexp.MustCompile(`^\s*\d+:\s+([0-9a-f]+)\s+(\d+)\s+FUNC\s+\S+\s+\S+\s+(\d+)\s+(\S+)`)
	hdrRe   = regexp.MustCompile(`^([0-9a-f]{16}) <(.*)>:$`)
	branchR = regexp.MustCompile(`^\s+[0-9a-f]+:\s+(bl|b)\s+0x([0-9a-f]+)\s+<(.*)>$`)
)

// Both libraries are walked: the shim, and the runtime library it maps, which installs and runs the hooks.
func TestHookFramesCarryNoPersonality(t *testing.T) {
	requireArtifact(t)
	for _, path := range []string{soPath(t), runtimeSoPath(t)} {
		t.Run(filepath.Base(path), func(t *testing.T) { checkHookFrames(t, path) })
	}
}

// checkHookFrames applies the rule above to the library at path.
func checkHookFrames(t *testing.T, path string) {
	t.Helper()
	art := loadFrameGraph(t, path)
	// Exactly one record per thunk Entry, and no record for anything else but a reviewed assembly entry.
	thunkEntries := map[uint64]bool{}
	for i := range art.funcs {
		if strings.Contains(art.funcs[i].name, "CallbackThunk") && strings.Contains(art.funcs[i].name, "5EntryE") {
			thunkEntries[art.funcs[i].addr] = true
		}
	}
	if len(thunkEntries) == 0 {
		t.Fatalf("no CallbackThunk Entry in the library: the sensor is looking at nothing")
	}
	for _, msg := range recordEntryErrors(art.graph.names, thunkEntries, art.recordEntries, reviewedAsmEntries) {
		t.Error(msg)
	}
	// A reviewed assembly entry's own text: its acquire loads, the branch to its record's continuation, its unwind rows at each bl.
	for _, msg := range asmEntryErrors(t, path, art, thunkEntries) {
		t.Error(msg)
	}

	v := walkHookFrames(art.graph)
	for _, msg := range v.violations {
		t.Error(msg)
	}
	if v.checked < len(art.graph.roots) {
		t.Errorf("checked %d functions for %d roots: the walk lost its roots", v.checked, len(art.graph.roots))
	}
	// The annotated set the sentinel is allowed to have, pinned so that dropping an annotation fails here
	// (the function then carries a personality and is reported above) and adding one is a reviewed change.
	want := map[string]*regexp.Regexp{
		"login compose phase":         regexp.MustCompile(`^_ZN16nevr_quest_login11ComposePlanE`),
		"post-load installs (dlopen)": regexp.MustCompile(`^_ZN10nevr_quest11integration11AfterDlopenE`),
		"main-menu cards page build":  regexp.MustCompile(`^_ZN10nevr_quest10menu_cards12PrepareCardsE`),

		// The Texture Resolution control (#1012) rewrites the two settings documents between the game's file read and its parse
		// (RewriteDocument in src/quest/sentinel/texture_menu_hook.cpp). It calls the pure rewrite (texture_menu.cpp) and the
		// allocator, never game code, and runs before the handler calls the original.
		"Texture Resolution document rewrite": regexp.MustCompile(`^_ZN10nevr_quest12texture_menu12_GLOBAL__N_115RewriteDocumentE`),

		// The MetricLog observer (#966) runs before the game's function and returns first (Observe and Handler in
		// src/quest/invite/wizard_metric_hook.cpp). Its direct callees are the shared invite parser, the sentinel logger
		// and a pipe copy (CopyGameBytes); none calls game code. Its one indirect call is the log sink, the sentinel's
		// own writer (on device, HookLogToDisk in src/quest/integration/production_steps.cpp, which catches
		// std::exception itself). No exception leaves it: it is noexcept, and its translation unit is built
		// -fno-exceptions (src/quest/sentinel/CMakeLists.txt).
		"wizard metric observer (MetricLog)": regexp.MustCompile(`^_ZN10nevr_quest13wizard_metric12_GLOBAL__N_17ObserveE`),

		// The arena-rules alias (config_alias_hook.cpp, AliasFor in config_alias_levels.cpp): the lookup handler calls it before it
		// calls the game's lookup. It reconciles the alias table on the tick thread and resolves the key; it calls no game code and is
		// noexcept, and its translation unit is built with exceptions and catches its own (config_alias_levels.cpp).
		"config alias lookup (AliasFor)": regexp.MustCompile(`^_ZN10nevr_quest17config_alias_hook8AliasForE`),

		// Cat's weapon values merged into mp_weapon_settings (MergeBalance in src/quest/sentinel/menu_cards_hook.cpp): the
		// read-finished handler calls it before the game's allocator and the game's callback. It parses and builds JSON
		// (core/combat_balance/balance_merge.h) and calls no game code; it is noexcept.
		"combat balance merge (mp_weapon_settings)": regexp.MustCompile(`^_ZN10nevr_quest10menu_cards12_GLOBAL__N_112MergeBalanceE`),

		// The end record of a held new-unlocks clear (LogEnd in src/quest/combat/new_unlocks_clear.cpp): ClearHandler calls it after
		// the game's clear has returned. It reads the social layer's snapshot (a lock and a copy) and logs; it calls no game code and
		// is noexcept.
		"new unlocks clear end record": regexp.MustCompile(`^_ZN10nevr_quest6combat17new_unlocks_clear12_GLOBAL__N_16LogEndE`),
	}
	for what, re := range want {
		if !anyMatches(v.annotatedReached, re) {
			t.Errorf("annotated function for the %s was not reached from a hook: the annotation or the call edge is gone (reached: %v)", what, v.annotatedReached)
		}
	}
	for _, n := range v.annotatedReached {
		ok := false
		for _, re := range want {
			ok = ok || re.MatchString(n)
		}
		if !ok {
			t.Errorf("unreviewed NEVR_OUTSIDE_GAME_CALL function reached from a hook: %s (add it to this list in the change that annotates it)", n)
		}
	}
	// The annotation section must hold only what the sensor lists: an annotated function the walk never
	// reaches is a stale annotation or a lost edge.
	for addr := range art.graph.annotated {
		found := false
		for _, n := range v.annotatedReached {
			found = found || n == art.graph.names[addr]
		}
		if !found {
			t.Logf("annotated function not reached by a direct edge from any hook (called indirectly, or stale): %s", art.graph.names[addr])
		}
	}
	t.Logf("hooks=%d (roots=%d), reachable sentinel functions checked=%d, annotated outside-game-call functions reached=%v",
		len(art.recordEntries), len(art.graph.roots), v.checked, v.annotatedReached)
}

// The backend library is built with -fno-exceptions, exactly like the host test build, so the
// host tests exercise the same code generation and the backend's frames carry no personality
// either.
//
// The backend is the set of functions the backend archive defines (`nm` on libnevr_quest_got_hook.a,
// types T and t: the archive is what this target builds, so a function added to it is covered
// without editing a list, and const members and file-static functions are included). A name pattern
// cannot take its place: a prefix like `_ZN8sentinel` also matches the functions other targets put in
// namespace sentinel, which are built with exceptions.
const backendArchiveRelPath = "../../build/android-arm64/sentinel/libnevr_quest_got_hook.a"

var archiveSymRe = regexp.MustCompile(`^(?:[0-9a-f]+\s+)?([Tt])\s+(_Z\S+)\s*$`)

func backendFunctionNames(t *testing.T) map[string]bool {
	t.Helper()
	archive, err := filepath.Abs(backendArchiveRelPath)
	if err != nil {
		t.Fatalf("resolve path: %v", err)
	}
	names := map[string]bool{}
	for _, line := range strings.Split(run(t, "nm", "--defined-only", archive), "\n") {
		if m := archiveSymRe.FindStringSubmatch(line); m != nil {
			names[m[2]] = true
		}
	}
	if len(names) < 10 {
		t.Fatalf("found only %d function symbols in %s: the list is looking at nothing", len(names), archive)
	}
	return names
}

// The backend is linked into two libraries, and each is checked: the shim, whose constructor installs the crash-first hooks,
// and the runtime library, which runs the constructor sequence and with it the reporter (the shim maps libnevr-runtime.so and
// calls its initialize: "Quest runtime library" in src/quest/sentinel/CMakeLists.txt). Each must hold the backend functions it
// runs, by mangled prefix, or the check is looking at nothing.
var (
	backendInstallPrefixes  = []string{"_ZN8sentinel7GotHook7Install", "_ZN8sentinel11ResolveSlot", "_ZN8sentinel9LogFields"}
	backendReporterPrefixes = []string{"_ZN8sentinel13StartReporter", "_ZN8sentinel12_GLOBAL__N_112ReporterMain",
		"_ZN8sentinel21RegisterReportCounter"}
)

func TestBackendBuiltWithoutExceptions(t *testing.T) {
	requireArtifact(t)
	backend := backendFunctionNames(t)
	checkBackendFrames(t, soPath(t), backend, backendInstallPrefixes)
	checkBackendFrames(t, runtimeSoPath(t), backend, append(append([]string{}, backendInstallPrefixes...), backendReporterPrefixes...))
}

// checkBackendFrames fails for each backend function of the library at path that sits under a CIE other than "zR", and for each
// prefix in want that no backend function of the library has.
func checkBackendFrames(t *testing.T, path string, backend map[string]bool, want []string) {
	t.Helper()
	cieAug, fdeCIE := framesOf(t, path)
	seen := map[string]bool{}
	for _, k := range want {
		seen[k] = false
	}
	checked := 0
	for _, f := range funcsOf(t, path) {
		if !backend[f.name] {
			continue
		}
		checked++
		for k := range seen {
			if strings.HasPrefix(f.name, k) {
				seen[k] = true
			}
		}
		cie, ok := fdeCIE[f.addr]
		if !ok {
			t.Errorf("%s: %s has no FDE", path, f.name)
			continue
		}
		if aug := cieAug[cie]; aug != `"zR"` {
			t.Errorf("%s: backend function %s sits under CIE augmentation %s, want \"zR\"", path, f.name, aug)
		}
	}
	for k, found := range seen {
		if !found {
			t.Errorf("%s: backend function with prefix %q not found: the test is looking at nothing", path, k)
		}
	}
	t.Logf("%s: backend functions in the archive=%d, present in the library and checked=%d", path, len(backend), checked)
}

// The raw GotHook::Install (any function pointer) is private. Its test access class may be
// named only in got_hook.h (the friend declaration) and under src/quest/tests; production code
// installs through InstallThunk, which keeps every hook a recorded, walked thunk entry. The one
// other installs are the plugin hook service's (PluginHandlerInstaller, ADR 0034) and the reviewed assembly entry's
// (AsmEntryInstaller, callback_thunk.h rule 7); the checks below pin where those names may appear. The check is textual and cheap. It reads every file with
// a .cpp, .cc, .cxx, .h, .hpp or .inc extension under src/, and it fails if a file outside a
// tests/ directory
//   - names GotHookTestAccess, or
//   - names PluginHandlerInstaller outside got_hook.h, got_hook.cpp and plugin/slot_hook.cpp, or
//   - includes a header that lives anywhere under src/quest/tests (recursively): the include is
//     resolved the ways a compiler would find it here (relative to the including file, relative
//     to src/ because of -Isrc, and relative to src/quest/sentinel because of the target's own
//     include directory), each cleaned with path.Clean, before the prefix test.
//
// It is not bypass-proof (macro token pasting defeats it); it exists to catch an honest mistake
// (callback_thunk.h, "Limits").
var includeRe = regexp.MustCompile(`#\s*include(?:_next)?\s*[<"]([^>"]+)[>"]`)

// The plugin hook service's raw install (ADR 0034) is named only where it is declared and defined, and where the service
// calls it. Each of the three must name it, or the check is looking at nothing.
var pluginInstallerFiles = map[string]bool{
	"quest/sentinel/got_hook.h":   true,
	"quest/sentinel/got_hook.cpp": true,
	"quest/plugin/slot_hook.cpp":  true,
}

// The assembly-entry installer (callback_thunk.h rule 7, ADR 0046 rule 2) is the manager's fourth friend. A reviewed entry is
// code the sensor cannot vet beyond its frames, so who may name the installer is pinned: the files that declare, define and
// document it, the tests, and src/quest/combat/, where the combat modules that need an entry live.
var asmEntryInstallerFiles = map[string]bool{
	"quest/sentinel/got_hook.h":       true,
	"quest/sentinel/hook_install.h":   true,
	"quest/sentinel/callback_thunk.h": true,
}

var asmEntryInstallerRe = regexp.MustCompile(`\b(AsmEntryInstaller|InstallAsmEntry)\b`)

// The message for a file (slash path relative to src/) that names the installer where it may not, or "".
func asmEntryInstallerViolation(rel, text string) string {
	if !asmEntryInstallerRe.MatchString(text) || strings.HasPrefix(rel, "quest/tests/") || asmEntryInstallerFiles[rel] ||
		strings.HasPrefix(rel, "quest/combat/") {
		return ""
	}
	return rel + " names AsmEntryInstaller or InstallAsmEntry; only got_hook.h, hook_install.h, callback_thunk.h, src/quest/combat and src/quest/tests may (ADR 0046 rule 2)"
}

func TestAsmEntryInstallerPinNamesWhoMayCallIt(t *testing.T) {
	const call = "sentinel::InstallAsmEntry(hook, target, kEntry, &next);"
	for _, rel := range []string{
		"quest/combat/dronemuzzle.cpp",
		"quest/tests/got_hook_test.cpp",
		"quest/sentinel/hook_install.h",
	} {
		if v := asmEntryInstallerViolation(rel, call); v != "" {
			t.Errorf("%s may name the installer, got %q", rel, v)
		}
	}
	for _, rel := range []string{
		"quest/plugins/example/src/dronemuzzle.cpp", // a plugin's file is not combat code
		"quest/sentinel/entry.cpp",
		"quest/combat_libs/x.cpp", // a prefix test on "quest/combat" would let this through
		"quest/plugin/slot_hook.cpp",
		"runtime/patch/mode_patches.cpp",
	} {
		if v := asmEntryInstallerViolation(rel, call); !strings.Contains(v, rel) {
			t.Errorf("%s must be refused for naming the installer, got %q", rel, v)
		}
	}
	if v := asmEntryInstallerViolation("quest/sentinel/entry.cpp", "friend struct AsmEntryInstaller;"); v == "" {
		t.Errorf("the type's name is pinned as well as the function's")
	}
	if v := asmEntryInstallerViolation("quest/sentinel/entry.cpp", "// an AsmEntryInstallerLike name is a different identifier"); v != "" {
		t.Errorf("the match is on whole identifiers, got %q", v)
	}
}

func TestRawInstallOnlyInTests(t *testing.T) {
	root, err := filepath.Abs("../../src")
	if err != nil {
		t.Fatal(err)
	}
	exts := map[string]bool{".cpp": true, ".cc": true, ".cxx": true, ".h": true, ".hpp": true, ".inc": true}
	testFiles := map[string]bool{} // slash paths relative to src/, everything under quest/tests
	err = filepath.Walk(filepath.Join(root, "quest", "tests"), func(p string, info os.FileInfo, werr error) error {
		if werr != nil || info.IsDir() {
			return werr
		}
		rel, _ := filepath.Rel(root, p)
		testFiles[filepath.ToSlash(rel)] = true
		return nil
	})
	if err != nil {
		t.Fatal(err)
	}
	if len(testFiles) < 5 {
		t.Fatalf("found only %d files under src/quest/tests: the walk is looking at nothing", len(testFiles))
	}
	seen := 0
	installerSeen := map[string]bool{}
	asmInstallerSeen := map[string]bool{}
	err = filepath.Walk(root, func(p string, info os.FileInfo, werr error) error {
		if werr == nil && info.Mode()&os.ModeSymlink != 0 {
			// filepath.Walk does not follow a symlink, so a link under src/ would hide the files behind it
			// from this scan. None exists; one appearing is an error to be looked at, not a gap.
			t.Errorf("%s is a symlink under src/: the scan does not follow it", p)
			return nil
		}
		if werr != nil || info.IsDir() || !exts[filepath.Ext(p)] {
			return werr
		}
		data, rerr := os.ReadFile(p)
		if rerr != nil {
			return rerr
		}
		relOS, _ := filepath.Rel(root, p)
		rel := filepath.ToSlash(relOS)
		inTests := strings.HasPrefix(rel, "quest/tests/")
		if strings.Contains(string(data), "GotHookTestAccess") {
			seen++
			if rel != "quest/sentinel/got_hook.h" && !inTests {
				t.Errorf("%s names GotHookTestAccess; only got_hook.h and src/quest/tests may", rel)
			}
		}
		if strings.Contains(string(data), "PluginHandlerInstaller") {
			installerSeen[rel] = true
			if !inTests && !pluginInstallerFiles[rel] {
				t.Errorf("%s names PluginHandlerInstaller; only got_hook.h, got_hook.cpp and plugin/slot_hook.cpp may (ADR 0034)", rel)
			}
		}
		if asmEntryInstallerRe.MatchString(string(data)) {
			asmInstallerSeen[rel] = true
		}
		if v := asmEntryInstallerViolation(rel, string(data)); v != "" {
			t.Error(v)
		}
		// Other tests (src/runtime/tests, ...) may include the shared test vectors; production may not.
		if !strings.Contains("/"+rel, "/tests/") {
			for _, m := range includeRe.FindAllStringSubmatch(string(data), -1) {
				for _, cand := range []string{
					path.Join(path.Dir(rel), m[1]),
					path.Clean(m[1]),
					path.Join("quest/sentinel", m[1]),
				} {
					if testFiles[cand] {
						t.Errorf("%s includes %s, which resolves to %s under src/quest/tests; production code must not", rel, m[1], cand)
						break
					}
				}
			}
		}
		return nil
	})
	if err != nil {
		t.Fatal(err)
	}
	if seen < 2 {
		t.Errorf("GotHookTestAccess found in %d files, want at least got_hook.h and the host test", seen)
	}
	for f := range pluginInstallerFiles {
		if !installerSeen[f] {
			t.Errorf("%s does not name PluginHandlerInstaller: the pin is looking at nothing", f)
		}
	}
	for f := range asmEntryInstallerFiles {
		if !asmInstallerSeen[f] {
			t.Errorf("%s does not name the assembly-entry installer: the pin is looking at nothing", f)
		}
	}
}

// The hook backend is compiled once. Every Quest target links the one static
// library; a second compile would give that copy its own write lock and slot
// registry. Counted from the configured build graph, so a GLOB, an included
// .cmake file or a computed path cannot hide a second copy.
func TestBackendCompiledOnce(t *testing.T) {
	requireArtifact(t)
	p, err := filepath.Abs("../../build/android-arm64/build.ninja")
	if err != nil {
		t.Fatal(err)
	}
	data, err := os.ReadFile(p)
	if err != nil {
		t.Fatalf("cannot read the configured build graph %s (run `just build-android`): %v", p, err)
	}
	var rules []string
	for _, line := range strings.Split(string(data), "\n") {
		if !strings.HasPrefix(line, "build ") {
			continue
		}
		out := strings.TrimPrefix(line, "build ")
		if i := strings.Index(out, ": "); i >= 0 {
			out = out[:i]
		}
		if strings.HasSuffix(strings.Fields(out + " x")[0], "got_hook.cpp.o") {
			rules = append(rules, out)
		}
	}
	if len(rules) != 1 {
		t.Errorf("got_hook.cpp is compiled %d times in the Quest build, want 1 (link nevr_quest_got_hook instead): %v", len(rules), rules)
	}
}

// callback_thunk.h's exception contract depends on the sentinel having its own
// C++ runtime while libr15.so uses libc++_shared.so. If the sentinel starts
// linking libc++_shared.so, that contract (and docs/adr/0003) must be revisited.
// "The sentinel" is both objects: the shim (libovrplatformloader.so) and the runtime
// library (libnevr-runtime.so), which runs the hooks since 900d78d77 / 590a48321.
func TestStlContract(t *testing.T) {
	requireArtifact(t)
	for name, path := range map[string]string{"shim": soPath(t), "runtime": runtimeSoPath(t)} {
		t.Run(name, func(t *testing.T) {
			dyn := run(t, "readelf", "-d", path)
			if strings.Contains(dyn, "libc++_shared.so") {
				t.Errorf("%s NEEDs libc++_shared.so; revisit the Exceptions section of callback_thunk.h and ADR 0003\n%s", path, dyn)
			}
			exported := run(t, "nm", "-D", "--defined-only", path)
			for _, sym := range []string{"__cxa_throw", "__cxa_begin_catch", "__gxx_personality_v0"} {
				if strings.Contains(exported, sym) {
					t.Errorf("C++ runtime symbol %s is exported by %s", sym, path)
				}
			}
		})
	}
}

// heavyLink matches what must not reach the sentinel unguarded: token auth, libcurl, OpenSSL.
var heavyLink = regexp.MustCompile(`libnevr_quest_token_auth\.a|lib(ssl|crypto|curl)\.a|(^|\s)-l(ssl|crypto|curl)(\s|$)`)

// sentinelLinkViolations reads a build.ninja and judges the sentinel's link statement: when it
// carries token auth, libcurl or OpenSSL it must also carry -Wl,--exclude-libs,ALL, because the
// game's own libraries export an older OpenSSL/libcurl and have the sentinel as DT_NEEDED.
func sentinelLinkViolations(ninja string) []string {
	lines := strings.Split(ninja, "\n")
	start := -1
	for i, l := range lines {
		if strings.HasPrefix(l, "build sentinel/libovrplatformloader.so:") {
			start = i
			break
		}
	}
	if start < 0 {
		return []string{"no link statement for sentinel/libovrplatformloader.so in build.ninja"}
	}
	block := lines[start]
	for _, l := range lines[start+1:] {
		if !strings.HasPrefix(l, "  ") {
			break
		}
		block += "\n" + l
	}
	var v []string
	if heavyLink.MatchString(block) && !strings.Contains(block, "--exclude-libs,ALL") {
		v = append(v, "the sentinel link line carries token auth/libcurl/OpenSSL without -Wl,--exclude-libs,ALL")
	}
	return v
}

// The real, configured link line of the built sentinel.
// The sentinel's DT_NEEDED list is exactly the forward-to-original plus bionic. Everything else it uses at
// run time (libvulkan, libEGL, libGLESv3, libandroid, libvrapi, libopenxr_loader for the hardware dump, #335)
// is reached with dlopen/dlsym, so a stray -l link shows up here instead of as a new load-time dependency of
// the game.
func TestSentinelNeededList(t *testing.T) {
	requireArtifact(t)
	dyn := run(t, "readelf", "-d", soPath(t))
	var got []string
	for _, line := range strings.Split(dyn, "\n") {
		if !strings.Contains(line, "(NEEDED)") {
			continue
		}
		if i, j := strings.Index(line, "["), strings.LastIndex(line, "]"); i >= 0 && j > i {
			got = append(got, line[i+1:j])
		}
	}
	want := map[string]bool{"libovrplatformloader_orig.so": true, "liblog.so": true, "libdl.so": true, "libm.so": true, "libc.so": true}
	for _, lib := range got {
		if !want[lib] {
			t.Errorf("sentinel NEEDs %s; reach it with dlopen/dlsym instead (DT_NEEDED: %v)", lib, got)
		}
	}
	if len(got) == 0 {
		t.Errorf("no DT_NEEDED entries read from readelf -d: the check is blind\n%s", dyn)
	}
}

func TestSentinelLinkLineGuard(t *testing.T) {
	requireArtifact(t)
	p, err := filepath.Abs("../../build/android-arm64/build.ninja")
	if err != nil {
		t.Fatal(err)
	}
	data, err := os.ReadFile(p)
	if err != nil {
		t.Fatalf("cannot read the configured build graph %s (run `just build-android`): %v", p, err)
	}
	for _, v := range sentinelLinkViolations(string(data)) {
		t.Error(v)
	}
}

// The guard itself, on synthetic link statements.
func TestSentinelLinkLineGuardJudgesLinkStatements(t *testing.T) {
	stmt := func(libs, flags string) string {
		return "build sentinel/libovrplatformloader.so: LINK a.o b.o\n  LINK_FLAGS = -shared " + flags +
			"\n  LINK_LIBRARIES = " + libs + "\n  OBJECT_DIR = x\nbuild other: PHONY\n"
	}
	const guard = "-Wl,--exclude-libs,ALL"
	cases := []struct {
		name  string
		ninja string
		bad   bool
	}{
		{"plain sentinel", stmt("sentinel/libnevr_quest_got_hook.a -llog -ldl", guard), false},
		{"plain sentinel without the flag", stmt("sentinel/libnevr_quest_got_hook.a -llog", ""), false},
		{"token auth with the flag", stmt("libnevr_quest_token_auth.a vcpkg/lib/libssl.a", guard), false},
		{"token auth without the flag", stmt("libnevr_quest_token_auth.a -llog", ""), true},
		{"libssl by path without the flag", stmt("/x/vcpkg_installed/arm64-android/lib/libssl.a -llog", ""), true},
		{"libcrypto without the flag", stmt("sentinel/libcrypto.a", ""), true},
		{"libcurl without the flag", stmt("vcpkg/lib/libcurl.a", ""), true},
		{"-lcurl without the flag", stmt("-lcurl -llog", ""), true},
		{"the flag on another target only", stmt("libnevr_quest_token_auth.a", "") +
			"build other.so: LINK c.o\n  LINK_FLAGS = " + guard + "\n", true},
		{"no sentinel statement at all", "build other.so: LINK c.o\n", true},
	}
	for _, c := range cases {
		got := sentinelLinkViolations(c.ninja)
		if (len(got) > 0) != c.bad {
			t.Errorf("%s: violations=%v, want bad=%v", c.name, got, c.bad)
		}
	}
}
