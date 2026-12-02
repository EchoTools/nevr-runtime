package main

import (
	"bytes"
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"testing"
)

// flatMapFixture is a file shaped like service_map.cpp: the declaration, the map's open, rows, the close. The rows the
// rule must flag are the ones whose left column is not `nevr_<snake_case>`.
const flatMapFixture = `#include "x.h"
namespace nevr {
const std::unordered_map<std::string, std::string>& FlatKeyMap() {
  static const std::unordered_map<std::string, std::string> kMap = {
      {"nevr_socket_uri", "services.socket_uri"},
      {"loginservice_host", "services.login"},
      {"nevr_serverdb_uri", "services.serverdb_uri"},
      {"external_ip", "network.external_ip"},
      {"nevr_bad-key", "x.y"},
  };
  return kMap;
}
}
`

func TestFlatKeyFindings(t *testing.T) {
	got, exempt := flatKeyFindings("service_map.cpp", []byte(flatMapFixture))
	if exempt != 2 {
		t.Errorf("exempt = %d, want 2 (loginservice_host and external_ip, naming.md:266)", exempt)
	}
	want := []struct {
		line int
		key  string
	}{{9, "nevr_bad-key"}}
	if len(got) != len(want) {
		t.Fatalf("findings = %d, want %d: %+v", len(got), len(want), got)
	}
	for i, w := range want {
		if got[i].Line != w.line {
			t.Errorf("finding %d: line = %d, want %d", i, got[i].Line, w.line)
		}
		if !strings.Contains(got[i].Evidence, `"`+w.key+`"`) {
			t.Errorf("finding %d: evidence %q does not hold %s", i, got[i].Evidence, w.key)
		}
		if got[i].Rule != ruleFlatConfigKey {
			t.Errorf("finding %d: rule = %q", i, got[i].Rule)
		}
	}
}

// knownSectionsFixture is shaped like nevr_config.cpp: the definition, then the combat entry with keys on several lines.
// dronemuzzle is in the inheritedNames table; a_bad-Key is not snake_case; nevr_combat_shape is both.
const knownSectionsFixture = `#include "x.h"
const std::map<std::string, std::set<std::string>>& KnownSections() {
  static const std::map<std::string, std::set<std::string>> kSections = WithPcCombatKeys({
      {"identity", {"discord_id"}},
      {"combat", {"nevr_combat_shape", "dronemuzzle", "a_bad-Key",
                  "force", "meshstep", "impactsnd"}},
  });
  // A quoted token after the list is not a key; the parser stops at the list's close.
  static const char* kNotAKey = "not-a-key";
  return kSections;
}
`

func TestCombatKeyFindings(t *testing.T) {
	inherited := loadInheritedNames(inheritedNames)
	got := combatKeyFindings("nevr_config.cpp", []byte(knownSectionsFixture), inherited)
	// dronemuzzle and meshstep are inherited; a_bad-Key is not snake_case; nevr_combat_shape and force pass.
	want := []struct {
		key  string
		line int
	}{{"dronemuzzle", 5}, {"meshstep", 6}, {"a_bad-Key", 5}, {"impactsnd", 6}}
	if len(got) != len(want) {
		t.Fatalf("findings = %d, want %d: %+v", len(got), len(want), got)
	}
	for _, w := range want {
		found := false
		for _, f := range got {
			if f.Line == w.line && strings.Contains(f.Evidence, `"`+w.key+`"`) {
				found = true
			}
		}
		if !found {
			t.Errorf("no finding for %s at line %d; got %+v", w.key, w.line, got)
		}
	}
	for _, f := range got {
		for _, ok := range []string{`"nevr_combat_shape"`, `"force"`, `"combat"`} {
			if strings.Contains(f.Evidence, ok) && f.Rule != ruleCombatKey {
				t.Errorf("compliant key %s flagged: %+v", ok, f)
			}
		}
	}
}

func TestNamespaceFindings(t *testing.T) {
	fixture := `#include "x.h"
namespace Hooking {
int Attach(void);
}  // namespace Hooking
namespace nevr {
namespace detail {
int helper(void);
}  // namespace detail
}  // namespace nevr
namespace EchoVR::Symbols {
int kThing;
}
namespace sentinel::glue {
int glue(void);
}
namespace ix {
class WebSocket;
using WebSocketMessagePtr = std::unique_ptr<WebSocketMessage>;
}
namespace telemetry::v2 {
class EchoArenaFrame;
}
namespace sentinel {
struct ElfImage;
}
namespace vendor {
class Widget;
}
`
	got := namespaceFindings(lex("x.h", []byte(fixture)))
	want := map[string]int{"Hooking": 2, "sentinel::glue": 13, "sentinel": 23, "vendor": 26}
	if len(got) != len(want) {
		t.Fatalf("findings = %d, want %d: %+v", len(got), len(want), got)
	}
	for _, f := range got {
		line, ok := want[f.Subject]
		if !ok || f.Line != line || f.Rule != ruleNamespace {
			t.Errorf("finding %+v; want %v", f, want)
		}
	}
}

