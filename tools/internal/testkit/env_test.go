package testkit

import (
	"os"
	"os/exec"
	"path/filepath"
	"strconv"
	"strings"
	"testing"
)

func lookup(env []string, key string) (string, bool) {
	value, ok := "", false
	for _, kv := range env {
		if k, v, found := strings.Cut(kv, "="); found && k == key {
			value, ok = v, true
		}
	}
	return value, ok
}

func TestEnvIsolatesGitFromUserAndSystemConfig(t *testing.T) {
	t.Parallel()
	env := Env(t)
	for key, want := range map[string]string{
		"GIT_CONFIG_GLOBAL":   "/dev/null",
		"GIT_CONFIG_NOSYSTEM": "1",
		"GIT_TERMINAL_PROMPT": "0",
	} {
		if got, ok := lookup(env, key); !ok || got != want {
			t.Errorf("%s = %q (set %v), want %q", key, got, ok, want)
		}
	}
}

func TestEnvSetsAFixedIdentityAndNoSigningThroughGitConfigCount(t *testing.T) {
	t.Parallel()
	env := Env(t)
	count, ok := lookup(env, "GIT_CONFIG_COUNT")
	if !ok {
		t.Fatal("GIT_CONFIG_COUNT is not set")
	}
	cfg := map[string]string{}
	for i := 0; ; i++ {
		k, kok := lookup(env, "GIT_CONFIG_KEY_"+strconv.Itoa(i))
		v, vok := lookup(env, "GIT_CONFIG_VALUE_"+strconv.Itoa(i))
		if !kok && !vok {
			if strconv.Itoa(i) != count {
				t.Errorf("GIT_CONFIG_COUNT = %s, but %d key/value pairs are set", count, i)
			}
			break
		}
		if kok != vok {
			t.Fatalf("pair %d: key set %v, value set %v", i, kok, vok)
		}
		cfg[k] = v
	}
	for key, want := range map[string]string{
		"user.name":          "Test User",
		"user.email":         "test@example.invalid",
		"commit.gpgsign":     "false",
		"tag.gpgsign":        "false",
		"init.defaultBranch": "main",
	} {
		if got, ok := cfg[key]; !ok || got != want {
			t.Errorf("git config %s = %q (set %v), want %q", key, got, ok, want)
		}
	}
}

func TestEnvPutsHomeStateAndTempUnderTheTestsDirectory(t *testing.T) {
	t.Parallel()
	tmp := t.TempDir()
	env := Env(&dirT{T: t, dir: tmp})
	for _, key := range []string{"HOME", "XDG_CONFIG_HOME", "XDG_DATA_HOME", "XDG_STATE_HOME", "XDG_CACHE_HOME", "NEVR_RUNTIME_WORK_ROOT", "TMPDIR"} {
		got, ok := lookup(env, key)
		if !ok {
			t.Errorf("%s is not set", key)
			continue
		}
		if rel, err := filepath.Rel(tmp, got); err != nil || strings.HasPrefix(rel, "..") || rel == "." {
			t.Errorf("%s = %q, want a directory below %q", key, got, tmp)
		}
		if fi, err := os.Stat(got); err != nil || !fi.IsDir() {
			t.Errorf("%s = %q does not exist as a directory (%v)", key, got, err)
		}
	}
	home, _ := lookup(env, "HOME")
	state, _ := lookup(env, "XDG_STATE_HOME")
	if home == state {
		t.Errorf("HOME and XDG_STATE_HOME are both %q; each is its own directory", home)
	}
}

// dirT makes Env use a known directory, so the test can compare against it.
type dirT struct {
	*testing.T
	dir string
}

func (d *dirT) TempDir() string { return d.dir }

func TestEnvSeparateCallsGetSeparateDirectories(t *testing.T) {
	t.Parallel()
	a, _ := lookup(Env(t), "HOME")
	b, _ := lookup(Env(t), "HOME")
	if a == b {
		t.Errorf("two Env calls share HOME %q", a)
	}
}

