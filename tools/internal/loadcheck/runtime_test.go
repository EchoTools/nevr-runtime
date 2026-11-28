package loadcheck

import (
	"bytes"
	"debug/elf"
	"encoding/binary"
	"strings"
	"testing"
)

// The layout of the minimal shared object shimELF writes (ADR 0049, D7): an ELF header, the dynamic string table, the dynamic
// symbol table, the section-name table, and the section headers of the null section, .dynsym, .dynstr and .shstrtab.
const (
	ehdrBytes64     = 64
	shdrBytes64     = 64
	symBytes64      = 24
	shdrCount       = 4
	shstrIndex      = 3
	dynsymLinkIndex = 2
	symNullEntries  = 1 // the null symbol, entry 0
	dynsymInfo      = 1 // sh_info of .dynsym: the index of the first non-local symbol
	elfAlign        = 8
	symBindShift    = 4
	symBindGlobal   = elf.STB_GLOBAL
	symTypeFunc     = elf.STT_FUNC
)

// elfHeader64 is the ELF header of a 64-bit little-endian file.
type elfHeader64 struct {
	Ident                                      [elf.EI_NIDENT]byte
	Type, Machine                              uint16
	Version                                    uint32
	Entry, Phoff, Shoff                        uint64
	Flags                                      uint32
	Ehsize, Phentsize, Phnum, Shentsize, Shnum uint16
	Shstrndx                                   uint16
}

// sectionHeader64 is one section header of a 64-bit little-endian file.
type sectionHeader64 struct {
	Name, Type       uint32
	Flags, Addr, Off uint64
	Size             uint64
	Link, Info       uint32
	Addralign        uint64
	Entsize          uint64
}

// symbol64 is one entry of a 64-bit little-endian dynamic symbol table.
type symbol64 struct {
	Name        uint32
	Info, Other uint8
	Shndx       uint16
	Value, Size uint64
}

// shimELF is a minimal AArch64 shared object whose dynamic symbol table names each import as undefined: the part of an ELF file
// the rule reads (debug/elf's ImportedSymbols over .dynsym). Its three sections hold data and no code. Written from the ELF
// specification, not read from a built sentinel.
func shimELF(imports ...string) []byte {
	var strtab bytes.Buffer
	strtab.WriteByte(0)
	nameAt := make([]uint32, len(imports))
	for i, name := range imports {
		nameAt[i] = uint32(strtab.Len())
		strtab.WriteString(name)
		strtab.WriteByte(0)
	}
	shstrtab := []byte("\x00.dynsym\x00.dynstr\x00.shstrtab\x00")
	symCount := len(imports) + symNullEntries

	align := func(n int) int { return (n + elfAlign - 1) / elfAlign * elfAlign }
	offStr := ehdrBytes64
	offSym := align(offStr + strtab.Len())
	offShstr := offSym + symBytes64*symCount
	offShdr := align(offShstr + len(shstrtab))

	var b bytes.Buffer
	pad := func(to int) { b.Write(make([]byte, to-b.Len())) }
	must(binary.Write(&b, binary.LittleEndian, elfHeader64{
		Ident: elfIdent(), Type: uint16(elf.ET_DYN), Machine: uint16(elf.EM_AARCH64), Version: uint32(elf.EV_CURRENT),
		Shoff: uint64(offShdr), Ehsize: ehdrBytes64, Shentsize: shdrBytes64, Shnum: shdrCount, Shstrndx: shstrIndex,
	}))
	pad(offStr)
	b.Write(strtab.Bytes())
	pad(offSym)
	must(binary.Write(&b, binary.LittleEndian, symbol64{})) // the null symbol
	info := byte(symBindGlobal)<<symBindShift | byte(symTypeFunc)
	for i := range imports {
		// SHN_UNDEF (0) makes each entry an import.
		must(binary.Write(&b, binary.LittleEndian, symbol64{Name: nameAt[i], Info: info}))
	}
	b.Write(shstrtab)
	pad(offShdr)
	must(binary.Write(&b, binary.LittleEndian, make([]byte, shdrBytes64))) // the null section
	must(binary.Write(&b, binary.LittleEndian, sectionHeader64{
		Name: uint32(bytes.Index(shstrtab, []byte(".dynsym"))), Type: uint32(elf.SHT_DYNSYM), Flags: uint64(elf.SHF_ALLOC),
		Off: uint64(offSym), Size: uint64(symBytes64 * symCount), Link: dynsymLinkIndex, Info: dynsymInfo,
		Addralign: elfAlign, Entsize: symBytes64,
	}))
	must(binary.Write(&b, binary.LittleEndian, sectionHeader64{
		Name: uint32(bytes.Index(shstrtab, []byte(".dynstr"))), Type: uint32(elf.SHT_STRTAB), Flags: uint64(elf.SHF_ALLOC),
		Off: uint64(offStr), Size: uint64(strtab.Len()), Addralign: 1,
	}))
	must(binary.Write(&b, binary.LittleEndian, sectionHeader64{
		Name: uint32(bytes.Index(shstrtab, []byte(".shstrtab"))), Type: uint32(elf.SHT_STRTAB),
		Off: uint64(offShstr), Size: uint64(len(shstrtab)), Addralign: 1,
	}))
	return b.Bytes()
}

