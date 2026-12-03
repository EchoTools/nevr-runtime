/* SYNTHESIS -- custom tool code, not from binary */

/* ======================================================================
 * binary_bug_fixes — Bug fix hooks for verified binary bugs
 *
 * Hooks:
 * 0a. GetTimeMicroseconds — overflow-safe replacement (BUG #1, Critical)
 *     Original: (perfCount * 1000000) / perfFreq overflows INT64_MAX
 *     after ~10.68 days at 10MHz QPC or ~4.3 days at 25MHz QPC.
 *     Fix: split into quotient + remainder to avoid intermediate overflow.
 *     This also prevents BUG #2 (CleanupPeers mass disconnect) since
 *     bad timestamps never propagate.
 *
 * 0b. CTimer_GetMilliSeconds — overflow-safe replacement (BUG #2, High)
 *     Original: computes µs first (×10^6) then ÷1000 — same intermediate
 *     overflow as BUG #1 at ~10.68 days. CleanupPeers (the BUG #2 site)
 *     calls this function, so the µs fix alone does NOT prevent BUG #2.
 *     Fix: direct ms computation via quotient+remainder split to avoid
 *     intermediate overflow. Does NOT call original.
 *
 * 0c. EndMultiplayer — null deref prevention (BUG #6, High)
 *     Check pointer at arg1+0x2DA0 before double-deref that crashes.
 *
 * 0d. CPrecisionSleep::Wait — cached high-res timer (BUG #11, #12, High)
 *     Original: creates/destroys kernel timer each frame (180 kernel
 *     transitions/sec at 90fps) with standard-res timer. Fix: persistent
 *     high-res waitable timer created once at init. On a server it is the
 *     frame wait (#2109, patch/server_frame_wait.h): raw pings answered as
 *     they arrive, never an early return.
 *
 * 0e. CSpinWait::WaitForValue — the original's yield phase (BUG #14, High; #2110)
 *     The original spins with PAUSE up to its spin limit, then Sleep(0) for its first ten
 *     rounds and Sleep(1) a round after that. The hook keeps that sequence (spin_wait_rules.h)
 *     and the spin-limit check (N31); PAUSE is YieldProcessor().
 *
 * 0f. CPrecisionSleep::BusyWait — RET patch (BUG #13, High)
 *     Patches first byte to 0xC3 (RET). Eliminates the tight QPC + Sleep(0)
 *     spin loop. Only loses ~250us of busy-wait precision per frame.
 * ====================================================================== */

#include "runtime/patch/binary_bug_fixes.h"

#include "runtime/frame/frame_stats.h"
#include "runtime/frame/tick.h"
#include "runtime/patch/mode_patches.h"
#include "runtime/hook/hook_liveness.h"
#include "runtime/log/builtin_filter.h"
#include "runtime/hook/addresses.h"
#include "runtime/hook/patching.h"
#include "core/globals.h"
#include "core/logging.h"
#include "runtime/ext/plugin_loader.h"    // N68: TickPlugins
#include "runtime/ext/module_loader.h"    // N68: TickModules
#include "nevr/pc/nevr_common.h"      // N96: ResolveVA_Checked / ResolveVA_Unchecked

#include <atomic>

#ifdef _WIN32
#include <windows.h>
#include <cstring>
#include <string>
#include <MinHook.h>
#include "runtime/hook/process_memory.h"
#include "runtime/lifecycle/cli.h"              // g_isServer
#include "runtime/lifecycle/crash_recovery.h"   // ForceFatalExit, EnsureStackReserve
#include "runtime/patch/http_port_scan.h"       // HTTP session API port scan (#1511)
#include "runtime/patch/spin_wait_rules.h"      // #2110: the original's yield phase (Sleep(0) x10, then Sleep(1))
#include "runtime/patch/server_frame_wait_install.h"  // #2109: a server's frame wait
#endif

/* --------------------------------------------------------------------
 * Address constants (full VAs for address resolution)
 * -------------------------------------------------------------------- */

static constexpr uint64_t VA_GET_TIME_MICROSECONDS   = 0x1400D00C0;
static constexpr uint64_t VA_GET_TIME_MILLISECONDS   = 0x1400D0110;
static constexpr uint64_t VA_END_MULTIPLAYER         = 0x140162450;
static constexpr uint64_t VA_PRECISION_SLEEP_WAIT    = 0x1401CE0B0;
static constexpr uint64_t VA_PRECISION_SLEEP_BUSYWAIT = 0x1401CE4C0;
static constexpr uint64_t VA_SPINWAIT_WAIT_FOR_VALUE = 0x141500ED8;
static constexpr uint64_t VA_HTTP_LISTENER_BRINGUP   = 0x1401F5B00;  // BUG #62
static constexpr uint64_t VA_NETGAME_HOST_CHECK      = 0x140157FB0;  // DIAG, see issue #45

// N33: save original byte at BusyWait before RET patch, restore on Shutdown.
// The busy-wait's first byte as the game ships it (revault echovr.exe, VA 0x1401CE4C0: 48 89 5c 24). The install writes
// the RET over it and the shutdown restore writes the saved byte back over that RET (#1774: PatchBytes pins both).
static constexpr uint8_t BUSYWAIT_STOCK_BYTE = 0x48;
static constexpr uint8_t BUSYWAIT_RET_BYTE = 0xC3;

static uint8_t  s_busywait_original_byte = 0;
static bool     s_busywait_patched       = false;

/* Expected prologue at VA_HTTP_LISTENER_BRINGUP: MOV [RSP+8],RBX (relocatable,
 * clean 5-byte hook boundary). Validated before hooking to guard against the
 * loaded binary diverging from the echovr.exe that was disassembled. */
static constexpr uint8_t HTTP_LISTENER_PROLOGUE[5] = {0x48, 0x89, 0x5C, 0x24, 0x08};

/* Expected prologue at VA_NETGAME_HOST_CHECK (0x140157FB0): MOV [RSP+0x10],RDX
 * Verified in the disassembly: 0x140157fb0: 48 89 54 24 10. */
static constexpr uint8_t NETGAME_HOST_CHECK_PROLOGUE[5] = {0x48, 0x89, 0x54, 0x24, 0x10};

/* Expected prologues of the two hooks that had none (read from echovr.exe at the VA):
 *   VA_PRECISION_SLEEP_WAIT (0x1401CE0B0): push rdi; sub rsp,0x60; mov rdi,rcx
 *   VA_SPINWAIT_WAIT_FOR_VALUE (0x141500ED8): mov [rsp+8],rbx; mov [rsp+0x10],rsi */
