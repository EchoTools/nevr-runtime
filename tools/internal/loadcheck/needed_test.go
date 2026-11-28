package loadcheck

import (
	"bytes"
	"debug/elf"
	"encoding/binary"
	"errors"
	"strings"
	"testing"
)

const (
	pastEnd         = 1 << 20      // an offset that no file the tests build reaches
	loadAndDynamic  = 2            // the program headers of a library: PT_LOAD and PT_DYNAMIC
	onlyLoad        = 1            // the program headers of a library with no PT_DYNAMIC
	sectionCount    = 4            // the null section, .dynstr, .dynamic and .shstrtab
	loadAlign       = 1            // the p_align of the test libraries' PT_LOAD segment
	ehPhentsize     = 54           // e_phentsize: a field bionic does not read, so a test sets it and expects the library accepted
	highWordBit     = 32           // the bit above the low 32 bits of a DT_NEEDED value, which bionic's get_string does not read
	strSectionIndex = 1            // .dynstr, in the section table the builder writes
	dynSectionIndex = 2            // .dynamic, in that section table
	dynProgIndex    = 1            // PT_DYNAMIC, in the program headers of a library with needs
	halfAlign       = dynAlign / 2 // 4: an offset half of an 8-byte alignment off its boundary
	quarterAlign    = dynAlign / 4 // 2: an offset a quarter of an 8-byte alignment off its boundary
	oddOffset       = 3            // an odd offset, which alignment 1 accepts
	lastBytes       = 2            // how many bytes a range that ends at the end of the file lies in
	halfWordBit     = 16           // a bit inside the low 32 bits: the index it sets is past a small string table, so bionic refuses the library
)

// systemLibs is the system list the tests pass: the twelve libraries the v6.17.0 Quest APK needs from outside itself (ADR 0049,
// acceptance), each of which is in the NDK's API 29 system list.
var systemLibs = []string{
	"libaaudio.so", "libandroid.so", "libc.so", "libdl.so", "libEGL.so", "libGLESv3.so",
	"liblog.so", "libm.so", "libOpenSLES.so", "libstdc++.so", "libvulkan.so", "libz.so",
}

// elfSpec says how a test library is built. The zero value is a valid AArch64 shared object with the needs given; each field
// breaks one thing bionic reads or refuses on the path to the needs, or pins one choice bionic makes among several.
type elfSpec struct {
	needed           []string
	soname           bool // one DT_SONAME before the needs: a name in the table that is not a need
	noSections       bool // no section table
	noDynSection     bool // the .dynamic section is typed SHT_PROGBITS, so there is no SHT_DYNAMIC section
	extraDynSection  bool // a second SHT_DYNAMIC section after the first, with no table: bionic reads the first
	noDynamic        bool // no PT_DYNAMIC segment
	extraPTFirst     bool // a PT_DYNAMIC with zero offset and size before the real one: bionic reads the last
	extraPTLast      bool // a PT_DYNAMIC after the real one whose offset is one past the table: bionic reads it, so refused
	ptOffsetOff      bool // PT_DYNAMIC's offset is one past the .dynamic section's
	ptSizeOff        bool // PT_DYNAMIC's size is one past the .dynamic section's
	padBeforeDyn     int  // bytes of padding before the dynamic table: its offset is then off its 8-byte boundary
	badLink          bool // .dynamic's sh_link names the first index past the section table
	linkNotStrtab    bool // .dynamic's sh_link names a section that is not SHT_STRTAB
	tableCut         bool // the .dynamic section runs past the end of the file (PT_DYNAMIC agrees with it)
	strtabCut        bool // the string table section runs past the end of the file
	compressedStrtab bool // the string table carries SHF_COMPRESSED: bionic maps sh_size bytes and reads them as they are
	dynAtEnd         bool // the .dynamic table is the last thing in the file, so it ends exactly at the end of the file
	emptyTable       bool // a .dynamic table of no entries at all (so no DT_NULL either)
	noNull           bool // the dynamic table has no DT_NULL
	needPastTable    bool // one more DT_NEEDED, whose offset lies past the string table
	unterminated     bool // the last name has no NUL after it
	emptyNeed        bool // one DT_NEEDED naming the empty string
	needAfterNull    bool // one DT_NEEDED after DT_NULL, which the linker never reads
	needHighBit      uint // the bit the first DT_NEEDED's value has set (0: none); bionic reads the index as 32 bits
	padBeforeStr     int  // bytes of padding before the string table: its offset is then odd
	partialNull      bool // a DT_NULL tag alone after the last whole entry, which the section's size cuts off; use with noNull
	cutNeed          bool // a DT_NEEDED tag alone after the last whole entry, its value cut off by the section's size; use with noNull
}

// elfSection is one ELF64 section header.
type elfSection struct {
	name, typ        uint32
	flags, off, size uint64
	link             uint32
	align, entsize   uint64
}

func appendSection(b []byte, s elfSection) []byte {
	b = binary.LittleEndian.AppendUint32(b, s.name)
	b = binary.LittleEndian.AppendUint32(b, s.typ)
	b = binary.LittleEndian.AppendUint64(b, s.flags)
	b = binary.LittleEndian.AppendUint64(b, 0) // sh_addr
	b = binary.LittleEndian.AppendUint64(b, s.off)
	b = binary.LittleEndian.AppendUint64(b, s.size)
	b = binary.LittleEndian.AppendUint32(b, s.link)
	b = binary.LittleEndian.AppendUint32(b, 0) // sh_info
	b = binary.LittleEndian.AppendUint64(b, s.align)
	return binary.LittleEndian.AppendUint64(b, s.entsize)
}

func appendProg(b []byte, typ elf.ProgType, flags elf.ProgFlag, off, vaddr, filesz, memsz, align uint64) []byte {
	b = binary.LittleEndian.AppendUint32(b, uint32(typ))
	b = binary.LittleEndian.AppendUint32(b, uint32(flags))
	b = binary.LittleEndian.AppendUint64(b, off)
	b = binary.LittleEndian.AppendUint64(b, vaddr)
	b = binary.LittleEndian.AppendUint64(b, 0) // p_paddr
	b = binary.LittleEndian.AppendUint64(b, filesz)
	b = binary.LittleEndian.AppendUint64(b, memsz)
	return binary.LittleEndian.AppendUint64(b, align)
}

