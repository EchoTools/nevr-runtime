package gameharness

import (
	"bytes"
	"encoding/json"
	"os"
	"testing"
)

// goldenCase is one case of testdata/statecheck.json: what state_matches of tools/scenario/run_scenario.py answered (python3 3.14, the
// 6200 states x specs of the commit that added the file) for a state and a state_until spec (a Python exception is recorded by its name; a StepFailed as "known-check").
type goldenCase struct {
	State  map[string]any `json:"state"`
	Spec   map[string]any `json:"spec"`
	OK     bool           `json:"ok"`
	Detail string         `json:"detail"`
	Error  string         `json:"error"`
}

func decodeNumbers(t *testing.T, data []byte, into any) {
	t.Helper()
	dec := json.NewDecoder(bytes.NewReader(data))
	dec.UseNumber()
	if err := dec.Decode(into); err != nil {
		t.Fatal(err)
	}
}

// TestStateMatchesAnswersAsThePythonRunnerDid is the port proof of the state_until checks: every case of the golden file, generated
// by running the Python function over the states and specs, gets the same verdict and the same detail text, and a spec Python
// raised on is an error here. A case where Go refuses a spec Python accepted, or the reverse, is a divergence.
func TestStateMatchesAnswersAsThePythonRunnerDid(t *testing.T) {
	data, err := os.ReadFile("testdata/statecheck.json")
	if err != nil {
		t.Fatal(err)
	}
	var cases []goldenCase
	decodeNumbers(t, data, &cases)
	if len(cases) < minProbes {
		t.Fatalf("only %d cases", len(cases))
	}
	var diverged int
	for i, c := range cases {
		ok, detail, err := stateMatches(c.State, c.Spec)
		switch {
		case c.Error != "" && err == nil:
			t.Errorf("case %d: Python raised %s, Go answered ok=%v %q\nstate %v\nspec %v", i, c.Error, ok, detail, c.State, c.Spec)
			diverged++
		case c.Error == "" && err != nil:
			t.Errorf("case %d: Python answered ok=%v %q, Go raised %v\nstate %v\nspec %v", i, c.OK, c.Detail, err, c.State, c.Spec)
			diverged++
		case c.Error == "" && (ok != c.OK || detail != c.Detail):
			t.Errorf("case %d: Python ok=%v %q, Go ok=%v %q\nstate %v\nspec %v", i, c.OK, c.Detail, ok, detail, c.State, c.Spec)
			diverged++
		}
		if diverged > maxReported {
			t.Fatal("too many divergences")
		}
	}
}

const maxReported = 25
