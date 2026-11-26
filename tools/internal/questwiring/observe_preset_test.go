package questwiring

import (
	"encoding/json"
	"fmt"
	"sort"
	"strings"
	"testing"
)

// #2875: the observe build is one configure preset and one recipe. The preset android-arm64-observe inherits android-arm64, turns
// NEVR_QUEST_OBSERVE on (src/quest/CMakeLists.txt, OFF by default) and builds in its own tree, build/android-observe, so an observe build
// never shares the plain build's tree. The recipe build-android-observe configures that preset, builds that tree and runs the two checks
// every Quest build runs (tools/check_quest_static_init.sh and _check-quest-runtime-library). No other preset turns the option on, so a
// plain, development or release tree carries the observe mark by no configuration of this repository.

const (
	questPresetsFile    = "src/quest/CMakePresets.json"
	plainQuestPreset    = "android-arm64"
	plainQuestTree      = "build/android-arm64"
	observePreset       = "android-arm64-observe"
	observeOption       = "NEVR_QUEST_OBSERVE"
	observeOn           = "ON"
	observeRecipe       = "build-android-observe"
	observeTree         = "build/android-observe"
	presetSourceDirPath = "${sourceDir}/../../"
)

// questPresetFile is the part of src/quest/CMakePresets.json these tests read: the configure presets, by the fields cmake-presets(7)
// names. Only string values are read; a file of another shape fails the decode and the failure names the file.
type questPresetFile struct {
	ConfigurePresets []questPreset `json:"configurePresets"`
}

type questPreset struct {
	Name           string            `json:"name"`
	Inherits       string            `json:"inherits"`
	BinaryDir      string            `json:"binaryDir"`
	CacheVariables map[string]string `json:"cacheVariables"`
}

// questPresets returns the configure presets by name. A name given twice fails: cmake would take one of them without a word.
func questPresets(t *testing.T) map[string]questPreset {
	t.Helper()
	var f questPresetFile
	if err := json.Unmarshal([]byte(read(t, questPresetsFile)), &f); err != nil {
		t.Fatalf("%s: %v", questPresetsFile, err)
	}
	byName := make(map[string]questPreset, len(f.ConfigurePresets))
	for _, p := range f.ConfigurePresets {
		if _, dup := byName[p.Name]; dup {
			t.Fatalf("%s: configure preset %s is named twice", questPresetsFile, p.Name)
		}
		byName[p.Name] = p
	}
	return byName
}

// presetChain is the preset followed by the presets it inherits from, nearest first. A missing parent or a cycle is an error.
func presetChain(presets map[string]questPreset, name string) ([]questPreset, error) {
	var chain []questPreset
	seen := map[string]bool{}
	for cur := name; cur != ""; {
		if seen[cur] {
			return nil, fmt.Errorf("preset %s: inherits forms a cycle at %s", name, cur)
		}
		seen[cur] = true
		p, ok := presets[cur]
		if !ok {
			return nil, fmt.Errorf("preset %s: no configure preset named %s", name, cur)
		}
		chain = append(chain, p)
		cur = p.Inherits
	}
	return chain, nil
}

// effectiveCache is the cache variables a preset holds once its chain is merged: a child's own value wins over its parent's.
func effectiveCache(t *testing.T, presets map[string]questPreset, name string) map[string]string {
	t.Helper()
	merged := map[string]string{}
	chain, err := presetChain(presets, name)
	if err != nil {
		t.Fatal(err)
	}
	for i := len(chain) - 1; i >= 0; i-- {
		for k, v := range chain[i].CacheVariables {
			merged[k] = v
		}
	}
	return merged
}

// effectiveBinaryDir is the directory a preset builds in: its own binaryDir, else the nearest parent's.
func effectiveBinaryDir(t *testing.T, presets map[string]questPreset, name string) string {
	t.Helper()
	chain, err := presetChain(presets, name)
	if err != nil {
		t.Fatal(err)
	}
	for _, p := range chain {
		if p.BinaryDir != "" {
			return p.BinaryDir
		}
	}
	return ""
}

// observePresetOf returns the observe preset, failing the test when the file names no such configure preset.
func observePresetOf(t *testing.T) questPreset {
	t.Helper()
	p, ok := questPresets(t)[observePreset]
	if !ok {
		t.Fatalf("%s: no configure preset %s (the observe build's preset, #2875)", questPresetsFile, observePreset)
	}
	return p
}

func TestTheObservePresetInheritsTheAndroidArm64ConfigurePreset(t *testing.T) {
	p := observePresetOf(t)
	if p.Inherits != plainQuestPreset {
		t.Errorf("%s inherits %q, want %q: the observe build is the plain Android build with the option on", observePreset, p.Inherits, plainQuestPreset)
	}
}

func TestTheObservePresetSetsTheObserveOptionOn(t *testing.T) {
	p := observePresetOf(t)
	if got := p.CacheVariables[observeOption]; got != observeOn {
		t.Errorf("%s sets %s to %q, want %q: the option is what compiles the observe mark into the sentinel", observePreset, observeOption, got, observeOn)
	}
}

