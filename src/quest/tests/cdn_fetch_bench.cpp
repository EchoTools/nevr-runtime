// The first-run fetch measured on this host, without the game (docs/adr/0045-cdn-texture-delivery.md). The live manifest's set for one label
// (cdn_service.h kDefaultManifestPath, the v2 manifest) is fetched into an empty directory through the production Prefetch (cdn_prefetch.cpp)
// and the production store (cdn_store.cpp, on PosixEnv's real files, through StorePrefetch), so each commit's syncs are this host's.
// Only the transport differs between the three modes:
//   old  the transport before this change, copied verbatim from WindowsEnv::Get (env_windows.cpp at origin/main): one easy handle per GET,
//        cleaned up after it, and no HTTP version asked for. It is here so the "before" numbers come from the old code.
//   new  the production transport with its GETs in parallel: Env::OpenConcurrentGets gives this run one CurlMultiGets (curl_transfer.cpp), one
//        multi handle for the whole run, up to kPrefetchWindow GETs in flight, HTTP/2 asked for (CURL_HTTP_VERSION_2TLS).
//   serial  the same production transport with one GET at a time: Env::OpenConcurrentGets gives nothing, so the run is the serial path on
//        CurlSession (one reused handle, HTTP/2 asked for). It is the transport of the first commit of this branch, measured on its own.
// Every stage of the run is timed: the GET (its first byte and its body), the body callbacks (SHA-256 and the store write), the store's
// writer begin, the commit (the sink's Commit, which stages the object), and the flush (the store's Flush: each batch's data syncs, then its
// index append and sync, timed by the file wrapper as data_sync and index_sync). Each stage's total is printed on a second line.
// Usage: cdn_fetch_bench <old|new|serial> <dir> [base_url] [label]
//   dir  an empty directory (created when absent); the store writes into it
// Prints two lines on stdout: the run's numbers, then the stage totals. Exit 0 when the run completed, 1 when it did not, 2 on a usage error.
#include <curl/curl.h>

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include "cdn/cdn_limits.h"
#include "cdn/cdn_manifest.h"
#include "cdn/cdn_prefetch.h"
#include "cdn/cdn_run.h"
#include "cdn/cdn_service.h"
#include "cdn/cdn_store.h"
#include "cdn/curl_transfer.h"
#include "cdn/env_posix.h"
#include "core/curl_global.h"
#include "quest/data/sha256.h"

