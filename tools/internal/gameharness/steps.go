package gameharness

import (
	"bytes"
	"errors"
	"fmt"
	"io/fs"
	"os"
	"path/filepath"
	"regexp"
	"strings"
	"time"
)

// 1. Source: the install, read only. Nothing is written to it. The install is the game directory itself (AGENTS.md "Your game
// install": SRC, the directory that holds bin/win10/echovr.exe).
func (r *run) source() error {
	if err := InstallLayout(r.cfg.Install); err != nil {
		return failf("%v", err)
	}
	if r.cfg.PrefixTemplate == "" {
		return nil // the prefix step makes a fresh prefix
	}
	if st, err := os.Stat(r.cfg.PrefixTemplate); err != nil || !st.IsDir() {
		return failf("the prefix template %s is not a directory: %v", r.cfg.PrefixTemplate, err)
	}
	return nil
}

// InstallLayout checks that install is the game directory: it holds bin/win10/echovr.exe itself. A directory that holds the game
// under echovr/ is the layout of a copy, not of an install, and is named in the error.
func InstallLayout(install string) error {
	if info, err := os.Stat(filepath.Join(install, filepath.FromSlash(exeRel))); err == nil && info.Mode().IsRegular() {
		return nil
	}
	hint := ""
	if _, err := os.Stat(filepath.Join(install, gameDirName, filepath.FromSlash(exeRel))); err == nil {
		hint = fmt.Sprintf("; it holds %s/%s, the layout of a copy: name %s itself", gameDirName, exeRel, filepath.Join(install, gameDirName))
	}
	return fmt.Errorf("the install %s has no %s: the install is the game directory, the one that holds %s directly%s", install, exeRel, exeRel, hint)
}

// 2. Copy: the install without .wineprefix into the run's directory, then the make-safe moves and the BugSplat64.dll the launcher needs.
func (r *run) copyInstall() error {
	src, err := filepath.EvalSymlinks(r.cfg.Install)
	if err != nil {
		return failf("resolving the install: %v", err)
	}
	skip := map[string]bool{prefixName: true}
	unreadable := &unreadableSkips{allowed: map[string]bool{installLocalDir: true}}
	size, err := treeSize(src, skip, unreadable)
	if err != nil {
		return failf("measuring the install: %v", err)
	}
	if r.recordSkips(unreadable) {
		return errors.New(r.res.RecordError) // a skip the run record does not hold: nothing is copied
	}
	free, err := r.cfg.FreeBytes(r.cfg.WorkRoot)
	if err != nil {
		return failf("free space of %s: %v", r.cfg.WorkRoot, err)
	}
	if need := uint64(size) * copyHeadroomFactor; free <= need {
		return failf("free space %d of %s is not above %d times the install without its prefix (%d bytes)", free, r.cfg.WorkRoot, copyHeadroomFactor, size)
	}
	dst := filepath.Join(r.cfg.CopyRoot(), gameDirName)
	if err := os.MkdirAll(r.cfg.CopyRoot(), dirMode); err != nil {
		return failf("making the run directory: %v", err)
	}
	// The copy may leave out only what the measure left out and recorded: a path that became unreadable since fails the copy.
	if err := copyTree(src, dst, skip, &unreadableSkips{allowed: unreadable.leftOut()}); err != nil {
		return failf("copying the install: %v", err)
	}
	for _, from := range []string{r.cfg.Install, src} {
		if bad, err := linksInto(r.cfg.CopyRoot(), from); err != nil || len(bad) > 0 {
			return failf("the copy holds a link into the install (%v): %v", err, bad)
		}
	}
	if err := resolvesInside(r.cfg.CopyRoot(), filepath.Join(dst, filepath.FromSlash(winBin))); err != nil {
		return failf("a write into the copy would leave it: %v", err)
	}
	moves, err := makeSafe(r.cfg.CopyRoot(), filepath.Join(r.cfg.RunDir, holdingName), partGame)
	r.res.Moved = append(r.res.Moved, moves...)
	if err != nil {
		return failf("make it safe: %v", err)
	}
	bin := filepath.Join(dst, filepath.FromSlash(winBin))
	if _, err := os.Stat(filepath.Join(bin, bugSplat)); err != nil {
		orig := filepath.Join(bin, bugSplatOriginal)
		info, serr := os.Stat(orig)
		if serr != nil {
			return failf("the install has neither %s nor %s", bugSplat, bugSplatOriginal)
		}
		if err := copyFile(orig, filepath.Join(bin, bugSplat), info.Mode().Perm()); err != nil {
			return failf("copying %s to %s: %v", bugSplatOriginal, bugSplat, err)
		}
	}
	return nil
}

