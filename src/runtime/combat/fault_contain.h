#pragma once

// A fault inside a call into the game is contained: the call returns false and the game goes on. The drone's PC bindings
// (bindings/follow_player_update.cpp, bindings/drone_observers.cpp) use it where he_is_the_cat's dronefix.cpp used a __try block
// (read as text at 82ad7ba): the follow update's per-follower step reading a null orbit target, a replay of a node context the game
// has released, a read of a drone's record through a handle that went stale.
//
// Mechanism: a vectored exception handler, first in the chain, and a setjmp frame per Contained call, kept as a per-thread stack so a
// call can nest inside another (a contained follow update runs the game's step, which can reach a drone hook that contains its own read).
// On one of the faults below, with a frame open on the faulting thread, the handler pops the innermost frame and longjmps to it; with no
// frame open it passes the exception on, so the runtime's crash path (lifecycle/crash_recovery.cpp) sees every other fault. This is
// the mechanism nevr/pc/safe_memory.h uses, made nestable: safe_memory.h's guard keeps one jmp_buf per thread, so a guard opened inside
// another leaves the outer one unguarded when it closes.
//
// The faults caught are the ones a read through a stale engine pointer raises: memory that is not there, and the arithmetic and
// instruction faults such a read can lead to. Not a debugger trap (crash_recovery.cpp owns those, N82), not a C++ exception, not a stack
// overflow (no stack to jump with).
//
// What a caller must keep: a local the contained call writes and the caller reads after a fault is not reliable after the jump (setjmp's
// rule; GCC's -Wclobbered). Each caller below reads only what it set before Contained or what Contained's result says was set.

#include <winsock2.h>
#include <windows.h>

#include <setjmp.h>

#include <cstdint>

#include "core/logging.h"

namespace nevr_combat::contain {

struct Frame {
  jmp_buf buf;
  Frame* prev = nullptr;
};

inline thread_local Frame* t_top = nullptr;
inline PVOID g_handler = nullptr;
inline SRWLOCK g_handlerLock = SRWLOCK_INIT;

inline bool Caught(DWORD code) {
  switch (code) {
    case EXCEPTION_ACCESS_VIOLATION:
    case EXCEPTION_IN_PAGE_ERROR:
    case EXCEPTION_ARRAY_BOUNDS_EXCEEDED:
    case EXCEPTION_DATATYPE_MISALIGNMENT:
    case EXCEPTION_ILLEGAL_INSTRUCTION:
    case EXCEPTION_PRIV_INSTRUCTION:
    case EXCEPTION_INT_DIVIDE_BY_ZERO:
    case EXCEPTION_INT_OVERFLOW:
      return true;
    default:
      return false;
  }
}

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

/// One guarded block: the same frame and handler as Contained, for the `NEVR_FAULT_TRY` shape (runtime/combat/fault_guard.h).
/// Enter() pushes the frame the first time (setjmp returned 0) and says "run the block"; after a fault the handler has popped it and
/// longjmp'd here, setjmp returns 1, Enter() says "run the except block". The destructor pops a frame the block left by falling off
/// its end, a return or a break. One mechanism, two spellings: no second handler and no second frame stack.
struct Guard {
  Frame frame;
  bool armed = false;
  bool Enter(int jumped) {
    if (jumped != 0) {
      armed = false;
      return false;
    }
    frame.prev = t_top;
    t_top = &frame;
    armed = true;
    return true;
  }
  ~Guard() {
    if (armed && t_top == &frame) t_top = frame.prev;
    armed = false;
  }
};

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

/// Runs `fn`. True when it returned; false when one of the faults above was raised inside it and contained.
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
