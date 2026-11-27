// Command quest-keystore holds the Quest APK signing key for one command at a time. tools/quest_keystore.sh is the
// entry a person or a recipe runs: it builds this command and runs it, so the binary is never stale (ADR 0044, rule 7).
//
//	quest-keystore with <command...>   run the command with NEVR_QUEST_KS, NEVR_QUEST_KS_ALIAS and the passphrase set: NEVR_QUEST_KS_PASS_FILE (the file form) or NEVR_QUEST_KS_PASS
//	quest-keystore fingerprint         print the signer's SHA-256 as lower-case hex with no colons, and nothing else on stdout
//	quest-keystore check               exit 0, silently, when NEVR_QUEST_KEYSTORE opens with its passphrase (the file or NEVR_QUEST_KEYSTORE_PASS)
//
// The keystore is the file NEVR_QUEST_KEYSTORE names. Its passphrase is the file beside it, <keystore>.pass, which must be
// mode 0600 or stricter and owned by the signing account (ADR 0053); when that file does not exist, the passphrase is
// NEVR_QUEST_KEYSTORE_PASS, the fallback. The key is never generated here, and the passphrase is never an argument:
// keytool and apksigner read it from the file (-storepass:file, --ks-pass file:) or from the environment (-storepass:env,
// --ks-pass env:). `with` copies the keystore, and the passphrase file when there is one, into mode-600 files in a
// mode-700 directory (on tmpfs when XDG_RUNTIME_DIR is not usable), runs the command, and shreds the copies and removes
// the directory on every exit path, including SIGINT, SIGTERM and SIGHUP, which it passes to the command first.
//
// Exit codes: `with` returns the command's own status, or 128 plus the signal that stopped it; 1 a refusal (the reason
// is printed, and no command runs); 2 a usage error; 126 a command that cannot run; 127 a command that is not found;
// 74 the run log cannot be written (internal/runlog).
//
// The environment is passed as a list, not as a getenv function: a command started by `with` needs all of it (PATH,
// JAVA_HOME and the rest), and a getenv cannot provide that. Every lookup goes through that list, never os.Getenv.
package main

import (
	"errors"
	"fmt"
	"io"
	"io/fs"
	"log/slog"
	"os"
	"os/exec"
	"os/signal"
	"path/filepath"
	"regexp"
	"slices"
	"strings"
	"syscall"

	"github.com/EchoTools/nevr-runtime/tools/internal/runlog"
)

const toolName = "quest-keystore"

// The keystore's alias and the variables it reads and exports. The names are the contract the justfile recipes and
// AGENTS.md name (NEVR_QUEST_KEYSTORE, NEVR_QUEST_KEYSTORE_PASS) and the ones the signing command reads (NEVR_QUEST_KS*).
const (
	alias          = "nevr"
	envKeystore    = "NEVR_QUEST_KEYSTORE"
	envPass        = "NEVR_QUEST_KEYSTORE_PASS"
	envKS          = "NEVR_QUEST_KS"
	envKSAlias     = "NEVR_QUEST_KS_ALIAS"
	envKSPass      = "NEVR_QUEST_KS_PASS"
	envRuntimeDir  = "XDG_RUNTIME_DIR"
	envPath        = "PATH"
	keyFileName    = "quest-signing-keystore.jks"
	keyDirPattern  = "nevr-quest-keystore."
	fallbackDir    = "/dev/shm"
	keyFileMode    = 0o600
	keyDirMode     = 0o700
	exitOK         = 0
	exitRefused    = 1
	exitUsage      = 2
	exitNotRun     = 126
	exitNotFound   = 127
	signalExitBase = 128
	logPrefix      = "[quest-keystore] "
	errPrefix      = "ERROR: "
	keytoolName    = "keytool"
	shredName      = "shred"
	sha256Pattern  = `SHA-?256`
	fieldSeparator = ": "
	accessWrite    = 2 // W_OK in unistd.h
	withMinArgs    = 2 // "with" and at least one word of the command
	execBits       = 0o111
	// The passphrase file beside the keystore (ADR 0053): its name suffix, the name of its private copy, the variable
	// that names the copy for the signing command, and the permission bits a passphrase file must not have.
	passFileSuffix = ".pass"
	passFileName   = "quest-signing-keystore.pass"
	envKSPassFile  = "NEVR_QUEST_KS_PASS_FILE"
	groupOtherBits = 0o077
)