namespace {

constexpr const char* kDefaultBase = "https://cargo.echo.taxi/";
constexpr const char* kDefaultLabel = "combat";
// The set the order measures is the one the v2 manifest 6bdac4c5... lists (ORDER.md, item 3); the bench checks the manifest's own sha-256 starts with this.
constexpr const char* kManifestKeyPrefix = "6bdac4c5";
constexpr std::size_t kManifestKeyPrefixBytes = 8;
constexpr std::uint64_t kExpectedObjects = 2018;    // the combat set in the client log, cdn_prefetch_start objects=2018
constexpr std::uint64_t kExpectedBytes = 16489067;  // ... and bytes=16489067
constexpr int kArgMode = 1;
constexpr int kArgDir = 2;
constexpr int kArgBase = 3;
constexpr int kArgLabel = 4;
constexpr int kMinArgs = 3;
constexpr int kUsageError = 2;
constexpr int kRunFailed = 1;
constexpr long kHttpOkStatus = 200;
constexpr int kCurlAbortTransfer = 1;         // libcurl's progress callback returns non-zero to end the transfer (curl_transfer.cpp)
constexpr long kProductionStallSeconds = 30;  // the production stall window (env_windows.h kShippedStallSeconds)
constexpr long kConnectTimeoutSeconds = 15;   // the same as the transports' (curl_transfer.cpp)
constexpr long kMinBytesPerSecond = 1024;
constexpr double kBytesPerKibibyte = 1024.0;
constexpr double kMillisPerSecond = 1000.0;

using Clock = std::chrono::steady_clock;

Clock::time_point Now() { return Clock::now(); }
double MsSince(Clock::time_point start) {
  return std::chrono::duration<double, std::milli>(Now() - start).count();
}

// The stage totals of one run. The bench is one thread, so the wrappers below add into this one record.
struct Stages {
  std::uint64_t gets = 0;
  double get_ms = 0;            // a GET's wall time, the whole transfer
  std::uint64_t first_byte_gets = 0;
  double first_byte_ms = 0;     // from a GET's start to its first body byte, summed over the GETs that had one
  double body_cb_ms = 0;        // time inside the body callbacks: the SHA-256 update and the store write
  double hash_ms = 0;           // SHA-256 updates and the digest
  std::uint64_t writes = 0;
  double write_ms = 0;          // the store's sink Write calls
  std::uint64_t opened = 0;
  double open_ms = 0;           // the store's sink Open (writer begin)
  std::uint64_t committed = 0;
  std::uint64_t aborted = 0;
  double commit_ms = 0;         // the store's sink Commit, all of it (a staged object: the store names it at the flush)
  double flush_ms = 0;          // the store's Flush, all of it: a batch's data syncs and its index append and sync
  std::uint64_t flushes = 0;
  double data_append_ms = 0;
  std::uint64_t data_syncs = 0;
  double data_sync_ms = 0;
  double index_append_ms = 0;
  std::uint64_t index_syncs = 0;
  double index_sync_ms = 0;
};
Stages gStages;

// ---- the old transport: WindowsEnv::Get as it was (one easy handle per GET) ----------------------------------------------------------

struct OldState {
  CURL* curl = nullptr;
  const nevr_cdn::HttpBody* on_body = nullptr;
  const std::function<bool()>* keep_going = nullptr;
  bool cancelled = false;
};

std::size_t OldWriteBody(char* data, std::size_t size, std::size_t count, void* userdata) {
  OldState* state = static_cast<OldState*>(userdata);
  const std::size_t length = size * count;
  long status = 0;
  curl_easy_getinfo(state->curl, CURLINFO_RESPONSE_CODE, &status);
  if (!(*state->on_body)(status, data, length)) return 0;
  return length;
}

int OldCheckKeepGoing(void* userdata, curl_off_t, curl_off_t, curl_off_t, curl_off_t) {
  OldState* state = static_cast<OldState*>(userdata);
  if (state->keep_going != nullptr && *state->keep_going && !(*state->keep_going)()) {
    state->cancelled = true;
    return kCurlAbortTransfer;
  }
  return 0;
}

nevr_cdn::HttpResult OldGet(const std::string& url, const nevr_cdn::HttpBody& on_body, const std::function<bool()>& keep_going,
                            long* version, long* connects) {
  nevr::EnsureCurlGlobalInit();
  nevr_cdn::HttpResult out;
  CURL* curl = curl_easy_init();
  if (curl == nullptr) {
    out.code = static_cast<int>(CURLE_FAILED_INIT);
    return out;
  }
  OldState state;
  state.curl = curl;
  state.on_body = &on_body;
  state.keep_going = &keep_going;
  curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
  curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "https");
  curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 0L);
  curl_easy_setopt(curl, CURLOPT_FAILONERROR, 0L);
  curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
  curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, kConnectTimeoutSeconds);
  curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, kMinBytesPerSecond);
  curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, kProductionStallSeconds);
  curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, &OldWriteBody);
  curl_easy_setopt(curl, CURLOPT_WRITEDATA, &state);
  curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
  curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, &OldCheckKeepGoing);
  curl_easy_setopt(curl, CURLOPT_XFERINFODATA, &state);
  const CURLcode res = curl_easy_perform(curl);
  long status = 0;
  curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
  curl_easy_getinfo(curl, CURLINFO_HTTP_VERSION, version);
  curl_easy_getinfo(curl, CURLINFO_NUM_CONNECTS, connects);
  curl_easy_cleanup(curl);
  out.completed = res == CURLE_OK;
  out.status = status;
  out.code = static_cast<int>(res);
  out.cancelled = state.cancelled;
  return out;
}

