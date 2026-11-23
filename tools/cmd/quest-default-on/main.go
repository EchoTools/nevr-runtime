// Command quest-default-on chooses the assets/afk_default_on.txt a Quest APK repack carries, checks the signed result, and
// writes the build's identity (the APK's and the list's sha256, the variant stamp, the commit) beside it.
//
// The list comes from one of two places, chosen by the recipe's default_on argument (no environment variable decides it):
// -keep-source keeps the source APK's own list (the reference build's: kotovr's final-1116 list, TEST switches included,
// the recipe's default), and -list LIST writes the list kept in this repository instead.
//
//	quest-default-on stage -apk SOURCE.apk -list LIST -stage DIR
//	    Refuses unless the list passes afkdefaulton.Problems. When SOURCE.apk holds assets/afk_default_on.txt (the reference
//	    build does; the store APK does not), writes the list's bytes to DIR/assets/afk_default_on.txt for the recipe to zip over
//	    the source's entry. A source without the entry gets nothing staged.
//	quest-default-on check -apk SIGNED.apk -source SOURCE.apk -list LIST
//	    Refuses unless SIGNED.apk holds the entry exactly when SOURCE.apk does, and then with the list's bytes.
//	quest-default-on stage -apk SOURCE.apk -keep-source
//	    Stages nothing: the APK keeps SOURCE.apk's own list, which is printed with its switch count and sha256.
//	quest-default-on check -apk SIGNED.apk -source SOURCE.apk -keep-source
//	    Refuses unless SIGNED.apk holds the entry exactly when SOURCE.apk does, and then with SOURCE.apk's bytes.
//	check ... -identity FILE -variant WORD -commit SHA
//	    After a passing check, writes FILE: one JSON object with the signed APK's and the source APK's sha256, which list it
//	    carries (source, repository or none), the list's sha256 and switch count, the variant stamp and the commit.
//
// Every stage and check is one record in the tool's durable log (internal/runlog).
//
// Exit codes: 0 done; 1 the list or the APK is refused (each reason printed); 2 a flag is wrong or a file cannot be read.
package main

import (
	"archive/zip"
	"bytes"
	"crypto/sha256"
	"encoding/hex"
	"encoding/json"
	"flag"
	"fmt"
	"io"
	"log/slog"
	"os"
	"path/filepath"

	"github.com/EchoTools/nevr-runtime/tools/internal/afkdefaulton"
	"github.com/EchoTools/nevr-runtime/tools/internal/runlog"
)

const (
	exitRefused = 1
	exitUsage   = 2
	dirPerm     = 0o755
	filePerm    = 0o644
	// The identity file's schema: a reader refuses a file whose schema it does not know.
	identitySchema = 1
	listSource     = "source"
	listRepository = "repository"
	listNone       = "none"
)

// identity is the build identity a check writes beside the signed APK.
type identity struct {
	Schema           int    `json:"schema"`
	APK              string `json:"apk"`
	APKSHA256        string `json:"apk_sha256"`
	SourceSHA256     string `json:"source_apk_sha256"`
	SwitchList       string `json:"switch_list"`
	SwitchListSHA256 string `json:"switch_list_sha256"`
	Switches         int    `json:"switches"`
	TestOnlySwitches int    `json:"test_only_switches"`
	Variant          string `json:"variant"`
	Commit           string `json:"commit"`
}

func main() { os.Exit(run(os.Args[1:], os.Getenv, os.Stdout, os.Stderr)) }

func run(args []string, getenv func(string) string, stdout, stderr io.Writer) int {
	return runlog.Invocation("quest-default-on", args, getenv, stderr, func(lg *slog.Logger) int { return executeLogged(args, stdout, stderr, lg) })
}

// execute is executeLogged with no log (the in-process tests).
func execute(args []string, stdout, stderr io.Writer) int {
	return executeLogged(args, stdout, stderr, slog.New(slog.NewTextHandler(io.Discard, nil)))
}