// recordSkips puts each path the copy leaves out, because this account cannot read it, in the result and the run record. It
// reports whether a record could not be written.
func (r *run) recordSkips(u *unreadableSkips) (failed bool) {
	for _, p := range u.skipped {
		r.res.Skipped = append(r.res.Skipped, p)
		if r.emit(Event{Step: r.cur.Name, Phase: PhaseSkip, Detail: "left out of the copy, this account cannot read it: " + p}) {
			return true
		}
	}
	return false
}

// 3. Prefix: the template into the copy, or a fresh prefix made with wineboot -i when no template is set; then its sign-ins and
// config removed, its home links emptied, then run-copy.
func (r *run) prefix() error {
	from := []string{r.cfg.Install}
	if r.cfg.PrefixTemplate == "" {
		if err := r.freshPrefix(); err != nil {
			return err
		}
	} else {
		template, err := filepath.EvalSymlinks(r.cfg.PrefixTemplate)
		if err != nil {
			return failf("resolving the prefix template: %v", err)
		}
		if err := copyTree(template, r.cfg.prefixOfCopy(), nil, nil); err != nil {
			return failf("copying the prefix template: %v", err)
		}
		from = append(from, r.cfg.PrefixTemplate)
	}
	realGame, err := filepath.EvalSymlinks(r.cfg.Install)
	if err != nil {
		return failf("resolving the install: %v", err)
	}
	for _, from := range append(from, realGame) {
		if bad, err := linksInto(r.cfg.CopyRoot(), from); err != nil || len(bad) > 0 {
			return failf("the copy holds a link into %s (%v): %v", from, err, bad)
		}
	}
	moves, err := makeSafe(r.cfg.CopyRoot(), filepath.Join(r.cfg.RunDir, holdingName), partPrefix)
	r.res.Moved = append(r.res.Moved, moves...)
	if err != nil {
		return failf("make the prefix safe: %v", err)
	}
	if _, err := emptyHomeLinks(r.cfg.CopyRoot()); err != nil {
		return failf("emptying the home links: %v", err)
	}
	c := Cmd{Name: r.cfg.RunCopy[0], Args: append(append([]string{}, r.cfg.RunCopy[1:]...), "-copy", r.cfg.CopyRoot(), "-src", r.cfg.Install, "-work-root", r.cfg.WorkRoot)}
	exit, out, err := r.command(c)
	if err != nil {
		return failf("run-copy could not start: %v", err)
	}
	for _, ln := range strings.Split(out, "\n") {
		if strings.HasPrefix(ln, leavesCopyPrefix) {
			r.res.LeavesCopy = append(r.res.LeavesCopy, ln)
		}
	}
	if exit != 0 {
		return failf("run-copy exit %d: %s", exit, strings.TrimSpace(out))
	}
	devices := gameDirName + "/" + prefixName + "/" + dosdevices + "/"
	for _, ln := range r.res.LeavesCopy {
		link, _, _ := strings.Cut(strings.TrimPrefix(ln, leavesCopyPrefix), " -> ")
		if !strings.HasPrefix(strings.TrimSpace(link), devices) {
			return failf("a link leaves the copy that is not under %s: %s", devices, ln)
		}
	}
	return nil
}

