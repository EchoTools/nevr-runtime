package questrun

import (
	"errors"
	"reflect"
	"regexp"
	"testing"
)

var lobbyRe = regexp.MustCompile(DefaultLobbyPattern)

func TestClassify(t *testing.T) {
	t.Parallel()
	cases := []struct {
		name string
		line string
		want Event
	}{
		{"controllers", "1700000000.123 I/ActivityLaunchInterceptorController( 900): RequiresControllersLaunchInterceptor: com.readyatdawn.r15/com.oculus.gles3jni.MainActivity", Event{KindBlockedControllers, "1700000000.123 I/ActivityLaunchInterceptorController( 900): RequiresControllersLaunchInterceptor: com.readyatdawn.r15/com.oculus.gles3jni.MainActivity"}},
		{"controllers of another app", "RequiresControllersLaunchInterceptor: com.other.app/.Main", Event{}},
		{"dialog", "I/ActivityTaskManager: Launch is blocked because: a Reprojected OS dialog is currently showing  ", Event{KindBlockedDialog, "a Reprojected OS dialog is currently showing"}},
		{"another interceptor", "LaunchInterceptor: com.readyatdawn.r15 held", Event{KindBlockedInterceptor, "LaunchInterceptor: com.readyatdawn.r15 held"}},
		{"lobby", "[EVR] [NETGAME] NetGame switching state (from logged in, to lobby)", Event{KindLobby, "[EVR] [NETGAME] NetGame switching state (from logged in, to lobby)"}},
		{"not the lobby", "NetGame switching state (from lobby, to loading global)", Event{}},
		{"noise", "I/chatty: uid=1000 expire 5 lines", Event{}},
	}
	for _, c := range cases {
		if got := Classify(c.line, DefaultPackage, lobbyRe); got != c.want {
			t.Errorf("%s: Classify = %+v, want %+v", c.name, got, c.want)
		}
	}
}

func TestClassifyBlockedBeatsLobby(t *testing.T) {
	t.Parallel()
	line := "Launch is blocked because: x NetGame switching state (from a, to lobby)"
	if got := Classify(line, DefaultPackage, lobbyRe); got.Kind != KindBlockedDialog {
		t.Fatalf("a blocked launch was read as %q", got.Kind)
	}
}

func TestClassifyWithoutLobbyPattern(t *testing.T) {
	t.Parallel()
	if got := Classify("NetGame switching state (from a, to lobby)", DefaultPackage, nil); got.Kind != KindNone {
		t.Fatalf("a nil lobby pattern matched: %+v", got)
	}
}

func TestBlocked(t *testing.T) {
	t.Parallel()
	for k, want := range map[Kind]bool{KindBlockedControllers: true, KindBlockedDialog: true, KindBlockedInterceptor: true, KindLobby: false, KindNone: false} {
		if got := (Event{Kind: k}).Blocked(); got != want {
			t.Errorf("Blocked(%q) = %v, want %v", k, got, want)
		}
	}
}

func TestParseDevices(t *testing.T) {
	t.Parallel()
	out := "List of devices attached\n* daemon started successfully\n2G0YC1ZF9B0123\tdevice\n192.168.1.9:5555\toffline\nAAAA\tunauthorized\n\n"
	want := []Device{{"2G0YC1ZF9B0123", "device"}, {"192.168.1.9:5555", "offline"}, {"AAAA", "unauthorized"}}
	if got := ParseDevices(out); !reflect.DeepEqual(got, want) {
		t.Fatalf("ParseDevices = %+v, want %+v", got, want)
	}
	if got := ParseDevices("List of devices attached\n\n"); len(got) != 0 {
		t.Fatalf("no devices parsed as %+v", got)
	}
}

func TestPickDevice(t *testing.T) {
	t.Parallel()
	ready := []Device{{"A", "device"}}
	if s, err := PickDevice(ready, ""); err != nil || s != "A" {
		t.Fatalf("the one ready device: %q %v", s, err)
	}
	if s, err := PickDevice([]Device{{"A", "device"}, {"B", "device"}}, "B"); err != nil || s != "B" {
		t.Fatalf("a named device: %q %v", s, err)
	}
	for name, devs := range map[string][]Device{
		"none":         nil,
		"two":          {{"A", "device"}, {"B", "device"}},
		"unauthorized": {{"A", "unauthorized"}},
	} {
		if _, err := PickDevice(devs, ""); !errors.Is(err, ErrDevice) {
			t.Errorf("%s: err = %v, want ErrDevice", name, err)
		}
	}
	if _, err := PickDevice([]Device{{"A", "device"}}, "B"); !errors.Is(err, ErrDevice) {
		t.Errorf("a named device that is not attached was returned: %v", err)
	}
	if _, err := PickDevice([]Device{{"A", "offline"}}, "A"); !errors.Is(err, ErrDevice) {
		t.Errorf("an offline named device was picked: %v", err)
	}
	_, err := PickDevice([]Device{{"A", "unauthorized"}}, "")
	if err == nil || !regexp.MustCompile(`A \(unauthorized\)`).MatchString(err.Error()) {
		t.Errorf("the unauthorized device is not named: %v", err)
	}
}

