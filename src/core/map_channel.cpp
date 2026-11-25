// The custom-map channel's start (map_channel.h): the settings rules, the start decision, the source ordering, the boot mount, the
// background pass and the worker thread. Platform-free: no Win32, no POSIX, no Log(); every record goes through Env::Event.
#include "core/map_channel.h"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <mutex>
#include <set>
#include <utility>

#include "core/map_groups.h"
#include "core/map_request.h"
#include "nevr/yaml_config.h"  // yaml_parse_decimal: the one reader of config integers (BootBudgetMs, #2801)

namespace nevr_map_channel {

namespace {

std::string Trim(const std::string& text) {
  const std::size_t from = text.find_first_not_of(" \t\r\n");
  if (from == std::string::npos) return std::string();
  const std::size_t to = text.find_last_not_of(" \t\r\n");
  return text.substr(from, to - from + 1);
}

// One key from one item of a list. The item may be a whole .pub file (its untrusted comment line and its key line).
bool ParseKeyItem(const std::string& text, nevr_maps::PinnedKey* out) {
  *out = nevr_maps::PinnedKey{};
  return nevr_minisign::ParsePublicKeyText(text, &out->key);
}

// Reads one key list into `keys` (official-trust, never compiled, or author keys). False with the refusal in `s` on a key that
// does not parse.
bool ReadKeys(const std::vector<std::string>& items, const char* config_key, bool official, std::vector<nevr_maps::PinnedKey>* keys,
              Settings* s) {
  std::size_t index = 0;
  for (const std::string& raw : items) {
    const std::string item = Trim(raw);
    if (item.empty()) continue;
    nevr_maps::PinnedKey key;
    if (!ParseKeyItem(item, &key)) {
      s->reason = "bad_key";
      s->detail = std::string(config_key) + "[" + std::to_string(index) + "]";
      return false;
    }
    key.official = official;
    key.compiled = false;
    keys->push_back(key);
    ++index;
  }
  return true;
}

// maps.boot_budget_ms: a whole number of milliseconds from 0 to UINT32's maximum. Any other value (a sign, text past the range,
// no digit) is the default, 0: no limit. The value is read wide and range-checked before the cast, so a value out of range is
// refused, never cut into it (#2801).
constexpr std::uint32_t kNoBootLimit = 0;
constexpr long long kBootBudgetMax = std::numeric_limits<std::uint32_t>::max();

std::uint32_t BootBudgetMs(const std::string& text) {
  long long value = 0;
  if (!yaml_parse_decimal(text, value) || value < 0 || value > kBootBudgetMax) return kNoBootLimit;
  return static_cast<std::uint32_t>(value);
}

}  // namespace

const std::vector<nevr_maps::PinnedKey>& CompiledOfficialKeys() {
  static const std::vector<nevr_maps::PinnedKey> keys;  // ADR 0048 decision 12: none until the official key is chosen
  return keys;
}

std::vector<std::string> SplitCsv(const std::string& text) {
  std::vector<std::string> out;
  std::size_t from = 0;
  while (from <= text.size()) {
    const std::size_t comma = std::min(text.find(',', from), text.size());
    std::string item = Trim(text.substr(from, comma - from));
    if (!item.empty()) out.push_back(std::move(item));
    from = comma + 1;
  }
  return out;
}

Settings ReadSettings(const ScalarLookup& value, const ListLookup& list, const std::vector<nevr_maps::PinnedKey>& compiled) {
  Settings s;
  std::string base = Trim(value("maps_base_url"));
  if (base.empty()) {
    s.reason = "not_configured";  // nothing else is read: no key is parsed, no limit is taken
    return s;
  }
  if (base.back() != '/') base += '/';
  s.base_url = base;
  s.channel = Trim(value("maps_channel"));
  s.boot_budget_ms = BootBudgetMs(value("maps_boot_budget_ms"));

  std::vector<nevr_maps::PinnedKey> configured_official, author;
  if (!ReadKeys(list("maps_official_keys"), "maps.official_keys", true, &configured_official, &s) ||
      !ReadKeys(list("maps_trusted_keys"), "maps.trusted_keys", false, &author, &s)) {
    return s;
  }
  const bool any_official = !compiled.empty() || !configured_official.empty();
  if (any_official && !author.empty()) {
    s.reason = "mixed_keys";
    s.detail = "official and author keys are never trusted for one base_url (ADR 0048 decision 3)";
    return s;
  }
  for (const nevr_maps::PinnedKey& key : compiled) {
    nevr_maps::PinnedKey k = key;
    k.official = true;
    k.compiled = true;
    s.keys.push_back(k);
  }
  s.keys.insert(s.keys.end(), configured_official.begin(), configured_official.end());
  s.keys.insert(s.keys.end(), author.begin(), author.end());
  return s;
}

Start DecideStart(const Settings& settings) {
  if (settings.reason == "not_configured") return Start::kOff;
  return settings.reason.empty() ? Start::kRun : Start::kRefused;
}

std::vector<std::string> FetchGroups(const std::vector<std::string>& recorded) {
  std::vector<std::string> groups;
  for (const std::string& group : recorded) {
    if (!nevr_maps::IsPathSafeGroupId(group)) continue;
    if (std::find(groups.begin(), groups.end(), group) != groups.end()) continue;
    groups.push_back(group);
  }
  return groups;
}

std::vector<std::string> LocalShadowIds(const std::vector<std::string>& local_ids) {
  std::set<std::string> sorted(local_ids.begin(), local_ids.end());
  return std::vector<std::string>(sorted.begin(), sorted.end());
}

Seams NoSeams() { return Seams{}; }

namespace {

// The groups the session pin requested this run, latest first. A fixed bound: a request is taken on the game's thread, and it
// neither allocates nor throws. A slot holds one id, which IsPathSafeGroupId bounds by kGroupIdMaxBytes.
constexpr std::size_t kRequestedGroupSlots = 8;

struct RequestedGroupSlot {
  std::size_t length = 0;
  char text[nevr_maps::kGroupIdMaxBytes] = {};
};

struct RequestList {
  std::mutex mutex;
  RequestedGroupSlot slots[kRequestedGroupSlots];
  std::size_t count = 0;
};

RequestList& Requests() {
  static RequestList list;  // function-local: no static initialisation order to depend on
  return list;
}

bool SameSlot(const RequestedGroupSlot& slot, const std::string& group) {
  return slot.length == group.size() && std::equal(group.begin(), group.end(), slot.text);
}

}  // namespace

void ArmSessionGroupRequest() { nevr_maps::SetSessionGroupRequest(&RecordRequestedGroup); }

void RecordRequestedGroup(const std::string& group) {
  if (!nevr_maps::IsPathSafeGroupId(group)) return;  // the session pin validated it; a bad id is not queued
  RequestList& list = Requests();
  std::lock_guard<std::mutex> lock(list.mutex);
  bool found = false;
  std::size_t at = 0;  // the slot the group takes: its own when it is queued, else a new one, else the oldest is dropped
  for (std::size_t i = 0; i < list.count && !found; ++i) {
    if (SameSlot(list.slots[i], group)) {
      at = i;
      found = true;
    }
  }
  if (!found) {
    if (list.count < kRequestedGroupSlots) ++list.count;
    at = list.count - 1;
  }
  for (std::size_t i = at; i > 0; --i) list.slots[i] = list.slots[i - 1];
  list.slots[0].length = group.size();
  std::copy(group.begin(), group.end(), list.slots[0].text);
}

std::vector<std::string> RequestedGroups() {
  RequestList& list = Requests();
  std::lock_guard<std::mutex> lock(list.mutex);
  std::vector<std::string> groups;
  for (std::size_t i = 0; i < list.count; ++i) groups.emplace_back(list.slots[i].text, list.slots[i].length);
  return groups;
}

std::vector<std::string> MergeRecordedGroups(const std::vector<std::string>& requested, const std::vector<std::string>& cached) {
  std::vector<std::string> groups = requested;
  for (const std::string& group : cached) {
    if (std::find(groups.begin(), groups.end(), group) == groups.end()) groups.push_back(group);
  }
  return groups;
}

Seams RecordedGroupSeams(nevr_cdn::Env& env, const std::string& dir) {
  Seams seams;
  nevr_cdn::Env* const env_ptr = &env;
  seams.recorded_groups = [env_ptr, dir]() {
    return MergeRecordedGroups(RequestedGroups(), nevr_maps::CachedGroupIds(*env_ptr, dir));
  };
  return seams;
}

MountDecision DecideMount(const std::vector<std::string>& expected, const nevr_config_alias::OwnerLevels& mounted_owners,
                          const std::function<void(const std::string& owner)>& withdraw,
                          const std::function<bool(const std::string& owner, std::uint64_t alias)>& holds_alias) {
  MountDecision out;
  std::set<std::string> mounted;
  nevr_config_alias::OwnerLevels owner_levels;
  for (const auto& [owner, levels] : mounted_owners) {
    if (std::find(expected.begin(), expected.end(), owner) == expected.end() || !mounted.insert(owner).second) continue;
    owner_levels.emplace_back(owner, levels);
  }
  for (const std::string& owner : expected) {
    if (mounted.count(owner) != 0) {
      out.mounted.push_back(owner);
      continue;
    }
    withdraw(owner);
    out.withdrawn.push_back(owner);
  }
  // Arm asks through a plain function pointer: the context carries the mounted set and the platform's answer.
  struct Context {
    const std::set<std::string>* mounted;
    const std::function<bool(const std::string&, std::uint64_t)>* holds;
  };
  Context context{&mounted, &holds_alias};
  out.armed = nevr_config_alias::Arm(
      owner_levels,
      [](void* ctx, const std::string& owner, std::uint64_t alias) {
        const Context* c = static_cast<const Context*>(ctx);
        return c->mounted->count(owner) != 0 && (*c->holds)(owner, alias);
      },
      &context);
  return out;
}

namespace {
// A map's stored newer version is the latest report's: an earlier row goes once a later report names the map at all (mounted, kept,
// or not mounted for any reason), and the later report's rows are added.
void FoldSupersededVersions(nevr_maps::MountReport& into, const nevr_maps::MountReport& later) {
  std::set<std::string> named(later.mounted.begin(), later.mounted.end());
  named.insert(later.kept.begin(), later.kept.end());
  for (const auto& row : later.not_mounted) named.insert(row.first);
  into.superseded_versions.erase(std::remove_if(into.superseded_versions.begin(), into.superseded_versions.end(),
                                                [&named](const auto& row) { return named.count(row.first) != 0; }),
                                 into.superseded_versions.end());
  into.superseded_versions.insert(into.superseded_versions.end(), later.superseded_versions.begin(), later.superseded_versions.end());
}
}  // namespace

void MergeMountReport(nevr_maps::MountReport& into, const nevr_maps::MountReport& later) {
  FoldSupersededVersions(into, later);
  // A map this mount granted or found mounted at its version is settled: no earlier row about it still holds.
  std::set<std::string> done(later.mounted.begin(), later.mounted.end());
  done.insert(later.kept.begin(), later.kept.end());
  const auto settled = [&done](const std::string& id) { return done.count(id) != 0; };
  const auto drop_settled = [&settled](std::vector<std::string>& ids) {
    ids.erase(std::remove_if(ids.begin(), ids.end(), settled), ids.end());
  };
  // A map's not-mounted token is the latest mount's: its older row goes whether the later one granted it or gave it a new token.
  std::set<std::string> retold = done;
  for (const auto& row : later.not_mounted) retold.insert(row.first);
  into.not_mounted.erase(std::remove_if(into.not_mounted.begin(), into.not_mounted.end(),
                                        [&retold](const auto& row) { return retold.count(row.first) != 0; }),
                         into.not_mounted.end());
  into.not_mounted.insert(into.not_mounted.end(), later.not_mounted.begin(), later.not_mounted.end());
  into.refused.erase(std::remove_if(into.refused.begin(), into.refused.end(), [&settled](const auto& row) { return settled(row.first); }),
                     into.refused.end());
  drop_settled(into.skipped);
  drop_settled(into.deferred);

  std::set<std::string> listed;
  for (const auto& row : into.listed) listed.insert(row.second);
  for (const auto& row : later.listed) {
    if (listed.insert(row.second).second) into.listed.push_back(row);
  }
  const auto append = [](auto& to, const auto& from) { to.insert(to.end(), from.begin(), from.end()); };
  append(into.mounted, later.mounted);
  append(into.staged, later.staged);
  append(into.refused, later.refused);
  append(into.groups_refused, later.groups_refused);
  // These name a map once, however many mounts report it.
  const auto append_new = [](std::vector<std::string>& to, const std::vector<std::string>& from) {
    for (const std::string& id : from) {
      if (std::find(to.begin(), to.end(), id) == to.end()) to.push_back(id);
    }
  };
  append_new(into.kept, later.kept);
  append_new(into.skipped, later.skipped);
  append_new(into.deferred, later.deferred);
}

const std::vector<std::string>* MountScope(const nevr_maps::ChannelConfig& config, const std::vector<std::string>& asked) {
  return config.mount_on_demand ? &asked : nullptr;
}

Channel::Channel(nevr_maps::ChannelConfig config, const Settings& settings) : config_(std::move(config)) {
  config_.base_url = settings.base_url;
  config_.channel = settings.channel;
  config_.boot_budget_ms = settings.boot_budget_ms;
  config_.keys = settings.keys;
  refusal_ = settings.reason;
  refusal_detail_ = settings.detail;
  start_ = DecideStart(settings);
}

const BootResult& Channel::Boot(nevr_cdn::Env& env, nevr_maps::MapFs& fs, nevr_maps::Mounter& mounter,
                                nevr_maps::Deriver* deriver, const std::string& now_utc,
                                const std::vector<std::string>& local_ids) {
  if (booted_) return result_;  // the second call answers the first: no record, no mount
  booted_ = true;
  result_.start = start_;
  if (start_ == Start::kOff) {
    result_.reason = "not_configured";
    env.Event(nevr_cdn::EventLevel::kInfo, "map_start", {{"reason", "not_configured"}});
    return result_;
  }
  if (start_ == Start::kRefused) {
    result_.reason = refusal_;
    env.Event(nevr_cdn::EventLevel::kWarn, "map_start",
              {{"reason", refusal_}, {"detail", refusal_detail_}, {"consequence", "no map is mounted or fetched this run"}});
    return result_;
  }
  config_.local_maps = LocalShadowIds(local_ids);
  // The cache index's groups, latest first: the mount reads them, and hashes nothing it has stamped (decision 4, ADR 0045 decision 7).
  mount_ = std::make_unique<nevr_maps::CacheMount>(env, fs, config_, mounter, deriver);
  // Under the on-demand rule (MountOnDemandFor) no map is asked for yet: the boot lists every cached map and grants none, and a session's
  // request mounts the map it names. Without it the boot mounts every cached map its groups list.
  const std::vector<std::string> none;
  result_.report = mount_->Mount(nevr_maps::CachedGroupIds(env, config_.dir), now_utc, MountScope(config_, none));
  {
    std::lock_guard<std::mutex> lock(run_mutex_);
    run_ = result_.report;
    deferred_ = result_.report.deferred;  // the first fetch hashes them (TakeDeferred)
  }
  result_.reason = "ok";
  env.Event(nevr_cdn::EventLevel::kInfo, "map_start",
            {{"reason", "ok"},
             {"on_demand", config_.mount_on_demand ? "true" : "false"},
             {"mounted", result_.report.mounted.size()},
             {"deferred", result_.report.deferred.size()},
             {"local", config_.local_maps.size()}});
  return result_;
}

nevr_maps::MountReport Channel::ListGroups(const std::vector<std::string>& groups, const std::string& now_utc) {
  if (start_ != Start::kRun || !booted_ || !mount_) {
    std::lock_guard<std::mutex> lock(run_mutex_);
    return run_;
  }
  // An empty `only` grants no id: every cached map of the groups is listed and skipped (not_asked), so the listing registers nothing.
  const std::vector<std::string> none;
  nevr_maps::MountReport listing = mount_->Mount(groups, now_utc, &none);
  std::lock_guard<std::mutex> lock(run_mutex_);  // run_ is also written by the worker's mounts (MergeMountReport)
  FoldListing(&run_, listing);
  return run_;
}

void FoldListing(nevr_maps::MountReport* run, const nevr_maps::MountReport& listing) {
  FoldSupersededVersions(*run, listing);
  // A listing grants nothing, so it can only say not_asked about a map: it never judges one. A row that says why the run did not mount a
  // map (a refusal, stale, stock_changed) stays against the listing's not_asked, because not_asked is the token a session's request
  // acts on and a map that failed to mount is not asked for again. A map the run only lacked (not_cached) takes the listing's token.
  std::set<std::string> judged;
  for (const auto& row : run->not_mounted) {
    if (row.second != nevr_maps::kNotAskedToken && row.second != nevr_maps::kNotCachedToken) judged.insert(row.first);
  }
  std::set<std::string> kept;  // the ids whose run row stays
  for (const auto& row : listing.not_mounted) {
    if (row.second == nevr_maps::kNotAskedToken && judged.count(row.first) != 0) kept.insert(row.first);
  }
  std::set<std::string> listed_ids, named;  // the ids the listing lists, and every id it names (listed or not)
  for (const auto& row : listing.listed) {
    listed_ids.insert(row.second);
    if (kept.count(row.second) == 0) named.insert(row.second);
  }
  for (const auto& row : listing.not_mounted) {
    if (kept.count(row.first) == 0) named.insert(row.first);
  }
  std::set<std::string> mounted(run->mounted.begin(), run->mounted.end());
  run->listed.erase(std::remove_if(run->listed.begin(), run->listed.end(),
                                   [&listed_ids](const auto& row) { return listed_ids.count(row.second) != 0; }),
                    run->listed.end());
  run->not_mounted.erase(std::remove_if(run->not_mounted.begin(), run->not_mounted.end(),
                                        [&named](const auto& row) { return named.count(row.first) != 0; }),
                         run->not_mounted.end());
  run->listed.insert(run->listed.end(), listing.listed.begin(), listing.listed.end());
  // A mounted map gets no listing row (it is not "not asked"), except mounted_other_version: only a mounted map has that token, and
  // the session pin reads it to leave a session on the old version (DecideClient, reason updated).
  for (const auto& row : listing.not_mounted) {
    const bool row_for_mounted = row.second == nevr_maps::kMountedOtherVersionToken;
    if ((mounted.count(row.first) == 0 || row_for_mounted) && kept.count(row.first) == 0) run->not_mounted.push_back(row);
  }
}

std::vector<nevr_maps::FetchReport> Channel::FetchPass(nevr_cdn::Env& env, nevr_maps::MapFs& fs, nevr_maps::Deriver* deriver,
                                                       const std::vector<std::string>& groups, const std::string& now_utc,
                                                       const std::function<bool()>& keep_going) {
  std::vector<nevr_maps::FetchReport> reports;
  if (start_ != Start::kRun || !booted_) return reports;
  // A client's pass is on demand (ADR 0048 decision 16): it refreshes the maps the cache holds at an older version and downloads no
  // other map of the group. Every platform's client runs this pass, so the Quest and the PC take the same rule from here.
  nevr_maps::FetchScope scope;
  scope.on_demand = true;
  scope.in_use = MountedIds();  // the maps this run mounted are never evicted (FetchScope::in_use)
  std::vector<std::string> deferred;  // taken with the first fetch that runs, so a pass that fetches nothing keeps them
  bool taken = false;
  for (const std::string& group : groups) {
    if (!keep_going()) break;
    if (!taken) {
      deferred = TakeDeferred();
      taken = true;
    }
    reports.push_back(
        nevr_maps::FetchGroup(env, fs, config_, group, deferred, deriver, now_utc, keep_going, nullptr, scope));
  }
  return reports;
}

nevr_maps::MountReport Channel::MountGroups(const std::vector<std::string>& groups, const std::string& now_utc,
                                            const std::vector<std::string>& asked) {
  if (start_ != Start::kRun || !booted_ || !mount_) return nevr_maps::MountReport();
  nevr_maps::MountReport mounted = mount_->Mount(groups, now_utc, MountScope(config_, asked));
  std::lock_guard<std::mutex> lock(run_mutex_);
  MergeMountReport(run_, mounted);
  // A map this mount deferred is hashed again by the next fetch (under the on-demand rule the boot defers nothing, so this is the only
  // way a moved stamp or a changed stock file is ever rehashed).
  for (const std::string& id : mounted.deferred) {
    if (std::find(deferred_.begin(), deferred_.end(), id) == deferred_.end()) deferred_.push_back(id);
  }
  return mounted;
}

std::vector<std::string> Channel::TakeDeferred() {
  std::lock_guard<std::mutex> lock(run_mutex_);
  std::vector<std::string> taken;
  taken.swap(deferred_);
  return taken;
}

nevr_maps::MountReport Channel::RunReport() const {
  std::lock_guard<std::mutex> lock(run_mutex_);
  return run_;
}

std::vector<std::string> Channel::MountedIds() const {
  return mount_ ? mount_->MountedIds() : std::vector<std::string>();
}

// ---- FetchWorker -------------------------------------------------------------------------------------------------------------------

void FetchWorker::Start() {
  std::lock_guard<std::mutex> lock(mutex_);
  if (started_ || stop_) return;
  started_ = true;
  thread_ = std::thread(&FetchWorker::Run, this);
}

bool FetchWorker::started() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return started_;
}