// fileHeader is the ELF64 file header of a valid AArch64 shared object with the given tables.
func fileHeader(phnum uint16, shoff uint64, shnum, shstrndx uint16) []byte {
	ident := make([]byte, elf.EI_NIDENT)
	copy(ident, elf.ELFMAG)
	ident[elf.EI_CLASS] = byte(elf.ELFCLASS64)
	ident[elf.EI_DATA] = byte(elf.ELFDATA2LSB)
	ident[elf.EI_VERSION] = byte(elf.EV_CURRENT)
	b := ident
	b = binary.LittleEndian.AppendUint16(b, uint16(elf.ET_DYN))
	b = binary.LittleEndian.AppendUint16(b, uint16(elf.EM_AARCH64))
	b = binary.LittleEndian.AppendUint32(b, uint32(elf.EV_CURRENT))
	b = binary.LittleEndian.AppendUint64(b, 0) // e_entry
	b = binary.LittleEndian.AppendUint64(b, ehdrBytes)
	b = binary.LittleEndian.AppendUint64(b, shoff)
	b = binary.LittleEndian.AppendUint32(b, 0) // e_flags
	b = binary.LittleEndian.AppendUint16(b, ehdrBytes)
	b = binary.LittleEndian.AppendUint16(b, phdrBytes)
	b = binary.LittleEndian.AppendUint16(b, phnum)
	b = binary.LittleEndian.AppendUint16(b, shdrBytes)
	b = binary.LittleEndian.AppendUint16(b, shnum)
	return binary.LittleEndian.AppendUint16(b, shstrndx)
}

func appendDyn(b []byte, tag elf.DynTag, val uint64) []byte {
	b = binary.LittleEndian.AppendUint64(b, uint64(tag))
	return binary.LittleEndian.AppendUint64(b, val)
}

// dynamicTable returns the string table and the dynamic table the spec describes; the dynamic table's values are offsets into
// the string table.
func dynamicTable(s elfSpec) (dynstr, dyn []byte) {
	dynstr = []byte{0}
	addName := func(name string) uint64 {
		off := uint64(len(dynstr))
		dynstr = append(dynstr, name...)
		dynstr = append(dynstr, 0)
		return off
	}
	if s.emptyTable {
		return dynstr, nil
	}
	if s.soname {
		dyn = appendDyn(dyn, elf.DT_SONAME, addName("libself.so"))
	}
	for i, n := range s.needed {
		val := addName(n)
		if s.needHighBit != 0 && i == 0 {
			val |= 1 << s.needHighBit
		}
		dyn = appendDyn(dyn, elf.DT_NEEDED, val)
	}
	if s.emptyNeed {
		dyn = appendDyn(dyn, elf.DT_NEEDED, 0) // offset 0 is the empty string
	}
	if s.needPastTable {
		dyn = appendDyn(dyn, elf.DT_NEEDED, uint64(len(dynstr)+pastEnd))
	}
	if s.partialNull {
		dyn = binary.LittleEndian.AppendUint64(dyn, uint64(elf.DT_NULL)) // the tag alone, after the last whole entry
	}
	if s.cutNeed {
		dyn = binary.LittleEndian.AppendUint64(dyn, uint64(elf.DT_NEEDED)) // the tag alone, its value cut off
	}
	if !s.noNull {
		dyn = appendDyn(dyn, elf.DT_NULL, 0)
		if s.needAfterNull {
			dyn = appendDyn(dyn, elf.DT_NEEDED, addName("libignored.so"))
		}
	}
	if s.unterminated {
		dynstr = dynstr[:len(dynstr)-1] // the last name loses its NUL
	}
	return dynstr, dyn
}

