#pragma once

#include <cstdint>

/// The game-loop stall watch: when the game's loop thread stops beating for kLoopStallMs, one minidump of the process
/// (every thread's stack) is written under <nevr root>\crashes, and one Warning line names its path and how long the
/// loop had been stuck. The process is not stopped: the watch reads the loop's beats and writes a file, nothing else.
///
/// The stall time is the stock CDeadlockMonitor timeout. echovr.exe's CDeadlockMonitor constructor (0x1401D29E0) stores
/// 10 at +0x34, and its thread procedure (0x1401D3850) compares the heartbeat at +0x2C with CTimer::Seconds() plus that
/// value before it writes null, the stock panic that deadlock_monitor.cpp turns off.
///
/// The beat is the loop thread's call into the per-frame dispatcher (DispatchPerFrameWork, frame/tick.cpp), which the
/// clock hooks drive. The loop thread is GameLoopThreadId() (lifecycle/crash_recovery.cpp). A beat is recorded before the
/// dispatcher's rate limit, so a loop that calls a clock each frame beats each frame. The check runs on the stock
/// CDeadlockMonitor thread, which the runtime keeps running with its stall check removed (patch/deadlock_monitor.cpp),
/// once a second. Nothing here runs on the loop thread, so a stuck loop cannot stop the check.
namespace nevr_loop_stall_watch {

/// Records a beat when the caller is the game-loop thread. Any thread may call it; only the loop thread's beats count.
void Beat();

/// Once a second, on the CDeadlockMonitor thread: when the newest beat is at least kLoopStallMs old and no dump has been
/// taken for that beat, writes one minidump and logs it. Dumps stop after a fixed count per run.
void Check();

}  // namespace nevr_loop_stall_watch