// usageText is what a usage error prints. The entry point is the script, so that is the name it shows.
const usageText = `usage: tools/quest_keystore.sh with <command...>
       tools/quest_keystore.sh fingerprint
       tools/quest_keystore.sh check

environment: NEVR_QUEST_KEYSTORE (path to the keystore file); its passphrase is the file <keystore>.pass (mode 0600 or
stricter, owned by you), or else NEVR_QUEST_KEYSTORE_PASS (the fallback, until the readers of that variable are gone)
`

var sha256Line = regexp.MustCompile(sha256Pattern)

// refusal is a stop with a reason token for the run log. Its message is printed as the ERROR line and never names a
// passphrase or the key's bytes.
type refusal struct{ reason, msg string }

func (r refusal) Error() string { return r.msg }

// main is the one thing below os.Exit: it hands the process's arguments and environment to run.
func main() { os.Exit(run(os.Args[1:], os.Environ(), os.Stdout, os.Stderr)) }

// run is the tool with its run log (internal/runlog): one "invoked" and one "finished" record in
// $XDG_STATE_HOME/nevr-runtime/quest-keystore.jsonl.
func run(args []string, environ []string, stdout, stderr io.Writer) int {
	return runWith(args, environ, stdout, stderr, os.MkdirTemp)
}

// runWith is run with the function that makes the key's directory given, so a test can make it fail.
func runWith(args []string, environ []string, stdout, stderr io.Writer, mkdirTemp func(string, string) (string, error)) int {
	return runlog.Invocation(toolName, args, envLookup(environ), stderr, func(log *slog.Logger) int {
		a := &app{environ: environ, stdout: stdout, stderr: stderr, log: log, mkdirTemp: mkdirTemp}
		return a.main(args)
	})
}

// app is one run: its environment, its streams, its run log and the key's directory maker.
type app struct {
	environ   []string
	stdout    io.Writer
	stderr    io.Writer
	log       *slog.Logger
	mkdirTemp func(string, string) (string, error)
}

func (a *app) getenv(key string) string { return envLookup(a.environ)(key) }

func (a *app) main(args []string) int {
	if len(args) < 1 {
		return a.usage()
	}
	switch args[0] {
	case "with":
		if len(args) < withMinArgs {
			return a.usage()
		}
		return a.with(args[1:])
	case "fingerprint":
		if len(args) != 1 {
			return a.usage()
		}
		return a.fingerprint()
	case "check":
		if len(args) != 1 {
			return a.usage()
		}
		return a.check()
	case "-h", "--help", "help":
		return a.usage()
	default:
		fmt.Fprintf(a.stderr, "%sunknown command: %s\n", errPrefix, args[0])
		return a.usage()
	}
}

func (a *app) usage() int {
	io.WriteString(a.stderr, usageText)
	a.log.Info("usage")
	return exitUsage
}

// fail prints a stop as the ERROR line, logs its reason and returns the refusal's exit code.
func (a *app) fail(err error) int {
	reason := "error"
	var r refusal
	if errors.As(err, &r) {
		reason = r.reason
	}
	fmt.Fprintf(a.stderr, "%s%s\n", errPrefix, err)
	a.log.Error("refused", "reason", reason)
	return exitRefused
}

func (a *app) infof(event, format string, args ...any) {
	fmt.Fprintf(a.stderr, logPrefix+format+"\n", args...)
	a.log.Info(event)
}

// passSource is where the keystore's passphrase comes from: the passphrase file beside the keystore (file, checked), or
// the environment variable (env). Exactly one is set. The file takes precedence when it exists (ADR 0053).
type passSource struct {
	file string
	env  string
}

