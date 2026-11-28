package main

import (
	"bytes"
	"io"
	"path/filepath"
	"strings"
	"testing"
)

// -without-step is empty unless the flag names a step, and a run that drops one is recorded under <scenario>-without-step, so the
// stock run and the B1 run never share a run directory.
func TestWithoutStepIsEmptyUnlessTheFlagNamesAStepAndRenamesTheRun(t *testing.T) {
	co := tempCheckout(t)
	wr := func() (string, error) { return filepath.Join(co.top, "wr-fixture"), nil }
	o, err := parseFlags(required(co), co, wr, testUID, io.Discard)
	if err != nil || o.withoutStep != "" {
		t.Fatalf("default withoutStep %q, err %v", o.withoutStep, err)
	}
	base := o.name
	o, err = parseFlags(append(required(co), "-without-step", variantBindingWait), co, wr, testUID, io.Discard)
	if err != nil || o.withoutStep != variantBindingWait {
		t.Fatalf("-without-step gave %q, err %v", o.withoutStep, err)
	}
	if o.name != base+"-without-step" {
		t.Fatalf("the run is named %q, want %q", o.name, base+"-without-step")
	}
}

// A -without-step name the scenario does not have is a usage error before anything runs: nothing is copied, started or written.
func TestAWithoutStepNameTheScenarioDoesNotHaveIsAUsageErrorBeforeAnythingRuns(t *testing.T) {
	f := newCommandFixture(t)
	args := append(append([]string{}, f.args...), "-without-step", "no such step")
	var stdout, stderr bytes.Buffer
	if code := executeWith(args, f.d, &stdout, &stderr); code != exitUsage || stdout.Len() != 0 || f.runner.starts+f.runner.runs != 0 || !strings.Contains(stderr.String(), "no such step") {
		t.Fatalf("exit %d stdout %q stderr %q", code, stdout.String(), stderr.String())
	}
}
