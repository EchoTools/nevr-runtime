/* nevr-quest crash-reporter — load-time entry glue.
 *
 * This library ships as libovrplatformloader.so. It is pulled into the process
 * as a DT_NEEDED dependency of libr15.so (and libpnsovr/libpnsrad), so its ELF
 * constructor runs before any game code — the arm64/Bionic analogue of the
 * Windows BugSplat64.dll static-import trick. The real Oculus Platform loader
 * is renamed libovrplatformloader_orig.so and pulled in via an added DT_NEEDED
 * (see the patchelf --add-needed post-build step); its 1420 exports resolve to
 * consumers through Bionic's local-group symbol lookup.
 */

#include "activation.h"
#include "hand_flip.h"
#include "sentinel.h"
#include "sentinel_log.h"
#include "generated/nevr_build_info.h"
#include "got_hook.h"
#include "clock_levels_hook.h"
#include "hook_install.h"
#include "hook_log.h"
#include "hook_report.h"
#include "login_prompt_hook.h"
#include "login_title_hook.h"
#include "core/crash_report.h"
#include "quest/cdn/cdn_worker.h"
#include "quest/combat/combat_active.h"
#include "quest/combat/combat_install.h"
#include "quest/combat/ec.h"
#include "quest/combat/equip_refire.h"
#include "quest/combat/match_tags.h"
#include "quest/combat/new_unlocks_clear.h"
#include "build_variant.h"
#include "quest/invite/frame_dispatch.h"
#include "main_level.h"
#include "menu_cards_hook.h"
#include "quest/invite/wizard_metric_hook.h"
#include "quest/invite/join_game_quest.h"
#include "quest/shim/update_root.h"
#include "data_wiring.h"
#include "obb_skip_hook.h"
#include "os_build_gate_hook.h"
#include "permission_request.h"
#include "permission_wait_hook.h"
#include "crash_first_hook.h"
#include "quest/integration/dlopen_hook.h"
#include "quest/integration/post_load.h"
#include "pns_provider_hook.h"
#include "process_end_hook.h"
#include "hand_pose_log_hook.h"
#include "quit_hook.h"
#include "render_config.h"
#include "texture_menu_hook.h"
#include "texture_quality_hook.h"
#include "vk_alloc_check.h"
#include "vk_free_guard.h"
#include "resource_request_hook.h"
#include "toast_presenter.h"
#include "vk_ext_window.h"
#include "pinned_targets.h"
#include "quest/integration/ctor_sequence.h"
#include "quest/integration/entry_hooks.h"
#include "quest/redirect/hook_adapter.h"
#include "quest/shim/runtime_load.h"
#include "quest/shim/update_start.h"
#include "quest/shim/update_root.h"
#include "libr15_identity.h"

#include <jni.h>
#include <unistd.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace {

// "The basics" GOT hook: prove we can intercept a real call libr15.so makes on
// live hardware, without needing libr15.so's own internal functions
// reconstructed first. clock_gettime is chosen deliberately: its signature is
// unambiguous POSIX (no risk of a wrong-arity/wrong-return-type call corrupting
// the engine's real args), and it's called continuously by any real-time engine
// loop. The install line in the log says the slot was patched; the reporter thread
// (hook_report.h) logs the call counter when it first moves and, if it keeps moving, at
// most once a minute.
//
// This translation unit is built with -fno-exceptions (callback_thunk.h requires
// it): the handler is noexcept and nothing in it can unwind.
using ClockThunk = sentinel::pinned::ClockGettimeThunk;
sentinel::GotHook     g_clockHook;
std::atomic<uint64_t> g_clockGettimeCalls{0};

int HookedClockGettime(ClockThunk::Fn original, clockid_t clk_id, struct timespec* tp) noexcept {
    // Runs on every clock_gettime libr15 makes, on any thread, possibly from a signal
    // handler: one atomic increment and the original call, nothing else.
    g_clockGettimeCalls.fetch_add(1, std::memory_order_relaxed);
    return original(clk_id, tp);
}

// The hook: the thunk's entry and its handler, recorded for the build-time frame sensor.
NEVR_HOOK_RECORD(kClockHook, ClockThunk, &HookedClockGettime);

}  // namespace