// build writes the library the spec describes. Its PT_LOAD segment maps the whole file at the file's own offsets.
func build(s elfSpec) []byte {
	dynstr, dyn := dynamicTable(s)
	shstr := []byte("\x00.dynstr\x00.dynamic\x00.shstrtab\x00")
	if s.noSections {
		shstr = nil
	}

	phnum := onlyLoad
	if !s.noDynamic {
		phnum = loadAndDynamic
		if s.extraPTFirst {
			phnum++
		}
		if s.extraPTLast {
			phnum++
		}
	}
	bodyStart := ehdrBytes + phnum*phdrBytes

	secCount := sectionCount
	if s.extraDynSection {
		secCount++
	}
	secBytes := 0
	if !s.noSections {
		secBytes = secCount * shdrBytes
	}
	pad := func(n int) int { return (n + dynAlign - 1) / dynAlign * dynAlign }

	// The layout: by default the string table, the dynamic table, the section names and the section table, in that order;
	// with dynAtEnd the section table, the section names, the string table and the dynamic table, so the table ends the file.
	var strOff, dynOff, shstrOff, secOff, total int
	if !s.dynAtEnd {
		strOff = bodyStart + s.padBeforeStr
		dynOff = pad(strOff+len(dynstr)) + s.padBeforeDyn
		shstrOff = dynOff + len(dyn)
		secOff = pad(shstrOff + len(shstr))
		total = secOff + secBytes
	} else {
		secOff = bodyStart
		shstrOff = secOff + secBytes
		strOff = pad(shstrOff+len(shstr)) + s.padBeforeStr
		dynOff = pad(strOff+len(dynstr)) + s.padBeforeDyn
		total = dynOff + len(dyn)
	}

	dynSize := uint64(len(dyn))
	if s.tableCut {
		dynSize += pastEnd
	}
	strSize := uint64(len(dynstr))
	if s.strtabCut {
		strSize += pastEnd
	}

	var shoff uint64
	var shnum, shstrndx uint16
	var sections []elfSection
	if !s.noSections {
		nameOf := func(name string) uint32 { return uint32(bytes.Index(shstr, []byte(name))) }
		strType := elf.SHT_STRTAB
		if s.linkNotStrtab {
			strType = elf.SHT_PROGBITS
		}
		dynType := elf.SHT_DYNAMIC
		if s.noDynSection {
			dynType = elf.SHT_PROGBITS
		}
		link := uint32(1)
		if s.badLink {
			link = uint32(secCount) // the first index past the section table
		}
		sections = []elfSection{
			{},
			{name: nameOf(".dynstr\x00"), typ: uint32(strType), off: uint64(strOff), size: strSize, align: 1},
			{name: nameOf(".dynamic\x00"), typ: uint32(dynType), flags: uint64(elf.SHF_ALLOC), off: uint64(dynOff),
				size: dynSize, link: link, align: dynAlign, entsize: dynEntryBytes},
		}
		if s.compressedStrtab {
			sections[1].flags = uint64(elf.SHF_COMPRESSED)
		}
		if s.extraDynSection {
			sections = append(sections, elfSection{name: nameOf(".dynamic\x00"), typ: uint32(elf.SHT_DYNAMIC),
				link: 1, align: dynAlign, entsize: dynEntryBytes})
		}
		sections = append(sections, elfSection{name: nameOf(".shstrtab\x00"), typ: uint32(elf.SHT_STRTAB),
			off: uint64(shstrOff), size: uint64(len(shstr)), align: 1})
		shoff = uint64(secOff)
		shnum = uint16(len(sections))
		shstrndx = shnum - 1
	}

	var phdrs []byte
	phdrs = appendProg(phdrs, elf.PT_LOAD, elf.PF_R|elf.PF_W, 0, 0, uint64(total), uint64(total), loadAlign)
	if !s.noDynamic {
		ptOff, ptSize := uint64(dynOff), dynSize
		if s.ptOffsetOff {
			ptOff++
		}
		if s.ptSizeOff {
			ptSize++
		}
		if s.extraPTFirst {
			phdrs = appendProg(phdrs, elf.PT_DYNAMIC, elf.PF_R|elf.PF_W, 0, 0, 0, 0, dynAlign)
		}
		phdrs = appendProg(phdrs, elf.PT_DYNAMIC, elf.PF_R|elf.PF_W, ptOff, ptOff, ptSize, ptSize, dynAlign)
		if s.extraPTLast {
			phdrs = appendProg(phdrs, elf.PT_DYNAMIC, elf.PF_R|elf.PF_W, uint64(dynOff)+1, uint64(dynOff)+1,
				dynSize, dynSize, dynAlign)
		}
	}

	out := make([]byte, total)
	copy(out, fileHeader(uint16(phnum), shoff, shnum, shstrndx))
	copy(out[ehdrBytes:], phdrs)
	copy(out[strOff:], dynstr)
	copy(out[dynOff:], dyn)
	copy(out[shstrOff:], shstr)
	for i, sec := range sections {
		copy(out[secOff+i*shdrBytes:], appendSection(nil, sec))
	}
	return out
}

// patched is the library the spec describes with the bytes at off replaced by vals.
func patched(s elfSpec, off int, vals ...byte) []byte {
	b := build(s)
	copy(b[off:], vals)
	return b
}

// patchedU16 is the library the spec describes with the 16-bit field at off set to v.
func patchedU16(s elfSpec, off int, v uint16) []byte {
	b := build(s)
	binary.LittleEndian.PutUint16(b[off:], v)
	return b
}

// patchedU32 is the library the spec describes with the 32-bit field at off set to v.
func patchedU32(s elfSpec, off int, v uint32) []byte {
	b := build(s)
	binary.LittleEndian.PutUint32(b[off:], v)
	return b
}

// patchedU64Add is the library the spec describes with the 64-bit field at off increased by d.
func patchedU64Add(s elfSpec, off int, d uint64) []byte {
	b := build(s)
	binary.LittleEndian.PutUint64(b[off:], binary.LittleEndian.Uint64(b[off:])+d)
	return b
}

// setSectionOffset is the library with the sh_offset of section idx set to off. The section table is where the file header says.
func setSectionOffset(b []byte, idx int, off uint64) []byte {
	shoff := binary.LittleEndian.Uint64(b[ehShoff:])
	binary.LittleEndian.PutUint64(b[shoff+uint64(idx)*shdrBytes+shOffset:], off)
	return b
}

// setProgOffset is the library with the p_offset of program header idx set to off.
func setProgOffset(b []byte, idx int, off uint64) []byte {
	binary.LittleEndian.PutUint64(b[ehdrBytes+idx*phdrBytes+phOffset:], off)
	return b
}

// dynamicAtOffsetZero is the library the spec describes with its .dynamic section and its PT_DYNAMIC header at offset 0: the
// offset bionic's CheckFileRange refuses, with the two agreeing so that the check that compares them passes.
func dynamicAtOffsetZero(s elfSpec) []byte {
	return setProgOffset(setSectionOffset(build(s), dynSectionIndex, 0), dynProgIndex, 0)
}

// elfWithNeeded is a library whose DT_NEEDED list is the names given.
func elfWithNeeded(names ...string) []byte {
	return build(elfSpec{needed: names})
}

// apk is a set whose entries are the map's keys, with the map's values as their bytes.
func apk(entries map[string][]byte) Set {
	set := Set{Files: entries}
	for name := range entries {
		set.Entries = append(set.Entries, name)
	}
	return set
}

// wantLines compares the printed lines of got with want, in order.
func wantLines(t *testing.T, got []Line, want ...string) {
	t.Helper()
	var g []string
	for _, l := range got {
		g = append(g, l.String())
	}
	if strings.Join(g, "\n") != strings.Join(want, "\n") {
		t.Fatalf("lines:\n got:\n%s\n want:\n%s", strings.Join(g, "\n"), strings.Join(want, "\n"))
	}
}