// Not parallel: it sets variables of the test process, which t.Setenv forbids with t.Parallel.
func TestEnvDropsTheCallersEnvironmentAndKeepsOnlyPATH(t *testing.T) {
	for key, value := range map[string]string{
		"DISPLAY":               ":0",
		"WAYLAND_DISPLAY":       "wayland-1",
		"GNUPGHOME":             "/nonexistent/gnupg",
		"GIT_DIR":               "/nonexistent/git",
		"GIT_WORK_TREE":         "/nonexistent/tree",
		"GIT_INDEX_FILE":        "/nonexistent/index",
		"GIT_CONFIG_PARAMETERS": "'user.signingkey=owner'",
		"GIT_AUTHOR_NAME":       "Owner",
		"GIT_COMMITTER_EMAIL":   "owner@example.invalid",
		"SSH_AUTH_SOCK":         "/nonexistent/agent",
		"HOME":                  "/nonexistent/home",
		"NEVR_TEST_LEAK":        "1",
	} {
		t.Setenv(key, value)
	}
	env := Env(t)
	for _, kv := range env {
		key, value, _ := strings.Cut(kv, "=")
		switch key {
		case "DISPLAY", "WAYLAND_DISPLAY", "GNUPGHOME", "GIT_DIR", "GIT_WORK_TREE", "GIT_INDEX_FILE",
			"GIT_CONFIG_PARAMETERS", "GIT_AUTHOR_NAME", "GIT_COMMITTER_EMAIL", "SSH_AUTH_SOCK", "NEVR_TEST_LEAK":
			t.Errorf("%s=%s reached the environment Env made", key, value)
		case "HOME":
			if strings.HasPrefix(value, "/nonexistent") {
				t.Errorf("HOME is the caller's %q", value)
			}
		}
	}
	if got, _ := lookup(env, "PATH"); got != os.Getenv("PATH") || got == "" {
		t.Errorf("PATH = %q, want the caller's %q (a command is found through it)", got, os.Getenv("PATH"))
	}
}

func TestEnvAddsAndOverridesWithoutDuplicates(t *testing.T) {
	t.Parallel()
	env := Env(t, "FOO=bar", "GIT_CONFIG_NOSYSTEM=0", "PATH=/only/this")
	counts := map[string]int{}
	for _, kv := range env {
		k, _, _ := strings.Cut(kv, "=")
		counts[k]++
	}
	for k, n := range counts {
		if n != 1 {
			t.Errorf("%s appears %d times", k, n)
		}
	}
	for key, want := range map[string]string{"FOO": "bar", "GIT_CONFIG_NOSYSTEM": "0", "PATH": "/only/this"} {
		if got, _ := lookup(env, key); got != want {
			t.Errorf("%s = %q, want %q", key, got, want)
		}
	}
}

func TestEnvRejectsAnAdditionWithoutAnEqualsSign(t *testing.T) {
	t.Parallel()
	ft := newFakeT(t.Context(), t.TempDir())
	msg := fatalOf(func() { Env(ft, "NOEQUALS") })
	mustContain(t, "Fatalf message", msg, "NOEQUALS", "KEY=VALUE")
}

func TestWithPathPutsDirectoriesFirst(t *testing.T) {
	t.Parallel()
	env := WithPath([]string{"A=1", "PATH=/usr/bin"}, "/x", "/y")
	if got, _ := lookup(env, "PATH"); got != "/x:/y:/usr/bin" {
		t.Errorf("PATH = %q, want /x:/y:/usr/bin", got)
	}
	if got, _ := lookup(env, "A"); got != "1" {
		t.Errorf("A = %q, want it kept", got)
	}
	if got, _ := lookup(WithPath(nil, "/x"), "PATH"); got != "/x" {
		t.Errorf("PATH with no PATH before = %q, want /x", got)
	}
	if got, _ := lookup(WithPath([]string{"PATH="}, "/x"), "PATH"); got != "/x" {
		t.Errorf("PATH with an empty PATH before = %q, want /x with no empty entry after it", got)
	}
}

func TestGetenvReadsTheLastValueOfAKey(t *testing.T) {
	t.Parallel()
	get := Getenv([]string{"A=1", "B=2", "A=3", "C="})
	if get("A") != "3" || get("B") != "2" || get("C") != "" || get("MISSING") != "" {
		t.Errorf("Getenv gave A=%q B=%q C=%q MISSING=%q", get("A"), get("B"), get("C"), get("MISSING"))
	}
}

