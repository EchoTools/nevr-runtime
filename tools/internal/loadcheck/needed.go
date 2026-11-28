// Rule D4 of ADR 0049 (docs/adr/0049-release-load-check.md): each DT_NEEDED of every library of the APK's native directory,
// closed over the libraries the set holds. This file is the rule; the reader of the system list is the caller's (the NDK
// the build pins, docs/reference/load-check-rules.md section 4).
package loadcheck

import (
	"bytes"
	"debug/elf"
	"encoding/binary"
	"errors"
	"sort"
	"strings"
)

// neededKind is the kind a DT_NEEDED target carries in the printed lines (ADR 0049, rule D4).
const neededKind = "needed"

// neededWhere names where in its library a DT_NEEDED target is written.
const neededWhere = "DT_NEEDED"

// systemPlace is the second place a DT_NEEDED name is looked up in, after the APK's native directory.
const systemPlace = "system"

// The sizes bionic reads and checks against: sizeof(ElfW(Ehdr)), sizeof(ElfW(Phdr)), sizeof(ElfW(Shdr)) and sizeof(ElfW(Dyn)),
// in the ELF64 layout the game's AArch64 build uses (linker/linker_phdr.cpp).
const (
	ehdrBytes     = 64
	phdrBytes     = 56
	shdrBytes     = 64
	dynEntryBytes = 16
	dynTagBytes   = 8 // sizeof(ElfW(Sxword)): bionic reads the d_tag of each entry, even of a last entry the section's size cuts off
)

// maxPhdrs is the most program headers a table may have: bionic accepts a table smaller than 64 KiB (ReadProgramHeaders).
const maxPhdrs = 65536 / phdrBytes

// The alignments bionic's CheckFileRange requires of the tables: alignof(ElfW(Phdr)), alignof(ElfW(Shdr)) and alignof(ElfW(Dyn)).
// The string table is checked with alignof(char), which every offset meets.
const (
	phdrAlign = 8
	shdrAlign = 8
	dynAlign  = 8
)

// The offsets of the fields bionic reads: in the ELF64 file header (e_ident is its first 16 bytes), in a program header, in a
// section header, and the value of a dynamic entry.
const (
	ehType      = 16
	ehMachine   = 18
	ehVersion   = 20
	ehPhoff     = 32
	ehShoff     = 40
	ehPhnum     = 56
	ehShentsize = 58
	ehShnum     = 60
	ehShstrndx  = 62

	phType   = 0
	phOffset = 8
	phFilesz = 32

	shType   = 4
	shOffset = 24
	shSize   = 32
	shLink   = 40

	dynValue = 8
)

var (
	errTooSmall   = errors.New("the file is too small to hold an ELF header")
	errMagic      = errors.New("the file does not start with the ELF magic")
	errClass      = errors.New("the file is not a 64-bit ELF")
	errData       = errors.New("the file is not little-endian")
	errType       = errors.New("the file's e_type is not ET_DYN")
	errVersion    = errors.New("the file's e_version is not EV_CURRENT")
	errMachine    = errors.New("the file is not for AArch64")
	errShentsize  = errors.New("e_shentsize is not the size of a section header")
	errShstrndx   = errors.New("e_shstrndx is 0")
	errPhnum      = errors.New("e_phnum is 0, or more than 65536 bytes of program headers")
	errPhdrRange  = errors.New("the program header table is at offset 0, misaligned, or past the end of the file")
	errNoSections = errors.New("e_shnum is 0")
	errShdrRange  = errors.New("the section header table is at offset 0, misaligned, or past the end of the file")
	errDynamic    = errors.New("no SHT_DYNAMIC section, or PT_DYNAMIC does not give its offset and size")
	errLink       = errors.New("the .dynamic section's sh_link does not name a SHT_STRTAB section")
	errAlign      = errors.New("the .dynamic section is not 8-byte aligned")
	errOutOfFile  = errors.New("a section the needs come from is at offset 0, at the end of the file, or runs past it")
	errNoNull     = errors.New("the .dynamic section has no DT_NULL")
	errName       = errors.New("a DT_NEEDED names no NUL-terminated string of the string table")
	errCutNeed    = errors.New("a DT_NEEDED entry is cut by the end of the .dynamic section, so its value lies past the section")
)