func TestShellQuote(t *testing.T) {
	t.Parallel()
	for in, want := range map[string]string{
		"-mp":                               `'-mp'`,
		"-gametype echo_combat_private -mp": `'-gametype echo_combat_private -mp'`,
		"it's":                              `'it'\''s'`,
		"":                                  `''`,
	} {
		if got := ShellQuote(in); got != want {
			t.Errorf("ShellQuote(%q) = %s, want %s", in, got, want)
		}
	}
}

func TestStartArgs(t *testing.T) {
	t.Parallel()
	want := []string{"shell", "am", "start", "-n", Activity(DefaultPackage), "-e", "args", `'-mp -x'`}
	if got := StartArgs(DefaultPackage, "-mp -x"); !reflect.DeepEqual(got, want) {
		t.Fatalf("StartArgs = %v, want %v", got, want)
	}
	if got := StartArgs(DefaultPackage, ""); !reflect.DeepEqual(got, []string{"shell", "am", "start", "-n", Activity(DefaultPackage)}) {
		t.Fatalf("StartArgs with no command line = %v", got)
	}
}

func TestBroadcastArgs(t *testing.T) {
	t.Parallel()
	want := []string{"shell", "am", "broadcast", "-a", ProxClose}
	if got := BroadcastArgs(ProxClose); !reflect.DeepEqual(got, want) {
		t.Fatalf("BroadcastArgs = %v, want %v", got, want)
	}
}

func TestNewestRunLog(t *testing.T) {
	t.Parallel()
	// A pid-named log carries no time ('p' sorts after '2'), so it never beats a timestamped one.
	ls := "nevr-2026-11-26T01-02-03.100.jsonl\nnevr-2026-11-26T09-10-11.200.jsonl\nnevr-pid1f.jsonl\nnotes.txt\nnevr-2026-11-25T23-59-59.999.jsonl.tmp\n"
	if got, ok := NewestRunLog(ls); !ok || got != "nevr-2026-11-26T09-10-11.200.jsonl" {
		t.Fatalf("NewestRunLog = %q %v", got, ok)
	}
	// The names are compared, not their order in the listing.
	if got, ok := NewestRunLog("nevr-2026-11-26T09-10-11.200.jsonl\nnevr-2026-11-26T01-02-03.100.jsonl\n"); !ok || got != "nevr-2026-11-26T09-10-11.200.jsonl" {
		t.Fatalf("an unsorted listing: %q %v", got, ok)
	}
	if got, ok := NewestRunLog("nevr-pid1f.jsonl\nnevr-pid2a.jsonl\n"); !ok || got != "nevr-pid2a.jsonl" {
		t.Fatalf("with only pid-named logs the greatest name is taken: %q %v", got, ok)
	}
	if _, ok := NewestRunLog("notes.txt\nnevr-bad.jsonl\n"); ok {
		t.Fatal("a name outside the run log grammar was taken")
	}
}

func TestRunLogDirs(t *testing.T) {
	t.Parallel()
	d := RunLogDirs()
	if len(d) != 2 || d[0] != "/sdcard/Android/media/com.readyatdawn.r15/files/nevr/logs" || d[1] != "/sdcard/Android/data/com.readyatdawn.r15/files/nevr/logs" {
		t.Fatalf("RunLogDirs = %v", d)
	}
}

func TestClassifyFollowsThePackage(t *testing.T) {
	t.Parallel()
	line := "RequiresControllersLaunchInterceptor: com.example.other/com.oculus.gles3jni.MainActivity"
	if got := Classify(line, "com.example.other", lobbyRe); got.Kind != KindBlockedControllers {
		t.Errorf("the renamed package was not recognised: %+v", got)
	}
	if got := Classify(line, DefaultPackage, lobbyRe); got.Kind != KindNone {
		t.Errorf("a line about another package blocked the store package: %+v", got)
	}
}

func TestActivity(t *testing.T) {
	t.Parallel()
	if got := Activity("com.example.other"); got != "com.example.other/com.oculus.gles3jni.MainActivity" {
		t.Fatalf("Activity = %s", got)
	}
}