static constexpr uint8_t PRECISION_SLEEP_WAIT_PROLOGUE[8] = {0x40, 0x57, 0x48, 0x83, 0xEC, 0x60, 0x48, 0x8B};
static constexpr uint8_t SPINWAIT_WAIT_FOR_VALUE_PROLOGUE[8] = {0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x74};

/* Expected prologue at VA_GET_TIME_MICROSECONDS (0x1400D00C0): SUB RSP,0x28
 * Same prologue at VA_GET_TIME_MILLISECONDS (0x1400D0110). Both verified in the disassembly. */
static constexpr uint8_t GET_TIME_MICROSECONDS_PROLOGUE[4] = {0x48, 0x83, 0xEC, 0x28};
static constexpr uint8_t GET_TIME_MILLISECONDS_PROLOGUE[4] = {0x48, 0x83, 0xEC, 0x28};

/* Expected prologue at VA_END_MULTIPLAYER (0x140162450): MOV [RSP+0x10],RBX
 * Verified in the disassembly: 0x140162450: 48 89 5c 24 10. */
static constexpr uint8_t END_MULTIPLAYER_PROLOGUE[5] = {0x48, 0x89, 0x5C, 0x24, 0x10};

/* CSpinWait::WaitForValue global spin limit offset (from ImageBase) */
static constexpr uintptr_t OFF_SPINWAIT_SPIN_LIMIT   = 0x2034500;

/* GetTimeMicroseconds global data offsets (from ImageBase 0x140000000) */
static constexpr uintptr_t OFF_TIME_OVERRIDE_FLAG  = 0x2099038;  // int64, non-zero = use cached value
static constexpr uintptr_t OFF_TIME_OVERRIDE_VALUE = 0x209CB00;  // uint64, cached microsecond value

/* --------------------------------------------------------------------
 * Module state
 * -------------------------------------------------------------------- */

static uintptr_t g_base = 0;
static bool g_initialized = false;
static int64_t s_cached_perf_freq = 0;  // QPC frequency, constant per process

#ifdef _WIN32
static HANDLE s_cached_timer = NULL;    // Persistent waitable timer for frame pacer

#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif
#endif

/* Address resolution comes from nevr_common.h — nevr::ResolveVA_Checked for
   init-time setup, nevr::ResolveVA_Unchecked for the one Shutdown site that
   needs it (N96). This file carries no file-static copy of either. */

#ifdef _WIN32

/* --------------------------------------------------------------------
 * Hook 0a — GetTimeMicroseconds overflow FIX (BUG #1, Critical)
 *
 * Original: return (perfCount * 1000000) / perfFreq
 * The multiplication overflows INT64_MAX after ~10.68 days at 10MHz
 * QPC or ~4.3 days at 25MHz (Ryzen). Wraps negative, producing
 * garbage timestamps that cascade to BUG #2 (CleanupPeers mass
 * disconnect via elapsed time wraparound).
 *
 * Fix: split into quotient + remainder to avoid intermediate overflow.
 *   (a * b) / c  =  (a / c) * b  +  ((a % c) * b) / c
 * where a = perfCount, b = 1000000, c = perfFreq.
 * Since perfFreq is typically 10-25MHz, (a % c) * 1000000 is at most
 * ~25 * 10^12, well within int64 range (~9.2 * 10^18).
 *
 * Does NOT call original — replaces computation entirely.
 * Replicates the global override check for paused/fixed time.
 * -------------------------------------------------------------------- */

using GetTimeMicroseconds_t = uint64_t(__fastcall*)();
static GetTimeMicroseconds_t s_origGetTimeMicroseconds = nullptr;

// The per-frame dispatcher lives in runtime/frame/tick.cpp: it shares no state
// with any of the bug fixes in this file, and only the hook that drives it lives
// here. Both call sites below hand it a
// microsecond timestamp — see that file for why GetTimeMicroseconds drives it
// rather than the engine's own frame pacer (N86).

/// Monotonic microseconds from QPC, overflow-safe.
///
/// (pc * 1000000) / pf overflows INT64_MAX after ~10.68 days at a 10 MHz QPC —
/// the same truncation this file exists to fix — so the whole and fractional
/// parts are computed separately and never multiplied together.
///
/// Returns 0 if the frequency was never cached; every caller treats 0 as
/// "no usable clock" rather than dividing by it.
static inline uint64_t QpcMicroseconds() {
    const int64_t pf = s_cached_perf_freq;
    if (pf <= 0) return 0;
    LARGE_INTEGER counter;
    QueryPerformanceCounter(&counter);
    const int64_t pc = counter.QuadPart;
    const int64_t whole = (pc / pf) * 1000000LL;
    const int64_t frac  = ((pc % pf) * 1000000LL) / pf;
    return static_cast<uint64_t>(whole + frac);
}

static uint64_t __fastcall GetTimeMicrosecondsHook() {
    nevr_hook_liveness::Mark(nevr_hook_liveness::kGetTimeMicroseconds);
    // #954: the frame-time probe. The game's main loop calls this once per iteration, and the call site is
    // the one return address below, so its callers cost one compare. The reading is taken before the
    // time-override return that follows (a paused clock must not hide a slow frame), and
    // __builtin_return_address has to be read in this body: a helper would see its own caller instead.
    // The ring push is wait-free and logs nothing (frame_stats.h).
    if (nevr_frame_stats::IsLoopHeadReturn(reinterpret_cast<uintptr_t>(__builtin_return_address(0)), g_base)) {
        nevr_frame_stats::OnLoopHead(QpcMicroseconds());
    }
    // Replicate the original's global override check.
    // When the engine pauses or fixes time, it sets a flag and cached value.
    volatile int64_t* override_flag = reinterpret_cast<volatile int64_t*>(
        g_base + OFF_TIME_OVERRIDE_FLAG);
    if (*override_flag != 0) {
        return *reinterpret_cast<volatile uint64_t*>(
            g_base + OFF_TIME_OVERRIDE_VALUE);
    }

    const uint64_t nowUs = QpcMicroseconds();

    // N86: drive per-frame work from here — this site is live in server mode,
    // PrecisionSleep::Wait is not. Rate-limited and re-entrancy-guarded inside.
    nevr_frame::DispatchPerFrameWork(nowUs);

    return nowUs;
}

