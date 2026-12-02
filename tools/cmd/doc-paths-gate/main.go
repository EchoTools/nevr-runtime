// Command doc-paths-gate decides whether the doc-paths gate in merge-fold passes, given the verifier's exit code and its output.
//
//	doc-paths-gate -rc <verifier exit code> -in <verifier output file> -waiver tools/doc-paths-waiver.txt
//
// The verifier (tools/verify_doc_paths.py) exits 1 for any claimed path that does not resolve. The gate passes a nonzero
// verifier exit only when every "doc-paths: FAIL" line in the output is named, exactly, in the waiver file. It prints the
// waived lines and their count, and the stale waivers (named lines that no longer fail), which never block. A new FAIL
// line, an unlisted pre-existing one, or a nonzero exit with no FAIL line is red. There is no flag that skips the check.
//
// Waiver file: one line per waived FAIL line, three tab-separated fields: the FAIL line's key (the text before " — "; a whole
// line is accepted too and is keyed the same way), the owner (a seat name) and the end condition. A line starting with # and a blank line are skipped. A line without all three fields is refused.
//
// Exit codes: 0 the gate passes; 1 red (an unwaived FAIL line or a nonzero exit with no FAIL line); 2 the inputs cannot be
// read or the waiver file is malformed.
package main

import (
	"flag"
	"fmt"
	"os"
	"os/exec"
	"sort"
	"strings"
)

const failPrefix = "doc-paths: FAIL "

// key is a FAIL line's identity: the text before " — ", so a reworded explanation keeps its waiver and a new path does not.
func key(line string) string {
	if i := strings.Index(line, " — "); i >= 0 {
		return line[:i]
	}
	return line
}

// WaiverLine is one named, pre-existing FAIL line with the owner and the end condition that clear it.
type WaiverLine struct {
	Fail, Owner, End string
}

// Result is what the gate found.
type Result struct {
	Fails    int      // FAIL lines in the verifier output
	Waived   []string // FAIL lines named in the waiver file, in output order
	Unwaived []string // FAIL lines the waiver file does not name
	Stale    []string // waiver lines that match no FAIL line in this output
	NoFail   bool     // the verifier exited nonzero but printed no FAIL line
	Crashed  bool     // the output holds a Python traceback: the verifier stopped before it checked every document
	Unclosed bool     // the verifier exited nonzero but printed none of its closing summary lines
	rc       int
}

// closingSummaries are the lines the verifier prints last, one per failure category it found (tools/verify_doc_paths.py).
var closingSummaries = []string{
	"claimed path(s) do not exist",
	"bare filename(s) name nothing in the tree",
	"line citation(s) overrun their file",
	"historical citation(s) do not",
}

// OK reports whether the gate passes.
func (r Result) OK() bool {
	if r.rc == 0 {
		return true
	}
	return !r.NoFail && !r.Crashed && !r.Unclosed && len(r.Unwaived) == 0
}

// ParseWaiver reads the waiver file's text.
func ParseWaiver(text string) ([]WaiverLine, error) {
	var out []WaiverLine
	for n, raw := range strings.Split(text, "\n") {
		line := strings.TrimRight(raw, "\r")
		if strings.TrimSpace(line) == "" || strings.HasPrefix(line, "#") {
			continue
		}
		f := strings.Split(line, "\t")
		if len(f) != 3 || strings.TrimSpace(f[0]) == "" || strings.TrimSpace(f[1]) == "" || strings.TrimSpace(f[2]) == "" {
			return nil, fmt.Errorf("waiver line %d: want three tab-separated fields (the exact FAIL line, the owner, the end condition), each non-empty", n+1)
		}
		out = append(out, WaiverLine{Fail: key(strings.TrimSpace(f[0])), Owner: f[1], End: f[2]})
	}
	return out, nil
}

// Check applies the rules to one verifier exit code and its output.
func Check(report string, rc int, waiver []WaiverLine) Result {
	res := Result{rc: rc}
	named := map[string]bool{}
	for _, w := range waiver {
		named[w.Fail] = true
	}
	seen := map[string]bool{}
	for _, line := range strings.Split(report, "\n") {
		if !strings.HasPrefix(line, failPrefix) {
			continue
		}
		res.Fails++
		k := key(line)
		seen[k] = true
		if named[k] {
			res.Waived = append(res.Waived, line)
		} else {
			res.Unwaived = append(res.Unwaived, line)
		}
	}
	res.NoFail = rc != 0 && res.Fails == 0
	res.Crashed = strings.Contains(report, "Traceback (most recent call last)")
	res.Unclosed = rc != 0 && !hasClosingSummary(report)
	for _, w := range waiver {
		if !seen[w.Fail] {
			res.Stale = append(res.Stale, w.Fail)
		}
	}
	sort.Strings(res.Stale)
	return res
}

