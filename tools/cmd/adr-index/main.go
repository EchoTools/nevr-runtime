// Command adr-index writes docs/adr/INDEX.md from the front matter of every ADR, or checks that it is current.
//
//	adr-index [-root dir] [-dir docs/adr] [-check]
//
// It reads every docs/adr/NNNN-<slug>.md under -root, checks each ADR's `areas` and `summary` keys against the vocabulary
// in tools/internal/adrindex/areas.go (G2) and that every area is named by an ADR (G4), and renders the index
// (internal/adrindex says the format). While a problem stands it prints each one as "adr-index: <where>: <reason>" and
// writes nothing. Without -check it writes <dir>/INDEX.md. With -check it writes nothing and compares the file with the
// generated text (G1): nobody edits INDEX.md by hand, so a file that differs is an ADR or the vocabulary changed without
// the index.
//
// Exit codes: 0 the index was written, or (-check) it is current; 1 a G2 or G4 problem stands, or (-check) the file
// differs from the generated text or is absent; 2 a flag is wrong, or the directory or the file cannot be read or written.
package main

import (
	"flag"
	"fmt"
	"io"
	"log/slog"
	"os"
	"path/filepath"

	"github.com/EchoTools/nevr-runtime/tools/internal/adrindex"
	"github.com/EchoTools/nevr-runtime/tools/internal/runlog"
)

// Exit codes the command documents.
const (
	exitOK      = 0
	exitDiffers = 1
	exitUsage   = 2
)

// indexPerm is the mode of a written index.
const indexPerm = 0o644

// rewriteCommand is the command a stale index names.
const rewriteCommand = "just go-tools && build/go-tools/adr-index"

func main() { os.Exit(run(os.Args[1:], os.Getenv, os.Stdout, os.Stderr)) }

// run is execute with the tool's run log (internal/runlog): a log that cannot be written is a failure, never a run without
// its record.
func run(args []string, getenv func(string) string, stdout, stderr io.Writer) int {
	return runlog.Invocation("adr-index", args, getenv, stderr, func(log *slog.Logger) int {
		return execute(args, stdout, stderr, log)
	})
}

func execute(args []string, stdout, stderr io.Writer, log *slog.Logger) int {
	fl := flag.NewFlagSet("adr-index", flag.ContinueOnError)
	fl.SetOutput(stderr)
	root := fl.String("root", ".", "the checkout that holds the ADR directory")
	dir := fl.String("dir", "docs/adr", "the ADR directory, relative to -root")
	check := fl.Bool("check", false, "write nothing; exit 1 when INDEX.md differs from the generated text")
	if err := fl.Parse(args); err != nil {
		return exitUsage
	}
	fsys := os.DirFS(*root)
	file := filepath.Join(*dir, adrindex.IndexName)
	current, res, err := adrindex.Current(fsys, *dir, adrindex.Areas)
	if err != nil {
		fmt.Fprintf(stderr, "adr-index: %v\n", err)
		return exitUsage
	}
	if len(res.Problems) > 0 {
		for _, p := range res.Problems {
			fmt.Fprintf(stderr, "adr-index: %s: %s\n", p.Where, p.Reason)
		}
		fmt.Fprintf(stderr, "adr-index: %d problem(s) over %d ADRs; nothing written\n", len(res.Problems), res.ADRs)
		log.Warn("refused", "adrs", res.ADRs, "problems", len(res.Problems))
		return exitDiffers
	}
	if *check {
		if !current {
			fmt.Fprintf(stderr, "adr-index: %s differs from the generated text (or is absent); run `%s`\n", file, rewriteCommand)
			log.Warn("stale", "adrs", res.ADRs, "file", file)
			return exitDiffers
		}
		fmt.Fprintf(stdout, "adr-index: %s is current (%d ADRs, %d areas)\n", file, res.ADRs, len(adrindex.Areas))
		log.Info("current", "adrs", res.ADRs, "file", file)
		return exitOK
	}
	if err := os.WriteFile(filepath.Join(*root, file), []byte(res.Text), indexPerm); err != nil {
		fmt.Fprintf(stderr, "adr-index: %v\n", err)
		return exitUsage
	}
	fmt.Fprintf(stdout, "adr-index: wrote %s (%d ADRs, %d areas)\n", file, res.ADRs, len(adrindex.Areas))
	log.Info("written", "adrs", res.ADRs, "file", file)
	return exitOK
}
