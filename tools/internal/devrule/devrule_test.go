// Package devrule tests the rule that says whether a build is a development build (cmake/nevr_build_info.cmake). The PC build
// and the Quest build use the same function, so the rule is tested through it: each case configures a throwaway git repository,
// runs the function in cmake, and reads kIsDev from the header it writes.
package devrule

import (
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"testing"
)

// isolatedGitConfig keeps the machine's global git configuration (signing, hooks, aliases) out of the throwaway repositories and
// out of the git calls the rule makes.
const isolatedGitConfig = "GIT_CONFIG_GLOBAL=/dev/null"

// scriptFileMode is the mode of the cmake script the test writes.
const scriptFileMode = 0o644

// rootOf returns the checkout root: this test runs in tools/internal/devrule.
func rootOf(t *testing.T) string {
	t.Helper()
	wd, err := os.Getwd()
	if err != nil {
		t.Fatal(err)
	}
	root := filepath.Clean(filepath.Join(wd, "..", "..", ".."))
	if _, err := os.Stat(filepath.Join(root, "cmake", "nevr_build_info.cmake")); err != nil {
		t.Fatalf("the checkout root %s has no cmake/nevr_build_info.cmake: %v", root, err)
	}
	return root
}

func gitIn(t *testing.T, dir string, args ...string) {
	t.Helper()
	cmd := exec.Command("git", append([]string{"-c", "user.name=t", "-c", "user.email=t@t", "-c", "commit.gpgsign=false"}, args...)...)
	cmd.Dir = dir
	cmd.Env = append(os.Environ(), isolatedGitConfig)
	if out, err := cmd.CombinedOutput(); err != nil {
		t.Fatalf("git %v: %v\n%s", args, err, out)
	}
}

// newRepo makes a repository with a base tag v6.19.0 and one commit after it, so the version has a -dev. part unless a case tags
// HEAD. It returns the directory and the commit before HEAD.
func newRepo(t *testing.T) (string, string) {
	t.Helper()
	dir := t.TempDir()
	gitIn(t, dir, "init", "-q")
	gitIn(t, dir, "commit", "--allow-empty", "-q", "-m", "base")
	gitIn(t, dir, "tag", "v6.19.0")
	base, err := exec.Command("git", "-C", dir, "rev-parse", "HEAD").Output()
	if err != nil {
		t.Fatal(err)
	}
	gitIn(t, dir, "commit", "--allow-empty", "-q", "-m", "next")
	return dir, strings.TrimSpace(string(base))
}

// configure runs nevr_generate_build_info on the repository in cmake and returns the kIsDev line of the header it wrote.
func configure(t *testing.T, repo, root string, ci map[string]string) string {
	t.Helper()
	build := t.TempDir()
	script := filepath.Join(build, "check.cmake")
	body := "set(CMAKE_SOURCE_DIR \"" + repo + "\")\n" +
		"set(CMAKE_BINARY_DIR \"" + build + "\")\n" +
		"include(\"" + filepath.Join(root, "cmake", "nevr_build_info.cmake") + "\")\n" +
		"nevr_generate_build_info(\"" + root + "\")\n"
	if err := os.WriteFile(script, []byte(body), scriptFileMode); err != nil {
		t.Fatal(err)
	}
	cmd := exec.Command("cmake", "-P", script)
	cmd.Dir = repo
	// The rule reads only these three variables; an unset one is an empty value, which is not a CI build.
	env := []string{"GITHUB_ACTIONS=", "GITHUB_REF_TYPE=", "GITHUB_REF_NAME="}
	for k, v := range ci {
		env = append(env, k+"="+v)
	}
	cmd.Env = append(os.Environ(), append(env, isolatedGitConfig)...)
	if out, err := cmd.CombinedOutput(); err != nil {
		t.Fatalf("cmake -P: %v\n%s", err, out)
	}
	header, err := os.ReadFile(filepath.Join(build, "generated", "nevr_build_info.h"))
	if err != nil {
		t.Fatalf("the header was not written: %v", err)
	}
	for _, line := range strings.Split(string(header), "\n") {
		if strings.Contains(line, "kIsDev") {
			// The line is "inline constexpr bool kIsDev = <value>;  // comment": return "kIsDev = <value>;" only.
			at := strings.Index(line, "kIsDev = ")
			end := strings.Index(line[at:], ";")
			return line[at : at+end+1]
		}
	}
	t.Fatalf("the header has no kIsDev line:\n%s", header)
	return ""
}

// TestTheDevRuleMatchesTheQuestRuleIncludingTheRcTag: the rule is the Quest build's, for the PC build too. A build is development
// unless its version has no -dev. part, or it is a CI build of a release tag (vX.Y.Z or vX.Y.Z-rc.N) that points at HEAD.
func TestTheDevRuleMatchesTheQuestRuleIncludingTheRcTag(t *testing.T) {
	root := rootOf(t)
	cases := []struct {
		name string
		tag  string // a tag put on HEAD ("" for none)
		ci   map[string]string
		want string // the kIsDev line
	}{
		{"an untagged commit is a development build", "", nil, "kIsDev = true;"},
		{"a CI build exactly on a release tag is not", "v6.20.0", map[string]string{
			"GITHUB_ACTIONS": "true", "GITHUB_REF_TYPE": "tag", "GITHUB_REF_NAME": "v6.20.0"}, "kIsDev = false;"},
		{"a CI build on an rc tag is a release, not a development build", "v6.20.0-rc.1", map[string]string{
			"GITHUB_ACTIONS": "true", "GITHUB_REF_TYPE": "tag", "GITHUB_REF_NAME": "v6.20.0-rc.1"}, "kIsDev = false;"},
		{"the same rc tag built outside CI is a development build", "v6.20.0-rc.1", nil, "kIsDev = true;"},
	}
	for _, c := range cases {
		t.Run(c.name, func(t *testing.T) {
			repo, _ := newRepo(t)
			if c.tag != "" {
				gitIn(t, repo, "tag", c.tag)
			}
			if got := configure(t, repo, root, c.ci); got != c.want {
				t.Errorf("kIsDev line %q, want %q", got, c.want)
			}
		})
	}
}

// TestACiTagThatDoesNotPointAtHeadIsADevelopmentBuild: the CI ref names a release tag, but the commit being built is another one.
func TestACiTagThatDoesNotPointAtHeadIsADevelopmentBuild(t *testing.T) {
	root := rootOf(t)
	repo, base := newRepo(t)
	gitIn(t, repo, "tag", "v6.20.0", base)
	got := configure(t, repo, root, map[string]string{
		"GITHUB_ACTIONS": "true", "GITHUB_REF_TYPE": "tag", "GITHUB_REF_NAME": "v6.20.0"})
	if got != "kIsDev = true;" {
		t.Errorf("kIsDev line %q, want the development build", got)
	}
}
