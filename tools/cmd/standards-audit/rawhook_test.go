package main

import (
	"os"
	"path/filepath"
	"regexp"
	"strings"
	"testing"
)

// TestTheRawHookRuleKnowsTheHookingNamespacesSpelling guards the trap a rename set: the ADR 0034 H2 detector matched only
// `Hooking::Attach` after the namespace became `nevr_hooking`, so a raw install written the tree's way was reported
// COMPLIANT. The guard reads the namespace from the header the hook manager lives in and requires the detector to match
// it — wherever a later rename puts it.
func TestTheRawHookRuleKnowsTheHookingNamespacesSpelling(t *testing.T) {
	repo := filepath.Join("..", "..", "..")
	header, err := os.ReadFile(filepath.Join(repo, "src", "core", "hooking.h"))
	if err != nil {
		t.Fatalf("read hooking.h: %v", err)
	}
	m := regexp.MustCompile(`\bnamespace\s+([A-Za-z_]\w*)\s*\{`).FindStringSubmatch(string(header))
	if m == nil {
		t.Fatal("src/core/hooking.h declares no namespace: the guard cannot learn the spelling")
	}
	ns := m[1]
	if !reRawHook.MatchString(ns + "::Attach(reinterpret_cast<PVOID*>(&Fn), reinterpret_cast<PVOID>(FnHook));") {
		t.Errorf("reRawHook does not match `%s::Attach(`, so ADR 0034 H2 would report a raw install COMPLIANT", ns)
	}

	// And the tree really writes one that way, so the guard is not satisfied by an unused alternative.
	installs := 0
	err = filepath.Walk(repo, func(p string, info os.FileInfo, err error) error {
		if err != nil || info.IsDir() {
			return err
		}
		if filepath.Ext(p) != ".cpp" || isTestPath(filepath.ToSlash(p)) {
			return nil
		}
		data, err := os.ReadFile(p)
		if err != nil {
			return err
		}
		for _, line := range strings.Split(string(data), "\n") {
			if strings.Contains(line, ns+"::Attach(") {
				installs++
				if !reRawHook.MatchString(line) {
					t.Errorf("%s: `%s::Attach(` is not matched by reRawHook", p, ns)
				}
			}
		}
		return nil
	})
	if err != nil {
		t.Fatalf("walk: %v", err)
	}
	if installs == 0 {
		t.Fatalf("no `%s::Attach(` install in the tree: the guard proved nothing", ns)
	}
}
