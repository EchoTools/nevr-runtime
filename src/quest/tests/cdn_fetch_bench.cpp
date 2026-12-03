// The first-run fetch measured on this host, without the game (docs/adr/0045-cdn-texture-delivery.md). The live manifest's set for one label
// (cdn_service.h kDefaultManifestPath, the v2 manifest) is fetched into an empty directory through the production Prefetch (cdn_prefetch.cpp):
// one object at a time, each verified against its SHA-256 and written once. Only the transport differs between the two modes:
//   old  the transport before this change, copied verbatim from WindowsEnv::Get (env_windows.cpp at origin/main): one easy handle per GET,
//        cleaned up after it, and no HTTP version asked for. It is here so the "before" numbers come from the old code.
//   new  curl_transfer.cpp's CurlSession: one reused handle, HTTP/2 asked for (CURL_HTTP_VERSION_2TLS), ended when the run ends.
// Usage: cdn_fetch_bench <old|new> <dir> [base_url] [label]
//   dir  an empty directory (created when absent); the objects are written into it, one file each
// Prints one line of numbers on stdout (the fields are named in it). Exit 0 when the run completed, 1 when it did not, 2 on a usage error.
#include <curl/curl.h>
#include <dirent.h>
#include <sys/resource.h>
#include <sys/statvfs.h>

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include "cdn/cdn_limits.h"
#include "cdn/cdn_manifest.h"
#include "cdn/cdn_prefetch.h"
#include "cdn/cdn_service.h"
#include "cdn/curl_transfer.h"
#include "core/curl_global.h"
#include "core/device_memory.h"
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
constexpr const char* kObjectSuffix = ".bin";
constexpr const char* kPartSuffix = ".part";
constexpr const char* kProcessFdDirectory = "/proc/self/fd";
constexpr std::uint64_t kOwnDirectoryHandles = 1;  // the descriptor the fd listing itself holds open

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

// ---- the Env the production Prefetch runs on -----------------------------------------------------------------------------------------

class BenchHasher : public nevr_cdn::Hasher {
 public:
  BenchHasher() { sha_.Reset(); }
  void Update(const void* data, std::size_t length) override { sha_.Update(data, length); }
  std::string Hex() override { return sha_.Hex(); }

 private:
  nevr_quest::data::Sha256 sha_;
};

class BenchEnv : public nevr_cdn::Env {
 public:
  explicit BenchEnv(bool old_transport)
      : old_(old_transport), session_(nevr_cdn::CurlPolicy{false, kProductionStallSeconds}) {}

  nevr_cdn::HttpResult Get(const std::string& url, const nevr_cdn::HttpBody& on_body,
                           const std::function<bool()>& keep_going) override {
    if (!old_) {
      const nevr_cdn::HttpResult r = session_.Get(url, on_body, keep_going);
      Record(session_.last_http_version(), session_.last_connects());
      return r;
    }
    long version = 0;
    long connects = 0;
    const nevr_cdn::HttpResult r = OldGet(url, on_body, keep_going, &version, &connects);
    Record(version, connects);
    return r;
  }
  void EndTransfers() override { session_.End(); }

  bool ReadSmallFile(const std::string&, std::string*, std::size_t) override { return false; }
  bool MakeDirs(const std::string&) override { return false; }
  bool WriteFileAtomically(const std::string&, const std::string&) override { return false; }
  std::unique_ptr<nevr_cdn::AppendFile> OpenAppend(const std::string&) override { return nullptr; }
  bool QueryDevice(const std::string&, nevr_cdn::DeviceFacts*) override { return false; }
  bool OpenBlob(const std::string&, std::int64_t*, std::uint64_t*) override { return false; }
  bool ReadBlob(std::int64_t, std::uint64_t, void*, std::size_t, std::size_t*) override { return false; }
  void CloseBlob(std::int64_t) override {}
  std::unique_ptr<nevr_cdn::Hasher> NewHasher() override { return std::make_unique<BenchHasher>(); }
  std::uint64_t NowMs() override {
    const auto now = std::chrono::steady_clock::now().time_since_epoch();
    return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(now).count());
  }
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
  void Record(long version, long connects) {
    ++gets_;
    connects_ += static_cast<std::uint64_t>(connects);
    if (version == CURL_HTTP_VERSION_2_0) {
      ++http2_;
    } else if (version == CURL_HTTP_VERSION_1_1) {
      ++http11_;
    } else {
      ++other_;
    }
  }

  bool old_;
  nevr_cdn::CurlSession session_;
  std::uint64_t gets_ = 0;
  std::uint64_t connects_ = 0;
  std::uint64_t http2_ = 0;
  std::uint64_t http11_ = 0;
  std::uint64_t other_ = 0;
};

