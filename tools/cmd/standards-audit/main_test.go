package main

import (
	"bytes"
	"encoding/json"
	"fmt"
	"io"
	"log/slog"
	"os"
	"path/filepath"
	"reflect"
	"sort"
	"strings"
	"testing"
	"time"

	"github.com/EchoTools/nevr-runtime/tools/internal/testkit"
)

const (
	fixtureFilePerm = 0o644
	fixtureDirPerm  = 0o755
	identicalLines  = 2 // the identical lines of TestTwoIdenticalLinesGetDistinctIDs
	agentName       = "test-seat"
	modelName       = "test-model"
)

// fixedUnix is the generated_at of a fixture report (2026-11-24T00:00:00Z).
const fixedUnix = 1795564800

var fixedNow = time.Unix(fixedUnix, 0).UTC()

// fixture makes a repository whose one commit holds files, and returns its path and environment.
func fixture(t *testing.T, files map[string]string) (string, []string) {
	t.Helper()
	return fixtureMsg(t, files, "fixture")
}

// fixtureMsg is fixture with the commit message msg, which the commit-backed rules read.
func fixtureMsg(t *testing.T, files map[string]string, msg string) (string, []string) {
	t.Helper()
	repoDir := testkit.GitRepo(t)
	env := testkit.Env(t)
	commitFiles(t, env, repoDir, files, msg)
	return repoDir, env
}

func commitFiles(t *testing.T, env []string, repoDir string, files map[string]string, msg string) {
	t.Helper()
	for p, body := range files {
		full := filepath.Join(repoDir, filepath.FromSlash(p))
		if err := os.MkdirAll(filepath.Dir(full), fixtureDirPerm); err != nil {
			t.Fatal(err)
		}
		if err := os.WriteFile(full, []byte(body), fixtureFilePerm); err != nil {
			t.Fatal(err)
		}
	}
	testkit.Git(t, env, repoDir, "add", "-A")
	testkit.Git(t, env, repoDir, "commit", "-q", "-m", msg)
}

// ruleDocs are the rule sources a fixture carries, so ruleSources has something to read.
var ruleDocs = map[string]string{
	"AGENTS.md":                 "# AGENTS.md\n",
	"docs/standards/naming.md":  "# naming\n",
	"docs/adr/0034-one-hook.md": "# ADR 0034\n\nStatus: proposed. Applies to both.\n\n## Finding a violation\n\n- **H1.** a\n- **H2.** b\n- **H3.** c\n- an unlabelled check\n\n## Consequences\n\n- **X9.** not an item\n",
	"docs/adr/0001-first.md":    "# ADR 0001\n\nStatus: Accepted, live.\n",
}

func withDocs(files map[string]string) map[string]string {
	out := map[string]string{}
	for k, v := range ruleDocs {
		out[k] = v
	}
	for k, v := range files {
		out[k] = v
	}
	return out
}

// shim is the DetourAttach macro and the file behind it that installs through PatchDetour, as plugin_compat does.
var shim = map[string]string{
	"src/runtime/combat/plugin_compat.h":   "#define DetourAttach(real, detour) \\\n  ::plugin_compat::Attach(real, detour)\n",
	"src/runtime/combat/plugin_compat.cpp": "LONG Attach(PVOID* real, PVOID detour) {\n  if (!PatchDetour(real, detour, \"x\")) return 1;\n  return 0;\n}\n",
}

// planted holds one instance of every shape the catalog refuses.
const planted = `// nEVR port of he_is_the_cat's VeilNet, compiled into the runtime nearly as he wrote it.
#include "runtime/combat/plugin_compat.h"
sendto_fn Real_sendto = sendto;
void Send() { Real_sendto(s, buf, 1, 0, to, 2); }
int Hooked_sendto(int s) { return Real_sendto(s, buf, 1, 0, to, 2); }
void Install() {
  DetourAttach(&(PVOID &)Real_sendto, Hooked_sendto);
  DetourAttach(&(PVOID &)g_real_log, (PVOID)HookedLog);
  g_tick = CreateThread(nullptr, 0, Tick, nullptr, 0, nullptr);
  VirtualProtect(site, 4, PAGE_EXECUTE_READWRITE, &old);
  *(void *volatile *)(base + 8) = (void *)Fn;
  ProcessMemcpy(site, jump, sizeof(jump), &error, "blind write");
  longjmp(g_gameLoopJmpBuf, 1);
  if (setjmp(frame.buf)) return;
  MH_CreateHook(target, detour, &orig);
  g_veh = AddVectoredExceptionHandler(1, &Filter);
  nevr_party_invite_gate::InstallDispatchObserver(base, &Observe);
  nevr_menu_version_label::SetTextFilter(nullptr);
  AttachTracked(&(PVOID &)Real_Tracked, Hooked_Tracked);
}
void AttachTracked(PVOID *real, PVOID hook) {
  if (DetourAttach(real, hook) != NO_ERROR) return;
}
#if 0
void Off() { VirtualProtect(p, 4, PAGE_EXECUTE_READWRITE, &old); }
#endif
`

// longLine is a site whose line is longer than a finding keeps as evidence.
var longLine = "void L() { VirtualProtect(q, 4, PAGE_EXECUTE_READWRITE, &old); } // " + strings.Repeat("x", evidenceMax) + "\n"

// farCompare compares expected bytes one line further back than the look-back reaches, then writes.
var farCompare = "void Far() {\n  if (memcmp(site, kBytes, 4)) return;\n" + strings.Repeat("\n", prologueLookback) +
	"  ProcessMemcpy(site, jump, 4, &error, \"far\");\n}\n"

const plantedQuest = `// A twin of VeilNet's client.
void Install() {
  const sentinel::GotStatus recv = InstallOne<RecvThunk>(g_recvHook, LibcTarget(kRecvfromSymbol));
}
`

const plantedScript = `void Register() {
  const nevr_script_hooks::Hook rows[] = {
      {kScript, kRva, kPrologue, sizeof kPrologue, reinterpret_cast<void*>(&Value), reinterpret_cast<void**>(&g_v), "row"},
  };
  const nevr_script_hooks::Slot slots[] = {
      {kScript, kSlotRva, reinterpret_cast<void*>(&Accessor), &g_accessor, &g_module, "slot"},
  };
  const nevr_script_hooks::Patch patches[kCount] = {
      {kScript, kPatchRva, kOn, kOff, sizeof kOn, "patch"},
  };
  { VirtualProtect(z, 4, PAGE_EXECUTE_READWRITE, &old); }
}
`

type want struct{ rule, file, verdict string }

func has(fs []Finding, w want) bool {
	for _, f := range fs {
		if f.Rule == w.rule && f.File == w.file && f.Verdict == w.verdict {
			return true
		}
	}
	return false
}

func runFixture(t *testing.T, repoDir string, scope ...string) Report {
	t.Helper()
	rep, err := audit(repo{dir: repoDir}, "HEAD", "HEAD", scope, agentName, modelName, fixedNow)
	if err != nil {
		t.Fatalf("audit: %v", err)
	}
	return rep
}

