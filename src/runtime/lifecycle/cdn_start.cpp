#include "runtime/lifecycle/cdn_start.h"

#include <winsock2.h>  // before windows.h: core/logging.h pulls it in
#include <windows.h>

#include <atomic>
#include <exception>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "cdn/cdn_config.h"
#include "cdn/cdn_demand.h"
#include "cdn/cdn_manifest.h"
#include "cdn/cdn_service.h"
#include "cdn/env_windows.h"
#include "core/logging.h"
#include "core/nevr_root.h"
#include "core/resource_shadow.h"
#include "core/update/engine_start.h"
#include "core/update/fs.h"
#include "core/update/names.h"
#include "runtime/content/cargo_pin.h"
#include "runtime/content/cdn_scripts_install.h"
#include "runtime/ext/plugin_trust.h"
#include "runtime/content/content_pack.h"
#include "runtime/lifecycle/cdn_start_rules.h"
#include "runtime/lifecycle/update_fs_win32.h"
#include "runtime/lifecycle/service_config.h"
#include "runtime/lifecycle/update_worker.h"
#include "runtime/patch/plugin_assets.h"

// The announcer callouts' seam, defined in src/runtime/combat/bindings/announcer_callouts.cpp (a binding is its .cpp and its .cmake
// fragment, no header: cmake/NevrRuntimeBindings.cmake). A declaration that drifts from the definition does not link, because the
// parameter types are in the mangled name.
namespace nevr_combat::binding_announcer_callouts {
void OnPublished(const nevr_shadow::Shadow* shadow, const std::vector<std::string>& labels, bool boot);
}  // namespace nevr_combat::binding_announcer_callouts