// inputs returns the keystore path and where its passphrase comes from, or the refusal that names what to set.
func (a *app) inputs() (string, passSource, error) {
	ks := a.getenv(envKeystore)
	if ks == "" {
		return "", passSource{}, refusal{"config", fmt.Sprintf("%s is not set: set it to the path of the Quest signing keystore file (the one persistent key; it is never generated here)", envKeystore)}
	}
	if !readableFile(ks) {
		return "", passSource{}, refusal{"unreadable", fmt.Sprintf("%s=%s is not a readable file", envKeystore, ks)}
	}
	pf := ks + passFileSuffix
	_, err := os.Lstat(pf)
	switch {
	case err == nil:
		if err := checkPassFile(pf, os.Getuid()); err != nil {
			return "", passSource{}, err
		}
		return ks, passSource{file: pf}, nil
	case !errors.Is(err, fs.ErrNotExist):
		return "", passSource{}, refusal{"passfile", fmt.Sprintf("%s cannot be examined: %v", pf, err)}
	}
	pass := a.getenv(envPass)
	if pass == "" {
		return "", passSource{}, refusal{"config", fmt.Sprintf("%s is not set, and there is no passphrase file %s: write the passphrase to that file (mode 0600, owned by you), or set %s (the fallback); it is never an argument", envPass, pf, envPass)}
	}
	return ks, passSource{env: pass}, nil
}

// checkPassFile refuses a passphrase file that is not a regular file, that any group or other account can read, or that
// uid does not own. It never changes the file: a wrong file is named, and the person fixes it.
func checkPassFile(path string, uid int) error {
	info, err := os.Lstat(path)
	if err != nil {
		return refusal{"passfile", fmt.Sprintf("%s cannot be read: %v", path, err)}
	}
	if !info.Mode().IsRegular() {
		return refusal{"passfile", fmt.Sprintf("%s is not a regular file (a link or a directory is refused)", path)}
	}
	if perm := info.Mode().Perm(); perm&groupOtherBits != 0 {
		return refusal{"passfile", fmt.Sprintf("%s has mode %04o: it must be 0600 or stricter, with no group or other permission bits", path, int(perm))}
	}
	st, ok := info.Sys().(*syscall.Stat_t)
	if !ok {
		return refusal{"passfile", fmt.Sprintf("%s: its owner cannot be read, so it is refused", path)}
	}
	if int(st.Uid) != uid {
		return refusal{"passfile", fmt.Sprintf("%s is owned by uid %d, not by the signing account (uid %d)", path, st.Uid, uid)}
	}
	return nil
}

// keytoolPass is the keytool argument that gives the passphrase, and the environment the command needs for it: the file
// form names the file; the environment form names the variable and sets it for the command.
func keytoolPass(src passSource, environ []string) ([]string, []string) {
	if src.file != "" {
		// The file form takes no variable: the passphrase of the file is in no environment the command gets.
		return []string{"-storepass:file", src.file}, dropEnv(environ, envPass, envKSPass)
	}
	return []string{"-storepass:env", envKSPass}, setEnv(environ, envKSPass, src.env)
}

// openCheck opens the keystore at path with the passphrase; a wrong passphrase or a missing alias is the refusal.
func (a *app) openCheck(path string, src passSource) error {
	kt, ok := lookPath(keytoolName, a.getenv(envPath))
	if !ok {
		return refusal{"keytool", "keytool is required to validate the keystore"}
	}
	pass, env := keytoolPass(src, a.environ)
	args := append([]string{keytoolName, "-list", "-keystore", path, "-alias", alias}, pass...)
	cmd := &exec.Cmd{Path: kt, Args: args, Env: env}
	if err := cmd.Run(); err != nil {
		return refusal{"open", fmt.Sprintf("%s cannot be opened with %s (wrong passphrase, or no alias %s)", envKeystore, passSourceName(src), alias)}
	}
	return nil
}

