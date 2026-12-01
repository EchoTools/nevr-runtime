package afkdefaulton

import (
	"os"
	"regexp"
	"slices"
	"strings"
	"testing"
)

// The list the repack ships, relative to this package.
const shippedList = "../../quest-afk-default-on.txt"

// The names of the reference build's own list (its QA trial qa-1104-aj4-w2z22, the two safety switches first), as the base APK
// carried it: the list a fresh install used to turn on.
var referenceList = strings.Fields(`fxsndguard.on fxfireguard.on depthrt.on droneguard.on dronekill2.on dronefx.on dronemuzzle.on ecplayo.on
fxchassisfork.on fxchassisforklobby.on fxchassisforksoc.on fxdecal.on fxoutlinefix2.on fxpool18.on fxsprite.on fxvfx.on g40guard.on
hudmeter.on hzlobby90.on neutronfx.on olgate.on peerclamp.on particle_renderer.on particle_rendererlowq.off particle_renderermesh.on particle_renderermeshwarm.on particle_renderernoflow.on particle_rendererribspan.on
particle_renderertburst.on particle_event.on particle_renderertkid.on particle_renderertmesh.on particle_renderertovc.on particle_renderertpar.on particle_renderertphase.on particle_rendererwarm.on powerboost.on particle_renderertcomet.on particle_renderermeteorflow.on
ffr.off drrc.on pvs.off particle_rendererveillow.off p18add.on drrlow.on stuck_scanner.on drrq2.on texresq2.on olnoteam.on drrhead.on hz72q2.on drrq3.on
particle_rendererargsclear.on volparticle_renderer.on particle_renderergpubar.on`)

// The switches the task named, particle_rendererwarm.on first: reported to hang the GPU in the social lobby on its own on an older reference
// APK, with no recorded run; untested on the final-1116 base.
var namedByTheOwner = []string{"particle_rendererwarm.on", "particle_renderermeshwarm.on", "particle_event.on", "particle_renderertkid.on", "particle_renderertmesh.on", "particle_renderertovc.on", "particle_renderertpar.on", "particle_renderertphase.on", "particle_renderertburst.on", "particle_renderertcomet.on"}

func shipped(t *testing.T) []string {
	t.Helper()
	text, err := os.ReadFile(shippedList)
	if err != nil {
		t.Fatal(err)
	}
	names, err := Parse(string(text))
	if err != nil {
		t.Fatal(err)
	}
	return names
}

// The list the repack ships carries no switch the reference source marks TEST.
func TestTheShippedListHasNoTestOnlySwitch(t *testing.T) {
	t.Parallel()
	names := shipped(t)
	if problems := Problems(names); len(problems) > 0 {
		t.Fatalf("the shipped list has TEST-only switches:\n%s", strings.Join(problems, "\n"))
	}
	for _, n := range namedByTheOwner {
		for _, got := range names {
			if got == n {
				t.Errorf("%s is in the shipped list", n)
			}
		}
	}
}

func TestTheShippedListKeepsWhatIsNotMarkedTestOnly(t *testing.T) {
	t.Parallel()
	have := map[string]bool{}
	for _, n := range shipped(t) {
		have[n] = true
	}
	for _, n := range referenceList {
		if _, bad := TestOnly[n]; !bad && !have[n] {
			t.Errorf("%s is not marked TEST in the source and is not in the shipped list", n)
		}
	}
}

// The reference build's own list is refused, naming every switch the owner named and each source line.
func TestTheReferenceListIsRefused(t *testing.T) {
	t.Parallel()
	problems := strings.Join(Problems(referenceList), "\n")
	for _, n := range namedByTheOwner {
		if !strings.Contains(problems, n+" is TEST only (runtime/native/afkxr/afk_particle_renderer.cpp:") {
			t.Errorf("%s is not refused with its source line:\n%s", n, problems)
		}
	}
}

// The switches left out on the module's header or a neighbour's mark, not a line of their own: each is in the table, so a list that
// carries one is refused.
func TestTheJudgedSwitchesAreRefused(t *testing.T) {
	t.Parallel()
	for _, n := range []string{"depthrt.on", "ecplayo.on", "afklog.on", "fxchassisforklobby.on", "particle_renderertcomet.on", "dronekill2.on", "dronefx.on"} {
		if len(Problems([]string{n})) != 1 {
			t.Errorf("%s is not refused", n)
		}
	}
}

func TestEveryTestOnlyNameCitesASourceLine(t *testing.T) {
	t.Parallel()
	shape := regexp.MustCompile(`^afk_[a-z0-9_]+\.cpp:[1-9][0-9]*$`)
	for name, cite := range TestOnly {
		if !nameShape.MatchString(name) || !shape.MatchString(cite) {
			t.Errorf("%q: %q is not a switch name with a file:line", name, cite)
		}
	}
}

func TestAnEmptyListIsRefused(t *testing.T) {
	t.Parallel()
	if len(Problems(nil)) != 1 {
		t.Fatal("an empty list is not refused")
	}
}

func TestParseSkipsCommentsAndRefusesBadLines(t *testing.T) {
	t.Parallel()
	names, err := Parse("# a list\n\nfxdecal.on\r\nhudmeter.on\n")
	if err != nil || !slices.Equal(names, []string{"fxdecal.on", "hudmeter.on"}) {
		t.Fatalf("Parse = %v, %v", names, err)
	}
	// The runtime strips a trailing CR and nothing else, so a line with spaces around the name would be a bad name there.
	for _, bad := range []string{"fxdecal.on\nfxdecal.on\n", "FxDecal.on\n", "fxdecal\n", "../x.on\n", " hudmeter.on\n", "hudmeter.on \n"} {
		if _, err := Parse(bad); err == nil {
			t.Errorf("Parse(%q) accepted it", bad)
		}
	}
}