namespace nevr_cdn_start {

namespace {

// The CDN's folder under the cache: <nevr root>\cache\cdn.
constexpr const char* kCdnCacheName = "cdn";

// Where the game looks for the script DLLs a CScriptResource record names: `<exe dir>\scripts\`, with the trailing separator, in UTF-8,
// the spelling WindowsEnv::OpenBlob converts back (env_windows.cpp), so a game folder with a non-ASCII character is found; the exe path is
// read wide, as map_channel.cpp's ExeDir and map_scripts_install.cpp's SetPolicy read it. Empty when the exe's path cannot be read, in
// which case the CDN's script gate is not applied (cdn_run.h).
std::string GameScriptDir() {
  constexpr DWORD kPathChars = MAX_PATH * 2;
  wchar_t exe[kPathChars];
  const DWORD n = GetModuleFileNameW(nullptr, exe, kPathChars);
  if (n == 0 || n >= kPathChars) return std::string();
  const std::wstring path(exe, n);
  const std::size_t cut = path.find_last_of(L"\\/");
  if (cut == std::wstring::npos) return std::string();
  const std::string dir = nevr_content::Narrow(path.substr(0, cut));
  if (dir.empty()) return std::string();
  return dir + "\\scripts\\";
}

// Written once per published set, read from any thread. Sets are never freed, so a reader may keep the pointer.
std::atomic<const nevr_cdn::Mounted*> g_published{nullptr};

// True on the thread that runs the boot mount (Start sets it for the synchronous part): the sets published there are the ones
// built from the store before the game reads its resources; the fetch thread's are later.
thread_local bool t_boot_mount = false;

// Once true, a fetch-thread set has been held back this run (logged once).
std::atomic<bool> g_fetchSetHeldSaid{false};

// A set with no shadow (nothing mounted) leaves the earlier one in place for the read hook.
//
// Only the boot mount's set reaches the read hook on the client. A set the fetch thread builds is stored (the next start's boot mount
// serves it) and never swapped in under a running game: a swap that lands while the engine is loading a level (the 2026-12-03 21:16 UTC
// run published at `LEVELLOAD mnu_master` and the game never logged again; every run that published before or after the load booted)
// hands one load two sets, and the client hung at boot. The fetch's delta shows at the next launch, as a boot-only label's already does.
void PublishSet(const nevr_cdn::Mounted* set) {
  if (!t_boot_mount) {
    if (set != nullptr && set->shadow != nullptr && !g_fetchSetHeldSaid.exchange(true)) {
      Log(EchoVR::LogLevel::Info,
          "[NEVR.CDN] cdn_publish result=held source=fetch labels=%zu consequence=\"the fetched objects are stored and served from the "
          "next launch; this run keeps the boot set, so no level load ever reads from two sets\"",
          set->labels.size());
    }
    return;
  }
  g_published.store(set, std::memory_order_release);
  if (set != nullptr && set->shadow != nullptr) nevr::assets::PublishCdnShadow(set->shadow.get());
  // The EchoCombat announcer callouts need the sound bank record in the boot set (bindings/announcer_callouts.cpp, OnPublished).
  if (set != nullptr) nevr_combat::binding_announcer_callouts::OnPublished(set->shadow.get(), set->labels, t_boot_mount);
}

// A server's set (its boot set, PLAN-v7 5.4 "Server", and each session's demand set, PLAN-v5 R6-a-2b): kept for the read hook, which serves
// it, and never fed to the announcer (bindings/announcer_callouts.cpp). Sets are not freed: the read hook keeps the shadow for the life of the process,
// so the set is leaked on purpose, once per publish.
void KeepServerSet(const nevr_cdn::Mounted* kept) {
  g_published.store(kept, std::memory_order_release);
  nevr::assets::PublishCdnShadow(kept->shadow.get());
}

void PublishServerSet(std::unique_ptr<nevr_cdn::Mounted> set) {
  if (!HoldsShadow(set.get())) return;
  KeepServerSet(set.release());
}

// nevr_cdn::StartServer's publisher: the boot set, which the core publishes only when it has a shadow.
void PublishServerBootSet(const nevr_cdn::Mounted* set) {
  if (HoldsShadow(set)) KeepServerSet(set);
}

// One Env for the process lifetime (the fetch thread and the published sets outlive every caller) is what the client's start, the server's
// start and a session's demand resolve share. The Env keeps one connection open between GETs (env_windows.h), and a mutex lets one GET run
// at a time: a caller that waits for the mutex does not poll its keep_going while it waits.
nevr_cdn::WindowsEnv& ProcessEnv() {
  static nevr_cdn::WindowsEnv env;
  return env;
}

// The self-update trial (PLAN-v7 5.4 "The self-update trial", G9): update\pending.json names a release, and this start is the last try of it.
// The first try still fetches before boot; the last one never waits, so a player who closed the first start during its wait cannot lose
// the release by closing the second. A pending file that exists and cannot be read or parsed is taken as the trial, with the reason
// logged. The runtime is hashed only once the file parses. No lock: the only runtime writer of pending.json runs 10 s after the first frame.
bool LastUpdateTrialThisStart(const std::string& root) {
  const std::string path = nevr_root::Join(nevr_root::Join(root, nevr_update_names::kUpdateDir), nevr_update_names::kPendingJson);
  std::string text;
  const nevr_update::ReadResult read = nevr_update::Win32UpdateFs().ReadSmallFile(path, &text);
  const TrialDecision decision = DecideLastUpdateTrial(read, text, [](std::string* sha256) {
    std::string version;
    std::string error;
    return nevr_update::ReadRunningRuntime(&version, sha256, &error);
  });
  if (decision.cause != nullptr) {
    Log(EchoVR::LogLevel::Info,
        "[NEVR.CDN] cdn_start role=client fetch=none reason=update_pending_unreadable cause=%s consequence=\"this start makes no boot fetch: "
        "the pending self-update is taken as its trial\"",
        decision.cause);
  }
  return decision.trial;
}

// The CDN's settings for this process, whatever its role: config.yaml's `assets.*` keys, read by the one reader the Quest uses
// (cdn/cdn_config.h). With none of them in the file the settings are the code's defaults. A wrong key is a Warning that names the key, and
// its default stays. Start and StartServer are noexcept and ResolveDemandForSession (which also reads these settings) is not, but a
// config problem must end none of them: the reader's exception is caught by type here and the run goes on on the defaults.
nevr_cdn::Settings ReadProcessSettings() {
  nevr_cdn::Settings settings;
  try {
    nevr_cdn::ConfigRead read = nevr_cdn::ReadSettings(NevrCfgLoadedConfig());
    for (const std::string& warning : read.warnings) Log(EchoVR::LogLevel::Warning, "[NEVR.CONFIG] cdn %s", warning.c_str());
    settings = std::move(read.settings);
  } catch (const std::exception&) {
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.CONFIG] cdn config read failed reason=exception consequence=\"the CDN uses its default settings this run\"");
  }
  return settings;
}

// The file is read once per process, by the first caller: the client's Start, the server's StartServer, and each session's demand resolve on
// a server all take the same settings, and a rejected key is one Warning per run, not one per session. Only the label defaults differ by
// role (the server's own, kServerLabelDefaults), which `assets.labels` changes for either.
const nevr_cdn::Settings& ProcessSettings() {
  static const nevr_cdn::Settings settings = ReadProcessSettings();
  return settings;
}

}  // namespace