func executeLogged(args []string, stdout, stderr io.Writer, lg *slog.Logger) int {
	if len(args) == 0 || (args[0] != "stage" && args[0] != "check") {
		fmt.Fprintln(stderr, "quest-default-on: the first argument is stage or check")
		return exitUsage
	}
	fl := flag.NewFlagSet("quest-default-on "+args[0], flag.ContinueOnError)
	fl.SetOutput(stderr)
	apk := fl.String("apk", "", "the source APK (stage) or the signed APK (check)")
	source := fl.String("source", "", "check: the APK the signed one was made from")
	list := fl.String("list", "", "the list of switch files")
	stage := fl.String("stage", "", "stage: the directory the entry is written under")
	keep := fl.Bool("keep-source", false, "keep the source APK's own list: stage nothing, and check the signed APK's list against the source's")
	idFile := fl.String("identity", "", "check: write the build identity to this file after a passing check")
	variant := fl.String("variant", "", "check: the variant stamp the APK carries (empty for a plain release)")
	commit := fl.String("commit", "", "check: the commit the APK was built from")
	if err := fl.Parse(args[1:]); err != nil {
		return exitUsage
	}
	if *keep && *list != "" {
		fmt.Fprintln(stderr, "quest-default-on: -keep-source and -list name two lists; give one")
		return exitUsage
	}
	id := idArgs{file: *idFile, variant: *variant, commit: *commit}
	if *idFile != "" && (args[0] != "check" || *commit == "") {
		fmt.Fprintln(stderr, "quest-default-on: -identity is a check flag and needs -commit")
		return exitUsage
	}
	if *keep {
		return keepSource(args[0], *apk, *source, id, stdout, stderr, lg)
	}
	if *apk == "" || *list == "" || (args[0] == "stage" && *stage == "") || (args[0] == "check" && *source == "") {
		fmt.Fprintln(stderr, "quest-default-on: a flag is missing")
		return exitUsage
	}
	listBytes, err := os.ReadFile(*list)
	if err != nil {
		fmt.Fprintf(stderr, "quest-default-on: %v\n", err)
		return exitUsage
	}
	if len(listBytes) > afkdefaulton.MaxBytes {
		fmt.Fprintf(stderr, "quest-default-on: refused: %s is %d bytes; the runtime ignores a list over %d\n", *list, len(listBytes), afkdefaulton.MaxBytes)
		return exitRefused
	}
	names, err := afkdefaulton.Parse(string(listBytes))
	if err != nil {
		fmt.Fprintf(stderr, "quest-default-on: %s: %v\n", *list, err)
		return exitRefused
	}
	if problems := afkdefaulton.Problems(names); len(problems) > 0 {
		for _, p := range problems {
			fmt.Fprintln(stderr, "quest-default-on: refused:", p)
		}
		return exitRefused
	}
	if args[0] == "stage" {
		return doStage(*apk, *stage, listBytes, len(names), stdout, stderr, lg)
	}
	_, sourceHas, err := entryBytes(*source)
	if err != nil {
		fmt.Fprintf(stderr, "quest-default-on: %s: %v\n", *source, err)
		return exitUsage
	}
	carried := listNone
	if sourceHas {
		carried = listRepository
	}
	return compareSigned(*apk, *source, listBytes, sourceHas, carried, "the repository's list", id, stdout, stderr, lg)
}

type idArgs struct{ file, variant, commit string }

func sha256Hex(b []byte) string {
	sum := sha256.Sum256(b)
	return hex.EncodeToString(sum[:])
}

func fileSHA256(path string) (string, error) {
	b, err := os.ReadFile(path)
	if err != nil {
		return "", err
	}
	return sha256Hex(b), nil
}

// keepSource is stage and check with -keep-source: the APK carries the source APK's own list, which the TEST rule does not
// refuse (the reference build's own list turns on switches its source marks TEST; whether one of them hangs on this base
// is untested, internal/afkdefaulton).
func keepSource(mode, apk, source string, id idArgs, stdout, stderr io.Writer, lg *slog.Logger) int {
	if apk == "" || (mode == "check" && source == "") {
		fmt.Fprintln(stderr, "quest-default-on: a flag is missing")
		return exitUsage
	}
	if mode == "stage" {
		b, has, err := entryBytes(apk)
		if err != nil {
			fmt.Fprintf(stderr, "quest-default-on: %s: %v\n", apk, err)
			return exitUsage
		}
		if !has {
			fmt.Fprintf(stdout, "quest-default-on: %s holds no %s: nothing kept\n", filepath.Base(apk), afkdefaulton.Entry)
			lg.Info("kept", "list", listNone, "apk", filepath.Base(apk))
			return 0
		}
		names, err := afkdefaulton.Parse(string(b))
		if err != nil {
			fmt.Fprintf(stderr, "quest-default-on: %s's %s: %v\n", filepath.Base(apk), afkdefaulton.Entry, err)
			return exitRefused
		}
		test := len(afkdefaulton.Problems(names))
		fmt.Fprintf(stdout, "quest-default-on: kept %s's own %s (%d switches, %d the reference source marks TEST, sha256 %s)\n",
			filepath.Base(apk), afkdefaulton.Entry, len(names), test, sha256Hex(b))
		lg.Info("kept", "list", listSource, "apk", filepath.Base(apk), "switches", len(names), "test_only_switches", test,
			"switch_list_sha256", sha256Hex(b))
		return 0
	}
	want, sourceHas, err := entryBytes(source)
	if err != nil {
		fmt.Fprintf(stderr, "quest-default-on: %s: %v\n", source, err)
		return exitUsage
	}
	carried := listNone
	if sourceHas {
		carried = listSource
	}
	return compareSigned(apk, source, want, sourceHas, carried, "the source APK's list", id, stdout, stderr, lg)
}