// The reason the package exists: a user whose config signs every commit and whose key is unavailable still gets a commit.
func TestGitCommitWithEnvSucceedsWithNoKeyAndNoUserConfig(t *testing.T) {
	t.Parallel()
	git, err := exec.LookPath("git")
	if err != nil {
		t.Fatalf("git is a dependency of the tool suite: %v", err)
	}
	hostileHome := t.TempDir()
	hostile := "[commit]\n\tgpgsign = true\n[gpg]\n\tprogram = /nonexistent/gpg\n[user]\n\tname = Owner\n\temail = owner@example.invalid\n"
	if err := os.WriteFile(filepath.Join(hostileHome, ".gitconfig"), []byte(hostile), 0o600); err != nil {
		t.Fatal(err)
	}
	repo := t.TempDir()
	run := func(env []string, args ...string) (string, error) {
		cmd := exec.CommandContext(t.Context(), git, args...)
		cmd.Dir = repo
		cmd.Env = env
		out, err := cmd.CombinedOutput()
		return string(out), err
	}
	// Control: with only the hostile HOME the commit fails, so the passing case below is not passing for another reason.
	ctrl := []string{"HOME=" + hostileHome, "PATH=" + os.Getenv("PATH")}
	if out, err := run(ctrl, "init", "-q"); err != nil {
		t.Fatalf("git init: %v\n%s", err, out)
	}
	if out, err := run(ctrl, "commit", "-q", "--allow-empty", "-m", "control"); err == nil {
		t.Fatalf("the control commit succeeded; the hostile config signs nothing, so this test proves nothing:\n%s", out)
	}
	env := Env(t, "HOME="+hostileHome) // even with the hostile HOME handed back, GIT_CONFIG_GLOBAL=/dev/null wins
	if out, err := run(env, "commit", "-q", "--allow-empty", "-m", "hermetic"); err != nil {
		t.Fatalf("git commit with testkit.Env failed: %v\n%s", err, out)
	}
	out, err := run(env, "log", "-1", "--format=%an <%ae>|%G?")
	if err != nil {
		t.Fatalf("git log: %v\n%s", err, out)
	}
	if got := strings.TrimSpace(out); got != "Test User <test@example.invalid>|N" {
		t.Errorf("the commit's author and signature status = %q, want the fixed identity and N (unsigned)", got)
	}
}

func goEnv(t *testing.T, name string) string {
	t.Helper()
	cmd := exec.CommandContext(t.Context(), "go", "env", name)
	out, err := cmd.Output()
	if err != nil {
		t.Fatalf("go env %s: %v", name, err)
	}
	return strings.TrimSpace(string(out))
}

// A hermetic HOME and XDG_CACHE_HOME would make every go command a test starts build cold (26 s against 1.6 s for this
// module): the build caches are not user configuration, so they stay where the caller has them.
func TestEnvKeepsTheGoBuildAndModuleCachesOfTheCaller(t *testing.T) {
	t.Parallel()
	env := Env(t)
	for key, want := range map[string]string{"GOCACHE": goEnv(t, "GOCACHE"), "GOMODCACHE": goEnv(t, "GOMODCACHE")} {
		got, ok := lookup(env, key)
		if !ok || got != want || got == "" {
			t.Errorf("%s = %q (set %v), want the caller's %q", key, got, ok, want)
		}
	}
	home, _ := lookup(env, "HOME")
	if cache, _ := lookup(env, "GOCACHE"); strings.HasPrefix(cache, home+"/") {
		t.Errorf("GOCACHE %q is inside the hermetic HOME %q: it would start empty", cache, home)
	}
}

func TestEnvTakesTheGoCachesFromTheCallersVariablesWhenTheyAreSet(t *testing.T) {
	t.Setenv("GOCACHE", "/caller/gocache")
	t.Setenv("GOMODCACHE", "/caller/modcache")
	env := Env(t)
	if got, _ := lookup(env, "GOCACHE"); got != "/caller/gocache" {
		t.Errorf("GOCACHE = %q", got)
	}
	if got, _ := lookup(env, "GOMODCACHE"); got != "/caller/modcache" {
		t.Errorf("GOMODCACHE = %q", got)
	}
}

func TestEnvAtMakesItsDirectoriesBelowTheRootItIsGiven(t *testing.T) {
	t.Parallel()
	root := t.TempDir()
	env, err := EnvAt(root, func(string) string { return "" }, "", "FOO=bar")
	if err != nil {
		t.Fatal(err)
	}
	home, _ := lookup(env, "HOME")
	if rel, err := filepath.Rel(root, home); err != nil || strings.HasPrefix(rel, "..") {
		t.Errorf("HOME %q is not below %q", home, root)
	}
	if got, _ := lookup(env, "FOO"); got != "bar" {
		t.Errorf("FOO = %q", got)
	}
	if got, _ := lookup(env, "GIT_CONFIG_GLOBAL"); got != "/dev/null" {
		t.Errorf("GIT_CONFIG_GLOBAL = %q", got)
	}
	if _, err := EnvAt(root, func(string) string { return "" }, "", "NOEQUALS"); err == nil {
		t.Error("EnvAt accepted an addition with no '='")
	}
	blocker := filepath.Join(t.TempDir(), "file")
	os.WriteFile(blocker, nil, 0o600)
	if _, err := EnvAt(filepath.Join(blocker, "sub"), func(string) string { return "" }, ""); err == nil {
		t.Error("EnvAt made directories below a file")
	}
}