bool Start() noexcept {
  const std::string root = nevr_root::RootA();
  if (root.empty()) {
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.CDN] cdn_start result=off reason=no_nevr_root consequence=\"no CDN asset is served this run\"");
    return false;
  }
  const std::string dir = nevr_root::Join(nevr_root::CacheDir(root), kCdnCacheName);
  const nevr_cdn::Settings& settings = ProcessSettings();
  nevr_cdn::RunConfig config = nevr_cdn::MakeRunConfig(settings, dir, nevr_cdn::kWindowsX64);
  // The script gate (cdn_script_gate.h) reads the game's script folder, and the registrar claims each label's `scripts` copies before it
  // (cdn_scripts_install.h, PLAN-v5 R10b). Both are set here: the boot mount and the fetch both run the gate.
  config.script_dir = GameScriptDir();
  config.registrar = nevr_cdn_scripts::PcRegistrar(dir, nevr_plugin_trust::ActiveMode() == nevr_plugin_trust::Mode::SignedOnly);
  // The boot-state writes (the refetch marker and the boot-fetch stamp, both beside the saved manifest, PLAN-v7 5.4) are the client's, and the
  // self-update trial (PLAN-v7 G9) decides whether this start waits for the boot fetch. Both are set here, and only the client's start sets them.
  config.boot_state = true;
  config.last_update_trial = LastUpdateTrialThisStart(root);
  nevr_cdn::WindowsEnv& env = ProcessEnv();
  // The client's cargo feed (PLAN-v7 5.5 "Feed", R11), bound after config's boot_state is set; the server's half is not here.
  nevr_cargo_pin::BindFeed(config, &env);
  // The boot mount publishes on this thread inside Start; the fetch thread it spawns is another thread.
  t_boot_mount = true;
  const bool started = nevr_cdn::Start(&env, config, &PublishSet);
  t_boot_mount = false;
  return started;
}

bool StartServer() noexcept {
  const std::string root = nevr_root::RootA();
  // With no root there is no cache and no CDN start; the server's feed is still told it holds nothing, so it writes kCargoPinNone and a
  // client with a set leaves its combat sessions, as the Warning says (BindServerWithoutSet, #2791).
  if (root.empty()) {
    nevr_cargo_pin::BindServerWithoutSet(&ProcessEnv());
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.CDN] cdn_start role=server result=off reason=no_nevr_root consequence=\"this server holds no EchoCombat set this run: it states "
        "no EchoCombat, and every client with one leaves its combat sessions\"");
    return false;
  }
  const std::string dir = nevr_root::Join(nevr_root::CacheDir(root), kCdnCacheName);
  const nevr_cdn::Settings& settings = ProcessSettings();
  nevr_cdn::RunConfig config = nevr_cdn::MakeRunConfig(settings, dir, nevr_cdn::kWindowsX64);
  // The boot half mounts the pin label, whose script records the gate checks (cdn_script_gate.h), so the server sets the script folder and the
  // registrar as the client does (PLAN-v5 R10b); the boot-state files and the self-update trial are the client's, and the core leaves them off.
  config.script_dir = GameScriptDir();
  config.registrar = nevr_cdn_scripts::PcRegistrar(dir, nevr_plugin_trust::ActiveMode() == nevr_plugin_trust::Mode::SignedOnly);
  nevr_cdn::WindowsEnv& env = ProcessEnv();
  nevr_cargo_pin::BindServerFeed(config, &env);
  return nevr_cdn::StartServer(&env, config, &PublishServerBootSet);
}

const nevr_cdn::Mounted* Published() noexcept { return g_published.load(std::memory_order_acquire); }

SessionDemandOutcome ResolveDemandForSession(std::uint64_t level, std::string_view game_type, const std::function<bool()>& keep_going) {
  SessionDemandOutcome out;
  const std::string root = nevr_root::RootA();
  if (root.empty()) {
    out.reason = "no_nevr_root";
    return out;
  }
  const std::string dir = nevr_root::Join(nevr_root::CacheDir(root), kCdnCacheName);
  const nevr_cdn::Settings& settings = ProcessSettings();
  nevr_cdn::RunConfig config = nevr_cdn::MakeRunConfig(settings, dir, nevr_cdn::kWindowsX64);
  config.policy.role = nevr_cdn::Role::kServer;
  config.script_dir = GameScriptDir();
  // The registrar the boot paths set (#2807): a demand-resolved session's scripts are claimed by the same copy rule, not refused for lack of one.
  config.registrar = nevr_cdn_scripts::PcRegistrar(dir, nevr_plugin_trust::ActiveMode() == nevr_plugin_trust::Mode::SignedOnly);
  // The demand resolve does not apply boot_only: a session's set is the manifest's of its own fetch, whatever the boot set (StartServer) held.
  // The server serves the set this resolve publishes, so its cargo pin follows that set (BindServerDemand, #2792).
  config.boot_only.clear();
  nevr_cargo_pin::BindServerDemand(config);
  // The manifest's v2 to v1 fallback on a 404 is the client's too: a decision, two-way door (PLAN-v5 R6-a-2b 3.6). The demand takes it from
  // its own one manifest request (ResolveSessionDemand), so the session waits one bound for the manifest, not two.
  nevr_cdn::WindowsEnv& env = ProcessEnv();
  const nevr_cdn::DemandInput input{level, std::string(game_type)};
  const nevr_cdn::DemandResult result =
      nevr_cdn::ResolveSessionDemand(env, config, input, nullptr, PublishServerSet, keep_going);
  out.ok = result.ok;
  if (!result.ok) out.reason = result.reason;
  return out;
}

}  // namespace nevr_cdn_start
