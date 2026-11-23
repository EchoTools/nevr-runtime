// Host test for the Quest side of the CDN texture delivery (src/quest/cdn/; docs/adr/0045-cdn-texture-delivery.md): the POSIX Env on
// real files in a scratch directory (append files with truncate and sync, the device's own facts, held read handles, hashing, atomic writes,
// the events as sentinel JSON lines),
// the settings the config file changes, and the whole first launch and second launch through the shared worker over a scripted
// transport. The handle a mounted blob is given reads the bytes that were hashed, even when the file at its path is replaced.
//
// Built and run by `just test-quest-data`.

#include <dirent.h>
#include <fcntl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/device_memory.h"
#include "quest/cdn/cdn_worker.h"
#include "cdn/cdn_service.h"
#include "cdn/env_posix.h"
#include "quest/data/sha256.h"
#include "quest/sentinel/hook_log.h"
#include "quest/tests/cdn_fake_env.h"
#include "quest/tests/cdn_zstd_support.h"
#include "quest/tests/data_test_support.h"
#include "quest/tests/test_check.h"

namespace {

namespace nc = nevr_cdn;
namespace qc = nevr_quest::cdn;
using json = nlohmann::ordered_json;
using nevr_quest::data::Sha256Hex;

std::mutex g_logMutex;
std::vector<std::string> g_lines;
void Sink(sentinel::LogLevel, const char* line) {
  std::lock_guard<std::mutex> lock(g_logMutex);
  g_lines.emplace_back(line);
}
std::vector<json> Events(const char* name) {
  std::vector<json> out;
  std::lock_guard<std::mutex> lock(g_logMutex);
  for (const std::string& l : g_lines) {
    const json j = json::parse(l, nullptr, false);
    QCHECK(!j.is_discarded());  // every line parses
    if (!j.is_discarded() && j.value("event", "") == name) out.push_back(j);
  }
  return out;
}
std::string EventOrder() {
  std::string out;
  std::lock_guard<std::mutex> lock(g_logMutex);
  for (const std::string& l : g_lines) {
    const json j = json::parse(l, nullptr, false);
    if (j.is_discarded()) continue;
    const std::string e = j.value("event", "");
    if (e.rfind("cdn_", 0) != 0) continue;
    if (!out.empty()) out += ",";
    out += e;
  }
  return out;
}
void ClearLog() {
  std::lock_guard<std::mutex> lock(g_logMutex);
  g_lines.clear();
}

struct Response {
  long status = 200;
  std::string body;
};

class Scripted : public nevr_quest::data::Transport {
 public:
  std::map<std::string, Response> server;
  std::vector<std::string> requests;
  nevr_quest::data::TransportResult GetRange(const std::string& url, std::uint64_t offset, const nevr_quest::data::BodyFn& on_body,
                                             const nevr_quest::data::KeepGoingFn& keep_going) override {
    requests.push_back(url);
    QCHECK(offset == 0);  // the CDN fetch always starts at the first byte
    nevr_quest::data::TransportResult r;
    const auto it = server.find(url);
    const Response resp = it != server.end() ? it->second : Response{404, ""};
    r.http_status = resp.status;
    std::size_t at = 0;
    while (at < resp.body.size()) {
      if (!keep_going()) {
        r.interrupted = true;
        return r;
      }
      const std::size_t n = std::min<std::size_t>(1000, resp.body.size() - at);
      if (!on_body(resp.status, resp.body.data() + at, n)) return r;
      at += n;
    }
    if (resp.body.empty() && !on_body(resp.status, "", 0)) return r;
    r.completed = true;
    return r;
  }
};

std::string Bytes(std::size_t n, char seed) {
  std::string s(n, '\0');
  for (std::size_t i = 0; i < n; ++i) s[i] = static_cast<char>(seed + static_cast<char>(i % 23));
  return s;
}

void ThePosixEnvWorksOnRealFiles() {
  data_test::Scratch scratch;
  nc::PosixEnv env(nullptr);
  const std::string deep = scratch.Path("a/b/c");
  QCHECK(env.MakeDirs(deep) && env.MakeDirs(deep));  // twice is fine
  QCHECK(!env.MakeDirs("relative/path"));
  QCHECK(!env.MakeDirs(""));
  // Atomic whole-file write and the small-file reader.
  QCHECK(env.WriteFileAtomically(deep + "/index.json", "{\"a\":1}"));
  std::string text;
  QCHECK(env.ReadSmallFile(deep + "/index.json", &text, 100) && text == "{\"a\":1}");
  QCHECK(!env.ReadSmallFile(deep + "/index.json", &text, 3));          // over the cap
  QCHECK(!env.ReadSmallFile(deep + "/missing", &text, 100));
  QCHECK(::symlink((deep + "/index.json").c_str(), (deep + "/link").c_str()) == 0);
  QCHECK(!env.ReadSmallFile(deep + "/link", &text, 100));            // a link is not followed
  // RemoveFile: a file is removed (true, and it is gone); a file that is not there is removed already (true); a directory is not removed
  // (false, and it stays with its file). The marker and the stamp of the boot fetch rely on the first two.
  QCHECK(env.WriteFileAtomically(deep + "/gone", "x") && env.RemoveFile(deep + "/gone"));
  QCHECK(!env.ReadSmallFile(deep + "/gone", &text, 100));
  QCHECK(env.RemoveFile(deep + "/gone"));
  QCHECK(!env.RemoveFile(deep));
  QCHECK(env.ReadSmallFile(deep + "/index.json", &text, 100));
  // An append file: created when absent, grows by appending, gives bytes back by truncating, and says its own length.
  {
    std::unique_ptr<nc::AppendFile> a = env.OpenAppend(deep + "/store-0.pack");
    QCHECK(a != nullptr && a->Size() == 0);
    QCHECK(a->Append("hello ", 6) && a->Append("world", 5) && a->Sync());
    QCHECK(a->Size() == 11 && data_test::ReadFile(deep + "/store-0.pack") == "hello world");
    QCHECK(a->Truncate(6) && a->Size() == 6 && data_test::ReadFile(deep + "/store-0.pack") == "hello ");
    QCHECK(!a->Truncate(7));  // it cannot be cut to more than it is
    QCHECK(a->Append("again", 5) && data_test::ReadFile(deep + "/store-0.pack") == "hello again");  // appends land at the end after a cut
  }
  {
    std::unique_ptr<nc::AppendFile> b = env.OpenAppend(deep + "/store-0.pack");  // a second process finds what the first left
    QCHECK(b != nullptr && b->Size() == 11);
  }
  QCHECK(env.OpenAppend(scratch.Path("no/such/dir/x.pack")) == nullptr);
  QCHECK(::symlink((deep + "/store-0.pack").c_str(), (deep + "/store-link").c_str()) == 0);
  QCHECK(env.OpenAppend(deep + "/store-link") == nullptr);  // a link is not followed
}

void TheDeviceFactsAreTheMachinesOwnNumbers() {
  data_test::Scratch scratch;
  nc::PosixEnv env(nullptr);
  nc::DeviceFacts f;
  QCHECK(env.QueryDevice(scratch.Path(""), &f));
  QCHECK(f.have_free && f.free_bytes > 0);
  QCHECK(f.have_memory && f.memory_available > 0);
  std::uint64_t direct = 0;  // the same source as every other memory-based limit (core/device_memory.h)
  QCHECK(nevr_device::MemoryAvailable(&direct) && direct > 0);
  QCHECK(f.memory_available < direct * 2 && direct < f.memory_available * 2);
  QCHECK(f.have_fds && f.fd_soft_limit > 0 && f.fds_open > 0 && f.fds_open < f.fd_soft_limit);
  // The descriptor limit is read from the process: lowered, it is what comes back, and the open count follows what the process holds.
  struct rlimit before;
  QCHECK(::getrlimit(RLIMIT_NOFILE, &before) == 0);
  struct rlimit lowered = before;
  lowered.rlim_cur = 96;
  QCHECK(::setrlimit(RLIMIT_NOFILE, &lowered) == 0);
  nc::DeviceFacts low;
  QCHECK(env.QueryDevice(scratch.Path(""), &low));
  QCHECK(low.have_fds && low.fd_soft_limit == 96);
  std::vector<int> held;
  for (int i = 0; i < 10; ++i) held.push_back(::open("/dev/null", O_RDONLY));
  nc::DeviceFacts more;
  QCHECK(env.QueryDevice(scratch.Path(""), &more));
  QCHECK(more.fds_open == low.fds_open + 10);
  for (const int fd : held) ::close(fd);
  QCHECK(::setrlimit(RLIMIT_NOFILE, &before) == 0);
  // The limits come out of those numbers: the store may hold half of the free descriptors.
  const nc::Limits l = nc::ComputeLimits(low, nc::ManifestEntryMemoryBytes());
  QCHECK(l.ok && l.max_store_files == (96 - low.fds_open) / nc::kDescriptorShareForStore);
  // A directory that is not there still reports memory and descriptors; the missing free-space fact is named, never guessed.
  nc::DeviceFacts gone;
  QCHECK(env.QueryDevice("/no/such/dir/at/all", &gone));
  QCHECK(!gone.have_free && gone.have_memory && gone.have_fds);
  QCHECK(std::string(nc::ComputeLimits(gone, nc::ManifestEntryMemoryBytes()).reason) == "no_free_space_fact");
}

void ABlobIsOpenedReadOnlyAndReadAtAnyOffset() {
  data_test::Scratch scratch;
  nc::PosixEnv env(nullptr);
  const std::string blob = Bytes(5000, 'b');
  data_test::WriteFile(scratch.Path("x.blob"), blob);
  std::int64_t handle = -1;
  std::uint64_t size = 0;
  QCHECK(env.OpenBlob(scratch.Path("x.blob"), &handle, &size) && handle >= 0 && size == 5000);
  char out[100];
  std::size_t got = 0;
  QCHECK(env.ReadBlob(handle, 1234, out, 100, &got) && got == 100 && std::memcmp(out, blob.data() + 1234, 100) == 0);
  QCHECK(env.ReadBlob(handle, 4950, out, 100, &got) && got == 50);   // short at the end of the file
  QCHECK(env.ReadBlob(handle, 5000, out, 100, &got) && got == 0);
  // Writing through the handle is not possible: it is read-only.
  QCHECK(::write(static_cast<int>(handle), "x", 1) < 0);
  env.CloseBlob(handle);
  QCHECK(!env.ReadBlob(handle, 0, out, 10, &got));                   // closed
  QCHECK(!env.OpenBlob(scratch.Path("missing"), &handle, &size));
  QCHECK(::mkdir(scratch.Path("dir").c_str(), 0700) == 0);
  QCHECK(!env.OpenBlob(scratch.Path("dir"), &handle, &size));        // not a regular file
  QCHECK(::symlink(scratch.Path("x.blob").c_str(), scratch.Path("lnk").c_str()) == 0);
  QCHECK(!env.OpenBlob(scratch.Path("lnk"), &handle, &size));        // a link is not followed
}

void TheHasherIsSha256() {
  nc::PosixEnv env(nullptr);
  std::unique_ptr<nc::Hasher> h = env.NewHasher();
  const std::string data = Bytes(1000, 'h');
  h->Update(data.data(), 400);
  h->Update(data.data() + 400, 600);
  QCHECK(h->Hex() == Sha256Hex(data.data(), data.size()));
}

void GetMapsTheTransportsAnswer() {
  Scripted t;
  t.server["https://h/a"] = Response{206, "abc"};
  nc::PosixEnv env(&t);
  std::string got;
  const nc::HttpResult r = env.Get("https://h/a", [&](long st, const void* d, std::size_t n) {
    QCHECK(st == 206);
    got.append(static_cast<const char*>(d), n);
    return true;
  }, [] { return true; });
  QCHECK(r.completed && r.status == 206 && !r.cancelled && got == "abc");
  const nc::HttpResult gone = env.Get("https://h/missing", [](long, const void*, std::size_t) { return true; }, [] { return true; });
  QCHECK(gone.status == 404);
  const nc::HttpResult stopped = env.Get("https://h/a", [](long, const void*, std::size_t) { return true; }, [] { return false; });
  QCHECK(stopped.cancelled && !stopped.completed);
  nc::PosixEnv none(nullptr);
  QCHECK(!none.Get("https://h/a", [](long, const void*, std::size_t) { return true; }, [] { return true; }).completed);
}

// The core's production start (cdn/cdn_service.h Start), on the path that starts no thread: a cache directory that cannot be made turns
// the delivery off for the run, with one Warning, and still counts as the one start of the process, so a second start is refused.
class NoDirEnv : public cdn_test::FakeEnv {
 public:
  bool MakeDirs(const std::string&) override { return false; }
};

void NoPublish(const nc::Mounted*) { QCHECK(false); }

void StartIsOneShotAndOffWithoutACacheDirectory() {
  static NoDirEnv env;  // Start keeps the env for the process; this path keeps no thread on it
  nc::Settings settings;
  const nc::RunConfig config = nc::MakeRunConfig(settings, "/no/such/cache", nc::kAndroidArm64);
  QCHECK(nc::Start(&env, config, &NoPublish));
  std::vector<std::string> lines = env.EventsNamed("cdn_start");
  QCHECK(lines.size() == 1);
  if (lines.size() == 1) {
    QCHECK(cdn_test::FakeEnv::Value(lines[0], "result") == "off" && cdn_test::FakeEnv::Value(lines[0], "reason") == "no_cache_dir");
  }
  QCHECK(!nc::Start(&env, config, &NoPublish));
  lines = env.EventsNamed("cdn_start");
  QCHECK(lines.size() == 2);
  if (lines.size() == 2) {
    QCHECK(cdn_test::FakeEnv::Value(lines[1], "result") == "refused" &&
           cdn_test::FakeEnv::Value(lines[1], "reason") == "already_started");
  }
  QCHECK(env.requests.empty());  // neither call fetched anything
}

// The server's start (cdn/cdn_service.h StartServer), one per process like the client's but on its own guard: it runs the boot half on the
// calling thread (the feed is told once, even with a CDN that has nothing) and a second start is refused with one Warning.
void StartServerRunsTheBootHalfOnceAndRefusesASecondStart() {
  static cdn_test::FakeEnv env;  // StartServer keeps the env for the process
  nc::Settings settings;
  nc::RunConfig config = nc::MakeRunConfig(settings, "/server/cache", nc::kAndroidArm64);
  int boots = 0;
  config.on_boot = [&boots](const nc::BootMount&) { ++boots; };
  QCHECK(nc::StartServer(&env, config, &NoPublish));
  QCHECK(boots == 1);
  std::vector<std::string> lines = env.EventsNamed("cdn_start");
  std::size_t failed = 0;
  for (const std::string& l : lines) {
    if (cdn_test::FakeEnv::Value(l, "role") == "server" && cdn_test::FakeEnv::Value(l, "result") == "failed") ++failed;
  }
  QCHECK(failed == 1);
  QCHECK(!nc::StartServer(&env, config, &NoPublish));
  QCHECK(boots == 1);  // the refused start tells the feed nothing
  lines = env.EventsNamed("cdn_start");
  QCHECK(!lines.empty() && cdn_test::FakeEnv::Value(lines.back(), "role") == "server" &&
         cdn_test::FakeEnv::Value(lines.back(), "result") == "refused" &&
         cdn_test::FakeEnv::Value(lines.back(), "reason") == "already_started");
}

void EventsAreOneParsableSentinelLineEachWithTypedFields() {
  ClearLog();
  nc::PosixEnv env(nullptr);
  env.Event(nc::EventLevel::kWarn, "cdn_blob", {{"result", "failed"}, {"size", 2000}, {"ms", 7}, {"name", "0x3fa6d25bc24a7b01"}});
  const std::vector<json> lines = Events("cdn_blob");
  QCHECK(lines.size() == 1);
  if (lines.size() != 1) return;
  QCHECK(lines[0]["level"] == "warn" && lines[0]["result"] == "failed" && lines[0]["name"] == "0x3fa6d25bc24a7b01");
  QCHECK(lines[0]["size"].is_number_integer() && lines[0]["size"] == 2000 && lines[0]["ms"] == 7);
}

void TheSettingsAreTheCodesDefaultsChangedByTheFile() {
  nevr_quest::AssetsChoice none;
  nc::RunConfig c = qc::MakeRunConfig(none, "/c");
  QCHECK(c.dir == "/c" && c.base_url == "https://cargo.echo.taxi/" && c.manifest_path == "v2/manifest.json.zst");
  QCHECK(c.platform.name == std::string("android-arm64") && c.source == "default" && !c.policy.required_only && c.policy.overrides.empty());
  QCHECK(nc::StateOf("lobby_posters", c.policy) == nc::LabelState::kOn && nc::StateOf("anything_else", c.policy) == nc::LabelState::kOff);
  QCHECK(nc::StateOf("game", c.policy) == nc::LabelState::kRequired);
  QCHECK(nc::StateOf("combat_content", c.policy) == nc::LabelState::kOn);  // the EchoCombat data is on by code default
  nevr_quest::AssetsChoice file;
  file.cdnUrl = "https://test.example/";
  file.manifest = "v1/test/manifest.json.zst";
  file.requiredOnly = true;
  file.labels = {{"lobby_posters", "off"}, {"extra", "required"}, {"junk", "sideways"}};
  file.source = nevr_quest::Source::kFile;
  c = qc::MakeRunConfig(file, "/c");
  QCHECK(c.base_url == "https://test.example/" && c.manifest_path == "v1/test/manifest.json.zst" && c.source == "config" && c.policy.required_only);
  QCHECK(nc::StateOf("lobby_posters", c.policy) == nc::LabelState::kOff && nc::StateOf("extra", c.policy) == nc::LabelState::kRequired);
  QCHECK(c.policy.overrides.count("junk") == 0);  // a word that is no state changes nothing
  QCHECK(c.platform.pair_count == 1 && c.platform.pairs[0].payload == 0x489bb35d53ca50e9ULL);
  QCHECK(std::string(qc::kDefaultCacheDir) == "/data/data/com.readyatdawn.r15/files/nevr/cache");
}

struct Rig {
  data_test::Scratch scratch;
  Scripted transport;
  std::string desc, pix;
  nc::RunConfig config;
  Rig() {
    desc = cdn_test::MakeFrame(248, 40);
    pix = cdn_test::MakeFrame(8388608, 2000);
    config = qc::MakeRunConfig(nevr_quest::AssetsChoice(), scratch.Path("nevr/cache"));
    config.manifest_path = "v1/test/manifest.json.zst";
    const json doc = {{"schema", "nevr-cargo-manifest"},
                      {"schema_version", 1},
                      {"labels", {{"lobby_posters", {{"entries", {Entry("0xe2efe7289d5985b8", desc, 248), Entry("0x489bb35d53ca50e9", pix, 8388608)}}}}}}};
    transport.server["https://cargo.echo.taxi/v1/test/manifest.json.zst"] = Response{206, cdn_test::ZstdFrameOf(doc.dump())};
    transport.server["https://cargo.echo.taxi/blobs/sha256/" + Sha256Hex(desc.data(), desc.size())] = Response{206, desc};
    transport.server["https://cargo.echo.taxi/blobs/sha256/" + Sha256Hex(pix.data(), pix.size())] = Response{206, pix};
  }
  static json Entry(const char* type, const std::string& blob, std::uint64_t bytes) {
    return {{"platform", "android-arm64"}, {"type", type}, {"name", "0x3fa6d25bc24a7b01"}, {"format", "zstd-frame"},
            {"sha256", Sha256Hex(blob.data(), blob.size())}, {"size", blob.size()}, {"bytes", bytes}, {"align", 16}, {"stock_size", bytes}};
  }
};

std::vector<const nc::Mounted*> g_published;
void Publish(const nc::Mounted* m) { g_published.push_back(m); }

void TheFirstLaunchOnRealFilesPublishesAShadowWhoseHandleReadsTheStoredBytes() {
  ClearLog();
  g_published.clear();
  Rig rig;
  nc::PosixEnv env(&rig.transport);
  const nc::RunResult r = nc::RunOnce(env, rig.config, &Publish, [] { return true; });
  QCHECK(r.manifest_loaded && r.fetched == 2 && r.failed == 0 && r.published);
  QCHECK(rig.transport.requests.size() == 3);
  // One store file holds both objects back to back; the index and the manifest copy sit beside it.
  QCHECK(data_test::ReadFile(rig.config.dir + "/store-0.pack") == rig.desc + rig.pix);
  const std::string idx = data_test::ReadFile(rig.config.dir + "/blobs.idx");
  QCHECK(idx.size() == nc::kIndexHeaderBytes + 2 * nc::kIndexRecordBytes && idx.compare(0, 8, "NEVRCARG") == 0);
  QCHECK(data_test::ReadFile(rig.config.dir + "/manifest.json.zst").compare(0, 4, "\x28\xB5\x2F\xFD") == 0);  // the frame as published
  // The worker's lines, in order: limits and store first, then the plan, the objects' progress and the mount.
  QCHECK(EventOrder().find("cdn_start,cdn_manifest,cdn_plan,") != std::string::npos);
  QCHECK(EventOrder().find("cdn_mounted,cdn_done") != std::string::npos);
  QCHECK(EventOrder().rfind("cdn_limits,cdn_store,", 0) == 0);
  QCHECK(g_published.size() == 1 && g_published[0]->shadow != nullptr);
  if (g_published.size() != 1 || !g_published[0]->shadow) return;
  QCHECK(g_published[0]->files == 1);
  nevr_shadow::Found f;
  QCHECK(g_published[0]->shadow->Find(0x489bb35d53ca50e9ULL, 0x3fa6d25bc24a7b01ULL, &f));
  QCHECK(f.compressed == rig.pix.size() && f.decompressed == 8388608 && f.chunk >= nevr_shadow::kFirstChunkIndex && f.file_offset == rig.desc.size());
  // What the engine would do with the request: read `compressed` bytes at the chunk's file offset through the handle.
  std::string viaHandle(f.compressed, '\0');
  std::size_t got = 0;
  QCHECK(env.ReadBlob(f.handle, f.file_offset, &viaHandle[0], viaHandle.size(), &got) && got == rig.pix.size() && viaHandle == rig.pix);
  // The store file is replaced by other bytes (a rename over it); the held handle still reads what was stored.
  const std::string path = rig.config.dir + "/store-0.pack";
  data_test::WriteFile(path + ".new", std::string(rig.desc.size() + rig.pix.size(), 'Z'));
  QCHECK(::rename((path + ".new").c_str(), path.c_str()) == 0);
  std::string again(rig.pix.size(), '\0');
  QCHECK(env.ReadBlob(f.handle, f.file_offset, &again[0], again.size(), &got) && again == rig.pix);
}

void TheSecondLaunchMountsFromTheStoreAndMakesNoBlobRequest() {
  ClearLog();
  g_published.clear();
  Rig rig;
  {
    nc::PosixEnv env(&rig.transport);
    nc::RunOnce(env, rig.config, &Publish, [] { return true; });
  }
  rig.transport.requests.clear();
  g_published.clear();
  ClearLog();
  nevr_shadow::Shadow::ResetChunkCounterForTest();  // the second launch is a new process
  nc::PosixEnv env(&rig.transport);
  const nc::RunResult r = nc::RunOnce(env, rig.config, &Publish, [] { return true; });
  QCHECK(r.fetched == 0 && r.cached == 2 && r.failed == 0);
  QCHECK(rig.transport.requests.size() == 1);  // the manifest alone
  QCHECK(g_published.size() == 1);             // the boot mount; the worker finds nothing new to mount
  const std::vector<json> mounted = Events("cdn_mounted");
  QCHECK(mounted.size() == 1 && mounted[0]["source"] == "boot" && mounted[0]["records"] == 2 && mounted[0]["chunk_base"] == "0x01000000");
}

// The default manifest is v2; the CDN holds v1 alone until v2 is published (PLAN-v5 5.1, X9). The rig's manifest is moved to the key a
// case names, and the run uses the code's default path.
constexpr const char* kV1Url = "https://cargo.echo.taxi/v1/manifest.json.zst";
constexpr const char* kV2Url = "https://cargo.echo.taxi/v2/manifest.json.zst";
constexpr long kUnavailable = 503;

void UseDefaultManifestPathWithKeys(Rig& rig, bool v1, bool v2) {
  const Response manifest = rig.transport.server["https://cargo.echo.taxi/v1/test/manifest.json.zst"];
  rig.transport.server.erase("https://cargo.echo.taxi/v1/test/manifest.json.zst");
  if (v1) rig.transport.server[kV1Url] = manifest;
  if (v2) rig.transport.server[kV2Url] = manifest;
  rig.config.manifest_path = nc::kDefaultManifestPath;
}

bool Requested(const Rig& rig, const char* url) {
  for (const std::string& r : rig.transport.requests) {
    if (r == url) return true;
  }
  return false;
}

void ACdnWithNoV2KeyServesV1sLabelsAndLogsTheFallbackOnce() {
  ClearLog();
  g_published.clear();
  Rig rig;
  UseDefaultManifestPathWithKeys(rig, /*v1=*/true, /*v2=*/false);
  nc::PosixEnv env(&rig.transport);
  const nc::RunResult r = nc::RunOnce(env, rig.config, &Publish, [] { return true; });
  QCHECK(r.manifest_loaded && r.fetched == 2 && r.failed == 0 && r.published);  // v1's lobby_posters mounted
  QCHECK(Requested(rig, kV2Url) && Requested(rig, kV1Url));
  const std::vector<json> manifest = Events("cdn_manifest");
  int fallbacks = 0;
  for (const json& m : manifest) {
    if (m.value("result", "") != "fallback") continue;
    ++fallbacks;
    QCHECK(m["level"] == "info" && m["from"] == "v2" && m["to"] == "v1" && m["status"] == 404);
    QCHECK(m.value("consequence", "") == "labels with scripts are not offered; v1's labels mount as before");
  }
  QCHECK(fallbacks == 1);
  QCHECK(!manifest.empty() && manifest.back()["result"] == "loaded" && manifest.back()["url"] == kV1Url);
}

void TheWholeGameLaunchFallsBackToV1TooWhenTheCdnHasNoV2Key() {
  ClearLog();
  g_published.clear();
  Rig rig;
  UseDefaultManifestPathWithKeys(rig, /*v1=*/true, /*v2=*/false);
  nc::PosixEnv env(&rig.transport);
  const nc::FirstRunResult r = nc::FirstRun(env, rig.config, &Publish, [] { return true; });
  QCHECK(r.ok && Requested(rig, kV1Url));
  QCHECK(Events("cdn_manifest").size() == 2);  // the fallback, then v1's manifest loaded
}

void WithBothKeysV2IsReadAndV1IsNeverAsked() {
  ClearLog();
  g_published.clear();
  Rig rig;
  UseDefaultManifestPathWithKeys(rig, /*v1=*/true, /*v2=*/true);
  nc::PosixEnv env(&rig.transport);
  const nc::RunResult r = nc::RunOnce(env, rig.config, &Publish, [] { return true; });
  QCHECK(r.manifest_loaded && r.fetched == 2 && r.failed == 0);
  QCHECK(Requested(rig, kV2Url) && !Requested(rig, kV1Url));
  for (const json& m : Events("cdn_manifest")) QCHECK(m.value("result", "") != "fallback");
  const std::vector<json> loaded = Events("cdn_manifest");
  QCHECK(!loaded.empty() && loaded.back()["url"] == kV2Url);
}

void AnOutageOnV2IsTheFailedFetchAndNeverFallsBack() {
  ClearLog();
  g_published.clear();
  Rig rig;
  UseDefaultManifestPathWithKeys(rig, /*v1=*/true, /*v2=*/false);
  rig.transport.server[kV2Url] = Response{kUnavailable, ""};
  nc::PosixEnv env(&rig.transport);
  const nc::RunResult r = nc::RunOnce(env, rig.config, &Publish, [] { return true; });
  QCHECK(!r.manifest_loaded && std::string(r.stopped) == nc::kStoppedManifestFailed && r.fetched == 0);
  QCHECK(!Requested(rig, kV1Url));
  const std::vector<json> manifest = Events("cdn_manifest");
  QCHECK(manifest.size() == 1 && manifest[0]["result"] == "failed" && manifest[0]["http_status"] == kUnavailable &&
         manifest[0]["url"] == kV2Url);
}

}  // namespace

