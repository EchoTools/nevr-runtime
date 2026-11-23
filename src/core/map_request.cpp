#include "core/map_request.h"

#include <atomic>

#include "core/map_groups.h"
#include "core/map_manifest.h"
#include "core/map_session_pin.h"

namespace nevr_maps {

std::string RequestConsequence(const FetchReport& report, bool named_map) {
  const std::string& reason = report.reason;
  if (report.outcome != FetchOutcome::kFailed) {
    // What this request's mount did (report.mounted_now, report.superseded): a map that mounts now, and a map this run already mounts at
    // another version, which keeps that version until the game starts again.
    const bool mounts_now = !report.mounted_now.empty();
    const bool at_next_start = !report.superseded.empty();
    if (mounts_now && at_next_start) {
      return "a new map mounts during this run: join the session again when it is ready; an update to a map you already have " +
             std::string(nevr_map_session_pin::kAppliesAtNextStartClause);
    }
    if (mounts_now) return "the map is stored and mounts during this run: join the session again when it is ready";
    if (at_next_start) return "the update is stored and " + std::string(nevr_map_session_pin::kAppliesAtNextStartClause);
    if (!named_map) return "the maps you hold of this group are the current versions";
    return "your copy is the current version: a server running another version cannot be joined until it updates";
  }
  if (reason == "not_listed") {
    return "this map is not in your lobby group's map list (the channel does not offer this map now): a player pulls only the maps its "
           "group offers, and an old version is never "
           "fetched, so it cannot be played";
  }
  if (reason == "cancelled" || reason == "stopped") return "the game is closing: nothing more is fetched";
  if (reason == "no_session_group") return "no lobby group is known for this session, so the map cannot be asked for";
  if (reason == "bad_group" || reason == "bad_id") return "the session named an id that is not valid: nothing is fetched";
  return "the map could not be fetched: an old copy is never loaded in its place, and the next request tries again";
}

bool MapRequests::RequestGroup(const std::string& group, std::string* reason) {
  if (IsPathSafeGroupId(group)) {
    std::lock_guard<std::mutex> lock(mutex_);
    session_group_ = group;
  }
  return Queue(group, std::string(), reason);
}

bool MapRequests::RequestMap(const std::string& id, std::string* reason) {
  const std::string group = SessionGroup();
  if (!IsValidMapId(id)) {
    *reason = "bad_id";
  } else if (group.empty()) {
    *reason = "no_session_group";
  } else if (nevr_map_session_pin::CachedMapAwaitsMount(id)) {
    return QueueMountOnly(group, id, reason);
  } else {
    return Queue(group, id, reason);
  }
  Refused(group, id, *reason);
  return false;
}

// A map the cache holds at the listed version needs its mount only: no fetch, so no gap (FetchWorker::RequestLight) and no download.
// The group's own request (RequestGroup) still goes the gated way and checks the manifest for updates.
bool MapRequests::QueueMountOnly(const std::string& group, const std::string& id, std::string* reason) {
  if (stopped_.load()) {
    *reason = "stopped";
    Refused(group, id, *reason);
    return false;
  }
  Wake wake;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    mount_only_[group].insert(id);
    wake = wake_light_;
  }
  env_.Event(nevr_cdn::EventLevel::kInfo, "map_request",
             {{"outcome", "cached"},
              {"group", group},
              {"id", id},
              {"reason", "mount_only"},
              {"consequence", "your copy is stored at the listed version: it mounts during this run, with no download"}});
  if (wake) wake();
  return true;
}

MapRequests::MountOnly MapRequests::TakeMountOnly() {
  MountOnly taken;
  std::lock_guard<std::mutex> lock(mutex_);
  for (auto& entry : mount_only_) taken.emplace_back(entry.first, std::vector<std::string>(entry.second.begin(), entry.second.end()));
  mount_only_.clear();
  return taken;
}

void MapRequests::SetInUse(InUse in_use) {
  std::lock_guard<std::mutex> lock(mutex_);
  in_use_ = std::move(in_use);
}

void MapRequests::SetWakeLight(Wake wake) {
  std::lock_guard<std::mutex> lock(mutex_);
  wake_light_ = std::move(wake);
}