/* --------------------------------------------------------------------
 * Hook 0b — CTimer_GetMilliSeconds overflow-safe replacement (BUG #2, High)
 *
 * Original fcn.1400d0110 (verified in the disassembly): computes microseconds first
 *   (perfCount * 1000000) / perfFreq, then divides by 1000. The x10^6
 *   intermediate overflows INT64_MAX after ~10.68 days at 10MHz QPC
 *   (~4.3 days at 25MHz) — same overflow as BUG #1.
 *
 * 8 callers including CleanupPeers @ 0x140F76500 (the BUG #2 mass
 * peer-disconnect site). The GetTimeMicroseconds fix (0a) does NOT
 * prevent BUG #2 because CleanupPeers calls this ms variant, not the
 * us variant — so BUG #2 was unmitigated until this fix.
 *
 * Fix: split into quotient + remainder to avoid intermediate overflow.
 *   (a * 1000) / c  =  (a / c) * 1000  +  ((a % c) * 1000) / c
 * Since perfFreq is typically 10-25MHz, (a % c) * 1000 is at most
 * ~25 * 10^9, well within int64 range (~9.2 * 10^18).
 *
 * Does NOT call original — replaces computation entirely.
 * Replicates the global override check for paused/fixed time.
 * -------------------------------------------------------------------- */

using GetTimeMilliseconds_t = uint64_t(__fastcall*)();
static GetTimeMilliseconds_t s_origGetTimeMilliseconds = nullptr;

static uint64_t __fastcall GetTimeMillisecondsHook() {
    nevr_hook_liveness::Mark(nevr_hook_liveness::kGetTimeMilliseconds);
    // Replicate the original's global override check.
    // When time is paused/fixed, the override stores microseconds.
    // CTimer_GetMilliSeconds returns that cached us value / 1000.
    volatile int64_t* override_flag = reinterpret_cast<volatile int64_t*>(
        g_base + OFF_TIME_OVERRIDE_FLAG);
    if (*override_flag != 0) {
        uint64_t us = *reinterpret_cast<volatile uint64_t*>(
            g_base + OFF_TIME_OVERRIDE_VALUE);
        return us / 1000;  // ms from cached us
    }

    LARGE_INTEGER counter;
    QueryPerformanceCounter(&counter);
    int64_t pc = counter.QuadPart;
    int64_t pf = s_cached_perf_freq;

    // Overflow-safe: (pc * 1000) / pf without intermediate overflow
    int64_t whole = (pc / pf) * 1000LL;
    int64_t frac  = ((pc % pf) * 1000LL) / pf;

    return static_cast<uint64_t>(whole + frac);
}

/* --------------------------------------------------------------------
 * Hook 0c — EndMultiplayer null deref detection
 *
 * Check the pointer at arg1 + 0x2DA0 before the double-deref that
 * crashes. Returns early to prevent the crash when NULL.
 * -------------------------------------------------------------------- */

using EndMultiplayer_t = void(__fastcall*)(int64_t arg1, int64_t arg2);
static EndMultiplayer_t s_origEndMultiplayer = nullptr;
static volatile LONG s_null_deref_count = 0;

static void __fastcall EndMultiplayerHook(int64_t arg1, int64_t arg2) {
    nevr_hook_liveness::Mark(nevr_hook_liveness::kEndMultiplayer);
    if (arg1 != 0) {
        int64_t* session_ptr = reinterpret_cast<int64_t*>(arg1 + 0x2DA0);
        if (*session_ptr == 0) {
            LONG count = InterlockedIncrement(&s_null_deref_count);
            // A once-off null deref is an absorbed engine bug; hundreds of them
            // in one session mean the invariant this fix relies on is not
            // holding, and the operator should be told the difference.
            if (count < 10) {
                Log(EchoVR::LogLevel::Warning,
                    "[NEVR.PATCH] EndMultiplayer: session ptr at +0x2DA0 is NULL (crash prevented, count=%ld)",
                    count);
            } else {
                Log(EchoVR::LogLevel::Error,
                    "[NEVR.PATCH] EndMultiplayer: session ptr at +0x2DA0 is NULL %ld times this session — "
                    "recurring, not one-off (crash prevented each time)",
                    count);
            }
            return;  // Skip the original — it would crash
        }
    }
    s_origEndMultiplayer(arg1, arg2);
}

/* --------------------------------------------------------------------
 * Hook 0d — CPrecisionSleep::Wait replacement (BUG #11, #12, High)
 *
 * Original creates and destroys a kernel timer handle every frame
 * (180 kernel transitions/sec at 90fps) and uses a standard timer
 * that can't accept CREATE_WAITABLE_TIMER_HIGH_RESOLUTION.
 *
 * Fix: use a persistent high-res waitable timer created once at init.
 * Timer precision improves from ~15.6ms to ~0.5ms on Windows 10 1803+.
 * Falls back to standard timer on older Windows.
 *
 * No other hook chains on this function (N26): this hook is its only owner.
 *
 * Who calls it: CClock::UpdateAndPace (0x1400cf4b7) when the clock is paced (mode
 * bit 0x10) and the frame ended inside its step, and CncaGame::RunMainLoop's frame
 * cap (0x14050bf50). A server's clock has been paced since #511 (mode bits 0x18), so
 * on a server this is the frame wait: every frame that ends inside its step comes
 * here, on the game loop thread, and nevr_server_frame_wait::Wait serves it (#2109).
 * N86's "zero entries on a server" was measured before #511, when the server's clock
 * was not paced. Per-frame work is still driven from GetTimeMicroseconds (N86): a
 * frame that overruns its step never waits.
 * -------------------------------------------------------------------- */

using PrecisionSleepWait_t = void(__fastcall*)(int64_t microseconds, int64_t unk, void* unk2);
static PrecisionSleepWait_t s_origPrecisionSleepWait = nullptr;