func TestPlantedViolationsAreFound(t *testing.T) {
	notScanned := []string{"src/runtime/combat/tests/fixture.cpp", "src/runtime/combat/a_test.cpp", "src/runtime/combat/test_b.cpp",
		"src/runtime/combat/test/fixture2.cpp", "src/runtime/combat/notes.md"}
	files := withDocs(map[string]string{
		"src/runtime/combat/bad.cpp":    planted,
		"src/quest/combat/twin.cpp":     plantedQuest,
		"src/quest/combat/plain.cpp":    "void I() { InstallOne<T>(g_h, target, lookup); }\n",
		"src/quest/combat/template.cpp": "template <typename T> sentinel::GotStatus Install(T& h) { return InstallOne<T>(h, target, lookup); }\n",
		"src/runtime/combat/script.cpp": plantedScript,
		"src/runtime/combat/script_rt.cpp": "void R() {\n  nevr_script_hooks::Hook rows[kCount];\n  Fill(rows);\n" +
			"  nevr_script_hooks::Register(rows, kCount);\n}\n",
		"src/runtime/combat/long.cpp":    longLine,
		"src/runtime/combat/far.cpp":     farCompare,
		"src/runtime/combat/relay.cpp":   "int Hooked_sendto(int s) { return Real_sendto(s, b, 1, 0, t, 2); }\nvoid S() { g_t = CreateThread(nullptr, 0, W, nullptr, 0, nullptr); }\n",
		"src/runtime/combat/guarded.cpp": "void G() {\n  nevr_hook_guard::Record(t, \"g\");\n  MH_CreateHook(reinterpret_cast<LPVOID>(t), d, &o);\n}\n",
		"src/runtime/hook/loader.cpp": "namespace nevr_loader {\nstatic MH_STATUS HookCreate(void* target, void* detour, void** original) {\n" +
			"  return MH_CreateHook(target, detour, original);\n}\nint Install() {\n  if (HookCreate(s.target, s.detour, s.original) == MH_OK) {\n" +
			"    nevr_hook_guard::Record(s.target, s.name);\n  }\n  return 0;\n}\n}  // namespace nevr_loader\n",
		"src/runtime/hook/raw.cpp": "void Before() {\n  nevr_hook_guard::Record(early, \"before\");\n}\nvoid Boot() {\n" +
			"  BOOL r1 = Hooking::Attach(reinterpret_cast<PVOID*>(&Fn), reinterpret_cast<PVOID>(FnHook));\n" +
			"  BOOL r2 = nevr_hooking::Attach(reinterpret_cast<PVOID*>(&Fn2), reinterpret_cast<PVOID>(FnHook2));\n" +
			"  MH_CreateHook(early, d, &o);\n  MH_CreateHook(late, d, &o);\n}\n" +
			"void After() {\n  nevr_hook_guard::Record(late, \"after\");\n}\n",
		"src/quest/combat/other.cpp": "// docs/quest/combat/levelname.md has the disassembly reads.\nvoid I() { InstallOne<T>(g_o, target, lookup); }\n",
		"src/runtime/combat/credited.cpp": "// Ported from he_is_the_cat's fix_x.py (read as text at 82ad7ba), reconstructed here as a hook.\n" +
			"void C() { PatchDetour(&g_c, reinterpret_cast<PVOID>(&H), \"c\"); }\n",
		"src/runtime/hook/mixed.cpp":  "void M() {\n  MH_CreateHook(one, d, &o);\n  nevr_hook_guard::Record(two, \"two\");\n}\n",
		"src/runtime/hook/cast.cpp":   "void Boot2(int mode) {\n  MH_CreateHook((LPVOID)kTargetVa, d, &o);\n}\n",
		"src/runtime/hook/global.cpp": "nevr_hook_guard::Record(t, \"g\");\nstatic const MH_STATUS kOk = MH_CreateHook(t, d, &o);\n",
		"src/runtime/combat/peer.cpp": "void P() {\n  DetourAttach(&(PVOID &)Real_resendto, Hooked_resendto);\n" +
			"  DetourAttach(&(PVOID &)Real_sendtox, Hooked_sendtox);\n}\n",
		"src/runtime/combat/whole.cpp":    "// Ported whole from the upstream file.\nvoid W() { PatchDetour(&g_w, H, \"w\"); }\n",
		"src/runtime/combat/verbatim.cpp": "// Taken verbatim from the reference build.\nvoid V() { PatchDetour(&g_v, H, \"v\"); }\n",
		"src/runtime/combat/owed.cpp":     "// The function is to be reconstructed after the release.\nvoid O() { PatchDetour(&g_o, H, \"o\"); }\n",
		"src/runtime/combat/theirs.cpp":   "// Compiled nearly as they wrote it.\nvoid T() { PatchDetour(&g_t, H, \"t\"); }\n",
		"src/runtime/hook/targets.cpp": "void Q1() { nevr_hook_guard::Record(a.target, \"a\"); MH_CreateHook(b.target, d, &o); }\n" +
			"void Q2() { nevr_hook_guard::Record(p->x, \"p\"); MH_CreateHook(q->x, d, &o); }\n" +
			"void Q3() { nevr_hook_guard::Record(A::F, \"a\"); MH_CreateHook(B::F, d, &o); }\n" +
			"void Q4() { nevr_hook_guard::Record(a.b.c, \"a\"); MH_CreateHook(z.b.c, d, &o); }\n" +
			"void Q5() { Other::Record(t5, \"o\"); MH_CreateHook(t5, d, &o); }\n" +
			"void Q6() { nevr_hook_guard::Record(x6, \"x\"); nevr_hook_guard::Record(t6, \"t\"); MH_CreateHook(t6, d, &o); }\n" +
			"void Q7() { nevr_hook_guard::Record(pick(a, t7), \"p\"); MH_CreateHook(pick(a, u7), d, &o); }\n" +
			"void Q8() { nevr_hook_guard::Record(0, \"z\"); MH_CreateHook(0, d, &o); }\n" +
			"void Q9() { nevr_hook_guard::Record(s->t, \"s\"); MH_CreateHook(s->u, d, &o); }\n",
		"src/quest/combat/legacy.cpp": "void L() { InstallImportHook(\"libr15.so\", \"Fn\", &Hook); }\n",
		"src/runtime/hook/script_hooks.cpp": "void Apply() { InterlockedExchangePointer(at, s->replacement); }\n" +
			"bool WritePatch() { return ProcessMemcpy(dest, src, n, nullptr, \"script patch\"); }\n",
		"src/runtime/combat/tracked_only.cpp": "void T() { AttachTracked(&(PVOID &)Real_Z, Hooked_Z); }\n",
		"src/runtime/hook/process_memory.h":   "inline bool P() { return VirtualProtect(a, 1, PAGE_EXECUTE_READWRITE, &o); }\n",
		crashRecovery:                         "void R() { longjmp(g_gameLoopJmpBuf, 1); AddVectoredExceptionHandler(1, &H); }\n",
	})
	for _, p := range notScanned {
		files[p] = planted
	}
	for k, v := range shim {
		files[k] = v
	}
	repoDir, env := fixture(t, files)
	commitFiles(t, env, repoDir, map[string]string{
		"src/quest/combat/twin_why.cpp": "// VeilNet's twin.\n" + plantedQuest,
	}, "feat(quest): the client twin\n\nPlatform reason: libr15 reaches libc through its GOT, which the PC binary does not have.")
	rep := runFixture(t, repoDir, "src")
	bad, twin, script := "src/runtime/combat/bad.cpp", "src/quest/combat/twin.cpp", "src/runtime/combat/script.cpp"
	for _, p := range []string{"src/quest/combat/template.cpp", "src/runtime/combat/relay.cpp"} {
		for _, f := range rep.Findings {
			if f.File == p && f.Rule != rule0038D1 {
				t.Errorf("%s: a template declaration or a detour calling the real sendto was counted: %+v", p, f)
			}
		}
	}
	for _, w := range []struct{ file, rule, needle, verdict string }{
		{"src/runtime/hook/loader.cpp", rule0034H2, "if (HookCreate(", verdictCompliant},
		{"src/runtime/hook/raw.cpp", rule0034H2, "Hooking::Attach", verdictUnverified},
		{"src/runtime/hook/raw.cpp", rule0034H2, "nevr_hooking::Attach", verdictUnverified},
		{"src/runtime/hook/raw.cpp", rule0034H2, "MH_CreateHook(early", verdictUnverified},
		{"src/runtime/hook/raw.cpp", rule0034H2, "MH_CreateHook(late", verdictUnverified},
		{"src/quest/combat/legacy.cpp", rule0034H2, "InstallImportHook", verdictViolates},
		{"src/runtime/combat/script_rt.cpp", rule0034H2, "nevr_script_hooks::Register", verdictCompliant},
		{"src/runtime/combat/guarded.cpp", rule0034H2, "MH_CreateHook", verdictCompliant},
		{"src/quest/combat/other.cpp", rule0038D1, "InstallOne", verdictUnverified},
		{"src/runtime/combat/credited.cpp", rule0038D1, "PatchDetour", verdictUnverified},
		{"src/runtime/hook/mixed.cpp", rule0034H2, "MH_CreateHook(one", verdictUnverified},
		{"src/runtime/hook/cast.cpp", rule0034H2, "MH_CreateHook((LPVOID)", verdictUnverified},
		{"src/runtime/hook/global.cpp", rule0034H2, "MH_CreateHook(t", verdictUnverified},
		{"src/runtime/combat/whole.cpp", rule0038D1, "PatchDetour", verdictViolates},
		{"src/runtime/combat/verbatim.cpp", rule0038D1, "PatchDetour", verdictViolates},
		{"src/runtime/combat/owed.cpp", rule0038D1, "PatchDetour", verdictViolates},
		{"src/runtime/combat/theirs.cpp", rule0038D1, "PatchDetour", verdictViolates},
		{"src/runtime/hook/targets.cpp", rule0034H2, "void Q1()", verdictUnverified},
		{"src/runtime/hook/targets.cpp", rule0034H2, "void Q2()", verdictUnverified},
		{"src/runtime/hook/targets.cpp", rule0034H2, "void Q3()", verdictUnverified},
		{"src/runtime/hook/targets.cpp", rule0034H2, "void Q4()", verdictUnverified},
		{"src/runtime/hook/targets.cpp", rule0034H2, "void Q5()", verdictUnverified},
		{"src/runtime/hook/targets.cpp", rule0034H2, "void Q6()", verdictCompliant},
		{"src/runtime/hook/targets.cpp", rule0034H2, "void Q7()", verdictUnverified},
		{"src/runtime/hook/targets.cpp", rule0034H2, "void Q8()", verdictUnverified},
		{"src/runtime/hook/targets.cpp", rule0034H2, "void Q9()", verdictUnverified},
	} {
		found := false
		for _, f := range rep.Findings {
			if f.File == w.file && f.Rule == w.rule && f.Verdict == w.verdict && strings.Contains(f.Evidence, w.needle) {
				found = true
			}
		}
		if !found {
			t.Errorf("%s: missing %s %s on the line with %q", w.file, w.rule, w.verdict, w.needle)
		}
	}
	for _, f := range rep.Findings {
		if f.File == "src/runtime/hook/loader.cpp" && (strings.Contains(f.Evidence, "return MH_CreateHook(target") ||
			strings.HasPrefix(f.Evidence, "static MH_STATUS HookCreate")) {
			t.Errorf("a wrapper's definition or its own forwarding call was counted as a site: %+v", f)
		}
		if f.File == "src/runtime/combat/peer.cpp" && f.Rule == rule0051S1 {
			t.Errorf("a name that only contains sendto inside a longer word was read as a socket hook: %+v", f)
		}
		if f.File == bad && f.Rule == ruleN125 && strings.Contains(f.Evidence, "frame.buf") {
			t.Errorf("a setjmp on another buffer was counted against N125: %+v", f)
		}
	}
	for _, p := range append(notScanned, crashRecovery, "src/runtime/hook/process_memory.h", "src/quest/combat/plain.cpp") {
		for _, f := range rep.Findings {
			if f.File == p && (f.Rule != rule0034H2 && f.Rule != rule0038D1) {
				t.Errorf("%s: a finding where the catalog must not decide one: %+v", p, f)
			}
		}
	}
	for _, f := range rep.FilesScanned {
		for _, p := range notScanned {
			if f == p {
				t.Errorf("%s was scanned: tests and non-source files are out of scope", p)
			}
		}
	}
	violates, dead := 0, 0
	for _, f := range rep.Findings {
		if f.Verdict == verdictViolates {
			violates++
		}
		if f.Liveness == liveDead {
			dead++
		}
		if len(f.Evidence) > evidenceMax {
			t.Errorf("evidence of %d bytes, over the %d cap: %s", len(f.Evidence), evidenceMax, f.File)
		}
		if f.File == "src/runtime/combat/long.cpp" && len(f.Evidence) != evidenceMax {
			t.Errorf("a long line's evidence is %d bytes, want the cap %d", len(f.Evidence), evidenceMax)
		}
		if f.File == bad && strings.Contains(f.Evidence, "DetourAttach(real, hook)") {
			t.Errorf("a wrapper forwarding its parameter was counted as a site: %+v", f)
		}
		if f.File == bad && strings.Contains(f.Evidence, "SetTextFilter(nullptr)") {
			t.Errorf("an observer's removal was counted as an install: %+v", f)
		}
	}
	if rep.Summary.Violates != violates || rep.Summary.Findings != len(rep.Findings) || rep.Summary.Dead != dead ||
		rep.Summary.Live != len(rep.Findings)-dead || dead == 0 {
		t.Errorf("summary %+v does not count %d findings, %d VIOLATES, %d dead", rep.Summary, len(rep.Findings), violates, dead)
	}
	for _, w := range []want{
		{rule0034H2, "src/runtime/combat/guarded.cpp", verdictCompliant},
		{rulePrologue, "src/runtime/combat/far.cpp", verdictViolates},
		{ruleQuestCopy, "src/quest/combat/twin_why.cpp", verdictCompliant},
		{ruleN82, bad, verdictUnverified},
		{rule0051S1, bad, verdictViolates},
		{rule0034H1, bad, verdictViolates},
		{rule0034H2, bad, verdictCompliant},
		{rule0034H2, bad, verdictUnverified},
		{rule0038D1, bad, verdictViolates},
		{rule0038T1, bad, verdictViolates},
		{rulePrologue, bad, verdictViolates},
		{ruleN125, bad, verdictViolates},
		{rule0051S1, twin, verdictViolates},
		{ruleQuestCopy, twin, verdictViolates},
		{rule0034H2, twin, verdictCompliant},
		{rule0034H2, script, verdictCompliant},
		{rule0034H1, script, verdictViolates},
		{rule0038T1, script, verdictViolates},
		{rule0034H2, "src/runtime/combat/plugin_compat.h", verdictCompliant},
	} {
		if !has(rep.Findings, w) {
			t.Errorf("missing %s %s %s", w.rule, w.file, w.verdict)
		}
	}
	for _, w := range []struct{ rule, needle, verdict string }{
		{rule0034H2, "InstallDispatchObserver", verdictCompliant},
		{rule0034H2, "Real_Tracked", verdictCompliant},
		{rule0034H2, "MH_CreateHook(target", verdictUnverified},
		{rule0034H2, "Real_Z", verdictViolates},
		{rule0034H1, "VirtualProtect(z", verdictViolates},
		{rule0051S1, "g_real_log", verdictViolates},
		{rule0034H1, "(void *)Fn", verdictViolates},
	} {
		found := false
		for _, f := range rep.Findings {
			if f.Rule == w.rule && f.Verdict == w.verdict && strings.Contains(f.Evidence, w.needle) {
				found = true
			}
		}
		if !found {
			t.Errorf("missing %s %s on the line with %q", w.rule, w.verdict, w.needle)
		}
	}
	// The pass-through inside the socket detour is the detour, not a datagram of our own; the shim's own
	// PatchDetour(real, ...) is a wrapper; the slot writer is the mechanism of the slot row, not a site of its own.
	for _, f := range rep.Findings {
		if f.File == bad && f.Rule == rule0051S1 && strings.HasPrefix(f.Evidence, "int Hooked_sendto") {
			t.Errorf("the detour's own call of the real sendto was counted as a datagram of our own: %+v", f)
		}
		if f.File == "src/runtime/combat/plugin_compat.cpp" && f.Rule == rule0034H2 {
			t.Errorf("the shim's forwarding call was counted as a site: %+v", f)
		}
		if f.File == "src/runtime/hook/script_hooks.cpp" {
			t.Errorf("the slot writer's own line was counted: %+v", f)
		}
	}
	// Each planted line is decided once per rule.
	seen := map[string]bool{}
	for _, f := range rep.Findings {
		k := fmt.Sprintf("%s %s:%d", f.Rule, f.File, f.Line)
		if seen[k] {
			t.Errorf("a site was decided twice for one rule: %+v", f)
		}
		seen[k] = true
	}
}