// ── the boot-only labels through RunOnce and MakeRunConfig (R6-b) ──────────────────────────────────────────────────────────

const char* const kSvcBase = "https://cargo.echo.taxi/";
const char* const kSvcManifest = "v1/allassets/test/manifest.json.zst";
constexpr std::uint64_t kSvcType = 0x2a41cf1c1d9e5d32ULL;

struct SvcObject {
  std::string frame;
  std::string sha;
  std::uint64_t name = 0;
  std::uint64_t bytes = 0;
};

SvcObject SvcMake(std::uint64_t bytes, std::size_t size, char fill, std::uint64_t name) {
  SvcObject o;
  o.frame = cdn_test::MakeFrame(bytes, size, fill);
  o.sha = cdn_test::Sha256Of(o.frame);
  o.name = name;
  o.bytes = bytes;
  return o;
}

// The entries of `objects` as the manifest states them.
nlohmann::ordered_json SvcEntries(const std::vector<SvcObject>& objects) {
  nlohmann::ordered_json entries = nlohmann::ordered_json::array();
  for (const SvcObject& o : objects) {
    entries.push_back({{"platform", "android-arm64"}, {"type", "0x2a41cf1c1d9e5d32"}, {"name", nc::FormatHex64(o.name)},
                       {"format", "zstd-frame"}, {"sha256", o.sha}, {"size", o.frame.size()}, {"bytes", o.bytes}, {"align", 16}});
  }
  return entries;
}