// passSourceName names where the passphrase came from, for a message: the variable, or the file. Never the passphrase.
func passSourceName(src passSource) string {
	if src.file != "" {
		return "the passphrase file " + src.file
	}
	return envPass
}

func (a *app) check() int {
	ks, src, err := a.inputs()
	if err != nil {
		return a.fail(err)
	}
	if err := a.openCheck(ks, src); err != nil {
		return a.fail(err)
	}
	a.infof("keystore_opens", "keystore opens alias=%s", alias)
	return exitOK
}

func (a *app) fingerprint() int {
	key, err := a.materialize()
	defer key.cleanup(a)
	if err != nil {
		return a.fail(err)
	}
	fp, err := a.signerSHA256(key.path, key.source())
	if err != nil || fp == "" {
		return a.fail(refusal{"fingerprint", "could not read a SHA-256 fingerprint from the keystore"})
	}
	fmt.Fprintln(a.stdout, fp)
	return exitOK
}

// signerSHA256 is the first SHA-256 line of keytool's listing, read the way the script read it: the text after the
// first ": ", with its colons and white space removed, in lower case. keytool's standard error is discarded.
func (a *app) signerSHA256(path string, src passSource) (string, error) {
	kt, ok := lookPath(keytoolName, a.getenv(envPath))
	if !ok {
		return "", refusal{"keytool", "keytool is required to validate the keystore"}
	}
	pass, env := keytoolPass(src, a.environ)
	args := append([]string{keytoolName, "-list", "-keystore", path, "-alias", alias}, pass...)
	cmd := &exec.Cmd{Path: kt, Args: args, Env: env}
	out, err := cmd.Output()
	if err != nil {
		return "", err
	}
	for _, line := range strings.Split(string(out), "\n") {
		if !sha256Line.MatchString(line) {
			continue
		}
		value := ""
		if parts := strings.Split(line, fieldSeparator); len(parts) > 1 {
			value = parts[1]
		}
		return strings.ToLower(strings.NewReplacer(":", "", " ", "", "\t", "", "\r", "").Replace(value)), nil
	}
	return "", nil
}

// with runs command with the keystore copy in its environment, and returns its status.
func (a *app) with(command []string) int {
	// The handler is installed before the copy exists, so a signal during the copy still shreds it.
	sigs := make(chan os.Signal, 1)
	signal.Notify(sigs, syscall.SIGINT, syscall.SIGTERM, syscall.SIGHUP)
	defer signal.Stop(sigs)

	key, err := a.materialize()
	defer key.cleanup(a)
	if err != nil {
		return a.fail(err)
	}
	select {
	case sig := <-sigs:
		return a.interrupted(sig)
	default:
	}

	path, ok := lookPath(command[0], a.getenv(envPath))
	if !ok {
		fmt.Fprintf(a.stderr, "%s: command not found\n", command[0])
		a.infof("command_exit", "command exit=%d", exitNotFound)
		return exitNotFound
	}
	cmd := &exec.Cmd{
		Path:   path,
		Args:   command,
		Env:    key.environment(a.environ),
		Stdout: a.stdout,
		Stderr: a.stderr,
	}
	if err := cmd.Start(); err != nil {
		fmt.Fprintf(a.stderr, "%s: cannot run: %v\n", command[0], err)
		return exitNotRun
	}
	done := make(chan error, 1)
	go func() { done <- cmd.Wait() }()
	select {
	case err := <-done:
		status := exitStatus(err)
		a.infof("command_exit", "command exit=%d", status)
		return status
	case sig := <-sigs:
		// The command is stopped first, so the script does not outlive it; the copy is shredded by cleanup.
		_ = cmd.Process.Signal(syscall.SIGTERM)
		<-done
		return a.interrupted(sig)
	}
}

