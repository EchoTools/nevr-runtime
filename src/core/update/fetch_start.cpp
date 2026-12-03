#include "core/update/fetch_start.h"

#include "core/remote_text.h"

#include <nlohmann/json.hpp>

#include <cstddef>
#include <exception>
#include <memory>
#include <utility>

namespace nevr_update {
namespace {

using json = nlohmann::json;
namespace names = nevr_update_names;

constexpr char kConfigFile[] = "config.yaml";
constexpr char kStageCommand[] = "pc";
constexpr char kStageSubcommand[] = "stage";
constexpr char kRootFlag[] = "--root";
constexpr char kChannelFlag[] = "--channel";
constexpr char kDevRootFlag[] = "--dev-nevr-root";
constexpr char kRecordFetch[] = "runtime_fetch";
constexpr char kRecordRoot[] = "root_ready";
constexpr char kRecordOption[] = "channel_option";
/// The most folders above the root the host makes: a bound on the walk up from the root, not on any path the game knows.
constexpr std::size_t kMaxRootDepth = 32;
/// How the state file is indented, as the installer writes it (serde_json's pretty form).
constexpr int kStateIndent = 2;

std::string Join(const UpdateFs& fs, const std::string& base, std::string_view child) {
  std::string out = base;
  out.push_back(fs.Separator());
  out.append(child);
  return out;
}

std::string ParentOf(const UpdateFs& fs, const std::string& path) {
  const std::size_t separator = path.find_last_of(fs.Separator());
  return separator == std::string::npos ? std::string() : path.substr(0, separator);
}

// The root and the folders above it that are missing, made from the top down. `created` is true when the root itself was made.
struct Folders {
  bool ok = false;
  bool created = false;
  std::uint32_t os_error = 0;
  std::string failed_at;
};

Folders MakeFolders(const UpdateFs& fs, const std::string& root) {
  Folders out;
  std::vector<std::string> missing;
  std::string at = root;
  for (std::size_t depth = 0; depth < kMaxRootDepth && !at.empty() && !fs.IsDirectory(at); ++depth) {
    missing.push_back(at);
    at = ParentOf(fs, at);
  }
  for (auto it = missing.rbegin(); it != missing.rend(); ++it) {
    if (!fs.MakeDir(*it)) {
      out.os_error = static_cast<std::uint32_t>(fs.LastOsError());
      out.failed_at = *it;
      return out;
    }
  }
  out.ok = true;
  out.created = !missing.empty();
  return out;
}

void EmitRootRecord(UpdateLog& log, const std::string& root, bool created, const char* why) {
  log.Emit(json{{"event", kRecordRoot},
                {"path", root},
                {"outcome", created ? "created" : "existing"},
                {"msg", why}});
}

// The channel config.yaml names (policy.h ResolveChannel), and what was read to decide it.
struct ChannelRead {
  Channel channel;
  std::string config;  ///< read, absent, unreadable, too_big or unsupported_shape
};

ChannelRead ChannelOfRoot(const UpdateFs& fs, const std::string& root) {
  ChannelRead out;
  std::string text;
  switch (fs.ReadSmallFile(Join(fs, root, kConfigFile), &text)) {
    case ReadResult::kOk: {
      const ConfigChannel read = ReadConfigChannel(text);
      out.config = read.shape == ConfigShape::kUnsupported ? "unsupported_shape" : "read";
      out.channel = ResolveChannel(read.shape == ConfigShape::kChannel ? std::optional<std::string>(read.value) : std::nullopt);
      return out;
    }
    case ReadResult::kAbsent: out.config = "absent"; break;
    case ReadResult::kUnreadable: out.config = "unreadable"; break;
    case ReadResult::kTooBig: out.config = "too_big"; break;
  }
  out.channel = ResolveChannel(std::nullopt);
  return out;
}

bool IsStateWord(const std::string& text) {
  if (text.empty() || text.size() > names::kMaxNameLength) return false;
  for (const char c : text) {
    if (!((c >= 'a' && c <= 'z') || c == '-' || c == '_')) return false;
  }
  return true;
}

// The report: the last line of the output that is a JSON object with a `state`.
bool FindReport(const std::string& output, json* report) {
  std::size_t end = output.size();
  while (end > 0) {
    std::size_t begin = output.rfind('\n', end - 1);
    begin = begin == std::string::npos ? 0 : begin + 1;
    std::string line = output.substr(begin, end - begin);
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
    json doc;
    if (!line.empty() && line.front() == '{' && ParseJsonText(line, &doc) && doc.is_object() && doc.contains("state")) {
      *report = std::move(doc);
      return true;
    }
    end = begin == 0 ? 0 : begin - 1;
  }
  return false;
}

std::string StringOf(const json& doc, const char* key) {
  return doc.contains(key) && doc[key].is_string() ? doc[key].get<std::string>() : std::string();
}

class FetchRun {
 public:
  explicit FetchRun(const FetchContext& context) : ctx_(context), fs_(context.fs) {}