// entryBytes returns the bytes of Entry in an APK, and whether the APK holds it.
func entryBytes(path string) ([]byte, bool, error) {
	r, err := zip.OpenReader(path)
	if err != nil {
		return nil, false, err
	}
	defer r.Close()
	for _, f := range r.File {
		if f.Name != afkdefaulton.Entry {
			continue
		}
		rc, err := f.Open()
		if err != nil {
			return nil, true, err
		}
		defer rc.Close()
		b, err := io.ReadAll(rc)
		return b, true, err
	}
	return nil, false, nil
}

func doStage(apk, stage string, listBytes []byte, count int, stdout, stderr io.Writer, lg *slog.Logger) int {
	_, has, err := entryBytes(apk)
	if err != nil {
		fmt.Fprintf(stderr, "quest-default-on: %s: %v\n", apk, err)
		return exitUsage
	}
	if !has {
		fmt.Fprintf(stdout, "quest-default-on: %s holds no %s: nothing staged\n", filepath.Base(apk), afkdefaulton.Entry)
		lg.Info("staged", "list", listNone, "apk", filepath.Base(apk))
		return 0
	}
	dest := filepath.Join(stage, filepath.FromSlash(afkdefaulton.Entry))
	if err := os.MkdirAll(filepath.Dir(dest), dirPerm); err != nil {
		fmt.Fprintf(stderr, "quest-default-on: %v\n", err)
		return exitUsage
	}
	if err := os.WriteFile(dest, listBytes, filePerm); err != nil {
		fmt.Fprintf(stderr, "quest-default-on: %v\n", err)
		return exitUsage
	}
	fmt.Fprintf(stdout, "quest-default-on: staged %s (%d switches, sha256 %s)\n", afkdefaulton.Entry, count, sha256Hex(listBytes))
	lg.Info("staged", "list", listRepository, "apk", filepath.Base(apk), "switches", count, "switch_list_sha256", sha256Hex(listBytes))
	return 0
}

// compareSigned refuses unless the signed APK holds the entry exactly when the source does, and then with want's bytes; after a
// pass it writes the identity when one was asked for.
func compareSigned(signed, source string, want []byte, sourceHas bool, carried, wantName string, id idArgs, stdout, stderr io.Writer, lg *slog.Logger) int {
	got, signedHas, err := entryBytes(signed)
	if err != nil {
		fmt.Fprintf(stderr, "quest-default-on: %s: %v\n", signed, err)
		return exitUsage
	}
	switch {
	case sourceHas != signedHas:
		fmt.Fprintf(stderr, "quest-default-on: refused: the source APK holds %s: %v, the signed APK: %v\n", afkdefaulton.Entry, sourceHas, signedHas)
		lg.Warn("refused", "reason", "entry_presence", "source_has", sourceHas, "signed_has", signedHas)
		return exitRefused
	case signedHas && !bytes.Equal(got, want):
		fmt.Fprintf(stderr, "quest-default-on: refused: the signed APK's %s is not %s\n", afkdefaulton.Entry, wantName)
		lg.Warn("refused", "reason", "list_differs", "list", carried)
		return exitRefused
	}
	rec := identity{Schema: identitySchema, APK: filepath.Base(signed), SwitchList: carried, Variant: id.variant, Commit: id.commit}
	if signedHas {
		names, err := afkdefaulton.Parse(string(got))
		if err != nil {
			fmt.Fprintf(stderr, "quest-default-on: %s's %s: %v\n", filepath.Base(signed), afkdefaulton.Entry, err)
			return exitRefused
		}
		rec.SwitchListSHA256, rec.Switches, rec.TestOnlySwitches = sha256Hex(got), len(names), len(afkdefaulton.Problems(names))
	}
	if rec.APKSHA256, err = fileSHA256(signed); err != nil {
		fmt.Fprintf(stderr, "quest-default-on: %v\n", err)
		return exitUsage
	}
	if rec.SourceSHA256, err = fileSHA256(source); err != nil {
		fmt.Fprintf(stderr, "quest-default-on: %v\n", err)
		return exitUsage
	}
	lg.Info("checked", "apk", rec.APK, "apk_sha256", rec.APKSHA256, "source_apk_sha256", rec.SourceSHA256, "list", carried,
		"switch_list_sha256", rec.SwitchListSHA256, "switches", rec.Switches, "variant", rec.Variant, "commit", rec.Commit)
	if id.file != "" {
		b, err := json.MarshalIndent(rec, "", "  ")
		if err != nil {
			fmt.Fprintf(stderr, "quest-default-on: %v\n", err)
			return exitUsage
		}
		if err := os.WriteFile(id.file, append(b, '\n'), filePerm); err != nil {
			fmt.Fprintf(stderr, "quest-default-on: %v\n", err)
			return exitUsage
		}
		fmt.Fprintf(stdout, "quest-default-on: identity %s (list %s, sha256 %s)\n", id.file, carried, rec.SwitchListSHA256)
	}
	fmt.Fprintln(stdout, "quest-default-on: OK")
	return 0
}
