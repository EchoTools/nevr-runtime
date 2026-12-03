#include "runtime/host/runtime_fetch.h"

#include "core/update/engine_start.h"
#include "runtime/host/path_buffer.h"
#include "runtime/host/runtime_load.h"
#include "runtime/host/update_swap.h"

#include <nlohmann/json.hpp>

#include <atomic>
#include <ctime>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <cwchar>
#include <exception>
#include <memory>
#include <string>
#include <vector>

namespace nevr_host {
namespace {

namespace update = nevr_update;

constexpr wchar_t kInstallerFileWide[] = L"install-nevr-runtime.exe";
/// The bytes one read of the child's output takes.
constexpr DWORD kPipeChunkBytes = 4096;
/// The exit code a child ended for running past its budget is given.
constexpr UINT kTimedOutExitCode = 1;
/// How long the host waits for an ended child to go, and for the output reader to see the pipe close, before it gives up waiting.
constexpr DWORD kChildEndWaitMs = 5000;
/// The handles the child inherits: its stdout and stderr, one pipe.
constexpr DWORD kInheritedHandles = 1;

#if defined(NEVR_HOST_TESTING)
std::atomic<update::StageRunner*> g_runner_for_test{nullptr};
#endif

bool FetchEnabled() noexcept {
#if defined(NEVR_HOST_TESTING)
  return g_runner_for_test.load() != nullptr;
#else
  return true;
#endif
}

bool ToWideText(const std::string& utf8, std::wstring* out) {
  out->clear();
  if (utf8.empty()) return true;
  const int size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
  if (size <= 0) return false;
  out->resize(static_cast<std::size_t>(size));
  return MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(), static_cast<int>(utf8.size()), out->data(), size) == size;
}

std::string ToUtf8Text(const wchar_t* wide) {
  std::string out;
  if (wide == nullptr || wide[0] == L'\0') return out;
  const int needed = WideCharToMultiByte(CP_UTF8, 0, wide, -1, nullptr, 0, nullptr, nullptr);
  if (needed <= 1) return out;
  out.resize(static_cast<std::size_t>(needed) - 1);
  WideCharToMultiByte(CP_UTF8, 0, wide, -1, out.data(), needed, nullptr, nullptr);
  return out;
}

// The child's output, read on a thread of its own so a full pipe never blocks the child while the host waits for it.
struct PipeReader {
  HANDLE pipe = INVALID_HANDLE_VALUE;
  std::string output;
};

DWORD WINAPI ReadPipe(LPVOID parameter) {
  auto* reader = static_cast<PipeReader*>(parameter);
  char chunk[kPipeChunkBytes];
  DWORD got = 0;
  while (ReadFile(reader->pipe, chunk, sizeof(chunk), &got, nullptr) != FALSE && got != 0) {
    const std::size_t room = update::kMaxStageOutputBytes - reader->output.size();
    try {
      reader->output.append(chunk, got < room ? got : room);  // past the cap the bytes are read and dropped
    } catch (const std::exception&) {
      // out of memory: what is kept stays, the pipe is still drained
    }
  }
  return 0;
}

// `pc stage` of the core installer beside BugSplat64.dll (installer/, ADR 0023).
class HostStageRunner final : public update::StageRunner {
 public:
  explicit HostStageRunner(const wchar_t* host_dir) noexcept {
    program_ok_ = host_dir != nullptr && host_dir[0] != L'\0' &&
                  AppendPath(program_, MAX_PATH, host_dir, kInstallerFileWide);
  }

  HostStageRunner(const HostStageRunner&) = delete;
  HostStageRunner& operator=(const HostStageRunner&) = delete;
  ~HostStageRunner() override {
    if (tool_file_ != INVALID_HANDLE_VALUE) CloseHandle(tool_file_);
  }