// adr0051 is the part of ADR 0051 the catalog reads: its status and the items of its "Finding a violation" section.
const adr0051 = "# ADR 0051\n\nStatus: accepted. Applies to the runtime.\n\n## Finding a violation\n\n- **S1.** a socket hook\n- **S2.** a load\n\n## Consequences\n\n- none\n"

// TestADR0051S1IsTheRuleForTheTwoRulings holds that the socket-hook ruling and the outside-channel ruling are one
// catalog rule, ADR 0051's S1, and that the catalog keeps no ruling of its own.
func TestADR0051S1IsTheRuleForTheTwoRulings(t *testing.T) {
	const s1 = "adr:0051:S1"
	var mine []rule
	for _, r := range catalog {
		if r.ID == s1 {
			mine = append(mine, r)
		}
		if r.Kind == "ruling" || strings.HasPrefix(r.ID, "ruling:") {
			t.Errorf("the catalog still holds the ruling %s", r.ID)
		}
	}
	if len(mine) != 1 || mine[0].Kind != "adr" || mine[0].Ref != "0051" || mine[0].Section != "S1" || mine[0].Statement == "" {
		t.Errorf("the catalog's %s: %+v", s1, mine)
	}
	if catalogVersion != "3" {
		t.Errorf("catalog version %q: the H1 slot rule decides differently since version 2, so this is version 3", catalogVersion)
	}
	files := withDocs(map[string]string{
		"docs/adr/0051-socket.md":        adr0051,
		"src/runtime/combat/hook.cpp":    "sendto_fn Real_sendto = sendto;\nvoid Install() {\n  DetourAttach(&(PVOID &)Real_sendto, Hooked_sendto);\n}\n",
		"src/runtime/combat/channel.cpp": "void Install() {\n  DetourAttach(&(PVOID &)g_real_log, (PVOID)HookedLog);\n}\n",
		"src/runtime/combat/send.cpp":    "void Send() { Real_sendto(s, buf, 1, 0, to, 2); }\nvoid Run() { g_tick = CreateThread(nullptr, 0, Tick, nullptr, 0, nullptr); }\n",
	})
	repoDir, _ := fixture(t, files)
	rep := runFixture(t, repoDir, "src/runtime/combat")
	for _, w := range []struct{ file, needle, basis string }{
		{"src/runtime/combat/hook.cpp", "Real_sendto = sendto", "the saved real socket function"},
		{"src/runtime/combat/hook.cpp", "Hooked_sendto", "a hook on a socket function"},
		{"src/runtime/combat/channel.cpp", "g_real_log", "a hook that reads another module's log text"},
		{"src/runtime/combat/send.cpp", "Real_sendto(", "a datagram of our own sent on the game's socket"},
		{"src/runtime/combat/send.cpp", "CreateThread", "a thread started in a file that sends its own datagrams"},
	} {
		found := false
		for _, f := range rep.Findings {
			if f.Rule == s1 && f.File == w.file && f.Verdict == verdictViolates && strings.Contains(f.Evidence, w.needle) &&
				strings.Contains(f.Basis, w.basis) {
				found = true
			}
			if strings.HasPrefix(f.Rule, "ruling:") {
				t.Errorf("a finding under a ruling: %+v", f)
			}
		}
		if !found {
			t.Errorf("%s: no %s VIOLATES on the line with %q whose basis says %q", w.file, s1, w.needle, w.basis)
		}
	}
	for _, s := range rep.RuleSources {
		if s.Kind == "ruling" {
			t.Errorf("a ruling is listed as a rule source: %+v", s)
		}
	}
	for _, s := range rep.RuleSources {
		if s.Kind == "adr" && s.Ref == "0051" {
			if s.Status != "accepted" || strings.Join(s.ViolationItems, ",") != "S1,S2" || strings.Join(s.CheckedItems, ",") != "S1" {
				t.Fatalf("ADR 0051 source: %+v", s)
			}
			return
		}
	}
	t.Fatalf("ADR 0051 is not a rule source: %+v", rep.RuleSources)
}

