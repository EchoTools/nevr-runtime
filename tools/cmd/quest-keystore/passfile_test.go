package main

import (
	"fmt"
	"os"
	"path/filepath"
	"strings"
	"testing"
)

const (
	strictReadOnlyMode = 0o400
	ownerModeBits      = 0o600
	otherUIDOffset     = 1
	passFileMarker     = "copy.txt"
	passFileNewline    = "\n"
	recordFields       = 2
	// The modes a passphrase file must not have: each group or other bit, alone and with the others.
	modeGroupRead     = 0o640
	modeOtherRead     = 0o604
	modeGroupWrite    = 0o620
	modeGroupExec     = 0o610
	modeOtherWrite    = 0o602
	modeOtherExec     = 0o601
	modeWorldReadable = 0o644
	modeGroupWriteAll = 0o660
)

// writePassFile writes the passphrase file beside the fixture's keystore, with mode, and returns its path. The mode is set
// after the write, so the process umask cannot change it.
func writePassFile(t *testing.T, f *fixture, pass string, mode os.FileMode) string {
	t.Helper()
	path := f.keystore + passFileSuffix
	if err := os.WriteFile(path, []byte(pass+passFileNewline), ownerModeBits); err != nil {
		t.Fatal(err)
	}
	if err := os.Chmod(path, mode); err != nil {
		t.Fatal(err)
	}
	return path
}

// TestPassFileRefusesAnyGroupOrOtherBit: a passphrase file with any group or other permission bit is refused, and the refusal names
// the file and its mode.
func TestPassFileRefusesAnyGroupOrOtherBit(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	for _, mode := range []os.FileMode{modeGroupRead, modeOtherRead, modeWorldReadable, modeGroupWriteAll, modeGroupWrite, modeGroupExec, modeOtherWrite, modeOtherExec} {
		path := writePassFile(t, f, passphrase, mode)
		err := checkPassFile(path, os.Getuid())
		if err == nil {
			t.Fatalf("mode %04o: a passphrase file with a group or other permission bit was accepted", int(mode))
		}
		if !strings.Contains(err.Error(), fmt.Sprintf("%04o", int(mode))) || !strings.Contains(err.Error(), "must be 0600 or stricter") {
			t.Errorf("mode %04o: refusal %q does not name the mode and the rule", int(mode), err)
		}
	}
}

// TestPassFileAcceptsOwnerOnlyModes: 0600 and 0400 are the modes the rule allows.
func TestPassFileAcceptsOwnerOnlyModes(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	for _, mode := range []os.FileMode{ownerModeBits, strictReadOnlyMode} {
		path := writePassFile(t, f, passphrase, mode)
		if err := checkPassFile(path, os.Getuid()); err != nil {
			t.Errorf("mode %04o refused: %v", int(mode), err)
		}
	}
}

// TestPassFileRefusesALinkAndADirectory: the file is read as itself, never through a link or in place of a directory.
func TestPassFileRefusesALinkAndADirectory(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	target := writePassFile(t, f, passphrase, ownerModeBits)
	link := f.keystore + ".link"
	if err := os.Symlink(target, link); err != nil {
		t.Fatal(err)
	}
	if err := checkPassFile(link, os.Getuid()); err == nil || !strings.Contains(err.Error(), "not a regular file") {
		t.Errorf("a link was accepted as the passphrase file: %v", err)
	}
	dir := f.keystore + passFileSuffix + ".d"
	if err := os.Mkdir(dir, ownerModeBits); err != nil {
		t.Fatal(err)
	}
	if err := checkPassFile(dir, os.Getuid()); err == nil || !strings.Contains(err.Error(), "not a regular file") {
		t.Errorf("a directory was accepted as the passphrase file: %v", err)
	}
}

// TestPassFileRefusesAnotherOwner: the file must belong to the account that signs.
func TestPassFileRefusesAnotherOwner(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	path := writePassFile(t, f, passphrase, ownerModeBits)
	if err := checkPassFile(path, os.Getuid()+otherUIDOffset); err == nil || !strings.Contains(err.Error(), "owned by uid") {
		t.Errorf("a file of another owner was accepted: %v", err)
	}
}

// TestFilePassphraseOpensTheKeystoreWithoutTheVariable: with the file beside the keystore and no variable, the check opens
// the keystore.
func TestFilePassphraseOpensTheKeystoreWithoutTheVariable(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	writePassFile(t, f, passphrase, ownerModeBits)
	r := f.run(without(f.env, envPass), "check")
	if r.code != exitOK {
		t.Fatalf("exit %d, want %d; stderr %q", r.code, exitOK, r.stderr)
	}
}