// ---- the Env the production Prefetch and Store run on: PosixEnv's files, the transport under test, and timers around each -------------

class TimedHasher : public nevr_cdn::Hasher {
 public:
  explicit TimedHasher(std::unique_ptr<nevr_cdn::Hasher> inner) : inner_(std::move(inner)) {}
  void Update(const void* data, std::size_t length) override {
    const Clock::time_point t = Now();
    inner_->Update(data, length);
    gStages.hash_ms += MsSince(t);
  }
  std::string Hex() override {
    const Clock::time_point t = Now();
    std::string digest = inner_->Hex();
    gStages.hash_ms += MsSince(t);
    return digest;
  }

 private:
  std::unique_ptr<nevr_cdn::Hasher> inner_;
};

// A file the store appends to: the index (the blobs.idx file) or a data file. Each append and each sync is timed by which of the two it is.
class TimedAppend : public nevr_cdn::AppendFile {
 public:
  TimedAppend(std::unique_ptr<nevr_cdn::AppendFile> inner, bool is_index) : inner_(std::move(inner)), is_index_(is_index) {}
  std::uint64_t Size() const override { return inner_->Size(); }
  bool Append(const void* data, std::size_t length) override {
    const Clock::time_point t = Now();
    const bool ok = inner_->Append(data, length);
    if (is_index_) {
      gStages.index_append_ms += MsSince(t);
    } else {
      gStages.data_append_ms += MsSince(t);
    }
    return ok;
  }
  bool Truncate(std::uint64_t size) override { return inner_->Truncate(size); }
  bool Sync() override {
    const Clock::time_point t = Now();
    const bool ok = inner_->Sync();
    if (is_index_) {
      gStages.index_sync_ms += MsSince(t);
      ++gStages.index_syncs;
    } else {
      gStages.data_sync_ms += MsSince(t);
      ++gStages.data_syncs;
    }
    return ok;
  }

 private:
  std::unique_ptr<nevr_cdn::AppendFile> inner_;
  bool is_index_;
};

// The concurrent GETs of the prefetch's window, timed as TimedEnv::Get times one GET: the first byte of each, its body callback, and its
// whole time from its start to its end. The GETs overlap, so their whole times sum to more than the wall clock.
class TimedGets : public nevr_cdn::ConcurrentGets {
 public:
  TimedGets(const nevr_cdn::CurlPolicy& policy, std::size_t max_in_flight, std::uint64_t* gets)
      : inner_(std::make_unique<nevr_cdn::CurlMultiGets>(policy, max_in_flight)), gets_(gets) {}

  void Start(std::size_t id, const std::string& url, const nevr_cdn::HttpBody& on_body,
             const std::function<bool()>& keep_going) override {
    Flight& flight = flights_[id];
    flight.start = Now();
    flight.first = true;
    const nevr_cdn::HttpBody timed = [this, id, on_body](long status, const void* data, std::size_t length) -> bool {
      Flight& f = flights_[id];
      if (f.first && length > 0) {
        f.first = false;
        ++gStages.first_byte_gets;
        gStages.first_byte_ms += MsSince(f.start);
      }
      const Clock::time_point t = Now();
      const bool keep = on_body(status, data, length);
      gStages.body_cb_ms += MsSince(t);
      return keep;
    };
    inner_->Start(id, url, timed, keep_going);
  }