static void __fastcall PrecisionSleepWaitHook(int64_t microseconds, int64_t unk, void* unk2) {
    nevr_hook_liveness::Mark(nevr_hook_liveness::kPrecisionSleepWait);
    (void)unk;
    (void)unk2;

    // N69: claim crash-handler stack reserve on whatever thread runs the frame
    // pacer. InstallVEH only covers the thread that called it; this covers every
    // game thread that reaches our per-frame hook. thread_local one-shot — after
    // the first call on a thread this is a single bool test.
    EnsureStackReserve();

    // (nevr_hook_liveness::Mark above is the entry evidence this hook needs; no frame
    // counter is kept here.)

    // N68/N86/N110: ONE dispatcher, shared with GetTimeMicrosecondsHook.
    //
    // This path runs on a client and, since #511 paced the server's clock, on every
    // server frame that ends inside its step, so a hard-coded host flag would be wrong
    // for one of them: the shared dispatcher derives the flags from g_isServer and
    // gives this path the rate limit and re-entrancy guard the GetTimeMicroseconds path has.
    nevr_frame::DispatchPerFrameWork(QpcMicroseconds());

    if (microseconds <= 0) {
        SwitchToThread();
        return;
    }

    // #2109: a server's frame wait answers raw pings as they arrive and never returns early, on any thread (the overrun
    // delta-time patch depends on that). False only when the frame wait is not active; the patch is not in then, and
    // the wait below, which can end early, is said once.
    if (g_isServer) {
        if (nevr_server_frame_wait::Wait(microseconds)) return;
        nevr_server_frame_wait::NoteFallbackWait(microseconds);
    }

    if (s_cached_timer != NULL) {
        // High-precision wait using persistent timer handle.
        // Negative due_time = relative, in 100-nanosecond units.
        LARGE_INTEGER due_time;
        due_time.QuadPart = -(microseconds * 10);
        if (SetWaitableTimerEx(s_cached_timer, &due_time, 0, NULL, NULL, NULL, 0)) {
            DWORD timeout_ms = static_cast<DWORD>(microseconds / 1000) + 2;
            WaitForSingleObject(s_cached_timer, timeout_ms);
        }
    } else {
        // Fallback: millisecond-precision Sleep
        DWORD ms = static_cast<DWORD>(microseconds / 1000);
        if (ms < 1) ms = 1;
        Sleep(ms);
    }
}

/* --------------------------------------------------------------------
 * Hook 0e — CSpinWait::WaitForValue yield phase (BUG #14, High; #2110)
 *
 * The original's Sleep argument is `counter <= 0` with the counter starting at 10, so the
 * first ten yields are Sleep(0) and later rounds Sleep(1). The earlier reading ("the backoff
 * decreases from 10 ms to 0") was wrong; the disassembly is the source (0x141500ed8-0x141500f33).
 *
 * Signature: void __fastcall(uint32_t* ptr, uint32_t expected, uint32_t mask)
 * -------------------------------------------------------------------- */

using WaitForValue_t = void(__fastcall*)(volatile uint32_t* ptr, uint32_t expected, uint32_t mask);
static WaitForValue_t s_origWaitForValue = nullptr;

// Reasonable bounds for the game's native spin-limit global.
// The true value on echovr.exe 34 is ~4000; anything outside [100, 50000]
// indicates a version-drift silent misread (N31).
static constexpr uint32_t SPIN_LIMIT_MIN = 100;
static constexpr uint32_t SPIN_LIMIT_MAX = 50000;
static constexpr uint32_t SPIN_LIMIT_DEFAULT = 4000;

static void __fastcall WaitForValueHook(volatile uint32_t* ptr, uint32_t expected, uint32_t mask) {
    nevr_hook_liveness::Mark(nevr_hook_liveness::kSpinWaitForValue);
    // Read configurable spin limit from game's global data.
    // Validated against bounds to catch version-drift silent misread (N31).
    uint32_t spin_limit = *reinterpret_cast<volatile uint32_t*>(g_base + OFF_SPINWAIT_SPIN_LIMIT);
    if (spin_limit < SPIN_LIMIT_MIN || spin_limit > SPIN_LIMIT_MAX) {
        // spin_limit is read from a fixed game-binary global that cannot change
        // at runtime, so an out-of-bounds read here is out-of-bounds on every
        // call for the rest of the process — this is a hot spin-wait path, so
        // log the drift once (edge-triggered) rather than once per call.
        static std::atomic_bool s_spinLimitWarned{false};
        if (!s_spinLimitWarned.exchange(true)) {
            Log(EchoVR::LogLevel::Warning,
                "[NEVR.PATCH] WaitForValue spin_limit=%u out of bounds [%u,%u] at offset 0x%X — "
                "using default %u for remainder of session (version drift)",
                spin_limit, SPIN_LIMIT_MIN, SPIN_LIMIT_MAX,
                static_cast<unsigned int>(OFF_SPINWAIT_SPIN_LIMIT), SPIN_LIMIT_DEFAULT);
        }
        spin_limit = SPIN_LIMIT_DEFAULT;
    }

    // The original's yield phase (#2110): Sleep(0) for the first ten rounds, then Sleep(1) a round. The rounds are counted
    // from the wait's start, as the original counts them.
    uint32_t spin_count = 0;
    uint32_t rounds_done = 0;

    while ((*ptr & mask) != expected) {
        YieldProcessor();  // PAUSE instruction — yields to HT sibling
        spin_count++;
        if (spin_count >= spin_limit) {
            Sleep(nevr_spin_wait::SleepMsForRound(rounds_done));
            spin_count = 0;
            if (rounds_done < nevr_spin_wait::kYieldRounds) rounds_done++;  // saturates: only the yield phase matters
        }
    }
}

/* --------------------------------------------------------------------
 * Hook 0g — httpport HTTP-listener bind failure -> fatal (BUG #62, High)
 *
 * fcn.1401F5B00 is the game's HTTP API listener bring-up wrapper:
 *   uint64_t __fastcall(state, address, port) -> 1 on success, 0 on failure.
 * On a bind failure (port already in use) it frees the listener and returns 0,
 * but the caller (fcn.140157FB0) only logs "[NETGAME] Failed to bind HTTP
 * listener" and continues. The server then runs headless with a dead session
 * API — invisible to nevr-agent, so every match it hosts records ZERO tape
 * (silent, total data loss). Observed on gameserver-chi1 2026-06-28.
 *
 * Fix: in server mode, a 0 return is fatal. Force a real process exit (via
 * ForceFatalExit, which bypasses the server-mode ExitProcess suppression).
 * Client mode and the success path are passed through unchanged.
 * -------------------------------------------------------------------- */

using HttpListenerBringup_t = uint64_t(__fastcall*)(int64_t* state, const char* address, uint16_t port);
static HttpListenerBringup_t s_origHttpListenerBringup = nullptr;