  FetchResult Go() {
    if (ctx_.root.empty()) return result_;
    const std::string runtime = Join(fs_, ctx_.root, ctx_.runtime_file);
    if (fs_.Exists(runtime)) return result_;  // present (or the edge cannot tell that it is absent): never replaced
    const std::string update = Join(fs_, ctx_.root, names::kUpdateDir);
    if (fs_.Exists(Join(fs_, update, names::kSwapJson))) {
      ctx_.log.Emit(json{{"event", kRecordFetch},
                         {"phase", "skipped"},
                         {"reason", "swap_journal"},
                         {"path", runtime},
                         {"level", "warn"},
                         {"msg", "nevr-runtime.dll is absent and a self-update journal is in update: the start's recovery "
                                 "puts the runtime back, so nothing is fetched"}});
      result_.action = FetchAction::kSkipped;
      result_.reason = "swap_journal";
      return result_;
    }
    // 1. The root and update\.
    const Folders folders = MakeFolders(fs_, ctx_.root);
    if (!folders.ok) return Fail("root_failed", "the folder " + folders.failed_at + " could not be made", folders.os_error);
    EmitRootRecord(ctx_.log, ctx_.root, folders.created || ctx_.root_absent_at_start,
                   "nevr-runtime.dll is absent: the nEVR root is there for the runtime the host fetches");
    if (!fs_.MakeDir(update)) {
      return Fail("root_failed", "the folder " + update + " could not be made", static_cast<std::uint32_t>(fs_.LastOsError()));
    }
    // 2. The channel, and the core installer's stage.
    const ChannelRead read = ChannelOfRoot(fs_, ctx_.root);
    result_.channel = read.channel.name;
    result_.channel_source = read.channel.source;
    ctx_.log.Emit(json{{"event", kRecordFetch},
                       {"phase", "started"},
                       {"channel", read.channel.name},
                       {"channel_source", ChannelSourceWord(read.channel.source)},
                       {"config", read.config},
                       {"config_channel_rejected", read.channel.config_rejected},
                       {"root", ctx_.root},
                       {"dev_root", ctx_.dev_root},
                       {"msg", "nevr-runtime.dll is absent from the nEVR root: the host fetches the channel's release through "
                               "the core installer before it loads"}});
    // The core installer is checked before it runs; a refused one is never started.
    const ToolCheck tool = ctx_.runner.CheckTool();
    if (tool.state == ToolCheck::State::kRefused) {
      ctx_.log.Emit(json{{"event", kRecordFetch},
                         {"phase", "tool_verified"},
                         {"ok", false},
                         {"verify", tool.verify},
                         {"reason", tool.reason},
                         {"program", tool.program},
                         {"level", "error"},
                         {"msg", "the core installer beside BugSplat64.dll was refused: it is not run, and the game stops"}});
      return Fail("cli_refused", tool.program + " was refused: " + tool.reason, 0);
    }
    if (tool.state == ToolCheck::State::kAllowed) {
      ctx_.log.Emit(json{{"event", kRecordFetch},
                         {"phase", "tool_verified"},
                         {"ok", true},
                         {"verify", tool.verify},
                         {"reason", tool.reason},
                         {"program", tool.program},
                         {"msg", "the core installer beside BugSplat64.dll may run: it fetches the channel's release"}});
    }
    const StageRun run = ctx_.runner.Run(StageRequest{ctx_.root, read.channel.name, ctx_.dev_root});
    const StageDecision decision = DecideStageRun(run);
    if (!decision.ok) return Fail(decision.reason, decision.detail, run.os_error, &run);
    result_.version = decision.result.version;
    result_.sha256 = decision.runtime.sha256;
    ctx_.log.Emit(json{{"event", kRecordFetch},
                       {"phase", "fetched"},
                       {"version", decision.result.version},
                       {"sha256", decision.runtime.sha256},
                       {"size", decision.runtime.size},
                       {"direction", decision.result.direction},
                       {"elapsed_ms", run.elapsed_ms},
                       {"program", run.program},
                       {"msg", "the core installer staged the release: it is verified before it is placed"}});
    // 3. The staged file, verified as a present runtime is, with its size and sha256 first. No build loads it unverified.
    const std::string staged =
        Join(fs_, Join(fs_, Join(fs_, update, names::kStagingDir), decision.result.version), ctx_.runtime_file);
    ArtifactExpect expect;
    expect.check_digest = true;
    expect.size = decision.runtime.size;
    expect.sha256 = decision.runtime.sha256;
    const ArtifactCheck check = ctx_.verifier.Verify(staged, expect);
    if (!check.ok) {
      const bool removed = fs_.RemoveFile(staged);
      ctx_.log.Emit(json{{"event", kRecordFetch},
                         {"phase", "verified"},
                         {"ok", false},
                         {"reason", check.reason},
                         {"version", decision.result.version},
                         {"sha256", decision.runtime.sha256},
                         {"path", staged},
                         {"staged_removed", removed},
                         {"level", "error"},
                         {"msg", "the fetched nevr-runtime.dll was refused: it is removed, never loaded, and the game stops"}});
      result_.action = FetchAction::kRefused;
      result_.reason = check.reason;
      result_.detail = "the fetched nevr-runtime.dll " + decision.result.version + " was refused: " + check.reason;
      return result_;
    }
    ctx_.log.Emit(json{{"event", kRecordFetch},
                       {"phase", "verified"},
                       {"ok", true},
                       {"reason", ""},
                       {"version", decision.result.version},
                       {"sha256", decision.runtime.sha256},
                       {"path", staged},
                       {"msg", "the fetched nevr-runtime.dll has the size and sha256 the release names and a signature the "
                               "host accepts"}});
    // 4. The baseline, then the file, under update\lock.
    int lock_error = 0;
    std::unique_ptr<FsLock> lock =
        fs_.TakeLock(update, ctx_.lock_timing.timeout_ms, ctx_.lock_timing.step_ms, &lock_error);
    if (lock == nullptr) {
      return Fail("lock_timeout", "update\\lock could not be taken in " + std::to_string(ctx_.lock_timing.timeout_ms) + " ms",
                  static_cast<std::uint32_t>(lock_error));
    }
    const std::string state_path = Join(fs_, update, names::kStateJson);
    std::string earlier_text;
    std::optional<std::string> earlier;
    switch (fs_.ReadSmallFile(state_path, &earlier_text)) {
      case ReadResult::kOk: earlier = earlier_text; break;
      case ReadResult::kAbsent:
      case ReadResult::kTooBig: break;  // rebuilt, as the installer rebuilds one over its size
      case ReadResult::kUnreadable:
        return Fail("state_unreadable", state_path + " is there and cannot be read: nothing is written over it",
                    static_cast<std::uint32_t>(fs_.LastOsError()));
    }
    const std::string state = BuildBaselineState(earlier, read.channel.name, decision.result.version, decision.runtime.sha256);
    if (!fs_.WriteByRename(state_path, state)) {
      return Fail("state_write_failed", state_path + " could not be written", static_cast<std::uint32_t>(fs_.LastOsError()));
    }
    int move_error = 0;
    if (!fs_.Move(staged, runtime, &move_error)) {
      if (move_error == 0) move_error = fs_.LastOsError();
      return Fail("place_failed", staged + " could not be moved to " + runtime, static_cast<std::uint32_t>(move_error));
    }
    lock.reset();
    ctx_.log.Emit(json{{"event", kRecordFetch},
                       {"phase", "placed"},
                       {"path", runtime},
                       {"version", decision.result.version},
                       {"sha256", decision.runtime.sha256},
                       {"channel", read.channel.name},
                       {"state", state_path},
                       {"msg", "the fetched nevr-runtime.dll is in the nEVR root as the installed baseline: the host loads it"}});
    result_.action = FetchAction::kPlaced;
    return result_;
  }