func TestSlotVerdictDoesNotDependOnScope(t *testing.T) {
	slotOf := func(rep Report) Finding {
		for _, f := range rep.Findings {
			if f.Rule == rule0034H1 && f.File == "src/runtime/combat/script.cpp" {
				return f
			}
		}
		t.Fatalf("no slot row finding: %+v", rep.Findings)
		return Finding{}
	}
	for _, tc := range []struct {
		name, writer, verdict, basis string
	}{
		{"writer stores through PatchSlot", "void Apply() { PatchSlot(at, e, r, n); }\n", verdictCompliant, "PatchSlot"},
		{"writer stores with a bare InterlockedExchangePointer", "void Apply() { InterlockedExchangePointer(at, r); }\n", verdictViolates, "InterlockedExchangePointer"},
		{"writer stores with a bare InterlockedCompareExchangePointer", "void Apply() { InterlockedCompareExchangePointer(at, r, e); }\n", verdictViolates, "InterlockedCompareExchangePointer"},
		{"writer stores through PatchSlot and with InterlockedExchangePointer", "void Apply() { PatchSlot(at, e, r, n); InterlockedExchangePointer(at, r); }\n", verdictViolates, "InterlockedExchangePointer"},
		{"writer stores through PatchSlot and with InterlockedCompareExchangePointer", "void Apply() { PatchSlot(at, e, r, n); InterlockedCompareExchangePointer(at, r, e); }\n", verdictViolates, "InterlockedCompareExchangePointer"},
		{"writer stores two slots bare, the first is named", "void Apply() {\n  InterlockedExchangePointer(at, r);\n  InterlockedCompareExchangePointer(at, r, e);\n}\n", verdictViolates, "InterlockedExchangePointer at " + slotWriterPath + ":2"},
		{"writer only puts back through PatchSlotRetire", "void Apply() { PatchSlotRetire(at, o, r, n); }\n", verdictViolates, "PatchSlotRetire"},
		{"writer names HookGuard and stores no slot through PatchSlot", "void Apply() { HookGuard::Record(at); }\n", verdictViolates, ""},
		{"no writer at the rev", "", verdictUnverified, ""},
	} {
		t.Run(tc.name, func(t *testing.T) {
			files := withDocs(map[string]string{"src/runtime/combat/script.cpp": plantedScript})
			if tc.writer != "" {
				files[slotWriterPath] = tc.writer
			}
			repoDir, _ := fixture(t, files)
			narrow, wide := slotOf(runFixture(t, repoDir, "src/runtime/combat")), slotOf(runFixture(t, repoDir, "src"))
			if narrow.Verdict != tc.verdict || wide.Verdict != tc.verdict || narrow.ID != wide.ID {
				t.Fatalf("slot row: narrow %s %s, wide %s %s; want %s and one id", narrow.Verdict, narrow.ID, wide.Verdict, wide.ID, tc.verdict)
			}
			if tc.writer != "" && !strings.Contains(narrow.Basis, slotWriterPath) {
				t.Errorf("slot row basis %q does not name the writer %s", narrow.Basis, slotWriterPath)
			}
			if tc.basis != "" && !strings.Contains(narrow.Basis, tc.basis) {
				t.Errorf("slot row basis %q does not name %q", narrow.Basis, tc.basis)
			}
		})
	}
}

// TestSlotNamesAreWholeWords holds that a call of a name that only ends in PatchSlot or PatchSlotRetire is no call of
// the manager's: the slot row stays VIOLATES, and its basis does not claim a put-back through PatchSlotRetire.
func TestSlotNamesAreWholeWords(t *testing.T) {
	files := withDocs(map[string]string{"src/runtime/combat/script.cpp": plantedScript})
	files[slotWriterPath] = "void Apply() { HookGuard::Record(at); MyPatchSlot(at, e, r, n); MyPatchSlotRetire(at, o, r, n); }\n"
	repoDir, _ := fixture(t, files)
	rep := runFixture(t, repoDir, "src/runtime/combat")
	for _, f := range rep.Findings {
		if f.Rule != rule0034H1 || f.File != "src/runtime/combat/script.cpp" {
			continue
		}
		if f.Verdict != verdictViolates {
			t.Errorf("slot row with MyPatchSlot and MyPatchSlotRetire calls is %s, want VIOLATES: %s", f.Verdict, f.Basis)
		}
		if strings.Contains(f.Basis, "PatchSlotRetire") {
			t.Errorf("slot row basis claims a put-back through PatchSlotRetire for MyPatchSlotRetire: %q", f.Basis)
		}
	}
}

// TestRealTreeSlotRowsOfTheReleaseTipAreCompliant holds that the script-hook Slot rows of the combat file that writes one
// (bindings/shared_magazine; point_rate, the second, was deleted with the RULES-page modules) are COMPLIANT at the rev the test runs on: its
// writer, script_hooks.cpp, stores each slot through PatchSlot (ADR 0034 H1 rule 1; 86ae19c09, #2820 step 3).
func TestRealTreeSlotRowsOfTheReleaseTipAreCompliant(t *testing.T) {
	root, err := filepath.Abs("../../..")
	if err != nil {
		t.Fatal(err)
	}
	r := repo{dir: root}
	if _, err := r.resolve("HEAD"); err != nil {
		t.Skipf("not run inside a checkout of the repository: %v", err)
	}
	scope := []string{"src/runtime/combat", "src/runtime/hook", "src/quest/combat"}
	rep, err := audit(r, "HEAD", "HEAD", scope, agentName, modelName, fixedNow)
	if err != nil {
		t.Fatal(err)
	}
	const slotBasis = "a script-hook slot row"
	for _, file := range []string{"src/runtime/combat/bindings/shared_magazine.cpp"} {
		rows := 0
		for _, f := range rep.Findings {
			if f.Rule != rule0034H1 || f.File != file || !strings.HasPrefix(f.Basis, slotBasis) {
				continue
			}
			rows++
			if f.Verdict != verdictCompliant {
				t.Errorf("%s:%d slot row is %s, want COMPLIANT: %s", file, f.Line, f.Verdict, f.Basis)
			}
		}
		if rows == 0 {
			t.Errorf("%s: no script-hook slot row found at the rev", file)
		}
	}
}

func TestGreenFixtureHasNoViolation(t *testing.T) {
	green := `// Reconstructed body: src/combat/good/fire.cpp.
void Install() {
  if (!PatchDetour(&g_real, reinterpret_cast<PVOID>(&Hooked), "fire")) return;
  if (memcmp(site, kExpected, sizeof kExpected) != 0) return;
  ProcessMemcpy(site, jump, sizeof(jump), &error, "checked write");
  g_worker = CreateThread(nullptr, 0, Work, nullptr, 0, nullptr);
  // Cat's form was: DetourAttach(&(PVOID &)Real_Old, Hooked_Old); VirtualProtect(site, 4, PAGE_EXECUTE_READWRITE, &old);
  /* and before it:
     MH_CreateHook(target, detour, &orig); VirtualProtect(site, 4, PAGE_EXECUTE_READWRITE, &old); */
}
`
	repoDir, _ := fixtureMsg(t, withDocs(map[string]string{"src/runtime/combat/good.cpp": green}),
		"feat(combat): the checked write\n\nADR 0038: 0.1 calls per frame over a 60 s window, 40 ns wrapper cost.")
	rep := runFixture(t, repoDir, "src/runtime/combat")
	if rep.Summary.Violates != 0 {
		t.Fatalf("a compliant file gave %d VIOLATES: %+v", rep.Summary.Violates, rep.Findings)
	}
	for _, w := range []want{{rule0034H2, "src/runtime/combat/good.cpp", verdictCompliant},
		{rule0038D1, "src/runtime/combat/good.cpp", verdictCompliant},
		{rule0038T1, "src/runtime/combat/good.cpp", verdictCompliant},
		{rulePrologue, "src/runtime/combat/good.cpp", verdictCompliant}} {
		if !has(rep.Findings, w) {
			t.Errorf("missing %s %s", w.rule, w.verdict)
		}
	}
}

func TestAShimThatDoesNotReachPatchDetourIsRefused(t *testing.T) {
	files := withDocs(map[string]string{
		"src/runtime/combat/plugin_compat.h":   shim["src/runtime/combat/plugin_compat.h"],
		"src/runtime/combat/plugin_compat.cpp": "LONG Attach(PVOID* real, PVOID detour) { return MH_CreateHook(*real, detour, real); }\n",
		"src/runtime/combat/user.cpp":       "void I() { DetourAttach(&(PVOID &)Real_A, Hooked_A); }\n",
	})
	repoDir, _ := fixture(t, files)
	rep := runFixture(t, repoDir, "src/runtime/combat")
	for _, w := range []want{{rule0034H2, "src/runtime/combat/plugin_compat.h", verdictViolates},
		{rule0034H2, "src/runtime/combat/user.cpp", verdictViolates}} {
		if !has(rep.Findings, w) {
			t.Errorf("missing %s %s %s", w.rule, w.file, w.verdict)
		}
	}
}

