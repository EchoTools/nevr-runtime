#pragma once

// Which exceptions the combat fault containment (fault_contain.h) catches: the codes an x64 read or call through a stale game pointer
// raises. Pure: no Windows header, so the host test (src/combat/tests/fault_contain_rules_test.cpp) runs it natively; fault_contain.h
// checks each value against the SDK's EXCEPTION_* macro at compile time.
//
// Basis (ReVault project echovr, binary echovr.exe, image base 0x140000000):
//   - A read through a null or stale pointer is a load through a register the game did not test. FACT, the canonical case:
//     0x140ce4f10 (called once per loop turn by CR15NetFollowPlayerCS::Update 0x140d65cb0; its role as the per-follower step is
//     INFERRED, drone_follow_targets.h) loads the orbit target, 0x140ce4f83 `MOV RBX,[R15+0x140]`, and passes it untested as RCX
//     to 0x140742aa0, whose first read of it is 0x140742aaa `MOV RAX,[RCX+0xc8]` (revault_disassemble of both): a null target
//     reads address 0xc8, an access violation. Memory that is mapped but whose backing page cannot be read is the same load's
//     in-page error.
//   - A call through a stale object (process_damage_pass_install.cpp calls through the damageable system's vtable) can land on bytes
//     that are not code: an illegal or privileged instruction.
//   - A divisor or dividend read through a stale pointer can fault a divide: echovr.exe divides by registers
//     (revault_search_instructions `^IDIV\b`, a hit at 0x1405ecda4 `IDIV R8`, among others). The one hardware divide fault (#DE)
//     is reported as EXCEPTION_INT_DIVIDE_BY_ZERO for a zero divisor and, on Windows (not measured here), as
//     EXCEPTION_INT_OVERFLOW for a quotient that does not fit (IDIV of the minimum by -1). Whether a contained call reaches such a
//     divide is not established, so both are kept.
//   - A misaligned access is kept: whether the process runs with alignment checking is not established here.
//   - NOT caught, because no x64 instruction raises it: EXCEPTION_ARRAY_BOUNDS_EXCEEDED, the fault of BOUND, which is invalid in
//     64-bit mode. revault_search_instructions `^(BOUND|INTO)\b`: searched all 1,041 binaries in project echovr, no hit.
//     INFERRED (no hardware path measured): only RaiseException produces the code, and a raised exception is not a stale read: it
//     goes on to the crash path.
//   - NOT caught: a debugger trap (crash_recovery.cpp owns those, N82), a C++ exception, a stack overflow (no stack to jump with).

#include <cstdint>

namespace nevr_combat::contain_rules {

// The NTSTATUS values winnt.h gives the EXCEPTION_* names (the Windows ABI's record values).
inline constexpr std::uint32_t kAccessViolation = 0xC0000005u;       // EXCEPTION_ACCESS_VIOLATION
inline constexpr std::uint32_t kInPageError = 0xC0000006u;           // EXCEPTION_IN_PAGE_ERROR
inline constexpr std::uint32_t kDatatypeMisalignment = 0x80000002u;  // EXCEPTION_DATATYPE_MISALIGNMENT
inline constexpr std::uint32_t kIllegalInstruction = 0xC000001Du;    // EXCEPTION_ILLEGAL_INSTRUCTION
inline constexpr std::uint32_t kPrivInstruction = 0xC0000096u;       // EXCEPTION_PRIV_INSTRUCTION
inline constexpr std::uint32_t kIntDivideByZero = 0xC0000094u;       // EXCEPTION_INT_DIVIDE_BY_ZERO
inline constexpr std::uint32_t kIntOverflow = 0xC0000095u;           // EXCEPTION_INT_OVERFLOW

inline constexpr bool Caught(std::uint32_t code) {
  switch (code) {
    case kAccessViolation:
    case kInPageError:
    case kDatatypeMisalignment:
    case kIllegalInstruction:
    case kPrivInstruction:
    case kIntDivideByZero:
    case kIntOverflow:
      return true;
    default:
      return false;
  }
}

}  // namespace nevr_combat::contain_rules
