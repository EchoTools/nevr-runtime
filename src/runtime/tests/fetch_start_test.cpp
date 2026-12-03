// The host's fetch of an absent runtime and the launch option -set-nevr-release-channel (core/update/fetch_start.h,
// core/update/channel_config.h; docs/adr/0012-static-install-root.md, docs/adr/0024-pc-self-update.md). Everything here runs
// over fakes of the edges: a file system in memory, a verifier, the core installer's `pc stage` and the log. The Win32 binding
// (runtime/host/runtime_fetch.cpp) is not compiled here.

#include "core/update/channel_config.h"
#include "core/update/fetch_start.h"
#include "runtime/lifecycle/cmdline_strip.h"

#include <gtest/gtest.h>

#include <nlohmann/json.hpp>

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace {

using nevr_update::AfterFetch;
using nevr_update::ApplyChannelOption;
using nevr_update::ArtifactCheck;
using nevr_update::ArtifactExpect;
using nevr_update::ArtifactFacts;
using nevr_update::ArtifactVerifier;
using nevr_update::ChannelEditHolds;
using nevr_update::ChannelSource;
using nevr_update::CommandLineForGame;
using nevr_update::ConfigShape;
using nevr_update::DecideAfterFetch;
using nevr_update::DecideStageRun;
using nevr_update::FetchAction;
using nevr_update::FetchContext;
using nevr_update::FetchResult;
using nevr_update::FetchRuntime;
using nevr_update::FsLock;
using nevr_update::GameCommandLine;
using nevr_update::OptionAction;
using nevr_update::OptionState;
using nevr_update::ParseChannelOption;
using nevr_update::PrepareAtStart;
using nevr_update::ReadConfigChannel;
using nevr_update::ReadResult;
using nevr_update::SetConfigChannel;
using nevr_update::StageRequest;
using nevr_update::StageRun;
using nevr_update::StageRunner;
using nevr_update::ToolCheck;
using nevr_update::UpdateFs;
using nevr_update::UpdateLog;
using json = nlohmann::json;

constexpr char kParent[] = "/l";
constexpr char kNevrDir[] = "/l/nevr";
constexpr char kRoot[] = "/l/nevr/echovr";
constexpr char kRuntime[] = "/l/nevr/echovr/nevr-runtime.dll";
constexpr char kConfig[] = "/l/nevr/echovr/config.yaml";
constexpr char kUpdate[] = "/l/nevr/echovr/update";
constexpr char kState[] = "/l/nevr/echovr/update/state.json";
constexpr char kJournal[] = "/l/nevr/echovr/update/swap.json";
constexpr char kVersion[] = "6.21.0";
constexpr char kStaged[] = "/l/nevr/echovr/update/staging/6.21.0/nevr-runtime.dll";
constexpr char kStagedBytes[] = "MZ fetched runtime";
constexpr std::uint64_t kStagedSize = 4242;
constexpr char kSha[] = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
constexpr char kOtherSha[] = "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb";
constexpr std::uint32_t kAccessDenied = 5;
constexpr std::uint32_t kCliFailedExit = 1;
constexpr std::size_t kOwnedWithPlugin = 2;
constexpr unsigned kOptionAndValue = 2;          // the option and the one parameter the game attaches to it
constexpr unsigned kTwoOptionsAndValues = 4;     // the option twice, each with its value
constexpr char kOption[] = "echovr.exe -windowed -set-nevr-release-channel ";

// ---- The fakes --------------------------------------------------------------------------------------------------------------

class HeldLock final : public FsLock {
 public:
  explicit HeldLock(int* held) : held_(held) { ++*held_; }
  ~HeldLock() override { Release(); }
  void Release() noexcept override {
    if (held_ != nullptr) --*held_;
    held_ = nullptr;
  }

 private:
  int* held_;
};

// A file system in memory: folders, files and their text, and the failures a case asks for.
class MemFs final : public UpdateFs {
 public:
  MemFs() { dirs.insert(kParent); }

  char Separator() const noexcept override { return '/'; }
  int LastOsError() const noexcept override { return last_error; }

  ReadResult ReadSmallFile(const std::string& path, std::string* out) const noexcept override {
    if (unreadable.count(path) != 0) return ReadResult::kUnreadable;
    const auto found = files.find(path);
    if (found == files.end()) return ReadResult::kAbsent;
    *out = found->second;
    return ReadResult::kOk;
  }
  bool WriteByRename(const std::string& path, const std::string& text) const noexcept override {
    if (failing_writes.count(path) != 0 || dirs.count(Parent(path)) == 0) {
      last_error = static_cast<int>(kAccessDenied);
      return false;
    }
    ++writes;
    files[path] = text;
    return true;
  }
  bool RemoveFile(const std::string& path) const noexcept override { return files.erase(path) != 0; }
  void RemoveTree(const std::string& path) const noexcept override { dirs.erase(path); }
  bool IsLink(const std::string&) const noexcept override { return false; }
  bool Exists(const std::string& path) const noexcept override { return files.count(path) != 0 || dirs.count(path) != 0; }
  std::unique_ptr<FsLock> TakeLock(const std::string& update_dir, std::uint32_t, std::uint32_t,
                                   int* os_error) const noexcept override {
    if (lock_refused || dirs.count(update_dir) == 0) {
      if (os_error != nullptr) *os_error = 0;
      return nullptr;
    }
    lock_dir = update_dir;
    return std::make_unique<HeldLock>(&locks_held);
  }
  bool Move(const std::string& from, const std::string& to, int* os_error) const noexcept override {
    if (move_refused || files.count(from) == 0 || Exists(to) || dirs.count(Parent(to)) == 0) {
      last_error = static_cast<int>(kAccessDenied);
      if (os_error != nullptr) *os_error = last_error;
      return false;
    }
    moved_under_lock = locks_held > 0;
    files[to] = files[from];
    files.erase(from);
    return true;
  }
  bool MakeDir(const std::string& path) const noexcept override {
    if (dirs.count(path) != 0) return true;
    if (dirs.count(Parent(path)) == 0 || mkdir_refused) {
      last_error = static_cast<int>(kAccessDenied);
      return false;
    }
    dirs.insert(path);
    ++dirs_made;
    return true;
  }
  bool IsDirectory(const std::string& path) const noexcept override { return dirs.count(path) != 0; }

  static std::string Parent(const std::string& path) {
    const std::size_t slash = path.find_last_of('/');
    return slash == std::string::npos ? std::string() : path.substr(0, slash);
  }

  // The state a case reads and sets.
  mutable std::set<std::string> dirs;
  mutable std::map<std::string, std::string> files;
  std::set<std::string> unreadable;
  std::set<std::string> failing_writes;
  bool lock_refused = false;
  bool move_refused = false;
  bool mkdir_refused = false;
  mutable int last_error = 0;
  mutable int writes = 0;
  mutable int dirs_made = 0;
  mutable int locks_held = 0;
  mutable bool moved_under_lock = false;
  mutable std::string lock_dir;
};

// The verifier: a verdict a case sets, and the expectation it was asked with.
class FixedVerifier final : public ArtifactVerifier {
 public:
  ArtifactCheck Verify(const std::string& path, const ArtifactExpect& expect) const override {
    asked_path = path;
    asked = expect;
    ++calls;
    return verdict;
  }
  ArtifactFacts Measure(const std::string&) const override { return {}; }

  ArtifactCheck verdict{true, ""};
  mutable std::string asked_path;
  mutable ArtifactExpect asked;
  mutable int calls = 0;
};

// The JSON line `install-nevr-runtime pc stage` prints (installer/src/main.rs, finish): state, reason, exit, failed, log,
// run_id and the plan.
std::string ReportLine(const json& plan, int exit_code = 0, bool failed = false, const std::string& state = "unchanged",
                       const std::string& reason = "staged 6.21.0 (install)") {
  return json{{"state", state},     {"reason", reason}, {"exit", exit_code},
              {"failed", failed},   {"log", "C:\\nevr\\echovr\\logs\\nevr-update.jsonl"},
              {"run_id", "r1"},     {"plan", plan}}
      .dump();
}

json StagedPlan(const std::string& sha = kSha) {
  return json{{"action", "staged"},
              {"version", kVersion},
              {"direction", "install"},
              {"reason", "staged"},
              {"files", json::array({json{{"path", "nevr-runtime.dll"}, {"size", kStagedSize}, {"sha256", sha}}})}};
}

// The core installer: what a case scripts it to print, and the file it stages into the memory file system.
class ScriptedRunner final : public StageRunner {
 public:
  explicit ScriptedRunner(MemFs& fs) : fs_(fs) {
    run.end = StageRun::End::kExited;
    run.exit_code = 0;
    run.output = ReportLine(StagedPlan()) + "\n[unchanged] staged 6.21.0 (install)\n";
    run.program = "C:\\Games\\echovr\\bin\\win10\\install-nevr-runtime.exe";
  }
  ToolCheck CheckTool() override {
    ++tool_checks;
    return tool;
  }
  StageRun Run(const StageRequest& request) override {
    requests.push_back(request);
    if (stages_file) {
      fs_.dirs.insert(std::string(kUpdate) + "/staging");
      fs_.dirs.insert(std::string(kUpdate) + "/staging/6.21.0");
      fs_.files[kStaged] = kStagedBytes;
    }
    return run;
  }

  StageRun run;
  ToolCheck tool{ToolCheck::State::kAllowed, "accepted", "accepted", "C:\\Games\\echovr\\bin\\win10\\install-nevr-runtime.exe"};
  int tool_checks = 0;
  bool stages_file = true;
  std::vector<StageRequest> requests;

 private:
  MemFs& fs_;
};

class Records final : public UpdateLog {
 public:
  void Emit(const json& record) override { all.push_back(record); }
  std::vector<json> Of(const std::string& event) const {
    std::vector<json> out;
    for (const json& r : all) {
      if (r.value("event", "") == event) out.push_back(r);
    }
    return out;
  }
  std::vector<json> Phase(const std::string& phase) const {
    std::vector<json> out;
    for (const json& r : Of("runtime_fetch")) {
      if (r.value("phase", "") == phase) out.push_back(r);
    }
    return out;
  }
  std::vector<json> all;
};

// One start's edges.
struct Start {
  Start() : runner(fs) {}
  FetchContext Context(bool dev_root = false) {
    return FetchContext{kRoot, fs, verifier, runner, log, dev_root, nevr_update::LockTiming{1, 1}};
  }
  MemFs fs;
  FixedVerifier verifier;
  ScriptedRunner runner;
  Records log;
};

void ExistingRoot(MemFs& fs) {
  fs.dirs.insert(kNevrDir);
  fs.dirs.insert(kRoot);
}

// ---- The launch option on the command line ------------------------------------------------------------------------------

// The line the host hands the game (#2979): the option is the host's, and a runtime released before it gives the game's
// syntax table no entry for it, so the game would end the run at its argument check (ValidateMainArgs, echovr.exe 0x1400da830).
TEST(GameCommandLineFor, TheOptionAndItsValueAreTakenOutAndEveryOtherByteStays) {
  std::string storage;
  const char* original = "echovr.exe -windowed -set-nevr-release-channel beta -mp -lobbyid ABC";
  const GameCommandLine line = CommandLineForGame(original, storage);
  EXPECT_STREQ(line.text, "echovr.exe -windowed -mp -lobbyid ABC");
  EXPECT_EQ(line.tokens_removed, kOptionAndValue);
}

TEST(GameCommandLineFor, AtTheEndOrFirstTheOptionGoesAndTheRestReadsTheSame) {
  std::string storage;
  EXPECT_STREQ(CommandLineForGame("echovr.exe -set-nevr-release-channel stable", storage).text, "echovr.exe");
  // First on the line, the gap after it stays (the removal takes the gap before a token, as the server's time-step strip
  // does); the game's tokenizer skips it, so the tokens the game reads are the same.
  const GameCommandLine first = CommandLineForGame("-set-nevr-release-channel stable -windowed", storage);
  EXPECT_STREQ(first.text, " -windowed");
  const std::vector<nevr_cmdline::Token> tokens = nevr_cmdline::Tokenize(first.text);
  ASSERT_EQ(tokens.size(), 1u);
  EXPECT_EQ(tokens[0].text, "-windowed");
}

TEST(GameCommandLineFor, ALineWithoutTheOptionIsHandedOverAsItIs) {
  std::string storage;
  const char* original = "echovr.exe -windowed  -mp";
  const GameCommandLine line = CommandLineForGame(original, storage);
  EXPECT_EQ(line.text, original);
  EXPECT_EQ(line.tokens_removed, 0u);
  EXPECT_TRUE(storage.empty());
  EXPECT_EQ(CommandLineForGame(nullptr, storage).text, nullptr);
}

TEST(GameCommandLineFor, AMissingValueTakesOnlyTheOptionAndTheNextOptionStays) {
  std::string storage;
  const GameCommandLine line = CommandLineForGame("echovr.exe -set-nevr-release-channel -windowed", storage);
  EXPECT_STREQ(line.text, "echovr.exe -windowed");
  EXPECT_EQ(line.tokens_removed, 1u);
}

TEST(GameCommandLineFor, EveryOccurrenceGoesAndAQuotedSpellingIsAParameterThatStays) {
  std::string storage;
  const GameCommandLine twice =
      CommandLineForGame("echovr.exe -set-nevr-release-channel beta -windowed -set-nevr-release-channel stable", storage);
  EXPECT_STREQ(twice.text, "echovr.exe -windowed");
  EXPECT_EQ(twice.tokens_removed, kTwoOptionsAndValues);
  // A quoted token is a parameter to the game, not an option, and the host does not read it either (ParseChannelOption).
  const char* quoted = "echovr.exe -config \"-set-nevr-release-channel\" -windowed";
  EXPECT_EQ(CommandLineForGame(quoted, storage).text, quoted);
}

TEST(GameCommandLineFor, TheServerTimestepStripKeepsItsResultOnTheSharedRemoval) {
  // StripServerTimestepArgs (#515) and StripOption share the removal (cmdline_strip.h); its own tests are the Wine target
  // test_cmdline_strip, so the shared step is pinned here natively too.
  const nevr_cmdline::StripResult server =
      nevr_cmdline::StripServerTimestepArgs("echovr.exe -server -timestep 60 -fixedtimestep -region us");
  EXPECT_EQ(server.commandLine, "echovr.exe -server -region us");
  EXPECT_EQ(server.options, (std::vector<std::string>{"-timestep", "-fixedtimestep"}));
  EXPECT_EQ(server.removed, (std::vector<std::string>{"-timestep", "60", "-fixedtimestep"}));
  EXPECT_EQ(nevr_cmdline::StripServerTimestepArgs("echovr.exe -timestep 60").commandLine, "echovr.exe -timestep 60");
}

TEST(GameCommandLineFor, WhatTheHostTakesOutIsWhatItRead) {
  // The host applies the option it removes: the value ParseChannelOption reads is the one taken out with it.
  std::string storage;
  const std::string original = "echovr.exe -set-nevr-release-channel beta -windowed";
  EXPECT_EQ(ParseChannelOption(original).value, "beta");
  const GameCommandLine line = CommandLineForGame(original.c_str(), storage);
  EXPECT_EQ(ParseChannelOption(line.text).state, OptionState::kAbsent);
}

// StripOption itself, whose whole result CommandLineForGame does not read: the text, the removed tokens, the option names
// and the tokens left (cmdline_strip.h; #2979).
TEST(StripOption, ALineWithoutTheOptionComesBackWholeWithNothingRemoved) {
  const nevr_cmdline::StripResult result =
      nevr_cmdline::StripOption("echovr.exe -windowed  -mp", nevr_update::kChannelOptionToken);
  EXPECT_EQ(result.commandLine, "echovr.exe -windowed  -mp");
  EXPECT_TRUE(result.removed.empty());
  EXPECT_TRUE(result.options.empty());
  EXPECT_EQ(result.kept, (std::vector<std::string>{"echovr.exe", "-windowed", "-mp"}));
}

TEST(StripOption, TwiceNamesTheOptionTwiceAndKeepsExactlyTheOtherTokens) {
  const nevr_cmdline::StripResult result = nevr_cmdline::StripOption(
      "echovr.exe -set-nevr-release-channel beta -windowed -set-nevr-release-channel stable",
      nevr_update::kChannelOptionToken);
  EXPECT_EQ(result.commandLine, "echovr.exe -windowed");
  EXPECT_EQ(result.removed, (std::vector<std::string>{"-set-nevr-release-channel", "beta", "-set-nevr-release-channel",
                                                      "stable"}));
  EXPECT_EQ(result.options,
            (std::vector<std::string>{nevr_update::kChannelOptionToken, nevr_update::kChannelOptionToken}));
  EXPECT_EQ(result.kept, (std::vector<std::string>{"echovr.exe", "-windowed"}));
}

TEST(StripOption, AnEmptyLineGivesAnEmptyResult) {
  const nevr_cmdline::StripResult result = nevr_cmdline::StripOption("", nevr_update::kChannelOptionToken);
  EXPECT_EQ(result.commandLine, "");
  EXPECT_TRUE(result.removed.empty());
  EXPECT_TRUE(result.options.empty());
  EXPECT_TRUE(result.kept.empty());
}

TEST(ChannelOptionParse, AbsentWhenTheLineDoesNotCarryIt) {
  EXPECT_EQ(ParseChannelOption("echovr.exe -windowed").state, OptionState::kAbsent);
  EXPECT_EQ(ParseChannelOption("").state, OptionState::kAbsent);
}

TEST(ChannelOptionParse, TakesTheNextToken) {
  const auto arg = ParseChannelOption("echovr.exe -set-nevr-release-channel beta -windowed");
  EXPECT_EQ(arg.state, OptionState::kGiven);
  EXPECT_EQ(arg.value, "beta");
}

TEST(ChannelOptionParse, AtTheEndWithNoValueIsMissing) {
  EXPECT_EQ(ParseChannelOption("echovr.exe -windowed -set-nevr-release-channel").state, OptionState::kMissingValue);
  EXPECT_EQ(ParseChannelOption("echovr.exe -set-nevr-release-channel   ").state, OptionState::kMissingValue);
}

TEST(ChannelOptionParse, AnOptionAfterItIsNotItsValue) {
  EXPECT_EQ(ParseChannelOption("echovr.exe -set-nevr-release-channel -windowed").state, OptionState::kMissingValue);
}

TEST(ChannelOptionParse, AQuotedValueIsTakenWithoutItsQuotes) {
  const auto arg = ParseChannelOption("echovr.exe -set-nevr-release-channel \"beta\"");
  EXPECT_EQ(arg.state, OptionState::kGiven);
  EXPECT_EQ(arg.value, "beta");
}

TEST(ChannelOptionParse, TheTokenAsAnotherOptionsQuotedValueIsNotTaken) {
  // The game reads a quoted token as a parameter of the option before it, never as an option.
  EXPECT_EQ(ParseChannelOption("echovr.exe -config \"-set-nevr-release-channel\" beta").state, OptionState::kAbsent);
}

TEST(ChannelOptionParse, OnlyTheExactSpellingIsTheOption) {
  EXPECT_EQ(ParseChannelOption("echovr.exe -SET-NEVR-RELEASE-CHANNEL beta").state, OptionState::kAbsent);
  EXPECT_EQ(ParseChannelOption("echovr.exe --set-nevr-release-channel beta").state, OptionState::kAbsent);
  EXPECT_EQ(ParseChannelOption("echovr.exe -set-nevr-release-channelx beta").state, OptionState::kAbsent);
}

TEST(ChannelOptionParse, TheLastOneCounts) {
  const auto arg = ParseChannelOption("echovr.exe -set-nevr-release-channel beta -set-nevr-release-channel stable");
  EXPECT_EQ(arg.state, OptionState::kGiven);
  EXPECT_EQ(arg.value, "stable");
}

// ---- update.channel in config.yaml ----------------------------------------------------------------------------------------

TEST(ConfigChannelRead, NothingNamedInAnEmptyOrUnrelatedFile) {
  EXPECT_EQ(ReadConfigChannel("").shape, ConfigShape::kNoChannel);
  EXPECT_EQ(ReadConfigChannel("version: 1\nmaps:\n  channel: beta\n").shape, ConfigShape::kNoChannel);
  EXPECT_EQ(ReadConfigChannel("update:\n  enabled: true\n").shape, ConfigShape::kNoChannel);
}

TEST(ConfigChannelRead, ReadsThePlainQuotedAndCommentedForms) {
  for (const char* text : {"update:\n  channel: beta\n", "update:\n  channel: \"beta\" # c\n", "update:\n  channel: 'beta'\n",
                           "update:  # u\n    enabled: true\n    channel: beta   # chan\nnetwork:\n  upnp: true\n",
                           "version: 1\r\nupdate:\r\n  channel: beta\r\n", "\xEF\xBB\xBFupdate:\n  channel: beta"}) {
    const auto read = ReadConfigChannel(text);
    EXPECT_EQ(read.shape, ConfigShape::kChannel) << text;
    EXPECT_EQ(read.value, "beta") << text;
  }
}

TEST(ConfigChannelRead, OnlyTheUpdateBlocksOwnKeyCounts) {
  const auto read = ReadConfigChannel("update:\n  enabled: true\nnetwork:\n  channel: beta\n");
  EXPECT_EQ(read.shape, ConfigShape::kNoChannel);
  const auto deeper = ReadConfigChannel("update:\n  pins:\n    channel: beta\n  channel: stable\n");
  EXPECT_EQ(deeper.shape, ConfigShape::kChannel);
  EXPECT_EQ(deeper.value, "stable");
}

TEST(ConfigChannelRead, OtherShapesAreUnsupported) {
  for (const char* text : {"update: {channel: beta}\n", "update:\n\tchannel: beta\n", "update:\n  - channel\n",
                           "update:\n  channel: &a beta\n", "update:\n  channel: \"be\\ta\"\n", "update:\n  channel: |\n    beta\n"}) {
    EXPECT_EQ(ReadConfigChannel(text).shape, ConfigShape::kUnsupported) << text;
  }
}

TEST(ConfigChannelEdit, AnEmptyFileGetsTheBlock) {
  const auto edit = SetConfigChannel("", "beta");
  ASSERT_TRUE(edit.ok);
  EXPECT_TRUE(edit.changed);
  EXPECT_EQ(edit.text, "update:\n  channel: beta\n");
}

TEST(ConfigChannelEdit, AFileWithoutTheBlockKeepsEveryByteAndGetsItAtTheEnd) {
  const auto edit = SetConfigChannel("# mine\nversion: 1", "beta");
  ASSERT_TRUE(edit.ok);
  EXPECT_EQ(edit.text, "# mine\nversion: 1\nupdate:\n  channel: beta\n");
  const auto crlf = SetConfigChannel("version: 1\r\n", "stable");
  EXPECT_EQ(crlf.text, "version: 1\r\nupdate:\r\n  channel: stable\r\n");
}

TEST(ConfigChannelEdit, OnlyTheValueChangesAndOtherKeysAndCommentsStay) {
  const std::string before =
      "# my config\nversion: 1   # v\nupdate:\n  enabled: true # keep\n  channel: stable   # chan\nnetwork:\n  upnp: true\n";
  const std::string after =
      "# my config\nversion: 1   # v\nupdate:\n  enabled: true # keep\n  channel: beta   # chan\nnetwork:\n  upnp: true\n";
  const auto edit = SetConfigChannel(before, "beta");
  ASSERT_TRUE(edit.ok);
  EXPECT_TRUE(edit.changed);
  EXPECT_EQ(edit.text, after);
  EXPECT_EQ(ReadConfigChannel(edit.text).value, "beta");
}

TEST(ConfigChannelEdit, AQuotedOrEmptyValueIsReplaced) {
  EXPECT_EQ(SetConfigChannel("update:\n  channel: \"stable\"\n", "beta").text, "update:\n  channel: beta\n");
  EXPECT_EQ(SetConfigChannel("update:\n  channel:\n", "beta").text, "update:\n  channel: beta\n");
  EXPECT_EQ(SetConfigChannel("update:\n  channel: # c\n", "beta").text, "update:\n  channel: beta # c\n");
}

TEST(ConfigChannelEdit, ABlockWithoutTheKeyGetsItWithItsOwnIndentation) {
  EXPECT_EQ(SetConfigChannel("update:\n    enabled: false\nnetwork:\n  upnp: true\n", "beta").text,
            "update:\n    channel: beta\n    enabled: false\nnetwork:\n  upnp: true\n");
  EXPECT_EQ(SetConfigChannel("update:   # self-update\nnetwork:\n  upnp: true\n", "beta").text,
            "update:   # self-update\n  channel: beta\nnetwork:\n  upnp: true\n");
  EXPECT_EQ(SetConfigChannel("update:", "beta").text, "update:\n  channel: beta");
}

TEST(ConfigChannelEdit, TheSameValueIsNoChange) {
  const auto edit = SetConfigChannel("update:\n  channel: beta\n", "beta");
  ASSERT_TRUE(edit.ok);
  EXPECT_FALSE(edit.changed);
  EXPECT_EQ(edit.text, "update:\n  channel: beta\n");
}

TEST(ConfigChannelEdit, AnUnsupportedShapeIsNotEdited) {
  const std::string flow = "update: {channel: stable}\n";
  const auto edit = SetConfigChannel(flow, "beta");
  EXPECT_FALSE(edit.ok);
  EXPECT_FALSE(edit.changed);
  EXPECT_EQ(edit.text, flow);
}

// ---- A document that is not one block mapping is neither read nor edited --------------------------------------------------

// The text the edit leaves as it is, with the reader's verdict on it.
void ExpectNotEdited(const std::string& text) {
  EXPECT_EQ(ReadConfigChannel(text).shape, ConfigShape::kUnsupported) << text;
  const auto edit = SetConfigChannel(text, "beta");
  EXPECT_FALSE(edit.ok) << text;
  EXPECT_FALSE(edit.changed) << text;
  EXPECT_EQ(edit.text, text);
}

TEST(ConfigChannelShape, AFlowMappingAtTheRootIsNotEdited) {
  // Appending a block after it would make text that is not YAML.
  ExpectNotEdited("{version: 1}\n");
  ExpectNotEdited("{\n  version: 1\n}\n");
}

TEST(ConfigChannelShape, ASequenceUnderUpdateAtItsOwnIndentIsNotEdited) {
  // `update:` then `- a` at the top: a channel line after `update:` would sit before the dash.
  ExpectNotEdited("update:\n- a\n");
}

TEST(ConfigChannelShape, AQuotedUpdateKeyIsNotEdited) {
  // Not recognised, a second `update` block would be appended: the file would hold the key twice.
  ExpectNotEdited("\"update\":\n  channel: stable\n");
  ExpectNotEdited("'update':\n  channel: stable\n");
}

TEST(ConfigChannelShape, AQuotedChannelKeyIsNotEdited) {
  ExpectNotEdited("update:\n  \"channel\": stable\n");
  ExpectNotEdited("update:\n  enabled: true\n  'channel': stable\n");
}

TEST(ConfigChannelShape, ASecondDocumentOrAnEndMarkerIsNotEdited) {
  ExpectNotEdited("version: 1\n---\nupdate:\n  channel: stable\n");
  ExpectNotEdited("---\nversion: 1\n---\n");
  ExpectNotEdited("version: 1\n...\n");
}

TEST(ConfigChannelShape, ADirectiveIsNotEdited) { ExpectNotEdited("%YAML 1.2\n---\nversion: 1\n"); }

TEST(ConfigChannelShape, TwoUpdateKeysOrTwoChannelKeysAreNotEdited) {
  ExpectNotEdited("update:\n  channel: stable\nupdate:\n  enabled: true\n");
  ExpectNotEdited("update:\n  channel: stable\n  channel: beta\n");
}

TEST(ConfigChannelShape, AKeyShallowerThanTheBlocksFirstIsNotEdited) {
  ExpectNotEdited("update:\n    enabled: true\n  channel: stable\n");
}

TEST(ConfigChannelShape, ARootIndentedAsAWholeIsNotEdited) { ExpectNotEdited("  update:\n    channel: stable\n"); }

TEST(ConfigChannelShape, OneStartMarkerBeforeTheFirstKeyIsStillEdited) {
  const auto edit = SetConfigChannel("--- # mine\nupdate:\n  channel: stable\n", "beta");
  ASSERT_TRUE(edit.ok);
  EXPECT_EQ(edit.text, "--- # mine\nupdate:\n  channel: beta\n");
  EXPECT_EQ(ReadConfigChannel("---\nupdate:\n  channel: beta\n").value, "beta");
}

// ---- Every edit is read back before it is used ------------------------------------------------------------------------------

TEST(ConfigChannelReadBack, TheEditsThisFileMakesHold) {
  EXPECT_TRUE(ChannelEditHolds("update:\n  channel: stable\n", "update:\n  channel: beta\n", "beta"));
  EXPECT_TRUE(ChannelEditHolds("update:\n  enabled: true\n", "update:\n  channel: beta\n  enabled: true\n", "beta"));
  EXPECT_TRUE(ChannelEditHolds("", "update:\n  channel: beta\n", "beta"));
  EXPECT_TRUE(ChannelEditHolds("a: 1\r\nb: 2", "a: 1\r\nb: 2\r\nupdate:\r\n  channel: beta\r\n", "beta"));
}

TEST(ConfigChannelReadBack, AResultThatDoesNotReadAsTheChannelDoesNotHold) {
  EXPECT_FALSE(ChannelEditHolds("update:\n  channel: stable\n", "update:\n  channel: stable\n", "beta"));
  EXPECT_FALSE(ChannelEditHolds("update:\n  channel: stable\n", "{update: {channel: beta}}\n", "beta"));
}

TEST(ConfigChannelReadBack, AnotherLineThatChangedOrWentDoesNotHold) {
  // Another key's value changed beside the channel's.
  EXPECT_FALSE(ChannelEditHolds("version: 1\nupdate:\n  channel: stable\n", "version: 2\nupdate:\n  channel: beta\n", "beta"));
  // A line removed.
  EXPECT_FALSE(ChannelEditHolds("version: 1\nupdate:\n  channel: stable\n", "update:\n  channel: beta\n", "beta"));
  // A comment's text changed where the channel was added.
  EXPECT_FALSE(ChannelEditHolds("# a\nupdate:\n", "# b\nupdate:\n  channel: beta\n", "beta"));
}

TEST(ConfigChannelReadBack, AOneLineChangeThatReadsAsAnotherValueDoesNotHold) {
  // The line counts alone would take it: one line replaced by one.
  EXPECT_FALSE(ChannelEditHolds("update:\n  channel: stable\n", "update:\n  channel: stablex\n", "beta"));
}

TEST(ConfigChannelReadBack, AnotherKeyReplacedByTheChannelDoesNotHold) {
  // `enabled` gone and `channel` in its place: it reads as the channel, but a key was lost.
  EXPECT_FALSE(ChannelEditHolds("update:\n  enabled: true\n", "update:\n  channel: beta\n", "beta"));
}

TEST(ConfigChannelReadBack, MoreThanTheBlockAddedDoesNotHold) {
  EXPECT_FALSE(ChannelEditHolds("version: 1\n", "version: 1\nextra: 1\nmore: 2\nupdate:\n  channel: beta\n", "beta"));
}

// ---- The `pc stage` command and its report ------------------------------------------------------------------------------

TEST(StageCommand, TheArgumentsNameTheRootAndTheChannel) {
  const std::vector<std::string> plain = {"pc", "stage", "--root", "C:\\Users\\a b\\nevr\\echovr", "--channel", "beta"};
  EXPECT_EQ(nevr_update::StageArguments({"C:\\Users\\a b\\nevr\\echovr", "beta", false}), plain);
  std::vector<std::string> dev = plain;
  dev.push_back("--dev-nevr-root");
  EXPECT_EQ(nevr_update::StageArguments({"C:\\Users\\a b\\nevr\\echovr", "beta", true}), dev);
}

TEST(StageCommand, ArgumentsAreQuotedAsWindowsReadsThem) {
  EXPECT_EQ(nevr_update::QuoteWindowsArgument("stage"), "stage");
  EXPECT_EQ(nevr_update::QuoteWindowsArgument("C:\\a b"), "\"C:\\a b\"");
  EXPECT_EQ(nevr_update::QuoteWindowsArgument("C:\\a b\\"), "\"C:\\a b\\\\\"");
  EXPECT_EQ(nevr_update::QuoteWindowsArgument(""), "\"\"");
  EXPECT_EQ(nevr_update::QuoteWindowsArgument("a\"b"), "\"a\\\"b\"");
  EXPECT_EQ(nevr_update::QuoteWindowsArgument("C:\\x\\\"y"), "\"C:\\x\\\\\\\"y\"");
}

TEST(StageReport, AStagedReportIsTheReleaseAndItsRuntime) {
  StageRun run;
  run.end = StageRun::End::kExited;
  run.output = "noise\n" + ReportLine(StagedPlan()) + "\n[unchanged] staged\n";
  const auto decision = DecideStageRun(run);
  ASSERT_TRUE(decision.ok) << decision.detail;
  EXPECT_EQ(decision.result.version, kVersion);
  EXPECT_EQ(decision.runtime.sha256, kSha);
  EXPECT_EQ(decision.runtime.size, kStagedSize);
}

// ---- One start: the fetch ------------------------------------------------------------------------------------------------

TEST(RuntimeFetch, AnAbsentRootIsMadeAndTheStableReleaseIsFetchedVerifiedAndPlaced) {
  Start start;
  const FetchResult result = FetchRuntime(start.Context());
  ASSERT_EQ(result.action, FetchAction::kPlaced) << result.reason << ": " << result.detail;
  // The root and its update folder were made.
  EXPECT_TRUE(start.fs.IsDirectory(kNevrDir));
  EXPECT_TRUE(start.fs.IsDirectory(kRoot));
  EXPECT_TRUE(start.fs.IsDirectory(kUpdate));
  // The core installer was asked for the stable channel's release, into this root.
  ASSERT_EQ(start.runner.requests.size(), 1u);
  EXPECT_EQ(start.runner.requests[0].root, kRoot);
  EXPECT_EQ(start.runner.requests[0].channel, "stable");
  EXPECT_FALSE(start.runner.requests[0].dev_root);
  // The staged file was checked against the report's size and sha256 before the signature.
  EXPECT_EQ(start.verifier.asked_path, kStaged);
  EXPECT_TRUE(start.verifier.asked.check_digest);
  EXPECT_EQ(start.verifier.asked.size, kStagedSize);
  EXPECT_EQ(start.verifier.asked.sha256, kSha);
  // Placed: the root holds the fetched file, the staging folder no longer does, and the move ran under update\lock.
  ASSERT_EQ(start.fs.files.count(kRuntime), 1u);
  EXPECT_EQ(start.fs.files[kRuntime], kStagedBytes);
  EXPECT_EQ(start.fs.files.count(kStaged), 0u);
  EXPECT_TRUE(start.fs.moved_under_lock);
  EXPECT_EQ(start.fs.lock_dir, kUpdate);
  EXPECT_EQ(start.fs.locks_held, 0);
  // The baseline, as the installer writes it.
  const json state = json::parse(start.fs.files[kState]);
  EXPECT_EQ(state["channel"], "stable");
  EXPECT_EQ(state["current"]["version"], kVersion);
  EXPECT_EQ(state["current"]["runtime_sha256"], kSha);
  EXPECT_EQ(state["owned"][0]["path"], "nevr-runtime.dll");
  EXPECT_EQ(state["owned"][0]["sha256"], kSha);
  EXPECT_EQ(result.version, kVersion);
  EXPECT_EQ(result.sha256, kSha);
  // One record per step.
  const auto root = start.log.Of("root_ready");
  ASSERT_EQ(root.size(), 1u);
  EXPECT_EQ(root[0]["outcome"], "created");
  EXPECT_EQ(root[0]["path"], kRoot);
  const auto started = start.log.Phase("started");
  ASSERT_EQ(started.size(), 1u);
  EXPECT_EQ(started[0]["channel"], "stable");
  EXPECT_EQ(started[0]["channel_source"], "default");
  const auto fetched = start.log.Phase("fetched");
  ASSERT_EQ(fetched.size(), 1u);
  EXPECT_EQ(fetched[0]["version"], kVersion);
  EXPECT_EQ(fetched[0]["sha256"], kSha);
  const auto verified = start.log.Phase("verified");
  ASSERT_EQ(verified.size(), 1u);
  EXPECT_EQ(verified[0]["ok"], true);
  const auto placed = start.log.Phase("placed");
  ASSERT_EQ(placed.size(), 1u);
  EXPECT_EQ(placed[0]["path"], kRuntime);
  EXPECT_TRUE(start.log.Phase("failed").empty());
}

TEST(RuntimeFetch, ARootWithNoChannelRecordFetchesStable) {
  // A reset deleted the channel record with the root; a config.yaml that names no channel is the same case.
  Start start;
  ExistingRoot(start.fs);
  start.fs.files[kConfig] = "version: 1\nnetwork:\n  upnp: true\n";
  const FetchResult result = FetchRuntime(start.Context());
  ASSERT_EQ(result.action, FetchAction::kPlaced) << result.reason;
  EXPECT_EQ(result.channel, "stable");
  EXPECT_EQ(result.channel_source, ChannelSource::kDefault);
  ASSERT_EQ(start.runner.requests.size(), 1u);
  EXPECT_EQ(start.runner.requests[0].channel, "stable");
  EXPECT_EQ(start.log.Phase("started").at(0)["channel_source"], "default");
  EXPECT_EQ(start.log.Of("root_ready").at(0)["outcome"], "existing");
}

TEST(RuntimeFetch, ARootTheHostsLogMadeAfterAResetIsReportedCreated) {
  // #2979: the host's run log makes <root>\logs before the fetch, so after a reset the root is there when the fetch looks.
  // The host saw it absent before that first write; the record says what this start found.
  Start start;
  ExistingRoot(start.fs);
  FetchContext context = start.Context();
  context.root_absent_at_start = true;
  ASSERT_EQ(FetchRuntime(context).action, FetchAction::kPlaced);
  const auto root = start.log.Of("root_ready");
  ASSERT_EQ(root.size(), 1u);
  EXPECT_EQ(root[0]["outcome"], "created");
}

TEST(RuntimeFetch, AStartCarriesTheHostsObservationThroughTheOption) {
  // The host saw the root absent before its log made it; the start with the option still reports it created, once.
  Start start;
  ExistingRoot(start.fs);
  FetchContext context = start.Context();
  context.root_absent_at_start = true;
  ASSERT_EQ(PrepareAtStart(context, std::string(kOption) + "beta").action, FetchAction::kPlaced);
  const auto root = start.log.Of("root_ready");
  ASSERT_EQ(root.size(), 1u);
  EXPECT_EQ(root[0]["outcome"], "created");
  EXPECT_EQ(start.fs.files[kConfig], "update:\n  channel: beta\n");
}

TEST(RuntimeFetch, AStartWhoseRootWasThereReportsItExisting) {
  Start start;
  ExistingRoot(start.fs);
  ASSERT_EQ(PrepareAtStart(start.Context(), std::string(kOption) + "beta").action, FetchAction::kPlaced);
  const auto root = start.log.Of("root_ready");
  ASSERT_EQ(root.size(), 1u);
  EXPECT_EQ(root[0]["outcome"], "existing");
}

TEST(RuntimeFetch, TheConfigsKnownChannelIsFetched) {
  Start start;
  ExistingRoot(start.fs);
  start.fs.files[kConfig] = "update:\n  channel: beta\n";
  const FetchResult result = FetchRuntime(start.Context());
  ASSERT_EQ(result.action, FetchAction::kPlaced) << result.reason;
  EXPECT_EQ(start.runner.requests.at(0).channel, "beta");
  EXPECT_EQ(start.log.Phase("started").at(0)["channel_source"], "config");
  EXPECT_EQ(json::parse(start.fs.files[kState])["channel"], "beta");
}

TEST(RuntimeFetch, AnUnknownConfigChannelFetchesStable) {
  Start start;
  ExistingRoot(start.fs);
  start.fs.files[kConfig] = "update:\n  channel: nightly\n";
  ASSERT_EQ(FetchRuntime(start.Context()).action, FetchAction::kPlaced);
  EXPECT_EQ(start.runner.requests.at(0).channel, "stable");
  EXPECT_EQ(start.log.Phase("started").at(0)["channel_source"], "default");
}

TEST(RuntimeFetch, ADevRootIsPassedOn) {
  Start start;
  ASSERT_EQ(FetchRuntime(start.Context(/*dev_root=*/true)).action, FetchAction::kPlaced);
  EXPECT_TRUE(start.runner.requests.at(0).dev_root);
}

TEST(RuntimeFetch, APresentRuntimeIsLeftAloneWithNoFetchNoWriteAndNoRecord) {
  Start start;
  ExistingRoot(start.fs);
  start.fs.files[kRuntime] = "MZ installed";
  start.fs.files[kConfig] = "update:\n  channel: beta\n";
  const FetchResult result = FetchRuntime(start.Context());
  EXPECT_EQ(result.action, FetchAction::kNotNeeded);
  EXPECT_TRUE(start.runner.requests.empty());
  EXPECT_EQ(start.runner.tool_checks, 0) << "the core installer is not even checked";
  EXPECT_EQ(DecideAfterFetch(result), AfterFetch::kLoad) << "the present runtime is loaded";
  EXPECT_EQ(start.fs.writes, 0);
  EXPECT_EQ(start.fs.dirs_made, 0);
  EXPECT_TRUE(start.log.all.empty());
  EXPECT_EQ(start.fs.files[kRuntime], "MZ installed");
  EXPECT_EQ(start.fs.files[kConfig], "update:\n  channel: beta\n");
}

TEST(RuntimeFetch, AJournalLeavesTheRootToTheStartsRecovery) {
  Start start;
  ExistingRoot(start.fs);
  start.fs.dirs.insert(kUpdate);
  start.fs.files[kJournal] = "{}";
  const FetchResult result = FetchRuntime(start.Context());
  EXPECT_EQ(result.action, FetchAction::kSkipped);
  EXPECT_TRUE(start.runner.requests.empty());
  EXPECT_EQ(start.fs.writes, 0);
  ASSERT_EQ(start.log.Phase("skipped").size(), 1u);
  EXPECT_EQ(start.log.Phase("skipped")[0]["reason"], "swap_journal");
}

TEST(RuntimeFetch, ARefusedFileIsRemovedAndNeverPlaced) {
  Start start;
  start.verifier.verdict = ArtifactCheck{false, "not signed"};
  const FetchResult result = FetchRuntime(start.Context());
  EXPECT_EQ(result.action, FetchAction::kRefused);
  EXPECT_EQ(result.reason, "not signed");
  EXPECT_EQ(start.fs.files.count(kRuntime), 0u);
  EXPECT_EQ(start.fs.files.count(kStaged), 0u);
  EXPECT_EQ(start.fs.files.count(kState), 0u);
  const auto verified = start.log.Phase("verified");
  ASSERT_EQ(verified.size(), 1u);
  EXPECT_EQ(verified[0]["ok"], false);
  EXPECT_EQ(verified[0]["reason"], "not signed");
  EXPECT_TRUE(start.log.Phase("placed").empty());
}

struct FailureCase {
  const char* name;
  StageRun::End end;
  std::uint32_t exit_code;
  std::string output;
  const char* reason;
};

TEST(RuntimeFetch, EachCoreInstallerFailureStopsWithItsReason) {
  const json blocked = {{"action", "blocked"}, {"version", kVersion}, {"direction", "install"}, {"reason", "no_pc_runtime"},
                        {"files", json::array()}};
  const json none = {{"action", "none"}, {"version", kVersion}, {"direction", "install"}, {"reason", "quarantined"},
                     {"files", json::array()}};
  const std::vector<FailureCase> cases = {
      {"missing", StageRun::End::kNotFound, 0, "", "cli_missing"},
      {"not started", StageRun::End::kNotStarted, 0, "", "cli_start_failed"},
      {"timeout", StageRun::End::kTimedOut, 0, "", "cli_timeout"},
      {"failed", StageRun::End::kExited, kCliFailedExit,
       ReportLine(nullptr, kCliFailedExit, true, "unchanged", "manifest: HTTP 503") + "\n", "cli_failed"},
      // A report that says failed is a failure even when the process exits 0.
      {"failed, exit 0", StageRun::End::kExited, 0, ReportLine(nullptr, 0, true, "unchanged", "manifest: HTTP 503") + "\n",
       "cli_failed"},
      {"blocked", StageRun::End::kExited, 0, ReportLine(blocked) + "\n", "stage_blocked"},
      {"none", StageRun::End::kExited, 0, ReportLine(none) + "\n", "nothing_staged"},
      {"bad json", StageRun::End::kExited, 0, "{\"state\": \"unchanged\", \"plan\": \n", "result_unreadable"},
      {"no report", StageRun::End::kExited, 0, "", "result_unreadable"},
      {"bad plan", StageRun::End::kExited, 0, ReportLine(json{{"action", "staged"}}) + "\n", "result_unreadable"},
  };
  for (const FailureCase& c : cases) {
    Start start;
    start.runner.stages_file = false;
    start.runner.run.end = c.end;
    start.runner.run.exit_code = c.exit_code;
    start.runner.run.os_error = c.end == StageRun::End::kNotStarted ? kAccessDenied : 0;
    start.runner.run.output = c.output;
    const FetchResult result = FetchRuntime(start.Context());
    EXPECT_EQ(result.action, FetchAction::kFailed) << c.name;
    EXPECT_EQ(result.reason, c.reason) << c.name;
    EXPECT_FALSE(result.detail.empty()) << c.name;
    EXPECT_EQ(start.fs.files.count(kRuntime), 0u) << c.name;
    EXPECT_EQ(start.verifier.calls, 0) << c.name;
    const auto failed = start.log.Phase("failed");
    ASSERT_EQ(failed.size(), 1u) << c.name;
    EXPECT_EQ(failed[0]["reason"], c.reason) << c.name;
  }
}

TEST(RuntimeFetch, TheMissingInstallerIsNamedByItsPath) {
  Start start;
  start.runner.stages_file = false;
  start.runner.run.end = StageRun::End::kNotFound;
  const FetchResult result = FetchRuntime(start.Context());
  EXPECT_NE(result.detail.find("C:\\Games\\echovr\\bin\\win10\\install-nevr-runtime.exe"), std::string::npos) << result.detail;
}

TEST(RuntimeFetch, APlacementFailureStopsAndPlacesNothing) {
  {
    Start start;
    start.fs.move_refused = true;
    const FetchResult result = FetchRuntime(start.Context());
    EXPECT_EQ(result.action, FetchAction::kFailed);
    EXPECT_EQ(result.reason, "place_failed");
    EXPECT_EQ(result.os_error, kAccessDenied);
    EXPECT_EQ(start.fs.files.count(kRuntime), 0u);
  }
  {
    Start start;
    start.fs.failing_writes.insert(kState);
    const FetchResult result = FetchRuntime(start.Context());
    EXPECT_EQ(result.reason, "state_write_failed");
    EXPECT_EQ(start.fs.files.count(kRuntime), 0u);
  }
  {
    Start start;
    start.fs.lock_refused = true;
    const FetchResult result = FetchRuntime(start.Context());
    EXPECT_EQ(result.reason, "lock_timeout");
    EXPECT_EQ(start.fs.files.count(kRuntime), 0u);
  }
  {
    Start start;
    start.fs.mkdir_refused = true;
    const FetchResult result = FetchRuntime(start.Context());
    EXPECT_EQ(result.reason, "root_failed");
    EXPECT_TRUE(start.runner.requests.empty());
  }
}

TEST(RuntimeFetch, TheBaselineKeepsTheEarlierQuarantineDiscardsAndPlugins) {
  Start start;
  ExistingRoot(start.fs);
  start.fs.dirs.insert(kUpdate);
  start.fs.files[kState] = json{{"channel", "beta"},
                                {"owned", json::array({json{{"path", "nevr-runtime.dll"}, {"sha256", kOtherSha}},
                                                       json{{"path", "plugins/a.dll"}, {"sha256", kOtherSha}}})},
                                {"discards", json{{"6.0.0", 1}}},
                                {"quarantine", json::array({json{{"version", "6.1.0"}, {"runtime_sha256", kOtherSha}}})}}
                               .dump();
  ASSERT_EQ(FetchRuntime(start.Context()).action, FetchAction::kPlaced);
  const json state = json::parse(start.fs.files[kState]);
  EXPECT_EQ(state["channel"], "stable");
  ASSERT_EQ(state["owned"].size(), kOwnedWithPlugin);
  EXPECT_EQ(state["owned"][0]["sha256"], kSha);
  EXPECT_EQ(state["owned"][1]["path"], "plugins/a.dll");
  ASSERT_TRUE(state.contains("discards"));
  ASSERT_TRUE(state.contains("quarantine"));
  EXPECT_EQ(state["discards"]["6.0.0"], 1);
  EXPECT_EQ(state["quarantine"][0]["version"], "6.1.0");
}

TEST(RuntimeFetch, ADamagedStateIsRebuilt) {
  EXPECT_EQ(json::parse(nevr_update::BuildBaselineState(std::string("[1,"), "stable", kVersion, kSha))["owned"].size(), 1u);
  EXPECT_EQ(json::parse(nevr_update::BuildBaselineState(std::nullopt, "beta", kVersion, kSha))["channel"], "beta");
}

// ---- One start: the launch option ----------------------------------------------------------------------------------------

TEST(ChannelOptionApply, AValidValueWritesTheKeyAndThisStartFetchesFromIt) {
  Start start;
  ExistingRoot(start.fs);
  start.fs.files[kConfig] = "# mine\nversion: 1\nupdate:\n  enabled: true  # on\n  channel: stable\n";
  EXPECT_EQ(ApplyChannelOption(start.Context(), std::string(kOption) + "beta"), OptionAction::kApplied);
  EXPECT_EQ(start.fs.files[kConfig], "# mine\nversion: 1\nupdate:\n  enabled: true  # on\n  channel: beta\n");
  const auto record = start.log.Of("channel_option");
  ASSERT_EQ(record.size(), 1u);
  EXPECT_EQ(record[0]["outcome"], "applied");
  EXPECT_EQ(record[0]["old"], "stable");
  EXPECT_EQ(record[0]["old_source"], "config");
  EXPECT_EQ(record[0]["new"], "beta");
  ASSERT_EQ(FetchRuntime(start.Context()).action, FetchAction::kPlaced);
  EXPECT_EQ(start.runner.requests.at(0).channel, "beta");
  EXPECT_EQ(start.log.Phase("started").at(0)["channel_source"], "config");
}

TEST(ChannelOptionApply, AnAbsentRootGetsTheRootTheFileAndAFetchFromThatChannel) {
  // A reset, then a start with the option: the option makes the root for config.yaml, and the fetch that follows reports
  // the root as made by this start, once (#2979: it said existing, because the option had made it first).
  Start start;
  const FetchResult result = PrepareAtStart(start.Context(), std::string(kOption) + "beta");
  EXPECT_TRUE(start.fs.IsDirectory(kRoot));
  EXPECT_EQ(start.fs.files[kConfig], "update:\n  channel: beta\n");
  const auto record = start.log.Of("channel_option");
  ASSERT_EQ(record.size(), 1u);
  EXPECT_EQ(record[0]["old"], "stable");
  EXPECT_EQ(record[0]["old_source"], "default");
  EXPECT_EQ(record[0]["new"], "beta");
  const auto root = start.log.Of("root_ready");
  ASSERT_EQ(root.size(), 1u);
  EXPECT_EQ(root[0]["outcome"], "created");
  ASSERT_EQ(result.action, FetchAction::kPlaced) << result.reason;
  EXPECT_EQ(result.channel, "beta");
  EXPECT_EQ(result.channel_source, ChannelSource::kConfig);
  EXPECT_EQ(start.log.Phase("started").at(0)["channel"], "beta");
  EXPECT_EQ(start.log.Phase("started").at(0)["channel_source"], "config");
}

TEST(ChannelOptionApply, AnUnknownValueChangesNothingAndSaysWhatIsAccepted) {
  Start start;
  ExistingRoot(start.fs);
  const std::string before = "update:\n  channel: stable # mine\n";
  start.fs.files[kConfig] = before;
  EXPECT_EQ(ApplyChannelOption(start.Context(), std::string(kOption) + "nightly"), OptionAction::kRefused);
  EXPECT_EQ(start.fs.files[kConfig], before);
  EXPECT_EQ(start.fs.writes, 0);
  const auto record = start.log.Of("channel_option");
  ASSERT_EQ(record.size(), 1u);
  ASSERT_EQ(record[0]["outcome"], "refused");
  EXPECT_EQ(record[0]["value"], "\"nightly\"");
  EXPECT_EQ(record[0]["accepted"], "stable,beta");
}

TEST(ChannelOptionApply, AnUnknownValueOnAnAbsentRootMakesNothing) {
  Start start;
  EXPECT_EQ(ApplyChannelOption(start.Context(), std::string(kOption) + "nightly\"x"), OptionAction::kRefused);
  EXPECT_FALSE(start.fs.Exists(kNevrDir));
  EXPECT_EQ(start.fs.dirs_made, 0);
}

TEST(ChannelOptionApply, AMissingValueIsLoggedAndChangesNothing) {
  Start start;
  ExistingRoot(start.fs);
  EXPECT_EQ(ApplyChannelOption(start.Context(), "echovr.exe -set-nevr-release-channel"), OptionAction::kMissing);
  EXPECT_EQ(start.fs.writes, 0);
  ASSERT_EQ(start.log.Of("channel_option").size(), 1u);
  EXPECT_EQ(start.log.Of("channel_option")[0]["outcome"], "missing");
}

TEST(ChannelOptionApply, NoOptionReadsWritesAndLogsNothing) {
  Start start;
  EXPECT_EQ(ApplyChannelOption(start.Context(), "echovr.exe -windowed"), OptionAction::kAbsent);
  EXPECT_EQ(start.fs.writes, 0);
  EXPECT_EQ(start.fs.dirs_made, 0);
  EXPECT_TRUE(start.log.all.empty());
}

TEST(ChannelOptionApply, AConfigTheHostDoesNotEditIsLeftAsItIs) {
  Start start;
  ExistingRoot(start.fs);
  const std::string flow = "update: {channel: stable}\n";
  start.fs.files[kConfig] = flow;
  EXPECT_EQ(ApplyChannelOption(start.Context(), std::string(kOption) + "beta"), OptionAction::kRefused);
  EXPECT_EQ(start.fs.files[kConfig], flow);
  EXPECT_EQ(start.log.Of("channel_option").at(0)["reason"], "config_shape");
}

TEST(ChannelOptionApply, ADocumentTheReaderDoesNotFollowIsRefusedAndNotWritten) {
  for (const char* text : {"{version: 1}\n", "update:\n- a\n", "\"update\":\n  channel: stable\n",
                           "update:\n  \"channel\": stable\n", "version: 1\n---\nupdate:\n  channel: stable\n"}) {
    Start start;
    ExistingRoot(start.fs);
    start.fs.files[kConfig] = text;
    EXPECT_EQ(ApplyChannelOption(start.Context(), std::string(kOption) + "beta"), OptionAction::kRefused) << text;
    EXPECT_EQ(start.fs.files[kConfig], text) << "every byte is kept";
    EXPECT_EQ(start.fs.writes, 0) << text;
    const auto record = start.log.Of("channel_option");
    ASSERT_EQ(record.size(), 1u) << text;
    ASSERT_EQ(record[0]["outcome"], "refused") << text;
    EXPECT_EQ(record[0]["reason"], "config_shape");
  }
}

TEST(ChannelOptionApply, AFileThatCannotBeWrittenIsAFailure) {
  Start start;
  ExistingRoot(start.fs);
  start.fs.failing_writes.insert(kConfig);
  EXPECT_EQ(ApplyChannelOption(start.Context(), std::string(kOption) + "beta"), OptionAction::kFailed);
  EXPECT_EQ(start.log.Of("channel_option").at(0)["outcome"], "failed");
  EXPECT_EQ(start.log.Of("channel_option").at(0)["win32_error"], kAccessDenied);
}

}  // namespace

