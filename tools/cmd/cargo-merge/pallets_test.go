package main

import (
	"bytes"
	"encoding/json"
	"fmt"
	"strings"
	"testing"
)

const (
	palletA    = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
	palletB    = "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"
	objectX    = "1111111111111111111111111111111111111111111111111111111111111111"
	objectY    = "2222222222222222222222222222222222222222222222222222222222222222"
	palletSize = 1000
	otherSize  = 2000
)

// palletManifest is a one-label manifest text with an optional pallets object and the given entry texts.
func palletManifest(label, pallets string, entries ...string) string {
	p := ""
	if pallets != "" {
		p = `"pallets":` + pallets + `,`
	}
	return `{"schema":"nevr-cargo-manifest","schema_version":1,` + p + `"labels":{"` + label + `":{"entries":[` + strings.Join(entries, ",") + `]}},"empty":[]}`
}

func palletsDoc(files ...string) string {
	return `{"format":"nevr-pallet","version":1,"files":{` + strings.Join(files, ",") + `}}`
}

func palletFile(sha string, size int) string {
	return fmt.Sprintf(`"%s":{"size":%d}`, sha, size)
}

func palletEntry(name, sha, extra string) string {
	return `{"platform":"windows-x86_64","type":"0x4a4c32c49300b8a0","name":"` + name + `","format":"zstd-frame","sha256":"` + sha + `","size":10,"bytes":20,"align":16` + extra + `}`
}

func mergeTexts(t *testing.T, base, add string) (*mergeResult, error) {
	t.Helper()
	bf, bsha := frameOf(t, base)
	af, asha := frameOf(t, add)
	return merge(bf, bsha, af, asha)
}

func TestMergeUnionsThePalletsOfBothInputs(t *testing.T) {
	t.Parallel()
	base := palletManifest("lobby_posters", palletsDoc(palletFile(palletA, palletSize)),
		palletEntry("0x0000000000000001", objectX, `,"pallet":"`+palletA+`","pallet_offset":0`))
	add := palletManifest("combat_content", palletsDoc(palletFile(palletB, otherSize), palletFile(palletA, palletSize)),
		palletEntry("0x0000000000000002", objectY, `,"pallet":"`+palletB+`","pallet_offset":0`))
	res, err := mergeTexts(t, base, add)
	if err != nil {
		t.Fatal(err)
	}
	var doc struct {
		Pallets struct {
			Format  string                        `json:"format"`
			Version int                           `json:"version"`
			Files   map[string]struct{ Size int } `json:"files"`
		} `json:"pallets"`
	}
	if err := json.Unmarshal(res.Text, &doc); err != nil {
		t.Fatal(err)
	}
	if doc.Pallets.Format != "nevr-pallet" || doc.Pallets.Version != 1 || len(doc.Pallets.Files) != 2 ||
		doc.Pallets.Files[palletA].Size != palletSize || doc.Pallets.Files[palletB].Size != otherSize {
		t.Errorf("merged pallets = %+v, want the union of both inputs' files", doc.Pallets)
	}
	if want := `{"schema":"nevr-cargo-manifest","schema_version":1,"pallets":`; !bytes.HasPrefix(res.Text, []byte(want)) {
		t.Errorf("pallets is not written right after schema_version: %.120s", res.Text)
	}
	if !bytes.Contains(res.Text, []byte(`"pallet":"`+palletB+`","pallet_offset":0`)) {
		t.Error("an entry's pallet keys did not pass through as its raw bytes")
	}
}

func TestMergeWritesPalletsWhenOnlyOneInputHasThem(t *testing.T) {
	t.Parallel()
	add := palletManifest("combat_content", palletsDoc(palletFile(palletB, otherSize)))
	res, err := mergeTexts(t, palletManifest("lobby_posters", ""), add)
	if err != nil {
		t.Fatal(err)
	}
	if !bytes.Contains(res.Text, []byte(palletFile(palletB, otherSize))) {
		t.Errorf("the added input's pallets were dropped: %s", res.Text)
	}
}

func TestMergeRefusesOnePalletWithTwoSizes(t *testing.T) {
	t.Parallel()
	base := palletManifest("lobby_posters", palletsDoc(palletFile(palletA, palletSize)))
	add := palletManifest("combat_content", palletsDoc(palletFile(palletA, otherSize)))
	if _, err := mergeTexts(t, base, add); err == nil || !strings.Contains(err.Error(), palletA) {
		t.Errorf("one pallet with two sizes: err = %v", err)
	}
}

func TestMergeRefusesOneObjectOnTwoPlacements(t *testing.T) {
	t.Parallel()
	base := palletManifest("lobby_posters", palletsDoc(palletFile(palletA, palletSize), palletFile(palletB, palletSize)),
		palletEntry("0x0000000000000001", objectX, `,"pallet":"`+palletA+`","pallet_offset":0`))
	for name, extra := range map[string]string{
		"another pallet": `,"pallet":"` + palletB + `","pallet_offset":0`,
		"another offset": `,"pallet":"` + palletA + `","pallet_offset":10`,
	} {
		add := palletManifest("combat_content", "", palletEntry("0x0000000000000002", objectX, extra))
		if _, err := mergeTexts(t, base, add); err == nil || !strings.Contains(err.Error(), objectX) {
			t.Errorf("one object on %s: err = %v", name, err)
		}
	}
	same := palletManifest("combat_content", "", palletEntry("0x0000000000000002", objectX, `,"pallet":"`+palletA+`","pallet_offset":0`))
	if _, err := mergeTexts(t, base, same); err != nil {
		t.Errorf("one object under two names on one placement was refused: %v", err)
	}
}

func TestMergeRefusesAnUnknownPalletsFormatOrVersion(t *testing.T) {
	t.Parallel()
	for name, doc := range map[string]string{
		"format":  `{"format":"other","version":1,"files":{}}`,
		"version": `{"format":"nevr-pallet","version":2,"files":{}}`,
	} {
		bad := palletManifest("lobby_posters", doc)
		good := palletManifest("combat_content", "")
		if _, err := mergeTexts(t, bad, good); err == nil || !strings.Contains(err.Error(), "pallets") {
			t.Errorf("an unknown pallets %s in the base: err = %v", name, err)
		}
		if _, err := mergeTexts(t, good, bad); err == nil || !strings.Contains(err.Error(), "pallets") {
			t.Errorf("an unknown pallets %s in the added input: err = %v", name, err)
		}
	}
}

func TestMergeOfInputsWithoutPalletsWritesNoPallets(t *testing.T) {
	t.Parallel()
	res, err := merge(readFile(t, prodFile), prodSha, readFile(t, combatFile), combatSha)
	if err != nil {
		t.Fatal(err)
	}
	if bytes.Contains(res.Text, []byte("pallet")) {
		t.Error("a merge of inputs with no pallets wrote a pallet key")
	}
	if want := `{"schema":"nevr-cargo-manifest","schema_version":1,"labels":{`; !bytes.HasPrefix(res.Text, []byte(want)) {
		t.Errorf("the document no longer starts as it did: %.80s", res.Text)
	}
}
