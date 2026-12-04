#include "runtime/log/error_dialog_level.h"

#include <windows.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <string>

#include "core/logging.h"
#include "nevr/pc/nevr_common.h"
#include "runtime/hook/addresses.h"
#include "runtime/hook/patching.h"
#include "runtime/log/error_dialog_depth.h"

namespace nevr_error_dialog {
namespace {

// echovr.exe 0x1400EA730: void(HWND owner, const char* message, const char* title). The message goes to MessageBoxW
// as its text and the title as its caption (the disassembly at 0x1400EA7AA on).
using ErrorDialogFn = void (*)(HWND owner, const char* message, const char* title);

constexpr std::array<std::uint8_t, 16> kPrologue = {0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x6C,
                                                    0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x57};

ErrorDialogFn g_original = nullptr;

// How long the game's modal box may wait for a click. Both callers end the process once the box returns (0x1400dcddc: the call is followed
// by `exit(-1)` at 0x1400dcde6; ShowInitializationError 0x140511c5a: the caller ends the game after it), so nothing is lost by ending it
// ourselves. Under Wine the box can open where nobody sees it (behind the game's window, or on the desktop while the player is in the
// headset), and the main thread then waits in MessageBoxW for ever: the 2026-12-04 02:48 UTC run logged "Failed to create OVR D3D swap
// chain: XR_ERROR_VALIDATION_FAILURE", this box's lines, and nothing else for minutes, its main thread asleep in a Wine wait.
constexpr DWORD kDialogTimeoutMs = 20000;
// The code the game's own caller exits with after the box (0x1400dcde1: MOV ECX,0xffffffff before the exit call).
constexpr UINT kDialogExitCode = 0xFFFFFFFFU;

DWORD WINAPI DialogWatchdog(LPVOID param) {
  const HANDLE closed = static_cast<HANDLE>(param);
  if (WaitForSingleObject(closed, kDialogTimeoutMs) == WAIT_TIMEOUT) {
    Log(EchoVR::LogLevel::Error,
        "[NEVR.LOGFILTER] game error dialog unanswered timeout_ms=%lu exit_code=%u; the game cannot start (see the error lines above) and "
        "would end once the box closed, so the process ends now instead of waiting on a box nobody may see",
        static_cast<unsigned long>(kDialogTimeoutMs), kDialogExitCode);
    TerminateProcess(GetCurrentProcess(), kDialogExitCode);
  }
  return 0;
}

void ErrorDialogHook(HWND owner, const char* message, const char* title) {
  // The event and the thread live until the process ends (the box is followed by the exit), so neither is closed here.
  const HANDLE closed = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  HANDLE watchdog = nullptr;
  if (closed != nullptr) watchdog = CreateThread(nullptr, 0, &DialogWatchdog, closed, 0, nullptr);
  if (watchdog == nullptr) {
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.LOGFILTER] game error dialog watchdog not started error=%lu; the box waits for a click with no time limit",
        static_cast<unsigned long>(GetLastError()));
  }
  Run([&] { g_original(owner, message, title); });
  if (closed != nullptr) SetEvent(closed);
}

std::string Hex(const void* address, std::size_t count) {
  std::string out;
  char byte[4];
  for (std::size_t i = 0; i < count; ++i) {
    std::snprintf(byte, sizeof(byte), "%02x", static_cast<const std::uint8_t*>(address)[i]);
    out += byte;
  }
  return out;
}

}  // namespace

void Install(std::uintptr_t gameBase) {
  const unsigned long long va = 0x140000000ULL + nevr_patch_addresses::GAME_ERROR_DIALOG;
  g_original = reinterpret_cast<ErrorDialogFn>(gameBase + nevr_patch_addresses::GAME_ERROR_DIALOG);
  if (!nevr::ValidatePrologue(reinterpret_cast<const void*>(g_original), kPrologue.data(), kPrologue.size())) {
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.LOGFILTER] hook failed name=GameErrorDialog va=0x%llX expected=%s actual=%s; the lines the game's error "
        "dialog logs keep the game's level (info) instead of error",
        va, Hex(kPrologue.data(), kPrologue.size()).c_str(), Hex(reinterpret_cast<const void*>(g_original), kPrologue.size()).c_str());
    g_original = nullptr;
    return;
  }
  // PatchDetour records the target with HookGuard and logs its own Warning when the hook fails (N84, N126).
  if (!PatchDetour(&g_original, reinterpret_cast<PVOID>(&ErrorDialogHook), "GameErrorDialog")) {
    g_original = nullptr;
    return;
  }
  Log(EchoVR::LogLevel::Info,
      "[NEVR.LOGFILTER] game error dialog hooked va=0x%llX; the title and message it logs are recorded at error", va);
}

}  // namespace nevr_error_dialog
