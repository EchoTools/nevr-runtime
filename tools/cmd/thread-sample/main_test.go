package main

import (
	"bytes"
	"os"
	"path/filepath"
	"strings"
	"testing"
	"time"

	"github.com/EchoTools/nevr-runtime/tools/internal/testkit"
)

const (
	statLine         = "7 (Game Thread) R 1 7 7 0 -1 0 0 0 0 0 200 100 0 0 20 0 3 0 500 1 1 0 0 0 0 0 0 0 0 0 0 0 0 0 17 5 0 0 0 0 0 0 0 0 0 0 0 0 0"
	dirPerm          = 0o755
	step             = "5ms"
	waitBudget       = 5 * time.Second // a wait that is not met fails the test with what it waited for, well inside the package timeout
	samplesBeforeEnd = 2               // the process ends after this many thread_cpu records, so a repeated thread_new would show
)

func env(t *testing.T) func(string) string {
	m := map[string]string{"USER": "t", "XDG_STATE_HOME": t.TempDir(), "HOME": t.TempDir()}
	return func(k string) string { return m[k] }
}

// within is t with the wait budget of these tests (testkit.WaitFor fails the test, naming what it waited for, when it runs out).
func within(t *testing.T) testkit.T { return testkit.Within(t, waitBudget) }

// makeThreads writes a fake /proc/<pid>/task/<tid> for each tid, named "t<tid>".
func makeThreads(t *testing.T, proc, pid string, tids ...string) {
	t.Helper()
	for _, tid := range tids {
		task := filepath.Join(proc, pid, "task", tid)
		if err := os.MkdirAll(task, dirPerm); err != nil {
			t.Fatal(err)
		}
		if err := os.WriteFile(filepath.Join(task, "stat"), []byte(statLine), filePerm); err != nil {
			t.Fatal(err)
		}
		if err := os.WriteFile(filepath.Join(task, "comm"), []byte("t"+tid+"\n"), filePerm); err != nil {
			t.Fatal(err)
		}
	}
}

// sampling runs the tool in the background against pid 42 under proc and returns where its records go and a function that
// waits for it to end and returns its exit code.
func sampling(t *testing.T, proc string) (out string, exit func() int) {
	t.Helper()
	out = filepath.Join(t.TempDir(), "t.jsonl")
	done := make(chan int, 1)
	getenv := env(t)
	go func() {
		done <- run([]string{"--pid", "42", "--out", out, "--proc", proc, "--interval", step}, getenv, &bytes.Buffer{}, &bytes.Buffer{})
	}()
	return out, func() int {
		var code int
		testkit.WaitFor(within(t), "the sampler returns", func() bool {
			select {
			case code = <-done:
				return true
			default:
				return false
			}
		})
		return code
	}
}

// records is the text of the sampler's output file so far.
func records(out string) string {
	b, _ := os.ReadFile(out)
	return string(b)
}

func TestSamplesThreadsThenProcessGone(t *testing.T) {
	t.Parallel()
	proc := t.TempDir()
	makeThreads(t, proc, "42", "7")
	out, exit := sampling(t, proc)
	testkit.WaitFor(within(t), "two samples of the thread", func() bool { return strings.Count(records(out), `"event":"thread_cpu"`) >= samplesBeforeEnd })
	if err := os.RemoveAll(filepath.Join(proc, "42")); err != nil {
		t.Fatal(err)
	}
	if code := exit(); code != 0 {
		t.Fatalf("exit %d", code)
	}
	text := records(out)
	for _, want := range []string{`"event":"thread_new"`, `"comm":"t7"`, `"tid":7`, `"cpu_s":3`, `"cpu":5`, `"event":"thread_cpu"`, `"event":"thread_gone"`, `"event":"process_gone"`} {
		if !strings.Contains(text, want) {
			t.Errorf("missing %s in:\n%s", want, text)
		}
	}
	if n := strings.Count(text, `"event":"thread_new"`); n != 1 {
		t.Errorf("thread_new written %d times, want once per thread", n)
	}
}

func TestUsage(t *testing.T) {
	t.Parallel()
	outFile := filepath.Join(t.TempDir(), "x")
	for _, args := range [][]string{{"--pid", "0", "--out", outFile}, {"--pid", "5"}, {"--pid", "5", "--out", outFile, "--interval", "0s"}} {
		if code := run(args, env(t), &bytes.Buffer{}, &bytes.Buffer{}); code != exitUsage {
			t.Errorf("%v: exit %d, want %d", args, code, exitUsage)
		}
	}
}

func TestAThreadThatEndsIsReportedWhileTheProcessLives(t *testing.T) {
	t.Parallel()
	proc := t.TempDir()
	const second = "8"
	makeThreads(t, proc, "42", "7", second)
	out, exit := sampling(t, proc)
	testkit.WaitFor(within(t), "both threads seen", func() bool { return strings.Contains(records(out), `"tid":8,"ts"`) })
	if err := os.RemoveAll(filepath.Join(proc, "42", "task", second)); err != nil {
		t.Fatal(err)
	}
	testkit.WaitFor(within(t), "the ended thread reported", func() bool { return strings.Contains(records(out), `"event":"thread_gone"`) })
	// Let the thread that stayed be sampled once more before the process ends.
	before := strings.Count(records(out), `"event":"thread_cpu"`)
	testkit.WaitFor(within(t), "another sample", func() bool { return strings.Count(records(out), `"event":"thread_cpu"`) > before })
	if err := os.RemoveAll(filepath.Join(proc, "42")); err != nil {
		t.Fatal(err)
	}
	if code := exit(); code != 0 {
		t.Fatalf("exit %d", code)
	}
	text := records(out)
	gone, processGone := strings.Index(text, `"event":"thread_gone"`), strings.Index(text, `"event":"process_gone"`)
	if gone < 0 || processGone < 0 || gone > processGone {
		t.Fatalf("thread_gone must come while the process lives, before process_gone:\n%s", text)
	}
	if !strings.Contains(text[gone:processGone], `"tid":8`) {
		t.Errorf("the thread that ended was not the one reported:\n%s", text[gone:processGone])
	}
	sampledAfter := false
	for _, line := range strings.Split(text[gone:processGone], "\n") {
		if strings.Contains(line, `"event":"thread_cpu"`) && strings.Contains(line, `"tid":7`) {
			sampledAfter = true
		}
	}
	if !sampledAfter {
		t.Errorf("the thread that stayed was not sampled after the other ended:\n%s", text[gone:processGone])
	}
}