  void Drive(std::uint64_t wait_ms, std::vector<std::pair<std::size_t, nevr_cdn::HttpResult>>* ended) override {
    const std::size_t first_new = ended->size();
    inner_->Drive(wait_ms, ended);
    for (std::size_t i = first_new; i < ended->size(); ++i) {
      const auto it = flights_.find((*ended)[i].first);
      if (it != flights_.end()) {
        gStages.get_ms += MsSince(it->second.start);
        flights_.erase(it);
      }
      ++gStages.gets;
      ++*gets_;
    }
  }

  std::size_t in_flight() const override { return inner_->in_flight(); }

 private:
  struct Flight {
    Clock::time_point start;
    bool first = true;
  };
  std::unique_ptr<nevr_cdn::CurlMultiGets> inner_;
  std::uint64_t* gets_;
  std::map<std::size_t, Flight> flights_;
};

class TimedEnv : public nevr_cdn::Env {
 public:
  TimedEnv(std::string dir, bool old_transport, bool concurrent)
      : dir_(std::move(dir)), old_(old_transport), concurrent_(concurrent), session_(nevr_cdn::CurlPolicy{false, kProductionStallSeconds}) {}

  nevr_cdn::HttpResult Get(const std::string& url, const nevr_cdn::HttpBody& on_body,
                           const std::function<bool()>& keep_going) override {
    const Clock::time_point start = Now();
    bool first = true;
    const nevr_cdn::HttpBody timed = [&](long status, const void* data, std::size_t length) -> bool {
      if (first && length > 0) {
        first = false;
        ++gStages.first_byte_gets;
        gStages.first_byte_ms += MsSince(start);
      }
      const Clock::time_point t = Now();
      const bool keep = on_body(status, data, length);
      gStages.body_cb_ms += MsSince(t);
      return keep;
    };
    long version = 0;
    long connects = 0;
    nevr_cdn::HttpResult r;
    if (old_) {
      r = OldGet(url, timed, keep_going, &version, &connects);
    } else {
      r = session_.Get(url, timed, keep_going);
      version = session_.last_http_version();
      connects = session_.last_connects();
    }
    gStages.get_ms += MsSince(start);
    ++gStages.gets;
    ++gets_;
    connects_ += static_cast<std::uint64_t>(connects);
    if (version == CURL_HTTP_VERSION_2_0) {
      ++http2_;
    } else if (version == CURL_HTTP_VERSION_1_1) {
      ++http11_;
    } else {
      ++other_;
    }
    return r;
  }
  void EndTransfers() override { session_.End(); }
  // The window's GETs, on one multi handle for the run. The OldGet transport has none: its runs make one GET at a time.
  std::unique_ptr<nevr_cdn::ConcurrentGets> OpenConcurrentGets(std::size_t max_in_flight) override {
    if (old_ || !concurrent_) return nullptr;
    return std::make_unique<TimedGets>(nevr_cdn::CurlPolicy{false, kProductionStallSeconds}, max_in_flight, &gets_);
  }