  // The core installer, checked by the host's own rule for nevr-runtime.dll (DecideVerify with the pinned policy and this
  // build's trust word) and held open with FILE_SHARE_READ until the run ends, so the file checked is the file started.
  update::ToolCheck CheckTool() override {
    update::ToolCheck check;
    check.program = program_ok_ ? ToUtf8Text(program_) : std::string(update::kInstallerFile);
    const DWORD attributes = program_ok_ ? GetFileAttributesW(program_) : INVALID_FILE_ATTRIBUTES;
    if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0) return check;  // kAbsent
    tool_file_ = CreateFileW(program_, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    VerifyDecision decision;
    if (tool_file_ == INVALID_HANDLE_VALUE) {
      decision = DecideVerify(RuntimeFile::kUnreadable, HostVerifyEnabled(), false, HostAllowsUnverified());
      check.reason = "unreadable; win32_error=" + std::to_string(GetLastError());
    } else {
      bool accepted = false;
      if (HostVerifyEnabled()) {
        const nevr_plugin_signature::Verdict verdict = nevr_plugin_signature::VerifyPluginFile(
            tool_file_, HostVerifyPolicy(), static_cast<std::int64_t>(std::time(nullptr)));
        accepted = verdict.accepted();
        check.reason = verdict.Describe();
      }
      decision = DecideVerify(RuntimeFile::kReadable, HostVerifyEnabled(), accepted, HostAllowsUnverified());
    }
    check.verify = decision.verify != nullptr ? decision.verify : "";
    check.state = decision.may_load ? update::ToolCheck::State::kAllowed : update::ToolCheck::State::kRefused;
    return check;
  }

  update::StageRun Run(const update::StageRequest& request) override {
    update::StageRun run;
    run.program = program_ok_ ? ToUtf8Text(program_) : std::string(update::kInstallerFile);
    const ULONGLONG started = GetTickCount64();
    const DWORD attributes = program_ok_ ? GetFileAttributesW(program_) : INVALID_FILE_ATTRIBUTES;
    if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
      run.end = update::StageRun::End::kNotFound;
      return run;
    }
    std::string line = update::QuoteWindowsArgument(run.program);
    for (const std::string& argument : update::StageArguments(request)) line += " " + update::QuoteWindowsArgument(argument);
    std::wstring command;
    if (!ToWideText(line, &command)) return NotStarted(run, ERROR_INVALID_NAME);

    SECURITY_ATTRIBUTES inheritable{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
    HANDLE read_end = INVALID_HANDLE_VALUE;
    HANDLE write_end = INVALID_HANDLE_VALUE;
    if (CreatePipe(&read_end, &write_end, &inheritable, 0) == FALSE) return NotStarted(run, GetLastError());
    SetHandleInformation(read_end, HANDLE_FLAG_INHERIT, 0);

    // Only the pipe's write end is inherited (PROC_THREAD_ATTRIBUTE_HANDLE_LIST), whatever else of the game is inheritable.
    SIZE_T list_bytes = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &list_bytes);
    std::vector<unsigned char> list_storage(list_bytes);
    auto* list = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(list_storage.data());
    if (list_bytes == 0 || InitializeProcThreadAttributeList(list, 1, 0, &list_bytes) == FALSE) {
      const DWORD error = GetLastError();
      CloseHandle(read_end);
      CloseHandle(write_end);
      return NotStarted(run, error);
    }
    HANDLE inherited[kInheritedHandles] = {write_end};
    STARTUPINFOEXW startup{};
    startup.StartupInfo.cb = sizeof(startup);
    startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    startup.StartupInfo.hStdInput = nullptr;
    startup.StartupInfo.hStdOutput = write_end;
    startup.StartupInfo.hStdError = write_end;
    startup.lpAttributeList = list;
    PROCESS_INFORMATION process{};
    const bool attributed =
        UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherited, sizeof(inherited), nullptr, nullptr) != FALSE;
    const bool created = attributed && CreateProcessW(program_, command.data(), nullptr, nullptr, TRUE,
                                                      EXTENDED_STARTUPINFO_PRESENT | CREATE_NO_WINDOW, nullptr, nullptr,
                                                      &startup.StartupInfo, &process) != FALSE;
    const DWORD create_error = created ? 0 : GetLastError();
    DeleteProcThreadAttributeList(list);
    CloseHandle(write_end);  // the child holds its own copy: the pipe closes when the child ends
    if (!created) {
      CloseHandle(read_end);
      return NotStarted(run, create_error);
    }
    CloseHandle(process.hThread);

