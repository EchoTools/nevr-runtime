package main

import (
	"io"
	"path/filepath"
	"testing"
)

// -keep-game is off unless the flag is given: a run removes its copy of the game when it ends, whatever its verdict. It is a
// boolean flag, not an environment variable.
func TestKeepGameIsOffUnlessTheFlagSaysSo(t *testing.T) {
	co := tempCheckout(t)
	wr := func() (string, error) { return filepath.Join(co.top, "wr-fixture"), nil }
	o, err := parseFlags(required(co), co, wr, testUID, io.Discard)
	if err != nil || o.keepGame {
		t.Fatalf("default keepGame %v, err %v", o.keepGame, err)
	}
	o, err = parseFlags(append(required(co), "-keep-game"), co, wr, testUID, io.Discard)
	if err != nil || !o.keepGame {
		t.Fatalf("-keep-game gave keepGame %v, err %v", o.keepGame, err)
	}
}