namespace nevr_quest::integration {

// The counters are registered by the constructor sequence together with every other hook's, before
// the single StartReporter (ctor_sequence.h).
bool RegisterClockCounters() noexcept {
    bool ok = sentinel::RegisterReportCounter("clock_gettime_calls", &g_clockGettimeCalls);
    ok = sentinel::RegisterReportCounter("clock_gettime_thunk_faults", &ClockThunk::FaultCounter(),
                                         sentinel::ReportKind::kFaults) && ok;
    return ok;
}

// A failed install is logged by GotHook with its status and leaves the original
// call intact; it is never fatal to the host process.
bool InstallClockHook() noexcept {
    ClockThunk::Arm(kClockHook);
    return sentinel::InstallThunk<ClockThunk>(g_clockHook, sentinel::pinned::LibR15ClockGettime()) ==
           sentinel::GotStatus::kOk;
}

// The frame dispatcher (#966 S7): the Update slot is taken on every launch, so the dispatcher runs whether or not the
// login prompt is on. LogInstall writes the one line that says which (installed, or off with the GOT status).
bool InstallFrameDispatchHook() noexcept {
    const sentinel::GotStatus status = nevr_quest::login_prompt::InstallNetGameUpdate();
    nevr_quest::invite::frame::LogInstall(status == sentinel::GotStatus::kOk, sentinel::GotStatusName(status));
    return status == sentinel::GotStatus::kOk;
}

// The login-failed page's title hook (#1137) is the prompt's second half: its counters register in the same step, so the
// reporter holds both or the step reports the refusal and the prompt installs nothing.
bool RegisterLoginPromptCounters() noexcept {
    const bool prompt = nevr_quest::login_prompt::RegisterCounters();
    const bool title = nevr_quest::login_title::RegisterCounters();
    return prompt && title;
}

bool RegisterObbSkipCounters() noexcept { return nevr_quest::obb_skip::RegisterCounters(); }

// The OBB-mount skip (#319). A refused install is logged by GotHook and leaves the game's call intact.
bool InstallObbSkipHook(bool countersRegistered) noexcept {
    return nevr_quest::obb_skip::InstallIfCounted(countersRegistered);
}

// The process ends when the game's android_main returns (#621). A refused install is logged by GotHook and leaves
// the game's call intact.
void SetProcessEndCallback(void (*callback)() noexcept) noexcept { nevr_quest::process_end::SetBeforeExit(callback); }
bool InstallProcessEndHook() noexcept {
  // H5: android_main's entry logs the update root against the activity's internal data path (update_root.h).
  nevr_quest::process_end::SetAtEntry(&nevr_quest::update_root::LogRootAtAndroidMain);
  return nevr_quest::process_end::Install();
}

// Our crash handler stays first (#1605): libr15's sigaction and signal slots keep the game's crash handler from displacing it,
// and the dlopen hook (live on every launch from here) hooks the same two slots of libpnsrad, libpnsradmatchmaking and
// libpnsovr when the game loads them. A refused install is logged by GotHook and leaves the game's calls intact.
bool InstallCrashFirstHook() noexcept {
    const bool slots = nevr_quest::crash_first::Install();
    nevr_quest::integration::SetModuleLoadedObserver(&nevr_quest::crash_first::OnModuleLoaded);
    sentinel::GotStatus status = sentinel::GotStatus::kNotInstalled;
    const bool dlopenLive = nevr_quest::integration::InstallDlopenHook(&status) == nevr_quest::integration::DlopenInstall::kOk;
    sentinel::LogFields(dlopenLive ? sentinel::LogLevel::kInfo : sentinel::LogLevel::kError, "crash_first_late_install",
                        {{"result", dlopenLive ? "armed" : "dlopen_hook_refused"}, {"status", sentinel::GotStatusName(status)}});
    return slots && dlopenLive;
}

namespace {
// The game's permission request on its own activity, with the hook's request code (#947): the activity is the one
// android_main was given (process_end_hook.h).
const char* RequestOnGameActivity(const char* const* names, std::uint64_t count, int requestCode) noexcept {
    return nevr_quest::permission_request::Request(nevr_quest::process_end::CurrentApp(), names, count, requestCode);
}
}  // namespace

// The game waits for the storage permission it just asked for (#640). A refused install is logged by GotHook and
// leaves the game's call intact. The first-run data step (#807, data_wiring.h) runs right after that hook's wait, so it
// is armed first, and so is the requester that makes the request with a defined request code (#947).
bool InstallPermissionWaitHook() noexcept {
    nevr_quest::data_wiring::Options options;
    options.show = &nevr_quest::toast::ShowPreferUiThread;  // #829: the UI thread's looper runs the Toast, else the caller's
    options.show_ui = &nevr_quest::toast::ShowOnMainLooper;  // read by the development probe's `ui-toast` kind only (#829)
    options.show_post = &nevr_quest::toast::ShowOnUiThread;  // and `ui-post`
    options.allow_fetch = nevr_build::kIsDev;  // a release build only looks and tells the player; it never downloads
    // `assets.whole_game` (quest_config.h): the CDN holds every asset of the game, so the data step writes the stub manifests and
    // fetches no data zip, in any build. The configuration is resolved before this step runs (ctor_sequence.cpp).
    // The download and the mount that must finish before the step returns (`all_assets_ready`, docs/adr/0045 decision 11): the first-run
    // prefetch of every manifest object into the CDN store, then the mount of the shadow the engine's first archive load reads. It is set
    // beside the mode and from the same configuration, so a launch with the mode on never reaches the step without it.
    options.all_assets = sentinel::ActiveConfig().assets.wholeGame;
    options.all_assets_ready = nevr_quest::cdn::MakeProductionFirstRunWorker(sentinel::ActiveConfig().assets);
    options.probe_enabled = nevr_build::kIsDev;  // the headset probe is for development builds only
    if (!nevr_build::kIsDev) options.hold_ms = 0;  // no presenter is known to draw on a headset: a release build holds nothing
    nevr_quest::data_wiring::Install(options);
    // The main-menu QUIT finishes the activity (#1276), installed on every launch from this step. Its quit_install line
    // says whether it went in; a refused install leaves the game's QUIT as it is.
    nevr_quest::quit::Install();
    // The controller type and raw pose log (#1986): two hooks and a poller thread; a pose is changed only while Controller Hand Flip
    // is On (hand_flip.h, off by default; KNOWN-WRONG #2043 the toggle is the interim). Its hand_pose_log_install line says whether
    // it went in; a refused install leaves the game's calls as they are. The toggle's choice is the configuration's graphics.hand_flip
    // (#2082): config.yaml's path and what the reader found are handed over before the hooks that read them exist.
    const nevr_quest::HandFlipChoice& handFlip = sentinel::ActiveConfig().handFlip;
    nevr_quest::hand_flip::Configure(nevr_quest::ConfigFilePath(sentinel::FilesDir()).c_str(),
                                     handFlip.source == nevr_quest::Source::kFile, handFlip.on);
    nevr_quest::hand_pose_log::Install();
    // A clear of the new unlocks made while a profile update is unacknowledged is sent after the acknowledgement (#2410): the two words that
    // hold CR15NetGame::RemoveAllNewlyUnlockedItems, a word that holds anything but the clear refused on its own, and a frame work on the game
    // thread. Its combat_new_unlocks_clear_install line says which words went in; a refused install leaves the game's calls as they are.
    nevr_quest::combat::new_unlocks_clear::Install();
    nevr_quest::permission_wait::SetRequester(&RequestOnGameActivity);
    nevr_quest::permission_wait::SetStorageNeeded(&nevr_quest::data_wiring::StorageNeeded);
    return nevr_quest::permission_wait::Install();
}

// Combat name tags on by default (#2090): CR15Game's two constructor slots, installed before the game builds its game object (the
// sentinel's constructor runs while libr15 is being loaded). A copy of the settings the constructor left at the stock default gets
// bit 13; a saved choice still wins, because LoadSettings runs after the constructor. Its combat_match_tags_install line says whether
// it went in; a refused install leaves the game's constructor as it is. The sequence asks only where combat runs (docs/adr/0047).
bool InstallMatchTagsHook() noexcept { return nevr_quest::combat::match_tags::Install(); }

// The equipment change event the scripts dropped is sent again (#2121): the six words that hold CR15NetPlayerEquipmentCS's three
// setters, a word that holds anything but the setter refused on its own, and a frame work on the game thread. Its
// combat_equip_refire_install line says which words went in; a refused install leaves the game's calls as they are. The sequence
// asks only where combat runs (docs/adr/0047).
bool InstallEquipRefireHook() noexcept {
    // The local tac mod slot is also the EC client's selection (#2242, EchoCombat 2.0.8). The combat install table does not install the EC client in
    // this build, so ec::TacModPicked returns at once (ec.cpp: it acts only while `Installed()`).
    nevr_quest::combat::equip_refire::OnLocalTacMod(&nevr_quest::combat::ec::TacModPicked);
    return nevr_quest::combat::equip_refire::Install();
}

// The Vulkan extension window (#868): the device extensions libr15 requires stay inside the 128 entries it reads. A
// refused install is logged by GotHook and leaves the game's calls intact.
bool InstallVkExtWindowHook() noexcept {
    // Libr15's array of free GPU ranges has no bound check (#1759): a free that would overflow it leaks the range instead. Its
    // vk_free_guard_install line says whether it went in; a refused install leaves the game's Free as it is.
    nevr_quest::vk_free_guard::Install();
    // Libr15's Allocate does not read vkAllocateMemory's result (#2262): an allocation reported as made with no memory is refused,
    // so CreateDeviceResource never binds it. Its vk_alloc_check_install line says whether it went in.
    nevr_quest::vk_alloc_check::Install();
    return nevr_quest::vk_window::Install();
}

// The game never refuses a headset for its OS build number (#945). A refused install is logged by GotHook and by the
// hook's own line, and leaves the game's call intact.
bool InstallOsBuildGateHook() noexcept { return nevr_quest::os_build_gate::Install(); }

// The eye-buffer size libr15 creates its swap chain with (#943). A refused install is logged by GotHook and by the hook's
// own line, and leaves the game's calls intact.
bool RegisterTextureQualityCounters() noexcept {
    const bool quality = nevr_quest::texture_quality::RegisterCounters();
    const bool menu = nevr_quest::texture_menu::RegisterCounters();  // both are asked: one refusal must not hide the other
    return quality && menu;
}
// The eye-size hook, then the Texture Resolution control and the live apply (#1012), which need the eye-size hook installed:
// the control is offered only when it has answered for the first query (texture_menu_hook.h).
bool InstallTextureQualityHook(nevr_quest::texture_quality::Level level, bool fromConfig,
                               bool countersRegistered) noexcept {
    if (!nevr_quest::texture_quality::InstallIfCounted(level, fromConfig, countersRegistered)) return false;
    // A level chosen in the menu is written to the same config.yaml the key was read from.
    nevr_quest::texture_menu::SetConfigFile(nevr_quest::ConfigFilePath(sentinel::FilesDir()).c_str());
    return nevr_quest::texture_menu::Install(level, fromConfig);
}

// The render-configuration log (#1139): the VrApi slots it reads and the poller thread. A refused install is logged by GotHook
// and by the hook's own line, and leaves the game's calls intact.
bool InstallRenderConfigHook(nevr_quest::texture_quality::Level level, bool fromConfig) noexcept {
    return nevr_quest::render_config::Install(level, fromConfig);
}

// The resource request hook (#871, #1737 C5): installed in every build; only its per-request log lines are development builds only; a release build logs failed requests, rate limited
// (ResourceRequestLogEnabled, the `logLines` argument). A refused install is logged by GotHook and leaves the game's call intact.
bool ResourceRequestLogEnabled() noexcept { return nevr_build::kIsDev; }
bool RegisterResourceRequestCounters() noexcept { return nevr_quest::resource_request::RegisterCounters(); }
bool InstallResourceRequestLogHook(bool countersRegistered, bool logLines) noexcept {
    return nevr_quest::resource_request::InstallCounted(countersRegistered, logLines);
}

// The clock-level override (#928). It owns no slot: the render-configuration hook owns vrapi_SetClockLevels and asks the
// override which levels to call with. The counters are registered with the others, before the single StartReporter.
bool RegisterClockLevelsCounters() noexcept { return nevr_quest::clock_levels::RegisterCounters(); }
bool ArmClockLevelsHook(bool countersRegistered, bool overrideOn) noexcept {
    return nevr_quest::clock_levels::ArmIfCounted(countersRegistered, overrideOn);
}
// The rad provider in pnsovr's place (#1220): development builds only. A refused install is logged by GotHook and by the
// hook's own line, and leaves the game's provider in place.
bool PnsProviderEnabled() noexcept { return nevr_build::kIsDev; }
// The sign-in code goes to the run log in a development build only (#2927).
bool DeviceCodeLogEnabled() noexcept { return nevr_build::kIsDev; }
bool InstallPnsProviderHook() noexcept { return nevr_quest::pns_provider::Install(); }

// The CREATE GAME and JOIN VIA CODE cards (#966): a data-slot hook on the streaming reader's read-finished callback. A
// refused install is logged by GotHook and by the hook's own line, and leaves the game's calls intact.
bool InstallMenuCardsHook() noexcept {
  nevr_quest::menu_cards::SetCombatGate(&nevr_quest::combat::Active);  // the weapon-value merge runs in the combat variants only
  return nevr_quest::menu_cards::Install();
}

// The CREATE GAME / JOIN VIA CODE observer (#966, ADR 0017 S2) on libr15's MetricLog. A refused install is logged by GotHook and by
// the observer's own line, and leaves the game's call intact.
// The join's answer applier (#966 S4) is registered with the observer. It acts only while the invite service is on (the
// network.invite_codes feature), so with the feature off it takes no answers and logs nothing.
bool InstallWizardMetricHook() noexcept {
    const bool observer = nevr_quest::wizard_metric::Install();
    // A full frame dispatcher refuses the applier; the join then takes no answer, so the refusal is logged here.
    if (!nevr_quest_invite_join::RegisterAnswerApplier()) {
        sentinel::LogFields(sentinel::LogLevel::kWarn, "invite_answer_applier",
                            {{"tag", "NEVR.INVITE"}, {"result", "off"}, {"reason", "frame_work_full"}});
    }
    return observer;
}

// The game's main level for the plugins (#1106). The source and the frame work register once; a refused frame work is logged
// by main_level::Install, and the plugins then keep the level they were given at init.
bool InstallPluginMainLevel() noexcept { return nevr_quest::main_level::Install(); }

// The gate on the folded combat modules (#2170, combat/combat_active.h): the answer is made here, once the configuration is resolved, from
// the variant the constructor recorded, this build's kind and the configuration's combat.force. entry.cpp holds nevr_build::kIsDev.
void ResolveCombatActive(bool forceAsked) noexcept { nevr_quest::combat::Resolve(nevr_build::kIsDev, forceAsked); }

// The combat area's steps (#2171, combat/combat_install.h): each asks combat::Active() itself, so a call that reaches one in a process
// where combat does not run installs nothing and says so once.
bool CombatActive() noexcept { return nevr_quest::combat::Active(); }
bool InstallCombatEarly() noexcept { return nevr_quest::combat::InstallEarly().ran; }
bool InstallCombatNormal() noexcept { return nevr_quest::combat::InstallNormal().ran; }
void NoteCombatNotStarted(const char* reason) noexcept { nevr_quest::combat::NoteNormalNotStarted(reason); }
void NoteCombatProcessEnd() noexcept { nevr_quest::combat::NoteProcessEnd(); }
void LogCombatConfig(const nevr_quest::CombatConfig& config) noexcept {
  nevr_quest::combat::SetConfig(config);  // the modules' switches, read by the install steps that follow
  nevr_quest::combat::LogConfig(config);
}

// The sign-in prompt in the game's login-error text (#239). Passes the game's message through until
// token auth publishes a prompt; a refused install is logged by GotHook and leaves the call intact.
bool InstallLoginPromptHook(bool countersRegistered) noexcept {
    return nevr_quest::login_prompt::InstallIfCounted(countersRegistered);
}

// The login prompt's counters, written once at process exit (#1391).
void FlushLoginPromptCountersAtExit() noexcept { nevr_quest::login_prompt::FlushCountersAtExit(); }

// The title of the login-failed page (#1137): installed after the game maps the page's script library, so the
// post-load action asks again after each dlopen until it answers anything but kModuleNotLoaded. A refused install is
// logged by GotHook and by the hook's own line and leaves the game's constructor call intact.
sentinel::GotStatus InstallLoginTitleHook() noexcept { return nevr_quest::login_title::Install(); }

}  // namespace nevr_quest::integration

