// Command thread-sample records a running process's threads from /proc, read only (internal/threadsample): one
// `thread_new` record the first time a thread is seen (tid, comm, creation time, first cpu seconds), one `thread_cpu`
// record per thread per interval (cumulative utime+stime seconds, the cpu it last ran on, state) and one `thread_gone`
// record. It writes nothing to the process and attaches nothing. It stops when the process ends or on interrupt.
//
//	thread-sample --pid N --out FILE [--interval 1s]
//
// The first stack frame and a thread's start address are NOT recorded: /proc gives neither without ptrace, which this
// tool does not use. Exit codes: 0 the process ended or interrupt, 1 failed, 2 usage, 74 the tool's own run log failed.
package main

import (
	"context"
	"encoding/json"
	"flag"
	"fmt"
	"io"
	"log/slog"
	"os"
	"os/signal"
	"path/filepath"
	"strconv"
	"strings"
	"time"

	"github.com/EchoTools/nevr-runtime/tools/internal/runlog"
	"github.com/EchoTools/nevr-runtime/tools/internal/threadsample"
)

const (
	tool            = "thread-sample"
	exitFailed      = 1
	exitUsage       = 2
	defaultInterval = time.Second
	filePerm        = 0o644
)

func main() { os.Exit(run(os.Args[1:], os.Getenv, os.Stdout, os.Stderr)) }

func run(args []string, getenv func(string) string, stdout, stderr io.Writer) int {
	return runlog.Invocation(tool, args, getenv, stderr, func(log *slog.Logger) int {
		ctx, stop := signal.NotifyContext(context.Background(), os.Interrupt)
		defer stop()
		return sample(ctx, args, stderr)
	})
}

func sample(ctx context.Context, args []string, stderr io.Writer) int {
	fs := flag.NewFlagSet(tool, flag.ContinueOnError)
	fs.SetOutput(stderr)
	pid := fs.Int("pid", 0, "the process to sample")
	out := fs.String("out", "", "the JSONL file to append to")
	interval := fs.Duration("interval", defaultInterval, "the sampling step")
	proc := fs.String("proc", "/proc", "the proc directory (a test points it elsewhere)")
	if err := fs.Parse(args); err != nil {
		return exitUsage
	}
	if *pid <= 0 || *out == "" || *interval <= 0 {
		fmt.Fprintf(stderr, "%s: --pid and --out are required, and --interval must be above zero\n", tool)
		return exitUsage
	}
	f, err := os.OpenFile(*out, os.O_CREATE|os.O_APPEND|os.O_WRONLY, filePerm)
	if err != nil {
		fmt.Fprintf(stderr, "%s: %v\n", tool, err)
		return exitFailed
	}
	defer f.Close()
	emit := func(event string, fields map[string]any) {
		fields["ts"], fields["event"], fields["pid"] = time.Now().UTC().Format(time.RFC3339Nano), event, *pid
		b, _ := json.Marshal(fields)
		_, _ = f.Write(append(b, '\n'))
	}
	taskDir := filepath.Join(*proc, strconv.Itoa(*pid), "task")
	seen := map[int]bool{}
	tick := time.NewTicker(*interval)
	defer tick.Stop()
	for {
		ents, err := os.ReadDir(taskDir)
		if err != nil {
			for tid := range seen {
				emit("thread_gone", map[string]any{"tid": tid})
			}
			emit("process_gone", map[string]any{"cause": err.Error()})
			return 0
		}
		now := map[int]bool{}
		for _, e := range ents {
			tid, err := strconv.Atoi(e.Name())
			if err != nil {
				continue
			}
			b, err := os.ReadFile(filepath.Join(taskDir, e.Name(), "stat"))
			if err != nil {
				continue // the thread ended between the listing and the read
			}
			st, err := threadsample.ParseStat(string(b))
			if err != nil {
				emit("thread_unreadable", map[string]any{"tid": tid, "error": err.Error()})
				continue
			}
			now[tid] = true
			if !seen[tid] {
				comm, _ := os.ReadFile(filepath.Join(taskDir, e.Name(), "comm"))
				emit("thread_new", map[string]any{"tid": tid, "comm": strings.TrimSpace(string(comm)), "start_s_after_boot": st.StartSeconds(), "cpu_s": st.CPUSeconds(), "cpu": st.CPU})
				seen[tid] = true
			}
			emit("thread_cpu", map[string]any{"tid": tid, "cpu_s": st.CPUSeconds(), "cpu": st.CPU, "state": st.State})
		}
		for tid := range seen {
			if !now[tid] {
				emit("thread_gone", map[string]any{"tid": tid})
				delete(seen, tid)
			}
		}
		select {
		case <-ctx.Done():
			return 0
		case <-tick.C:
		}
	}
}