// interrupted is the status of a run a signal stopped: the signal's conventional code, with the copy already shredded
// by the deferred cleanup.
func (a *app) interrupted(sig os.Signal) int {
	code := signalExitBase
	if s, ok := sig.(syscall.Signal); ok {
		code += int(s)
	}
	a.log.Warn("signal", "signal", sig.String(), "exit", code)
	fmt.Fprintf(a.stderr, "%sstopped by %s: removing the keystore copy\n", logPrefix, sig)
	return code
}

// exitStatus is the status of a command that ended: its exit code, or 128 plus the signal that killed it, the status
// a shell reports for it.
func exitStatus(err error) int {
	if err == nil {
		return exitOK
	}
	var ee *exec.ExitError
	if errors.As(err, &ee) {
		if ws, ok := ee.Sys().(syscall.WaitStatus); ok && ws.Signaled() {
			return signalExitBase + int(ws.Signal())
		}
		return ee.ExitCode()
	}
	return exitRefused
}

// keyCopy is the private copy of the keystore and, in the file form, of its passphrase file. pass is set in the
// environment form; passPath is set in the file form. Both are inside dir, which cleanup removes.
type keyCopy struct {
	dir, path, pass, passPath string
}

// source is the passphrase source the copy's commands use: the private passphrase copy, or the environment value.
func (k *keyCopy) source() passSource {
	if k == nil {
		return passSource{}
	}
	if k.passPath != "" {
		return passSource{file: k.passPath}
	}
	return passSource{env: k.pass}
}

// environment is the command's environment: the caller's, with the NEVR_QUEST_KS* variables set. The file form names
// the private passphrase copy in NEVR_QUEST_KS_PASS_FILE; the environment form sets NEVR_QUEST_KS_PASS.
func (k *keyCopy) environment(environ []string) []string {
	if k == nil {
		return environ
	}
	if k.passPath != "" {
		// The file form: the caller's passphrase variables are removed, so the command holds the passphrase in no variable.
		env := dropEnv(environ, envPass, envKSPass)
		env = setEnv(env, envKS, k.path)
		env = setEnv(env, envKSAlias, alias)
		return setEnv(env, envKSPassFile, k.passPath)
	}
	// The environment form: a caller's file name is removed, so the recipe never reads a stale copy.
	env := dropEnv(environ, envKSPassFile)
	env = setEnv(env, envKS, k.path)
	env = setEnv(env, envKSAlias, alias)
	return setEnv(env, envKSPass, k.pass)
}

// cleanup shreds the copies and removes its directory. It runs on every exit path, as a defer.
func (k *keyCopy) cleanup(a *app) {
	if k == nil || k.dir == "" {
		return
	}
	for _, path := range []string{k.path, k.passPath} {
		if path == "" {
			continue
		}
		if _, err := os.Stat(path); err == nil {
			// shred -u, and a plain remove when shred is not available or fails: no copy of a secret stays.
			if !shred(a, path) {
				_ = os.Remove(path)
			}
		}
	}
	_ = os.RemoveAll(k.dir)
}

// shred overwrites and unlinks path with the shred command; false when it could not do so.
func shred(a *app, path string) bool {
	sh, ok := lookPath(shredName, a.getenv(envPath))
	if !ok {
		return false
	}
	cmd := &exec.Cmd{Path: sh, Args: []string{shredName, "-u", "--", path}, Env: a.environ}
	return cmd.Run() == nil
}

