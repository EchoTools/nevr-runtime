package threadsample

import "testing"

// A real shape: 52 fields, comm with a space and a parenthesis.
const line = "4242 (wine (srv) x) S 1 4242 4242 0 -1 4194560 100 0 0 0 250 50 0 0 20 0 7 0 123456 1000 100 18446744073709551615 0 0 0 0 0 0 0 0 0 0 0 0 17 3 0 0 0 0 0 0 0 0 0 0 0 0 0"

func TestParseStat(t *testing.T) {
	t.Parallel()
	s, err := ParseStat(line)
	if err != nil {
		t.Fatal(err)
	}
	if s.Comm != "wine (srv) x" || s.State != "S" || s.UtimeTick != 250 || s.StimeTick != 50 || s.StartTick != 123456 || s.CPU != 3 {
		t.Fatalf("ParseStat = %+v", s)
	}
	if s.CPUSeconds() != 3.0 || s.StartSeconds() != 1234.56 {
		t.Errorf("seconds = %v %v", s.CPUSeconds(), s.StartSeconds())
	}
}

func TestParseStatRefusals(t *testing.T) {
	t.Parallel()
	for _, bad := range []string{"", "1 no comm S 1", "1 (x) S 1 2", "1 ) x ("} {
		if _, err := ParseStat(bad); err == nil {
			t.Errorf("%q was parsed", bad)
		}
	}
}
