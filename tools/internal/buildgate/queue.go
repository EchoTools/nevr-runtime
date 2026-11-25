package buildgate

import (
	"fmt"
	"io"
	"path/filepath"
	"sort"
	"strings"
	"time"
)

const (
	// QueueDir is the directory of the waiters' tickets, under PoolDir.
	QueueDir = "queue"
	// TicketPrefix is the name of a ticket before its arrival time.
	TicketPrefix = "ticket."
	// ticketNanosDigits is the width of the arrival time in a ticket's name: 20 digits hold any int64 of nanoseconds, so names
	// sort as the times do.
	ticketNanosDigits = 20
)

// TicketName is the name of the ticket of the gate with this pid that began waiting at the given time. Names sort in arrival order;
// two gates that began in the same nanosecond are told apart by pid (as text), so exactly one of them is first.
func TicketName(at time.Time, pid int) string {
	return fmt.Sprintf("%s%0*d-%d", TicketPrefix, ticketNanosDigits, at.UnixNano(), pid)
}

// AheadOf is the tickets among names that arrived before mine, oldest first. A name that is not a ticket is ignored.
func AheadOf(names []string, mine string) []string {
	var ahead []string
	for _, n := range names {
		if strings.HasPrefix(n, TicketPrefix) && n < mine {
			ahead = append(ahead, n)
		}
	}
	sort.Strings(ahead)
	return ahead
}

// queue is a waiting gate's place in line: a ticket file it holds a lock on for as long as it waits. A gate that is killed (or
// dies any other way) loses its lock with its process, so a ticket nobody holds is a dead waiter's and is removed by whoever finds it.
type queue struct {
	h    Host
	dir  string
	name string
	lock Lock
}

// joinQueue takes a ticket stamped with the time now. It returns nil when the queue cannot be kept (the directory cannot be made):
// nothing blocks on a broken queue, so a nil queue is always first.
func joinQueue(h Host, workRoot string, stderr io.Writer) *queue {
	q := &queue{h: h, dir: filepath.Join(workRoot, PoolDir, QueueDir), name: TicketName(h.Now(), h.Pid())}
	if !q.hold() {
		fmt.Fprintf(stderr, "%s: WARN cannot keep a place in the queue at %s: starting without one\n", Tool, q.dir)
		return nil
	}
	return q
}

func (q *queue) path() string { return filepath.Join(q.dir, q.name) }

// hold makes the ticket file and locks it; it is false when that failed.
func (q *queue) hold() bool {
	if q.lock != nil {
		q.lock.Release() // the old file is gone: its lock must not outlive it
		q.lock = nil
	}
	lock, err := q.h.TryLock(q.path())
	if err != nil || lock == nil {
		return false
	}
	q.lock = lock
	return true
}

// First says whether no live waiter arrived before this one. It removes the tickets of the dead on the way, and puts this gate's own
// ticket back under the same name when a racing check took it away (a ticket is found before its owner's lock is, for an instant).
func (q *queue) First() bool {
	if q == nil {
		return true
	}
	names, err := q.h.ListDir(q.dir)
	if err != nil {
		return true
	}
	mine := false
	for _, n := range names {
		mine = mine || n == q.name
	}
	if !mine {
		q.hold()
	}
	for _, n := range AheadOf(names, q.name) {
		if q.live(filepath.Join(q.dir, n)) {
			return false
		}
	}
	return true
}

// live says whether the ticket at path is held by a gate that is still waiting; a ticket nobody holds is removed.
func (q *queue) live(path string) bool {
	lock, err := q.h.TryLock(path)
	if err != nil {
		return false // cannot tell: never block on it
	}
	if lock == nil {
		return true
	}
	lock.Release()
	_ = q.h.Remove(path)
	return false
}

// Leave gives up the place: the lock goes and the file is removed.
func (q *queue) Leave() {
	if q == nil {
		return
	}
	if q.lock != nil {
		q.lock.Release()
		q.lock = nil
	}
	_ = q.h.Remove(q.path())
}