func TestEnvAtTakesPathAndTheCachesFromTheGetenvItIsGivenNotFromTheProcess(t *testing.T) {
	t.Parallel()
	vars := map[string]string{"PATH": "/tool/path", "GOCACHE": "/given/gocache", "GOMODCACHE": "/given/modcache", "DISPLAY": ":0"}
	env, err := EnvAt(t.TempDir(), func(k string) string { return vars[k] }, "")
	if err != nil {
		t.Fatal(err)
	}
	for key, want := range map[string]string{"PATH": "/tool/path", "GOCACHE": "/given/gocache", "GOMODCACHE": "/given/modcache"} {
		if got, _ := lookup(env, key); got != want {
			t.Errorf("%s = %q, want %q", key, got, want)
		}
	}
	if _, ok := lookup(env, "DISPLAY"); ok {
		t.Error("DISPLAY passed through")
	}
	empty, _ := EnvAt(t.TempDir(), func(string) string { return "" }, "")
	for _, key := range []string{"PATH", "GOCACHE", "GOMODCACHE"} {
		if v, ok := lookup(empty, key); ok {
			t.Errorf("%s = %q from nowhere: EnvAt read the process's environment", key, v)
		}
	}
}

// Not parallel: it sets HOME and the Go cache variables of the test process, which t.Setenv forbids with t.Parallel. The
// answer for a process's caches is the answer its go gives under that process's HOME, so a second HOME must get its own answer
// and not the first one's from the kit's cache of go's answers.
func TestGoDefaultsFollowTheHomeTheGoRunsIn(t *testing.T) {
	goBin, err := exec.LookPath("go")
	if err != nil {
		t.Fatal(err)
	}
	t.Setenv("GOCACHE", "")
	t.Setenv("GOMODCACHE", "")
	t.Setenv("XDG_CACHE_HOME", "")
	cacheFromKit := func(home string) string {
		t.Setenv("HOME", home)
		env, err := EnvAt(t.TempDir(), func(string) string { return "" }, goBin)
		if err != nil {
			t.Fatal(err)
		}
		got, _ := lookup(env, "GOCACHE")
		return got
	}
	homeA, homeB := t.TempDir(), t.TempDir()
	gotA := cacheFromKit(homeA)
	wantA := goEnv(t, "GOCACHE")
	gotB := cacheFromKit(homeB)
	wantB := goEnv(t, "GOCACHE")
	if gotA != wantA {
		t.Errorf("GOCACHE under HOME %q = %q, want go env's %q", homeA, gotA, wantA)
	}
	if gotB != wantB {
		t.Errorf("GOCACHE under HOME %q = %q (the answer for the first HOME was kept), want go env's %q", homeB, gotB, wantB)
	}
}

func TestEnvAtAsksTheGoItIsGivenForCachesTheCallerDoesNotSet(t *testing.T) {
	t.Parallel()
	goBin, err := exec.LookPath("go")
	if err != nil {
		t.Fatal(err)
	}
	env, err := EnvAt(t.TempDir(), func(string) string { return "" }, goBin)
	if err != nil {
		t.Fatal(err)
	}
	for _, key := range []string{"GOCACHE", "GOMODCACHE"} {
		if got, _ := lookup(env, key); got == "" || got != goEnv(t, key) {
			t.Errorf("%s = %q, want go env's %q", key, got, goEnv(t, key))
		}
	}
}

// go test's result cache is keyed by a test's inputs it can see, not by the files a child process reads; the shared
// GOCACHE would serve a stale pass to a go test started through the kit.
func TestEnvSetsGOFLAGSSoGoTestNeverServesACachedResult(t *testing.T) {
	t.Parallel()
	env := Env(t)
	if got, _ := lookup(env, "GOFLAGS"); got != "-count=1" {
		t.Errorf("GOFLAGS = %q, want -count=1", got)
	}
}