// The manifest of `objects` (combat_content) and, when given, `lobby` (lobby_posters), as the CDN publishes it (one zstd frame).
std::string SvcManifestBody(const std::vector<SvcObject>& objects, const std::vector<SvcObject>& lobby = {}) {
  nlohmann::ordered_json labels = {{"combat_content", {{"entries", SvcEntries(objects)}}}};
  if (!lobby.empty()) labels["lobby_posters"] = {{"entries", SvcEntries(lobby)}};
  return cdn_test::ZstdFrameOf(nlohmann::ordered_json{{"schema", "nevr-cargo-manifest"}, {"schema_version", 1}, {"labels", labels},
                                                      {"empty", nlohmann::ordered_json::array()}}
                                   .dump());
}

void ServeSvcSet(cdn_test::FakeEnv& env, const std::vector<SvcObject>& objects, const std::vector<SvcObject>& lobby = {}) {
  env.server[std::string(kSvcBase) + kSvcManifest] = cdn_test::Response{200, SvcManifestBody(objects, lobby), std::string::npos, ""};
  for (const SvcObject& o : objects) env.server[std::string(kSvcBase) + "blobs/sha256/" + o.sha] = cdn_test::Response{200, o.frame, std::string::npos, ""};
  for (const SvcObject& o : lobby) env.server[std::string(kSvcBase) + "blobs/sha256/" + o.sha] = cdn_test::Response{200, o.frame, std::string::npos, ""};
}

