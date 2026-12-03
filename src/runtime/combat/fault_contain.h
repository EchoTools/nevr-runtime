#pragma once

// A fault inside a call into the game is contained: the call returns false and the game goes on. Used where a binding reads or calls
// through a game pointer that can have gone stale between frames: the drone observers (bindings/drone_observers.cpp: a drone's record
// through a handle, a node context the game may have released, the deferred disable), the shooter lookup of the damage pass
// (bindings/process_damage_pass_install.cpp: three game calls and a vtable call), the local equipment read (tac_pick.cpp) and the
// cooldown node read (bindings/cooldown_node_use.cpp, src/combat/item_use/cooldown_node_use.cpp).
//
// What it rests on (ReVault project echovr, binary echovr.exe; the codes and their basis are fault_contain_rules.h): a game read
// through a pointer it does not test faults in the game's own code, not in ours. FACT, the canonical case: 0x140ce4f10, called once
// per loop turn by the follow update, loads the orbit target at 0x140ce4f83 `MOV RBX,[R15+0x140]` and passes it untested to
// 0x140742aa0, whose 0x140742aaa `MOV RAX,[RCX+0xc8]` faults on a null target (revault_disassemble of both). The follow update's
// replacement (bindings/follow_player_update.cpp) does not reach that read with a null target: it skips the step while the target is
// null, and uses no containment. A fault inside a contained call is reported (ReportContained: the code and the faulting address)
// and the call's caller decides what a failed read means; the game's own state is left as the faulting instruction left it.
//
// Mechanism: a vectored exception handler, first in the chain, and a setjmp frame per Contained call, kept as a per-thread stack so a
// call can nest inside another (a contained game call can reach a drone hook that contains its own read). On a code
// contain_rules::Caught accepts, with a frame open on the faulting thread, the handler pops the innermost frame and longjmps to it;
// with no frame open, or any other code, it passes the exception on, so the runtime's crash path (lifecycle/crash_recovery.cpp) sees
// it. This is the mechanism nevr/pc/safe_memory.h uses, made nestable: safe_memory.h's guard keeps one jmp_buf per thread, so a
// guard opened inside another leaves the outer one unguarded when it closes.
//
// What a caller must keep: a local the contained call writes and the caller reads after a fault is not reliable after the jump (setjmp's
// rule; GCC's -Wclobbered). Each caller reads only what it set before Contained or what Contained's result says was set.

#include <winsock2.h>
#include <windows.h>

#include <setjmp.h>

#include <cstdint>

#include "core/logging.h"
#include "runtime/combat/fault_contain_rules.h"

namespace nevr_combat::contain {

struct Frame {
  jmp_buf buf;
  Frame* prev = nullptr;
};

inline thread_local Frame* t_top = nullptr;
inline PVOID g_handler = nullptr;
inline SRWLOCK g_handlerLock = SRWLOCK_INIT;

// The rules' values are winnt.h's: checked here, where the SDK is included.
static_assert(contain_rules::kAccessViolation == EXCEPTION_ACCESS_VIOLATION);
static_assert(contain_rules::kInPageError == EXCEPTION_IN_PAGE_ERROR);
static_assert(contain_rules::kDatatypeMisalignment == EXCEPTION_DATATYPE_MISALIGNMENT);
static_assert(contain_rules::kIllegalInstruction == EXCEPTION_ILLEGAL_INSTRUCTION);
static_assert(contain_rules::kPrivInstruction == EXCEPTION_PRIV_INSTRUCTION);
static_assert(contain_rules::kIntDivideByZero == EXCEPTION_INT_DIVIDE_BY_ZERO);
static_assert(contain_rules::kIntOverflow == EXCEPTION_INT_OVERFLOW);

inline bool Caught(DWORD code) { return contain_rules::Caught(code); }

/// The last fault this thread contained. A fault is reported, never swallowed: the count and the site are queryable and the
/// same call writes the line, so a contained fault leaves a record even when no log reader is attached.
struct FaultRecord {
  unsigned long code = 0;
  std::uintptr_t address = 0;
  unsigned long long count = 0;
};
inline thread_local FaultRecord t_last;

inline FaultRecord LastContained() { return t_last; }

inline void ReportContained(unsigned long code, const void* address) {
  t_last.code = code;
  t_last.address = reinterpret_cast<std::uintptr_t>(address);
  ++t_last.count;
  Log(EchoVR::LogLevel::Warning,
      "[NEVR.COMBAT] fault contained code=0x%08lX at=0x%llX consequence=the call returned false and the game went on",
      code, static_cast<unsigned long long>(t_last.address));
}

inline LONG CALLBACK Handler(EXCEPTION_POINTERS* info) {
  Frame* frame = t_top;
  if (frame == nullptr || info == nullptr || info->ExceptionRecord == nullptr) return EXCEPTION_CONTINUE_SEARCH;
  const DWORD code = info->ExceptionRecord->ExceptionCode;
  if (!Caught(code)) return EXCEPTION_CONTINUE_SEARCH;
  ReportContained(code, info->ExceptionRecord->ExceptionAddress);
  t_top = frame->prev;
  longjmp(frame->buf, 1);
}

/// Adds the handler, first in the vectored chain. Idempotent. False when Windows refused it: then a fault inside Contained is not
/// contained, and the caller says so.
inline bool Install() {
  AcquireSRWLockExclusive(&g_handlerLock);
  if (g_handler == nullptr) g_handler = AddVectoredExceptionHandler(1, &Handler);
  const bool ok = g_handler != nullptr;
  ReleaseSRWLockExclusive(&g_handlerLock);
  return ok;
}

/// Runs `fn`. True when it returned; false when a fault contain_rules::Caught accepts was raised inside it and contained.
template <class Fn>
bool Contained(Fn&& fn) {
  Frame frame;
  frame.prev = t_top;
  if (setjmp(frame.buf) != 0) return false;  // the handler has popped the frame
  t_top = &frame;
  fn();
  t_top = frame.prev;
  return true;
}

}  // namespace nevr_combat::contain
