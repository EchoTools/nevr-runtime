package main

import (
	"testing"
)

// The -keep-game flag reaches the run's configuration: the run keeps its copy of the game only when the flag says so.
func TestTheConfigCarriesKeepGame(t *testing.T) {
	if cfg := config(options{keepGame: true}, nil, "run", nil, nil, ""); !cfg.KeepGame {
		t.Fatal("-keep-game does not reach the run's configuration")
	}
	if cfg := config(options{}, nil, "run", nil, nil, ""); cfg.KeepGame {
		t.Fatal("the run's configuration keeps its copy without -keep-game")
	}
}
