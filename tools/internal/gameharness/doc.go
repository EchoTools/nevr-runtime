// Package gameharness is the run engine of the in-game harness (ADR 0052, #2875): the lifecycle of one run, its result, its
// record and the scenario steps that drive it. This file's piece is the lifecycle (ADR 0052 decision 2): the steps that
// copy the install, make the run's prefix, put the sign-in in, start the game in its scope, run the scenario's steps against it
// (decision 1), stop the game, record, put the sign-in back and end, each a command through one Runner that logs it before it runs.
//
// The package starts no game by itself: every process goes through the Runner, so a test drives a whole run with a fake one.
// KNOWN-WRONG #2917: the sudo form of the scope command (Config.RunAs set) cannot work yet: the run directory, its per-run sign-in and the
// copy are made by this process's account, and the account the game runs as cannot read them (ADR 0052 steps 2 to 4 say they are
// made as that account). The own-account form is the one a run can use today.
//
// It deletes no tree (ADR 0052 decision 2 step 8: the seat removes the run's copy by its exact path), and it writes nothing
// under the install or the prefix template, which are read only.
package gameharness