// TestRangesAsBionicCheckFileRange: bionic's CheckFileRange decides a range of a file mapped at offset 0: it does not start at
// offset 0 or at the end of the file, it ends inside the file, and its offset is aligned.
func TestRangesAsBionicCheckFileRange(t *testing.T) {
	const fileSize = 100
	const halfFile = fileSize / 2
	cases := []struct {
		name             string
		off, size, align uint64
		want             bool
	}{
		{"offset 0 is refused, even with size 0", 0, 0, 1, false},
		{"a range that starts at the last byte", fileSize - 1, 0, 1, true},
		{"a range that starts at the end of the file is refused, even with size 0", fileSize, 0, 1, false},
		{"a range that ends at the end of the file", fileSize - lastBytes, lastBytes, 1, true},
		{"a range one byte past the end of the file", fileSize - lastBytes, lastBytes + 1, 1, false},
		{"a size that cannot fit, without wrapping", halfFile, ^uint64(0), 1, false},
		{"an 8-aligned table", dynAlign, dynAlign, dynAlign, true},
		{"a table at offset 4 is not 8-aligned", halfAlign, dynAlign, dynAlign, false},
		{"a table at offset 2 is not 8-aligned", quarterAlign, dynAlign, dynAlign, false},
		{"alignment 1 accepts an odd offset", oddOffset, 1, 1, true},
	}
	for _, c := range cases {
		t.Run(strings.ReplaceAll(c.name, " ", "_"), func(t *testing.T) {
			if got := tableFits(fileSize, c.off, c.size, c.align); got != c.want {
				t.Fatalf("tableFits(%d, %d, %d) = %v, want %v", c.off, c.size, c.align, got, c.want)
			}
		})
	}
}

// TestHeaderFieldsAsBionicReadsThem: each header field bionic checks makes its library refused, and each field bionic does not
// read leaves it accepted. Each case differs from a valid library in that field alone.
func TestHeaderFieldsAsBionicReadsThem(t *testing.T) {
	base := elfSpec{needed: []string{"libc.so"}}
	cases := []struct {
		name string
		file []byte
		want error // nil: bionic accepts the library, and its needs are read
	}{
		{"bad magic", patched(base, 0, 0), errMagic},
		{"ELFCLASS32", patched(base, int(elf.EI_CLASS), byte(elf.ELFCLASS32)), errClass},
		{"big-endian", patched(base, int(elf.EI_DATA), byte(elf.ELFDATA2MSB)), errData},
		{"e_type ET_EXEC", patchedU16(base, ehType, uint16(elf.ET_EXEC)), errType},
		{"e_machine EM_386", patchedU16(base, ehMachine, uint16(elf.EM_386)), errMachine},
		{"e_version one past EV_CURRENT", patchedU32(base, ehVersion, uint32(elf.EV_CURRENT)+1), errVersion},
		{"e_shentsize 0", patchedU16(base, ehShentsize, 0), errShentsize},
		{"e_shstrndx 0", patchedU16(base, ehShstrndx, 0), errShstrndx},
		{"e_phnum 0", patchedU16(base, ehPhnum, 0), errPhnum},
		{"e_phnum one past the 64 KiB table", patchedU16(base, ehPhnum, maxPhdrs+1), errPhnum},
		{"e_phnum at the 64 KiB table, which then lies past the file", patchedU16(base, ehPhnum, maxPhdrs), errPhdrRange},
		{"e_shnum 0", patchedU16(base, ehShnum, 0), errNoSections},
		{"e_phoff misaligned", patchedU64Add(base, ehPhoff, halfAlign), errPhdrRange},
		// The section table of the fixture ends the file, so the offset moves back by 4 (-4 mod 2^64): the table then lies in the
		// file, and only its misalignment can refuse it.
		{"e_shoff misaligned", patchedU64Add(base, ehShoff, ^uint64(halfAlign-1)), errShdrRange},
		{"e_ident version byte one past EV_CURRENT: bionic reads e_version, not this byte", patched(base, int(elf.EI_VERSION), byte(elf.EV_CURRENT)+1), nil},
		{"e_phentsize 0: bionic uses sizeof(Phdr), not this field", patchedU16(base, ehPhentsize, 0), nil},
	}
	for _, c := range cases {
		t.Run(strings.ReplaceAll(c.name, " ", "_"), func(t *testing.T) {
			got, err := dtNeeded(c.file)
			if c.want == nil {
				if err != nil {
					t.Fatalf("dtNeeded error = %v, want none", err)
				}
				if strings.Join(got, ",") != "libc.so" {
					t.Fatalf("needs = %q, want libc.so", got)
				}
				return
			}
			if !errors.Is(err, c.want) {
				t.Fatalf("dtNeeded error = %v, want %v", err, c.want)
			}
		})
	}
}

// TestBuiltELFListsItsNeeds: the test's own builder gives back the names it was built with, read the way the rule reads them.
func TestBuiltELFListsItsNeeds(t *testing.T) {
	got, err := dtNeeded(elfWithNeeded("libc.so", "libEGL.so"))
	if err != nil {
		t.Fatalf("dtNeeded: %v", err)
	}
	if strings.Join(got, ",") != "libc.so,libEGL.so" {
		t.Fatalf("needs = %q, want libc.so and libEGL.so", got)
	}
}

// TestCompressedStrtabReadAsBionicDoes: bionic maps the string table's sh_size bytes whatever its flags say, so a table flagged
// SHF_COMPRESSED is read as it is, and the needs come out.
func TestCompressedStrtabReadAsBionicDoes(t *testing.T) {
	got, err := dtNeeded(build(elfSpec{needed: []string{"libc.so"}, compressedStrtab: true}))
	if err != nil {
		t.Fatalf("dtNeeded: %v", err)
	}
	if strings.Join(got, ",") != "libc.so" {
		t.Fatalf("needs = %q, want libc.so", got)
	}
}

// TestNeedIndexIsItsLowWordAsBionicReadsIt: bionic's get_string takes an ElfW(Word) index (linker/linker.cpp:1201 hands it d_val,
// and the NDK's Elf64_Word is 32 bits), so a DT_NEEDED value with bits above the low word names the string at its low word.
func TestNeedIndexIsItsLowWordAsBionicReadsIt(t *testing.T) {
	got, err := dtNeeded(build(elfSpec{needed: []string{"libc.so"}, needHighBit: highWordBit}))
	if err != nil {
		t.Fatalf("dtNeeded: %v", err)
	}
	if strings.Join(got, ",") != "libc.so" {
		t.Fatalf("needs = %q, want libc.so", got)
	}
}