// isELF reports whether an entry's bytes are an ELF file: only those are walked (rule D4), and only those resolve a need.
func isELF(b []byte) bool {
	return bytes.HasPrefix(b, []byte(elf.ELFMAG))
}

// isDirectoryObject reports whether an entry is a shared object of LibDir itself: a name ending in .so with no slash after
// the directory. Those are the roots of the walk; a library in a subdirectory is not loaded from the native directory.
func isDirectoryObject(e string) bool {
	return strings.HasPrefix(e, LibDir) && strings.HasSuffix(e, ".so") && !strings.Contains(strings.TrimPrefix(e, LibDir), "/")
}

// inFile reports whether [off, off+size) lies in a file of fileSize bytes, as bionic's CheckFileRange decides it for a file
// mapped at offset 0 (linker/linker_phdr.cpp:303-307): the range does not start at offset 0 or at the end of the file, and it
// ends inside the file. The alignment is a separate check, tableFits.
func inFile(fileSize, off, size uint64) bool {
	return off > 0 && off < fileSize && size <= fileSize-off
}

// tableFits is bionic's CheckFileRange in full (linker/linker_phdr.cpp:295-309): the range lies in the file and off is aligned.
func tableFits(fileSize, off, size, align uint64) bool {
	return inFile(fileSize, off, size) && off%align == 0
}

// needName returns the string at off of a string table, up to the NUL that ends it. It is "" when off lies past the table or no
// NUL ends the string inside it.
func needName(strs []byte, off uint64) string {
	if off >= uint64(len(strs)) {
		return ""
	}
	end := bytes.IndexByte(strs[off:], 0)
	if end < 0 {
		return ""
	}
	return string(strs[off : off+uint64(end)])
}

// phdr and shdr are the fields of a program header and of a section header that the reader uses.
type phdr struct {
	typ         uint32
	off, filesz uint64
}

type shdr struct {
	typ       uint32
	off, size uint64
	link      uint32
}

// readTables reads the file header, the program header table and the section header table of an ELF file, and checks them the
// way bionic's ElfReader does before it reads the dynamic section (linker/linker_phdr.cpp: ReadElfHeader, VerifyElfHeader,
// ReadProgramHeaders, ReadSectionHeaders). The checks gated on a target SDK of Android O (26) or later are applied: the game's
// released APKs target 29 (aapt2 dump badging). Bionic reads e_version and not the e_ident version byte, and it does not read
// e_phentsize, so neither is checked.
func readTables(data []byte) ([]phdr, []shdr, error) {
	if len(data) < ehdrBytes {
		return nil, nil, errTooSmall
	}
	if !bytes.HasPrefix(data, []byte(elf.ELFMAG)) {
		return nil, nil, errMagic
	}
	if elf.Class(data[elf.EI_CLASS]) != elf.ELFCLASS64 {
		return nil, nil, errClass
	}
	if elf.Data(data[elf.EI_DATA]) != elf.ELFDATA2LSB {
		return nil, nil, errData
	}
	le := binary.LittleEndian
	if elf.Type(le.Uint16(data[ehType:])) != elf.ET_DYN {
		return nil, nil, errType
	}
	if le.Uint32(data[ehVersion:]) != uint32(elf.EV_CURRENT) {
		return nil, nil, errVersion
	}
	if elf.Machine(le.Uint16(data[ehMachine:])) != elf.EM_AARCH64 {
		return nil, nil, errMachine
	}
	if le.Uint16(data[ehShentsize:]) != shdrBytes {
		return nil, nil, errShentsize
	}
	if le.Uint16(data[ehShstrndx:]) == 0 {
		return nil, nil, errShstrndx
	}

	size := uint64(len(data))
	phnum := le.Uint16(data[ehPhnum:])
	if phnum < 1 || int(phnum) > maxPhdrs {
		return nil, nil, errPhnum
	}
	phoff := le.Uint64(data[ehPhoff:])
	if !tableFits(size, phoff, uint64(phnum)*phdrBytes, phdrAlign) {
		return nil, nil, errPhdrRange
	}
	progs := make([]phdr, phnum)
	for i := range progs {
		at := phoff + uint64(i)*phdrBytes
		row := data[at : at+phdrBytes]
		progs[i] = phdr{typ: le.Uint32(row[phType:]), off: le.Uint64(row[phOffset:]), filesz: le.Uint64(row[phFilesz:])}
	}

	shnum := le.Uint16(data[ehShnum:])
	if shnum == 0 {
		return nil, nil, errNoSections
	}
	shoff := le.Uint64(data[ehShoff:])
	if !tableFits(size, shoff, uint64(shnum)*shdrBytes, shdrAlign) {
		return nil, nil, errShdrRange
	}
	secs := make([]shdr, shnum)
	for i := range secs {
		at := shoff + uint64(i)*shdrBytes
		row := data[at : at+shdrBytes]
		secs[i] = shdr{typ: le.Uint32(row[shType:]), off: le.Uint64(row[shOffset:]), size: le.Uint64(row[shSize:]), link: le.Uint32(row[shLink:])}
	}
	return progs, secs, nil
}