// The load-time entry (the ELF constructor, the marker and JNI_OnLoad) belongs to the sentinel alone. libnevr-runtime.so is built
// from these sources with NEVR_QUEST_RUNTIME_LIBRARY defined (sentinel/CMakeLists.txt, nevr_quest_runtime); it has no load-time
// entry, so this block is left out of it.
#ifndef NEVR_QUEST_RUNTIME_LIBRARY
namespace {

// The baseline runtime (piece shim-loads-baseline; src/quest/shim/runtime_load.h). The shim maps libnevr-runtime.so from the APK's
// native library folder and calls its initialize, which runs the constructor sequence this file used to call. The crash handler
// and the variant read stay here; the sequence and every hook it installs are in the runtime.
//
// kShimAnchor is an address inside this shared object: the folder that holds it is the folder the baseline is read from.
constexpr char kShimAnchor = 0;

// The runtime's log lines (NevrQuestLogFn, core/quest_runtime_abi.h) become sentinel records: the runtime's tag is the first field,
// its message the second when it has one, and each of its fields follows in order.
constexpr char kTagField[] = "tag";
constexpr char kMessageField[] = "message";
constexpr std::size_t kHeaderFields = 2;

sentinel::LogLevel RuntimeLevel(std::uint32_t level) noexcept {
  namespace rl = nevr_quest::runtime_load;
  switch (level) {
    case rl::kLogLevelDebug: return sentinel::LogLevel::kDebug;
    case rl::kLogLevelInfo: return sentinel::LogLevel::kInfo;
    case rl::kLogLevelWarning: return sentinel::LogLevel::kWarn;
    case rl::kLogLevelError: return sentinel::LogLevel::kError;
    default: return sentinel::LogLevel::kWarn;  // a level outside the range is a warning
  }
}

void RuntimeLog(std::uint32_t level, const char* tag, const char* event, const char* message,
                const NevrQuestLogField* fields, std::uint32_t count) {
  // A line the runtime's Emit forwarded (sentinel_log.cpp): it was formatted over there, so it is written through this copy's Emit and
  // reaches the log as a line the shim wrote itself.
  if (event != nullptr && std::strcmp(event, sentinel::kEmitHostEvent) == 0 && count == 1 && fields[0].key != nullptr &&
      std::strcmp(fields[0].key, sentinel::kEmitHostField) == 0 && fields[0].value != nullptr) {
    nevr_quest::LogLevel mapped = nevr_quest::LogLevel::kInfo;
    if (level == nevr_quest::runtime_load::kLogLevelWarning) mapped = nevr_quest::LogLevel::kWarn;
    if (level == nevr_quest::runtime_load::kLogLevelError) mapped = nevr_quest::LogLevel::kError;
    sentinel::EmitNoThrow(mapped, fields[0].value);  // this file is built without exceptions: EmitNoThrow keeps a failure inside it
    return;
  }
  std::vector<sentinel::LogField> list;
  list.reserve(static_cast<std::size_t>(count) + kHeaderFields);
  // A record with no tag of its own gets none here, so the sentinel's own tag stands (sentinel_log.cpp FormatDiskLogLine).
  if (tag != nullptr && tag[0] != '\0') list.emplace_back(kTagField, tag);
  if (message != nullptr) list.emplace_back(kMessageField, message);
  for (std::uint32_t i = 0; i < count; ++i) {
    if (fields[i].key != nullptr) list.emplace_back(fields[i].key, fields[i].value);
  }
  sentinel::LogFieldList(RuntimeLevel(level), event != nullptr ? event : "", list.data(), list.size());
}

// Starts the baseline with the values the shim has at this point. The libr15 base is known once the dynamic linker has mapped
// libr15.so; without it the runtime is not called and the start's record says why (host_context_refused).
void StartRuntime(std::uint32_t variant) {
  nevr_quest::runtime_load::HostInputs host;
  sentinel::ElfImage libr15;
  host.libr15_base = sentinel::FindLoadedImage(sentinel::pinned::kLibR15, &libr15)
                         ? reinterpret_cast<const void*>(libr15.base)
                         : nullptr;
  host.libr15_build_id = sentinel::pinned::LibR15PatchedBuildId();
  host.shim_version = nevr_build::kVersion;
  host.variant = variant;
  host.log = &RuntimeLog;
  // The update start (update_start.h) runs first: it swaps a staged runtime in and judges a pending one, then loads what it chose.
  // With no update folder it loads the baseline, as this function did before the update start existed.
  nevr_quest::update_start::Inputs inputs;
  inputs.root = nevr_quest::update_root::Resolve();
  inputs.in_shim = &kShimAnchor;
  inputs.host = host;
  const nevr_quest::update_start::Result start = nevr_quest::update_start::Start(inputs);
  // A release whose initialize failed: the process ends with the stop code, and game_stop is already in the log.
  if (start.stop) _exit(nevr_quest::update_start::kUpdateFailedExitCode);
  if (start.outcome == nevr_quest::runtime_load::Outcome::kLoaded) {
    // The versions record: the shim's version and the loaded runtime's, apart. The APK's versionCode is read at android_main
    // (update_root.h), so it is not part of this record.
    nevr_quest::update_root::VersionsFacts facts;
    facts.host_version = host.shim_version;
    const char* runtimeVersion = nevr_quest::runtime_load::LoadedRuntimeVersion();
    facts.runtime_version = runtimeVersion[0] != '\0' ? runtimeVersion : nevr_quest::update_root::kUnknownValue;
    facts.runtime_path = start.origin == nevr_quest::update_start::Origin::kUpdate
                             ? start.path
                             : std::string(nevr_quest::runtime_load::kBaselineFileName);
    nevr_quest::update_root::LogVersions(facts);
  }
}

}  // namespace