// TestStringTableAtOddOffsetIsRead: bionic checks the string table with alignof(char), which every offset meets
// (linker_phdr.cpp:459-463), so a string table at an odd offset is read and its needs come out.
func TestStringTableAtOddOffsetIsRead(t *testing.T) {
	file := build(elfSpec{needed: []string{"libc.so"}, padBeforeStr: 1})
	_, secs, err := readTables(file)
	if err != nil {
		t.Fatalf("readTables: %v", err)
	}
	if secs[strSectionIndex].off&1 == 0 {
		t.Fatalf("the fixture's string table is at offset %d, not an odd one", secs[strSectionIndex].off)
	}
	got, err := dtNeeded(file)
	if err != nil {
		t.Fatalf("dtNeeded: %v", err)
	}
	if strings.Join(got, ",") != "libc.so" {
		t.Fatalf("needs = %q, want libc.so", got)
	}
}

// TestNullTagInACutEntryIsRead: bionic reads the d_tag of each entry until DT_NULL, with no bound (linker.a10.cpp:1199), so a
// DT_NULL tag that the section's size cuts off ends the list, and the needs before it come out.
func TestNullTagInACutEntryIsRead(t *testing.T) {
	file := build(elfSpec{needed: []string{"libc.so"}, noNull: true, partialNull: true})
	_, secs, err := readTables(file)
	if err != nil {
		t.Fatalf("readTables: %v", err)
	}
	if secs[dynSectionIndex].size%dynEntryBytes == 0 {
		t.Fatalf("the fixture's .dynamic section is a whole number of entries (%d bytes)", secs[dynSectionIndex].size)
	}
	got, err := dtNeeded(file)
	if err != nil {
		t.Fatalf("dtNeeded: %v", err)
	}
	if strings.Join(got, ",") != "libc.so" {
		t.Fatalf("needs = %q, want libc.so", got)
	}
}

// TestNeededAfterDTNullIsNotRead: the linker stops at DT_NULL, so an entry after it is not a need.
func TestNeededAfterDTNullIsNotRead(t *testing.T) {
	got, err := dtNeeded(build(elfSpec{needed: []string{"libc.so"}, needAfterNull: true}))
	if err != nil {
		t.Fatalf("dtNeeded: %v", err)
	}
	if strings.Join(got, ",") != "libc.so" {
		t.Fatalf("needs = %q, want only libc.so", got)
	}
}

// TestSonameIsNotANeed: a DT_SONAME entry names the library itself, not a library it needs.
func TestSonameIsNotANeed(t *testing.T) {
	got, err := dtNeeded(build(elfSpec{needed: []string{"libc.so"}, soname: true}))
	if err != nil {
		t.Fatalf("dtNeeded: %v", err)
	}
	if strings.Join(got, ",") != "libc.so" {
		t.Fatalf("needs = %q, want only libc.so", got)
	}
}

// TestFirstSHTDynamicIsRead: with two SHT_DYNAMIC sections, bionic checks and reads the first one, so a second one that holds no
// table does not refuse the library.
func TestFirstSHTDynamicIsRead(t *testing.T) {
	got, err := dtNeeded(build(elfSpec{needed: []string{"libc.so"}, extraDynSection: true}))
	if err != nil {
		t.Fatalf("dtNeeded: %v", err)
	}
	if strings.Join(got, ",") != "libc.so" {
		t.Fatalf("needs = %q, want only libc.so", got)
	}
}

// TestLastPTDynamicIsCompared: with two PT_DYNAMIC headers, bionic compares the section with the last, so a zero header ahead of
// the real one does not refuse the library.
func TestLastPTDynamicIsCompared(t *testing.T) {
	got, err := dtNeeded(build(elfSpec{needed: []string{"libc.so"}, extraPTFirst: true}))
	if err != nil {
		t.Fatalf("dtNeeded: %v", err)
	}
	if strings.Join(got, ",") != "libc.so" {
		t.Fatalf("needs = %q, want only libc.so", got)
	}
}

// TestTableEndingTheFileIsRead: a dynamic table that ends exactly at the end of the file is in the file, and its needs are read.
func TestTableEndingTheFileIsRead(t *testing.T) {
	file := build(elfSpec{needed: []string{"libc.so"}, dynAtEnd: true})
	_, secs, err := readTables(file)
	if err != nil {
		t.Fatalf("readTables: %v", err)
	}
	var dyn *shdr
	for i := range secs {
		if elf.SectionType(secs[i].typ) == elf.SHT_DYNAMIC {
			dyn = &secs[i]
			break
		}
	}
	if dyn == nil || dyn.off+dyn.size != uint64(len(file)) {
		t.Fatalf("the fixture's .dynamic section does not end the file")
	}
	got, err := dtNeeded(file)
	if err != nil {
		t.Fatalf("dtNeeded: %v", err)
	}
	if strings.Join(got, ",") != "libc.so" {
		t.Fatalf("needs = %q, want only libc.so", got)
	}
}