// dtNeeded lists the DT_NEEDED names of a library, in the order its table gives them, reading the library the way bionic's
// ElfReader does on the way to that list (linker/linker_phdr.cpp: ReadDynamicSection; linker/linker.cpp: for_each_dt_needed).
// The needs come from the section headers: the first SHT_DYNAMIC section, which must have the offset and size of the last
// PT_DYNAMIC program header (zeros when there is none); its sh_link names an SHT_STRTAB section; the table and the string table
// are aligned and lie in the file; each DT_NEEDED names a string of the string table, read up to the NUL that ends it.
//
// Five refusals are the rule's own, not bionic's, and each makes the library UNREADABLE. A table with no DT_NULL: bionic's loop
// (linker.a10.cpp:1199) has no bound and would read past the table. A DT_NEEDED index past the string table: bionic's get_string
// CHECKs it and aborts (linker_phdr.cpp:183). A name with no NUL in the string table, or an empty name: the line would have
// nothing to print. A DT_NEEDED tag that the section's size cuts off is refused (errCutNeed): bionic would read its value past
// the section. A DT_NULL tag that the size cuts off is read, as bionic reads it. The loader's later steps are not repeated here:
// the segment mapping of Load() (linker_phdr.cpp:169-179), and the symbol and hash tables and relocations. A library that passes
// D4 can still fail to load.
func dtNeeded(data []byte) ([]string, error) {
	progs, secs, err := readTables(data)
	if err != nil {
		return nil, err
	}
	size := uint64(len(data))
	dynIndex := -1
	for i, s := range secs {
		if elf.SectionType(s.typ) == elf.SHT_DYNAMIC {
			dynIndex = i
			break
		}
	}
	if dynIndex < 0 {
		return nil, errDynamic
	}
	var ptOff, ptSize uint64
	for _, p := range progs {
		if elf.ProgType(p.typ) == elf.PT_DYNAMIC {
			ptOff, ptSize = p.off, p.filesz
		}
	}
	dyn := secs[dynIndex]
	if ptOff != dyn.off || ptSize != dyn.size {
		return nil, errDynamic
	}
	if uint64(dyn.link) >= uint64(len(secs)) {
		return nil, errLink
	}
	str := secs[dyn.link]
	if elf.SectionType(str.typ) != elf.SHT_STRTAB {
		return nil, errLink
	}
	if !inFile(size, dyn.off, dyn.size) {
		return nil, errOutOfFile
	}
	if dyn.off%dynAlign != 0 {
		return nil, errAlign
	}
	if !inFile(size, str.off, str.size) {
		return nil, errOutOfFile
	}
	table := data[dyn.off : dyn.off+dyn.size]
	strs := data[str.off : str.off+str.size]

	le := binary.LittleEndian
	var names []string
	for at := 0; at+dynTagBytes <= len(table); at += dynEntryBytes {
		tag := le.Uint64(table[at:])
		if tag == uint64(elf.DT_NULL) {
			return names, nil
		}
		if tag != uint64(elf.DT_NEEDED) {
			continue
		}
		// bionic reads the tag of an entry the section's size cuts off, and a DT_NULL there ends the list (the loop above). A DT_NEEDED
		// there has its value past the section, which bionic reads from the file: the rule refuses it.
		if at+dynEntryBytes > len(table) {
			return nil, errCutNeed
		}
		// bionic's get_string takes an ElfW(Word) index (linker/linker.cpp:1201 passes d_val to it, and the NDK's Elf64_Word is
		// 32 bits, linux/elf.h), so the value is cut to its low 32 bits before the string table is checked (linker_phdr.cpp:181).
		name := needName(strs, uint64(uint32(le.Uint64(table[at+dynValue:]))))
		if name == "" {
			return nil, errName
		}
		names = append(names, name)
	}
	return nil, errNoNull
}