// materialize copies the keystore into a private file and checks the copy opens. The returned copy is never nil, and
// the caller always runs its cleanup, so a failed copy leaves no file behind.
func (a *app) materialize() (*keyCopy, error) {
	ks, src, err := a.inputs()
	if err != nil {
		return &keyCopy{}, err
	}
	base := a.getenv(envRuntimeDir)
	if !writableDir(base) {
		base = fallbackDir
	}
	dir, err := a.mkdirTemp(base, keyDirPattern)
	if err != nil && base != fallbackDir {
		base = fallbackDir
		dir, err = a.mkdirTemp(base, keyDirPattern)
	}
	if err != nil {
		return &keyCopy{}, refusal{"tmpdir", fmt.Sprintf("cannot create a private temporary directory under %s", base)}
	}
	key := &keyCopy{dir: dir, path: filepath.Join(dir, keyFileName), pass: src.env}
	if err := os.Chmod(dir, keyDirMode); err != nil {
		return key, refusal{"tmpdir", fmt.Sprintf("cannot make the private temporary directory %s private", dir)}
	}
	if err := copyFile(ks, key.path); err != nil {
		return key, refusal{"copy", fmt.Sprintf("cannot copy %s into a private file", envKeystore)}
	}
	openSrc := src
	if src.file != "" {
		// The passphrase file is copied as the keystore is: a private mode-600 copy, shredded with the rest.
		key.passPath = filepath.Join(dir, passFileName)
		if err := copyFile(src.file, key.passPath); err != nil {
			return key, refusal{"copy", fmt.Sprintf("cannot copy the passphrase file %s into a private file", src.file)}
		}
		openSrc = passSource{file: key.passPath}
	}
	if err := a.openCheck(key.path, openSrc); err != nil {
		return key, err
	}
	a.infof("keystore_ready", "keystore ready alias=%s", alias)
	return key, nil
}

// copyFile copies src to a new file dst that only its owner can read, created exclusively.
func copyFile(src, dst string) error {
	in, err := os.Open(src)
	if err != nil {
		return err
	}
	defer in.Close()
	out, err := os.OpenFile(dst, os.O_WRONLY|os.O_CREATE|os.O_EXCL, keyFileMode)
	if err != nil {
		return err
	}
	if _, err := io.Copy(out, in); err != nil {
		out.Close()
		return err
	}
	return out.Close()
}

// readableFile reports whether path is a regular file this process can open for reading.
func readableFile(path string) bool {
	info, err := os.Stat(path)
	if err != nil || !info.Mode().IsRegular() {
		return false
	}
	f, err := os.Open(path)
	if err != nil {
		return false
	}
	return f.Close() == nil
}

// writableDir reports whether path names a directory this process can write to.
func writableDir(path string) bool {
	if path == "" {
		return false
	}
	info, err := os.Stat(path)
	if err != nil || !info.IsDir() {
		return false
	}
	return syscall.Access(path, accessWrite) == nil
}

// lookPath finds name on pathEnv (the PATH the caller gave), as a shell does: an empty element is the current
// directory, and a name with a slash is used as it is.
func lookPath(name, pathEnv string) (string, bool) {
	if strings.Contains(name, "/") {
		return name, isExecutable(name)
	}
	for _, dir := range filepath.SplitList(pathEnv) {
		if dir == "" {
			dir = "."
		}
		if p := filepath.Join(dir, name); isExecutable(p) {
			return p, true
		}
	}
	return "", false
}

func isExecutable(path string) bool {
	info, err := os.Stat(path)
	return err == nil && info.Mode().IsRegular() && info.Mode().Perm()&execBits != 0
}

// envLookup reads a variable from an environment list: the last value when a key appears twice, "" when absent.
func envLookup(environ []string) func(string) string {
	return func(key string) string {
		value := ""
		for _, kv := range environ {
			if k, v, ok := strings.Cut(kv, "="); ok && k == key {
				value = v
			}
		}
		return value
	}
}

// dropEnv is environ without the named variables.
func dropEnv(environ []string, keys ...string) []string {
	out := make([]string, 0, len(environ))
	for _, kv := range environ {
		if k, _, ok := strings.Cut(kv, "="); ok && slices.Contains(keys, k) {
			continue
		}
		out = append(out, kv)
	}
	return out
}

// setEnv returns environ with key set to value, the old entries for key removed.
func setEnv(environ []string, key, value string) []string {
	out := make([]string, 0, len(environ)+1)
	for _, kv := range environ {
		if k, _, ok := strings.Cut(kv, "="); !ok || k != key {
			out = append(out, kv)
		}
	}
	return append(out, key+"="+value)
}
