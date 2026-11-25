package main

import (
	"bytes"
	"encoding/binary"
	"fmt"
)

// The DOT FIELD red bubble's model files (#2794). he_is_the_cat's tool
// tools/fix_dot_field.py (82ad7ba) red_assets (:102-121) makes the red model (redModel, CSymbol64("fx_dot_field_bubble"),
// :79) a copy of the arc mine's bubble model (arcModel, :74) in each of its model files (MODEL_TYPES, :75-76: eight types).
// In the model definition (MODEL_DEF, a388ea69e5108f4c, :77) the two arc material ids are replaced by the red copies that
// steps_dot_field_texmat.go makes (:107-111); every other file is the arc's bytes unchanged.
//
// This step writes all eight. The type 0x7b9a4c9fd03f37eb is zero bytes in the shipped arc model (its 635 records of that
// type in stock set 48037dc70b0ecab2 are all zero-size, and the live combat label holds five of them in its empty list). A
// zero-size arc file is written as a zero-size red record (PutEmpty; the set's empty path, B008 7x), not as a body. The
// shipped-data run is stock_steps_test.go's TestTheDotFieldRedModelFilesBuildOverTheShippedData.
//
// Bytes written: eight resources of Sets[0], each named (type, redModel): the arc model file's bytes, and for the
// definition, those bytes with each arc material id replaced by its red copy. A definition that names neither arc material
// is refused, as his tool refuses it (:109-110). The arc model's own files are not changed.
//
// Declared fields (Step.Writes, what the stage82 oracle compares): each of the eight red model files, whole.
//
// Order: no record of this step is written by another step, so it has no After; its materials are read by name and need
// not exist yet, as the definition names them and steps_dot_field_texmat.go writes them.
const dotFieldModelStep = "DOT FIELD red bubble: model files"

// redModelFileCount is the model files the step writes: his eight (fix_dot_field.py:75-76). redModelTypes must hold exactly
// this many (steps_dot_field_model_test.go checks it).
const redModelFileCount = 8

// redModelTypes are the eight model files of the arc bubble's model the step writes (fix_dot_field.py:75-76). The eighth,
// 0x7b9a4c9fd03f37eb, is zero bytes in the shipped arc model (see the header): it is written as a zero-size record.
var redModelTypes = []uint64{
	0x230554bc3beca38c, 0x4e426f88c1b5d7ac, 0x73d312a620da3824, 0x7b9a4c9fd03f37eb,
	0xa388ea69e5108f4c, 0xb7d338793fa37832, 0xc2434c5a99e139ce, 0xe642bfb1abcf76df,
}

// redModelDefinitionType is the file that names the materials (MODEL_DEF, fix_dot_field.py:77).
const redModelDefinitionType uint64 = 0xa388ea69e5108f4c

func init() {
	writes := make([]Field, 0, len(redModelTypes))
	for _, typ := range redModelTypes {
		writes = append(writes, Field{Name: fmt.Sprintf("red bubble model file %016x, whole", typ), Set: Sets[0],
			Type: typ, Records: []uint64{redModel}, Read: wholeModelFile})
	}
	steps = append(steps, Step{Name: dotFieldModelStep, Apply: dotFieldModelFiles, Writes: writes})
}

// wholeModelFile is a declared field of one red model file: all of its bytes.
func wholeModelFile(b []byte) ([]byte, error) { return append([]byte(nil), b...), nil }

// dotFieldModelFiles serves the red model's seven files: each is the arc model's file under the red model's name, and the
// definition takes the red materials. Every body is built before the first is put, so a refusal changes nothing.
func dotFieldModelFiles(p *Pack) error {
	bodies := make(map[uint64][]byte, len(redModelTypes))
	for _, typ := range redModelTypes {
		src, err := p.Read(Sets[0], int64(typ), int64(arcModel))
		if err != nil {
			return err
		}
		body := src
		if typ == redModelDefinitionType {
			if body, err = redModelDefinition(src); err != nil {
				return fmt.Errorf("model definition %016x: %w", typ, err)
			}
		}
		bodies[typ] = body
	}
	for _, typ := range redModelTypes {
		if len(bodies[typ]) == 0 {
			// A zero-size arc file is a zero-size red record (B008 7x): Put refuses an empty body, the empty path does not.
			if err := p.PutEmpty(Sets[0], int64(typ), int64(redModel)); err != nil {
				return err
			}
			continue
		}
		if err := p.Put(Sets[0], int64(typ), int64(redModel), bodies[typ]); err != nil {
			return err
		}
	}
	return nil
}

// redModelDefinition is the arc definition with each arc material id replaced by its red copy (fix_dot_field.py:107-111).
// A material the definition does not name is refused (:109-110).
func redModelDefinition(src []byte) ([]byte, error) {
	out := append([]byte(nil), src...)
	for _, m := range dotFieldMaterials {
		arc := u64Bytes(m.arc)
		if !bytes.Contains(out, arc) {
			return nil, fmt.Errorf("the bubble model does not use material %016x", m.arc)
		}
		out = bytes.ReplaceAll(out, arc, u64Bytes(m.red))
	}
	return out, nil
}

// u64Bytes is v as eight little-endian bytes, the form a material id takes in a model file.
func u64Bytes(v uint64) []byte { return binary.LittleEndian.AppendUint64(nil, v) }