// elfIdent is the identification of a 64-bit little-endian ELF file of the current version.
func elfIdent() [elf.EI_NIDENT]byte {
	var ident [elf.EI_NIDENT]byte
	copy(ident[:], elf.ELFMAG)
	ident[elf.EI_CLASS] = byte(elf.ELFCLASS64)
	ident[elf.EI_DATA] = byte(elf.ELFDATA2LSB)
	ident[elf.EI_VERSION] = byte(elf.EV_CURRENT)
	return ident
}

// headerOnlyELF is an ELF header with no section headers: a file with no dynamic symbol table, so nothing it imports.
func headerOnlyELF() []byte {
	var b bytes.Buffer
	must(binary.Write(&b, binary.LittleEndian, elfHeader64{
		Ident: elfIdent(), Type: uint16(elf.ET_DYN), Machine: uint16(elf.EM_AARCH64), Version: uint32(elf.EV_CURRENT),
		Ehsize: ehdrBytes64,
	}))
	return b.Bytes()
}

// must panics on an error that can only be a bug in this fixture writer.
func must(err error) {
	if err != nil {
		panic(err)
	}
}

// shimImage is a sentinel that imports the shim's dlopen and carries the runtime literal for name, as the built sentinel does
// (src/quest/shim/runtime_literal.h). The literal follows the ELF bytes, where no section names it.
func shimImage(name string) []byte {
	return append(shimELF(shimImport), "\x00"+runtimeKeyword+" "+name+"\x00"...)
}

// runtimeLine is the UNRESOLVED line of a runtime name the APK does not hold; %s is the name.
const runtimeLine = "UNRESOLVED android-arm64 runtime %s needed_by=lib/arm64-v8a/libovrplatformloader.so:NEVR-RUNTIME-LIBRARY looked_in=apk:lib/arm64-v8a/"

// unreadableSentinel is the UNREADABLE line of the sentinel.
const unreadableSentinel = "UNREADABLE android-arm64 runtime lib/arm64-v8a/libovrplatformloader.so"

// TestRuntimeLiteralNamesALibraryThatResolves: the sentinel imports the shim, its literal names the runtime library, and the APK
// holds that library: nothing is refused.
func TestRuntimeLiteralNamesALibraryThatResolves(t *testing.T) {
	set := apk(map[string][]byte{
		RegistrarEntry:                shimImage("libnevr-runtime.so"),
		LibDir + "libnevr-runtime.so": []byte("runtime"),
	})
	wantLines(t, CheckRuntime(set))
}

// TestRuntimeLibraryMissingRefused: the literal names a library the APK does not hold: one UNRESOLVED line naming the sentinel's
// literal as the place that needs it.
func TestRuntimeLibraryMissingRefused(t *testing.T) {
	set := apk(map[string][]byte{RegistrarEntry: shimImage("libnevr-runtime.so")})
	wantLines(t, CheckRuntime(set), strings.Replace(runtimeLine, "%s", "libnevr-runtime.so", 1))
}