func TestDeadCodeIsMarkedDead(t *testing.T) {
	gated := `#ifdef NEVR_NEVER_DEFINED
void A() { DetourAttach(&(PVOID &)Real_A, Hooked_A); }
#endif
#ifdef NEVR_DEFINED_IN_CMAKE
void B() { DetourAttach(&(PVOID &)Real_B, Hooked_B); }
#endif
constexpr bool kOff = false;
void C() {
  if (kOff) {
    DetourAttach(&(PVOID &)Real_C, Hooked_C);
  }
  if (!kOff) DetourAttach(&(PVOID &)Real_D, Hooked_D);
}
#ifndef NEVR_NEVER_DEFINED
void E() { DetourAttach(&(PVOID &)Real_E, Hooked_E); }
#else
void F() { DetourAttach(&(PVOID &)Real_F, Hooked_F); }
#endif
#if 0
void G() { DetourAttach(&(PVOID &)Real_G, Hooked_G); }
#endif
#ifdef SOME_LIBRARY_MACRO
void H() { DetourAttach(&(PVOID &)Real_H, Hooked_H); }
#endif
#if defined(NEVR_NEVER_DEFINED)
void J() { DetourAttach(&(PVOID &)Real_J, Hooked_J); }
#endif
#if !defined(NEVR_NEVER_DEFINED)
void K() { DetourAttach(&(PVOID &)Real_K, Hooked_K); }
#else
void M() { DetourAttach(&(PVOID &)Real_M, Hooked_M); }
#endif
`
	files := withDocs(map[string]string{
		"src/runtime/combat/gated.cpp": gated,
		"src/quest/combat/off.h":       "// Not installed in this build: nothing calls Install.\n",
		"src/quest/combat/off.cpp":     "void I() { InstallOne<T>(g_h, target, lookup); }\n",
		"src/quest/combat/late.cpp": strings.Repeat("//\n", headerMarkerLines) + "// Not installed in this build (below the opening lines).\n" +
			"void L() { InstallOne<T>(g_late, target, lookup); }\n",
		"CMakeLists.txt": "add_compile_definitions(NEVR_DEFINED_IN_CMAKE)\n",
	})
	repoDir, _ := fixture(t, files)
	rep := runFixture(t, repoDir, "src")
	byHook := map[string]string{}
	for _, f := range rep.Findings {
		if f.Rule == rule0034H2 {
			for _, h := range []string{"Hooked_A", "Hooked_B", "Hooked_C", "Hooked_D", "Hooked_E", "Hooked_F", "Hooked_G", "Hooked_H", "Hooked_J", "Hooked_K", "Hooked_M"} {
				if strings.Contains(f.Evidence, h) {
					byHook[h] = f.Liveness
				}
			}
			if f.File == "src/quest/combat/off.cpp" {
				byHook["quest"] = f.Liveness
			}
			if f.File == "src/quest/combat/late.cpp" {
				byHook["late marker"] = f.Liveness
			}
		}
	}
	for h, w := range map[string]string{"Hooked_A": liveDead, "Hooked_B": liveLive, "Hooked_C": liveDead,
		"Hooked_D": liveLive, "Hooked_E": liveLive, "Hooked_F": liveDead, "Hooked_G": liveDead, "Hooked_H": liveLive,
		"Hooked_J": liveDead, "Hooked_K": liveLive, "Hooked_M": liveDead, "quest": liveDead, "late marker": liveLive} {
		if byHook[h] != w {
			t.Errorf("%s: liveness %q, want %q", h, byHook[h], w)
		}
	}
}

func TestIDsSurviveAMovedLineAndDiffListsEachKind(t *testing.T) {
	before := "void I() {\n  DetourAttach(&(PVOID &)Real_A, Hooked_A);\n  DetourAttach(&(PVOID &)Real_B, Hooked_B);\n}\n"
	repoDir, env := fixture(t, withDocs(map[string]string{"src/runtime/combat/a.cpp": before}))
	older := runFixture(t, repoDir, "src/runtime/combat")
	after := "// a comment moves every line down\n\nvoid I() {\n  DetourAttach(&(PVOID &)Real_A, Hooked_A);  // a new comment\n  ProcessMemcpy(site, jump, 4, &error, \"new\");\n}\n"
	commitFiles(t, env, repoDir, map[string]string{"src/runtime/combat/a.cpp": after}, "move")
	newer := runFixture(t, repoDir, "src/runtime/combat")
	idOf := func(r Report, needle, ruleID string) Finding {
		for _, f := range r.Findings {
			if f.Rule == ruleID && strings.Contains(f.Evidence, needle) {
				return f
			}
		}
		t.Fatalf("no %s finding for %q", ruleID, needle)
		return Finding{}
	}
	a0, a1 := idOf(older, "Real_A", rule0034H2), idOf(newer, "Real_A", rule0034H2)
	if a0.ID != a1.ID || a0.Line == a1.Line {
		t.Fatalf("moved line: id %s -> %s, line %d -> %d; want the same id on a new line", a0.ID, a1.ID, a0.Line, a1.Line)
	}
	kinds := map[string]int{}
	last := 0
	for _, c := range compare(older, newer) {
		kinds[c.kind]++
		if changeRank[c.kind] < last {
			t.Fatalf("diff order: %s after a later kind; want NEW, RESOLVED, CHANGED, UNCHANGED", c.kind)
		}
		last = changeRank[c.kind]
	}
	if kinds[changeNew] == 0 || kinds[changeResolved] == 0 || kinds[changeUnchanged] == 0 {
		t.Fatalf("diff kinds %v: want NEW (the patch), RESOLVED (Real_B) and UNCHANGED (Real_A)", kinds)
	}
	changed := newer
	changed.Findings = append([]Finding(nil), newer.Findings...)
	for i := range changed.Findings {
		if changed.Findings[i].ID == a1.ID {
			changed.Findings[i].Verdict = verdictUnverified // a1 is VIOLATES here (no shim in this fixture)
		}
	}
	got := 0
	for _, c := range compare(newer, changed) {
		if c.kind == changeChanged && c.f.ID == a1.ID {
			got++
		}
	}
	if got != 1 {
		t.Fatalf("a changed verdict was not listed CHANGED")
	}
	dead := newer
	dead.Findings = append([]Finding(nil), newer.Findings...)
	for i := range dead.Findings {
		if dead.Findings[i].ID == a1.ID {
			dead.Findings[i].Liveness = liveDead
		}
	}
	got = 0
	for _, c := range compare(newer, dead) {
		if c.kind == changeChanged && c.f.ID == a1.ID {
			got++
		}
	}
	if got != 1 {
		t.Fatalf("a changed liveness was not listed CHANGED")
	}
}

func TestTwoIdenticalLinesGetDistinctIDs(t *testing.T) {
	twice := "void I() {\n  VirtualProtect(p, 4, PAGE_EXECUTE_READWRITE, &old);\n  VirtualProtect(p, 4, PAGE_EXECUTE_READWRITE, &old);\n}\n"
	repoDir, _ := fixture(t, withDocs(map[string]string{"src/runtime/combat/t.cpp": twice}))
	rep := runFixture(t, repoDir, "src/runtime/combat")
	var ids []string
	for _, f := range rep.Findings {
		if f.Rule == rule0034H1 {
			ids = append(ids, f.ID)
		}
	}
	if len(ids) != identicalLines || ids[0] == ids[1] {
		t.Fatalf("two identical lines: ids %v, want two distinct ids", ids)
	}
}

func TestRuleSourcesRecordADRStatusAndItems(t *testing.T) {
	repoDir, _ := fixture(t, withDocs(map[string]string{"src/runtime/combat/a.cpp": "int x;\n"}))
	rep := runFixture(t, repoDir, "src/runtime/combat")
	got := map[string]RuleSource{}
	for _, s := range rep.RuleSources {
		got[s.Kind+":"+s.Ref] = s
	}
	adr := got["adr:0034"]
	if adr.Status != "proposed" || strings.Join(adr.ViolationItems, ",") != "H1,H2,H3" || strings.Join(adr.CheckedItems, ",") != "H1,H2" ||
		adr.UnlabelledItems != 1 {
		t.Fatalf("ADR 0034 source: %+v", adr)
	}
	if got["adr:0001"].Status != "accepted" || got["agents:AGENTS.md"].Blob == "" || got["standard:naming"].Path == "" {
		t.Fatalf("sources: %+v", rep.RuleSources)
	}
	for k, src := range got {
		if src.Kind == kindRuling {
			t.Fatalf("%s: the catalog holds no ruling, so none is a rule source: %+v", k, src)
		}
	}
}