// ---- the store: one file per verified object, in the directory the run was given -----------------------------------------------------

class BenchStore;

class BenchSink : public nevr_cdn::ObjectSink {
 public:
  BenchSink(BenchStore* store, std::string sha256, std::string part, std::string final_path)
      : store_(store), sha256_(std::move(sha256)), part_(std::move(part)), final_(std::move(final_path)) {
    file_ = std::fopen(part_.c_str(), "wb");
  }
  ~BenchSink() override { Abort(); }
  bool ok() const { return file_ != nullptr; }

  nevr_cdn::StoreStatus Write(const void* data, std::size_t length) override {
    if (file_ == nullptr) return nevr_cdn::StoreStatus::kIoError;
    return std::fwrite(data, 1, length, file_) == length ? nevr_cdn::StoreStatus::kOk : nevr_cdn::StoreStatus::kIoError;
  }
  nevr_cdn::StoreStatus Commit() override;
  void Abort() override;

 private:
  BenchStore* store_;
  std::string sha256_;
  std::string part_;
  std::string final_;
  std::FILE* file_ = nullptr;
  bool done_ = false;
};

class BenchStore : public nevr_cdn::PrefetchStore {
 public:
  explicit BenchStore(std::string dir) : dir_(std::move(dir)) {}

  bool Has(const std::string& sha256) const override { return held_.count(sha256) != 0; }
  bool HoldsSized(const std::string&, std::uint64_t, std::uint64_t) const override { return false; }
  std::unique_ptr<nevr_cdn::ObjectSink> Open(const std::string& sha256, std::uint64_t, nevr_cdn::StoreStatus* status) override {
    const std::string final_path = dir_ + "/" + sha256 + kObjectSuffix;
    auto sink = std::make_unique<BenchSink>(this, sha256, final_path + kPartSuffix, final_path);
    if (!sink->ok()) {
      *status = nevr_cdn::StoreStatus::kIoError;
      return nullptr;
    }
    ++opened_;
    *status = nevr_cdn::StoreStatus::kOk;
    return sink;
  }

  std::set<std::string> held_;
  std::uint64_t opened_ = 0;
  std::uint64_t committed_ = 0;
  std::uint64_t aborted_ = 0;

 private:
  std::string dir_;
  friend class BenchSink;
};

nevr_cdn::StoreStatus BenchSink::Commit() {
  if (file_ == nullptr) return nevr_cdn::StoreStatus::kIoError;
  const bool closed = std::fclose(file_) == 0;
  file_ = nullptr;
  if (!closed || std::rename(part_.c_str(), final_.c_str()) != 0) {
    std::remove(part_.c_str());
    ++store_->aborted_;
    done_ = true;
    return nevr_cdn::StoreStatus::kIoError;
  }
  store_->held_.insert(sha256_);
  ++store_->committed_;
  done_ = true;
  return nevr_cdn::StoreStatus::kOk;
}

void BenchSink::Abort() {
  if (done_) return;
  if (file_ != nullptr) {
    std::fclose(file_);
    file_ = nullptr;
  }
  std::remove(part_.c_str());
  ++store_->aborted_;
  done_ = true;
}

// ---- the machine's facts for the limits (cdn_limits.h takes them as input; nothing is guessed) --------------------------------------

// The files this process holds open, as PosixEnv::QueryDevice counts them (env_posix.cpp): the entries of the fd listing, less the
// directory handle that reads it.
bool CountOpenFds(std::uint64_t* out) {
  DIR* d = opendir(kProcessFdDirectory);
  if (d == nullptr) return false;
  std::uint64_t n = 0;
  while (const dirent* e = readdir(d)) {
    if (e->d_name[0] != '.') ++n;
  }
  closedir(d);
  *out = n > kOwnDirectoryHandles ? n - kOwnDirectoryHandles : 0;
  return true;
}