bool SetHoldsName(const nc::Mounted* m, std::uint64_t name) {
  nevr_shadow::Found f;
  return m->shadow != nullptr && m->shadow->Find(kSvcType, name, &f);
}

// RunOnce's boot mount hands the fetch the set it published, so the fetch keeps the boot set's combat records: the set the fetch
// publishes (for its new lobby object) holds A's combat records and never B's.
void RunOnceHandsTheBootManifestToTheFetch() {
  g_published.clear();
  const std::vector<SvcObject> a = {SvcMake(300, 120, 'a', 0x100), SvcMake(301, 127, 'b', 0x101)};
  const std::vector<SvcObject> b = {SvcMake(500, 130, 'p', 0x200), SvcMake(501, 137, 'q', 0x201)};
  const std::vector<SvcObject> lobby = {SvcMake(700, 140, 'm', 0x300)};
  cdn_test::FakeEnv env;
  nc::RunConfig c;
  c.dir = "/cache";
  c.base_url = kSvcBase;
  c.manifest_path = kSvcManifest;
  c.platform = nc::kAndroidArm64;
  const auto keepGoing = [] { return true; };
  ServeSvcSet(env, a);
  nc::RunOnce(env, c, &Publish, keepGoing);  // the first launch: A is fetched and published
  QCHECK(g_published.size() == 1);
  ServeSvcSet(env, b, lobby);
  c.boot_only = {"combat_content"};
  nc::RunOnce(env, c, &Publish, keepGoing);  // the boot mount publishes A; the fetch brings B, which waits, and publishes its lobby
  QCHECK(g_published.size() == 3);
  if (g_published.size() == 3) {
    const nc::Mounted* boot = g_published[1];
    QCHECK(boot->records == 2 && SetHoldsName(boot, 0x100) && SetHoldsName(boot, 0x101));
    const nc::Mounted* fetched = g_published[2];
    QCHECK(fetched->records == 3 && SetHoldsName(fetched, 0x100) && SetHoldsName(fetched, 0x101) && SetHoldsName(fetched, 0x300));
    QCHECK(!SetHoldsName(fetched, 0x200) && !SetHoldsName(fetched, 0x201));
  }
}

