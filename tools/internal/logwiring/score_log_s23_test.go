package logwiring

import (
	"os"
	"path/filepath"
	"regexp"
	"strings"
	"testing"
)

// S23 is the scorer row for the game server's registration request. Its pass pattern has to match the line the runtime
// writes (src/runtime/server/gameserver_serverdb.cpp), or a registration that was requested scores ABSENT and reads as
// "not reached". The sample is built from the runtime's own format string, so a change to either side that stops the
// match fails here.

const (
	s23Row            = "S23@@"
	s23PassField      = 3
	s23RuntimeSource  = "src/runtime/server/gameserver_serverdb.cpp"
	s23RuntimeLead    = "[NEVR.GAMESERVER] requested game server registration server_id="
	s23SampleServerID = "1164512604947849473"
	s23SampleTail     = " region=0x2FD38A995F615B9E mapping=off port=6792"
)

func TestScoreLogS23PatternMatchesTheRuntimeLine(t *testing.T) {
	b, err := os.ReadFile(filepath.Join(root(t), scoreLog))
	if err != nil {
		t.Fatal(err)
	}
	var pass string
	for _, line := range strings.Split(string(b), "\n") {
		if !strings.HasPrefix(line, s23Row) {
			continue
		}
		fields := strings.Split(line, scoreFieldSep)
		if len(fields) <= s23PassField {
			t.Fatalf("%s: row %q has %d fields, want a pass pattern at field %d", scoreLog, line, len(fields), s23PassField)
		}
		pass = fields[s23PassField]
	}
	if pass == "" {
		t.Fatalf("%s has no S23 row with a pass pattern", scoreLog)
	}

	runtime := code(t, s23RuntimeSource)
	if !strings.Contains(runtime, s23RuntimeLead) {
		t.Fatalf("%s no longer writes %q", s23RuntimeSource, s23RuntimeLead)
	}
	sample := s23RuntimeLead + s23SampleServerID + s23SampleTail
	re, err := regexp.Compile(pass)
	if err != nil {
		t.Fatalf("%s S23 pass pattern %q does not compile: %v", scoreLog, pass, err)
	}
	if !re.MatchString(sample) {
		t.Errorf("%s S23 pass pattern %q does not match the runtime line %q", scoreLog, pass, sample)
	}
}