  bool ReadSmallFile(const std::string& path, std::string* out, std::size_t max_bytes) override {
    return files_.ReadSmallFile(path, out, max_bytes);
  }
  bool MakeDirs(const std::string& dir) override { return files_.MakeDirs(dir); }
  bool WriteFileAtomically(const std::string& path, const std::string& data) override {
    return files_.WriteFileAtomically(path, data);
  }
  std::unique_ptr<nevr_cdn::AppendFile> OpenAppend(const std::string& path) override {
    std::unique_ptr<nevr_cdn::AppendFile> inner = files_.OpenAppend(path);
    if (!inner) return nullptr;
    return std::make_unique<TimedAppend>(std::move(inner), path == nevr_cdn::IndexPath(dir_));
  }
  bool RemoveFile(const std::string& path) override { return files_.RemoveFile(path); }
  bool QueryDevice(const std::string& dir, nevr_cdn::DeviceFacts* out) override { return files_.QueryDevice(dir, out); }
  bool OpenBlob(const std::string& path, std::int64_t* handle, std::uint64_t* size) override {
    return files_.OpenBlob(path, handle, size);
  }
  bool ReadBlob(std::int64_t handle, std::uint64_t offset, void* buffer, std::size_t length, std::size_t* got) override {
    return files_.ReadBlob(handle, offset, buffer, length, got);
  }
  void CloseBlob(std::int64_t handle) override { files_.CloseBlob(handle); }
  std::unique_ptr<nevr_cdn::Hasher> NewHasher() override { return std::make_unique<TimedHasher>(files_.NewHasher()); }
  std::uint64_t NowMs() override { return files_.NowMs(); }
  std::uint64_t UnixMs() override { return files_.UnixMs(); }
  void Event(nevr_cdn::EventLevel level, const char* name, const std::vector<nevr_cdn::Field>& fields) override {
    if (level == nevr_cdn::EventLevel::kDebug) return;
    std::fprintf(stderr, "[bench] %s", name);
    for (const nevr_cdn::Field& f : fields) {
      const std::string value = f.is_number ? std::to_string(f.number) : f.text;
      std::fprintf(stderr, " %s=%s", f.key.c_str(), value.c_str());
    }
    std::fprintf(stderr, "\n");
  }

  std::uint64_t gets() const { return gets_; }
  std::uint64_t connects() const { return connects_; }
  std::uint64_t http2_gets() const { return http2_; }
  std::uint64_t http11_gets() const { return http11_; }
  std::uint64_t other_gets() const { return other_; }
  void ResetCounts() { gets_ = connects_ = http2_ = http11_ = other_ = 0; }

 private:
  std::string dir_;
  bool old_;
  bool concurrent_;
  nevr_cdn::CurlSession session_;
  nevr_cdn::PosixEnv files_{nullptr};
  std::uint64_t gets_ = 0;
  std::uint64_t connects_ = 0;
  std::uint64_t http2_ = 0;
  std::uint64_t http11_ = 0;
  std::uint64_t other_ = 0;
};

// The store adapter the prefetch is given: the production StorePrefetch, with the time of each sink's begin, write and commit.
class TimedSink : public nevr_cdn::ObjectSink {
 public:
  explicit TimedSink(std::unique_ptr<nevr_cdn::ObjectSink> inner) : inner_(std::move(inner)) {}
  nevr_cdn::StoreStatus Write(const void* data, std::size_t length) override {
    const Clock::time_point t = Now();
    const nevr_cdn::StoreStatus status = inner_->Write(data, length);
    gStages.write_ms += MsSince(t);
    ++gStages.writes;
    return status;
  }
  nevr_cdn::StoreStatus Commit() override {
    const Clock::time_point t = Now();
    const nevr_cdn::StoreStatus status = inner_->Commit();
    gStages.commit_ms += MsSince(t);
    if (status == nevr_cdn::StoreStatus::kOk) ++gStages.committed;
    return status;
  }
  void Abort() override {
    ++gStages.aborted;
    inner_->Abort();
  }

 private:
  std::unique_ptr<nevr_cdn::ObjectSink> inner_;
};

class TimedStore : public nevr_cdn::PrefetchStore {
 public:
  explicit TimedStore(nevr_cdn::PrefetchStore& inner) : inner_(inner) {}
  bool Has(const std::string& sha256) const override { return inner_.Has(sha256); }
  bool HoldsSized(const std::string& sha256, std::uint64_t size, std::uint64_t bytes) const override {
    return inner_.HoldsSized(sha256, size, bytes);
  }
  std::unique_ptr<nevr_cdn::ObjectSink> Open(const std::string& sha256, std::uint64_t size, nevr_cdn::StoreStatus* status) override {
    const Clock::time_point t = Now();
    std::unique_ptr<nevr_cdn::ObjectSink> sink = inner_.Open(sha256, size, status);
    gStages.open_ms += MsSince(t);
    if (!sink) return nullptr;
    ++gStages.opened;
    return std::make_unique<TimedSink>(std::move(sink));
  }
  nevr_cdn::StoreStatus Flush() override {
    const Clock::time_point t = Now();
    const nevr_cdn::StoreStatus status = inner_.Flush();
    gStages.flush_ms += MsSince(t);
    ++gStages.flushes;
    return status;
  }

