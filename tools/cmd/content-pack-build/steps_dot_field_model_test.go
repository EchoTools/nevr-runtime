package main

// The DOT FIELD red bubble's model files (#2794) over synthetic records, no byte of the game's:
// stock_steps_test.go runs the step over the shipped data when a machine has it. The eight model types, the definition's
// material offsets and the red model's name are written here from his tool (tools/fix_dot_field.py:74-79), not read from
// the step, so a wrong constant in the step fails here.

import (
	"bytes"
	"encoding/binary"
	"strings"
	"testing"

	"github.com/EchoTools/nevr-runtime/tools/internal/radpack"
)

const (
	modelStepName      = "DOT FIELD red bubble: model files"
	modelFileLen       = 0x100                 // a synthetic model file, long enough for the definition's material ids
	modelDefinition    = 0xa388ea69e5108f4c    // MODEL_DEF, fix_dot_field.py:77: the file that names the materials
	modelDefMaterialAt = 0x20                  // the first arc material id in the synthetic definition; the second follows
	modelDefRepeatAt   = 0x40                  // a second occurrence of the first arc material id
	modelU64Size       = 8                     // bytes of one material id
	modelRedName       = "fx_dot_field_bubble" // RED_MODEL's CSymbol64 name, fix_dot_field.py:79
)

// modelFileTypes are the eight model files of the arc bubble's model that the step writes (fix_dot_field.py:75-76). The
// eighth, 0x7b9a4c9fd03f37eb, is zero bytes in the shipped arc model (635 zero-size records in stock set 48037dc70b0ecab2),
// so its red model file is a zero-size record (the empty list), not a body. The shipped-data run is
// TestTheDotFieldRedModelFilesBuildOverTheShippedData (stock_steps_test.go); the B008 row for the zero-size path is 7x.
var modelFileTypes = []uint64{
	0x230554bc3beca38c, 0x4e426f88c1b5d7ac, 0x73d312a620da3824, 0x7b9a4c9fd03f37eb,
	0xa388ea69e5108f4c, 0xb7d338793fa37832, 0xc2434c5a99e139ce, 0xe642bfb1abcf76df,
}

// modelKey is a resource's key. The ids are converted at run time: the definition's type overflows a constant int64.
func redKey(typ, name uint64) radpack.Key {
	return radpack.Key{Type: int64(typ), Name: int64(name)}
}

// modelStep is the one registered step of the name.
func modelStep(t *testing.T) Step {
	t.Helper()
	var found []Step
	for _, st := range steps {
		if st.Name == modelStepName {
			found = append(found, st)
		}
	}
	if len(found) != 1 {
		t.Fatalf("%d steps named %q, want 1", len(found), modelStepName)
	}
	return found[0]
}

// armModelFiles is a synthetic stock arc model: one file per type with its own bytes, the definition naming both arc
// materials at their offsets.
func armModelFiles() map[uint64][]byte {
	files := make(map[uint64][]byte, len(modelFileTypes))
	for i, typ := range modelFileTypes {
		files[typ] = bytes.Repeat([]byte{byte(i + 1)}, modelFileLen)
	}
	def := files[modelDefinition]
	for i, m := range dotFieldMaterials {
		binary.LittleEndian.PutUint64(def[modelDefMaterialAt+i*modelU64Size:], m.arc)
	}
	// His replace takes every occurrence (fix_dot_field.py:111): the first material id is named a second time.
	binary.LittleEndian.PutUint64(def[modelDefRepeatAt:], dotFieldMaterials[0].arc)
	return files
}

// modelPack is a pack over a synthetic stock set that lists the given files as the arc model's resources.
func modelPack(t *testing.T, files map[uint64][]byte) *Pack {
	t.Helper()
	res := map[radpack.Key][]byte{}
	for typ, b := range files {
		res[redKey(typ, arcModel)] = b
	}
	data := t.TempDir()
	if err := radpack.WriteStockSet(data, Sets[0], []map[radpack.Key][]byte{res}); err != nil {
		t.Fatal(err)
	}
	s, _, err := radpack.OpenSet(data, Sets[0])
	if err != nil {
		t.Fatal(err)
	}
	return &Pack{sets: map[string]*radpack.Set{Sets[0]: s}, changes: map[string]map[radpack.Key][]byte{}, scripts: map[string][]byte{}}
}

// redDefinition is the arc definition with each arc material id replaced by its red copy (fix_dot_field.py:107-111).
func redDefinition(src []byte) []byte {
	out := append([]byte(nil), src...)
	for _, m := range dotFieldMaterials {
		out = bytes.ReplaceAll(out, binary.LittleEndian.AppendUint64(nil, m.arc), binary.LittleEndian.AppendUint64(nil, m.red))
	}
	return out
}

