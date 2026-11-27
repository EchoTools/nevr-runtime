// Package questrun holds the pure parts of the unattended Quest run (tools/cmd/quest-run, #1202, ADR 0025): what the adb
// output and the logcat lines of a launch mean, and the argument lists of the adb commands. Nothing here runs a process.
//
// Every string below that names a Horizon OS component or a command is taken from a source:
//   - the proximity broadcasts and `am start`: Meta's scriptable testing guide
//     (https://developers.meta.com/horizon/documentation/native/android/ts-scriptable-testing/);
//   - the launch interceptor lines: ADR 0025 ("RequiresControllersLaunchInterceptor", measured on a Quest 2) and
//     docs/audits/2026-11-21-quest-perf-profile.md finding 6 ("Launch is blocked because: ...", measured);
//   - `-e args`: the same audit's finding 6 (the command line of the game is the launch intent's `args` extra).
package questrun

import (
	"errors"
	"fmt"
	"regexp"
	"strings"
)

const (
	// DefaultPackage is the Android package of the game on the headset. The runtime's log and data folders name it too (the sentinel
	// log folders, src/quest/sentinel/sentinel_log.cpp), so a build under another package name would not find its folders.
	DefaultPackage = "com.readyatdawn.r15"
	// ActivityClass is the launch activity's class, written fully qualified in the manifest, so a renamed package keeps it.
	ActivityClass = "com.oculus.gles3jni.MainActivity"
	// ProxClose makes the headset act as worn; ProxRestore gives the sensor back.
	ProxClose   = "com.oculus.vrpowermanager.prox_close"
	ProxRestore = "com.oculus.vrpowermanager.automation_disable"
	// ArgsExtra is the name of the launch intent's string extra the game reads its command line from.
	ArgsExtra = "args"
	// DefaultLobbyPattern is the logcat line that says the client reached the lobby: the game's own NetGame state line.
	DefaultLobbyPattern = `NetGame switching state \(from [^)]*, to lobby\)`
)

// Kind says what a logcat line means for the run.
type Kind string

const (
	// KindNone: the line says nothing about the launch.
	KindNone Kind = ""
	// KindBlockedControllers: Horizon OS refused to start the game because no controller is connected.
	KindBlockedControllers Kind = "blocked_controllers"
	// KindBlockedDialog: the launch is held behind a system dialog; Detail is the reason the OS gives.
	KindBlockedDialog Kind = "blocked_dialog"
	// KindBlockedInterceptor: some other launch interceptor named the game; Detail is the line.
	KindBlockedInterceptor Kind = "blocked_interceptor"
	// KindLobby: the lobby pattern matched.
	KindLobby Kind = "lobby"
)

// Event is one classified logcat line.
type Event struct {
	Kind   Kind
	Detail string
}

// Blocked reports whether the event ends a launch that cannot proceed.
func (e Event) Blocked() bool {
	return e.Kind == KindBlockedControllers || e.Kind == KindBlockedDialog || e.Kind == KindBlockedInterceptor
}

var dialogRe = regexp.MustCompile(`Launch is blocked because: (.*?)\s*$`)

// Activity is the component `am start -n` launches for the package.
func Activity(pkg string) string { return pkg + "/" + ActivityClass }

// Classify says what one logcat line means for the launch of package pkg. The lobby pattern is checked last, so a blocked
// launch is never a lobby.
func Classify(line, pkg string, lobby *regexp.Regexp) Event {
	switch {
	case strings.Contains(line, "RequiresControllersLaunchInterceptor: "+pkg+"/"):
		return Event{KindBlockedControllers, strings.TrimSpace(line)}
	case dialogRe.MatchString(line):
		return Event{KindBlockedDialog, dialogRe.FindStringSubmatch(line)[1]}
	case strings.Contains(line, "LaunchInterceptor") && strings.Contains(line, pkg):
		return Event{KindBlockedInterceptor, strings.TrimSpace(line)}
	case lobby != nil && lobby.MatchString(line):
		return Event{KindLobby, strings.TrimSpace(line)}
	}
	return Event{}
}

// Device is one line of `adb devices`.
type Device struct {
	Serial string
	State  string
}