// TestRuntimeTailFollowsTheLiteral: the name checked is the one the literal gives, not a constant of the checker.
func TestRuntimeTailFollowsTheLiteral(t *testing.T) {
	set := apk(map[string][]byte{
		RegistrarEntry:                shimImage("libnevr_other.so"),
		LibDir + "libnevr-runtime.so": []byte("runtime"),
	})
	wantLines(t, CheckRuntime(set), strings.Replace(runtimeLine, "%s", "libnevr_other.so", 1))
}

// TestRuntimeShimWithoutLiteralRefused: a sentinel that imports the shim and carries no literal cannot be read for its runtime:
// one UNREADABLE line (ADR 0049, rule D7; the v6.18.1 sentinel is this case, measured).
func TestRuntimeShimWithoutLiteralRefused(t *testing.T) {
	set := apk(map[string][]byte{RegistrarEntry: shimELF(shimImport)})
	wantLines(t, CheckRuntime(set), unreadableSentinel)
}

// TestRuntimeNoShimNeedsNoLibrary: a sentinel that does not import the shim loads no runtime, so it has no target, with or without
// a literal (the released v6.17.0 sentinel imports nothing, measured).
func TestRuntimeNoShimNeedsNoLibrary(t *testing.T) {
	wantLines(t, CheckRuntime(apk(map[string][]byte{RegistrarEntry: shimELF("open")})))
	literal := "\x00" + runtimeKeyword + " libnevr-runtime.so\x00"
	wantLines(t, CheckRuntime(apk(map[string][]byte{RegistrarEntry: append(shimELF("open"), literal...)})))
}

// TestRuntimeLiteralNeedsOneEntryName: a literal whose name is empty or names a path is not a name the loader can open: UNREADABLE.
func TestRuntimeLiteralNeedsOneEntryName(t *testing.T) {
	for _, name := range []string{"", ".", "..", "lib/x.so", `a\b.so`} {
		set := apk(map[string][]byte{RegistrarEntry: shimImage(name)})
		wantLines(t, CheckRuntime(set), unreadableSentinel)
	}
}

// TestRuntimeTwoLiteralsRefused: two runtime literals are one ambiguous input: UNREADABLE, not a choice between them.
func TestRuntimeTwoLiteralsRefused(t *testing.T) {
	image := append(shimImage("libnevr-runtime.so"), "\x00"+runtimeKeyword+" libnevr-other.so\x00"...)
	set := apk(map[string][]byte{RegistrarEntry: image, LibDir + "libnevr-runtime.so": []byte("runtime")})
	wantLines(t, CheckRuntime(set), unreadableSentinel)
}

// TestRuntimeSentinelNotELFRefused: a sentinel the ELF reader cannot open cannot be read for its imports: UNREADABLE.
func TestRuntimeSentinelNotELFRefused(t *testing.T) {
	set := apk(map[string][]byte{RegistrarEntry: []byte("not an ELF file")})
	wantLines(t, CheckRuntime(set), unreadableSentinel)
}

// TestRuntimeWithoutDynsymNeedsNoLibrary: a file with no dynamic symbol table imports nothing, so it loads no runtime.
func TestRuntimeWithoutDynsymNeedsNoLibrary(t *testing.T) {
	wantLines(t, CheckRuntime(apk(map[string][]byte{RegistrarEntry: headerOnlyELF()})))
}

// TestRuntimeAbsentSentinelNamesNothing: an APK with no sentinel has no sentinel to load a runtime from: no target.
func TestRuntimeAbsentSentinelNamesNothing(t *testing.T) {
	wantLines(t, CheckRuntime(apk(map[string][]byte{LibDir + "libc++_shared.so": []byte("x")})))
}

// TestShimELFIsReadAsAnImport: the fixture is a file debug/elf reads and names the import the rule looks for, so the cases above
// test the rule and not the fixture.
func TestShimELFIsReadAsAnImport(t *testing.T) {
	f, err := elf.NewFile(bytes.NewReader(shimELF(shimImport)))
	if err != nil {
		t.Fatalf("elf.NewFile: %v", err)
	}
	syms, err := f.ImportedSymbols()
	if err != nil || len(syms) != 1 || syms[0].Name != shimImport {
		t.Fatalf("ImportedSymbols = %v, %v; want one %s", syms, err, shimImport)
	}
}