void FetchWorker::Run() {
  std::unique_lock<std::mutex> lock(mutex_);
  while (!stop_) {
    lock.unlock();
    pass_([this] { return keep_going_.load(); });
    passes_.fetch_add(1);
    lock.lock();
    // A light request runs its job and waits again: the gap and the pass count are not touched.
    while (!stop_ && WaitForPass(lock) == Wait::kLight) {
      lock.unlock();
      if (light_) light_();
      lock.lock();
    }
  }
  finished_ = true;
  wake_.notify_all();
}

// Parks until a pass is due: a request was accepted, a refused request's gap has ended, or a stop. A refused request arms a timed
// wait for the rest of the gap, on this thread, so the pass runs when the gap ends with no further request. The wait never spins:
// it is armed only while the gap is still open, so its time is at least one millisecond.
FetchWorker::Wait FetchWorker::WaitForPass(std::unique_lock<std::mutex>& lock) {
  bool full = false;
  while (!stop_ && !requested_ && !light_requested_) {
    if (!pending_) {
      wake_.wait(lock);
      continue;
    }
    const std::uint64_t now = now_ms_();
    const std::uint64_t elapsed = now - last_extra_ms_;
    if (elapsed >= gap_ms_) {
      // The deferred pass is the extra pass that starts the next gap, and it runs every request refused before now.
      pending_ = false;
      last_extra_ms_ = now;
      full = true;
      break;
    }
    wake_.wait_for(lock, std::chrono::milliseconds(gap_ms_ - elapsed));
  }
  // A full pass is taken first when one is due; the light flag stays, so the light job runs after it (the edge's pass serves the light
  // work first, so that run finds nothing left and does nothing).
  if (!full && !requested_ && light_requested_ && !stop_) {
    light_requested_ = false;
    return Wait::kLight;
  }
  requested_ = false;
  return Wait::kFullPass;
}