 private:
  nevr_cdn::PrefetchStore& inner_;
};

// ---- the output --------------------------------------------------------------------------------------------------------------------------

int Usage() {
  std::fprintf(stderr, "usage: cdn_fetch_bench <old|new|serial> <empty dir> [base_url] [label]\n");
  return kUsageError;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < kMinArgs) return Usage();
  const bool old_transport = std::strcmp(argv[kArgMode], "old") == 0;
  const bool concurrent = std::strcmp(argv[kArgMode], "new") == 0;
  if (!old_transport && !concurrent && std::strcmp(argv[kArgMode], "serial") != 0) return Usage();
  const std::string dir = argv[kArgDir];
  const std::string base = argc > kArgBase ? argv[kArgBase] : kDefaultBase;
  const std::string label = argc > kArgLabel ? argv[kArgLabel] : kDefaultLabel;

  std::error_code ec;
  std::filesystem::create_directories(dir, ec);
  if (ec || !std::filesystem::is_directory(dir, ec) || !std::filesystem::is_empty(dir, ec)) {
    std::fprintf(stderr, "cdn_fetch_bench: the directory must exist and be empty: %s\n", dir.c_str());
    return kUsageError;
  }

  TimedEnv env(dir, old_transport, concurrent);
  nevr_cdn::DeviceFacts facts;
  if (!env.QueryDevice(dir, &facts)) {
    std::fprintf(stderr, "cdn_fetch_bench: the machine's facts could not be read for %s\n", dir.c_str());
    return kRunFailed;
  }
  const nevr_cdn::Limits limits = nevr_cdn::ComputeLimits(facts, nevr_cdn::ManifestEntryMemoryBytes());
  if (!limits.ok) {
    std::fprintf(stderr, "cdn_fetch_bench: limits refused: %s\n", limits.reason);
    return kRunFailed;
  }

  std::string manifest;
  const nevr_cdn::HttpResult fetched = env.Get(
      base + nevr_cdn::kDefaultManifestPath,
      [&manifest](long, const void* data, std::size_t length) -> bool {
        manifest.append(static_cast<const char*>(data), length);
        return true;
      },
      [] { return true; });
  if (!fetched.completed || fetched.status != kHttpOkStatus) {
    std::fprintf(stderr, "cdn_fetch_bench: the manifest fetch failed: completed=%d status=%ld code=%d\n", fetched.completed ? 1 : 0,
                 fetched.status, fetched.code);
    return kRunFailed;
  }
  const std::string manifest_sha256 = nevr_quest::data::Sha256Hex(manifest.data(), manifest.size());
  const bool key_matches = manifest_sha256.compare(0, kManifestKeyPrefixBytes, kManifestKeyPrefix) == 0;

  nevr_cdn::Manifest parsed;
  const nevr_cdn::ParseResult parse = nevr_cdn::ParseManifestBody(manifest, limits, &parsed);
  if (parse.status != nevr_cdn::ParseStatus::kOk) {
    std::fprintf(stderr, "cdn_fetch_bench: the manifest was refused: %s\n", nevr_cdn::ParseStatusName(parse.status));
    return kRunFailed;
  }

  // The set is the distinct objects of the label (an entry repeats an object another entry names): the count and the bytes the log prints.
  nevr_cdn::PrefetchConfig config;
  config.base_url = base;
  std::set<std::string> distinct;
  std::uint64_t set_bytes = 0;
  for (const nevr_cdn::Entry& entry : parsed.entries) {
    if (entry.label != label || entry.platform != nevr_cdn::kWindowsX64.name) continue;
    if (!distinct.insert(entry.sha256).second) continue;
    config.objects.push_back(entry);
    set_bytes += entry.size;
  }
  const bool matches_log = config.objects.size() == kExpectedObjects && set_bytes == kExpectedBytes;

  env.ResetCounts();
  nevr_cdn::StoreOpenInfo open_info;
  std::unique_ptr<nevr_cdn::Store> store = nevr_cdn::Store::Open(env, dir, limits, &open_info);
  if (!store) {
    std::fprintf(stderr, "cdn_fetch_bench: the store could not be opened in %s\n", dir.c_str());
    return kRunFailed;
  }
  nevr_cdn::detail::StorePrefetch adapter(*store, config.objects);
  TimedStore timed(adapter);
  gStages = Stages{};

  const Clock::time_point started = Now();
  const nevr_cdn::PrefetchResult result = nevr_cdn::Prefetch(env, timed, config);
  const double seconds = std::chrono::duration<double>(Now() - started).count();
  const double kib_per_second = seconds > 0.0 ? static_cast<double>(result.bytes_fetched) / kBytesPerKibibyte / seconds : 0.0;

  std::printf(
      "cdn_fetch_bench: transport=%s base=%s label=%s manifest_bytes=%zu manifest_sha256=%s key_prefix_matches=%s "
      "objects=%zu set_bytes=%llu matches_client_log=%s fetched=%zu held=%zu bytes=%llu status=%s seconds=%.2f kib_per_s=%.1f "
      "gets=%llu connects=%llu http2_gets=%llu http11_gets=%llu other_gets=%llu store_opened=%llu store_committed=%llu "
      "store_aborted=%llu\n",
      old_transport ? "old" : (concurrent ? "new" : "serial"), base.c_str(), label.c_str(), manifest.size(), manifest_sha256.c_str(),
      key_matches ? "yes" : "no", config.objects.size(), static_cast<unsigned long long>(set_bytes), matches_log ? "yes" : "no",
      result.fetched, result.held, static_cast<unsigned long long>(result.bytes_fetched), nevr_cdn::PrefetchStatusName(result.status),
      seconds, kib_per_second, static_cast<unsigned long long>(env.gets()), static_cast<unsigned long long>(env.connects()),
      static_cast<unsigned long long>(env.http2_gets()), static_cast<unsigned long long>(env.http11_gets()),
      static_cast<unsigned long long>(env.other_gets()), static_cast<unsigned long long>(gStages.opened),
      static_cast<unsigned long long>(gStages.committed), static_cast<unsigned long long>(gStages.aborted));
  std::printf(
      "cdn_fetch_bench stages: wall_ms=%.1f get_ms=%.1f first_byte_gets=%llu first_byte_ms=%.1f body_cb_ms=%.1f hash_ms=%.1f writes=%llu "
      "write_ms=%.1f open_ms=%.1f commit_ms=%.1f flush_ms=%.1f flushes=%llu data_append_ms=%.1f data_syncs=%llu data_sync_ms=%.1f "
      "index_append_ms=%.1f index_syncs=%llu index_sync_ms=%.1f\n",
      seconds * kMillisPerSecond, gStages.get_ms, static_cast<unsigned long long>(gStages.first_byte_gets), gStages.first_byte_ms,
      gStages.body_cb_ms, gStages.hash_ms, static_cast<unsigned long long>(gStages.writes), gStages.write_ms, gStages.open_ms,
      gStages.commit_ms, gStages.flush_ms, static_cast<unsigned long long>(gStages.flushes), gStages.data_append_ms,
      static_cast<unsigned long long>(gStages.data_syncs), gStages.data_sync_ms,
      gStages.index_append_ms, static_cast<unsigned long long>(gStages.index_syncs), gStages.index_sync_ms);
  return result.status == nevr_cdn::PrefetchStatus::kComplete ? 0 : kRunFailed;
}
