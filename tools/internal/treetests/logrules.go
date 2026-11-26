package treetests

import (
	"slices"
)

// The log-rules check: its text names the files it reads, and each of them is covered by the check's id (the current map's
// log-rules rule, tools/cmd/test-map/coverage.go).
const (
	logRulesFile = "tools/verify_log_rules.py"
	logRulesID   = "log-rules"
)

// coverLogRules covers each tracked file the log-rules check's text names with log-rules.
func coverLogRules(root string, tracked []string, cov Coverage) error {
	if !slices.Contains(tracked, logRulesFile) {
		return nil
	}
	text, err := readFile(root, logRulesFile)
	if err != nil {
		return err
	}
	for h := range refsOf(text, tracked) {
		cov.add(h, logRulesID)
	}
	return nil
}