func TestDirectoryFindings(t *testing.T) {
	entries := []blobEntry{
		{path: "src/core/x.cpp"}, {path: "src/modules/platform-compat/src/y.cpp"},
		{path: "tools/cmd/build-gate/main.go"}, {path: "tools/not-a-command/bad-dir/x.go"},
		{path: "src/quest/vcpkg-overlay-ports/yaml-cpp/portfile.cmake"},
		{path: "src/quest/combat/mutants.d/meshstep.sh"}, {path: "docs/anything/x.md"},
	}
	got := directoryFindings(entries)
	want := map[string]bool{"src/modules/platform-compat": true, "tools/not-a-command/bad-dir": true, "tools/not-a-command": true}
	if len(got) != len(want) {
		t.Fatalf("findings = %d, want %d: %+v", len(got), len(want), got)
	}
	for _, f := range got {
		if !want[f.File] || f.Rule != ruleDirectory {
			t.Errorf("finding %+v; want the hyphenated directories the standard does not exempt", f)
		}
	}
}

func TestShortenedWord(t *testing.T) {
	for _, k := range []string{"impactsnd", "sensorwd", "custctx", "pfx", "instmodel"} {
		if shortenedWord(k) == "" {
			t.Errorf("%s: no prohibited abbreviation found", k)
		}
	}
	for _, k := range []string{"force", "refresh_rate", "drone_muzzle", "music"} {
		if a := shortenedWord(k); a != "" {
			t.Errorf("%s: %q found", k, a)
		}
	}
}

// codeFixture holds one site per code rule, and one commented and one string mention that no rule may flag.
const codeFixture = `#include "nevr/plugin_interface.h"
// NvrPluginInit and nEVRThing in a comment are prose.
inline constexpr const char* kNote = "NevRThing in a string is not an identifier";
extern "C" __declspec(dllexport) int NEVR_GetRuntimeApi(void);
extern "C" __declspec(dllexport) int NEVR_bad_name(void);
int NvrLegacyAlias(void);
using NvrPluginInfo [[deprecated("use NevrPluginInfo")]] = NevrPluginInfo;
int nEVRThing(void);
#define NEVR_MODULE_API extern "C" __declspec(dllexport)
NEVR_MODULE_API int token_auth_Init(void);
NEVR_MODULE_API int NEVR_ModuleThing(void);
`

func TestCodeNamingFindings(t *testing.T) {
	got, exempt := codeNamingFindings("x.h", []byte(codeFixture))
	if exempt != 1 {
		t.Errorf("exempt = %d, want 1 (the deprecated NvrPluginInfo alias, ADR 0043 decision 2)", exempt)
	}
	type want struct {
		rule string
		line int
		word string
	}
	wants := []want{
		{ruleExport, 5, "NvrLegacyAlias"}, // the published C ABI is Nevr*, never Nvr*
		{ruleExport, 6, "NEVR_bad_name"},
		{ruleSpelling, 8, "nEVRThing"},
		{ruleExport, 10, "token_auth_Init"},
	}
	seen := map[string]bool{}
	for _, f := range got {
		seen[f.Rule+"@"+itoa(f.Line)] = true
	}
	for _, w := range wants {
		if !seen[w.rule+"@"+itoa(w.line)] {
			t.Errorf("no %s finding at line %d (%s); got %+v", w.rule, w.line, w.word, got)
		}
	}
	if len(got) != len(wants) {
		t.Errorf("findings = %d, want %d: %+v", len(got), len(wants), got)
	}
}

func TestFileFindings(t *testing.T) {
	for _, p := range []string{"src/core/nevr_config.cpp", "tools/cmd/x/main.go", "src/quest/a/b_test.h",
		"tools/echomod/echomod/__init__.py", "tools/echomod/echomod/__main__.py"} {
		if got := fileFindings(p); len(got) != 0 {
			t.Errorf("%s: unexpected findings %+v", p, got)
		}
	}
	for _, p := range []string{"src/core/NeVrConfig.cpp", "src/core/nevr-config.cpp"} {
		got := fileFindings(p)
		if len(got) != 1 || got[0].Rule != ruleFile || got[0].File != p {
			t.Errorf("%s: findings = %+v, want one naming:file", p, got)
		}
	}
}

