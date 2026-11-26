package treetests

import "github.com/EchoTools/nevr-runtime/tools/internal/globmatch"

// FixedRule gives each tracked file its glob matches a fixed list of tests, and says what the tests are for.
type FixedRule struct {
	Glob  string
	Tests []string
	Why   string
}

// FixedRules are the rules whose coverage needs no build tree: the suites that live outside tools/ and the files a named test
// or check reads. The generator (tools/cmd/test-map) applies them with its own build rows (the CMake, host, libovr-stub and
// scripting files, which a build tree adds ids to); discovery applies only these, so a file they name needs no map row.
var FixedRules = []FixedRule{
	{Glob: "tests/system/**", Tests: []string{"just:test-system-short"},
		Why: "the Go system suite that test-system-short runs"},
	{Glob: "tests/plugins/**", Tests: []string{"just:test-plugins-groundtruth"},
		Why: "the Go plugin suite that test-plugins-groundtruth runs"},
	{Glob: "tests/quest/**", Tests: []string{"just:test-android"},
		Why: "the Go Quest suite that test-android runs"},
	{Glob: "tests/crash-ingest/**", Tests: []string{"crash-ingest-vet"},
		Why: "the crash-ingest module, vetted by its target"},
	{Glob: "tests/contracts/**", Tests: []string{"just:test-service-contracts"},
		Why: "the Go service-contract module that test-service-contracts runs"},
	{Glob: "tests/vectors/maps/**", Tests: []string{"gtest:test_map_manifest", "gtest:test_map_derive"},
		Why: "the vectors the map manifest and recipe tests read through NEVR_MAP_VECTORS and NEVR_RECIPE_VECTORS (src/core/maps.cmake)"},
	{Glob: "installer/**", Tests: []string{"just:test-installer"},
		Why: "the installer's own tests"},
	{Glob: "tools/quest_apk_patch_map.tsv", Tests: []string{"pytest:test_quest_apk_patch_map"},
		Why: "the patch map its pytest reads"},
	{Glob: "tools/check_quest_social_frames.sh", Tests: []string{"just:test-quest-social"},
		Why: "the check test-quest-social runs"},
	{Glob: "tools/quest_autopilot_routes/**", Tests: []string{"just:test-quest-autopilot", "pytest:test_quest_autopilot_run"},
		Why: "the routes the autopilot test and its pytest read"},
	{Glob: "release-headlines/**", Tests: []string{"pytest:test_package_release", "pytest:test_release_headlines", "pytest:test_release_train"},
		Why: "the headline fragments the release tests read"},
	{Glob: "AGENTS.md", Tests: []string{"agents-imports"},
		Why: "the instructions agents-imports checks"},
	{Glob: "tools/verify_agents_imports.py", Tests: []string{"agents-imports"},
		Why: "the check agents-imports runs"},
	{Glob: "tools/verify_log_rules.py", Tests: []string{"log-rules"},
		Why: "the check log-rules runs"},
}

// fixedRuleMatches reports whether a fixed rule names file.
func fixedRuleMatches(file string) bool {
	for _, r := range FixedRules {
		if globmatch.Match(r.Glob, file) {
			return true
		}
	}
	return false
}

// coverFixed gives each tracked file a fixed rule names that rule's tests.
func coverFixed(tracked []string, cov Coverage) {
	for _, file := range tracked {
		for _, r := range FixedRules {
			if globmatch.Match(r.Glob, file) {
				for _, id := range r.Tests {
					cov.add(file, id)
				}
			}
		}
	}
}