// ---- The core installer's verdict before it runs (#2967) ------------------------------------------------------------------

TEST(RuntimeFetch, ARefusedCoreInstallerIsNeverRunAndTheFetchFailsCliRefused) {
  Start start;
  start.runner.tool = ToolCheck{ToolCheck::State::kRefused, "refused", "not signed", "C:\\g\\install-nevr-runtime.exe"};
  const FetchResult result = FetchRuntime(start.Context());
  EXPECT_EQ(result.action, FetchAction::kFailed);
  EXPECT_EQ(result.reason, "cli_refused");
  EXPECT_NE(result.detail.find("not signed"), std::string::npos) << result.detail;
  EXPECT_TRUE(start.runner.requests.empty()) << "a refused core installer is never started";
  const auto checked = start.log.Phase("tool_verified");
  ASSERT_EQ(checked.size(), 1u);
  EXPECT_EQ(checked[0]["ok"], false);
  EXPECT_EQ(checked[0]["reason"], "not signed");
  ASSERT_EQ(start.log.Phase("failed").size(), 1u);
  EXPECT_EQ(start.log.Phase("failed")[0]["reason"], "cli_refused");
}

TEST(RuntimeFetch, AnUnsignedCoreInstallerADevBuildAllowsRunsAndSaysSo) {
  Start start;
  start.runner.tool = ToolCheck{ToolCheck::State::kAllowed, "unsigned_allowed", "not signed", "C:\\g\\install-nevr-runtime.exe"};
  ASSERT_EQ(FetchRuntime(start.Context()).action, FetchAction::kPlaced);
  EXPECT_EQ(start.runner.tool_checks, 1);
  EXPECT_EQ(start.runner.requests.size(), 1u);
  const auto checked = start.log.Phase("tool_verified");
  ASSERT_EQ(checked.size(), 1u);
  EXPECT_EQ(checked[0]["ok"], true);
  EXPECT_EQ(checked[0]["verify"], "unsigned_allowed");
}

