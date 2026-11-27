<!-- moved from ADR 0004, lines 61-70 (Q3): field list of a boundary record; looked up when mapping a boundary -->
A boundary record has: the PCVR symbol, address, detour, source file, declaration and
original-call path; the corresponding Quest call chain with owning ELF, VA, RVA, file offset and
load bias; the disassembly function details, decompilation tier, xrefs, direct and indirect callers and
callees, disassembly and bytes (cross-checked, because the disassembly's call graph is partial); the
AArch64 argument registers or stack layout, return register, hidden `this` or sret arguments,
object layout, pointer ownership and mutability, thread and timing, lifetime, frequency and
failure behavior; and the candidate mechanism (imported relocation, vtable callback or internal
function) with its exact relocation or prologue evidence. Every cell has a status and an
evidence reference. Unknown stays unknown and is never filled from PCVR's ABI or a demangled
name.