// freshPrefix makes the copy's prefix with wineboot -i and waits for its Wine server to end:
// `env -u DISPLAY -u WAYLAND_DISPLAY WINEPREFIX=<prefix> WINEDEBUG=-all wineboot -i`, then `env WINEPREFIX=<prefix> wineserver -w`.
// Each goes through the run record. ADR 0052 "M1.1 The copy and the prefix" measured wineboot -i making such a prefix, with no
// link into the home; "The run prefix" compares it with the template.
func (r *run) freshPrefix() error {
	p := winePrefixVar + r.cfg.prefixOfCopy()
	for _, c := range []Cmd{
		{Name: "env", Args: []string{"-u", "DISPLAY", "-u", "WAYLAND_DISPLAY", p, wineDebugOff, "wineboot", "-i"}},
		{Name: "env", Args: []string{p, "wineserver", "-w"}},
	} {
		exit, out, err := r.command(c)
		if err != nil {
			return failf("making a fresh prefix, %s could not run: %v", c.String(), err)
		}
		if exit != 0 {
			return failf("making a fresh prefix, %s exit %d: %s", c.String(), exit, strings.TrimSpace(out))
		}
	}
	return nil
}

// 4. Sign-in in: the saved sign-in copied, mode 0600, into a store that belongs to the run: perRunSignIn,
// <RunDir>/wr/creds/<account>/.credentials.json, the store launch-client.sh --creds reads (tools/lib/game_install.sh
// creds_store_file, with the NEVR_RUNTIME_WORK_ROOT=<RunDir>/wr that ScopeCommand passes), checks for 0600 and links into the
// game's nevr root before the game starts. The saved file is never linked. The
// saved file may be one its group can read (the owner's secrets file is mode 660, group-shared): the protection is on the copy,
// which only this account can read; the launcher's own store check (check_stored_sign_in, 0600) is met by the copy.
func (r *run) signInIn() error {
	info, err := os.Lstat(r.cfg.SavedSignIn)
	if err != nil {
		return failf("the saved sign-in %s: %v", r.cfg.SavedSignIn, err)
	}
	r.savedMode = info.Mode().Perm() // the write-back gives the saved file this mode again
	if !info.Mode().IsRegular() {
		return failf("the saved sign-in %s is not a regular file (mode %s): a link or a directory is never read through", r.cfg.SavedSignIn, info.Mode())
	}
	dst := r.cfg.perRunSignIn()
	if err := os.MkdirAll(filepath.Dir(dst), dirMode); err != nil {
		return failf("making the per-run sign-in store: %v", err)
	}
	if err := copyFile(r.cfg.SavedSignIn, dst, signInMode); err != nil {
		return failf("copying the sign-in in: %v", err)
	}
	r.signedIn = true
	return nil
}

// ScopeCommand is the command that starts the game's launcher in its own scope on the run's display: the form for the account
// the game runs as (cfg.RunAs empty) or the sudo form of another account's session. It is built here and run through the Runner.
func (c Config) ScopeCommand() Cmd {
	env := []string{
		"NEVR_GAME_ROOT=" + c.CopyRoot(),
		"NEVR_RUNTIME_WORK_ROOT=" + c.perRunWork(),
		"NEVR_LAUNCH_LOCK=" + c.LaunchLock,
	}
	inner := append([]string{"env", "-u", "WAYLAND_DISPLAY"}, env...)
	inner = append(inner, "DISPLAY="+c.Display, c.Launcher, "--creds", c.Account, "--game-arg", noAudio)
	inner = append(inner, c.LauncherArgs...)
	if c.RunAs == "" {
		return Cmd{
			Output: c.launcherLog(),
			Name:   "systemd-run",
			Args:   append([]string{"--user", "--scope", "--slice=" + liveSlice}, inner...),
			Env: []string{
				fmt.Sprintf("XDG_RUNTIME_DIR=/run/user/%d", c.UID),
				fmt.Sprintf("DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/%d/bus", c.UID),
			},
		}
	}
	// Another account's session: the scope starts in this session, sudo hands the game to the account, and DISPLAY is set after sudo.
	return Cmd{Name: "systemd-run", Args: append([]string{"--user", "--scope", "--slice=" + liveSlice, "sudo", "-n", "-u", c.RunAs}, inner...),
		Output: c.launcherLog()}
}

