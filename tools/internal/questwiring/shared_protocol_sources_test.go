package questwiring

import (
	"io/fs"
	"os"
	"path/filepath"
	"regexp"
	"strings"
	"testing"
)

// ADR 0003 ("Consequences") and ADR 0004 ("Step 0") say a Quest copy of the login transformation, the EVR framing or the session
// behavior is rejected by test; the redirect policy has its own sensor (tools/tests/test_quest_shared_redirect_sources.py). This is the
// one for the other three shared sources: the PC runtime's compat sources are the ones the Quest build compiles, and the Quest tree
// holds no file of the same name.
const (
	compatDir      = "src/runtime/compat/"
	questBuildFile = "src/quest/CMakeLists.txt"
	questNetBuild  = "src/quest/net/CMakeLists.txt"
)

// Each shared source, the Quest build file that compiles it, and the library there that owns it.
var sharedSources = []struct{ source, buildFile, library string }{
	{"evr_codec.cpp", questBuildFile, "nevr_quest_evr_codec"},
	{"login_profile.cpp", questBuildFile, "nevr_quest_login_profile"},
	{"login_profile.cpp", questBuildFile, "nevr_quest_login"},
	{"session_router.cpp", questNetBuild, "nevr_quest_session_router"},
}

// cmakeComment matches a CMake line comment: a comment names a path without compiling it (src/quest/net/CMakeLists.txt:2 names the router).
var cmakeComment = regexp.MustCompile(`#[^\n]*`)

func TestTheQuestBuildCompilesTheSharedProtocolSourcesFromTheRuntimePath(t *testing.T) {
	for _, s := range sharedSources {
		if !exists(t, compatDir+s.source) {
			t.Errorf("%s does not exist: the shared source this sensor guards moved", compatDir+s.source)
			continue
		}
		code := cmakeComment.ReplaceAllString(read(t, s.buildFile), "")
		// The path is a source of the library itself: inside its add_library(...) list, not in a comment and not in another target.
		owns := regexp.MustCompile(`add_library\(\s*` + regexp.QuoteMeta(s.library) + `\b[^)]*runtime/compat/` + regexp.QuoteMeta(s.source))
		if !owns.MatchString(code) {
			t.Errorf("%s: add_library(%s ...) does not compile %s%s: the Quest build must use the PC runtime's source, not a copy (ADR 0003, Consequences)", s.buildFile, s.library, compatDir, s.source)
		}
	}
}

func TestTheQuestTreeHoldsNoCopyOfASharedProtocolSource(t *testing.T) {
	base := map[string]bool{}
	for _, s := range sharedSources {
		stem := strings.TrimSuffix(s.source, ".cpp")
		base[stem] = true
	}
	quest := filepath.Join(root(t), "src", "quest")
	err := filepath.WalkDir(quest, func(path string, d fs.DirEntry, err error) error {
		if err != nil {
			return err
		}
		if d.IsDir() {
			return nil
		}
		name := d.Name()
		ext := filepath.Ext(name)
		if ext != ".cpp" && ext != ".h" && ext != ".hpp" {
			return nil
		}
		if base[strings.TrimSuffix(name, ext)] {
			rel, _ := filepath.Rel(root(t), path)
			t.Errorf("%s is a Quest file named like a shared source (%s...): a Quest copy of the login transformation, the EVR framing or the session behavior is rejected (ADR 0003, Consequences)", rel, compatDir)
		}
		return nil
	})
	if err != nil && !os.IsNotExist(err) {
		t.Fatal(err)
	}
}