// ParseDevices reads the output of `adb devices`: the header line is skipped, a line is `<serial>\t<state>`.
func ParseDevices(out string) []Device {
	var devs []Device
	for i, line := range strings.Split(out, "\n") {
		line = strings.TrimSpace(line)
		if i == 0 || line == "" || strings.HasPrefix(line, "*") {
			continue
		}
		f := strings.Fields(line)
		if len(f) < 2 {
			continue
		}
		devs = append(devs, Device{Serial: f[0], State: f[1]})
	}
	return devs
}

// ErrDevice is a device selection that cannot proceed.
var ErrDevice = errors.New("no usable headset")

// PickDevice returns the serial to use: want when it is given and attached in the `device` state, else the only device
// in that state. An unauthorized or offline device is named in the error, because it is the usual reason for none.
func PickDevice(devs []Device, want string) (string, error) {
	var ready []string
	var others []string
	for _, d := range devs {
		if d.State == "device" {
			ready = append(ready, d.Serial)
		} else {
			others = append(others, d.Serial+" ("+d.State+")")
		}
	}
	if want != "" {
		for _, s := range ready {
			if s == want {
				return want, nil
			}
		}
		return "", fmt.Errorf("%w: %s is not attached and ready (ready: %v, other: %v)", ErrDevice, want, ready, others)
	}
	if len(ready) != 1 {
		return "", fmt.Errorf("%w: exactly one headset must be ready, found %d (ready: %v, other: %v)", ErrDevice, len(ready), ready, others)
	}
	return ready[0], nil
}

// ShellQuote quotes s for the Android shell: single quotes, each embedded single quote closed, escaped and reopened.
// `adb shell` joins its arguments with spaces and hands the line to the device's shell, so a value with a space or a
// quote must be quoted once here.
func ShellQuote(s string) string {
	return "'" + strings.ReplaceAll(s, "'", `'\''`) + "'"
}

// StartArgs is the argument list of `adb ... shell am start`: the activity of package pkg, with the command line in the `args`
// extra when it is not empty.
func StartArgs(pkg, gameArgs string) []string {
	a := []string{"shell", "am", "start", "-n", Activity(pkg)}
	if gameArgs != "" {
		a = append(a, "-e", ArgsExtra, ShellQuote(gameArgs))
	}
	return a
}

// BroadcastArgs is the argument list of `adb ... shell am broadcast -a <action>`.
func BroadcastArgs(action string) []string {
	return []string{"shell", "am", "broadcast", "-a", action}
}

// RunLogDirs are the folders the runtime writes a run's log in: below the Android/media files folder, or below the
// Android/data one when the media folder cannot be used (the sentinel_log_dir line says which). They name the game's package
// (DefaultPackage) whatever the build is installed as: src/quest/sentinel/sentinel_log.cpp fixes them.
func RunLogDirs() []string {
	return []string{
		"/sdcard/Android/media/" + DefaultPackage + "/files/nevr/logs",
		"/sdcard/Android/data/" + DefaultPackage + "/files/nevr/logs",
	}
}

var runLogNameRe = regexp.MustCompile(`^nevr-(\d{4}-\d\d-\d\dT\d\d-\d\d-\d\d\.\d{3}|pid[0-9a-f]+)\.jsonl$`)

// pidLogPrefix starts the name the runtime gives a log when it cannot read its process's start time (src/core/run_log_path.h).
const pidLogPrefix = "nevr-pid"

// NewestRunLog picks the newest run log from the output of `ls <folder>`: the names sort by their timestamp. A pid-named log
// carries no time and sorts after every timestamped name, so one is chosen only when the folder holds no timestamped log.
func NewestRunLog(lsOut string) (string, bool) {
	best, bestPid := "", ""
	for _, name := range strings.Fields(lsOut) {
		if !runLogNameRe.MatchString(name) {
			continue
		}
		if strings.HasPrefix(name, pidLogPrefix) {
			if name > bestPid {
				bestPid = name
			}
		} else if name > best {
			best = name
		}
	}
	if best == "" {
		best = bestPid
	}
	return best, best != ""
}
