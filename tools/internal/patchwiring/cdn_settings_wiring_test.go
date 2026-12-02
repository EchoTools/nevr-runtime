package patchwiring

import (
	"strings"
	"testing"
)

const (
	pcStart    = "src/runtime/lifecycle/cdn_start.cpp"
	questCfg   = "src/quest/sentinel/quest_config.cpp"
	sharedRead = "src/cdn/cdn_config.h"
)

// The PC's CDN settings are config.yaml's `assets.*` keys, read by the one reader the Quest uses (ADR 0045 decision 9), and the
// settings reach the run's configuration in all three places a PC build makes one: the client's Start, the server's StartServer and
// a session's demand resolve (ResolveDemandForSession). A fixed empty Settings{} is the state this replaced; on a server it made
// `assets.manifest` and `assets.cdn_url` dead keys, so a server could not be pointed at another manifest.
func TestThePcCdnStartsReadTheirSettingsFromConfigYamlThroughTheSharedReader(t *testing.T) {
	c := code(t, pcStart)
	if strings.Contains(c, "Settings settings{}") || strings.Contains(c, "Settings{}") {
		t.Errorf("%s builds a fixed empty Settings{}: the run ignores assets.* in config.yaml", pcStart)
	}
	// The one place the file is read.
	read := between(t, c, "nevr_cdn::Settings ReadProcessSettings() {", "const nevr_cdn::Settings& ProcessSettings() {")
	before(t, read, "nevr_cdn::ReadSettings(NevrCfgLoadedConfig())", "read.warnings")
	if !strings.Contains(read, `Log(EchoVR::LogLevel::Warning, "[NEVR.CONFIG] cdn %s", warning.c_str())`) {
		t.Errorf("%s does not log each warning of the reader at Warning, tagged [NEVR.CONFIG]", pcStart)
	}
	// Start and StartServer are noexcept: an exception from the reader would end the process, so it is caught by type and the run goes on
	// on the defaults, with one Warning that says so.
	before(t, read, "catch (const std::exception&) {", `"[NEVR.CONFIG] cdn config read failed reason=exception`)
	// Read once per process: a rejected key is one Warning per run, not one per session demand.
	once := between(t, c, "const nevr_cdn::Settings& ProcessSettings() {", "}\n")
	if !strings.Contains(once, "static const nevr_cdn::Settings settings = ReadProcessSettings();") {
		t.Errorf("%s: ProcessSettings does not read the file once through a function-local static", pcStart)
	}
	// Each of the three configurations takes its settings from it.
	for _, fn := range []struct{ header, next string }{
		{"bool Start() noexcept {", "bool StartServer() noexcept {"},
		{"bool StartServer() noexcept {", "const nevr_cdn::Mounted* Published() noexcept"},
		{"SessionDemandOutcome ResolveDemandForSession(", "nevr_cdn::ResolveSessionDemand("},
	} {
		body := between(t, c, fn.header, fn.next)
		before(t, body, "const nevr_cdn::Settings& settings = ProcessSettings();", "nevr_cdn::MakeRunConfig(settings")
		if !strings.Contains(body, "nevr_cdn::MakeRunConfig(settings") {
			t.Errorf("%s: %q does not build its run configuration from the settings", pcStart, fn.header)
		}
	}
}

// between returns s from the first a up to the first b after it.
func between(t *testing.T, s, a, b string) string {
	t.Helper()
	ia := strings.Index(s, a)
	if ia < 0 {
		t.Errorf("%q not found", a)
		return ""
	}
	ib := strings.Index(s[ia:], b)
	if ib < 0 {
		t.Errorf("%q not found after %q", b, a)
		return s[ia:]
	}
	return s[ia : ia+ib]
}

// One code path: the Quest reads the same four keys through the shared reader and keeps only its own `assets.whole_game`.
func TestTheQuestReadsTheCdnKeysThroughTheSharedReaderAndHoldsNoCopyOfIt(t *testing.T) {
	q := code(t, questCfg)
	if !strings.Contains(q, "nevr_cdn::ReadSettings(cfg)") {
		t.Errorf("%s does not read the CDN keys through nevr_cdn::ReadSettings", questCfg)
	}
	for _, own := range []string{"bool NormalizeCdnBase(", "bool IsManifestPath(", "bool IsAssetLabel(", `"assets.cdn_url"`, `"assets.manifest"`, `"assets.labels"`, `"assets.required_only"`} {
		if strings.Contains(q, own) {
			t.Errorf("%s holds its own copy of the CDN reader: %s", questCfg, own)
		}
	}
	r := code(t, sharedRead)
	for _, key := range []string{`"assets.cdn_url"`, `"assets.manifest"`, `"assets.required_only"`, `"assets.labels"`} {
		if !strings.Contains(r, key) {
			t.Errorf("%s does not read %s", sharedRead, key)
		}
	}
}