// launcherLog is the file in the run's directory the launcher's standard output and error go to, so a red run says why.
func (c Config) launcherLog() string { return filepath.Join(c.RunDir, launcherLogName) }

// prefixOfCopy is the Wine prefix of the run's copy, written as launch-client.sh sets WINEPREFIX ("$GAME_ROOT/echovr/.wineprefix",
// GAME_ROOT the NEVR_GAME_ROOT this run passes).
func (c Config) prefixOfCopy() string {
	return c.CopyRoot() + "/" + gameDirName + "/" + prefixName
}

// 5. Scope and display: an Xvfb on the display when none runs, then the launcher started in its scope and left running, so the
// scenario step drives the game while it runs; the stop step ends it. One game at a time is the launcher's lock.
func (r *run) scope() error {
	exit, _, err := r.command(Cmd{Name: "pgrep", Args: []string{"-f", "Xvfb " + regexp.QuoteMeta(r.cfg.Display) + "( |$)"}})
	if err != nil {
		return failf("looking for the display server: %v", err)
	}
	if exit != 0 {
		p, err := r.start(Cmd{Name: "Xvfb", Args: []string{r.cfg.Display, "-screen", "0", xvfbScreen}})
		if err != nil {
			return failf("starting the display server: %v", err)
		}
		r.display = p
	}
	p, err := r.start(r.cfg.ScopeCommand())
	if err != nil {
		return failf("starting the game's scope: %v", err)
	}
	r.launcher = p
	r.res.LauncherLog = r.cfg.launcherLog()
	return r.readConsolePath()
}

// consoleLine is the line launch-client.sh prints with its console log's path ("=== Console log: $CONSOLE_LOG ===").
var consoleLine = regexp.MustCompile(`=== Console log: (\S+) ===`)

// Waits of readConsolePath, from run_scenario.py launch.
const (
	// consoleLineWait is how long the launcher has to print its console line (run_scenario.py: deadline = time.monotonic() + 30).
	consoleLineWait = 30 * time.Second
	// consolePollInterval is how often launcher.log is read again (run_scenario.py: time.sleep(0.3)).
	consolePollInterval = 300 * time.Millisecond
)

// readConsolePath reads the console log's path from the line the launcher prints into launcher.log, so the scenario reads this
// run's console and no other file. A launcher that exits before it prints the line fails with its exit code; no line within
// consoleLineWait fails too. Both name launcher.log.
func (r *run) readConsolePath() error {
	logPath := r.cfg.launcherLog()
	deadline := r.cfg.Clock.Now().Add(consoleLineWait)
	for {
		out, _ := os.ReadFile(logPath) // not written yet reads as no line
		if m := consoleLine.FindSubmatch(out); m != nil {
			r.res.ConsoleLog = string(m[1])
			return nil
		}
		exit, exited, err := r.launcher.Wait(0)
		if err != nil {
			return failf("waiting for the launcher: %v; see %s", err, logPath)
		}
		if exited {
			return failf("the launcher exited (exit %d) before it printed its console log; see %s", exit, logPath)
		}
		if !r.cfg.Clock.Now().Before(deadline) {
			return failf("the launcher printed no console log line within %s; see %s", consoleLineWait, logPath)
		}
		r.cfg.Clock.Sleep(consolePollInterval)
	}
}

// start starts one process through the Runner and leaves it running, logging it before it starts and recording it on the step. A
// process whose start cannot be recorded is not started.
func (r *run) start(c Cmd) (Proc, error) {
	line := c.String()
	r.cur.Commands = append(r.cur.Commands, line)
	if r.emit(Event{Step: r.cur.Name, Phase: PhaseStart, Command: line}) {
		return nil, r.refused(line)
	}
	p, err := r.cfg.Runner.Start(c)
	e := Event{Step: r.cur.Name, Phase: PhaseEnd, Command: line}
	if err != nil {
		e.Err = err.Error()
	} else {
		e.Detail = fmt.Sprintf("started pid %d", p.Pid())
	}
	r.emit(e)
	return p, err
}