// TestRefusalReasons: each refusal of the reader is its own error, so a refusal read for another reason is a different failure.
func TestRefusalReasons(t *testing.T) {
	const libc = "libc.so"
	cases := []struct {
		name string
		file []byte
		want error
	}{
		{"no section table: e_shstrndx 0", build(elfSpec{needed: []string{libc}, noSections: true}), errShstrndx},
		{"no section table, e_shstrndx set", patchedU16(elfSpec{needed: []string{libc}, noSections: true}, ehShstrndx, 1), errNoSections},
		{"no SHT_DYNAMIC section", build(elfSpec{needed: []string{libc}, noDynSection: true}), errDynamic},
		{"no PT_DYNAMIC segment", build(elfSpec{needed: []string{libc}, noDynamic: true}), errDynamic},
		{"PT_DYNAMIC offset differs", build(elfSpec{needed: []string{libc}, ptOffsetOff: true}), errDynamic},
		{"PT_DYNAMIC size differs", build(elfSpec{needed: []string{libc}, ptSizeOff: true}), errDynamic},
		{"last PT_DYNAMIC differs", build(elfSpec{needed: []string{libc}, extraPTLast: true}), errDynamic},
		{"dynamic table 1 byte off its boundary", build(elfSpec{needed: []string{libc}, padBeforeDyn: 1}), errAlign},
		{"dynamic table 4 bytes off its boundary", build(elfSpec{needed: []string{libc}, padBeforeDyn: halfAlign}), errAlign},
		{"dynamic table at offset 0", dynamicAtOffsetZero(elfSpec{needed: []string{libc}}), errOutOfFile},
		{"string table at offset 0", setSectionOffset(build(elfSpec{needed: []string{libc}}), strSectionIndex, 0), errOutOfFile},
		{"sh_link names the first index past the section table", build(elfSpec{needed: []string{libc}, badLink: true}), errLink},
		{"sh_link not SHT_STRTAB", build(elfSpec{needed: []string{libc}, linkNotStrtab: true}), errLink},
		{"dynamic section past the file", build(elfSpec{needed: []string{libc}, tableCut: true}), errOutOfFile},
		{"string table past the file", build(elfSpec{needed: []string{libc}, strtabCut: true}), errOutOfFile},
		{"zero-size table at the end of the file", build(elfSpec{emptyTable: true, dynAtEnd: true}), errOutOfFile},
		{"zero-size table before the end of the file", build(elfSpec{emptyTable: true}), errNoNull},
		{"no DT_NULL", build(elfSpec{needed: []string{libc}, noNull: true}), errNoNull},
		{"DT_NEEDED tag cut by the end of the section", build(elfSpec{needed: []string{libc}, noNull: true, cutNeed: true}), errCutNeed},
		{"need past the string table", build(elfSpec{needed: []string{libc}, needPastTable: true}), errName},
		{"need index with bit 16 set runs past the string table: bionic reads all 32 bits", build(elfSpec{needed: []string{libc}, needHighBit: halfWordBit}), errName},
		{"need without its NUL", build(elfSpec{needed: []string{libc}, unterminated: true}), errName},
		{"empty need", build(elfSpec{needed: []string{libc}, emptyNeed: true}), errName},
	}
	for _, c := range cases {
		t.Run(strings.ReplaceAll(c.name, " ", "_"), func(t *testing.T) {
			_, err := dtNeeded(c.file)
			if !errors.Is(err, c.want) {
				t.Fatalf("dtNeeded error = %v, want %v", err, c.want)
			}
		})
	}
}

// TestRefusedLibrariesAreUnreadable: each refusal of the reader on the path to the needs, bionic's own or the rule's, is one UNREADABLE line for its library.
func TestRefusedLibrariesAreUnreadable(t *testing.T) {
	cases := []struct {
		name string
		spec elfSpec
	}{
		{"no section table", elfSpec{needed: []string{"libc.so"}, noSections: true}},
		{"no SHT_DYNAMIC section", elfSpec{needed: []string{"libc.so"}, noDynSection: true}},
		{"no PT_DYNAMIC segment", elfSpec{needed: []string{"libc.so"}, noDynamic: true}},
		{"PT_DYNAMIC offset differs", elfSpec{needed: []string{"libc.so"}, ptOffsetOff: true}},
		{"PT_DYNAMIC size differs", elfSpec{needed: []string{"libc.so"}, ptSizeOff: true}},
		{"last PT_DYNAMIC differs", elfSpec{needed: []string{"libc.so"}, extraPTLast: true}},
		{"dynamic table misaligned", elfSpec{needed: []string{"libc.so"}, padBeforeDyn: 1}},
		{"sh_link names no section", elfSpec{needed: []string{"libc.so"}, badLink: true}},
		{"sh_link not SHT_STRTAB", elfSpec{needed: []string{"libc.so"}, linkNotStrtab: true}},
		{"dynamic section past the file", elfSpec{needed: []string{"libc.so"}, tableCut: true}},
		{"string table past the file", elfSpec{needed: []string{"libc.so"}, strtabCut: true}},
		{"no DT_NULL", elfSpec{needed: []string{"libc.so"}, noNull: true}},
		{"need past the string table", elfSpec{needed: []string{"libc.so"}, needPastTable: true}},
		{"need without its NUL", elfSpec{needed: []string{"libc.so"}, unterminated: true}},
		{"empty need", elfSpec{needed: []string{"libc.so"}, emptyNeed: true}},
	}
	for _, c := range cases {
		t.Run(strings.ReplaceAll(c.name, " ", "_"), func(t *testing.T) {
			set := apk(map[string][]byte{LibDir + "libbad.so": build(c.spec)})
			wantLines(t, CheckNeeded(set, systemLibs), "UNREADABLE android-arm64 needed lib/arm64-v8a/libbad.so")
		})
	}
}

// TestNeededSystemLibrariesResolve: every need of the registering library is a system library in the list.
func TestNeededSystemLibrariesResolve(t *testing.T) {
	set := apk(map[string][]byte{
		RegistrarEntry: elfWithNeeded("libc.so", "libEGL.so", "libGLESv3.so"),
	})
	wantLines(t, CheckNeeded(set, systemLibs))
}

// TestNeededAPKLibraryResolves: a need that names another ELF library of the APK resolves, and that library is read too: its own
// need is checked (TestClosureNamesTheNeedingLibrary).
func TestNeededAPKLibraryResolves(t *testing.T) {
	set := apk(map[string][]byte{
		LibDir + "libA.so": elfWithNeeded("libB.so"),
		LibDir + "libB.so": elfWithNeeded("libc.so"),
	})
	wantLines(t, CheckNeeded(set, systemLibs))
}

// TestMissingNeededLibraryUnresolved: a need that is neither in the APK nor in the system list is one UNRESOLVED line naming
// the library that needs it.
func TestMissingNeededLibraryUnresolved(t *testing.T) {
	set := apk(map[string][]byte{
		LibDir + "libA.so": elfWithNeeded("libgone.so"),
	})
	wantLines(t, CheckNeeded(set, systemLibs),
		"UNRESOLVED android-arm64 needed libgone.so needed_by=lib/arm64-v8a/libA.so:DT_NEEDED looked_in=apk:lib/arm64-v8a/,system")
}

// TestRepeatedNeedGivesALinePerEntry: a library that names one missing need twice gets two lines, one for each DT_NEEDED entry,
// as bionic loads each entry. The rule does not dedupe, and this test is what keeps a dedupe from passing unnoticed.
func TestRepeatedNeedGivesALinePerEntry(t *testing.T) {
	set := apk(map[string][]byte{
		LibDir + "libA.so": elfWithNeeded("libgone.so", "libgone.so"),
	})
	const line = "UNRESOLVED android-arm64 needed libgone.so needed_by=lib/arm64-v8a/libA.so:DT_NEEDED looked_in=apk:lib/arm64-v8a/,system"
	wantLines(t, CheckNeeded(set, systemLibs), line, line)
}