func TestRunWritesTheReportAtItsOnePlaceAndLogsIt(t *testing.T) {
	repoDir, env := fixture(t, withDocs(map[string]string{"src/runtime/combat/a.cpp": planted}))
	getenv := testkit.Getenv(env)
	var out, errb bytes.Buffer
	code := run([]string{"run", "-repo", repoDir, "-rev", "HEAD", "-scope", "src/runtime/combat/,src/runtime/combat", "-agent", agentName, "-model", modelName}, getenv, &out, &errb)
	if code != 0 {
		t.Fatalf("run: exit %d: %s", code, errb.String())
	}
	dir, err := ReportDir(getenv)
	if err != nil {
		t.Fatal(err)
	}
	entries, err := os.ReadDir(dir)
	if err != nil || len(entries) != 1 {
		t.Fatalf("report dir %s: %v %v", dir, entries, err)
	}
	p := filepath.Join(dir, entries[0].Name())
	if !strings.Contains(out.String(), p) {
		t.Fatalf("run did not print the report path %s: %s", p, out.String())
	}
	written, err := readReport(p)
	if err != nil {
		t.Fatal(err)
	}
	if strings.Join(written.Scope, ",") != "src/runtime/combat" || written.RulesRev != written.Rev || written.Agent != agentName {
		t.Fatalf("written report: scope %v, rev %s, rules_rev %s, agent %s", written.Scope, written.Rev, written.RulesRev, written.Agent)
	}
	generated, err := time.Parse(time.RFC3339, written.GeneratedAt)
	if err != nil {
		t.Fatal(err)
	}
	if want := generated.Format("20060102T150405"); !strings.Contains(entries[0].Name(), want) {
		t.Fatalf("report file %s is not stamped with its generated_at %s", entries[0].Name(), written.GeneratedAt)
	}
	out.Reset()
	if code := run([]string{"validate", p}, getenv, &out, &errb); code != 0 {
		t.Fatalf("validate of a written report: exit %d: %s", code, errb.String())
	}
	out.Reset()
	if code := run([]string{"diff", p, p}, getenv, &out, &errb); code != 0 || !strings.Contains(out.String(), "new=0 resolved=0 changed=0") {
		t.Fatalf("diff of a report with itself: exit %d: %s", code, out.String())
	}
	var audited bool
	for _, r := range testkit.RunLogRecords(t, env, toolName) {
		if r["event"] == "audited" && r["report"] == p {
			audited = true
		}
	}
	if !audited {
		t.Fatalf("the run log has no audited record naming %s", p)
	}
}

func TestRealTreeTwoRunsGiveIdenticalIDsAndVerdicts(t *testing.T) {
	root, err := filepath.Abs("../../..")
	if err != nil {
		t.Fatal(err)
	}
	r := repo{dir: root}
	if _, err := r.resolve("HEAD"); err != nil {
		t.Skipf("not run inside a checkout of the repository: %v", err)
	}
	scope := []string{"src/runtime/combat", "src/runtime/hook"}
	a, err := audit(r, "HEAD", "HEAD", scope, agentName, modelName, fixedNow)
	if err != nil {
		t.Fatal(err)
	}
	b, err := audit(r, "HEAD", "HEAD", scope, agentName, modelName, fixedNow.Add(time.Hour))
	if err != nil {
		t.Fatal(err)
	}
	if len(a.Findings) == 0 {
		t.Fatal("the real tree gave no finding: the detectors match nothing")
	}
	for _, c := range compare(a, b) {
		if c.kind != changeUnchanged {
			t.Fatalf("two runs differ: %s %+v", c.kind, c.f)
		}
	}
	data, err := json.Marshal(a)
	if err != nil {
		t.Fatal(err)
	}
	if _, err := parseReport(data); err != nil {
		t.Fatalf("the real tree's report fails its schema: %v", err)
	}
}

func TestBadReportsAreRefused(t *testing.T) {
	repoDir, _ := fixture(t, withDocs(map[string]string{"src/runtime/combat/a.cpp": planted}))
	rep := runFixture(t, repoDir, "src/runtime/combat")
	good, err := json.Marshal(rep)
	if err != nil {
		t.Fatal(err)
	}
	if _, err := parseReport(good); err != nil {
		t.Fatalf("a built report fails: %v", err)
	}
	mutate := func(f func(*Report)) []byte {
		var r Report
		if err := json.Unmarshal(good, &r); err != nil {
			t.Fatal(err)
		}
		f(&r)
		b, err := json.Marshal(r)
		if err != nil {
			t.Fatal(err)
		}
		return b
	}
	// Each case breaks one invariant and names the problem the reader must report for it.
	type badCase struct {
		data []byte
		want string
	}
	cases := map[string]badCase{
		"unknown field":   {bytes.Replace(good, []byte(`"schema"`), []byte(`"extra":1,"schema"`), 1), "unknown field"},
		"schema version":  {mutate(func(r *Report) { r.Schema = "nevr-standards-audit/v0" }), `schema is "nevr-standards-audit/v0"`},
		"short rev":       {mutate(func(r *Report) { r.Rev = r.Rev[:revPrefixLen] }), "rev \""},
		"short rules_rev": {mutate(func(r *Report) { r.RulesRev = r.RulesRev[:revPrefixLen] }), "rules_rev"},
		"unsorted scope":  {mutate(func(r *Report) { r.Scope = []string{"z", "src"} }), "scope is empty or not sorted"},
		"no agent":        {mutate(func(r *Report) { r.Agent = "" }), "agent and model are required"},
		"bad verdict":     {mutate(func(r *Report) { r.Findings[0].Verdict = "PASS" }), `verdict "PASS"`},
		"bad liveness":    {mutate(func(r *Report) { r.Findings[0].Liveness = "maybe" }), `liveness "maybe"`},
		"unknown rule":    {mutate(func(r *Report) { r.Findings[0].Rule = "adr:9999:Z1" }), "is not in the catalog"},
		"repeated id":     {mutate(func(r *Report) { r.Findings[1].ID = r.Findings[0].ID }), "repeats"},
		"bad id":          {mutate(func(r *Report) { r.Findings[0].ID = "SA-xyz" }), `id "SA-xyz"`},
		"line zero":       {mutate(func(r *Report) { r.Findings[0].Line = 0 }), "are required"},
		"outside scope":   {mutate(func(r *Report) { r.Findings[0].File = "docs/x.md" }), "is outside the scope"},
		"summary off":     {mutate(func(r *Report) { r.Summary.Violates++ }), "summary does not count"},
		"ADR no status":   {mutate(func(r *Report) { r.RuleSources[0].Kind = kindADR; r.RuleSources[0].Status = "" }), "has no status"},
		"bad source kind": {mutate(func(r *Report) { r.RuleSources[0].Kind = "wiki" }), `kind "wiki"`},
		"no catalog":      {mutate(func(r *Report) { r.Catalog.Version = "" }), "catalog has no version or no rules"},
		"bad time":        {mutate(func(r *Report) { r.GeneratedAt = "yesterday" }), "is not RFC 3339"},
	}
	names := make([]string, 0, len(cases))
	for n := range cases {
		names = append(names, n)
	}
	sort.Strings(names)
	for _, n := range names {
		_, err := parseReport(cases[n].data)
		if err == nil || !strings.Contains(err.Error(), cases[n].want) {
			t.Errorf("%s: error %v, want one naming %q", n, err, cases[n].want)
		}
	}
	dir := t.TempDir()
	badPath := filepath.Join(dir, "bad.json")
	if err := os.WriteFile(badPath, cases["summary off"].data, fixtureFilePerm); err != nil {
		t.Fatal(err)
	}
	goodPath := filepath.Join(dir, "good.json")
	if err := os.WriteFile(goodPath, good, fixtureFilePerm); err != nil {
		t.Fatal(err)
	}
	var out, errb bytes.Buffer
	if code := cmdValidate([]string{badPath}, &out, &errb); code != exitInvalid {
		t.Errorf("validate of a bad report: exit %d, want %d", code, exitInvalid)
	}
	if code := cmdDiff([]string{goodPath, badPath}, &out, &errb); code != exitInvalid {
		t.Errorf("diff with a bad report: exit %d, want %d", code, exitInvalid)
	}
	if code := cmdValidate([]string{filepath.Join(dir, "absent.json")}, &out, &errb); code != exitUsage {
		t.Errorf("validate of an absent file: exit %d, want %d", code, exitUsage)
	}
}

func TestAbsentRevAndEmptyScopeFail(t *testing.T) {
	repoDir, _ := fixture(t, withDocs(map[string]string{"src/runtime/combat/a.cpp": "int x;\n"}))
	if _, err := audit(repo{dir: repoDir}, "no-such-rev", "HEAD", []string{"src"}, agentName, modelName, fixedNow); err == nil {
		t.Error("an unknown rev was audited")
	}
	if _, err := audit(repo{dir: repoDir}, "HEAD", "HEAD", []string{"docs"}, agentName, modelName, fixedNow); err == nil {
		t.Error("a scope with no source file gave a report")
	}
	var out, errb bytes.Buffer
	errb.Reset()
	if code := execute([]string{"run", "-rev", "HEAD", "-scope", "src"}, os.Getenv, slog.New(slog.NewTextHandler(io.Discard, nil)), &out, &errb); code != exitUsage ||
		!strings.Contains(errb.String(), "-rev, -scope, -agent and -model are required") {
		t.Errorf("run with no -agent or -model: exit %d, stderr %q; want the flags named", code, errb.String())
	}
	for _, args := range [][]string{{}, {"nope"}, {"run", "-rev", "HEAD"}, {"diff", "one"}, {"validate"}} {
		if code := execute(args, os.Getenv, slog.New(slog.NewTextHandler(io.Discard, nil)), &out, &errb); code != exitUsage {
			t.Errorf("%v: exit %d, want %d", args, code, exitUsage)
		}
	}
}