func TestCMakeTargetFindings(t *testing.T) {
	src := "add_library(launcher STATIC x.cpp)\nadd_library(nevr_core STATIC y.cpp)\n# add_executable(bad_name z.cpp)\nadd_executable(nevr_test_thing t.cpp)\nadd_library(nevr::plugin_sdk ALIAS nevr_plugin_sdk)\n" +
		"add_executable(echovr_server a.cpp)\nadd_library(LibOVRPlatform64_1 b.cpp)\nadd_executable(test_thing c.cpp)\nadd_executable(thing_test d.cpp)\nadd_library(ovrplatformloader e.cpp)\nadd_library(breakpad_client f.cpp)\n"
	got, exempt := cmakeTargetFindings("src/CMakeLists.txt", []byte(src))
	if len(got) != 1 || got[0].Line != 1 || !strings.Contains(got[0].Evidence, "launcher") {
		t.Fatalf("findings = %+v, want one at line 1 (launcher)", got)
	}
	if exempt != 6 {
		t.Errorf("exempt = %d, want 6 (the four named targets and the two test targets)", exempt)
	}
	// A test path is out of the count whatever the target is called (naming.md:285).
	if got, _ := cmakeTargetFindings("src/runtime/tests/targets/x.cmake", []byte("add_library(launcher STATIC x.cpp)\n")); len(got) != 0 {
		t.Errorf("a target in a test path was reported: %+v", got)
	}
}

func TestValidNEVRName(t *testing.T) {
	for _, n := range []string{"NEVR_PLUGIN_API", "NEVR_SOCKET_URI", "NEVR_GetRuntimeApi", "NEVR_SetGameModule"} {
		if !validNEVRName(n) {
			t.Errorf("%s is refused", n)
		}
	}
	for _, n := range []string{"NEVR_", "NEVR_bad_name", "NEVR_Get_runtime_api", "Nevr_Get", "NEVR_lower"} {
		if validNEVRName(n) {
			t.Errorf("%s is accepted", n)
		}
	}
}

// itoa is a one-line decimal conversion, so the test names a line without an import.
func itoa(n int) string {
	if n == 0 {
		return "0"
	}
	var b [20]byte
	i := len(b)
	for n > 0 {
		i--
		b[i] = byte('0' + n%10)
		n /= 10
	}
	return string(b[i:])
}

// writeFixtureRepo makes a git repository with one committed tree. It returns its directory.
func writeFixtureRepo(t *testing.T, files map[string]string) string {
	t.Helper()
	dir := t.TempDir()
	run := func(args ...string) {
		cmd := exec.Command("git", append([]string{"-C", dir}, args...)...)
		cmd.Env = append(os.Environ(),
			"GIT_AUTHOR_NAME=test", "GIT_AUTHOR_EMAIL=test@example.invalid",
			"GIT_COMMITTER_NAME=test", "GIT_COMMITTER_EMAIL=test@example.invalid")
		if out, err := cmd.CombinedOutput(); err != nil {
			t.Fatalf("git %v: %v: %s", args, err, out)
		}
	}
	run("init", "-q")
	for p, text := range files {
		full := filepath.Join(dir, filepath.FromSlash(p))
		if err := os.MkdirAll(filepath.Dir(full), 0o755); err != nil {
			t.Fatal(err)
		}
		if err := os.WriteFile(full, []byte(text), 0o644); err != nil {
			t.Fatal(err)
		}
	}
	run("add", ".")
	run("commit", "-q", "-m", "fixture")
	return dir
}

