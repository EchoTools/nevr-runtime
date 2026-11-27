// The real `Steps` of the constructor sequence (ctor_sequence.h): each step bound to the library that
// does the work. Built with exceptions; it never includes callback_thunk.h (the hook translation units
// are dlopen_hook.cpp, social_shim.cpp, entry.cpp and the library packages' own).
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <exception>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include "activation.h"
#include "quest/integration/peer_timeout_log.h"
#include "credits_text.h"
#include "hook_log.h"
#include "hook_report.h"
#include "irradiance_default.h"
#include "path_rewrite_hook.h"
#if defined(NEVR_QUEST_PERF_PROBE)
#include "perf_probe_hook.h"
#endif
// #2875 observe build only (observe_sampler.h): the sampler's install and the variant it gates on.
#if defined(NEVR_QUEST_OBSERVE)
#include "quest/combat/combat_active.h"
#include "quest/sentinel/observe_sampler.h"
// #2875 seam B2 (observe_weapon_poller.h): the fire counters, installed beside the sampler, for the same variant gate.
#include "quest/sentinel/observe_weapon_poller.h"
#endif
#include "sentinel.h"
#include "sentinel_log.h"
#include "splash_skip_hook.h"
#include "ui_texture_mips.h"

#include "core/map_session_pin.h"
#include "quest/diag/hwdump_run.h"
#include "quest/auth/quest_token_auth.h"
#include "quest/cdn/cdn_worker.h"
#include "quest/cdn/map_service.h"
#include "quest/integration/bridge_uri.h"
#include "quest/integration/ctor_sequence.h"
#include "quest/integration/dlopen_hook.h"
#include "quest/integration/entry_hooks.h"
#include "quest/integration/crash_send_step.h"
#include "quest/integration/headset_identity_step.h"
#include "quest/integration/drop_report.h"
#include "quest/integration/identity_source.h"
#include "quest/integration/libr15_attach_step.h"
#include "quest/integration/post_load.h"
#include "quest/integration/hook_registry_check.h"
#include "quest/integration/self_check_wiring.h"
#include "quest/integration/stage_log.h"
#include "quest/integration/social_shim.h"
#include "quest/invite/invite_run.h"
#include "quest/login/login_hook.h"
#include "quest/net/curl_ws_connector.h"
#include "quest/net/session_bridge.h"
#include "quest/plugin/plugin_plan.h"
#include "quest/plugin/plugin_runtime.h"
#include "quest/redirect/hook_adapter.h"
#include "quest/social/lobby_full_hooks.h"
#include "quest/social/menu_version_label.h"
#include "quest/social/social_facade.h"
#include "quest/social/social_frames.h"
#include "runtime/compat/friend_request_check.h"
#include "runtime/compat/party_leave_check.h"
#include "runtime/compat/party_share_check.h"
#include "runtime/compat/self_check.h"
#include "runtime/compat/status_redirect_check.h"
#include "runtime/compat/social_level.h"
#include "runtime/compat/social_party.h"
#include "runtime/lifecycle/stable_string_pool.h"

#ifndef NEVR_QUEST_PROJECT_VERSION
#define NEVR_QUEST_PROJECT_VERSION "unknown"
#endif
#ifndef NEVR_QUEST_GIT_COMMIT
#define NEVR_QUEST_GIT_COMMIT "unknown"
#endif
#ifndef NEVR_QUEST_GIT_DESCRIBE
#define NEVR_QUEST_GIT_DESCRIBE "unknown"
#endif
#ifndef NEVR_QUEST_BUILD_TYPE
#define NEVR_QUEST_BUILD_TYPE "unknown"
#endif