// Not parallel: it sets GOENV and GOPATH once, and HOME once per iteration, in the test process, which t.Setenv forbids
// with t.Parallel. Only HOME differs between the two iterations: GOENV=off and an empty GOPATH hold the rest of go env's
// answer still, and with an empty GOPATH GOMODCACHE is $HOME/go/pkg/mod, so the second call must ask go again rather
// than reuse the first answer. (TestEnvDropsTheCallersEnvironmentAndKeepsOnlyPATH also changes HOME, in its own process
// state, and this test does not depend on it.)
func TestEnvAsksGoAgainWhenTheCallersEnvironmentChanges(t *testing.T) {
	goBin, err := exec.LookPath("go")
	if err != nil {
		t.Fatal(err)
	}
	// The ambient caches are cleared for this test, whatever the caller's environment holds: a set GOMODCACHE or GOCACHE
	// is an answer go env gives for every HOME, and the test would then pass with the memo keyed on the binary alone.
	// An empty value is unset to go, so the answers below come from HOME.
	t.Setenv("GOENV", "off")
	t.Setenv("GOPATH", "")
	t.Setenv("GOMODCACHE", "")
	t.Setenv("GOCACHE", "")
	noCaches := func(string) string { return "" }
	for _, home := range []string{t.TempDir(), t.TempDir()} {
		t.Setenv("HOME", home)
		env, err := EnvAt(t.TempDir(), noCaches, goBin)
		if err != nil {
			t.Fatal(err)
		}
		for _, key := range []string{"GOMODCACHE", "GOCACHE"} {
			want := goEnv(t, key)
			if got, _ := lookup(env, key); got != want {
				t.Errorf("with HOME=%q: %s = %q, want go env's %q for that HOME", home, key, got, want)
			}
		}
	}
}

// gitRefusesDubiousOwner is git's exit code when its ownership check refuses a repository ("detected dubious
// ownership"): the red this scope exists for.
const gitRefusesDubiousOwner = 128

// gitConfigPairs reads the GIT_CONFIG_KEY_n/VALUE_n pairs of env up to its GIT_CONFIG_COUNT, in order, as key=value.
func gitConfigPairs(t *testing.T, env []string) []string {
	t.Helper()
	text, ok := lookup(env, "GIT_CONFIG_COUNT")
	if !ok {
		t.Fatal("GIT_CONFIG_COUNT is not set")
	}
	count, err := strconv.Atoi(text)
	if err != nil {
		t.Fatalf("GIT_CONFIG_COUNT = %q: %v", text, err)
	}
	var pairs []string
	for i := range count {
		k, _ := lookup(env, "GIT_CONFIG_KEY_"+strconv.Itoa(i))
		v, _ := lookup(env, "GIT_CONFIG_VALUE_"+strconv.Itoa(i))
		pairs = append(pairs, k+"="+v)
	}
	return pairs
}

// fixedGitConfig is gitConfig as key=value, the settings every environment has before the scoped one.
func fixedGitConfig() []string {
	var pairs []string
	for _, kv := range gitConfig {
		pairs = append(pairs, kv[0]+"="+kv[1])
	}
	return pairs
}

func TestEnvAtScopesSafeDirectoryToTheCallersWorkRootAfterTheFixedSettings(t *testing.T) {
	t.Parallel()
	vars := map[string]string{"NEVR_RUNTIME_WORK_ROOT": "/elsewhere/work"}
	env, err := EnvAt(t.TempDir(), func(k string) string { return vars[k] }, "")
	if err != nil {
		t.Fatal(err)
	}
	want := strings.Join(append(fixedGitConfig(), "safe.directory=/elsewhere/work/*"), "\n")
	if got := strings.Join(gitConfigPairs(t, env), "\n"); got != want {
		t.Errorf("git config pairs:\n%s\nwant:\n%s", got, want)
	}
	// The command's own NEVR_RUNTIME_WORK_ROOT is the kit's directory; the scope is the caller's work root, not that one.
	if own, _ := lookup(env, "NEVR_RUNTIME_WORK_ROOT"); own == "/elsewhere/work" {
		t.Errorf("NEVR_RUNTIME_WORK_ROOT = %q: the command got the caller's work root, not one of its own", own)
	}
}

func TestEnvAtCleansATrailingSeparatorOutOfTheScope(t *testing.T) {
	t.Parallel()
	got, ok := SafeDirectory(func(k string) string {
		return map[string]string{"NEVR_RUNTIME_WORK_ROOT": "/elsewhere/work/"}[k]
	})
	if !ok || got != "/elsewhere/work/*" {
		t.Errorf("SafeDirectory = %q, %v; want /elsewhere/work/*, true", got, ok)
	}
}