// TestSchemaMatchesTheReportType holds report.schema.json to the Go types: every JSON field of every object is a
// property of the schema's object at the same place and is required, and the schema names no property the type lacks.
func TestSchemaMatchesTheReportType(t *testing.T) {
	var schema map[string]any
	if err := json.Unmarshal(reportSchema, &schema); err != nil {
		t.Fatalf("report.schema.json is not JSON: %v", err)
	}
	if schema["$id"] != schemaID {
		t.Fatalf("schema $id %v, want %s", schema["$id"], schemaID)
	}
	var check func(where string, typ reflect.Type, node map[string]any)
	check = func(where string, typ reflect.Type, node map[string]any) {
		props, _ := node["properties"].(map[string]any)
		req := map[string]bool{}
		if list, ok := node["required"].([]any); ok {
			for _, r := range list {
				req[r.(string)] = true
			}
		}
		fields := map[string]bool{}
		for i := 0; i < typ.NumField(); i++ {
			f := typ.Field(i)
			name := strings.Split(f.Tag.Get("json"), ",")[0]
			fields[name] = true
			sub, ok := props[name].(map[string]any)
			if !ok {
				t.Errorf("%s.%s: not in the schema", where, name)
				continue
			}
			if !req[name] {
				t.Errorf("%s.%s: not required in the schema", where, name)
			}
			ft := f.Type
			if ft.Kind() == reflect.Slice {
				ft = ft.Elem()
				if items, ok := sub["items"].(map[string]any); ok {
					sub = items
				}
			}
			if ft.Kind() == reflect.Map {
				ft = ft.Elem()
				if extra, ok := sub["additionalProperties"].(map[string]any); ok {
					sub = extra
				}
			}
			if ft.Kind() == reflect.Struct {
				check(where+"."+name, ft, sub)
			}
		}
		for name := range props {
			if !fields[name] {
				t.Errorf("%s.%s: in the schema, not in the type", where, name)
			}
		}
	}
	check("report", reflect.TypeOf(Report{}), schema)
	if !strings.Contains(string(reportSchema), `"const": "`+schemaID+`"`) {
		t.Error("the schema's schema field is not the const " + schemaID)
	}
}

// schemaV2Literal is the report version the tests below expect the command to write.
const schemaV2Literal = "nevr-standards-audit/v2"

// reportFields decodes a report as generic JSON: the tests below read the fields each schema version carries, with no
// Go field a base build does not have.
func reportFields(t *testing.T, data []byte) map[string]any {
	t.Helper()
	var m map[string]any
	if err := json.Unmarshal(data, &m); err != nil {
		t.Fatalf("report is not JSON: %v", err)
	}
	return m
}

// sourcesOf returns the rule_sources entries of a decoded report.
func sourcesOf(t *testing.T, m map[string]any) []map[string]any {
	t.Helper()
	list, ok := m["rule_sources"].([]any)
	if !ok {
		t.Fatalf("rule_sources is not a list: %v", m["rule_sources"])
	}
	out := make([]map[string]any, 0, len(list))
	for _, v := range list {
		out = append(out, v.(map[string]any))
	}
	return out
}

// sourceNamed returns the rule source of kind and ref, failing the test when the report has none.
func sourceNamed(t *testing.T, m map[string]any, kind, ref string) map[string]any {
	t.Helper()
	for _, s := range sourcesOf(t, m) {
		if s["kind"] == kind && s["ref"] == ref {
			return s
		}
	}
	t.Fatalf("no %s:%s rule source", kind, ref)
	return nil
}

// listOf returns a JSON list of strings; a value that is absent, null or not a list of strings fails the test.
func listOf(t *testing.T, where string, v any) []string {
	t.Helper()
	list, ok := v.([]any)
	if !ok {
		t.Fatalf("%s is not a list: %v", where, v)
	}
	out := []string{}
	for _, x := range list {
		s, ok := x.(string)
		if !ok {
			t.Fatalf("%s holds %v, not a string", where, x)
		}
		out = append(out, s)
	}
	return out
}

// numberOf returns an integer field of a decoded JSON object.
func numberOf(t *testing.T, where string, m map[string]any, key string) int {
	t.Helper()
	f, ok := m[key].(float64)
	if !ok {
		t.Fatalf("%s.%s is absent or not a number: %v", where, key, m[key])
	}
	return int(f)
}

// editReport decodes data, applies edit to its generic form and encodes the result.
func editReport(t *testing.T, data []byte, edit func(m map[string]any)) []byte {
	t.Helper()
	m := reportFields(t, data)
	edit(m)
	out, err := json.Marshal(m)
	if err != nil {
		t.Fatal(err)
	}
	return out
}

// TestRuleSourcesRecordTheItemsNoRuleDecides holds a source's reviewed_by_hand to its violation items minus its checked
// items, in order, on every source, and the summary's totals to the counts over all sources.
func TestRuleSourcesRecordTheItemsNoRuleDecides(t *testing.T) {
	repoDir, _ := fixture(t, withDocs(map[string]string{"src/runtime/combat/a.cpp": "int x;\n"}))
	rep := runFixture(t, repoDir, "src/runtime/combat")
	data, err := json.Marshal(rep)
	if err != nil {
		t.Fatal(err)
	}
	m := reportFields(t, data)
	if m["schema"] != schemaV2Literal {
		t.Fatalf("schema %v, want %s", m["schema"], schemaV2Literal)
	}
	for _, s := range sourcesOf(t, m) {
		if _, ok := s["reviewed_by_hand"].([]any); !ok {
			t.Errorf("%v:%v: reviewed_by_hand is absent or not a list", s["kind"], s["ref"])
		}
	}
	adr := sourceNamed(t, m, "adr", "0034")
	if got := listOf(t, "adr:0034 reviewed_by_hand", adr["reviewed_by_hand"]); strings.Join(got, ",") != "H3" {
		t.Errorf("adr:0034 reviewed_by_hand = %v, want [H3] (violation H1,H2,H3; checked H1,H2)", got)
	}
	sum, ok := m["summary"].(map[string]any)
	if !ok {
		t.Fatalf("summary is not an object: %v", m["summary"])
	}
	if n := numberOf(t, "summary", sum, "items_checked"); n != 2 {
		t.Errorf("summary.items_checked = %d, want 2 (ADR 0034 H1 and H2)", n)
	}
	if n := numberOf(t, "summary", sum, "items_by_hand"); n != 1 {
		t.Errorf("summary.items_by_hand = %d, want 1 (ADR 0034 H3)", n)
	}
}

// TestRealTreeRecordsTheItemsLeftToAReviewer holds the real tree at the base to the lists the issue names: ADR 0034's
// H3 and H4, and ADR 0051's S2 to S5, are reviewed by hand.
func TestRealTreeRecordsTheItemsLeftToAReviewer(t *testing.T) {
	root, err := filepath.Abs("../../..")
	if err != nil {
		t.Fatal(err)
	}
	r := repo{dir: root}
	if _, err := r.resolve("HEAD"); err != nil {
		t.Skipf("not run inside a checkout of the repository: %v", err)
	}
	rep, err := audit(r, "HEAD", "HEAD", []string{"src/runtime/combat"}, agentName, modelName, fixedNow)
	if err != nil {
		t.Fatal(err)
	}
	data, err := json.Marshal(rep)
	if err != nil {
		t.Fatal(err)
	}
	m := reportFields(t, data)
	for ref, want := range map[string]string{"0034": "H3,H4", "0051": "S2,S3,S4,S5"} {
		got := listOf(t, "adr:"+ref+" reviewed_by_hand", sourceNamed(t, m, "adr", ref)["reviewed_by_hand"])
		if strings.Join(got, ",") != want {
			t.Errorf("adr:%s reviewed_by_hand = %v, want %s", ref, got, want)
		}
	}
}