extern "C" {

// Ground-truth marker export: proves our code is in the artifact (BAC-2).
__attribute__((visibility("default")))
const char* nevr_sentinel_marker() {
    return "nevr-quest-sentinel v1 (libovrplatformloader hijack, breakpad)";
}

// Earliest reachable hook: runs while the dynamic linker resolves libr15's
// DT_NEEDED closure, before libr15's JNI_OnLoad / ANativeActivity_onCreate.
__attribute__((constructor))
static void nevr_sentinel_ctor() {
    // The crash handlers first (#1689): a crash anywhere below, the begin record and the UI looper capture included, leaves a
    // report the next start sends. Arm is idempotent, and does nothing in the runtime library's copy of these sources.
    sentinel::Arm();
    // The crash-first hooks go in here, after Arm: they consult the signal table Arm installs (sentinel.cpp), and the shim owns that
    // table, so the shim installs the hooks that read it. The runtime's InstallCrashFirst step installs none (production_steps.cpp).
    const bool crashFirst = nevr_quest::integration::InstallCrashFirstHook();
    sentinel::LogFields(crashFirst ? sentinel::LogLevel::kInfo : sentinel::LogLevel::kWarn, "crash_first_shim",
                        {{"tag", "NEVR.HOST"}, {"result", crashFirst ? "installed" : "refused"}});
    // The variant the repack stamped beside this library (#2170, build_variant.h), read before the first line so that line names it. A
    // stamp that is missing, unreadable or wrong is no variant; the begin record says which. The runtime takes the word from the
    // host context when it initializes (StartRuntime).
    const nevr_quest::build_variant::Stamp variant = nevr_quest::build_variant::ReadOwnStamp();
    // The crash report names the build too (core/crash_report.h, ADR 0040 rule 2): its `build:` line is set now, so a crash anywhere below carries it.
    char buildText[nevr_crash::kBuildBytes];
    std::snprintf(buildText, sizeof(buildText), "version=%s kind=%s variant=%s", nevr_build::kVersion,
                  nevr_build::kIsDev ? "dev" : "release", nevr_quest::build_variant::VariantName(variant.variant));
    nevr_crash::SetBuild(buildText);
    nevr_quest::integration::LogConstructorBegin(nevr_build::kVersion, nevr_build::kCommit,
                                                      nevr_build::kIsDev ? "dev" : "release", variant);
    // The runtime (piece shim-loads-baseline): the baseline libnevr-runtime.so runs the constructor sequence (integration/ctor_sequence.h:
    // crash reporter, configuration, counters, the reporter start, then each hook gated by its feature switch). Its initialize is called
    // on this thread, inside this constructor, as the sequence was.
    StartRuntime(static_cast<std::uint32_t>(variant.variant));
}

// Belt-and-suspenders: if anything System.loadLibrary's this by name, arm here
// too. (Under DT_NEEDED loading the runtime does not auto-call this.)
JNIEXPORT jint JNI_OnLoad(JavaVM* /*vm*/, void* /*reserved*/) {
    sentinel::Arm();
    return JNI_VERSION_1_6;
}

}  // extern "C"
#endif  // NEVR_QUEST_RUNTIME_LIBRARY