 private:
  FetchResult Fail(const std::string& reason, const std::string& detail, std::uint32_t os_error, const StageRun* run = nullptr) {
    json record{{"event", kRecordFetch},
                {"phase", "failed"},
                {"reason", reason},
                {"detail", detail},
                {"channel", result_.channel},
                {"level", "error"},
                {"msg", "nevr-runtime.dll is absent and could not be fetched: nothing is placed and the game stops"}};
    if (os_error != 0) record["win32_error"] = os_error;
    if (run != nullptr) {
      record["program"] = run->program;
      if (run->end == StageRun::End::kExited) record["exit_code"] = run->exit_code;
      record["elapsed_ms"] = run->elapsed_ms;
    }
    ctx_.log.Emit(record);
    result_.action = FetchAction::kFailed;
    result_.reason = reason;
    result_.detail = detail;
    result_.os_error = os_error;
    return result_;
  }

  const FetchContext& ctx_;
  const UpdateFs& fs_;
  FetchResult result_;
};

void EmitOption(UpdateLog& log, json record) {
  record["event"] = kRecordOption;
  record["option"] = kChannelOptionToken;
  log.Emit(record);
}

}  // namespace

std::vector<std::string> StageArguments(const StageRequest& request) {
  std::vector<std::string> args = {kStageCommand, kStageSubcommand, kRootFlag, request.root, kChannelFlag, request.channel};
  if (request.dev_root) args.emplace_back(kDevRootFlag);
  return args;
}

std::string QuoteWindowsArgument(std::string_view argument) {
  if (!argument.empty() && argument.find_first_of(" \t\n\v\"") == std::string_view::npos) return std::string(argument);
  std::string out = "\"";
  std::size_t backslashes = 0;
  for (const char c : argument) {
    if (c == '\\') {
      ++backslashes;
      continue;
    }
    // Backslashes before a quote are doubled and the quote is escaped; elsewhere they stand as they are.
    out.append(c == '"' ? backslashes * 2 + 1 : backslashes, '\\');
    backslashes = 0;
    out.push_back(c);
  }
  out.append(backslashes * 2, '\\');  // before the closing quote
  out.push_back('"');
  return out;
}

StageDecision DecideStageRun(const StageRun& run, std::string_view runtime_file) {
  StageDecision decision;
  const auto refuse = [&decision](const char* reason, std::string detail) {
    decision.reason = reason;
    decision.detail = std::move(detail);
    return decision;
  };
  switch (run.end) {
    case StageRun::End::kNotFound:
      return refuse("cli_missing", std::string(kInstallerFile) + " is not where the host runs it from: " + run.program);
    case StageRun::End::kNotStarted:
      return refuse("cli_start_failed", run.program + " could not be started; win32_error=" + std::to_string(run.os_error));
    case StageRun::End::kTimedOut:
      return refuse("cli_timeout", run.program + " pc stage did not end within " + std::to_string(kFetchBudgetMs) +
                                       " ms and was ended");
    case StageRun::End::kExited: break;
  }
  json report;
  if (!FindReport(run.output, &report)) {
    return refuse("result_unreadable", std::string(kInstallerFile) + " exited " + std::to_string(run.exit_code) +
                                           " and printed no report (" + std::to_string(run.output.size()) + " bytes of output)");
  }
  const bool failed = report.contains("failed") && report["failed"].is_boolean() && report["failed"].get<bool>();
  if (run.exit_code != 0 || failed) {
    std::string state = StringOf(report, "state");
    if (!IsStateWord(state)) state = "unknown";
    const std::string why = StringOf(report, "reason");
    std::string detail = std::string(kInstallerFile) + " exited " + std::to_string(run.exit_code) + " (state " + state +
                         "): " + nevr_remote_text::Escape(why) + " (reason_len=" + std::to_string(why.size()) + ")";
    const std::string log = StringOf(report, "log");
    if (!log.empty()) detail += "; its log: " + log;
    return refuse("cli_failed", detail);
  }
  if (!report.contains("plan") || !report["plan"].is_object()) {
    return refuse("result_unreadable", std::string(kInstallerFile) + " printed a report with no stage result");
  }
  StageResult result;
  std::string error;
  if (!ParseStageResult(report["plan"].dump(), &result, &error, runtime_file)) return refuse("result_unreadable", error);
  if (result.action == "blocked") {
    return refuse("stage_blocked", "release " + result.version + " cannot be staged for this PC: " + result.reason);
  }
  if (result.action == "none") return refuse("nothing_staged", "release " + result.version + " was not staged: " + result.reason);
  for (const StagedFile& file : result.files) {
    if (file.path == runtime_file) decision.runtime = file;
  }
  decision.result = std::move(result);
  decision.ok = true;
  return decision;
}

std::string BuildBaselineState(const std::optional<std::string>& earlier, const std::string& channel,
                               const std::string& version, const std::string& runtime_sha256) {
  json before = json::object();
  if (earlier.has_value()) {
    json doc;
    if (ParseJsonText(*earlier, &doc) && doc.is_object()) before = std::move(doc);
  }
  json owned = json::array({json{{"path", names::kRuntimeMember}, {"sha256", runtime_sha256}}});
  if (before.contains("owned") && before["owned"].is_array()) {
    for (const json& entry : before["owned"]) {
      if (entry.is_object() && !(entry.contains("path") && entry["path"] == names::kRuntimeMember)) owned.push_back(entry);
    }
  }
  json state{{"channel", channel},
             {"current", json{{"version", version}, {"runtime_sha256", runtime_sha256}}},
             {"owned", owned}};
  for (const char* key : {"discards", "quarantine"}) {
    if (before.contains(key)) state[key] = before[key];
  }
  return state.dump(kStateIndent);
}

OptionAction ApplyChannelOption(const FetchContext& context, std::string_view command_line) {
  try {
    const ChannelOptionArg arg = ParseChannelOption(command_line);
    if (arg.state == OptionState::kAbsent) return OptionAction::kAbsent;
    if (arg.state == OptionState::kMissingValue) {
      EmitOption(context.log, json{{"outcome", "missing"},
                                   {"accepted", kAcceptedChannels},
                                   {"level", "warn"},
                                   {"msg", "the option has no channel after it: the channel is unchanged"}});
      return OptionAction::kMissing;
    }
    const Channel wanted = ResolveChannel(arg.value);
    if (wanted.source != ChannelSource::kConfig) {
      EmitOption(context.log, json{{"outcome", "refused"},
                                   {"reason", "unknown_channel"},
                                   {"value", nevr_remote_text::Escape(arg.value)},
                                   {"value_len", arg.value.size()},
                                   {"accepted", kAcceptedChannels},
                                   {"level", "warn"},
                                   {"msg", "the option names no channel this build knows: config.yaml is unchanged and the "
                                           "game starts"}});
      return OptionAction::kRefused;
    }
    const UpdateFs& fs = context.fs;
    const auto failed = [&](const char* reason, const std::string& path, std::uint32_t os_error) {
      json record{{"outcome", "failed"},
                  {"reason", reason},
                  {"path", path},
                  {"new", wanted.name},
                  {"level", "warn"},
                  {"msg", "the channel could not be written: config.yaml is unchanged and this start uses the channel it names"}};
      if (os_error != 0) record["win32_error"] = os_error;
      EmitOption(context.log, std::move(record));
      return OptionAction::kFailed;
    };
    if (context.root.empty()) return failed("no_root", "", 0);
    const Folders folders = MakeFolders(fs, context.root);
    if (!folders.ok) return failed("root_failed", folders.failed_at, folders.os_error);
    const std::string path = Join(fs, context.root, kConfigFile);
    std::string text;
    switch (fs.ReadSmallFile(path, &text)) {
      case ReadResult::kOk: break;
      case ReadResult::kAbsent: text.clear(); break;
      case ReadResult::kUnreadable:
        return failed("config_unreadable", path, static_cast<std::uint32_t>(fs.LastOsError()));
      case ReadResult::kTooBig: return failed("config_too_large", path, 0);
    }
    const ChannelEdit edit = SetConfigChannel(text, wanted.name);
    if (!edit.ok) {
      EmitOption(context.log, json{{"outcome", "refused"},
                                   {"reason", "config_shape"},
                                   {"path", path},
                                   {"new", wanted.name},
                                   {"level", "warn"},
                                   {"msg", "config.yaml writes update in a form the host does not edit: it is unchanged; set "
                                           "update.channel in it by hand"}});
      return OptionAction::kRefused;
    }
    const ConfigChannel before = ReadConfigChannel(text);
    const Channel old =
        ResolveChannel(before.shape == ConfigShape::kChannel ? std::optional<std::string>(before.value) : std::nullopt);
    if (edit.changed && !fs.WriteByRename(path, edit.text)) {
      return failed("write_failed", path, static_cast<std::uint32_t>(fs.LastOsError()));
    }
    EmitOption(context.log, json{{"outcome", "applied"},
                                 {"old", old.name},
                                 {"old_source", ChannelSourceWord(old.source)},
                                 {"new", wanted.name},
                                 {"written", edit.changed},
                                 {"path", path},
                                 {"msg", "update.channel is set: this start and the ones after it fetch and update from it"}});
    return OptionAction::kApplied;
  } catch (const std::exception& error) {
    try {
      EmitOption(context.log, json{{"outcome", "failed"}, {"reason", "internal_error"}, {"detail", error.what()},
                                   {"level", "warn"}});
    } catch (const std::exception&) {
      // the record itself could not be built: the option's outcome is still returned
    }
    return OptionAction::kFailed;
  }
}

AfterFetch DecideAfterFetch(const FetchResult& fetched) noexcept {
  switch (fetched.action) {
    case FetchAction::kFailed: return AfterFetch::kStopFetchFailed;
    case FetchAction::kRefused: return AfterFetch::kStopFetchedRefused;
    case FetchAction::kNotNeeded:
    case FetchAction::kSkipped:
    case FetchAction::kPlaced: return AfterFetch::kLoad;
  }
  return AfterFetch::kStopFetchFailed;  // a value outside the enum: nothing is known to be loadable
}

FetchResult FetchRuntime(const FetchContext& context) noexcept {
  try {
    return FetchRun(context).Go();
  } catch (const std::exception& error) {
    FetchResult result;
    result.action = FetchAction::kFailed;
    result.reason = "internal_error";
    result.detail = error.what();
    try {
      context.log.Emit(json{{"event", kRecordFetch}, {"phase", "failed"}, {"reason", "internal_error"},
                            {"detail", error.what()}, {"level", "error"}});
    } catch (const std::exception&) {
      // the record could not be built: the result still stops the game
    }
    return result;
  }
}

FetchResult PrepareAtStart(const FetchContext& context, std::string_view command_line) noexcept {
  try {
    // Looked at before step 1, which makes the root for config.yaml when the option is given (#2979).
    const bool absent = !context.root.empty() && !context.fs.IsDirectory(context.root);
    ApplyChannelOption(context, command_line);
    FetchContext started = context;
    started.root_absent_at_start = context.root_absent_at_start || absent;
    return FetchRuntime(started);
  } catch (const std::exception& error) {
    FetchResult result;
    result.action = FetchAction::kFailed;
    result.reason = "internal_error";
    result.detail = error.what();
    return result;
  }
}

}  // namespace nevr_update