func TestTheRedModelNameIsItsCSymbol64(t *testing.T) {
	if got := csymbol64(modelRedName); got != redModel {
		t.Errorf("CSymbol64(%q) = %016x, the step uses %016x", modelRedName, got, redModel)
	}
}

// The step writes eight red model files (redModelFileCount), each the arc model's bytes, the definition with its two arc
// materials named as the red copies; the arc's own files are not changed, and nothing else is. The count is checked on the
// step's list and on this test's list: both are eight; the shipped arc model's eighth file is zero bytes and is written as a zero-size record.
func TestTheDotFieldRedModelFilesAreTheArcModelWithTheRedMaterials(t *testing.T) {
	if len(redModelTypes) != redModelFileCount || len(modelFileTypes) != redModelFileCount {
		t.Fatalf("the step lists %d types and this test %d, want %d each", len(redModelTypes), len(modelFileTypes), redModelFileCount)
	}
	stock := armModelFiles()
	p := modelPack(t, stock)
	if err := modelStep(t).Apply(p); err != nil {
		t.Fatal(err)
	}
	got := p.changes[Sets[0]]
	if len(got) != len(modelFileTypes) {
		t.Fatalf("%d resources changed, want %d (the eight red model files and nothing else)", len(got), len(modelFileTypes))
	}
	for _, typ := range modelFileTypes {
		b := got[redKey(typ, redModel)]
		want := stock[typ]
		if typ == modelDefinition {
			want = redDefinition(stock[typ])
		}
		if !bytes.Equal(b, want) {
			t.Errorf("red model file %016x: %d bytes, not the arc's copy (%d bytes)", typ, len(b), len(want))
		}
	}
	for k := range got {
		if k.Name != int64(redModel) {
			t.Errorf("%016x.%016x changed: the arc model's own files stay as they are", k.Type, k.Name)
		}
	}
	def := got[redKey(modelDefinition, redModel)]
	for i, m := range dotFieldMaterials {
		if g := binary.LittleEndian.Uint64(def[modelDefMaterialAt+i*modelU64Size:]); g != m.red {
			t.Errorf("definition material %d is %016x, want the red copy %016x", i, g, m.red)
		}
	}
}

// A definition that does not name one of the arc's materials is refused, and so is a stock set without an arc file.
func TestTheDotFieldRedModelFilesRefuseADefinitionThatNamesNoArcMaterial(t *testing.T) {
	for _, m := range dotFieldMaterials {
		files := armModelFiles()
		// Every occurrence of the material goes, so the definition does not name it at all.
		files[modelDefinition] = bytes.ReplaceAll(files[modelDefinition],
			binary.LittleEndian.AppendUint64(nil, m.arc), make([]byte, modelU64Size))
		err := modelStep(t).Apply(modelPack(t, files))
		if err == nil || !strings.Contains(err.Error(), "does not use material") {
			t.Errorf("arc material %016x missing from the definition: error %v, want one naming the material", m.arc, err)
		}
	}
}

func TestTheDotFieldRedModelFilesRefuseAnArcFileTheStockSetDoesNotList(t *testing.T) {
	files := armModelFiles()
	delete(files, modelFileTypes[0])
	if err := modelStep(t).Apply(modelPack(t, files)); err == nil {
		t.Error("a stock set without one of the arc model's files was not refused")
	}
}

// The declared fields read, from the pack, exactly the bytes the step wrote.
func TestTheDotFieldRedModelFieldsReadWhatTheStepWrites(t *testing.T) {
	st := modelStep(t)
	p := modelPack(t, armModelFiles())
	if err := st.Apply(p); err != nil {
		t.Fatal(err)
	}
	if len(st.Writes) != len(modelFileTypes) {
		t.Fatalf("%d declared fields, want %d", len(st.Writes), len(modelFileTypes))
	}
	for i, f := range st.Writes {
		if f.Type != modelFileTypes[i] {
			t.Errorf("declared field %d is of type %016x, want %016x", i, f.Type, modelFileTypes[i])
		}
		for _, rec := range f.Records {
			k := redKey(f.Type, rec)
			if _, changed := p.changes[f.Set][k]; !changed {
				t.Errorf("%s: declares %016x.%016x, which the step did not change", f.Name, f.Type, rec)
			}
			b, err := p.Read(f.Set, k.Type, k.Name)
			if err != nil {
				t.Fatalf("%s: %v", f.Name, err)
			}
			if v, err := f.Read(b); err != nil || !bytes.Equal(v, b) {
				t.Errorf("%s: declared field %x, %v; want the written bytes", f.Name, v, err)
			}
		}
	}
}