// recordStepName names the record step, the one that copies the run's evidence out of the copy.
const recordStepName = "record"

// 6. Record: the run's main log, the crash reports, the redirected r14 logs and the game's r14logs copied out of the copy before
// anything is removed.
func (r *run) record() error {
	game := filepath.Join(r.cfg.CopyRoot(), gameDirName)
	out := filepath.Join(r.cfg.RunDir, evidenceName)
	if err := os.MkdirAll(out, dirMode); err != nil {
		return failf("making the evidence directory: %v", err)
	}
	mains, _ := filepath.Glob(filepath.Join(game, prefixName, "drive_c", "users", "*", "AppData", "Local", "nevr", "echovr", "logs", "*.jsonl"))
	if len(mains) == 0 {
		return failf("the copy holds no main log under the nevr root's logs folder")
	}
	for _, m := range mains {
		info, err := os.Stat(m)
		if err != nil {
			return failf("reading %s: %v", m, err)
		}
		if err := copyFile(m, filepath.Join(out, filepath.Base(m)), info.Mode().Perm()); err != nil {
			return failf("copying %s out: %v", m, err)
		}
	}
	if err := copyRedirectedEvidence(game, out); err != nil {
		return err
	}
	r14 := filepath.Join(game, "_local", "r14logs")
	if st, err := os.Stat(r14); err == nil && st.IsDir() {
		if err := copyTree(r14, filepath.Join(out, "r14logs"), nil, nil); err != nil {
			return failf("copying r14logs out: %v", err)
		}
	}
	return nil
}

// copyGameFolderCrashes copies out the crash folders the game writes in its own folder when the redirect is not installed:
// <install>\_temp\crashes, and bin\win10\_temp\crashes relative to the game's working directory (game_folder_redirect_rules.h).
// The launcher runs the game in bin\win10, so the second one is there.
func copyGameFolderCrashes(game, out string) error {
	for _, tree := range []struct{ rel, name string }{
		{filepath.Join("_temp", "crashes"), "install_temp_crashes"},
		{filepath.Join("bin", "win10", "_temp", "crashes"), "bin_temp_crashes"},
	} {
		src := filepath.Join(game, tree.rel)
		st, err := os.Stat(src)
		if os.IsNotExist(err) {
			continue
		}
		if err != nil {
			return failf("reading %s: %v", src, err)
		}
		if !st.IsDir() {
			continue
		}
		if err := copyTree(src, filepath.Join(out, tree.name), nil, nil); err != nil {
			return failf("copying %s out: %v", src, err)
		}
	}
	return nil
}

// copyUpdateMarker copies out the self-update's crash marker and its pending and state files from the nEVR root's update
// folder (src/core/update/names.h: kUpdateDir, kCrashedFile, kPendingJson, kStateJson). The staging and previous folders hold
// whole game binaries and are not copied.
func copyUpdateMarker(root, out string) error {
	for _, name := range []string{"crashed", "pending.json", "state.json"} {
		src := filepath.Join(root, "update", name)
		info, err := os.Lstat(src)
		if os.IsNotExist(err) {
			continue
		}
		if err != nil {
			return failf("reading %s: %v", src, err)
		}
		if !info.Mode().IsRegular() {
			continue
		}
		dst := filepath.Join(out, "update")
		if err := os.MkdirAll(dst, dirMode); err != nil {
			return failf("making %s: %v", dst, err)
		}
		if err := copyFile(src, filepath.Join(dst, name), info.Mode().Perm()); err != nil {
			return failf("copying %s out: %v", src, err)
		}
	}
	return nil
}