TEST(RuntimeFetch, AnAbsentCoreInstallerIsNotCheckedAndFailsCliMissing) {
  Start start;
  start.runner.tool = ToolCheck{};
  start.runner.stages_file = false;
  start.runner.run.end = StageRun::End::kNotFound;
  const FetchResult result = FetchRuntime(start.Context());
  EXPECT_EQ(result.reason, "cli_missing");
  EXPECT_TRUE(start.log.Phase("tool_verified").empty());
}

// ---- What the start does with the fetch's result (LoadAtStart; ADR 0012) --------------------------------------------------

TEST(AfterFetchDecision, ARefusedFetchedFileStopsAsARefusalAndIsNeverLoaded) {
  Start start;
  start.verifier.verdict = {false, "unsigned"};
  const FetchResult fetched = FetchRuntime(start.Context());
  ASSERT_EQ(fetched.action, FetchAction::kRefused);
  EXPECT_EQ(DecideAfterFetch(fetched), AfterFetch::kStopFetchedRefused);
}

TEST(AfterFetchDecision, AFailedFetchStopsAsAFetchFailure) {
  Start start;
  start.runner.run.exit_code = kCliFailedExit;
  const FetchResult fetched = FetchRuntime(start.Context());
  ASSERT_EQ(fetched.action, FetchAction::kFailed);
  EXPECT_EQ(DecideAfterFetch(fetched), AfterFetch::kStopFetchFailed);
}

TEST(AfterFetchDecision, APlacedOrSkippedOrUnneededFetchGoesOnToTheLoad) {
  for (const FetchAction action : {FetchAction::kNotNeeded, FetchAction::kSkipped, FetchAction::kPlaced}) {
    FetchResult fetched;
    fetched.action = action;
    EXPECT_EQ(DecideAfterFetch(fetched), AfterFetch::kLoad) << static_cast<int>(action);
  }
}

TEST(AfterFetchDecision, OnlyAFailureOrARefusalStops) {
  FetchResult failed;
  failed.action = FetchAction::kFailed;
  FetchResult refused;
  refused.action = FetchAction::kRefused;
  EXPECT_NE(DecideAfterFetch(failed), AfterFetch::kLoad);
  EXPECT_NE(DecideAfterFetch(refused), AfterFetch::kLoad);
  EXPECT_NE(DecideAfterFetch(failed), DecideAfterFetch(refused)) << "a refusal is told apart from a failure";
}