bool FetchWorker::RequestLight() {
  std::lock_guard<std::mutex> lock(mutex_);
  if (!started_ || stop_) return false;
  light_requested_ = true;
  wake_.notify_all();
  return true;
}

bool FetchWorker::Request() {
  std::lock_guard<std::mutex> lock(mutex_);
  if (!started_ || stop_) return false;
  const std::uint64_t now = now_ms_();
  if (any_extra_ && now - last_extra_ms_ < gap_ms_) {
    pending_ = true;  // refused now, not dropped: the wait on the worker's thread runs one pass when the gap ends
    wake_.notify_all();
    return false;
  }
  any_extra_ = true;
  last_extra_ms_ = now;
  pending_ = false;  // this pass runs every request queued before it
  requested_ = true;
  wake_.notify_all();
  return true;
}

bool FetchWorker::Stop(std::chrono::milliseconds wait) {
  std::unique_lock<std::mutex> lock(mutex_);
  // A second caller (two shutdown paths at once) only waits: the first one joins or detaches thread_.
  if (stop_) return wake_.wait_for(lock, wait, [this] { return !started_ || finished_; });
  stop_ = true;
  keep_going_ = false;
  wake_.notify_all();
  if (!thread_.joinable()) return !started_ || finished_;
  const bool done = wake_.wait_for(lock, wait, [this] { return finished_; });
  lock.unlock();
  if (done) {
    thread_.join();
  } else {
    thread_.detach();
  }
  return done;
}

