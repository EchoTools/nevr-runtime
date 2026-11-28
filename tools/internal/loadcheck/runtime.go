package loadcheck

import (
	"bytes"
	"debug/elf"
	"errors"
	"strings"
)

// runtimeKeyword opens the literal the sentinel carries for the runtime library the shim loads (ADR 0049, rule D7):
// NEVR-RUNTIME-LIBRARY <name>, the name of a library in the APK's native directory (src/quest/shim/runtime_literal.h).
const runtimeKeyword = "NEVR-RUNTIME-LIBRARY"

// shimImport is the one dynamic symbol by which the sentinel loads the runtime: the shim maps it with android_dlopen_ext
// (src/quest/shim/runtime_load.cpp, LoadRuntimeFromFd). A sentinel that does not import it loads no runtime.
const shimImport = "android_dlopen_ext"

// CheckRuntime is rule D7, its runtime half. When the sentinel imports the shim's dlopen, its NEVR-RUNTIME-LIBRARY literal
// names the runtime library, and that name must be an entry of the APK's native directory. A sentinel that imports the shim and
// has no readable literal, or whose image the ELF reader cannot open, is one UNREADABLE line. An APK with no sentinel loads no
// runtime from one, so it has no target.
func CheckRuntime(set Set) []Line {
	present := entryMap(set)
	if !present[RegistrarEntry] {
		return nil
	}
	image := set.Files[RegistrarEntry]
	unreadable := []Line{{Result: "UNREADABLE", Platform: Platform, Kind: "runtime", Name: RegistrarEntry}}
	f, err := elf.NewFile(bytes.NewReader(image))
	if err != nil {
		return unreadable
	}
	syms, err := f.ImportedSymbols()
	if err != nil && !errors.Is(err, elf.ErrNoSymbols) {
		return unreadable
	}
	if !importsShim(syms) {
		return nil
	}
	name, found, err := nulLiteral(image, runtimeKeyword)
	if err != nil || !found || !isOneEntry(name) {
		return unreadable
	}
	if present[LibDir+name] {
		return nil
	}
	return []Line{{
		Result: "UNRESOLVED", Platform: Platform, Kind: "runtime", Name: name,
		NeededBy: RegistrarEntry + ":" + runtimeKeyword, LookedIn: "apk:" + LibDir,
	}}
}

// importsShim reports whether the dynamic symbols include the shim's dlopen as an import.
func importsShim(syms []elf.ImportedSymbol) bool {
	for _, s := range syms {
		if s.Name == shimImport {
			return true
		}
	}
	return false
}

// isOneEntry reports whether name is one entry of a directory: not empty, not . or .., and without a path separator or NUL. The
// loader opens a name from the native directory as one file, so a name that is a path names no such entry.
func isOneEntry(name string) bool {
	return name != "" && name != "." && name != ".." && !strings.ContainsAny(name, "/\\\x00")
}

// entryMap is the set's entry names, for lookups.
func entryMap(set Set) map[string]bool {
	present := make(map[string]bool, len(set.Entries))
	for _, e := range set.Entries {
		present[e] = true
	}
	return present
}