static uint64_t __fastcall HttpListenerBringupHook(int64_t* state, const char* address, uint16_t port) {
    nevr_hook_liveness::Mark(nevr_hook_liveness::kHttpListenerBringup);
    // A 0 return leaves the wrapper's state untouched (its listener is freed), so the
    // same call is retried on the next port. Two clients on one host both get a session
    // API: the second takes 6722 and says so. Issue #1511.
    const nevr_http_port_scan::Scan scan = nevr_http_port_scan::ScanPorts(port, [&](uint16_t candidate) {
        nevr_http_port_scan::Attempt attempt;
        attempt.port = candidate;
        attempt.result = s_origHttpListenerBringup(state, address, candidate);
        attempt.error = attempt.result == 0 ? WSAGetLastError() : 0;
        return attempt;
    });
    const char* host = address ? address : "(null)";
    if (scan.bound()) {
        if (scan.attempts.size() == 1) {
            Log(EchoVR::LogLevel::Info, "[NEVR.PATCH] session API listening on %s:%u",
                host, static_cast<unsigned>(scan.port()));
        } else {
            Log(EchoVR::LogLevel::Info,
                "[NEVR.PATCH] session API listening on %s:%u (%u was taken: %s)",
                host, static_cast<unsigned>(scan.port()), static_cast<unsigned>(port),
                nevr_http_port_scan::ErrorMeaning(scan.attempts.front().error).c_str());
        }
        return scan.attempts.back().result;
    }
    const std::string tried = nevr_http_port_scan::DescribeAttempts(scan.attempts);
    if (g_isServer) {
        // PB1 (Rule 9): the wrapper's 0 return is the only failure signal; each attempt's
        // WSAGetLastError() is logged above in `tried`. A server with no HTTP API records
        // zero tape, so it still exits (BUG #62).
        Log(EchoVR::LogLevel::Error,
            "[NEVR.PATCH] HTTP API listener could not bind %s on any port tried (%s). A server with "
            "no HTTP API records zero tape — silent data loss. Forcing fatal exit (BUG #62).",
            host, tried.c_str());
        ForceFatalExit(62);  // bypasses server-mode ExitProcess suppression
    }
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.PATCH] session API not listening: no port tried was free (%s). Spectator and overlay "
        "tools that expect %s:%u will not reach this client.",
        tried.c_str(), host, static_cast<unsigned>(port));
    return 0;
}

/* --------------------------------------------------------------------
 * Diagnostic (issue #45): does -server ever get the "host authority" flag
 * bit1 set?
 *
 * fcn.140157fb0 (this hook's target) is the function that, among other
 * things, gates loading pnsradgameserver.  The gate is at 0x1401599b6-0x1401599e5;
 * the read of "server_plugin" (default "pnsradgameserver") follows at
 * 0x1401599e7, and the plugin loads iff
 *   (bit1 == 1 || (bit2 == 0 && bit6 == 1)) && FUN_140614b00() == 0
 * where the bits are in the flags qword at **(uintptr_t*)(netgame_this+0x2da0)
 * (MOV RAX,[RSI+0x2da0]; MOV RDX,[RAX]; then SHR/TEST on bits 1, 2 and 6).
 * The same host-authority predicate appears at three sites in
 * CR15NetGame::Update (0x1401bf9ad, 0x1401bfb7d, 0x1401bfd09).  This hook logs
 * the flags byte at entry, so a live -server run shows whether bit1 is set;
 * static analysis could not find the setter (indirect dispatch, and
 * a code search returns reconstruction-node noise for generic offset
 * patterns).  A -server run reaches this function once multiplayer begins, which
 * the state machine starts after the login (state_machine.cpp).
 *
 * DIAGNOSTIC ONLY — no behavior change, logs once per call and passes
 * through unmodified. Server mode only (client mode calls this constantly
 * during normal play and would flood the log for no reason here).
 * -------------------------------------------------------------------- */

using NetGameHostCheck_t = uint64_t(__fastcall*)(int64_t* netgameThis, int64_t param2);
static NetGameHostCheck_t s_origNetGameHostCheck = nullptr;
static std::atomic_bool s_netGameHostCheckLogged{false};

static uint64_t __fastcall NetGameHostCheckHook(int64_t* netgameThis, int64_t param2) {
    if (g_isServer && netgameThis && !s_netGameHostCheckLogged.exchange(true)) {
        uintptr_t flagsPtr = *reinterpret_cast<uintptr_t*>(
            reinterpret_cast<uint8_t*>(netgameThis) + 0x2da0);
        uint8_t flagsByte = flagsPtr ? *reinterpret_cast<uint8_t*>(flagsPtr) : 0;
        const int bit1 = (flagsByte >> 1) & 1;
        const int bit2 = (flagsByte >> 2) & 1;
        const int bit6 = (flagsByte >> 6) & 1;
        const bool granted = bit1 || (bit2 == 0 && bit6 == 1);
        Log(EchoVR::LogLevel::Info,
            "[NEVR.PATCH] DIAG netgame host-authority: granted=%s flags=0x%02x (bit1=%d bit2=%d bit6=%d)",
            granted ? "true" : "false", flagsByte, bit1, bit2, bit6);
    }
    return s_origNetGameHostCheck(netgameThis, param2);
}

#endif  // _WIN32

/* ====================================================================
 * Public API
 * ==================================================================== */

