#pragma once

// The host's fetch of an absent runtime, and the launch option that sets the release channel (docs/adr/0012-static-install-root.md,
// "A missing runtime is fetched"; docs/adr/0024-pc-self-update.md, sections 2 and 7). Deleting the nEVR root is a reset: the next
// start makes the root again, fetches the channel's runtime through the core installer, verifies it as a present runtime is
// verified, puts it in place as the installer's baseline, and loads it.
//
// Written over platform edges, as the start of the engine is (engine_start.h): the files through UpdateFs (fs.h), the verdict
// through ArtifactVerifier (edges.h), the records through UpdateLog, and the core installer's `pc stage` through StageRunner.
// The PC host binds them to Win32 (runtime/host/runtime_fetch.cpp). Pure: no platform header, no global state.
//
// One start, in this order (runtime/host/runtime_load.cpp, RuntimeLoader::LoadAtStart):
//   1. the launch option (ApplyChannelOption): update.channel in <root>\config.yaml, before anything reads the channel;
//   2. the fetch (FetchRuntime), only when <root>\nevr-runtime.dll is absent;
//   3. the self-update start (engine_start.h RunStart), then the load.

#include "core/update/channel_config.h"
#include "core/update/edges.h"
#include "core/update/engine_check.h"
#include "core/update/engine_start.h"
#include "core/update/fs.h"
#include "core/update/names.h"
#include "core/update/policy.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace nevr_update {

// ---- The core installer's `pc stage`, run as a child process ------------------------------------------------------------------

/// The longest a fetch waits for `pc stage` to end: the stage's own budget (engine_check.h kCheckBudgetMs, ADR 0024 section 3).
inline constexpr std::uint64_t kFetchBudgetMs = kCheckBudgetMs;
/// The most bytes of the child's output the host keeps: its report is one JSON object of the update folder's size (names.h
/// kMaxJsonBytes), and its stderr adds one line. Output past this is read and dropped, so the child never blocks on a full pipe.
inline constexpr std::size_t kMaxStageOutputBytes = 2 * nevr_update_names::kMaxJsonBytes;
/// The core installer's file name, looked for in the folder of BugSplat64.dll (installer/, ADR 0023).
inline constexpr char kInstallerFile[] = "install-nevr-runtime.exe";

struct StageRequest {
  std::string root;         ///< the nEVR root, as UpdateFs spells it
  std::string channel;      ///< a channel name (policy.h IsChannelName)
  bool dev_root = false;    ///< the root is a development build's NEVR_ROOT, not %LOCALAPPDATA%\nevr\echovr: `--dev-nevr-root`
};

/// The arguments after the program's name: `pc stage --root <root> --channel <channel>`, and `--dev-nevr-root` for a dev root.
std::vector<std::string> StageArguments(const StageRequest& request);

/// One argument quoted for a Windows command line (the rules CommandLineToArgvW and the Rust runtime read): bare when it has
/// no space, tab, newline or quote and is not empty, else in quotes with each backslash run before a quote doubled.
std::string QuoteWindowsArgument(std::string_view argument);

/// What the child did.
struct StageRun {
  enum class End : std::uint8_t {
    kExited,      ///< it ended by itself: `exit_code` and `output` are its own
    kTimedOut,    ///< it ran past kFetchBudgetMs and was ended
    kNotFound,    ///< no install-nevr-runtime.exe where it is looked for
    kNotStarted,  ///< it is there and could not be started (`os_error`)
  };
  End end = End::kNotStarted;
  std::uint32_t exit_code = 0;
  std::uint32_t os_error = 0;
  std::string output;       ///< stdout and stderr, in order, at most kMaxStageOutputBytes
  std::string program;      ///< the path the edge looked for the installer at
  std::uint64_t elapsed_ms = 0;
};

/// The host's verdict on the core installer before it runs it (ADR 0012): the file beside BugSplat64.dll is checked with the
/// pinned Authenticode policy the runtime is checked with, and a developer's build allows an unsigned one by the same rule
/// (runtime/host/runtime_load.h DecideVerify). The edge takes the verdict; the fetch only acts on it.
struct ToolCheck {
  enum class State : std::uint8_t {
    kAbsent,   ///< no file where it is looked for: Run answers kNotFound and the fetch fails cli_missing
    kAllowed,  ///< it may run (`verify` says on what ground: accepted, unsigned_allowed, not_checked)
    kRefused,  ///< it is not run: the fetch fails cli_refused with `reason`
  };
  State state = State::kAbsent;
  std::string verify;   ///< DecideVerify's word: accepted, unsigned_allowed, not_checked or refused
  std::string reason;   ///< the verifier's own words, when it has any
  std::string program;  ///< the path checked
};

class StageRunner {
 public:
  virtual ~StageRunner() = default;
  /// Checks the core installer and keeps it open for reading through Run, so the file checked is the file started.
  virtual ToolCheck CheckTool() = 0;
  /// Runs `<program> pc stage ...` (StageArguments) and waits for it, at most kFetchBudgetMs.
  virtual StageRun Run(const StageRequest& request) = 0;
};

/// The outcome of a `pc stage` run, decided from what it printed.
struct StageDecision {
  bool ok = false;
  std::string reason;          ///< a word when !ok: cli_missing, cli_start_failed, cli_timeout, cli_failed, result_unreadable,
                               ///< stage_blocked, nothing_staged
  std::string detail;          ///< what was wrong, in words
  StageResult result;          ///< the staged release, when ok
  StagedFile runtime;          ///< its runtime's entry, when ok
};