// TestValidateRefusesABrokenPartition refuses a v2 report whose checked_items and reviewed_by_hand do not partition
// violation_items, or whose totals do not count them, and names the item at fault.
func TestValidateRefusesABrokenPartition(t *testing.T) {
	repoDir, _ := fixture(t, withDocs(map[string]string{"src/runtime/combat/a.cpp": "int x;\n"}))
	rep := runFixture(t, repoDir, "src/runtime/combat")
	good, err := json.Marshal(rep)
	if err != nil {
		t.Fatal(err)
	}
	if _, err := parseReport(good); err != nil {
		t.Fatalf("a built v2 report fails: %v", err)
	}
	setReviewed := func(items []any) func(m map[string]any) {
		return func(m map[string]any) { sourceNamed(t, m, "adr", "0034")["reviewed_by_hand"] = items }
	}
	cases := map[string]struct {
		data []byte
		want string
	}{
		"item in both":         {editReport(t, good, setReviewed([]any{"H1", "H3"})), "H1 is in both"},
		"item in neither":      {editReport(t, good, setReviewed([]any{})), "H3 is in neither"},
		"unknown item":         {editReport(t, good, setReviewed([]any{"H3", "H9"})), "H9 is not a violation item"},
		"wrong totals":         {editReport(t, good, func(m map[string]any) { m["summary"].(map[string]any)["items_by_hand"] = 2.0 }), "summary does not count"},
		"reviewed absent":      {editReport(t, good, func(m map[string]any) { delete(sourceNamed(t, m, "adr", "0034"), "reviewed_by_hand") }), "adr:0034: reviewed_by_hand is absent"},
		"items_checked absent": {editReport(t, good, func(m map[string]any) { delete(m["summary"].(map[string]any), "items_checked") }), "items_checked or items_by_hand is absent"},
		"unknown checked item": {editReport(t, good, func(m map[string]any) { sourceNamed(t, m, "adr", "0034")["checked_items"] = []any{"H1", "H2", "H9"} }), "checked_items item H9 is not a violation item"},
		"items_by_hand absent": {editReport(t, good, func(m map[string]any) { delete(m["summary"].(map[string]any), "items_by_hand") }), "items_checked or items_by_hand is absent"},
	}
	for name, c := range cases {
		_, err := parseReport(c.data)
		if err == nil || !strings.Contains(err.Error(), c.want) {
			t.Errorf("%s: error %v, want one naming %q", name, err, c.want)
		}
	}
}

// TestV1ReportsAreReadByTheirOwnRules keeps the v1 baseline valid and diffable, refuses a v1 report that carries a v2
// field, and says in a diff across versions that the schema versions differ.
func TestV1ReportsAreReadByTheirOwnRules(t *testing.T) {
	const baseline = "testdata/v1-baseline.json"
	data, err := os.ReadFile(baseline)
	if err != nil {
		t.Fatal(err)
	}
	if _, err := parseReport(data); err != nil {
		t.Fatalf("the v1 baseline fails validation: %v", err)
	}
	var out, errb bytes.Buffer
	if code := cmdValidate([]string{baseline}, &out, &errb); code != 0 {
		t.Fatalf("validate of the v1 baseline: exit %d: %s", code, errb.String())
	}
	out.Reset()
	if code := cmdDiff([]string{baseline, baseline}, &out, &errb); code != 0 || !strings.Contains(out.String(), "new=0 resolved=0 changed=0") {
		t.Fatalf("diff of the v1 baseline with itself: exit %d: %s", code, out.String())
	}
	repoDir, _ := fixture(t, withDocs(map[string]string{"src/runtime/combat/a.cpp": "int x;\n"}))
	v2data, err := json.Marshal(runFixture(t, repoDir, "src/runtime/combat"))
	if err != nil {
		t.Fatal(err)
	}
	dir := t.TempDir()
	v2path := filepath.Join(dir, "v2.json")
	if err := os.WriteFile(v2path, v2data, fixtureFilePerm); err != nil {
		t.Fatal(err)
	}
	out.Reset()
	if code := cmdDiff([]string{baseline, v2path}, &out, &errb); code != 0 || !strings.Contains(out.String(), "the schema versions differ") {
		t.Fatalf("diff of v1 against v2: exit %d, want 0 and a note that the schema versions differ: %s", code, out.String())
	}
	v1WithReviewed := editReport(t, data, func(m map[string]any) { sourcesOf(t, m)[0]["reviewed_by_hand"] = []any{} })
	if _, err := parseReport(v1WithReviewed); err == nil || !strings.Contains(err.Error(), "reviewed_by_hand") {
		t.Errorf("a v1 report with reviewed_by_hand: error %v, want one naming it", err)
	}
	v1WithItems := editReport(t, data, func(m map[string]any) { m["summary"].(map[string]any)["items_checked"] = 0.0 })
	if _, err := parseReport(v1WithItems); err == nil || !strings.Contains(err.Error(), "summary items_checked and items_by_hand are not v1 fields") {
		t.Errorf("a v1 report with items_checked: error %v, want one naming it", err)
	}
	v1WithByHand := editReport(t, data, func(m map[string]any) { m["summary"].(map[string]any)["items_by_hand"] = 0.0 })
	if _, err := parseReport(v1WithByHand); err == nil || !strings.Contains(err.Error(), "summary items_checked and items_by_hand are not v1 fields") {
		t.Errorf("a v1 report with items_by_hand alone: error %v, want one naming it", err)
	}
}

// TestSchemaIsVersionTwo holds the checked-in schema to the version this command writes.
func TestSchemaIsVersionTwo(t *testing.T) {
	var schema map[string]any
	if err := json.Unmarshal(reportSchema, &schema); err != nil {
		t.Fatalf("report.schema.json is not JSON: %v", err)
	}
	if schema["$id"] != schemaV2Literal {
		t.Errorf("schema $id %v, want %s", schema["$id"], schemaV2Literal)
	}
	if !strings.Contains(string(reportSchema), `"const": "`+schemaV2Literal+`"`) {
		t.Errorf("the schema's schema field is not the const %s", schemaV2Literal)
	}
}

// TestADR0038CoversOnlyLinesAddedAfterIt holds decision 1 and T1 to their scope: a hook or patch whose line was added
// before ADR 0038's first commit gets no finding of either; one added after it does.
func TestADR0038CoversOnlyLinesAddedAfterIt(t *testing.T) {
	old := "void Old() {\n  DetourAttach(&(PVOID &)Real_Old, Hooked_Old);\n  ProcessMemcpy(site, jump, 4, &error, \"old\");\n}\n"
	repoDir, env := fixture(t, withDocs(map[string]string{"src/runtime/combat/old.cpp": old}))
	commitFiles(t, env, repoDir, map[string]string{"docs/adr/0038-hot-path-rule.md": "# ADR 0038\n\nStatus: proposed.\n"}, "docs(adr): 0038")
	added := "void New() {\n  DetourAttach(&(PVOID &)Real_New, Hooked_New);\n  ProcessMemcpy(site, jump, 4, &error, \"new\");\n}\n"
	commitFiles(t, env, repoDir, map[string]string{"src/runtime/combat/new.cpp": added}, "feat(combat): a new patch")
	reasoned := "void Event() {\n  ProcessMemcpy(site, jump, 4, &error, \"per event\");\n}\n"
	commitFiles(t, env, repoDir, map[string]string{"src/runtime/combat/reasoned.cpp": reasoned},
		"feat(combat): a patch run once per event\n\nADR 0038: the site runs once per spawn, never per frame; no call-rate measurement was taken.")
	rep := runFixture(t, repoDir, "src/runtime/combat")
	for _, f := range rep.Findings {
		if f.File == "src/runtime/combat/reasoned.cpp" && f.Rule == rule0038T1 && f.Verdict != verdictUnverified {
			t.Fatalf("T1 at reasoned.cpp: %s %q, want UNVERIFIED (its commit names ADR 0038 with a reason and no measurement)", f.Verdict, f.Basis)
		}
	}
	got := map[string]int{}
	for _, f := range rep.Findings {
		if f.Rule == rule0038D1 || f.Rule == rule0038T1 {
			got[f.File]++
		}
	}
	if got["src/runtime/combat/old.cpp"] != 0 || got["src/runtime/combat/new.cpp"] != identicalLines {
		t.Fatalf("ADR 0038 findings per file %v: want none for old.cpp (before the ADR) and decision-1 and T1 for new.cpp", got)
	}
	for _, f := range rep.Findings {
		if f.File == "src/runtime/combat/new.cpp" && f.Rule == rule0038T1 && (f.Verdict != verdictViolates || !strings.Contains(f.Basis, "records no ADR 0038")) {
			t.Fatalf("T1 at new.cpp: %s %q, want VIOLATES naming the commit's missing record", f.Verdict, f.Basis)
		}
	}
}

func TestDiffNotesAChangedScopeOrCatalog(t *testing.T) {
	repoDir, _ := fixture(t, withDocs(map[string]string{"src/runtime/combat/a.cpp": planted}))
	rep := runFixture(t, repoDir, "src/runtime/combat")
	other := rep
	other.Catalog.Version = "0"
	other.Scope = []string{"src"}
	dir := t.TempDir()
	write := func(name string, r Report) string {
		data, err := json.Marshal(r)
		if err != nil {
			t.Fatal(err)
		}
		p := filepath.Join(dir, name)
		if err := os.WriteFile(p, data, fixtureFilePerm); err != nil {
			t.Fatal(err)
		}
		return p
	}
	var out, errb bytes.Buffer
	if code := cmdDiff([]string{write("a.json", rep), write("b.json", other)}, &out, &errb); code != 0 {
		t.Fatalf("diff: exit %d: %s", code, errb.String())
	}
	for _, want := range []string{"note: the scopes differ", "note: the catalog versions differ"} {
		if !strings.Contains(out.String(), want) {
			t.Errorf("diff output lacks %q:\n%s", want, out.String())
		}
	}
}
