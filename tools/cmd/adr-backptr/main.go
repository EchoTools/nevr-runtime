// Command adr-backptr reports each ADR that amends, supersedes or replaces another ADR which does not name it back.
//
//	adr-backptr [-root dir] [-dir docs/adr]
//
// It reads the ADR files under -root/-dir (internal/adrlinks says which sentences count) and prints one block for each miss:
// the ADR the edge starts from, the ADR it points to, the verb, the sentence it was read from, and why the other end does
// not name it back. The last line is "adr-backptr: <n> misses in <m> edges over <k> ADRs".
//
// The command is report-only: it is wired into no gate and no recipe, and a miss does not change the exit code.
//
// Exit codes: 0 the directory was read (misses or none); 2 a flag is wrong or the directory cannot be read.
package main

import (
	"flag"
	"fmt"
	"io"
	"log/slog"
	"os"

	"github.com/EchoTools/nevr-runtime/tools/internal/adrlinks"
	"github.com/EchoTools/nevr-runtime/tools/internal/runlog"
)

const exitUsage = 2

func main() { os.Exit(run(os.Args[1:], os.Getenv, os.Stdout, os.Stderr)) }

func run(args []string, getenv func(string) string, stdout, stderr io.Writer) int {
	return runlog.Invocation("adr-backptr", args, getenv, stderr, func(log *slog.Logger) int {
		return execute(args, stdout, stderr, log)
	})
}

func execute(args []string, stdout, stderr io.Writer, log *slog.Logger) int {
	fl := flag.NewFlagSet("adr-backptr", flag.ContinueOnError)
	fl.SetOutput(stderr)
	root := fl.String("root", ".", "the checkout that holds the ADR directory")
	dir := fl.String("dir", "docs/adr", "the ADR directory, relative to -root")
	if err := fl.Parse(args); err != nil {
		return exitUsage
	}
	rep, err := adrlinks.Scan(os.DirFS(*root), *dir)
	if err != nil {
		fmt.Fprintf(stderr, "adr-backptr: %v\n", err)
		return exitUsage
	}
	for _, m := range rep.Misses {
		fmt.Fprintf(stdout, "ADR %s %s ADR %s (%s): %s\n    sentence: %s\n", m.From, m.Kind, m.To, m.Where, m.Reason, m.Sentence)
	}
	fmt.Fprintf(stdout, "adr-backptr: %d misses in %d edges over %d ADRs\n", len(rep.Misses), len(rep.Edges), rep.ADRs)
	log.Info("scanned", "adrs", rep.ADRs, "edges", len(rep.Edges), "misses", len(rep.Misses))
	return 0
}