void nevr_binary_bug_fixes::Init(uintptr_t base_addr) {
    g_base = base_addr;

    if (g_initialized) {
        // nevr_binary_bug_fixes::Init has exactly one call site (initialize.cpp:374),
        // itself gated by Initialize()'s own one-shot guard (initialize.cpp:212-
        // 213). Under the current call graph this branch is unreachable; if it
        // ever fires, that means the single-call invariant was violated
        // elsewhere, which is worth a WARNING, not routine INFO.
        Log(EchoVR::LogLevel::Warning,
            "[NEVR.PATCH] BinaryBugFixes::Init called again after already initialized — ignoring "
            "(unexpected: Initialize() at initialize.cpp:212 is supposed to guarantee a single call)");
        return;
    }

    // No "installing binary bug fix hooks" starting line here — BootLogTee
    // already announces the "starting" half via the bootstrap channel
    // (initialize.cpp:373), and the paired outcome line below (hooks
    // installed: N succeeded, N failed) reports this exact event with full
    // detail moments later in this same function.

#ifdef _WIN32
    // Cache QPC frequency (constant per process, ~20ns on Windows, ~1-5us on Wine)
    LARGE_INTEGER freq;
    QueryPerformanceFrequency(&freq);
    s_cached_perf_freq = freq.QuadPart;
    Log(EchoVR::LogLevel::Debug, "[NEVR.PATCH] qpc_freq=%lld Hz",
        static_cast<long long>(s_cached_perf_freq));

    // Create persistent high-res waitable timer (BUG #11, #12 fix)
    // Try high-res first (Windows 10 1803+), fall back to standard
    if (s_cached_timer != NULL) {
        CloseHandle(s_cached_timer);
        s_cached_timer = NULL;
    }
    s_cached_timer = CreateWaitableTimerExW(NULL, NULL,
        CREATE_WAITABLE_TIMER_MANUAL_RESET | CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
        TIMER_ALL_ACCESS);
    if (s_cached_timer) {
        Log(EchoVR::LogLevel::Debug, "[NEVR.PATCH] timer=high_resolution");
    } else {
        s_cached_timer = CreateWaitableTimerW(NULL, TRUE, NULL);
        if (s_cached_timer) {
            Log(EchoVR::LogLevel::Info,
                "[NEVR.PATCH] timer=standard precision_ms=~15.6 (high-res unavailable, vs ~0.5ms "
                "high-res) — frame pacing degraded");
        } else {
            const DWORD err = GetLastError();
            Log(EchoVR::LogLevel::Warning,
                "[NEVR.PATCH] timer=failed error=%lu fallback=sleep precision_ms=~15.6 (both high-res "
                "and standard waitable timer creation failed)",
                err);
        }
    }

    struct HookEntry {
        uint64_t va;
        void* detour;
        void** original;
        const char* name;
        const uint8_t* prologue;  // required: the tool (verify_hook_invariants.py) rejects a nullptr row
        uint8_t prologue_len;     // byte count for prologue comparison (0 if no prologue)
        const char* why;          // what the hook changes and why; logged when it installs
    };

    HookEntry hooks[] = {
        { VA_GET_TIME_MICROSECONDS, (void*)&GetTimeMicrosecondsHook,
          (void**)&s_origGetTimeMicroseconds, "GetTimeMicroseconds",
          GET_TIME_MICROSECONDS_PROLOGUE, sizeof(GET_TIME_MICROSECONDS_PROLOGUE),
          "the microsecond timer overflows INT64 after about 10.7 days of uptime; replaced with an overflow-safe computation" },
        { VA_GET_TIME_MILLISECONDS, (void*)&GetTimeMillisecondsHook,
          (void**)&s_origGetTimeMilliseconds, "CTimer_GetMilliSeconds",
          GET_TIME_MILLISECONDS_PROLOGUE, sizeof(GET_TIME_MILLISECONDS_PROLOGUE),
          "the millisecond timer overflows the same way (CleanupPeers mass-disconnects on bad timestamps); replaced with an overflow-safe computation" },
        { VA_END_MULTIPLAYER, (void*)&EndMultiplayerHook,
          (void**)&s_origEndMultiplayer, "EndMultiplayer",
          END_MULTIPLAYER_PROLOGUE, sizeof(END_MULTIPLAYER_PROLOGUE),
          "a null pointer at arg1+0x2DA0 is dereferenced when multiplayer ends; checked before use" },
        { VA_PRECISION_SLEEP_WAIT, (void*)&PrecisionSleepWaitHook,
          (void**)&s_origPrecisionSleepWait, "CPrecisionSleep::Wait",
          PRECISION_SLEEP_WAIT_PROLOGUE, sizeof(PRECISION_SLEEP_WAIT_PROLOGUE),
          "it creates and destroys a kernel timer every frame (about 180 kernel transitions a second at 90 fps); uses one persistent high-resolution timer" },
        { VA_SPINWAIT_WAIT_FOR_VALUE, (void*)&WaitForValueHook,
          (void**)&s_origWaitForValue, "CSpinWait::WaitForValue",
          SPINWAIT_WAIT_FOR_VALUE_PROLOGUE, sizeof(SPINWAIT_WAIT_FOR_VALUE_PROLOGUE),
          "it yields the hyper-thread with PAUSE, then Sleep(0) for ten rounds and Sleep(1) a round after that, as the game does; the spin limit is bounds-checked (N31)" },
    };

    int installed = 0;
    int failed = 0;
    std::string failedNames;

    for (auto& h : hooks) {
        void* target = nevr::ResolveVA_Checked(g_base, h.va);
        if (!target) {
            Log(EchoVR::LogLevel::Warning,
                "[NEVR.PATCH] hook skipped name=%s va=0x%llX reason=address_unmapped",
                h.name, static_cast<unsigned long long>(h.va));
            if (!failedNames.empty()) failedNames += ", ";
            failedNames += h.name;
            failed++;
            continue;
        }

        // Prologue validation (N25/N28): verify expected bytes before hooking
        if (h.prologue && h.prologue_len > 0 &&
            memcmp(target, h.prologue, h.prologue_len) != 0) {
            // Read actual bytes for diagnostics
            uint8_t actual[4] = {0};
            memcpy(actual, target, sizeof(actual));
            Log(EchoVR::LogLevel::Warning,
                "[NEVR.PATCH] hook skipped name=%s va=0x%llX reason=prologue_mismatch "
                "expected=%02x%02x%02x%02x actual=%02x%02x%02x%02x",
                h.name, static_cast<unsigned long long>(h.va),
                h.prologue[0], h.prologue[1], h.prologue[2], h.prologue[3],
                actual[0], actual[1], actual[2], actual[3]);
            if (!failedNames.empty()) failedNames += ", ";
            failedNames += h.name;
            failed++;
            continue;
        }

        // The prologue matched above. PatchDetour reports the MinHook stage and
        // status on failure and records the installed target with HookGuard.
        *h.original = target;
        if (PatchDetour(h.original, h.detour, h.name)) {
            Log(EchoVR::LogLevel::Info,
                "[NEVR.PATCH] hooked name=%s va=0x%llX why=\"%s\"",
                h.name, static_cast<unsigned long long>(h.va), h.why);
            installed++;
        } else {
            Log(EchoVR::LogLevel::Warning,
                "[NEVR.PATCH] hook failed name=%s va=0x%llX reason=%s",
                h.name, static_cast<unsigned long long>(h.va), nevr_hooking::LastAttachError());
            *h.original = nullptr;
            if (!failedNames.empty()) failedNames += ", ";
            failedNames += h.name;
            failed++;
        }
    }

    // BUG #13 fix: patch CPrecisionSleep::BusyWait to RET (0xC3)
    // Eliminates the tight QPC + Sleep(0) spin loop that starves the HT sibling.
    // NOT SwitchToThread — the disassembly shows the call at 0x1401CE510 as Sleep, and
    // SwitchToThread's IAT slot (0x1416C37F0) has only two xrefs in the whole
    // binary, both CRT/ConcRT, none in this function.
    // The WaitableTimer phase in Wait handles the bulk of the sleep;
    // only the final ~250us of busy-wait precision is lost.
    void* busywait = nevr::ResolveVA_Checked(g_base, VA_PRECISION_SLEEP_BUSYWAIT);
    if (!busywait) {
        Log(EchoVR::LogLevel::Warning,
            "[NEVR.PATCH] hook skipped name=CPrecisionSleep::BusyWait va=0x%llX reason=address_unmapped",
            static_cast<unsigned long long>(VA_PRECISION_SLEEP_BUSYWAIT));
        if (!failedNames.empty()) failedNames += ", ";
        failedNames += "CPrecisionSleep::BusyWait";
        failed++;
    } else {
        // Save original byte before overwriting — N33: restore on Shutdown.
        memcpy(&s_busywait_original_byte, busywait, 1);
        uint8_t ret_byte = BUSYWAIT_RET_BYTE;
        if (WriteBusyWaitByte(busywait, &ret_byte, s_busywait_patched, true,
                              [](void* address, const uint8_t* byte, size_t size) {
                                  // Written only over the stock first byte; PatchBytes refuses any other (#1774).
                                  return PatchBytes(address, &BUSYWAIT_STOCK_BYTE, byte, size,
                                                    "CPrecisionSleep::BusyWait") != FALSE;
                              })) {
            Log(EchoVR::LogLevel::Info,
                "[NEVR.PATCH] patched name=CPrecisionSleep::BusyWait va=0x%llX why=\"its QPC + Sleep(0) spin loop starves the hyper-thread sibling; now returns immediately (costs about 250 us of frame-pacing precision)\" saved_orig_byte=0x%02X",
                static_cast<unsigned long long>(VA_PRECISION_SLEEP_BUSYWAIT),
                static_cast<unsigned int>(s_busywait_original_byte));
            installed++;
        } else {
            Log(EchoVR::LogLevel::Warning,
                "[NEVR.PATCH] patch refused name=CPrecisionSleep::BusyWait va=0x%llX — the byte patch refused it (its own Warning names why)",
                static_cast<unsigned long long>(VA_PRECISION_SLEEP_BUSYWAIT));
            if (!failedNames.empty()) failedNames += ", ";
            failedNames += "CPrecisionSleep::BusyWait";
            failed++;
        }
    }

    // BUG #62 fix: httpport HTTP-listener bind failure must be fatal (server mode).
    // Validate the prologue before hooking — this is going toward production, and a
    // wrong/mismatched target would be a blind hook into the wrong code.
    {
        void* target = nevr::ResolveVA_Checked(g_base, VA_HTTP_LISTENER_BRINGUP);
        if (!target) {
            Log(EchoVR::LogLevel::Warning,
                "[NEVR.PATCH] hook skipped name=HTTPListenerBringup va=0x%llX reason=address_unmapped",
                static_cast<unsigned long long>(VA_HTTP_LISTENER_BRINGUP));
            if (!failedNames.empty()) failedNames += ", ";
            failedNames += "HTTPListenerBringup";
            failed++;
        } else if (memcmp(target, HTTP_LISTENER_PROLOGUE, sizeof(HTTP_LISTENER_PROLOGUE)) != 0) {
            uint8_t actual[4];
            memcpy(actual, target, 4);
            Log(EchoVR::LogLevel::Warning,
                "[NEVR.PATCH] hook failed name=HTTPListenerBringup va=0x%llX "
                "expected=%02x%02x%02x%02x actual=%02x%02x%02x%02x reason=prologue_mismatch",
                static_cast<unsigned long long>(VA_HTTP_LISTENER_BRINGUP),
                HTTP_LISTENER_PROLOGUE[0], HTTP_LISTENER_PROLOGUE[1],
                HTTP_LISTENER_PROLOGUE[2], HTTP_LISTENER_PROLOGUE[3],
                actual[0], actual[1], actual[2], actual[3]);
            if (!failedNames.empty()) failedNames += ", ";
            failedNames += "HTTPListenerBringup";
            failed++;
        } else {
            // The prologue matched above; report the hook lifecycle failure
            // rather than repeating bytes known to match.
            s_origHttpListenerBringup = reinterpret_cast<decltype(s_origHttpListenerBringup)>(target);
            if (PatchDetour(&s_origHttpListenerBringup,
                            reinterpret_cast<PVOID>(&HttpListenerBringupHook), "HTTPListenerBringup")) {
                Log(EchoVR::LogLevel::Info,
                    "[NEVR.PATCH] hooked name=HTTPListenerBringup va=0x%llX why=\"the engine only logs a failed HTTP API listener bind and keeps running, leaving a server with a dead session API; a bind failure is now fatal in server mode\"",
                    static_cast<unsigned long long>(VA_HTTP_LISTENER_BRINGUP));
                installed++;
            } else {
                Log(EchoVR::LogLevel::Warning,
                    "[NEVR.PATCH] hook failed name=HTTPListenerBringup va=0x%llX reason=%s",
                    static_cast<unsigned long long>(VA_HTTP_LISTENER_BRINGUP), nevr_hooking::LastAttachError());
                s_origHttpListenerBringup = nullptr;
                if (!failedNames.empty()) failedNames += ", ";
                failedNames += "HTTPListenerBringup";
                failed++;
            }
        }
    }

    // DIAG — see issue #45.
    //
    // Installed unconditionally.  This Init() runs during early DLL load,
    // before PreprocessCommandLineHook (boot.cpp) runs
    // PreflightRuntimeBootstrap, the only place g_isServer is set (from argv),
    // so gating the install on g_isServer would never install it.  The hook
    // body (NetGameHostCheckHook) re-checks g_isServer at call time, when it is
    // set.  This block's status is folded into the aggregate summary below: the
    // loop's installed/failed counters do not cover it, so a DIAG-hook failure
    // would otherwise be visible only by separately scanning for its own Warning.
    const char* diagNetGameHostCheckStatus = "not_attempted";
    {
        void* target = nevr::ResolveVA_Checked(g_base, VA_NETGAME_HOST_CHECK);
        if (!target) {
            diagNetGameHostCheckStatus = "address_unmapped";
            Log(EchoVR::LogLevel::Warning,
                "[NEVR.PATCH] DIAG hook skipped name=NetGameHostCheck va=0x%llX reason=address_unmapped",
                static_cast<unsigned long long>(VA_NETGAME_HOST_CHECK));
        } else if (memcmp(target, NETGAME_HOST_CHECK_PROLOGUE, sizeof(NETGAME_HOST_CHECK_PROLOGUE)) != 0) {
            diagNetGameHostCheckStatus = "prologue_mismatch";
            uint8_t actual[4];
            memcpy(actual, target, sizeof(actual));
            Log(EchoVR::LogLevel::Warning,
                "[NEVR.PATCH] DIAG hook failed name=NetGameHostCheck va=0x%llX reason=prologue_mismatch "
                "expected=%02x%02x%02x%02x actual=%02x%02x%02x%02x",
                static_cast<unsigned long long>(VA_NETGAME_HOST_CHECK),
                NETGAME_HOST_CHECK_PROLOGUE[0], NETGAME_HOST_CHECK_PROLOGUE[1],
                NETGAME_HOST_CHECK_PROLOGUE[2], NETGAME_HOST_CHECK_PROLOGUE[3],
                actual[0], actual[1], actual[2], actual[3]);
        } else {
            s_origNetGameHostCheck = reinterpret_cast<decltype(s_origNetGameHostCheck)>(target);
            if (PatchDetour(&s_origNetGameHostCheck,
                            reinterpret_cast<PVOID>(&NetGameHostCheckHook), "NetGameHostCheck")) {
                diagNetGameHostCheckStatus = "hooked";
                Log(EchoVR::LogLevel::Info,
                    "[NEVR.PATCH] DIAG hooked name=NetGameHostCheck va=0x%llX",
                    static_cast<unsigned long long>(VA_NETGAME_HOST_CHECK));
            } else {
                diagNetGameHostCheckStatus = nevr_hooking::LastAttachError();
                Log(EchoVR::LogLevel::Warning,
                    "[NEVR.PATCH] DIAG hook failed name=NetGameHostCheck va=0x%llX reason=%s",
                    static_cast<unsigned long long>(VA_NETGAME_HOST_CHECK), nevr_hooking::LastAttachError());
                s_origNetGameHostCheck = nullptr;
            }
        }
    }

    // Aggregate summary per docs/standards/logging.md Rule 5
    Log(failed == 0 ? EchoVR::LogLevel::Info : EchoVR::LogLevel::Warning,
        "[NEVR.PATCH] hooks installed: %d succeeded, %d failed (failed: %s); diag netgame-host-check: %s",
        installed, failed,
        failedNames.empty() ? "none" : failedNames.c_str(),
        diagNetGameHostCheckStatus);

    g_initialized = (installed > 0);
#endif
}