// The machine's facts for the limits, read the way the production Env reads them (env_posix.cpp QueryDevice): the same calls, the same
// units. A fact that cannot be read is absent, and the limit that needs it says so (cdn_limits.h).
nevr_cdn::DeviceFacts MeasureDevice(const std::string& dir) {
  nevr_cdn::DeviceFacts facts;
  struct statvfs vfs {};
  if (statvfs(dir.c_str(), &vfs) == 0) {
    facts.have_free = true;
    facts.free_bytes = static_cast<std::uint64_t>(vfs.f_bavail) * static_cast<std::uint64_t>(vfs.f_frsize);
  }
  struct rlimit lim {};
  std::uint64_t open = 0;
  if (getrlimit(RLIMIT_NOFILE, &lim) == 0 && CountOpenFds(&open)) {
    facts.have_fds = true;
    facts.fd_soft_limit = lim.rlim_cur == RLIM_INFINITY ? ~std::uint64_t{0} : static_cast<std::uint64_t>(lim.rlim_cur);
    facts.fds_open = open;
  }
  std::uint64_t mem = 0;
  if (nevr_device::MemoryAvailable(&mem)) {
    facts.have_memory = true;
    facts.memory_available = mem;
  }
  return facts;
}

int Usage() {
  std::fprintf(stderr, "usage: cdn_fetch_bench <old|new> <empty dir> [base_url] [label]\n");
  return kUsageError;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < kMinArgs) return Usage();
  const bool old_transport = std::strcmp(argv[kArgMode], "old") == 0;
  if (!old_transport && std::strcmp(argv[kArgMode], "new") != 0) return Usage();
  const std::string dir = argv[kArgDir];
  const std::string base = argc > kArgBase ? argv[kArgBase] : kDefaultBase;
  const std::string label = argc > kArgLabel ? argv[kArgLabel] : kDefaultLabel;

  std::error_code ec;
  std::filesystem::create_directories(dir, ec);
  if (ec || !std::filesystem::is_directory(dir, ec) || !std::filesystem::is_empty(dir, ec)) {
    std::fprintf(stderr, "cdn_fetch_bench: the directory must exist and be empty: %s\n", dir.c_str());
    return kUsageError;
  }

  const nevr_cdn::Limits limits = nevr_cdn::ComputeLimits(MeasureDevice(dir), nevr_cdn::ManifestEntryMemoryBytes());
  if (!limits.ok) {
    std::fprintf(stderr, "cdn_fetch_bench: limits refused: %s\n", limits.reason);
    return kRunFailed;
  }

  BenchEnv env(old_transport);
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

  nevr_cdn::PrefetchConfig config;
  config.base_url = base;
  std::uint64_t set_bytes = 0;
  for (const nevr_cdn::Entry& entry : parsed.entries) {
    if (entry.label != label || entry.platform != nevr_cdn::kWindowsX64.name) continue;
    config.objects.push_back(entry);
    set_bytes += entry.size;
  }
  const bool matches_log = config.objects.size() == kExpectedObjects && set_bytes == kExpectedBytes;

  env.ResetCounts();
  BenchStore store(dir);
  const auto started = std::chrono::steady_clock::now();
  const nevr_cdn::PrefetchResult result = nevr_cdn::Prefetch(env, store, config);
  const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
  const double kib_per_second = seconds > 0.0 ? static_cast<double>(result.bytes_fetched) / kBytesPerKibibyte / seconds : 0.0;

  std::printf(
      "cdn_fetch_bench: transport=%s base=%s label=%s manifest_bytes=%zu manifest_sha256=%s key_prefix_matches=%s "
      "objects=%zu set_bytes=%llu matches_client_log=%s fetched=%zu held=%zu bytes=%llu status=%s seconds=%.2f kib_per_s=%.1f "
      "gets=%llu connects=%llu http2_gets=%llu http11_gets=%llu other_gets=%llu store_opened=%llu store_committed=%llu "
      "store_aborted=%llu\n",
      old_transport ? "old" : "new", base.c_str(), label.c_str(), manifest.size(), manifest_sha256.c_str(),
      key_matches ? "yes" : "no", config.objects.size(), static_cast<unsigned long long>(set_bytes), matches_log ? "yes" : "no",
      result.fetched, result.held, static_cast<unsigned long long>(result.bytes_fetched), nevr_cdn::PrefetchStatusName(result.status),
      seconds, kib_per_second, static_cast<unsigned long long>(env.gets()), static_cast<unsigned long long>(env.connects()),
      static_cast<unsigned long long>(env.http2_gets()), static_cast<unsigned long long>(env.http11_gets()),
      static_cast<unsigned long long>(env.other_gets()), static_cast<unsigned long long>(store.opened_),
      static_cast<unsigned long long>(store.committed_), static_cast<unsigned long long>(store.aborted_));
  return result.status == nevr_cdn::PrefetchStatus::kComplete ? 0 : kRunFailed;
}