// neededLine is one finding with the library and need it came from, which orders the printed lines.
type neededLine struct {
	lib, need string
	line      Line
}

// CheckNeeded is rule D4. The walk starts from every shared object of LibDir that is an ELF file, and follows each DT_NEEDED name
// that resolves to an ELF file of LibDir, whatever that file is called, so every library the set holds is read once. A name
// resolves to such an ELF file or to a name of system, the NDK's system libraries for the game's API level, which the caller
// reads from the pinned NDK. A name with a slash does not resolve, and neither does a name that matches a data entry of LibDir.
// Both are ADR 0049's choices, and bionic's lookup differs from them: it would open a name with a slash as a path, and it would
// find a system library whose name a data entry also has. A library that names one need twice gets two lines, one per entry,
// as bionic loads each entry.
// A library that bionic refuses on the path to its needs (dtNeeded) is one UNREADABLE line. Lines come out ordered by the
// library that needs them, its name in the set, then by the need's name. The caller hands the bytes of every entry of
// the set: an entry whose bytes are absent is not read and is not a root.
func CheckNeeded(set Set, system []string) []Line {
	present := make(map[string]bool, len(set.Entries))
	for _, e := range set.Entries {
		present[e] = true
	}
	sys := make(map[string]bool, len(system))
	for _, s := range system {
		sys[s] = true
	}
	seen := make(map[string]bool)
	var queue []string
	for _, e := range set.Entries {
		if isDirectoryObject(e) && isELF(set.Files[e]) && !seen[e] {
			seen[e] = true
			queue = append(queue, e)
		}
	}
	var out []neededLine
	for len(queue) > 0 {
		lib := queue[0]
		queue = queue[1:]
		names, err := dtNeeded(set.Files[lib])
		if err != nil {
			out = append(out, neededLine{lib: lib, line: Line{Result: "UNREADABLE", Platform: Platform, Kind: neededKind, Name: lib}})
			continue
		}
		for _, n := range names {
			entry := LibDir + n
			if !strings.Contains(n, "/") {
				if present[entry] && isELF(set.Files[entry]) {
					if !seen[entry] {
						seen[entry] = true
						queue = append(queue, entry)
					}
					continue
				}
				if !present[entry] && sys[n] {
					continue
				}
			}
			out = append(out, neededLine{lib: lib, need: n, line: Line{
				Result: "UNRESOLVED", Platform: Platform, Kind: neededKind, Name: n,
				NeededBy: lib + ":" + neededWhere, LookedIn: "apk:" + LibDir + "," + systemPlace,
			}})
		}
	}
	sort.SliceStable(out, func(i, j int) bool {
		if out[i].lib != out[j].lib {
			return out[i].lib < out[j].lib
		}
		return out[i].need < out[j].need
	})
	var lines []Line
	for _, o := range out {
		lines = append(lines, o.line)
	}
	return lines
}
