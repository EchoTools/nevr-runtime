package policy

import (
	"fmt"
	"io/fs"
	"os"
	"path/filepath"
	"regexp"
	"strings"
	"testing"
)

// sprRoute matches the route name /spr as a whole path segment ("/spr" then the end of the text or a non-word character), so
// /sprint and /spree do not match. The route was retired from the docs by ADR 0001's correction: the code names /nevr for
// token auth and /ws for the bearer-replacing front (src/runtime/compat/evr_codec.cpp, IsBearerReplacingPath).
var sprRoute = regexp.MustCompile(`/spr(?:$|[^A-Za-z0-9_])`)

// TestNoDocNamesTheSprRoute refuses a doc outside docs/audits that names the /spr route. docs/audits is the historical
// record and quotes old text, so it is exempt (AGENTS.md, "docs/audits/ is the historical record").
func TestNoDocNamesTheSprRoute(t *testing.T) {
	root := repoRoot(t)
	var hits []string
	err := filepath.WalkDir(filepath.Join(root, "docs"), func(path string, d fs.DirEntry, err error) error {
		if err != nil {
			return err
		}
		rel, relErr := filepath.Rel(root, path)
		if relErr != nil {
			return relErr
		}
		if d.IsDir() {
			if filepath.ToSlash(rel) == "docs/audits" {
				return filepath.SkipDir
			}
			return nil
		}
		if !isDocText(path) {
			return nil
		}
		data, readErr := os.ReadFile(path)
		if readErr != nil {
			return readErr
		}
		for i, line := range strings.Split(string(data), "\n") {
			if sprRoute.MatchString(line) {
				hits = append(hits, fmt.Sprintf("%s:%d: %s", filepath.ToSlash(rel), i+1, strings.TrimSpace(line)))
			}
		}
		return nil
	})
	if err != nil {
		t.Fatal(err)
	}
	if len(hits) > 0 {
		t.Fatalf("docs outside docs/audits name the /spr route (use /nevr for token auth, /ws for the bearer front):\n%s",
			strings.Join(hits, "\n"))
	}
}

// isDocText reports whether a file under docs/ is read for the route: Markdown, and the YAML reference configs.
func isDocText(path string) bool {
	switch strings.ToLower(filepath.Ext(path)) {
	case ".md", ".yaml", ".yml":
		return true
	}
	return false
}

// TestDocTextKinds pins which files under docs/ the route check reads: Markdown and YAML, and not other kinds.
func TestDocTextKinds(t *testing.T) {
	for _, name := range []string{"a.md", "docs/reference/example-config.yaml", "b.yml", "C.MD"} {
		if !isDocText(name) {
			t.Errorf("%q is not read, but is a doc text", name)
		}
	}
	for _, name := range []string{"a.go", "a.txt", "a.yaml.bak", "a.json"} {
		if isDocText(name) {
			t.Errorf("%q is read, but is not a doc text", name)
		}
	}
}

// TestSprRouteMatchesOnlyWholeSegments pins the match: the route is named by its own segment, so /sprint and /spree are not it.
func TestSprRouteMatchesOnlyWholeSegments(t *testing.T) {
	for _, text := range []string{"/spr", "the /spr route", "wss://host/spr?x=1", "(/spr)"} {
		if !sprRoute.MatchString(text) {
			t.Errorf("%q is not matched, but names the /spr route", text)
		}
	}
	for _, text := range []string{"/sprint", "/spree", "/spr_x", "/spr2", "/nevr"} {
		if sprRoute.MatchString(text) {
			t.Errorf("%q is matched, but is not the /spr route", text)
		}
	}
}