// TestTheFilePassphraseWinsOverAWrongVariable: the file is the source when it exists, so a wrong variable is not used.
func TestTheFilePassphraseWinsOverAWrongVariable(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	writePassFile(t, f, passphrase, ownerModeBits)
	r := f.run(with(f.env, envPass+"="+wrongPass), "check")
	if r.code != exitOK {
		t.Fatalf("exit %d, want %d; stderr %q", r.code, exitOK, r.stderr)
	}
}

// TestAWrongPassFileStopsBeforeTheCommand: a wrong passphrase in the file is refused, the command does not run, and the
// wrong passphrase is not printed.
func TestAWrongPassFileStopsBeforeTheCommand(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	writePassFile(t, f, wrongPass, ownerModeBits)
	marker := filepath.Join(t.TempDir(), "ran")
	r := f.run(without(f.env, envPass), "with", "bash", "-c", "touch "+marker)
	assertStopped(t, f, r, marker, "cannot be opened with the passphrase file")
	if strings.Contains(r.stdout+r.stderr, wrongPass) {
		t.Error("the wrong passphrase was printed")
	}
}

// TestWithGivesTheCommandAPrivatePassphraseCopy: the command gets a mode-600 copy of the passphrase file under the private
// directory, named in NEVR_QUEST_KS_PASS_FILE, and no passphrase in NEVR_QUEST_KS_PASS; the copy is gone afterwards.
func TestWithGivesTheCommandAPrivatePassphraseCopy(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	writePassFile(t, f, passphrase, ownerModeBits)
	out := filepath.Join(t.TempDir(), passFileMarker)
	// No variable of the command holds the passphrase: not NEVR_QUEST_KS_PASS, and no other.
	script := `test -z "${NEVR_QUEST_KS_PASS:-}" && ! env | grep -qF '` + passphrase + `' && printf '%s %s' "$NEVR_QUEST_KS_PASS_FILE" "$(stat -c %a "$NEVR_QUEST_KS_PASS_FILE")" > ` + out
	r := f.run(without(f.env, envPass), "with", "bash", "-c", script)
	if r.code != exitOK {
		t.Fatalf("exit %d, want %d; stderr %q", r.code, exitOK, r.stderr)
	}
	data, err := os.ReadFile(out)
	if err != nil {
		t.Fatalf("the command did not record its copy: %v (stderr %q)", err, r.stderr)
	}
	fields := strings.Fields(string(data))
	if len(fields) != recordFields {
		t.Fatalf("record %q, want the copy's path and its mode", data)
	}
	if fields[1] != "600" {
		t.Errorf("the copy's mode is %s, want 600", fields[1])
	}
	if _, err := os.Stat(fields[0]); err == nil {
		t.Errorf("the passphrase copy %s is still there after the command", fields[0])
	}
	assertShredded(t, f, fields[0])
}

// TestTheFilePassphraseIsInNoVariableEvenWhenTheVariableIsSet: the file is the source, so the fallback variable the caller
// exports is removed from the command, and no variable of the command holds the passphrase.
func TestTheFilePassphraseIsInNoVariableEvenWhenTheVariableIsSet(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	writePassFile(t, f, passphrase, ownerModeBits)
	marker := filepath.Join(t.TempDir(), "clean")
	script := `! env | grep -qF '` + passphrase + `' && touch ` + marker
	r := f.run(f.env, "with", "bash", "-c", script)
	if r.code != exitOK {
		t.Fatalf("exit %d, want %d: the passphrase is in a variable of the command (stderr %q)", r.code, exitOK, r.stderr)
	}
	if _, err := os.Stat(marker); err != nil {
		t.Errorf("the command did not run clean: %v", err)
	}
}

// TestTheEnvironmentFormDoesNotInheritAFileName: without a passphrase file, a file name the caller left in the environment
// is removed, so the recipe never signs with a stale copy.
func TestTheEnvironmentFormDoesNotInheritAFileName(t *testing.T) {
	t.Parallel()
	f := newFixture(t)
	marker := filepath.Join(t.TempDir(), "clean")
	script := `test -z "${NEVR_QUEST_KS_PASS_FILE:-}" && touch ` + marker
	r := f.run(with(f.env, envKSPassFile+"=/no/such/copy"), "with", "bash", "-c", script)
	if r.code != exitOK {
		t.Fatalf("exit %d, want %d: the command saw a stale passphrase file name (stderr %q)", r.code, exitOK, r.stderr)
	}
	if _, err := os.Stat(marker); err != nil {
		t.Errorf("the command did not run clean: %v", err)
	}
}
