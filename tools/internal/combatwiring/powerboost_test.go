package combatwiring

import (
	"regexp"
	"strings"
	"testing"
)

// #2339: POWER BOOST's cone and link rules (the marker decode, Rotate and AngleTo, the angle in the radius and the bands, the cone
// decision and its bubble table, LeftSeconds and the link marker) are one definition, src/runtime/patch/powerboost_rules.h, which
// test_powerboost_rules.cpp drives on PC and powerboost_test.cpp on Quest. These pin the Quest port's wiring: ConeAt decides through the
// shared rule, NetTick builds its marker through it, and the port keeps no copy of a rule. PC's POWER BOOST is the ported path
// (src/combat/overcharge), which the native tests cover.

const (
	questPowerboost = "src/quest/combat/powerboost.cpp"
	questPbCore     = "src/quest/combat/powerboost_core.h"
	powerboostRules = `#include "runtime/patch/powerboost_rules.h"`
)

// ordered fails unless every part is in fn, in the order given.
func ordered(t *testing.T, name, fn string, parts ...string) {
	t.Helper()
	at := -1
	for _, p := range parts {
		i := strings.Index(fn, p)
		if i < 0 {
			t.Errorf("%s no longer has %q:\n%s", name, p, fn)
			return
		}
		if i < at {
			t.Errorf("%s has %q before the line above it in this list:\n%s", name, p, fn)
			return
		}
		at = i
	}
}

func TestTheQuestPortIncludesTheSharedPowerBoostRules(t *testing.T) {
	t.Parallel()
	if !strings.Contains(code(t, questPowerboost), powerboostRules) {
		t.Errorf("%s no longer includes the shared POWER BOOST rules", questPowerboost)
	}
}

func TestTheQuestConeLeavesEveryBubbleButPowerBoostsToTheGame(t *testing.T) {
	t.Parallel()
	src := code(t, questPowerboost)
	fn := body(t, src, "const std::uint8_t* ConeAt(const PhTarget* target, const std::uint8_t* frame, std::uintptr_t dcs) noexcept {")
	ordered(t, "ConeAt", fn,
		"const int angle = ConeAngle(radius);",
		"if (BubbleOf(angle) != Bubble::kPowerBoost) return body;",
		"if (dist < kOwnerMinDist) return Reject();",
		"const ConeVerdict v = ConeDecide(g_coneTable, record, dcs, index, radius, angle, dist, off, now);")
	if !strings.Contains(body(t, src, "void NetTick() noexcept"), "const float marker = LinkMarker(use, p[i].linked, now);") {
		t.Error("NetTick no longer builds its marker with the shared LinkMarker")
	}
}

func TestTheQuestPortKeepsNoCopyOfARule(t *testing.T) {
	t.Parallel()
	copies := []*regexp.Regexp{
		regexp.MustCompile(`\bMarker\s+Decode\s*\(\s*float`),
		regexp.MustCompile(`\bint\s+Marker\s*\(`),
		regexp.MustCompile(`\bvoid\s+Rotate\s*\(`),
		regexp.MustCompile(`\bfloat\s+AngleTo\s*\(`),
		regexp.MustCompile(`\bint\s+ConeAngle\s*\(`),
		regexp.MustCompile(`\(\s*radius\s*-\s*floorf\(\s*radius\s*\)\s*\)`),
		regexp.MustCompile(`\bConeVerdict\s+ConeDecide\s*\(`),
		regexp.MustCompile(`\bstruct\s+(BubbleLinks|ConeTable|ConeLink|UseState)\b`),
		regexp.MustCompile(`\b(uint32_t|unsigned)\s+LeftSeconds\s*\(`),
		regexp.MustCompile(`\bfloat\s+LinkMarker\s*\(`),
		regexp.MustCompile(`\b(MARKER_BASE|MARKER_END|LINK_BASE|LINK_END|REZ_FLAG|UNLINK_BASE|UNLINK_END|CONE_SLACK_DEG|LINK_MIN_MS)\b`),
		regexp.MustCompile(`\bk(MarkerMin|MarkerEnd|UseBase|LinkBase|UnlinkBase|UnlinkEnd|RezFlag|ConeSlackDeg|LinkMinMs|BubbleReuseMs|OwnerMinDist|UseWindowMs)\s*=`),
		regexp.MustCompile(`57\.29578f`),
		regexp.MustCompile(`\+\s*999\)\s*/\s*1000`),
		regexp.MustCompile(`>\s*30000\b`),
		regexp.MustCompile(`dist\s*<\s*0\.3f`),
	}
	for _, path := range []string{questPowerboost, questPbCore} {
		src := code(t, path)
		for _, re := range copies {
			if loc := re.FindString(src); loc != "" {
				t.Errorf("%s holds %q, which belongs to src/runtime/patch/powerboost_rules.h", path, loc)
			}
		}
	}
}