bool StopChannel(nevr_maps::MapRequests* requests, FetchWorker* worker, std::atomic<FetchWorker*>* worker_ptr,
                 std::chrono::milliseconds wait) {
  if (requests != nullptr) requests->Stop();  // first: a waiting request is answered cancelled, not left for a pass that never runs
  if (worker_ptr != nullptr) worker_ptr->store(nullptr);
  if (worker == nullptr) return true;
  return worker->Stop(wait);
}

ManifestWait WaitForManifest(const std::function<std::uint64_t()>& records, const std::function<bool()>& keep_going,
                             const std::function<void(std::uint32_t)>& sleep_ms, std::uint32_t wait_ms, std::uint32_t poll_ms) {
  ManifestWait w;
  while (records() == 0) {
    if (!keep_going()) {
      w.outcome = ManifestWaitOutcome::kStopped;
      return w;
    }
    if (w.waited_ms >= wait_ms) {
      w.outcome = ManifestWaitOutcome::kNotYet;
      return w;
    }
    sleep_ms(poll_ms);
    w.waited_ms += poll_ms;
  }
  w.outcome = ManifestWaitOutcome::kReady;
  return w;
}

ManifestWait FirstMountGate::Attempt(const std::function<std::uint64_t()>& records, const std::function<bool()>& keep_going,
                                     const std::function<void(std::uint32_t)>& sleep_ms, std::uint32_t wait_ms, std::uint32_t poll_ms,
                                     const std::function<void()>& mount,
                                     const std::function<void(const ManifestWait&, unsigned attempt)>& not_ready,
                                     const std::function<void(const ManifestWait&)>& abandon) {
  if (settled_) {
    ManifestWait done;
    done.outcome = last_;
    return done;
  }
  ++attempts_;
  const ManifestWait w = WaitForManifest(records, keep_going, sleep_ms, wait_ms, poll_ms);
  last_ = w.outcome;
  switch (w.outcome) {
    case ManifestWaitOutcome::kReady:
      settled_ = true;
      mount();
      break;
    case ManifestWaitOutcome::kStopped:
      settled_ = true;
      abandon(w);
      break;
    case ManifestWaitOutcome::kNotYet:
      not_ready(w, attempts_);
      break;
  }
  return w;
}

std::function<bool()> UntilRequestsStop(const nevr_maps::MapRequests& requests) {
  return [&requests] { return !requests.stopped(); };
}

}  // namespace nevr_map_channel