func TestTheObservePresetBuildsInItsOwnTreeNotThePlainOne(t *testing.T) {
	presets := questPresets(t)
	observePresetOf(t)
	observeDir := effectiveBinaryDir(t, presets, observePreset)
	if want := presetSourceDirPath + observeTree; observeDir != want {
		t.Errorf("%s builds in %q, want %q: an observe build must never share the tree of the plain build", observePreset, observeDir, want)
	}
	if plainDir := effectiveBinaryDir(t, presets, plainQuestPreset); observeDir == plainDir {
		t.Errorf("%s and %s both build in %q", observePreset, plainQuestPreset, plainDir)
	}
}

// The option is set (to any value, through its own cacheVariables or an inherited one) in exactly one configure preset: the observe
// preset. A preset that sets it, to ON or OFF, is a second observe configuration nobody asked for.
func TestTheObserveOptionIsSetInThisOnePresetOnly(t *testing.T) {
	presets := questPresets(t)
	var setIn []string
	for name := range presets {
		if _, set := effectiveCache(t, presets, name)[observeOption]; set {
			setIn = append(setIn, name)
		}
	}
	sort.Strings(setIn)
	if len(setIn) != 1 || setIn[0] != observePreset {
		t.Errorf("%s is set in %v: want exactly [%s], the one preset the observe build configures", observeOption, setIn, observePreset)
	}
}

// observeRecipeText is the recipe's header line and its indented body. justfileRecipe finds a header written `name:` alone or
// `name params`, not `name: dependencies`, which is how this recipe is written, so the header is found here.
func observeRecipeText(t *testing.T) string {
	t.Helper()
	lines := strings.Split(read(t, "justfile"), "\n")
	start := -1
	for i, line := range lines {
		if strings.HasPrefix(line, observeRecipe+":") {
			start = i
			break
		}
	}
	if start < 0 {
		t.Fatalf("justfile has no recipe %s", observeRecipe)
	}
	end := start + 1
	for end < len(lines) && (strings.HasPrefix(lines[end], " ") || strings.HasPrefix(lines[end], "\t") || lines[end] == "") {
		end++
	}
	return strings.Join(lines[start:end], "\n")
}

// headerSplitParts splits a recipe body into its header line and the rest.
const headerSplitParts = 2

func TestTheObserveRecipeConfiguresAndBuildsItsPresetTree(t *testing.T) {
	body := observeRecipeText(t)
	header := strings.SplitN(body, "\n", headerSplitParts)[0]
	for _, dep := range []string{"_build-guard", "_require-ndk", "go-tools"} {
		if !strings.Contains(header, dep) {
			t.Errorf("%s has no dependency %s: build-android takes the build guard, the NDK check and the tool gate", observeRecipe, dep)
		}
	}
	for _, want := range []string{
		"cmake --preset " + observePreset,
		"cmake --build " + observeTree,
		"tools/check_quest_static_init.sh",
		"build/android-observe/sentinel/libovrplatformloader.so",
		"just _check-quest-runtime-library " + observeTree,
	} {
		if !strings.Contains(body, want) {
			t.Errorf("%s does not contain %q", observeRecipe, want)
		}
	}
	if strings.Contains(body, plainQuestTree) {
		t.Errorf("%s names %s, the plain build's tree", observeRecipe, plainQuestTree)
	}
}

// The helpers the cases above read the file through are checked on fake maps, so a mutant in them is killed here and not only through the
// real file: a cycle and a dangling parent are refused, and a child's value and its binaryDir win over its parent's.
func TestObservePresetChainRefusesACycleAndADanglingParent(t *testing.T) {
	cycle := map[string]questPreset{"a": {Name: "a", Inherits: "b"}, "b": {Name: "b", Inherits: "a"}}
	if _, err := presetChain(cycle, "a"); err == nil {
		t.Error("a cycle of inherits was accepted")
	}
	dangling := map[string]questPreset{"a": {Name: "a", Inherits: "missing"}}
	if _, err := presetChain(dangling, "a"); err == nil {
		t.Error("an inherits of a preset that does not exist was accepted")
	}
	alone := map[string]questPreset{"a": {Name: "a"}}
	if chain, err := presetChain(alone, "a"); err != nil || len(chain) != 1 {
		t.Errorf("a preset with no inherits gave chain %v and err %v: want one preset and no error", chain, err)
	}
}

func TestObservePresetHelpersMergeAChildOverItsParent(t *testing.T) {
	fake := map[string]questPreset{
		"parent": {Name: "parent", BinaryDir: "b/parent", CacheVariables: map[string]string{observeOption: "OFF", "KEEP": "kept"}},
		"child":  {Name: "child", Inherits: "parent", CacheVariables: map[string]string{observeOption: observeOn}},
	}
	merged := effectiveCache(t, fake, "child")
	if got := merged[observeOption]; got != observeOn {
		t.Errorf("the child's %s is %q: want its own %q over the parent's", observeOption, got, observeOn)
	}
	if got := merged["KEEP"]; got != "kept" {
		t.Errorf("the parent's KEEP is %q: want it inherited", got)
	}
	if got := effectiveBinaryDir(t, fake, "child"); got != "b/parent" {
		t.Errorf("the child with no binaryDir builds in %q: want its parent's %q", got, "b/parent")
	}
}