// copyRedirectedEvidence copies out what the game and the runtime write under the nEVR root of the copy: the crash reports
// (CrashesDir), the game's crash folder under its _temp (the game's _temp|crashes), and its r14 logs under its _local, which the
// redirect moves there (game_folder_redirect_rules.h). The game's other _local and _temp files are settings and scratch, and
// are not copied.
func copyRedirectedEvidence(game, out string) error {
	if err := copyGameFolderCrashes(game, out); err != nil {
		return err
	}
	roots, _ := filepath.Glob(filepath.Join(game, prefixName, "drive_c", "users", "*", "AppData", "Local", "nevr", "echovr"))
	for _, root := range roots {
		if err := copyUpdateMarker(root, out); err != nil {
			return err
		}
		for _, tree := range []struct{ rel, name string }{
			{"crashes", "crashes"},
			{filepath.Join("game", "_temp", "crashes"), "game_temp_crashes"},
			{filepath.Join("game", "_local", "r14logs"), "game_local_r14logs"},
		} {
			src := filepath.Join(root, tree.rel)
			st, err := os.Stat(src)
			if os.IsNotExist(err) {
				continue
			}
			if err != nil {
				return failf("reading %s: %v", src, err)
			}
			if !st.IsDir() {
				continue
			}
			if err := copyTree(src, filepath.Join(out, tree.name), nil, nil); err != nil {
				return failf("copying %s out: %v", src, err)
			}
		}
	}
	return nil
}

// 7. Sign-in out: the per-run store copied back over the saved sign-in, compared byte for byte, and the per-run file removed. A
// failed write-back keeps the per-run file and names it.
func (r *run) signInOut() error {
	per := r.cfg.perRunSignIn()
	fail := func(format string, a ...any) error {
		r.res.SignInKept = per
		return failf(format+"; the per-run file %s is kept for a person", append(a, per)...)
	}
	// The game refreshes the token by renaming its temp file over the launcher's link (src/core/credential_write.h), which leaves a
	// regular file where the link was: that file is the newest token, and the per-run file is older. The per-run store takes it
	// first, so a write-back that fails below leaves the newest token where the run keeps the file for a person.
	if game, ok := r.gameWrittenSignIn(); ok {
		// A rename within the run's directory replaces the per-run file in one step: there is no moment when neither copy exists.
		// When it cannot be made, the game's file stays in the copy, and the end step keeps the copy (see end).
		if err := os.Rename(game, per); err != nil {
			r.res.SignInKept = game // the refreshed token stays in the copy, which the end step keeps (see end)
			return failf("moving the game's refreshed sign-in into the per-run store: %v; the refreshed sign-in stays in the copy at %s", err, game)
		}
		if err := os.Chmod(per, signInMode); err != nil {
			return fail("giving the per-run store the sign-in mode: %v", err)
		}
	}
	data, err := os.ReadFile(per)
	if err != nil {
		return fail("reading the per-run sign-in: %v", err)
	}
	if len(data) == 0 {
		return fail("the per-run sign-in is empty, so it is not written over the saved one")
	}
	tmp := r.cfg.SavedSignIn + ".new"
	if err := writeExclusive(tmp, data); err != nil {
		return fail("writing the sign-in back to %s failed (a file that stands there, whoever made it, is left for a person to remove): %v", tmp, err)
	}
	// Written owner-only, then given the mode the saved file had (the owner's secrets file is group-shared), so the bytes are never
	// readable by more than the saved file allows.
	if err := os.Chmod(tmp, r.savedMode); err != nil {
		os.Remove(tmp)
		return fail("giving %s the saved sign-in's mode %o: %v", tmp, r.savedMode, err)
	}
	if info, err := os.Lstat(tmp); err != nil || info.Mode().Perm() != r.savedMode {
		os.Remove(tmp)
		return fail("%s does not have the saved sign-in's mode %o (%v)", tmp, r.savedMode, err)
	}
	if err := os.Rename(tmp, r.cfg.SavedSignIn); err != nil {
		os.Remove(tmp)
		return fail("replacing the saved sign-in: %v", err)
	}
	back, err := r.cfg.readFile()(r.cfg.SavedSignIn)
	if err != nil || !bytes.Equal(back, data) {
		return fail("the saved sign-in differs from the per-run file after the write-back (read error: %v)", err)
	}
	if err := os.Remove(per); err != nil {
		return failf("removing the per-run sign-in %s: %v", per, err)
	}
	return nil
}