// TestNamingCommandOnAFixtureRepo is the rule's own red and green: a tree whose names comply passes with exit 0, and the
// same tree with one inherited key and one legacy export fails with exit 1 and prints each violation's file and line.
func TestNamingCommandOnAFixtureRepo(t *testing.T) {
	compliant := map[string]string{
		"src/runtime/lifecycle/service_map.cpp": `const std::unordered_map<std::string, std::string>& FlatKeyMap() {
  static const std::unordered_map<std::string, std::string> kMap = {
      {"nevr_socket_uri", "services.socket_uri"},
  };
  return kMap;
}
`,
		"src/core/nevr_config.cpp": `const std::map<std::string, std::set<std::string>>& KnownSections() {
  static const std::map<std::string, std::set<std::string>> kSections = {
      {"combat", {"nevr_combat_shape", "force"}},
  };
  return kSections;
}
`,
		"src/core/thing.cpp":    "int thing(void) { return 0; }\n",
		"src/CMakeLists.txt":    "add_library(nevr_core STATIC thing.cpp)\n",
		"docs/notes/read me.md": "anything goes here\n",
	}
	dir := writeFixtureRepo(t, compliant)
	var out, errb bytes.Buffer
	if rc := cmdNaming([]string{"-repo", dir}, &out, &errb); rc != 0 {
		t.Fatalf("compliant tree: exit %d, stderr %q, stdout %q", rc, errb.String(), out.String())
	}
	if !strings.Contains(out.String(), "findings=0") {
		t.Errorf("compliant tree: summary %q", out.String())
	}

	broken := map[string]string{}
	for k, v := range compliant {
		broken[k] = v
	}
	broken["src/core/nevr_config.cpp"] = `const std::map<std::string, std::set<std::string>>& KnownSections() {
  static const std::map<std::string, std::set<std::string>> kSections = {
      {"combat", {"nevr_combat_shape", "dronemuzzle"}},
  };
  return kSections;
}
`
	dir = writeFixtureRepo(t, broken)
	out.Reset()
	errb.Reset()
	if rc := cmdNaming([]string{"-repo", dir}, &out, &errb); rc != exitInvalid {
		t.Fatalf("broken tree: exit %d, want %d; stderr %q", rc, exitInvalid, errb.String())
	}
	for _, want := range []string{"naming:combat-key src/core/nevr_config.cpp:3:", "dronemuzzle", "findings=1"} {
		if !strings.Contains(out.String(), want) {
			t.Errorf("broken tree: output %q lacks %q", out.String(), want)
		}
	}
}

// naming.md "Names in the tree that are not models" keeps the module exports of token_auth and platform_compat
// without the NEVR_ prefix, and their siblings: a finding for them is the audit disagreeing with the standard.
func TestKeptModuleExportsAreNotFindings(t *testing.T) {
	src := "NEVR_MODULE_API int token_auth_Init(const NevrModuleContext* ctx) {\n" +
		"NEVR_MODULE_API const char* TokenAuth_GetToken(void) {\n" +
		"NEVR_MODULE_API int platform_compat_Init(const NevrModuleContext* ctx) {\n" +
		"NEVR_MODULE_API int other_mod_Init(void) {\n"
	got, exempt := codeNamingFindings("src/modules/token_auth/src/token_auth.cpp", []byte(src))
	if exempt != 3 {
		t.Errorf("exempt = %d, want 3 (the kept token_auth and platform_compat exports)", exempt)
	}
	if len(got) != 1 || got[0].Subject != "other_mod_Init" {
		t.Errorf("findings = %+v, want one export finding for other_mod_Init only", got)
	}
}

// naming.md "The name" and N-COLLIDE: two entries of one directory equal once case, `_` and `-` are ignored.
func TestCollideFindings(t *testing.T) {
	got := collideFindings([]string{
		"src/x/table_step.cpp", "src/x/tablestep.cpp", // a pair: each reads as a typo of the other
		"src/x/music.h", "src/x/music.cpp", // one name (same stem, different extension)
		"src/y/table_step.cpp",                                   // another directory: no pair
		"tools/package-release/a.go", "tools/package_release.py", // a directory beside a file: a pair (naming.md example)
	})
	if len(got) != 2 {
		t.Fatalf("findings = %+v, want two %s findings (src/x and tools)", got, ruleCollide)
	}
	files := map[string]bool{}
	for _, f := range got {
		if f.Rule != ruleCollide {
			t.Fatalf("finding %+v is not %s", f, ruleCollide)
		}
		files[f.File] = true
	}
	if !files["src/x"] || !files["tools"] {
		t.Fatalf("findings are at %v, want src/x and tools", files)
	}
}

// naming.md "File roles" and N-ROLES: a stem ends in no `_core`, has no quest/win/pc/android word after its first.
// The test_<stem>.cpp form is not in this check: the audit reads no test path (naming.md "What checks it").
func TestRoleFindings(t *testing.T) {
	for _, p := range []string{"src/runtime/patch/ui_texture_mips.cpp", "src/runtime/x/quest_config.cpp", "src/x/a_rules.h"} {
		if got := roleFindings(p); len(got) != 0 {
			t.Errorf("%s: unexpected findings %+v", p, got)
		}
	}
	for _, p := range []string{"src/runtime/patch/crash_first_win.cpp", "src/runtime/x/ui_text_quest.cpp",
		"src/runtime/x/state_core.h"} {
		got := roleFindings(p)
		if len(got) != 1 || got[0].Rule != ruleRole || got[0].File != p {
			t.Errorf("%s: findings = %+v, want one %s finding", p, got, ruleRole)
		}
	}
}