// Verifier runs the verifier and returns its combined output and exit code.
type Verifier func() (string, int)

// RunGate runs the verifier and applies the gate to its output: the one decision the verify recipe and the fold share.
func RunGate(run Verifier, waiver []WaiverLine) Result {
	out, rc := run()
	return Check(out, rc, waiver)
}

// runPython runs tools/verify_doc_paths.py from the current directory (the repository root), capturing its output.
func runPython() (string, int) {
	cmd := exec.Command("python3", "tools/verify_doc_paths.py")
	b, err := cmd.CombinedOutput()
	if err == nil {
		return string(b), 0
	}
	if ee, ok := err.(*exec.ExitError); ok {
		return string(b), ee.ExitCode()
	}
	return string(b) + err.Error(), 2
}

// hasClosingSummary reports whether the verifier's closing summary is in its output.
func hasClosingSummary(report string) bool {
	for _, line := range strings.Split(report, "\n") {
		if !strings.HasPrefix(line, "doc-paths: ") {
			continue
		}
		for _, s := range closingSummaries {
			if strings.Contains(line, s) {
				return true
			}
		}
	}
	return false
}

func main() {
	rc := flag.Int("rc", -1, "the verifier's exit code (with -in)")
	in := flag.String("in", "", "the verifier's output file (with -rc)")
	run := flag.Bool("run", false, "run tools/verify_doc_paths.py here and gate its output (the verify recipe's form)")
	waiverPath := flag.String("waiver", "", "the waiver file")
	flag.Parse()
	if *waiverPath == "" || (!*run && (*rc < 0 || *in == "")) {
		fmt.Fprintln(os.Stderr, "doc-paths-gate: -waiver is required, and either -run or both -rc and -in")
		os.Exit(2)
	}
	wtext, err := os.ReadFile(*waiverPath)
	if err != nil {
		fmt.Fprintf(os.Stderr, "doc-paths-gate: cannot read %s: %v\n", *waiverPath, err)
		os.Exit(2)
	}
	waiver, err := ParseWaiver(string(wtext))
	if err != nil {
		fmt.Fprintf(os.Stderr, "doc-paths-gate: %s: %v\n", *waiverPath, err)
		os.Exit(2)
	}
	var res Result
	var report string
	if *run {
		report, *rc = runPython()
		res = RunGate(func() (string, int) { return report, *rc }, waiver)
	} else {
		b, err := os.ReadFile(*in)
		if err != nil {
			fmt.Fprintf(os.Stderr, "doc-paths-gate: cannot read %s: %v\n", *in, err)
			os.Exit(2)
		}
		report = string(b)
		res = Check(report, *rc, waiver)
	}
	if *rc == 0 {
		fmt.Println("doc-paths-gate: PASS (the verifier exited 0)")
		return
	}
	fmt.Printf("doc-paths-gate: %d FAIL line(s): %d waived, %d unwaived\n", res.Fails, len(res.Waived), len(res.Unwaived))
	for _, l := range res.Waived {
		fmt.Println("  WAIVED  " + l)
	}
	for _, l := range res.Stale {
		fmt.Println("  STALE   (waiver names a line that no longer fails; delete it) " + l)
	}
	if res.NoFail {
		fmt.Println("doc-paths-gate: RED: the verifier exited nonzero but printed no FAIL line; nothing can be waived")
		os.Exit(1)
	}
	if res.Crashed {
		fmt.Println("doc-paths-gate: RED: the verifier crashed (a Python traceback); the documents after the crash were not checked")
		os.Exit(1)
	}
	if res.Unclosed {
		fmt.Println("doc-paths-gate: RED: the verifier exited nonzero without its closing summary; its run is not complete")
		os.Exit(1)
	}
	for _, l := range res.Unwaived {
		fmt.Println("  UNWAIVED " + l)
	}
	if !res.OK() {
		fmt.Println("doc-paths-gate: RED: name each unwaived line in the waiver file, with an owner and an end condition, or fix the citation")
		os.Exit(1)
	}
	fmt.Println("doc-paths-gate: PASS (every FAIL line is waived)")
}