    PipeReader reader;
    reader.pipe = read_end;
    const HANDLE thread = CreateThread(nullptr, 0, &ReadPipe, &reader, 0, nullptr);
    if (thread == nullptr) {
      const DWORD error = GetLastError();
      TerminateProcess(process.hProcess, kTimedOutExitCode);
      WaitForSingleObject(process.hProcess, kChildEndWaitMs);
      CloseHandle(process.hProcess);
      CloseHandle(read_end);
      return NotStarted(run, error);
    }
    const DWORD waited = WaitForSingleObject(process.hProcess, static_cast<DWORD>(update::kFetchBudgetMs));
    if (waited != WAIT_OBJECT_0) {
      TerminateProcess(process.hProcess, kTimedOutExitCode);
      WaitForSingleObject(process.hProcess, kChildEndWaitMs);
      run.end = update::StageRun::End::kTimedOut;
    } else {
      DWORD code = 0;
      GetExitCodeProcess(process.hProcess, &code);
      run.end = update::StageRun::End::kExited;
      run.exit_code = code;
    }
    // A process the child started may still hold the pipe: the read is cancelled rather than waited on for ever.
    if (WaitForSingleObject(thread, kChildEndWaitMs) != WAIT_OBJECT_0) {
      CancelSynchronousIo(thread);
      WaitForSingleObject(thread, kChildEndWaitMs);
    }
    CloseHandle(thread);
    CloseHandle(process.hProcess);
    CloseHandle(read_end);
    run.output = std::move(reader.output);
    run.elapsed_ms = GetTickCount64() - started;
    return run;
  }

 private:
  static update::StageRun NotStarted(update::StageRun& run, DWORD error) {
    run.end = update::StageRun::End::kNotStarted;
    run.os_error = error;
    return run;
  }

  wchar_t program_[MAX_PATH] = {};
  bool program_ok_ = false;
  HANDLE tool_file_ = INVALID_HANDLE_VALUE;
};

class HostRecords final : public update::UpdateLog {
 public:
  explicit HostRecords(BootstrapDiagnostics& diagnostics) noexcept : diagnostics_(diagnostics) {}
  void Emit(const nlohmann::json& record) override { diagnostics_.Emit(record); }

 private:
  BootstrapDiagnostics& diagnostics_;
};

// Whether the folder that holds `runtime_path` is the root the host logs into and was absent before the host's first log
// write made it (BootstrapDiagnostics::LogRootWasAbsentAtFirstWrite).
bool RootWasAbsentAtStart(const wchar_t* runtime_path, const BootstrapDiagnostics& diagnostics) noexcept {
  wchar_t root[MAX_PATH] = {};
  const std::size_t length = wcslen(runtime_path);
  std::size_t cut = length;
  while (cut > 0 && runtime_path[cut - 1] != L'\\' && runtime_path[cut - 1] != L'/') --cut;
  if (cut <= 1 || cut > MAX_PATH) return false;
  std::memcpy(root, runtime_path, (cut - 1) * sizeof(wchar_t));
  return diagnostics.LogRootWasAbsentAtFirstWrite(root);
}

}  // namespace

#if defined(NEVR_HOST_TESTING)
void SetStageRunnerForTest(update::StageRunner* runner) noexcept { g_runner_for_test.store(runner); }
#endif

update::FetchResult PrepareRuntimeAtStart(const wchar_t* runtime_path, bool dev_root, const wchar_t* host_dir,
                                          BootstrapDiagnostics& diagnostics) noexcept {
  update::FetchResult none;
  if (!FetchEnabled() || runtime_path == nullptr || runtime_path[0] == L'\0') return none;
  try {
    std::string root;
    if (!RootOfRuntime(runtime_path, &root)) return none;  // no UTF-8 root: the load reports the path as it is
    const std::unique_ptr<update::UpdateFs> fs = MakeHostFs();
    const std::unique_ptr<update::ArtifactVerifier> verifier = MakeHostVerifier();
    if (fs == nullptr || verifier == nullptr) return none;
    HostStageRunner host_runner(host_dir);
    update::StageRunner* runner = &host_runner;
#if defined(NEVR_HOST_TESTING)
    if (g_runner_for_test.load() != nullptr) runner = g_runner_for_test.load();
#endif
    HostRecords records(diagnostics);
    update::FetchContext context{root, *fs, *verifier, *runner, records, dev_root,
                                 update::LockTiming{update::kUpdateLockTimeoutMs, update::kUpdateLockStepMs}};
    // The host's own log makes <root>\logs before this runs, so after a reset the root is already here: whether it was
    // there before that first write is the host's observation (#2979).
    context.root_absent_at_start = RootWasAbsentAtStart(runtime_path, diagnostics);
    const char* command_line = GetCommandLineA();
    return update::PrepareAtStart(context, command_line != nullptr ? command_line : "");
  } catch (const std::exception& error) {
    none.action = update::FetchAction::kFailed;
    none.reason = "internal_error";
    none.detail = error.what();
    return none;
  }
}

}  // namespace nevr_host