// TestNeededDataEntryUnresolved: a need that names a data entry of the APK (empty, not an ELF file) does not resolve.
func TestNeededDataEntryUnresolved(t *testing.T) {
	set := apk(map[string][]byte{
		LibDir + "libA.so":                  elfWithNeeded("libnevr_build_variant.so"),
		LibDir + "libnevr_build_variant.so": []byte{},
	})
	wantLines(t, CheckNeeded(set, systemLibs),
		"UNRESOLVED android-arm64 needed libnevr_build_variant.so needed_by=lib/arm64-v8a/libA.so:DT_NEEDED looked_in=apk:lib/arm64-v8a/,system")
}

// TestDataEntryIsNotWalked: an entry that is not an ELF file is never a DT_NEEDED source, so its bytes are not read.
func TestDataEntryIsNotWalked(t *testing.T) {
	set := apk(map[string][]byte{
		LibDir + "libnevr_plugin_manifest.so": []byte("not an ELF file"),
	})
	wantLines(t, CheckNeeded(set, systemLibs))
}

// TestUnreadableELFRefused: an ELF file that cannot be read at all is one UNREADABLE line naming the entry.
func TestUnreadableELFRefused(t *testing.T) {
	set := apk(map[string][]byte{
		LibDir + "libbad.so": []byte(elf.ELFMAG),
	})
	wantLines(t, CheckNeeded(set, systemLibs), "UNREADABLE android-arm64 needed lib/arm64-v8a/libbad.so")
}

// TestClosureNamesTheNeedingLibrary: a need of a library the APK holds is walked as that library's own, and the line names it.
func TestClosureNamesTheNeedingLibrary(t *testing.T) {
	set := apk(map[string][]byte{
		LibDir + "libA.so": elfWithNeeded("libB.so"),
		LibDir + "libB.so": elfWithNeeded("libgone.so"),
	})
	wantLines(t, CheckNeeded(set, systemLibs),
		"UNRESOLVED android-arm64 needed libgone.so needed_by=lib/arm64-v8a/libB.so:DT_NEEDED looked_in=apk:lib/arm64-v8a/,system")
}

// TestSystemNameMatchesTheSoname: a need matches a system name exactly; the name without its .so is not that library.
func TestSystemNameMatchesTheSoname(t *testing.T) {
	set := apk(map[string][]byte{
		LibDir + "libA.so": elfWithNeeded("libc"),
	})
	wantLines(t, CheckNeeded(set, systemLibs),
		"UNRESOLVED android-arm64 needed libc needed_by=lib/arm64-v8a/libA.so:DT_NEEDED looked_in=apk:lib/arm64-v8a/,system")
}

// TestOnlySharedObjectsOfTheDirectoryAreRoots: an ELF file outside LibDir, or in it without the .so suffix, is not a root, and no
// need names it here, so its own needs are not read.
func TestOnlySharedObjectsOfTheDirectoryAreRoots(t *testing.T) {
	set := apk(map[string][]byte{
		LibDir + "helper": elfWithNeeded("libgone.so"),
		"assets/lib.so":   elfWithNeeded("libgone.so"),
		"libtop.so":       elfWithNeeded("libgone.so"),
	})
	wantLines(t, CheckNeeded(set, systemLibs))
}

// TestSubdirectoryNotWalked: a shared object in a subdirectory of LibDir is not loaded from the native directory, so it is not a root.
func TestSubdirectoryNotWalked(t *testing.T) {
	set := apk(map[string][]byte{
		LibDir + "sub/x.so": elfWithNeeded("libgone.so"),
	})
	wantLines(t, CheckNeeded(set, systemLibs))
}

// TestClosureWalksALibraryWithoutSO: a library the APK holds under a name without .so is walked when a need names it, and its own
// need is reported.
func TestClosureWalksALibraryWithoutSO(t *testing.T) {
	set := apk(map[string][]byte{
		LibDir + "libA.so": elfWithNeeded("helper"),
		LibDir + "helper":  elfWithNeeded("libgone.so"),
	})
	wantLines(t, CheckNeeded(set, systemLibs),
		"UNRESOLVED android-arm64 needed libgone.so needed_by=lib/arm64-v8a/helper:DT_NEEDED looked_in=apk:lib/arm64-v8a/,system")
}

// TestSharedNeedWalkedOnce: two libraries that need the same library walk it once, so its own need is reported once.
func TestSharedNeedWalkedOnce(t *testing.T) {
	set := apk(map[string][]byte{
		LibDir + "libA.so": elfWithNeeded("helper"),
		LibDir + "libB.so": elfWithNeeded("helper"),
		LibDir + "helper":  elfWithNeeded("libgone.so"),
	})
	wantLines(t, CheckNeeded(set, systemLibs),
		"UNRESOLVED android-arm64 needed libgone.so needed_by=lib/arm64-v8a/helper:DT_NEEDED looked_in=apk:lib/arm64-v8a/,system")
}

// TestDuplicateEntryNameWalkedOnce: a zip may list one name twice; the library is read once, so its line is printed once.
func TestDuplicateEntryNameWalkedOnce(t *testing.T) {
	set := Set{
		Entries: []string{LibDir + "libA.so", LibDir + "libA.so"},
		Files:   map[string][]byte{LibDir + "libA.so": elfWithNeeded("libgone.so")},
	}
	wantLines(t, CheckNeeded(set, systemLibs),
		"UNRESOLVED android-arm64 needed libgone.so needed_by=lib/arm64-v8a/libA.so:DT_NEEDED looked_in=apk:lib/arm64-v8a/,system")
}

// TestNeedCycleTerminates: two libraries that need each other are walked once each, and the walk ends.
func TestNeedCycleTerminates(t *testing.T) {
	set := apk(map[string][]byte{
		LibDir + "libA.so": elfWithNeeded("libB.so"),
		LibDir + "libB.so": elfWithNeeded("libA.so"),
	})
	wantLines(t, CheckNeeded(set, systemLibs))
}