namespace nevr_quest::integration {

// --- what the shim hands over (entry_hooks.h) -----------------------------------------------------

namespace {

constexpr char kShimVersionUnknown[] = "unknown";

// Both are set once by the runtime's initialize, before the sequence runs, and read by the sequence's steps and the post-load
// actions. A constant-initialized atomic has no dynamic initializer (tools/check_quest_static_init.sh).
std::atomic<const char*> g_shimVersion{nullptr};
std::atomic<bool> g_shimOwnsCrashFirst{false};

}  // namespace

void SetShimVersion(const char* version) noexcept {
  g_shimVersion.store(version != nullptr && version[0] != '\0' ? version : nullptr, std::memory_order_release);
}

const char* ShimVersion() noexcept {
  const char* const version = g_shimVersion.load(std::memory_order_acquire);
  return version != nullptr ? version : kShimVersionUnknown;
}

void SetShimOwnsCrashFirst(bool owns) noexcept { g_shimOwnsCrashFirst.store(owns, std::memory_order_release); }

namespace {

// Process-lifetime state. Leaked on purpose: the sentinel is a DT_NEEDED dependency of the game and is
// never unloaded, and the hooks, the reporter and the transports' threads outlive any static destructor.
struct Runtime {
  std::atomic<nevr::quest_auth::QuestTokenAuth*> auth{nullptr};
  std::thread authThread;
  std::mutex pollMutex;                 // guards stopPoll; the auth thread waits on pollCv between polls
  std::condition_variable pollCv;
  bool stopPoll = false;
  std::unique_ptr<quest_net::CurlWsConnector> connector;
  std::atomic<quest_net::SessionBridge*> bridge{nullptr};
  // The router's login gate, kept current by the token-auth poll (TokenIdentitySource::GateFor); the router
  // reads it with its lock held, so it is a plain atomic. Awaiting until the first poll says otherwise.
  std::atomic<int> loginGate{static_cast<int>(nevr_session_router::LoginGate::Awaiting)};
  std::atomic<unsigned> bridgePort{0};
  std::string loopbackUri;  // "ws://127.0.0.2:<port>/<token>/"; written once before the redirect is installed
  std::unique_ptr<TokenIdentitySource> identity;
  bool socialWanted = false;
  std::atomic<int> socialLevel{0};  // nevr_social_party::kSocialLevel once the facade is installed
};

Runtime& R() {
  static Runtime* const runtime = new Runtime();
  return *runtime;
}

// --- logging -------------------------------------------------------------------------------------

nevr_quest::LogLevel MapRouter(nevr_session_router::LogLevel level) {
  switch (level) {
    case nevr_session_router::LogLevel::Warning: return nevr_quest::LogLevel::kWarn;
    case nevr_session_router::LogLevel::Error: return nevr_quest::LogLevel::kError;
    case nevr_session_router::LogLevel::Debug:
    case nevr_session_router::LogLevel::Info: break;
  }
  return nevr_quest::LogLevel::kInfo;
}

nevr_quest::LogLevel MapAuth(nevr::auth::LogLevel level) {
  switch (level) {
    case nevr::auth::LogLevel::Warning: return nevr_quest::LogLevel::kWarn;
    case nevr::auth::LogLevel::Error: return nevr_quest::LogLevel::kError;
    case nevr::auth::LogLevel::Debug:
    case nevr::auth::LogLevel::Info: break;
  }
  return nevr_quest::LogLevel::kInfo;
}

// --- token auth ----------------------------------------------------------------------------------

nevr::quest_auth::Snapshot AuthSnapshot() {
  nevr::quest_auth::Snapshot snap;
  nevr::quest_auth::QuestTokenAuth* const auth = R().auth.load(std::memory_order_acquire);
  if (auth == nullptr) {
    if (R().identity && R().identity->Terminal()) snap.readiness = nevr::quest_auth::Readiness::Failed;
    return snap;
  }
  snap = auth->Get();
  snap.access_token = auth->Token();  // empty once the access token is past its expiry
  return snap;
}

void PublishTokenAuthState(const nevr::quest_auth::Snapshot& snap) {
  Runtime& rt = R();
  if (rt.identity) rt.identity->Observe(snap);
  const int gate = static_cast<int>(TokenIdentitySource::GateFor(snap));
  if (rt.loginGate.exchange(gate) != gate) {
    if (quest_net::SessionBridge* const bridge = rt.bridge.load(std::memory_order_acquire)) bridge->ReevaluateLoginGate();
  }
}

// Logs the token session's readiness whenever it changes (stage line `token_auth_state`), until shutdown.
// This is the thread that outlives Start(); it waits on a condition variable, so ShutdownIntegration
// wakes and joins it.
void PollTokenAuthState() {
  Runtime& rt = R();
  int last = -1;
  int lastHold = -1;
  std::uint64_t lastDropped = 0, lastUnmatched = 0;
  for (;;) {
    const nevr::quest_auth::Snapshot snap = AuthSnapshot();
    // The login prerequisites' Ready() flag (#240) follows every observed state, including an access
    // token that ran out without a readiness change.
    PublishTokenAuthState(snap);
    // The held login connection opens when the account appears and closes when it will not (router gate).
    // One structured line each time the router has dropped more Unrequires (a drop is deliberate; see drop_report.h).
    if (quest_net::SessionBridge* const reporting = rt.bridge.load(std::memory_order_acquire)) {
      std::uint64_t delta = 0, unmatchedDelta = 0;
      const bool dropped = DropsChanged(reporting->DroppedUnrequires(), &lastDropped, &delta);
      const bool unmatched = DropsChanged(reporting->UnmatchedEmbeddedUnrequires(), &lastUnmatched, &unmatchedDelta);
      if (dropped || unmatched) {
        sentinel::LogFields(sentinel::LogLevel::kWarn, "router_unrequire_dropped",
                            {{"total", static_cast<long long>(lastDropped)},
                             {"since_last", static_cast<long long>(delta)},
                             {"unmatched_embedded_total", static_cast<long long>(lastUnmatched)},
                             {"unmatched_embedded_since_last", static_cast<long long>(unmatchedDelta)}});
      }
    }
    if (static_cast<int>(snap.readiness) != last) {
      last = static_cast<int>(snap.readiness);
      const bool bad = snap.readiness == nevr::quest_auth::Readiness::Failed ||
                       snap.readiness == nevr::quest_auth::Readiness::Expired;
      sentinel::LogFields(bad ? sentinel::LogLevel::kWarn : sentinel::LogLevel::kInfo, "token_auth_state",
                          {{"status", nevr::quest_auth::ReadinessName(snap.readiness)}});
    }
    // The login answers' hold (#581), one line each time it changes and on the first poll: "held" while token auth
    // has a token coming without the player, "answered" otherwise (the game then gets its answers and, with the
    // identity not ready, fails the login on its own path, the screen the sign-in code is written onto).
    TokenIdentitySource::ReportHold(TokenIdentitySource::HoldsFor(snap), nevr::quest_auth::ReadinessName(snap.readiness),
                                    &lastHold);
    nevr_self_check::Flush();  // probes and queued results, every poll (cheap: nothing is sent before LoginSuccess)
    std::unique_lock<std::mutex> lock(rt.pollMutex);
    if (rt.pollCv.wait_for(lock, std::chrono::seconds(2), [&rt] { return rt.stopPoll; })) return;
  }
}

// --- bridge --------------------------------------------------------------------------------------

void ObserveForSelfChecks(bool serverToGame, const std::uint8_t* data, std::size_t len);  // below

bool SendSocialFrame(const std::string& frame) {
  quest_net::SessionBridge* const bridge = R().bridge.load(std::memory_order_acquire);
  const bool sent = bridge != nullptr && bridge->SendToLogin(frame);
  if (sent) {
    // A request the facade sent is not shown to the frame tap; the party_data_share check pairs its answer with it.
    ObserveForSelfChecks(false, reinterpret_cast<const std::uint8_t*>(frame.data()), frame.size());
  }
  return sent;
}

std::uint64_t SteadySeconds() {
  return static_cast<std::uint64_t>(
      std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
}

// The shared redirect policy answers the bare "ws://127.0.0.1:<port>" for a redirected game URL, which the
// game cannot reach (libr15 dials a non-loopback interface for 127.0.0.1) and which has no access token. The pool receives the tokened URI instead (docs/adr/0003,
// "Integration"). Only the exact bare value is replaced; anything else is interned as it is.
nevr::lifecycle::InternResult InternBridgeAware(std::string_view value) {
  Runtime& rt = R();
  const unsigned port = rt.bridgePort.load(std::memory_order_acquire);
  return nevr::lifecycle::InternStableCStr(ReplaceBareBridgeUri(value, port, rt.loopbackUri));
}

nevr_quest::redirect::BridgeState BridgeProbe() {
  const unsigned port = R().bridgePort.load(std::memory_order_acquire);
  return {port != 0, port};
}

// --- invite codes (#966, docs/adr/0017) ----------------------------------------------------------

// The invite service's lines go to the disk log with every other sentinel line, at the level the service gave them.
void InviteLog(nevr_invite::LogLevel level, const std::string& line) {
  nevr_quest::LogLevel mapped = nevr_quest::LogLevel::kInfo;
  if (level == nevr_invite::LogLevel::Warning) mapped = nevr_quest::LogLevel::kWarn;
  if (level == nevr_invite::LogLevel::Error) mapped = nevr_quest::LogLevel::kError;
  try {
    sentinel::Emit(mapped, line);
  } catch (const std::exception&) {
    sentinel::EmitFixed(nevr_quest::LogLevel::kError, "invite log line could not be written");
  }
}

// The Quest token, read at each request: "" until the token auth session exists, and after it is torn down.
std::string InviteToken() {
  nevr::quest_auth::QuestTokenAuth* const auth = R().auth.load(std::memory_order_acquire);
  return auth != nullptr ? auth->Token() : std::string();
}

// Starts the invite service with the token auth it reads its token from. Its requests wait for the session (reason=no_token)
// rather than the sentinel waiting for them.
void StartInviteService(const nevr_quest::ResolvedConfig& cfg) {
  nevr_quest_invite::RunInputs inputs;
  inputs.http_uri = cfg.httpUri.text;
  inputs.invite_codes = cfg.effective.inviteCodes ? nevr_invite::Switch::On : nevr_invite::Switch::Off;
  inputs.token = &InviteToken;
  inputs.log = &InviteLog;
  nevr_quest_invite::Start(std::move(inputs));
}

// --- post-load actions ---------------------------------------------------------------------------

nevr_quest_login::BuildInfo ThisBuild() {
  nevr_quest_login::BuildInfo build;
  build.project_version = NEVR_QUEST_PROJECT_VERSION;
  // nevr_identity.host_version is the shim's NEVR-BUILD version, which the shim hands over at initialize (ShimVersion). The shim
  // and this library are two builds, so the project version above is not the host's.
  build.host_version = ShimVersion();
  build.git_commit = NEVR_QUEST_GIT_COMMIT;
  build.git_describe = NEVR_QUEST_GIT_DESCRIBE;
  build.build_type = NEVR_QUEST_BUILD_TYPE;
  build.plugin_report = [] { return nevr_quest::plugin::LoginReport(); };
  // The session map pins (ADR 0048 decision 9): empty until a channel mounts or stages a map, so a run with no maps sends today's login.
  build.map_report = [] { return nevr_map_session_pin::LoginEntries(); };
  return build;
}

// The login library's own records, plus the stage line `login_rewritten` for each login it handled.
void LoginLog(nevr_quest_login::Level level, const char* event, const nevr_quest_login::LogKv* fields, std::size_t count) {
  nevr_quest_login::SentinelLog(level, event, fields, count);
  if (std::strcmp(event, "quest_login") != 0) return;
  const char* outcome = "unknown";
  for (std::size_t i = 0; i < count; ++i) {
    if (std::strcmp(fields[i].key, "outcome") == 0 && fields[i].text != nullptr) outcome = fields[i].text;
  }
  const bool ok = std::strcmp(outcome, nevr_quest_login::OutcomeName(nevr_quest_login::Outcome::Rewritten)) == 0;
  sentinel::LogFields(ok ? sentinel::LogLevel::kInfo : sentinel::LogLevel::kWarn, "login_rewritten",
                      {{"status", ok ? "ok" : "failed"}, {"class", outcome}});
}

// A stage line for a post-load install once it is settled (a retry is not a result).
ActionResult Staged(const char* stage, ActionResult result) {
  if (result.settle != Settle::kRetryLater) {
    const bool ok = result.settle == Settle::kDone;
    sentinel::LogFields(ok ? sentinel::LogLevel::kInfo : sentinel::LogLevel::kError, stage,
                        {{"status", ok ? "ok" : "failed"}, {"class", result.status}});
  }
  return result;
}

ActionResult LoginAction() noexcept {
  try {
    static const nevr_quest_login::BuildInfo build = ThisBuild();
    switch (nevr_quest_login::TryInstallLoginHook(R().identity.get(), build, &LoginLog)) {
      case nevr_quest_login::InstallState::Installed: return Staged("login_hook_installed", {Settle::kDone, "installed"});
      case nevr_quest_login::InstallState::AlreadyInstalled:
        return Staged("login_hook_installed", {Settle::kDone, "already_installed"});
      case nevr_quest_login::InstallState::ModuleNotLoaded: return {Settle::kRetryLater, "module_not_loaded"};
      case nevr_quest_login::InstallState::BuildMismatch:
        return Staged("login_hook_installed", {Settle::kGiveUp, "build_mismatch"});
      case nevr_quest_login::InstallState::SlotInvalid: return Staged("login_hook_installed", {Settle::kGiveUp, "slot_invalid"});
      case nevr_quest_login::InstallState::SymbolMissing:
        return Staged("login_hook_installed", {Settle::kGiveUp, "symbol_missing"});
      case nevr_quest_login::InstallState::HookFailed: return Staged("login_hook_installed", {Settle::kGiveUp, "hook_failed"});
    }
    return Staged("login_hook_installed", {Settle::kGiveUp, "unknown_state"});
  } catch (const std::exception&) {
    return Staged("login_hook_installed", {Settle::kGiveUp, "exception"});
  }
}

void SelfCheckLog(const nevr_self_check::LogRecord& record) {
  sentinel::LogFields(sentinel::LogLevel::kInfo, "self_check",
                      {{"check", record.name.c_str()}, {"pass", record.pass ? 1 : 0},
                       {"expected", record.expected.c_str()}, {"observed", record.observed.c_str()}});
}

// Self-check "party_data_share" (#398): hands each message of a frame to the check, which pairs the service's
// answers (server to game) with the requests that were sent (game to server, and the facade's own through
// SendSocialFrame, which the frame tap does not show). Runs on the thread that carries the frame: the frame
// tap's (the router's) for the tap, the facade's caller for a request. It reads a frame's bytes and calls no game
// code; it is not reached from the redirector's hooked call.
void ObserveForSelfChecks(bool serverToGame, const std::uint8_t* data, std::size_t len) {
  if (!nevr_self_check::Enabled()) return;
  const std::string frame(reinterpret_cast<const char*>(data), len);  // ReadMessage takes a std::string
  std::size_t offset = 0;
  for (;;) {
    nevr_evr_codec::Message message;
    if (nevr_evr_codec::ReadMessage(frame, offset, &message) != nevr_evr_codec::ReadStatus::Ok) return;
    if (serverToGame) {
      nevr_party_share_check::OnServerMessage(message.symbol);
      nevr_party_leave_check::OnServerMessage(message.symbol, message.payload, static_cast<std::size_t>(message.length));
      nevr_friend_request_check::OnServerMessage(message.symbol, message.payload, static_cast<std::size_t>(message.length));
    } else {
      nevr_party_share_check::OnClientMessage(message.symbol, message.payload, static_cast<std::size_t>(message.length));
    }
    offset += nevr_evr_codec::kHeaderSize + static_cast<std::size_t>(message.length);
  }
}

ActionResult MatchmakingAction() noexcept {
  try {
    const sentinel::GotStatus status = nevr_quest::redirect::InstallMatchmakingRedirect();
    switch (status) {
      case sentinel::GotStatus::kOk:
        NoteMatchmakingRedirectInstalled();
        return Staged("matchmaking_redirect_installed", {Settle::kDone, "installed"});
      case sentinel::GotStatus::kAlreadyInstalled:
        return Staged("matchmaking_redirect_installed", {Settle::kDone, "already_installed"});
      case sentinel::GotStatus::kModuleNotLoaded: return {Settle::kRetryLater, "module_not_loaded"};
      default: break;
    }
    return Staged("matchmaking_redirect_installed", {Settle::kGiveUp, sentinel::GotStatusName(status)});
  } catch (const std::exception&) {
    return Staged("matchmaking_redirect_installed", {Settle::kGiveUp, "exception"});
  }
}

// The title of the login-failed page (#1137): its script library is mapped by the game after the constructor, so this
// answers kRetryLater until it is. A refusal that a retry cannot change is a stage line at Error, and leaves the game's
// own LOGIN FAILED title where it was.
ActionResult LoginTitleAction() noexcept {
  const sentinel::GotStatus status = nevr_quest::integration::InstallLoginTitleHook();
  switch (status) {
    case sentinel::GotStatus::kOk: return Staged("login_title_hook_installed", {Settle::kDone, "installed"});
    case sentinel::GotStatus::kAlreadyInstalled:
      return Staged("login_title_hook_installed", {Settle::kDone, "already_installed"});
    case sentinel::GotStatus::kModuleNotLoaded: return {Settle::kRetryLater, "module_not_loaded"};
    default: break;
  }
  return Staged("login_title_hook_installed", {Settle::kGiveUp, sentinel::GotStatusName(status)});
}

// The peer timeout log (integration/peer_timeout_log.h): libr15's DestroyPeer slot, once libr15 is loaded. A slot that does not
// match its pins is refused for good; a module that is not loaded yet is retried at the next dlopen.
ActionResult PeerTimeoutLogAction() noexcept {
  switch (nevr_quest::integration::peer_timeout_log::Install()) {
    case sentinel::GotStatus::kOk: return Staged("peer_timeout_log_installed", {Settle::kDone, "installed"});
    case sentinel::GotStatus::kModuleNotLoaded: return {Settle::kRetryLater, "module_not_loaded"};
    default: break;
  }
  return Staged("peer_timeout_log_installed", {Settle::kGiveUp, "refused"});
}

// The normal plugin pass (#438): the first post-load call is its moment. The loader records every outcome itself and
// never throws; the pass settles whatever it did.
ActionResult PluginsAction() noexcept {
  nevr_quest::plugin::RunNormalPlugins();
  return {Settle::kDone, "ran"};
}

// The combat area's normal install step (#2171): the body of the post-load action that runs after the plugin pass has returned. The step
// writes its own `combat_install` line and each module its own; the action settles whatever it did.
ActionResult CombatAction() noexcept {
  // `ended`: the step was already ended as not_started (the process end got there first), so nothing ran and the line says so.
  return {Settle::kDone, nevr_quest::integration::InstallCombatNormal() ? "ran" : "ended"};
}

// The invite service's stop, for the noexcept teardown paths below: an exception escaping a noexcept function ends the
// process, so a failure is logged here and the teardown goes on.
void InviteShutdown() noexcept {
  try {
    nevr_quest_invite::Shutdown();
  } catch (const std::exception&) {
    sentinel::EmitFixed(nevr_quest::LogLevel::kError, "[NEVR.INVITE] invite service shutdown failed");
  }
}

// Runs on the process-end hook's helper thread when the game's android_main returns (#621), on every launch: the login
// prompt's counters are written once (#1391), the invite service stops, the plugin entries that never got their moment
// end as `not_started` (#438), then the self-check report goes out (a no-op unless the bridge that carries it enabled
// the self-checks). The counters come first so that the finish and the report stay adjacent, as
// tools/verify_self_check_wiring.py requires.
void OnGameProcessEnd() noexcept {
  nevr_quest::integration::FlushLoginPromptCountersAtExit();
  InviteShutdown();  // a request in flight returns at once; the worker is joined before the report
  nevr_quest::plugin::FinishPlugins(nevr_quest::plugin::reason::kGameExitedFirst);
  nevr_quest::integration::NoteCombatNotStarted(nevr_quest::plugin::reason::kGameExitedFirst);  // writes nothing unless combat runs here and its step never ran
  nevr_quest::integration::NoteCombatProcessEnd();  // the combat modules' final counts; nothing unless combat runs here and its step ran
  nevr_quest::maps::Stop(nevr_quest::maps::kProcessEndStopWait);  // the map worker, bounded within the hook's budget
  ReportAndroidMainReturned();
}

// --- the steps -----------------------------------------------------------------------------------

class ProductionSteps final : public Steps {
 public:
  void ArmCrashReporter() override {
    // The hook lines reach the process's log through the shim's sink (sentinel.cpp, Arm) or, in the runtime library, through the host
    // sink (hook_log.h); this step sets neither.
    sentinel::Arm();
    // The reports a past crash left go to nevr-api now, from the lowest layer, on a thread of its own (core/crash_send.h):
    // before the config, the bridge, the login or the game exist, and whether or not any of them comes up.
    nevr_quest::integration::StartCrashSend(sentinel::DumpDir(), NEVR_QUEST_PROJECT_VERSION);
  }

  const nevr_quest::ResolvedConfig& ResolveConfig() override {
    sentinel::InitActivation();
    const nevr_quest::ResolvedConfig& cfg = sentinel::ActiveConfig();
    sentinel::LogFields(sentinel::LogLevel::kInfo, "config_loaded",
                        {{"status", "ok"}, {"redirect", cfg.effective.redirect ? 1 : 0},
                         {"bridge", cfg.effective.bridge ? 1 : 0}, {"login", cfg.effective.login ? 1 : 0},
                         {"social", cfg.effective.social ? 1 : 0}, {"presence_names", cfg.effective.presenceNames ? 1 : 0},
                         {"presence_local", cfg.effective.presenceLocal ? 1 : 0},
                         {"socket_uri", nevr_quest::SourceName(cfg.socketUri.source)},
                         {"http_uri", nevr_quest::SourceName(cfg.httpUri.source)},
                         {"http_key", nevr_quest::SourceName(cfg.httpKey.source)},
                         {"server_key", nevr_quest::SourceName(cfg.serverKey.source)}});
    R().socialWanted = cfg.effective.social;
    // The combat section is reported once, as read (#2171), then the gate (#2170) makes its answer: the folded combat modules run in the
    // combat variants only; `combat.force` is read here.
    nevr_quest::integration::LogCombatConfig(cfg.combat);
    nevr_quest::integration::ResolveCombatActive(cfg.combat.force.on);
    return cfg;
  }

  PluginCounts PlanPlugins() override {
    // The level source and its frame work go in before any plugin context exists (#1106). Registering twice is a no-op.
    nevr_quest::integration::InstallPluginMainLevel();
    const nevr_quest::plugin::PlanCounts counts = nevr_quest::plugin::PlanPlugins(
        sentinel::ActiveConfig().plugins, nevr_quest::integration::ResourceRequestLogEnabled(),
        sentinel::ActiveConfig().fileRejected);
    return {counts.early, counts.normal};
  }

  bool RunEarlyPlugins() override {
    nevr_quest::plugin::RunEarlyPlugins();
    return true;
  }

  void FinishPlugins(const char* reason) override { nevr_quest::plugin::FinishPlugins(reason); }

  bool CombatActive() override { return nevr_quest::integration::CombatActive(); }
  bool InstallCombatEarly() override { return nevr_quest::integration::InstallCombatEarly(); }
  void FinishCombat(const char* reason) override { nevr_quest::integration::NoteCombatNotStarted(reason); }

  bool RegisterClockCounters() override { return nevr_quest::integration::RegisterClockCounters(); }
  bool RegisterRedirectCounters() override { return nevr_quest::redirect::RegisterRedirectCounters(); }
  bool RegisterDlopenCounters() override { return nevr_quest::integration::RegisterDlopenCounters(); }
  bool RegisterLoginCounters() override { return nevr_quest_login::RegisterLoginHookCounters(); }
  bool RegisterSocialCounters() override { return nevr_quest::integration::RegisterSocialCounters(); }
  bool RegisterLoginPromptCounters() override { return nevr_quest::integration::RegisterLoginPromptCounters(); }
  bool RegisterObbSkipCounters() override { return nevr_quest::integration::RegisterObbSkipCounters(); }
  bool ResourceRequestLogWanted() override { return nevr_quest::integration::ResourceRequestLogEnabled(); }
  bool RegisterResourceRequestCounters() override { return nevr_quest::integration::RegisterResourceRequestCounters(); }
  bool RegisterTextureQualityCounters() override { return nevr_quest::integration::RegisterTextureQualityCounters(); }
  bool RegisterClockLevelsCounters() override { return nevr_quest::integration::RegisterClockLevelsCounters(); }
  bool StartReporter() override { return sentinel::StartReporter(/*firstMs=*/1000, /*graceMs=*/10000, /*steadyMs=*/60000); }
  bool IdentifyHeadset() override { return nevr_quest::integration::IdentifyHeadset(); }

  bool AttachLibR15() override {
    const AttachStepOutcome outcome = RunAttachStep(BuildAttachOptions());
    detail_ = outcome.detail;
    // The pinned service-only file names its data directory by the afk package (#1737): its file calls are pointed at the
    // running package's media directory. Only on that file; logs its own outcome.
    if (std::strcmp(outcome.detail, libr15_patch::kReasonPinnedServiceOnly) == 0) {
      nevr_quest::path_rewrite::InstallForServiceOnly();
    }
#if defined(NEVR_QUEST_PERF_PROBE)
    // #1737 measurement build only (perf_probe_hook.h): on either file the attach step accepted.
    if (outcome.verified || std::strcmp(outcome.detail, libr15_patch::kReasonPinnedServiceOnly) == 0) {
      nevr_quest::perf_probe::Install();
    }
#endif
#if defined(NEVR_QUEST_OBSERVE)
    // #2875 observe build only (observe_sampler.h): on either file the attach step accepted. Install starts the sampler for the variant
    // `observe` alone; any other variant writes nothing and starts nothing.
    if (outcome.verified || std::strcmp(outcome.detail, libr15_patch::kReasonPinnedServiceOnly) == 0) {
      nevr_quest::observe_sampler::Install(nevr_quest::combat::RecordedVariant(), NEVR_QUEST_PROJECT_VERSION, NEVR_QUEST_GIT_COMMIT);
    }
#endif
#if defined(NEVR_QUEST_OBSERVE)
    // #2875 seam B2 (observe_weapon_poller.h): the fire counters, on the same two inputs as the sampler. Install writes nothing and
    // installs nothing for any variant but `observe`.
    if (outcome.verified || std::strcmp(outcome.detail, libr15_patch::kReasonPinnedServiceOnly) == 0) {
      nevr_quest::observe_weapon::Install(nevr_quest::combat::RecordedVariant(), NEVR_QUEST_PROJECT_VERSION, NEVR_QUEST_GIT_COMMIT);
    }
#endif
    return outcome.verified;
  }

  bool InstallClockHook() override {
    const bool ok = nevr_quest::integration::InstallClockHook();
    detail_ = ok ? "ok" : "got_hook_refused";
    return ok;
  }

  bool InstallFrameDispatch() override {
    const bool ok = nevr_quest::integration::InstallFrameDispatchHook();
    detail_ = ok ? "ok" : "got_hook_refused";
    return ok;
  }

  bool StartTokenAuth() override {
    const nevr_quest::ResolvedConfig& cfg = sentinel::ActiveConfig();
    StartInviteService(cfg);  // before the early return: the service's own line (off, or on) is logged on every start
    if (cfg.httpUri.text.empty() || cfg.httpKey.text.empty()) {
      detail_ = "http_uri_or_key_absent";
      return false;
    }
    Runtime& rt = R();
    rt.identity = std::make_unique<TokenIdentitySource>(&AuthSnapshot, [] { return R().socialLevel.load(); });
    nevr::quest_auth::QuestAuthConfig authConfig;
    authConfig.base_url = cfg.httpUri.text;
    authConfig.http_key = cfg.httpKey.text;
    authConfig.log_device_code = nevr_quest::integration::DeviceCodeLogEnabled();  // #2927: a development build only
    // Construction (curl, the CA directories) and Start run on their own thread: the constructor
    // never waits on either.
    rt.authThread = std::thread([authConfig] {
      try {
        std::unique_ptr<nevr::quest_auth::QuestTokenAuth> created = nevr::quest_auth::QuestTokenAuth::Create(
            authConfig, [](nevr::auth::LogLevel level, const std::string& message) {
              try {
                sentinel::Emit(MapAuth(level), message);
              } catch (const std::exception&) {
                sentinel::EmitFixed(nevr_quest::LogLevel::kError, "token auth log line could not be written");
              }
            });
        if (!created) {
          sentinel::LogFields(sentinel::LogLevel::kError, "token_auth_state",
                              {{"status", "failed"}, {"class", "create_failed"}});
          nevr::quest_auth::Snapshot failed;
          failed.readiness = nevr::quest_auth::Readiness::Failed;
          PublishTokenAuthState(failed);
          return;
        }
        nevr::quest_auth::QuestTokenAuth* const auth = created.release();  // process lifetime
        auth->Start();
        R().auth.store(auth, std::memory_order_release);
      } catch (const std::exception&) {
        sentinel::LogFields(sentinel::LogLevel::kError, "token_auth_state",
                            {{"status", "failed"}, {"class", "start_threw"}});
        nevr::quest_auth::Snapshot failed;
        failed.readiness = nevr::quest_auth::Readiness::Failed;
        PublishTokenAuthState(failed);
        return;
      }
      PollTokenAuthState();
    });
    detail_ = "launched";
    return true;
  }

  bool InstallObbSkip(bool countersRegistered) override {
    const bool ok = nevr_quest::integration::InstallObbSkipHook(countersRegistered);
    detail_ = ok ? "ok" : "got_hook_refused";
    return ok;
  }

  bool InstallProcessEnd() override {
    nevr_quest::integration::SetProcessEndCallback(&OnGameProcessEnd);  // before the install, as the hook asks
    const bool ok = nevr_quest::integration::InstallProcessEndHook();
    detail_ = ok ? "ok" : "got_hook_refused";
    return ok;
  }

  bool InstallCrashFirst() override {
    // The shim installs the crash-first hooks from its constructor, after it arms the signal table they read (sentinel/entry.cpp).
    // This copy has no table of its own, so it installs none and says the step is the shim's. The flag is the runtime's initialize
    // setting it (entry_hooks.h): the preprocessor cannot tell this library's copy of this file from the shim's.
    if (g_shimOwnsCrashFirst.load(std::memory_order_acquire)) {
      sentinel::LogFields(sentinel::LogLevel::kInfo, "crash_first_install",
                          {{"tag", "NEVR.HOST"},
                           {"result", "shim_owned"},
                           {"reason", "the shim installed the crash-first hooks from its constructor; this copy installs none"}});
      detail_ = "shim_owned";
      return true;
    }
    const bool ok = nevr_quest::integration::InstallCrashFirstHook();
    detail_ = ok ? "ok" : "got_hook_refused";
    return ok;
  }

  bool InstallPermissionWait() override {
    const bool ok = nevr_quest::integration::InstallPermissionWaitHook();
    detail_ = ok ? "ok" : "got_hook_refused";
    return ok;
  }

  bool InstallMatchTags() override {
    const bool ok = nevr_quest::integration::InstallMatchTagsHook();
    detail_ = ok ? "ok" : "got_hook_refused";
    return ok;
  }

  bool InstallEquipRefire() override {
    const bool ok = nevr_quest::integration::InstallEquipRefireHook();
    detail_ = ok ? "ok" : "got_hook_refused";
    return ok;
  }

  bool InstallVkExtWindow() override {
    const bool ok = nevr_quest::integration::InstallVkExtWindowHook();
    detail_ = ok ? "ok" : "got_hook_refused";
    return ok;
  }

  bool InstallOsBuildGate() override {
    const bool ok = nevr_quest::integration::InstallOsBuildGateHook();
    detail_ = ok ? "ok" : "got_hook_refused";
    return ok;
  }

  bool InstallResourceRequestLog(bool countersRegistered, bool logLines) override {
    const bool ok = nevr_quest::integration::InstallResourceRequestLogHook(countersRegistered, logLines);
    detail_ = ok ? "ok" : "got_hook_refused";
    // The CDN textures (docs/adr/0045): served through this hook, so they start only when it is installed.
    // Not in the whole-game mode: the data step's first-run worker (cdn::FirstRun, #2398) is then the one writer of the store, and a second
    // fetch from here would append to the same store files with no lock between the two.
    const nevr_quest::AssetsChoice& assets = sentinel::ActiveConfig().assets;
    if (ok && !assets.wholeGame) nevr_quest::cdn::Start(assets);
    // The custom-map channel (docs/adr/0048): runs only when maps.base_url is configured; otherwise it writes one Info record and
    // nothing else (map_start.cpp).
    if (ok) nevr_quest::maps::StartFromConfig(sentinel::ActiveConfig().maps);
    return ok;
  }

  bool InstallTextureQuality(const nevr_quest::TextureChoice& choice, bool countersRegistered) override {
    const bool ok = nevr_quest::integration::InstallTextureQualityHook(
        choice.level, choice.source == nevr_quest::Source::kFile, countersRegistered);
    detail_ = ok ? "ok" : "got_hook_refused";
    return ok;
  }

  bool InstallRenderConfig(const nevr_quest::TextureChoice& choice) override {
    const bool ok = nevr_quest::integration::InstallRenderConfigHook(choice.level, choice.source == nevr_quest::Source::kFile);
    detail_ = ok ? "ok" : "got_hook_refused";
    return ok;
  }

  bool InstallCreditsText() override {
    // A data store into the patched libr15's credits slot (ADR 0021 section 8). The install logs its own `credits_text` line,
    // with the reason when it refuses (libr15_not_patched on the stock file, not_verified, a block the build did not render).
    const bool ok = nevr_quest::credits_text::InstallCreditsText();
    detail_ = ok ? "ok" : "refused";
    return ok;
  }

  bool InstallMenuCards() override {
    const bool ok = nevr_quest::integration::InstallMenuCardsHook();
    detail_ = ok ? "ok" : "got_hook_refused";
    return ok;
  }

  bool InstallIrradianceDefault() override {
    // A GOT hook on CGEngineResources::Initialize and an inline row of the patched libr15 (ADR 0021). The install logs its own
    // `irradiance_default` lines, with the status when it refuses (not_verified on a file Attach did not verify).
    const bool ok = nevr_quest::irradiance_default::Install();
    detail_ = ok ? "ok" : "refused";
    return ok;
  }

  // The observer is wanted when the invite switch is on (network.invite_codes, ADR 0017 slice S1: off by default, and it needs
  // login and a service address). Off, the step is skipped and nothing is hooked.
  bool WizardMetricWanted() override { return sentinel::FeatureEnabled(nevr_quest::Feature::kInviteCodes); }

  bool InstallWizardMetric() override {
    const bool ok = nevr_quest::integration::InstallWizardMetricHook();
    detail_ = ok ? "ok" : "wizard_observer_refused";
    return ok;
  }

  bool ArmClockLevels(bool countersRegistered, bool overrideOn) override {
    const bool ok = nevr_quest::integration::ArmClockLevelsHook(countersRegistered, overrideOn);
    detail_ = ok ? "ok" : "counters_refused";
    return ok;
  }

  bool InstallLoginPrompt(bool countersRegistered) override {
    const bool ok = nevr_quest::integration::InstallLoginPromptHook(countersRegistered);
    detail_ = ok ? "ok" : "got_hook_refused";
    return ok;
  }

  bool StartBridge() override {
    const nevr_quest::ResolvedConfig& cfg = sentinel::ActiveConfig();
    Runtime& rt = R();
    const std::string serverKey = cfg.serverKey.text;
    quest_net::CurlWsConnector::Config tls;
    tls.log = RouterLog();
    rt.connector = std::make_unique<quest_net::CurlWsConnector>(std::move(tls));

    quest_net::SessionBridge::Config config;
    config.remoteUri = cfg.socketUri.text;
    config.subscribeFriendList = rt.socialWanted;
    {
      // Self-checks (#451) are on in every build: each run-card check's result goes out on the login connection
      // as the user the service names at LoginSuccess. The runtime adds nothing to the connection for it.
      SelfCheckHooks hooks;
      hooks.sender = &SendSocialFrame;
      hooks.log = &SelfCheckLog;
      hooks.build = NEVR_QUEST_PROJECT_VERSION;
      ApplySelfCheck(&config.tap, hooks);
      // The process ends when the game's android_main returns (#621): its report goes out first (best effort).
      nevr_status_redirect_check::Register(&nevr_status_redirect_check::ProcessProbe);  // #408
      nevr_self_check::Register({"matchmaking_reload_redirect",
                                 "the matchmaking redirect is installed on every libpnsradmatchmaking image the game mapped (installs >= images)",
                                 &MatchmakingReloadProbe});
      // A hook the registry had no room for is not installed (#1618 starved the matchmaking redirect that way): the result
      // fails, naming the hook that lost, the first time it is polled after a refusal.
      nevr_self_check::Register({nevr_quest::integration::kHookRegistryCheckName,
                                 nevr_quest::integration::kHookRegistryCheckExpected,
                                 &nevr_quest::integration::HookRegistryProbe});
    }
    config.connector = rt.connector.get();
    config.log = RouterLog();
    config.loginGate = [] { return static_cast<nevr_session_router::LoginGate>(R().loginGate.load(std::memory_order_acquire)); };
    config.identity = [serverKey] {
      quest_net::Identity id;
      nevr::quest_auth::QuestTokenAuth* const auth = R().auth.load(std::memory_order_acquire);
      if (auth != nullptr) id.jwt = auth->Token();
      id.serverKey = serverKey;
      return id;
    };
    if (rt.socialWanted) {
      config.tap.observe = [](bool serverToGame, const std::uint8_t* data, std::size_t len) {
        ObserveForSelfChecks(serverToGame, data, len);
        quest_social::ObserveFrames(quest_social::ProductionPorts(),
                                    serverToGame ? quest_social::Direction::kServerToGame
                                                 : quest_social::Direction::kGameToServer,
                                    data, len, SteadySeconds());
      };
      config.tap.onLoginSuccess = [](std::uint64_t account) {
        const nevr::quest_auth::Snapshot snap = AuthSnapshot();
        quest_social::SetLocalAccount(account, snap.username.c_str());
      };
      nevr_social_party::SetSender(&SendSocialFrame);
    }
    if (!quest_net::IsAcceptableRemoteUrl(config.remoteUri)) {
      detail_ = "socket_uri_not_wss";
      return false;
    }
    auto bridge = std::make_unique<quest_net::SessionBridge>(std::move(config));
    const std::uint16_t port = bridge->Start();
    if (port == 0) {
      detail_ = "listener_failed";
      return false;
    }
    port_ = port;
    rt.loopbackUri = bridge->LocalUri();
    quest_net::SessionBridge* const published = bridge.release();
    rt.bridge.store(published, std::memory_order_release);  // leaked: threads and hooks outlive statics
    published->ReevaluateLoginGate();  // a gate change that raced the publication
    rt.bridgePort.store(port, std::memory_order_release);
    return true;
  }

  bool InstallRedirect() override {
    const nevr_quest::ResolvedConfig& cfg = sentinel::ActiveConfig();
    const nevr_quest::redirect::InstallReport report =
        nevr_quest::redirect::InstallRedirectHooks(cfg, &InternBridgeAware, &BridgeProbe);
    detail_ = report.featureEnabled ? sentinel::GotStatusName(report.libr15) : "feature_off_or_allocation_failure";
    return report.featureEnabled && (report.libr15 == sentinel::GotStatus::kOk ||
                                     report.libr15 == sentinel::GotStatus::kAlreadyInstalled);
  }

  bool InstallSocial() override {
    const char* detail = "unknown";
    const bool ok = nevr_quest::integration::InstallSocialHook(&detail,
                                                              sentinel::ActiveConfig().effective.presenceNames,
                                                              sentinel::ActiveConfig().effective.presenceLocal,
                                                              sentinel::ActiveConfig().effective.uiEventProbe);
    detail_ = detail;
    // The login declares the social level only when the facade is in place (docs/adr/0003, contract 5).
    if (ok) R().socialLevel.store(nevr_social_party::kSocialLevel);
    // The facade feeds the party state the lobby session records read; without it they say unknown (#1525).
    if (ok) quest_net::SetLobbyPartySource(true);
    // The menu version label (#747) rides this step: one GOT hook on libr15's SetText slot, a data page, so it writes no code
    // page. The hook logs its own outcome; a refusal does not fail social.
    if (ok) quest_social::menu_version::InstallMenuVersionLabelHook(ShimVersion());
    // The three libr15 features that were inline hooks are rows of the build-time patch (ADR 0021): each is activated with one
    // atomic store into its row's slot once AttachLibR15 verified the file, and logs its own outcome. A row that is refused
    // (an unverified libr15, a mismatched helper) stays pass-through; none of them fails social.
    // The lobby-full policy (#1001) needs the facade in place (three rows: join, failure, success).
    if (ok) quest_social::lobby_full::InstallLobbyFullHooks();
    // The UI texture top mip (#961): one row, and the helper it calls is checked against its pinned prologue.
    nevr_quest::ui_texture_mips::InstallUiTextureMips();
    // The button-press splash skip (#962): one row on the menu widget's update.
    if (ok) nevr_quest::splash_skip::Install();
    return ok;
  }

  bool StartHwDump() override { return nevr_quest::hwdump::StartHwDump(); }

  bool InstallPnsProvider() override { return nevr_quest::integration::InstallPnsProviderHook(); }
  bool PnsProviderAllowed() override { return nevr_quest::integration::PnsProviderEnabled(); }

  bool InstallDlopenHook(bool login, bool matchmaking, bool plugins, bool combat) override {
    PostLoadActions actions;
    if (login) actions.login = &LoginAction;
    if (matchmaking) actions.matchmaking = &MatchmakingAction;
    if (login) actions.loginTitle = &LoginTitleAction;  // the title is the prompt's second half: wanted with the login
    actions.peerTimeoutLog = &PeerTimeoutLogAction;  // non-combat: every build logs peer removals
    if (plugins) actions.plugins = &PluginsAction;
    if (combat) actions.combat = &CombatAction;  // after the plugin pass has returned, on the thread that ran it (post_load.h)
    SetPostLoadActions(actions);
    sentinel::GotStatus status = sentinel::GotStatus::kNotInstalled;
    const bool ok = nevr_quest::integration::InstallDlopenHook(&status) == DlopenInstall::kOk;
    detail_ = sentinel::GotStatusName(status);
    return ok;
  }

  void Note(const char* step, const char* state, const char* reason) override {
    sentinel::LogLevel level = sentinel::LogLevel::kInfo;
    switch (StepLogLevel(state, reason)) {
      case StepLevel::kInfo: break;
      case StepLevel::kWarn: level = sentinel::LogLevel::kWarn; break;
      case StepLevel::kError: level = sentinel::LogLevel::kError; break;
    }
    sentinel::LogFields(level, "sentinel_step", {{"step", step}, {"state", state}, {"reason", reason}});
    // The stage line: stable name, status, and the class that says why (the step's detail when it set
    // one, else the sequence's reason).
    const char* stage = StageForStep(step);
    const bool ok = std::string_view(state) == "ok";
    if (stage == nullptr || (ok && std::string_view(step) == "resolve_config")) {
      detail_ = nullptr;  // config_loaded was logged with its fields by ResolveConfig
      return;
    }
    const char* cls = detail_ != nullptr ? detail_ : reason;
    if (ok && port_ != 0 && std::string_view(step) == "start_bridge") {
      sentinel::LogFields(level, stage, {{"status", state}, {"class", cls}, {"port", port_}});
    } else {
      sentinel::LogFields(level, stage, {{"status", state}, {"class", cls}});
    }
    detail_ = nullptr;
  }

 private:
  const char* detail_ = nullptr;  // set by a step to say why it ended as it did (a fixed token)
  unsigned port_ = 0;
  static nevr_session_router::LogSink RouterLog() {
    return [](nevr_session_router::LogLevel level, const std::string& line) {
      try {
        sentinel::Emit(MapRouter(level), line);
        // The stage lines (stage_log.h) that only the router's own log can tell: a remote session
        // connected or failed, the service accepted or refused the login.
        if (const std::optional<StageEvent> ev = ClassifyRouterLine(line)) {
          sentinel::LogFields(ev->status[0] == 'o' ? sentinel::LogLevel::kInfo : sentinel::LogLevel::kWarn,
                              ev->event, {{"status", ev->status}, {"class", ev->cls}});
        }
      } catch (const std::exception&) {
        sentinel::EmitFixed(nevr_quest::LogLevel::kError, "router log line could not be written");
      }
    };
  }
};

}  // namespace

void ShutdownIntegration() noexcept {
  // The teardown path for the threads started above. Nothing calls it at process exit: the sentinel is
  // a DT_NEEDED dependency and is never unloaded (hook_report.h states the same for the reporter).
  Runtime& rt = R();
  try {
    // The token-auth thread runs PollTokenAuthState, which loads rt.bridge and calls into it every 2 s: it is
    // stopped and joined first, so no call can reach the bridge once it is deleted. (Other threads that reach
    // the bridge, the social facade's sender among them, are the game's own and outlive this function.)
    {
      const std::lock_guard<std::mutex> lock(rt.pollMutex);
      rt.stopPoll = true;
    }
    rt.pollCv.notify_all();
    if (rt.authThread.joinable()) rt.authThread.join();
    if (quest_net::SessionBridge* const bridge = rt.bridge.exchange(nullptr)) {
      bridge->Stop();
      delete bridge;
    }
    // The invite worker reads its token from the auth session and posts through it: it is stopped before the session is deleted.
    InviteShutdown();
    if (nevr::quest_auth::QuestTokenAuth* const auth = rt.auth.exchange(nullptr)) {
      auth->Stop();
      delete auth;
    }
  } catch (const std::exception&) {
    sentinel::EmitFixed(nevr_quest::LogLevel::kError, "integration shutdown threw");
  }
}

namespace {

// One line when the constructor's sequence is done: Error, with the names, when a hook lost for want of room in the registry
// (got_hook.h); Info with the counts otherwise. Hooks that install after the game loads its libraries (the login, the
// matchmaking redirect) come later: their refusal is the registry's own Error line and the self-check's result.
void LogRegistrySummary() noexcept {
  try {
    const sentinel::RegistryStats stats = sentinel::RegistrySnapshot();
    const std::string text = DescribeRegistry(stats);
    sentinel::LogFields(stats.refused == 0 ? sentinel::LogLevel::kInfo : sentinel::LogLevel::kError, "hook_registry",
                        {{"action", "summary"}, {"status", stats.refused == 0 ? "ok" : "refused"},
                         {"capacity", static_cast<long long>(stats.capacity)}, {"used", static_cast<long long>(stats.used)},
                         {"high_water", static_cast<long long>(stats.highWater)},
                         {"refused", static_cast<long long>(stats.refused)}, {"detail", text.c_str()}});
  } catch (const std::exception&) {
    sentinel::EmitFixed(nevr_quest::LogLevel::kError, "hook registry summary could not be written");
  }
}

}  // namespace

void RunSentinelConstructor() noexcept {
  ProductionSteps steps;
  const ConstructorReport report = RunConstructorSequence(steps);
  int ok = 0, failed = 0, skipped = 0;
  for (int i = 0; i < static_cast<int>(StepId::kCount); ++i) {
    switch (report.steps[i].state) {
      case StepState::kOk: ++ok; break;
      case StepState::kSkipped: ++skipped; break;
      case StepState::kFailed:
      case StepState::kThrew: ++failed; break;
    }
  }
  LogRegistrySummary();  // before the done line: a hook the registry refused is named at Error, not buried in the counts
  sentinel::LogFields(sentinel::LogLevel::kInfo, "sentinel_ctor",
                      {{"action", "done"}, {"steps_ok", ok}, {"steps_failed", failed}, {"steps_skipped", skipped}});
}

}  // namespace nevr_quest::integration