/// The decision for a run. The report is the last line of the output that is a JSON object with a `state`; a run whose exit
/// code is not 0, or whose report says `failed`, is cli_failed (its `state`, its `reason` escaped as Rule 4 asks, and its log's
/// path); a report whose `plan` is not a stage result (ParseStageResult) is result_unreadable; `action` blocked is stage_blocked
/// and none is nothing_staged, each with the plan's reason.
StageDecision DecideStageRun(const StageRun& run, std::string_view runtime_file = nevr_update_names::kRuntimeMember);

// ---- The baseline the fetch leaves ----------------------------------------------------------------------------------------

/// update\state.json after a fetch, as the installer writes it after `pc install` (installer/src/update_state.rs, next_state):
/// `channel`, `current` {version, runtime_sha256}, `owned` with the runtime at its sha256 first and every plugin entry of the
/// earlier state, and `discards` and `quarantine` as they were. `earlier` is the earlier state's text; nullopt, a text that does
/// not parse within the update folder's bounds, or one that is not an object starts from nothing (the installer's `Rebuilt`).
std::string BuildBaselineState(const std::optional<std::string>& earlier, const std::string& channel,
                               const std::string& version, const std::string& runtime_sha256);

// ---- One start -------------------------------------------------------------------------------------------------------------

struct FetchContext {
  /// The nEVR root, as `fs` spells it, without a trailing separator. Empty: no root, nothing is done.
  std::string root;
  const UpdateFs& fs;
  const ArtifactVerifier& verifier;
  StageRunner& runner;
  UpdateLog& log;
  /// The root is a development build's NEVR_ROOT (`--dev-nevr-root` for the core installer).
  bool dev_root = false;
  LockTiming lock_timing;
  std::string runtime_file = nevr_update_names::kRuntimeFile;
  /// The root was not there when this start began: something of the host's (its own log, the launch option) has made it
  /// since, so the fetch finds it present. `root_ready` then says `created`.
  bool root_absent_at_start = false;
};

enum class OptionAction : std::uint8_t {
  kAbsent,    ///< no option: nothing read, nothing written, nothing logged
  kMissing,   ///< the option has no value: nothing changes (channel_option missing)
  kRefused,   ///< the value is not a channel name, or config.yaml has a shape the host does not edit: nothing changes
  kApplied,   ///< update.channel names the value (written, or already so)
  kFailed,    ///< the root or the file could not be made, read or written
};

/// Step 1. The option on `command_line`, applied to <root>\config.yaml (made, with the root, when absent). Every outcome but
/// kAbsent is one `channel_option` record. A root it makes is reported by step 2's `root_ready` (PrepareAtStart).
OptionAction ApplyChannelOption(const FetchContext& context, std::string_view command_line);

enum class FetchAction : std::uint8_t {
  kNotNeeded,  ///< the runtime is in the root (or the edge cannot tell that it is not): nothing done, nothing logged
  kSkipped,    ///< a self-update journal is in update\: the start's recovery owns the root (`runtime_fetch` skipped)
  kPlaced,     ///< fetched, verified and placed: the load that follows loads it
  kRefused,    ///< the fetched file failed verification: removed, never loaded (`reason` is the verdict)
  kFailed,     ///< a step failed (`reason` a word, `detail` the words): nothing placed
};

struct FetchResult {
  FetchAction action = FetchAction::kNotNeeded;
  std::string reason;
  std::string detail;
  std::uint32_t os_error = 0;
  std::string channel;
  ChannelSource channel_source = ChannelSource::kDefault;
  std::string version;
  std::string sha256;
};

/// Step 2. Fetches the runtime when <root>\<runtime_file> is absent: the root and update\ are made (`root_ready`, outcome `created`
/// when the root was made here or `root_absent_at_start` says it was not there when the start began, else `existing`), the channel
/// is update.channel of <root>\config.yaml when it is a channel name, else stable (`runtime_fetch` started, with channel and
/// channel_source), `pc stage` runs (fetched), the staged file is checked against its size and sha256 and by the verifier
/// (verified; a refused file is removed), update\state.json is written as the baseline under update\lock and the file is moved
/// into the root (placed). Never throws.
FetchResult FetchRuntime(const FetchContext& context) noexcept;

/// Steps 1 and 2 of one start, in order: whether the root is there is looked at before the option can make it, so a start
/// whose root was absent (`context.root_absent_at_start`, or no root folder before step 1) logs one `root_ready` `created`.
FetchResult PrepareAtStart(const FetchContext& context, std::string_view command_line) noexcept;

/// What the start does after step 2 (ADR 0012, "A missing runtime is fetched").
enum class AfterFetch : std::uint8_t {
  kLoad,                ///< nothing was fetched, or the fetched runtime was placed: the self-update start and the load follow
  kStopFetchFailed,     ///< a step failed: the game stops with runtime_fetch_failed, the step and its detail; nothing loads
  kStopFetchedRefused,  ///< the verifier refused the fetched file: the game stops with runtime_refused, fetched; nothing loads
};

/// Step 3. The start's decision on a fetch's result: kLoad only when the result leaves a runtime to load or one that was there.
AfterFetch DecideAfterFetch(const FetchResult& fetched) noexcept;

}  // namespace nevr_update