// TestNeedNamingAPathUnresolved: a need with a slash is a path, not a name of a library of the set, even when that path exists.
func TestNeedNamingAPathUnresolved(t *testing.T) {
	set := apk(map[string][]byte{
		LibDir + "libA.so":  elfWithNeeded("sub/x.so"),
		LibDir + "sub/x.so": elfWithNeeded("libc.so"),
	})
	wantLines(t, CheckNeeded(set, systemLibs),
		"UNRESOLVED android-arm64 needed sub/x.so needed_by=lib/arm64-v8a/libA.so:DT_NEEDED looked_in=apk:lib/arm64-v8a/,system")
}

// TestNeedOutsideTheDirectoryIsNotTheLibrary: a need names a library of LibDir only; an ELF file of that name in another directory of
// the APK does not resolve it.
func TestNeedOutsideTheDirectoryIsNotTheLibrary(t *testing.T) {
	set := apk(map[string][]byte{
		LibDir + "libA.so":  elfWithNeeded("libonly.so"),
		"assets/libonly.so": elfWithNeeded(),
	})
	wantLines(t, CheckNeeded(set, systemLibs),
		"UNRESOLVED android-arm64 needed libonly.so needed_by=lib/arm64-v8a/libA.so:DT_NEEDED looked_in=apk:lib/arm64-v8a/,system")
}

// TestNeedsOfOneLibraryAreOrderedByName: the needs of one library come out in name order, not in the order its table lists them.
func TestNeedsOfOneLibraryAreOrderedByName(t *testing.T) {
	set := apk(map[string][]byte{
		LibDir + "libA.so": elfWithNeeded("libzz.so", "libaa.so"),
	})
	wantLines(t, CheckNeeded(set, systemLibs),
		"UNRESOLVED android-arm64 needed libaa.so needed_by=lib/arm64-v8a/libA.so:DT_NEEDED looked_in=apk:lib/arm64-v8a/,system",
		"UNRESOLVED android-arm64 needed libzz.so needed_by=lib/arm64-v8a/libA.so:DT_NEEDED looked_in=apk:lib/arm64-v8a/,system")
}

// TestLinesAreInNameOrder: the lines follow the order of the libraries that need them, whatever order the set lists its entries in.
func TestLinesAreInNameOrder(t *testing.T) {
	const orderRuns = 20 // the set's entries come from a map, so each run lists them in another order
	for i := 0; i < orderRuns; i++ {
		set := apk(map[string][]byte{
			LibDir + "libB.so": elfWithNeeded("libmissingB.so"),
			LibDir + "libA.so": elfWithNeeded("libmissingA.so"),
			LibDir + "libC.so": elfWithNeeded("libmissingC.so"),
		})
		wantLines(t, CheckNeeded(set, systemLibs),
			"UNRESOLVED android-arm64 needed libmissingA.so needed_by=lib/arm64-v8a/libA.so:DT_NEEDED looked_in=apk:lib/arm64-v8a/,system",
			"UNRESOLVED android-arm64 needed libmissingB.so needed_by=lib/arm64-v8a/libB.so:DT_NEEDED looked_in=apk:lib/arm64-v8a/,system",
			"UNRESOLVED android-arm64 needed libmissingC.so needed_by=lib/arm64-v8a/libC.so:DT_NEEDED looked_in=apk:lib/arm64-v8a/,system")
	}
}

// TestLinesOrderByLibraryName: lines are ordered by the library's name in the set, so a library whose name extends another's sorts
// after it, and an UNREADABLE line sorts with its library, not ahead of the others.
func TestLinesOrderByLibraryName(t *testing.T) {
	set := apk(map[string][]byte{
		LibDir + "libA.so":  elfWithNeeded("libmissingA.so"),
		LibDir + "libAB.so": elfWithNeeded("libmissingAB.so"),
		LibDir + "libZ.so":  build(elfSpec{noSections: true}),
	})
	wantLines(t, CheckNeeded(set, systemLibs),
		"UNRESOLVED android-arm64 needed libmissingA.so needed_by=lib/arm64-v8a/libA.so:DT_NEEDED looked_in=apk:lib/arm64-v8a/,system",
		"UNRESOLVED android-arm64 needed libmissingAB.so needed_by=lib/arm64-v8a/libAB.so:DT_NEEDED looked_in=apk:lib/arm64-v8a/,system",
		"UNREADABLE android-arm64 needed lib/arm64-v8a/libZ.so")
}

// TestDataEntryShadowsSystemName: a need that names a data entry of the APK does not resolve, even when the name is a system library.
// That is ADR 0049's choice; bionic's lookup would find the system library (the rule's comment says so).
func TestDataEntryShadowsSystemName(t *testing.T) {
	set := apk(map[string][]byte{
		LibDir + "libA.so": elfWithNeeded("libc.so"),
		LibDir + "libc.so": []byte{},
	})
	wantLines(t, CheckNeeded(set, systemLibs),
		"UNRESOLVED android-arm64 needed libc.so needed_by=lib/arm64-v8a/libA.so:DT_NEEDED looked_in=apk:lib/arm64-v8a/,system")
}

// TestLinesOrderAcrossTheClosure: a line of a library the closure reaches is ordered by the library that needs it, not by the
// order the walk reached it: libB is walked before helper, but helper's line sorts first.
func TestLinesOrderAcrossTheClosure(t *testing.T) {
	set := apk(map[string][]byte{
		LibDir + "libA.so": elfWithNeeded("helper"),
		LibDir + "libB.so": elfWithNeeded("libmissingB.so"),
		LibDir + "helper":  elfWithNeeded("libmissingH.so"),
	})
	wantLines(t, CheckNeeded(set, systemLibs),
		"UNRESOLVED android-arm64 needed libmissingH.so needed_by=lib/arm64-v8a/helper:DT_NEEDED looked_in=apk:lib/arm64-v8a/,system",
		"UNRESOLVED android-arm64 needed libmissingB.so needed_by=lib/arm64-v8a/libB.so:DT_NEEDED looked_in=apk:lib/arm64-v8a/,system")
}