// The Windows client's boot-only labels; the Quest's list stays empty.
void MakeRunConfigGivesTheWindowsClientItsBootOnlyLabels() {
  const nc::RunConfig windows = nc::MakeRunConfig(nc::Settings{}, "/c", nc::kWindowsX64);
  QCHECK((windows.boot_only == std::vector<std::string>{"combat_content"}));
  QCHECK(nc::MakeRunConfig(nc::Settings{}, "/c", nc::kAndroidArm64).boot_only.empty());
}

// The wall clock (UnixMs): milliseconds since 1970-01-01 UTC, the clock a saved manifest's age is measured on across starts. It agrees
// with the C++ system clock, which counts from the same epoch, to within the time between the two reads.
void TheWallClockIsMillisecondsSinceTheUnixEpoch() {
  constexpr std::uint64_t kAgreeWithinMs = 1000;
  nc::PosixEnv env(nullptr);
  const std::uint64_t before = static_cast<std::uint64_t>(
      std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count());
  const std::uint64_t ours = env.UnixMs();
  QCHECK(ours != 0);
  QCHECK(ours + kAgreeWithinMs >= before && ours <= before + kAgreeWithinMs);
}

int main() {
  sentinel::SetLogSink(&Sink);
  TheWallClockIsMillisecondsSinceTheUnixEpoch();
  ThePosixEnvWorksOnRealFiles();
  TheDeviceFactsAreTheMachinesOwnNumbers();
  ABlobIsOpenedReadOnlyAndReadAtAnyOffset();
  TheHasherIsSha256();
  GetMapsTheTransportsAnswer();
  EventsAreOneParsableSentinelLineEachWithTypedFields();
  TheSettingsAreTheCodesDefaultsChangedByTheFile();
  StartIsOneShotAndOffWithoutACacheDirectory();
  StartServerRunsTheBootHalfOnceAndRefusesASecondStart();
  TheFirstLaunchOnRealFilesPublishesAShadowWhoseHandleReadsTheStoredBytes();
  TheSecondLaunchMountsFromTheStoreAndMakesNoBlobRequest();
  ACdnWithNoV2KeyServesV1sLabelsAndLogsTheFallbackOnce();
  TheWholeGameLaunchFallsBackToV1TooWhenTheCdnHasNoV2Key();
  WithBothKeysV2IsReadAndV1IsNeverAsked();
  AnOutageOnV2IsTheFailedFetchAndNeverFallsBack();
  RunOnceHandsTheBootManifestToTheFetch();
  MakeRunConfigGivesTheWindowsClientItsBootOnlyLabels();
  if (std::getenv("NEVR_CDN_PRINT_LOG") != nullptr) {  // the sentinel's own JSON lines of the last run, for a commit message or a person
    for (const std::string& line : g_lines) std::printf("%s\n", line.c_str());
  }
  sentinel::SetLogSink(nullptr);
  if (quest_test::Failures() != 0) {
    std::fprintf(stderr, "cdn_service_test: %d check(s) failed\n", quest_test::Failures());
    return 1;
  }
  std::printf("cdn_service_test: all checks passed\n");
  return 0;
}