// gameWrittenSignIn is the nEVR root's .credentials.json in the copy when the game has replaced the launcher's link with a regular
// file of its own. The prefix's sign-ins are moved out before the run (makeSafe), so a regular file there was written during the
// run. A link, or no file, leaves the per-run store as the one that holds the token.
func (r *run) gameWrittenSignIn() (string, bool) {
	roots, _ := filepath.Glob(filepath.Join(r.cfg.CopyRoot(), gameDirName, prefixName, "drive_c", "users", "*", "AppData", "Local", "nevr", "echovr"))
	for _, root := range roots {
		p := filepath.Join(root, signInFileName)
		if info, err := os.Lstat(p); err == nil && info.Mode().IsRegular() {
			return p, true
		}
	}
	return "", false
}

// writeExclusive makes a new file at mode 0600 and writes data to it; it fails when the path already exists.
func writeExclusive(path string, data []byte) error {
	out, err := os.OpenFile(path, os.O_WRONLY|os.O_CREATE|os.O_EXCL, signInMode)
	if err != nil {
		return err
	}
	if _, err := out.Write(data); err != nil {
		out.Close()
		return err
	}
	return out.Close()
}

// 8. End: the run's copy of the game is removed, whatever the verdict, once the record step has copied its evidence out. Then
// result.json and the launcher's log are outside the copy. -keep-game keeps the copy; so does a copy whose record or stop step failed,
// or that still holds a game-written sign-in (the rename of a refreshed sign-in did not happen). A stop step that failed keeps it
// because a game may still run in it. What was removed, and its bytes, is in the result and in one end record.
func (r *run) end() error {
	root := r.cfg.CopyRoot()
	if _, err := os.Lstat(root); os.IsNotExist(err) {
		return nil // the run ended before it made a copy
	}
	if r.cfg.KeepGame {
		r.res.GameKept = "kept: -keep-game"
		return nil
	}
	if r.stepFailed(recordStepName) {
		r.res.GameKept = "kept: the record step failed, so the game's logs may exist only in the copy"
		return nil
	}
	if r.stepFailed(stopStepName) {
		r.res.GameKept = "kept: the stop step failed, so a game may still run in the copy"
		return nil
	}
	// A refreshed sign-in the game wrote into the copy, and the sign-in out could not move into the per-run store, is the newest token:
	// the copy stays while it is there.
	if _, ok := r.gameWrittenSignIn(); ok {
		r.res.GameKept = "kept: the game's refreshed sign-in is still in the copy, so the copy holds the newest token"
		return nil
	}
	size, err := treeBytes(root)
	if err != nil {
		return failf("measuring the run's copy of the game: %v", err)
	}
	if err := os.RemoveAll(root); err != nil {
		return failf("removing the run's copy of the game: %v", err)
	}
	r.res.Removed = &Removal{Path: root, Bytes: size}
	r.emit(Event{Step: "end", Phase: PhaseEnd, Detail: fmt.Sprintf("removed the run's copy of the game %s: %d bytes", root, size)})
	return nil
}

// stepFailed reports whether the named step ran and failed.
func (r *run) stepFailed(name string) bool {
	for _, s := range r.res.Steps {
		if s.Name == name && s.Error != "" {
			return true
		}
	}
	return false
}

// treeBytes is the bytes the regular files under root hold. A link is never followed and counts for nothing.
func treeBytes(root string) (int64, error) {
	var total int64
	err := filepath.WalkDir(root, func(p string, d fs.DirEntry, err error) error {
		if err != nil {
			return err
		}
		if d.Type().IsRegular() {
			info, err := d.Info()
			if err != nil {
				return err
			}
			total += info.Size()
		}
		return nil
	})
	return total, err
}
