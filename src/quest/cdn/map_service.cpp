#include "quest/cdn/map_service.h"

#include <time.h>

#include <atomic>
#include <chrono>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "core/config_alias.h"
#include "core/map_channel.h"
#include "core/map_grant_ledger.h"
#include "core/map_request.h"
#include "core/map_request_serve.h"
#include "core/map_session_pin.h"
#include "core/resource_set_registry.h"
#include "cdn/posix_map_fs.h"
#include "quest/cdn/map_pin_game.h"
#include "quest/sentinel/hook_log.h"
#include "quest/sentinel/map_sets.h"
#include "quest/sentinel/process_end_hook.h"
#include "quest/sentinel/resource_request_hook.h"

// The process end's map stop runs inside the hook's before-exit budget; a wait as long as the budget would let the hook's _exit cut the
// report that follows it and the stop's own map_stop record.
static_assert(nevr_quest::maps::kProcessEndStopWait.count() < nevr_quest::process_end::kFlushBudgetMs,
              "the process end's map stop must leave the before-exit budget room for the report");

namespace nevr_quest::maps {

namespace {

constexpr std::uint32_t kPollMs = 50;

std::atomic<bool> g_started{false};
// The grants the next mount's observer decides and takes (core/map_grant_ledger.h, the PC's ledger too): the boot's, written by Start
// before the mount thread exists, then each request's and pass's, written on the worker's thread, where the observer runs.
nevr_map_channel::GrantLedger& g_ledger() {
  static nevr_map_channel::GrantLedger instance;  // function-local: no load-time initializer in the sentinel (tools/check_quest_static_init.sh)
  return instance;
}

std::string JoinOwners(const std::vector<std::string>& owners) {
  std::string text;
  for (const std::string& owner : owners) text += (text.empty() ? "" : ",") + owner;
  return text.empty() ? "-" : text;
}

void OnMount(const nevr_resource_sets::MountReport& report) {
  // This mount decides every grant not yet decided, and takes them: a later mount is told only the grants made after it (#2764).
  // No set of the Quest's waits past a running mount (grants and mounts run on one thread), so the plain Take hands over every grant.
  const MountOutcome outcome = ApplyMount(g_ledger().Take().granted, report);
  // The registry's mount completed: a join held for one of these maps replays its level load (a no-op until the Quest installs a hold).
  std::vector<std::string> mounted_ids;  // the outcome names owners ("map:<id>"); the session pin keys its maps by id
  for (const std::string& owner : outcome.mounted) mounted_ids.push_back(nevr_resource_sets::MapIdOfOwner(owner));
  nevr_map_session_pin::NoteMapsMounted(mounted_ids);
  // A set this mount refused is never served this run: a join held for that map leaves now (a no-op until the Quest installs a hold).
  const std::vector<std::string> refused = nevr_resource_sets::RefusedMapIds(report);
  nevr_map_session_pin::NoteMapsRefused(refused);
  sentinel::LogFields(outcome.withdrawn.empty() ? sentinel::LogLevel::kInfo : sentinel::LogLevel::kWarn, "map_summary",
                      {{"stage", "mount"},
                       {"mounted", outcome.mounted.size()},
                       {"withdrawn", JoinOwners(outcome.withdrawn).c_str()},
                       {"armed", outcome.armed},
                       {"refused", JoinOwners(refused).c_str()}});
}

struct State {
  nevr_cdn::Env* env = nullptr;
  PosixMapFs fs;
  std::unique_ptr<nevr_map_channel::Channel> channel;
  std::unique_ptr<QuestMounter> mounter;  // the boot's cache mount keeps a reference to it, so it lives as long as the state
  std::unique_ptr<nevr_maps::MapRequests> requests;  // the sessions' requests (core/map_request.h); the seams call into it for the process
  std::unique_ptr<nevr_map_channel::FetchWorker> worker;  // one pass, then parked until a request (core/map_channel.h)
  std::atomic<nevr_map_channel::FetchWorker*> worker_ptr{nullptr};  // set before the worker starts, so a request from then on wakes it
  // The run's first mount of map sets, tried at each pass and before each request's mount until it runs or a stop abandons it (#2764);
  // only the worker's thread uses it.
  nevr_map_channel::FirstMountGate first_mount;
};

// The running channel's state for Stop: published by Start once its worker runs; null when the channel never ran.
std::atomic<State*> g_state{nullptr};

// A seam's answer, or none when the platform gave no such seam.
std::vector<std::string> Ask(const std::function<std::vector<std::string>()>& seam) {
  return seam ? seam() : std::vector<std::string>();
}

}  // namespace

nevr_maps::ChannelConfig MakeChannelConfig(const std::string& cache_dir) {
  nevr_maps::ChannelConfig c;
  c.dir = cache_dir;
  c.platform = nevr_maps::kPlatformQuest;
  c.mount_on_demand = nevr_maps::MountOnDemandFor(/*is_server=*/false);  // the Quest has no dedicated server
  return c;
}

std::string NowUtc() {
  const time_t now = ::time(nullptr);
  struct tm utc {};
  ::gmtime_r(&now, &utc);
  char text[24];
  ::strftime(text, sizeof(text), "%Y-%m-%dT%H:%M:%SZ", &utc);
  return text;
}

namespace {

// The game's stock lookup as a StockView; `context` must outlive the call it is used in.
struct HasContext {
  bool (*has)(std::uint64_t type, std::uint64_t name);
};
nevr_resource_sets::StockView StockOf(HasContext* context, std::uint64_t records) {
  nevr_resource_sets::StockView stock;
  stock.has = [](void* ctx, std::uint64_t type, std::uint64_t name) { return static_cast<HasContext*>(ctx)->has(type, name); };
  stock.ctx = context;
  stock.records = records;
  return stock;
}

}  // namespace

namespace {

// One attempt at the run's first mount through `gate` (FirstMountGate), with the Quest's records: deferred or abandoned.
bool AttemptFirstMount(nevr_map_channel::FirstMountGate& gate, std::uint64_t (*records)(), bool (*has)(std::uint64_t type, std::uint64_t name),
                       void (*publish)(const nevr_shadow::Shadow*), std::uint32_t wait_ms, const std::function<bool()>& keep_going) {
  bool mounted = false;
  gate.Attempt(
      records, keep_going, [](std::uint32_t ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }, wait_ms, kPollMs,
      [&] {
        HasContext context{has};
        mounted = map_sets::Mount(StockOf(&context, records()), publish).sets != 0;
      },
      [](const nevr_map_channel::ManifestWait& w, unsigned attempt) {
        sentinel::LogFields(sentinel::LogLevel::kWarn, "maps_mount",
                            {{"result", "deferred"},
                             {"waited_ms", w.waited_ms},
                             {"attempt", attempt},
                             {"consequence",
                              "the game's manifest is not built yet: no downloaded map is served until it is; the next pass or a session's "
                              "request waits for it again"}});
      },
      [](const nevr_map_channel::ManifestWait& w) {
        sentinel::LogFields(sentinel::LogLevel::kWarn, "maps_mount",
                            {{"result", "abandoned"},
                             {"waited_ms", w.waited_ms},
                             {"consequence", "the process is stopping: no downloaded map is served this run"}});
        map_sets::Abandon();
      });
  return mounted;
}

}  // namespace

bool MountWhenManifestReady(std::uint64_t (*records)(), bool (*has)(std::uint64_t type, std::uint64_t name),
                            void (*publish)(const nevr_shadow::Shadow*), std::uint32_t wait_ms,
                            const std::function<bool()>& keep_going) {
  nevr_map_channel::FirstMountGate once;
  return AttemptFirstMount(once, records, has, publish, wait_ms, keep_going);
}

bool MountLaterNow(std::uint64_t (*records)(), bool (*has)(std::uint64_t type, std::uint64_t name),
                   void (*publish)(const nevr_shadow::Shadow*)) {
  const std::uint64_t count = records();
  if (count == 0) return false;
  HasContext context{has};
  return map_sets::MountLater(StockOf(&context, count), publish).sets != 0;
}

// The run's first mount of map sets, if it has not run yet: one attempt, which waits at most kManifestWaitMs (AttemptFirstMount).
void EnsureFirstMount(State* state, const std::function<bool()>& keep_going) {
  if (state->first_mount.Settled()) return;
  AttemptFirstMount(state->first_mount, &resource_request::GameManifestRecords, &resource_request::GameManifestHolds,
                    &resource_request::PublishMapSets, kManifestWaitMs, keep_going);
}

// The worker's mount of the groups a pass or a request stored (ADR 0048 decision 16), on this thread: the cache mount grants each map's
// set, the registry mounts it beside the earlier ones and the resolver is given the one new shadow. `asked` limits the mount under
// mount_on_demand (ChannelConfig), as on the PC.
nevr_maps::MountReport MountGranted(State* state, const std::vector<std::string>& groups, const std::vector<std::string>& asked) {
  const nevr_maps::MountReport mounted = state->channel->MountGroups(groups, NowUtc(), asked);
  nevr_map_session_pin::NoteMapsGranted(mounted);  // the pins wait for the registry's mount (NoteMapsMounted)
  // The next mount decides this grant, with every earlier one no mount has decided yet (#2764).
  g_ledger().Grant(mounted);
  nevr_config_alias::InstallIfStaged();
  // A request may come before the first mount ran (the game's manifest was not built at the last attempt): it waits for it again, so the
  // set it just registered is taken by that first mount; once the first mount ran, the later mount takes it. The channel's stop ends
  // that wait (UntilRequestsStop), so a stop at process end abandons the registration as the pass's own wait does.
  EnsureFirstMount(state, nevr_map_channel::UntilRequestsStop(*state->requests));
  MountLaterNow(&resource_request::GameManifestRecords, &resource_request::GameManifestHolds, &resource_request::PublishMapSets);
  return mounted;
}

// The edge's mount of a group's asked ids and its listing for the pin: the served requests' mount (ServeSessionRequests) and the light
// job's (ServeMountOnly) are the same.
nevr_map_channel::GroupMount GroupMountOf(State* state) {
  return [state](const std::string& group, const std::vector<std::string>& asked) { return MountGranted(state, {group}, asked); };
}
nevr_map_channel::GroupListing GroupListingOf(State* state) {
  return [state](const std::string& group) { return state->channel->ListGroups({group}, NowUtc()); };
}

bool Start(nevr_cdn::Env* env, const nevr_map_channel::Settings& settings, nevr_maps::Deriver* deriver) noexcept {
  if (env == nullptr || g_started.exchange(true)) {
    sentinel::LogFields(sentinel::LogLevel::kWarn, "maps_start",
                        {{"result", "refused"}, {"reason", env == nullptr ? "no_env" : "already_started"}});
    return false;
  }
  // Never freed: the worker below and the mounted sets outlive every caller.
  State* const state = new State();
  state->env = env;
  state->channel = std::make_unique<nevr_map_channel::Channel>(MakeChannelConfig(), settings);
  // The score waiver is installed only when the channel runs: a run that does not run has no map script to answer for.
  const bool runs = state->channel->start() == nevr_map_channel::Start::kRun;
  if (runs) nevr_resource_sets::SetScriptWaiver(&HoldsMapScript);
  state->mounter = std::make_unique<QuestMounter>(/*signed_only=*/false);
  const nevr_map_channel::BootResult& boot = state->channel->Boot(*env, state->fs, *state->mounter, deriver, NowUtc(), {});
  if (boot.start != nevr_map_channel::Start::kRun) {
    return false;  // the core logged why (not_configured or the refusal); nothing was granted, no thread starts
  }
  g_ledger().Grant(boot.report);
  nevr_map_session_pin::NoteMapsGranted(boot.report);  // the pins wait for the registry's mount (NoteMapsMounted)
  // A session success asks for its group, and the session pin for a map of it the Quest lacks: both land in the request entry, which
  // the worker serves below (core/map_request.h, the PC's InstallClientRequests). The pin reads the boot's view until a pass lists more.
  state->requests = std::make_unique<nevr_maps::MapRequests>(*env);
  nevr_maps::InstallRequestSeams(state->requests.get());
  nevr_map_channel::PublishBootView(boot.report, &nevr_map_session_pin::SetChannelView);
  pin::InstallTick();
  map_sets::SetMountObserver(&OnMount);
  nevr_config_alias::InstallIfStaged();
  sentinel::LogFields(sentinel::LogLevel::kInfo, "maps_start",
                      {{"result", "started"},
                       {"mounted", boot.report.mounted.size()},
                       {"deferred", boot.report.deferred.size()}});
  // The worker's pass: the first mount's attempt (until it has run, EnsureFirstMount), the session requests, then the background pass over the groups the cache holds.
  // A request's fetch is on demand (only the map it asked for, and the held maps are updated), and its group is listed after it, so the
  // pin's view names what arrived and what plays after the next start (the map sets mount once per run: quest/sentinel/map_sets.h).
  // Like the PC's, the worker keeps the core's gap between extra passes (kExtraFetchGapMs).
  nevr_map_channel::FetchWorker::Pass pass = [state, deriver](const std::function<bool()>& keep_going) {
    EnsureFirstMount(state, keep_going);
    const nevr_map_channel::GroupFetch fetch = [state, deriver, &keep_going](const std::string& group,
                                                                             const nevr_maps::FetchScope& scope) {
      return nevr_maps::FetchGroup(*state->env, state->fs, state->channel->config(), group, state->channel->TakeDeferred(), deriver, NowUtc(),
                                   keep_going, nullptr, scope);
    };
    // A map a request fetched mounts in this run (the core decides it, ServeSessionRequests), through the same MountGranted as the
    // post-pass block below.
    nevr_map_channel::ServeSessionRequests(*state->requests, fetch, GroupListingOf(state), &nevr_map_session_pin::SetChannelView, keep_going,
                                           GroupMountOf(state));
    const nevr_map_channel::Seams seams = nevr_map_channel::RecordedGroupSeams(*state->env, state->channel->config().dir);
    const std::vector<std::string> groups = nevr_map_channel::FetchGroups(Ask(seams.recorded_groups));
    const std::vector<nevr_maps::FetchReport> reports = state->channel->FetchPass(*state->env, state->fs, deriver, groups, NowUtc(), keep_going);
    // What the pass stored mounts in this run (ADR 0048 decision 16), on this thread: the cache mount grants each map's set, the
    // registry mounts it beside the earlier ones and the resolver is given the one new shadow.
    const std::vector<std::string> stored = nevr_map_channel::StoredGroupsToMount(reports, state->channel->config().mount_on_demand);
    if (stored.empty()) return;
    MountGranted(state, stored, {});
  };
  state->worker = std::make_unique<nevr_map_channel::FetchWorker>(std::move(pass), [state] { return state->env->NowMs(); });
  // A request for a map stored at the listed version is a mount with no fetch: the light job runs it at once, whatever the gap says.
  state->worker->SetLight([state] {
    nevr_map_channel::ServeMountOnly(*state->requests, GroupMountOf(state), GroupListingOf(state), &nevr_map_session_pin::SetChannelView);
  });
  state->requests->SetWakeLight([state] {
    if (nevr_map_channel::FetchWorker* const worker = state->worker_ptr.load()) worker->RequestLight();
  });
  // The wake is set before the worker starts: a request queued from here on is taken by the first pass, or its wake reaches a started worker.
  // A request's fetch keeps every map this run mounted, as the background pass does.
  state->requests->SetInUse([state] { return state->channel->MountedIds(); });
  state->requests->SetWake([state] {
    if (nevr_map_channel::FetchWorker* const worker = state->worker_ptr.load()) worker->Request();  // a refused one still gets a pass when the gap ends
  });
  state->worker_ptr.store(state->worker.get());
  state->worker->Start();
  g_state.store(state);
  return true;
}

void Stop(std::chrono::milliseconds wait) noexcept {
  State* const state = g_state.load();
  if (state == nullptr) return;
  // The core's stop, shared with the PC's StopFetch (core/map_channel.h StopChannel): the requests first, then the worker.
  if (!nevr_map_channel::StopChannel(state->requests.get(), state->worker.get(), &state->worker_ptr, wait)) {
    sentinel::LogFields(sentinel::LogLevel::kWarn, "map_stop",
                        {{"reason", "join_timeout"}, {"consequence", "the fetch ends at its next transfer bound"}});
  }
}

}  // namespace nevr_quest::maps