bool nevr_binary_bug_fixes::FrameWaitOwned() {
#ifdef _WIN32
    return s_origPrecisionSleepWait != nullptr;
#else
    return false;
#endif
}

void nevr_binary_bug_fixes::Shutdown() {
    if (!g_initialized) return;
    // N86-class checkpoint: the DIAG hook's own payload line (NetGameHostCheckHook)
    // is confirmed to never fire in the exact hang scenario it was built to
    // diagnose (issue #45) — without this,
    // "installed but silent" and "installed and genuinely nothing to report"
    // look identical (total silence) in the log.
    if (s_origNetGameHostCheck != nullptr && !s_netGameHostCheckLogged.load()) {
        Log(EchoVR::LogLevel::Warning,
            "[NEVR.PATCH] DIAG NetGameHostCheck hook installed but never invoked this session "
            "(confirms fcn.140157fb0 not reached in -server mode)");
    }
    Log(EchoVR::LogLevel::Info,
        "[NEVR.PATCH] binary bug fixes shutdown null_deref=%ld",
        s_null_deref_count);
#ifdef _WIN32
    struct { void** orig; uint64_t va; } entries[] = {
        { (void**)&s_origGetTimeMicroseconds, VA_GET_TIME_MICROSECONDS },
        { (void**)&s_origGetTimeMilliseconds, VA_GET_TIME_MILLISECONDS },
        { (void**)&s_origEndMultiplayer, VA_END_MULTIPLAYER },
        { (void**)&s_origPrecisionSleepWait, VA_PRECISION_SLEEP_WAIT },
        { (void**)&s_origWaitForValue, VA_SPINWAIT_WAIT_FOR_VALUE },
        { (void**)&s_origHttpListenerBringup, VA_HTTP_LISTENER_BRINGUP },
        { (void**)&s_origNetGameHostCheck, VA_NETGAME_HOST_CHECK },
    };
    // Unchecked deliberately (N96). Two reasons, both measured:
    //   1. The `*e.orig != nullptr` guard IS the record that the install-time
    //      checked resolve succeeded — MinHook writes *ppOriginal only on
    //      success (extern/minhook/src/hook.c:633-634).
    //   2. It is the SAFER form here. MH_ALL_HOOKS is NULL
    //      (extern/minhook/include/MinHook.h:88), so a checked resolve
    //      returning nullptr would turn this into MH_DisableHook(MH_ALL_HOOKS)
    //      and disable every hook in the process instead of one.
    for (auto& e : entries) {
        if (*e.orig != nullptr) {
            MH_DisableHook(nevr::ResolveVA_Unchecked(g_base, e.va));
        }
    }
    // N33: restore original byte at BusyWait — the RET patch is a direct
    // ProcessMemcpy, not a MinHook table hook, so it must be undone manually.
    if (s_busywait_patched) {
        void* busywait = nevr::ResolveVA_Checked(g_base, VA_PRECISION_SLEEP_BUSYWAIT);
        if (busywait) {
            // The restore gives back the byte the install's RET replaced: the same owner's record is forgotten first
            // (PatchBytesRewrite), and the write is refused unless the site still holds that RET (#1774).
            if (WriteBusyWaitByte(busywait, &s_busywait_original_byte, s_busywait_patched, false,
                                  [](void* address, const uint8_t* byte, size_t size) {
                                      return PatchBytesRewrite(address, &BUSYWAIT_RET_BYTE, byte, size,
                                                               "CPrecisionSleep::BusyWait") != FALSE;
                                  })) {
                Log(EchoVR::LogLevel::Info,
                    "[NEVR.PATCH] binary bug fixes shutdown restored BusyWait byte 0x%02X at va=0x%llX",
                    static_cast<unsigned int>(s_busywait_original_byte),
                    static_cast<unsigned long long>(VA_PRECISION_SLEEP_BUSYWAIT));
            } else {
                Log(EchoVR::LogLevel::Warning,
                    "[NEVR.PATCH] restore refused name=CPrecisionSleep::BusyWait va=0x%llX — the byte patch refused it (its own Warning names why)",
                    static_cast<unsigned long long>(VA_PRECISION_SLEEP_BUSYWAIT));
            }
        } else {
            Log(EchoVR::LogLevel::Warning,
                "[NEVR.PATCH] restore failed name=CPrecisionSleep::BusyWait va=0x%llX reason=address_unmapped",
                static_cast<unsigned long long>(VA_PRECISION_SLEEP_BUSYWAIT));
        }
    }
    if (s_cached_timer != NULL) {
        CloseHandle(s_cached_timer);
        s_cached_timer = NULL;
    }
#endif
}