func TestEnvAtSetsNoSafeDirectoryWhenNoWorkRootCanBeNamed(t *testing.T) {
	t.Parallel()
	// The old name alone names no work root (internal/runroot refuses it), so nothing is scoped.
	vars := map[string]string{"NEVR_WORK_ROOT": "/old/name"}
	env, err := EnvAt(t.TempDir(), func(k string) string { return vars[k] }, "")
	if err != nil {
		t.Fatal(err)
	}
	if got, want := strings.Join(gitConfigPairs(t, env), "\n"), strings.Join(fixedGitConfig(), "\n"); got != want {
		t.Errorf("git config pairs:\n%s\nwant only the fixed ones:\n%s", got, want)
	}
	key := "GIT_CONFIG_KEY_" + strconv.Itoa(len(gitConfig))
	if v, ok := lookup(env, key); ok {
		t.Errorf("%s = %q with no work root", key, v)
	}
}

func TestEnvAtSetsNoSafeDirectoryForTheFilesystemRoot(t *testing.T) {
	t.Parallel()
	// "/" as the work root would make the scope "/*", every absolute path: as wide as "*" alone.
	for _, root := range []string{"/", "//"} {
		vars := map[string]string{"NEVR_RUNTIME_WORK_ROOT": root}
		env, err := EnvAt(t.TempDir(), func(k string) string { return vars[k] }, "")
		if err != nil {
			t.Fatal(err)
		}
		if got, want := strings.Join(gitConfigPairs(t, env), "\n"), strings.Join(fixedGitConfig(), "\n"); got != want {
			t.Errorf("work root %q: git config pairs:\n%s\nwant only the fixed ones:\n%s", root, got, want)
		}
	}
}

func TestSafeDirectoryIsNeverEverything(t *testing.T) {
	t.Parallel()
	for _, root := range []string{"/", "//", "", "*"} {
		got, ok := SafeDirectory(func(k string) string { return map[string]string{"NEVR_RUNTIME_WORK_ROOT": root}[k] })
		if got == "*" || got == "/*" {
			t.Errorf("work root %q: SafeDirectory = %q, %v; the scope is everything", root, got, ok)
		}
	}
}

// The red this scope fixes: under GIT_CONFIG_GLOBAL=/dev/null git no longer reads the machine's allowance for a
// worktree another account owns, and refuses it with exit 128. git's GIT_TEST_ASSUME_DIFFERENT_OWNER=1 makes its
// ownership check fail as it does for such a worktree (git status runs the same check as the ls-files of the
// questwiring tests that went red). With Env, a repository under the caller's work root is read and
// one outside it is still refused, so the scope is not everything.
func TestEnvReadsARepositoryAnotherAccountOwnsUnderTheWorkRootOnly(t *testing.T) {
	t.Parallel()
	base, err := filepath.EvalSymlinks(t.TempDir())
	if err != nil {
		t.Fatal(err)
	}
	work, outside := filepath.Join(base, "work"), filepath.Join(base, "outside")
	setup := Env(t)
	for _, repo := range []string{filepath.Join(work, "wt"), filepath.Join(outside, "wt")} {
		cmd := exec.CommandContext(t.Context(), "git", "init", "-q", repo)
		cmd.Env = setup
		if out, err := cmd.CombinedOutput(); err != nil {
			t.Fatalf("git init %s: %v\n%s", repo, err, out)
		}
	}
	vars := map[string]string{"PATH": os.Getenv("PATH"), "NEVR_RUNTIME_WORK_ROOT": work}
	env, err := EnvAt(t.TempDir(), func(k string) string { return vars[k] }, "", "GIT_TEST_ASSUME_DIFFERENT_OWNER=1")
	if err != nil {
		t.Fatal(err)
	}
	rc := func(repo string) (int, string) {
		cmd := exec.CommandContext(t.Context(), "git", "-C", repo, "status", "--porcelain")
		cmd.Env = env
		out, _ := cmd.CombinedOutput()
		return cmd.ProcessState.ExitCode(), string(out)
	}
	if code, out := rc(filepath.Join(work, "wt")); code != 0 {
		t.Errorf("git status under the work root: exit %d, want 0\n%s", code, out)
	}
	if code, out := rc(filepath.Join(outside, "wt")); code != gitRefusesDubiousOwner {
		t.Errorf("git status outside the work root: exit %d, want %d (refused)\n%s", code, gitRefusesDubiousOwner, out)
	}
}
