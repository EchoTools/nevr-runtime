#include "runtime/frame/loop_stall_watch.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <dbghelp.h>

#include <atomic>
#include <cstddef>
#include <string>

#include "core/logging.h"
#include "core/nevr_root.h"
#include "runtime/lifecycle/crash_recovery.h"

namespace nevr_loop_stall_watch {
namespace {

// The stock timeout, in milliseconds (see loop_stall_watch.h for the address it comes from).
constexpr ULONGLONG kLoopStallMs = 10000;
// The dumps one run may write. A loop that stalls again after a dump is written is a new stall, and each costs a file.
constexpr int kMaxStallDumps = 3;

// MiniDumpWriteDump is resolved from the system dbgcore.dll the host uses (host_dllmain.cpp), so the runtime does not import it.
using MiniDumpWriteDumpFn = BOOL(WINAPI*)(HANDLE, DWORD, HANDLE, MINIDUMP_TYPE, PMINIDUMP_EXCEPTION_INFORMATION,
                                          PMINIDUMP_USER_STREAM_INFORMATION, PMINIDUMP_CALLBACK_INFORMATION);
constexpr char kMiniDumpWriteDumpProc[] = "MiniDumpWriteDump";

// dbgcore.dll by its full path in the system directory: a bare name would search the game's own folder first.
HMODULE LoadSystemDbgCore() {
  wchar_t directory[MAX_PATH] = {};
  const UINT length = GetSystemDirectoryW(directory, MAX_PATH);
  if (length == 0 || length >= MAX_PATH) return nullptr;
  return LoadLibraryW((std::wstring(directory) + L"\\dbgcore.dll").c_str());
}

std::atomic<ULONGLONG> g_beatMs{0};        // GetTickCount64 of the newest beat from the loop thread; 0 until the first one
std::atomic<ULONGLONG> g_dumpedBeatMs{0};  // the beat the last dump was taken for: one dump per stall
std::atomic<int> g_dumps{0};
std::atomic<bool> g_armedLogged{false};
std::atomic<bool> g_capLogged{false};

// Creates every directory of `dir` that is missing. The result is read back: the directory must exist when this returns true.
bool EnsureDirectory(const std::string& dir) {
  for (std::size_t at = 0; at < dir.size(); ++at) {
    if (dir[at] != '\\' && dir[at] != '/') continue;
    if (at == 0) continue;
    CreateDirectoryA(dir.substr(0, at).c_str(), nullptr);  // a drive prefix or an existing folder fails here; the read-back decides
  }
  CreateDirectoryA(dir.c_str(), nullptr);
  const DWORD attributes = GetFileAttributesA(dir.c_str());
  return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

// Writes one minidump of this process, with every thread's stack, and logs its path. Runs on the CDeadlockMonitor thread.
void WriteStallDump(ULONGLONG stuckMs, unsigned long loop) {
  const std::string crashes = nevr_root::CrashesDir(nevr_root::RootA());
  if (crashes.empty()) {
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.CRASH] game loop stall dump failed stage=no_root error=0 stuck_ms=%llu loop_thread=%lu (the process keeps running)",
        static_cast<unsigned long long>(stuckMs), loop);
    return;
  }
  if (!EnsureDirectory(crashes)) {
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.CRASH] game loop stall dump failed stage=create_dir error=%lu stuck_ms=%llu loop_thread=%lu (the process keeps running)",
        static_cast<unsigned long>(GetLastError()), static_cast<unsigned long long>(stuckMs), loop);
    return;
  }

  const int sequence = g_dumps.load(std::memory_order_relaxed);
  const std::string path = crashes + "\\loop-stall-" + GetRunId() + "-" + std::to_string(sequence) + ".dmp";

  const HMODULE dbgcore = LoadSystemDbgCore();
  const auto writeDump = dbgcore != nullptr
                             ? reinterpret_cast<MiniDumpWriteDumpFn>(GetProcAddress(dbgcore, kMiniDumpWriteDumpProc))
                             : nullptr;
  if (writeDump == nullptr) {
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.CRASH] game loop stall dump failed stage=dbgcore error=%lu stuck_ms=%llu loop_thread=%lu (the process keeps running)",
        static_cast<unsigned long>(GetLastError()), static_cast<unsigned long long>(stuckMs), loop);
    return;
  }

  HANDLE file = CreateFileA(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (file == INVALID_HANDLE_VALUE) {
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.CRASH] game loop stall dump failed stage=create_file error=%lu stuck_ms=%llu loop_thread=%lu path=%s (the process keeps running)",
        static_cast<unsigned long>(GetLastError()), static_cast<unsigned long long>(stuckMs), loop, path.c_str());
    return;
  }

  // Normal holds each thread's stack; ThreadInfo adds each thread's id and context. No exception: the process is not stopped.
  const MINIDUMP_TYPE type = static_cast<MINIDUMP_TYPE>(MiniDumpNormal | MiniDumpWithThreadInfo);
  const BOOL ok = writeDump(GetCurrentProcess(), GetCurrentProcessId(), file, type, nullptr, nullptr, nullptr);
  const DWORD writeError = ok == FALSE ? GetLastError() : 0;
  FlushFileBuffers(file);
  const DWORD size = GetFileSize(file, nullptr);
  CloseHandle(file);

  if (ok == FALSE) {
    DeleteFileA(path.c_str());
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.CRASH] game loop stall dump failed stage=write_dump error=%lu stuck_ms=%llu loop_thread=%lu (the process keeps running)",
        static_cast<unsigned long>(writeError), static_cast<unsigned long long>(stuckMs), loop);
    return;
  }
  Log(EchoVR::LogLevel::Warning,
      "[NEVR.CRASH] game loop stall dump written path=%s stuck_ms=%llu loop_thread=%lu bytes=%lu (the process keeps running; the dump holds each thread's stack)",
      path.c_str(), static_cast<unsigned long long>(stuckMs), loop, static_cast<unsigned long>(size));
}

}  // namespace

void Beat() {
  const unsigned long loop = GameLoopThreadId();
  if (loop == 0 || loop != GetCurrentThreadId()) return;
  if (!g_armedLogged.exchange(true)) {
    Log(EchoVR::LogLevel::Info, "[NEVR.CRASH] game loop stall watch armed loop_thread=%lu timeout_ms=%llu",
        loop, static_cast<unsigned long long>(kLoopStallMs));
  }
  g_beatMs.store(GetTickCount64(), std::memory_order_relaxed);
}

void Check() {
  const ULONGLONG beat = g_beatMs.load(std::memory_order_relaxed);
  if (beat == 0) return;  // the loop has not beaten yet
  const ULONGLONG now = GetTickCount64();
  const ULONGLONG stuckMs = now > beat ? now - beat : 0;
  if (stuckMs < kLoopStallMs) return;
  if (g_dumpedBeatMs.load(std::memory_order_relaxed) == beat) return;  // this stall has its dump
  g_dumpedBeatMs.store(beat, std::memory_order_relaxed);

  if (g_dumps.load(std::memory_order_relaxed) >= kMaxStallDumps) {
    if (!g_capLogged.exchange(true)) {
      Log(EchoVR::LogLevel::Warning,
          "[NEVR.CRASH] game loop stall dump skipped reason=dump_cap dumps=%d stuck_ms=%llu (the process keeps running)",
          kMaxStallDumps, static_cast<unsigned long long>(stuckMs));
    }
    return;
  }
  g_dumps.fetch_add(1, std::memory_order_relaxed);
  WriteStallDump(stuckMs, GameLoopThreadId());
}

}  // namespace nevr_loop_stall_watch