bool MapRequests::Queue(const std::string& group, const std::string& id, std::string* reason) {
  if (!id.empty()) {
    std::lock_guard<std::mutex> lock(mutex_);
    ids_[group].insert(id);
  }
  nevr_cdn::Env& env = env_;
  const bool queued = queue_.Request(
      group,
      [&env, group, id](const FetchReport& group_report) {
        // A named map is answered by its own part of the pass (ReportForMap); a group request by the pass.
        const FetchReport report = id.empty() ? group_report : ReportForMap(group_report, id);
        const bool failed = report.outcome == FetchOutcome::kFailed;
        env.Event(failed ? nevr_cdn::EventLevel::kWarn : nevr_cdn::EventLevel::kInfo, "map_request",
                  {{"outcome", FetchOutcomeName(report.outcome)},
                   {"group", group},
                   {"id", id.empty() ? std::string("-") : id},
                   {"reason", report.reason.empty() ? std::string("-") : report.reason},
                   {"consequence", RequestConsequence(report, !id.empty())}});
      },
      reason);
  if (!queued) {
    Refused(group, id, *reason);
    return false;
  }
  WakeWorker();
  return true;
}

void MapRequests::Refused(const std::string& group, const std::string& id, const std::string& reason) {
  FetchReport refused;
  refused.reason = reason;
  env_.Event(nevr_cdn::EventLevel::kWarn, "map_request",
             {{"outcome", "refused"},
              {"group", IsPathSafeGroupId(group) ? group : std::string("-")},
              {"id", IsValidMapId(id) ? id : std::string("-")},
              {"reason", reason},
              {"consequence", RequestConsequence(refused, !id.empty())}});
}

bool MapRequests::RunNext(const Fetch& fetch) {
  return queue_.RunNext([&](const std::string& group) {
    FetchScope scope;
    scope.on_demand = true;
    InUse in_use;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      in_use = in_use_;
      const auto asked = ids_.find(group);
      if (asked != ids_.end()) {
        scope.ids.assign(asked->second.begin(), asked->second.end());
        ids_.erase(asked);
      }
    }
    // A map this run mounted is never evicted by a request's fetch (FetchScope::in_use): the game reads its files.
    if (in_use) scope.in_use = in_use();
    FetchReport report = fetch(group, scope);
    // A join held for a named map leaves at once when that map failed, instead of waiting out its timeout (core/map_session_pin.h).
    // Another map's failure in the same pass fails no hold: the map that stored mounts (MountsWhatStored).
    for (const std::string& id : scope.ids) {
      const FetchReport own = ReportForMap(report, id);
      if (own.outcome == FetchOutcome::kFailed) nevr_map_session_pin::NoteFetchFailed(id, RequestConsequence(own, true));
    }
    return report;
  });
}

void MapRequests::SetWake(Wake wake) {
  std::lock_guard<std::mutex> lock(mutex_);
  wake_ = std::move(wake);
}

void MapRequests::WakeWorker() {
  Wake wake;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    wake = wake_;
  }
  if (wake) wake();
}

void MapRequests::Stop() {
  stopped_.store(true);
  queue_.Stop();
}

std::string MapRequests::SessionGroup() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return session_group_;
}

namespace {

// The one installed entry, for the seams that take a plain function. Set and read through atomics: a session's request and the
// worker never see a half-installed entry.
std::atomic<MapRequests*> g_requests{nullptr};

void SessionGroupThunk(const std::string& group) {
  MapRequests* requests = g_requests.load(std::memory_order_acquire);
  std::string reason;
  if (requests != nullptr) requests->RequestGroup(group, &reason);
}

void FetchMapThunk(const std::string& id) {
  MapRequests* requests = g_requests.load(std::memory_order_acquire);
  std::string reason;
  if (requests != nullptr) requests->RequestMap(id, &reason);
}

}  // namespace

void InstallRequestSeams(MapRequests* requests) {
  g_requests.store(requests, std::memory_order_release);
  SetSessionGroupRequest(requests != nullptr ? &SessionGroupThunk : nullptr);
  nevr_map_session_pin::SetFetchRequest(requests != nullptr ? &FetchMapThunk : nullptr);
}

}  // namespace nevr_maps
