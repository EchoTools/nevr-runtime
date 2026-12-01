// The clean exit of the EchoCombat port (runtime/combat/clean_exit.h): Cat's TerminateProcess stub on the engine's teardown call.
// The bytes, the stub and the write gate are the ones veilnet.cpp used, moved here so that veilnet.cpp can be deleted. The
// switch is combat.clean_exit (on by default). Nothing here installs on import: Start is called from combat.cpp.
//
// CR15Game's shutdown (+0x1223a0, its vslot 7, run once by Main_ as the game quits) logs the player out, then hands over to the
// engine's own teardown (+0x512590, the call at +0x122755). That teardown frees every resource, and one GPU particle effect's
// instance list is broken by then (+0x633643 reads through -1), so nearly every close with EchoCombat's data ended in an access
// violation and a BugSplat report. The call ends the process there instead (the logout and everything before it has run). The
// stub calls TerminateProcess itself and is never freed, so it outlives this DLL: nothing to undo.

#include "runtime/combat/clean_exit.h"

#include "runtime/combat/plugin_compat.h"  // first, for winsock2.h before windows.h (as veilnet.cpp)

#include <cstdint>
#include <cstring>

#include <windows.h>

#include "core/logging.h"
#include "runtime/combat/write_gate.h"
#include "runtime/hook/process_memory.h"

namespace nevr_combat::clean_exit {
namespace {

constexpr uintptr_t TEARDOWN_CALL_RVA = 0x122752;
constexpr uint8_t TEARDOWN_CALL_BYTES[] = { 0x48, 0x8b, 0xcf, 0xe8, 0x36, 0xfe, 0x3e, 0x00 };   // mov rcx, rdi; call +0x512590

bool g_quick_exit = false;  // the clean exit is in place

void InstallQuickExit() {
    static bool done;
    if (done) return;
    uint8_t *base = (uint8_t *)GetModuleHandleW(nullptr);
    uint8_t *call = base + TEARDOWN_CALL_RVA + 3;
    if (memcmp(base + TEARDOWN_CALL_RVA, TEARDOWN_CALL_BYTES, sizeof TEARDOWN_CALL_BYTES) != 0) {
        Log(EchoVR::LogLevel::Warning, "[NEVR.COMBAT] clean exit: shutdown call not found (another build?): the game exits as stock");
        return;
    }
    uint8_t *stub = nullptr;                              // a call rel32 reaches +-2 GB
    for (uintptr_t at = ((uintptr_t)base & ~0xffffull) - 0x10000; at > (uintptr_t)base - 0x70000000; at -= 0x10000)
        if ((stub = (uint8_t *)VirtualAlloc((void *)at, 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE))) break;
    if (!stub) {
        Log(EchoVR::LogLevel::Warning, "[NEVR.COMBAT] clean exit: no room for the shutdown stub: the game exits as stock");
        return;
    }
    uint8_t code[] = {
        0x48, 0xc7, 0xc1, 0xff, 0xff, 0xff, 0xff,         // mov rcx, -1 (this process)
        0x31, 0xd2,                                       // xor edx, edx (exit code 0)
        0x48, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0,               // mov rax, TerminateProcess
        0xff, 0xe0,                                       // jmp rax
    };
    uint64_t fn = (uint64_t)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "TerminateProcess");
    if (!fn) {
        Log(EchoVR::LogLevel::Warning, "[NEVR.COMBAT] clean exit: TerminateProcess not found, the game exits as stock");
        return;
    }
    memcpy(code + 11, &fn, 8);
    memcpy(stub, code, sizeof code);
    int32_t rel = (int32_t)(stub - (call + 5));
    // The patch and its stub pass the write gate, or nothing is written.
    if (!::nevr_combat::GateWrite(call + 1, 4, "VeilNet clean exit call rel32 (CR15Game shutdown teardown call)") ||
        !::nevr_combat::GateWrite(stub, sizeof code, "VeilNet clean exit stub")) {
        Log(EchoVR::LogLevel::Warning,
            "[NEVR.COMBAT] clean exit refused at +0x%llx: it overlaps a range the runtime owns; the game exits as stock",
            (unsigned long long)TEARDOWN_CALL_RVA);
        return;
    }
    // Written through ProcessMemcpy, which records the range in the runtime's registry (write_ranges.h).
    DWORD error = 0;
    if (!ProcessMemcpy(call + 1, &rel, 4, &error, "VeilNet clean exit call rel32")) {
        Log(EchoVR::LogLevel::Warning, "[NEVR.COMBAT] clean exit: patch failed (error %lu), the game exits as stock",
            static_cast<unsigned long>(error));
        return;
    }
    done = true;
    g_quick_exit = true;
    Log(EchoVR::LogLevel::Info, "[NEVR.COMBAT] clean exit: the engine's teardown is skipped once the game has shut down (+0x%llx)",
        (unsigned long long)TEARDOWN_CALL_RVA);
}

}  // namespace

bool Start() {
    InstallQuickExit();
    return g_quick_exit;
}

bool Installed() { return g_quick_exit; }

}  // namespace nevr_combat::clean_exit
