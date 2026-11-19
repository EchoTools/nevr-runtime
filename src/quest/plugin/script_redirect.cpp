// Built with -fno-exceptions (dlopen_hook.cpp, which calls RewriteLoadName from its handler, is built that way).
#include "quest/plugin/script_redirect.h"

#include <dlfcn.h>
#include <sys/stat.h>
#include <unistd.h>

#include <atomic>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <set>
#include <string>

#include "core/map_script_check.h"
#include "hook_log.h"

namespace nevr_quest::script_redirect {

namespace {

constexpr std::size_t kHashDigits = 16;
constexpr std::size_t kMissingCapacity = kMaxEntries * (kNameCapacity + 1);

std::atomic<std::uint32_t> g_count{0};  // names in force; written once, release-stored after g_hashes
std::atomic<bool> g_busy{false};        // a registration holds the claim: it has not yet stored g_count or given the claim up
std::atomic<bool> g_logEveryLoad{false};  // the development build's per-load lines (SetLogEveryLoad)
std::atomic<void (*)() noexcept> g_beforeClaimHook{nullptr};  // tests only (SetBeforeClaimHookForTest)
std::uint64_t g_hashes[kMaxEntries] = {};

// The last '/'-separated component of `name`.
const char* FinalComponent(const char* name) noexcept {
  const char* const slash = std::strrchr(name, '/');
  return slash != nullptr ? slash + 1 : name;
}

// True when `path` names a regular file. A directory or a link to one with the library's name is not a library.
bool IsRegularFile(const char* path) noexcept {
  struct stat st {};
  return ::stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

// What each refusal token means, in words. The log's `reason` is always the token; this text is its own field, `detail`.
const char* ReasonDetail(const char* token) noexcept {
  struct Row {
    const char* token;
    const char* detail;
  };
  static constexpr Row kRows[] = {
      {"argument_out_of_range", "the plugin id or hash list is null, or the count is outside 1..16"},
      {"duplicate_hash", "the hash list names one stock library twice"},
      {"no_library_directory", "the host has no native library directory to check the combat libraries in"},
      {"already_registered", "a registration is already in force, or one is being decided"},
      {"dladdr_failed", "the loader could not say which file the sentinel was loaded from"},
      {"library_path_missing", "the loader gave no usable path for the sentinel's own library"},
      {"library_inside_apk", "the native library is mapped from the APK, not extracted to disk"},
      {"library_path_has_no_directory", "the sentinel's library path has no directory part"},
      {"library_path_too_long", "the sentinel's library directory does not fit the host's path buffer"},
  };
  for (const Row& row : kRows) {
    if (std::strcmp(row.token, token) == 0) return row.detail;
  }
  return "";
}

NevrScriptRedirectResult Refuse(NevrScriptRedirectResult result, const char* who, const char* reason) noexcept {
  sentinel::LogFields(sentinel::LogLevel::kError, "script_redirect",
                      {{"op", "register"}, {"result", ResultName(result)}, {"plugin", who}, {"registry", ArmedCount()},
                       {"reason", reason}, {"detail", ReasonDetail(reason)}});
  return result;
}

}  // namespace

bool RedirectName(std::uint64_t hash, char* out, std::size_t cap) noexcept {
  static constexpr char kHex[] = "0123456789abcdef";
  static constexpr char kTail[] = "_nevr.so";  // with its NUL
  const std::size_t length = 3 + kHashDigits + sizeof kTail - 1;
  if (out == nullptr || cap < length + 1) return false;
  out[0] = 'l';
  out[1] = 'i';
  out[2] = 'b';
  for (std::size_t i = 0; i < kHashDigits; ++i) {
    out[3 + i] = kHex[(hash >> (60 - 4 * i)) & 0xFu];
  }
  std::memcpy(out + 3 + kHashDigits, kTail, sizeof kTail);
  return true;
}

bool ParseScriptName(const char* name, std::uint64_t* hash) noexcept {
  if (name == nullptr || hash == nullptr) return false;
  const char* const base = FinalComponent(name);
  const std::size_t length = std::strlen(base);
  const char* digits = nullptr;
  if (length == 3 + kHashDigits + 3 && std::strncmp(base, "lib", 3) == 0) {
    digits = base + 3;
  } else if (length == kHashDigits + 3) {
    digits = base;
  } else {
    return false;
  }
  if (std::strcmp(digits + kHashDigits, ".so") != 0) return false;
  std::uint64_t value = 0;
  for (std::size_t i = 0; i < kHashDigits; ++i) {
    const char c = digits[i];
    std::uint64_t nibble = 0;
    if (c >= '0' && c <= '9') {
      nibble = static_cast<std::uint64_t>(c - '0');
    } else if (c >= 'a' && c <= 'f') {
      nibble = static_cast<std::uint64_t>(c - 'a' + 10);
    } else {
      return false;
    }
    value = (value << 4) | nibble;
  }
  *hash = value;
  return true;
}

const char* RewriteLoadName(const char* name, char* buf, std::size_t cap) noexcept {
  if (name == nullptr) return name;
  std::uint64_t hash = 0;
  if (!ParseScriptName(name, &hash)) return name;  // not a script library: no line, the name passes unchanged
  const std::uint32_t count = g_count.load(std::memory_order_acquire);
  bool registered = false;
  for (std::uint32_t i = 0; i < count && !registered; ++i) registered = g_hashes[i] == hash;
  const bool redirect = registered && RedirectName(hash, buf, cap);
  if (registered && !redirect) {
    // A name the registry holds that cannot be rewritten (the caller's buffer is too small): the game gets the stock
    // library, which is not what the registration promised.
    sentinel::LogFields(sentinel::LogLevel::kWarn, "script_redirect_skipped",
                        {{"name", name}, {"reason", "buffer_too_small"}, {"buffer", static_cast<long long>(cap)},
                         {"consequence", "the game loads the stock library"}});
    return name;
  }
  if (!redirect) {
    // Per-item detail: the development build's log only (SetLogEveryLoad). The sentinel has no Debug level; the plugin
    // loader's Debug lines take the same shape (Info, dropped in a release build).
    if (g_logEveryLoad.load(std::memory_order_relaxed)) {
      sentinel::LogFields(sentinel::LogLevel::kInfo, "script_load",
                          {{"name", name}, {"registry_set", count != 0 ? "true" : "false"}, {"redirected", "false"},
                           {"verbosity", "debug"}});
    }
    return name;
  }
  char hex[19];
  sentinel::LogFields(sentinel::LogLevel::kInfo, "script_redirected",
                      {{"from", name}, {"to", buf}, {"hash", sentinel::HexString(hex, hash)}});
  return buf;
}

void* OpenRedirected(void* (*loader)(const char* name, int flags), const char* name, int flags, char* buf,
                     std::size_t cap) noexcept {
  const char* const loadName = RewriteLoadName(name, buf, cap);
  void* handle = loader(loadName, flags);
  if (handle == nullptr && loadName != name) {
    // A redirected load that failed fails loudly: the game gets the loader's null, and the names and dlerror() say why.
    const int savedErrno = errno;
    const char* const reason = dlerror();  // reading the loader's error clears it
    sentinel::LogFields(sentinel::LogLevel::kError, "script_redirect_failed",
                        {{"from", name}, {"to", loadName}, {"dlerror", reason != nullptr ? reason : "(none)"}});
    // The game's next dlerror() must still say why its load failed, so the same open is issued again: it fails the same
    // way and the loader's text for the redirected name is readable once more. (The stock name is never opened here: that
    // would load the library the redirect replaces.) An open that succeeds on this second try is the game's handle.
    handle = loader(loadName, flags);
    if (handle != nullptr) {
      sentinel::LogFields(sentinel::LogLevel::kWarn, "script_redirect_recovered",
                          {{"from", name}, {"to", loadName},
                           {"consequence", "the second open of the combat library succeeded; the game gets its handle"}});
    }
    errno = savedErrno;
  }
  return handle;
}

NevrScriptRedirectResult RegisterIn(const char* libraryDir, const char* pluginId, const std::uint64_t* hashes,
                                    std::uint32_t count) noexcept {
  const char* const who = pluginId != nullptr ? pluginId : "(null)";
  if (pluginId == nullptr || hashes == nullptr || count == 0 || count > kMaxEntries) {
    return Refuse(NEVR_SCRIPT_REDIRECT_BAD_ARGUMENT, who, "argument_out_of_range");
  }
  for (std::uint32_t i = 0; i < count; ++i) {
    for (std::uint32_t j = i + 1; j < count; ++j) {
      if (hashes[i] == hashes[j]) return Refuse(NEVR_SCRIPT_REDIRECT_BAD_ARGUMENT, who, "duplicate_hash");
    }
  }
  if (libraryDir == nullptr) return Refuse(NEVR_SCRIPT_REDIRECT_NO_LIBRARY_DIR, who, "no_library_directory");
  // Claim first, then look: g_count only changes while the claim is held, so a registration that finished before the
  // claim is seen here, and one still deciding makes the claim fail. (Looking at g_count before the claim would let a
  // second registration slip in between and overwrite g_hashes under the dlopen handler's readers.) The plugin loader
  // runs plugin init under one mutex, so this is not reached concurrently today; the claim keeps it true if that changes.
  if (const auto hook = g_beforeClaimHook.load(std::memory_order_acquire)) hook();
  bool expected = false;
  if (!g_busy.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
    return Refuse(NEVR_SCRIPT_REDIRECT_ALREADY_ARMED, who, "already_registered");
  }
  if (g_count.load(std::memory_order_acquire) != 0) {
    g_busy.store(false, std::memory_order_release);
    return Refuse(NEVR_SCRIPT_REDIRECT_ALREADY_ARMED, who, "already_registered");
  }
  // Every name must be a file in the library directory before any is registered (all or nothing).
  char missing[kMissingCapacity] = {};
  std::size_t missingLength = 0;
  std::uint32_t missingCount = 0;
  char name[kNameCapacity];
  char path[1024];
  for (std::uint32_t i = 0; i < count; ++i) {
    if (!RedirectName(hashes[i], name, sizeof name)) continue;  // cannot happen: the buffer holds the name
    std::snprintf(path, sizeof path, "%s/%s", libraryDir, name);
    if (IsRegularFile(path)) continue;
    ++missingCount;
    const std::size_t length = std::strlen(name);
    if (missingLength + length + 2 <= sizeof missing) {
      if (missingLength != 0) missing[missingLength++] = ',';
      std::memcpy(missing + missingLength, name, length);
      missingLength += length;
      missing[missingLength] = '\0';
    }
  }
  if (missingCount != 0) {
    g_busy.store(false);
    sentinel::LogFields(sentinel::LogLevel::kError, "script_redirect",
                        {{"op", "register"}, {"result", ResultName(NEVR_SCRIPT_REDIRECT_MISSING_LIBRARY)},
                         {"plugin", who}, {"registry", 0}, {"missing_count", missingCount}, {"missing", missing},
                         {"consequence", "no script library is redirected; the game loads the stock files"}});
    return NEVR_SCRIPT_REDIRECT_MISSING_LIBRARY;
  }
  for (std::uint32_t i = 0; i < count; ++i) g_hashes[i] = hashes[i];
  g_count.store(count, std::memory_order_release);
  g_busy.store(false);
  sentinel::LogFields(sentinel::LogLevel::kInfo, "script_redirect",
                      {{"op", "register"}, {"result", ResultName(NEVR_SCRIPT_REDIRECT_OK)}, {"plugin", who},
                       {"registry", count}, {"status", "armed"},
                       {"consequence", "the game's loads of these stock script libraries open the combat build"}});
  return NEVR_SCRIPT_REDIRECT_OK;
}

const char* LibraryDirectoryOf(const char* path, char* dir, std::size_t cap) noexcept {
  if (path == nullptr || dir == nullptr || cap == 0) return "library_path_missing";
  // A library the loader maps out of the APK (a store APK that does not extract native libraries) is named
  // base.apk!/lib/<abi>/<file>: that directory is not on disk, so the names in it cannot be checked as files.
  if (std::strstr(path, ".apk!/") != nullptr) return "library_inside_apk";
  const char* const slash = std::strrchr(path, '/');
  if (slash == nullptr) return "library_path_has_no_directory";
  if (static_cast<std::size_t>(slash - path) + 1 > cap) return "library_path_too_long";
  const std::size_t dirLength = static_cast<std::size_t>(slash - path);
  std::memcpy(dir, path, dirLength);
  dir[dirLength] = '\0';
  return nullptr;
}

NevrScriptRedirectResult RegisterFromLibraryPath(const char* pluginId, const char* libraryPath,
                                                const std::uint64_t* hashes, std::uint32_t count) noexcept {
  const char* const who = pluginId != nullptr ? pluginId : "(null)";
  char dir[512];
  if (const char* const reason = LibraryDirectoryOf(libraryPath, dir, sizeof dir)) {
    return Refuse(NEVR_SCRIPT_REDIRECT_NO_LIBRARY_DIR, who, reason);
  }
  return RegisterIn(dir, pluginId, hashes, count);
}

NevrScriptRedirectResult Register(const char* pluginId, const std::uint64_t* hashes, std::uint32_t count) noexcept {
  const char* const who = pluginId != nullptr ? pluginId : "(null)";
  // This is the same dladdr-then-directory step as plugin_runtime.cpp's OwnDirectory and plugin_platform.cpp's DirectoryOf,
  // kept apart on purpose: those return std::string, which allocates and throws, and this file is built -fno-exceptions
  // and linked alone into the dlopen handler's host tests (plugin_platform.cpp pulls in the whole loader). The buffer
  // form here also refuses an APK-mapped library, which the string form would hand back as a directory that is not on disk.
  Dl_info info{};
  if (dladdr(reinterpret_cast<const void*>(&Register), &info) == 0 || info.dli_fname == nullptr) {
    return Refuse(NEVR_SCRIPT_REDIRECT_NO_LIBRARY_DIR, who, "dladdr_failed");
  }
  return RegisterFromLibraryPath(pluginId, info.dli_fname, hashes, count);
}

void LogState() noexcept {
  const std::uint32_t count = g_count.load(std::memory_order_acquire);
  sentinel::LogFields(sentinel::LogLevel::kInfo, "script_redirect",
                      {{"op", "state"}, {"site", "dlopen"}, {"registry", count},
                       {"status", count != 0 ? "armed" : "pass-through"}});
}

std::uint32_t ArmedCount() noexcept { return g_count.load(std::memory_order_acquire); }

const char* ResultName(NevrScriptRedirectResult result) noexcept {
  switch (result) {
    case NEVR_SCRIPT_REDIRECT_OK: return "ok";
    case NEVR_SCRIPT_REDIRECT_BAD_ARGUMENT: return "bad_argument";
    case NEVR_SCRIPT_REDIRECT_ALREADY_ARMED: return "already_armed";
    case NEVR_SCRIPT_REDIRECT_MISSING_LIBRARY: return "missing_library";
    case NEVR_SCRIPT_REDIRECT_NO_LIBRARY_DIR: return "no_library_dir";
  }
  return "unknown";
}

void SetLogEveryLoad(bool on) noexcept { g_logEveryLoad.store(on, std::memory_order_relaxed); }

bool LogsEveryLoad() noexcept { return g_logEveryLoad.load(std::memory_order_relaxed); }

void SetBeforeClaimHookForTest(void (*hook)() noexcept) noexcept { g_beforeClaimHook.store(hook, std::memory_order_release); }

void SetClaimHeldForTest(bool held) noexcept { g_busy.store(held); }

void ResetForTest() noexcept {
  g_count.store(0, std::memory_order_release);
  g_busy.store(false);
  g_logEveryLoad.store(false);
  g_beforeClaimHook.store(nullptr);
}

namespace map_scripts {

namespace {

enum State : std::uint8_t { kHeld = 1, kServed = 2, kPulling = 3, kWithdrawn = 4 };

struct Slot {
  std::uint64_t hash = 0;            // immutable once the slot is published
  char owner[kOwnerCapacity] = {};   // immutable once the slot is published
  char sha256[nevr_cdn::kSha256HexChars + 1] = {};  // the pinned digest (empty for a marker slot); immutable once published
  std::atomic<std::uint8_t> state{0};
  std::atomic<bool> logged{false};   // map_script_served written
};

Slot g_slots[kMaxMapScripts];
std::atomic<std::uint32_t> g_used{0};  // slots [0, g_used) are published; release-stored after the slot is written
std::mutex& g_writers() {
  static std::mutex instance;  // function-local: no load-time initializer in the sentinel (tools/check_quest_static_init.sh)
  return instance;
}

std::set<std::string>& RevokedDigests() {
  static std::set<std::string> instance;  // function-local: no load-time initializer; read and written under g_writers()
  return instance;
}

bool Live(std::uint8_t state) noexcept { return state == kHeld || state == kServed || state == kPulling; }

bool RedirectHolds(std::uint64_t hash) noexcept {
  const std::uint32_t count = g_count.load(std::memory_order_acquire);
  for (std::uint32_t i = 0; i < count; ++i) {
    if (g_hashes[i] == hash) return true;
  }
  return false;
}

void LogRefusedWithdraw(const char* owner, const char* reason, std::uint64_t hash) noexcept {
  char hex[19];
  sentinel::LogFields(sentinel::LogLevel::kWarn, "map_script",
                      {{"tag", kMapsTag}, {"op", "withdraw"}, {"owner", owner}, {"refused", reason}, {"hash", sentinel::HexString(hex, hash)},
                       {"consequence", "the game loaded this map script, so the map keeps it for the process"}});
}

}  // namespace

const char* Admit(const char* owner, std::uint64_t hash, const char* sha256) noexcept {
  if (owner == nullptr || owner[0] == '\0' || std::strlen(owner) >= kOwnerCapacity) return "bad_owner";
  if (hash == 0) return "bad_hash";
  const std::lock_guard<std::mutex> lock(g_writers());
  nevr_map_script::ClaimFacts facts;
  // KNOWN-WRONG #TBD: stock_hash is set only for the hashes the combat redirect rewrites (RedirectHolds), not for every stock
  // library in the APK (465 in script_image_rules.h's Quest set), so a manifest that pins one of those is held. ADR 0048
  // decision 6 refuses every stock hash; the PC provider (script_provider.cpp RegisterHeld/CheckClaimLocked) does.
  facts.revoked = sha256 != nullptr && RevokedDigests().count(sha256) != 0;
  facts.stock = RedirectHolds(hash);
  const std::uint32_t used = g_used.load(std::memory_order_relaxed);
  for (std::uint32_t i = 0; i < used; ++i) {
    const Slot& slot = g_slots[i];
    const std::uint8_t state = slot.state.load(std::memory_order_acquire);
    if (state == kWithdrawn && std::strcmp(slot.owner, owner) == 0) facts.withdrawn = true;
    if (Live(state) && slot.hash == hash) facts.duplicate = true;
  }
  if (const char* token = nevr_map_script::ClaimRefusal(facts)) return token;
  if (used == kMaxMapScripts) return "table_full";
  Slot& slot = g_slots[used];
  slot.hash = hash;
  std::memcpy(slot.owner, owner, std::strlen(owner) + 1);
  slot.sha256[0] = '\0';
  if (sha256 != nullptr && std::strlen(sha256) <= nevr_cdn::kSha256HexChars) {
    std::memcpy(slot.sha256, sha256, std::strlen(sha256) + 1);
  }
  slot.logged.store(false, std::memory_order_relaxed);
  slot.state.store(kHeld, std::memory_order_relaxed);
  g_used.store(used + 1, std::memory_order_release);
  return nullptr;
}

std::size_t Withdraw(const char* owner) noexcept {
  if (owner == nullptr || std::strlen(owner) >= kOwnerCapacity) return 0;
  const std::lock_guard<std::mutex> lock(g_writers());
  const std::uint32_t used = g_used.load(std::memory_order_relaxed);
  // Phase 1: every live entry of the owner goes Held -> Pulling. A loaded one refuses the whole withdraw.
  for (std::uint32_t i = 0; i < used; ++i) {
    Slot& slot = g_slots[i];
    if (std::strcmp(slot.owner, owner) != 0) continue;
    std::uint8_t expected = kHeld;
    if (slot.state.compare_exchange_strong(expected, kPulling, std::memory_order_acq_rel) || expected != kServed) continue;
    for (std::uint32_t j = 0; j < i; ++j) {
      std::uint8_t pulling = kPulling;
      if (std::strcmp(g_slots[j].owner, owner) == 0) {
        g_slots[j].state.compare_exchange_strong(pulling, kHeld, std::memory_order_acq_rel);
      }
    }
    LogRefusedWithdraw(owner, "withdraw_after_load", slot.hash);
    return 0;
  }
  // Phase 2: Pulling -> Withdrawn. NoteLoad also takes Pulling to Served, so a load in between keeps its entry.
  std::size_t dropped = 0;
  bool any = false;
  for (std::uint32_t i = 0; i < used; ++i) {
    Slot& slot = g_slots[i];
    if (std::strcmp(slot.owner, owner) != 0) continue;
    std::uint8_t expected = kPulling;
    if (slot.state.compare_exchange_strong(expected, kWithdrawn, std::memory_order_acq_rel)) {
      ++dropped;
      any = true;
    } else if (expected == kServed) {
      LogRefusedWithdraw(owner, "withdraw_raced_load", slot.hash);
    } else if (expected == kWithdrawn) {
      any = true;
    }
  }
  if (!any) {
    // A set that failed before any of its scripts was held bars its owner all the same, as the PC provider does: a marker
    // slot (hash 0, withdrawn) records it. A full table records nothing, and then Admit refuses every owner table_full.
    if (used == kMaxMapScripts) return 0;
    Slot& marker = g_slots[used];
    marker.hash = 0;
    marker.sha256[0] = '\0';
    std::memcpy(marker.owner, owner, std::strlen(owner) + 1);
    marker.logged.store(false, std::memory_order_relaxed);
    marker.state.store(kWithdrawn, std::memory_order_relaxed);
    g_used.store(used + 1, std::memory_order_release);
  }
  if (dropped != 0) {
    sentinel::LogFields(sentinel::LogLevel::kInfo, "map_script",
                        {{"tag", kMapsTag}, {"op", "withdraw"}, {"owner", owner}, {"dropped", static_cast<long long>(dropped)}});
  }
  return dropped;
}

void SetRevoked(const std::vector<std::string>& revoked_sha256) {
  const std::lock_guard<std::mutex> lock(g_writers());
  RevokedDigests().insert(revoked_sha256.begin(), revoked_sha256.end());
  const std::uint32_t used = g_used.load(std::memory_order_relaxed);
  for (std::uint32_t i = 0; i < used; ++i) {
    Slot& slot = g_slots[i];
    if (slot.sha256[0] == '\0' || RevokedDigests().count(slot.sha256) == 0) continue;
    char hex[19];
    std::uint8_t expected = kHeld;
    if (slot.state.compare_exchange_strong(expected, kWithdrawn, std::memory_order_acq_rel)) {
      sentinel::LogFields(sentinel::LogLevel::kWarn, "map_script",
                          {{"tag", kMapsTag}, {"op", "drop"}, {"owner", slot.owner}, {"hash", sentinel::HexString(hex, slot.hash)},
                           {"reason", "revoked"}, {"sha256", slot.sha256},
                           {"consequence", "the manifest revokes it; it is no longer held"}});
    } else if (expected == kServed) {
      sentinel::LogFields(sentinel::LogLevel::kWarn, "map_script",
                          {{"tag", kMapsTag}, {"op", "drop"}, {"owner", slot.owner}, {"hash", sentinel::HexString(hex, slot.hash)},
                           {"refused", "revoked_not_dropped"}, {"sha256", slot.sha256},
                           {"consequence", "the game loaded this library, so it stays for the process"}});
    }
  }
}

bool Holds(const char* owner, std::uint64_t hash) noexcept {
  if (owner == nullptr) return false;
  const std::uint32_t used = g_used.load(std::memory_order_acquire);
  for (std::uint32_t i = 0; i < used; ++i) {
    const Slot& slot = g_slots[i];
    const std::uint8_t state = slot.state.load(std::memory_order_acquire);
    if ((state == kHeld || state == kServed) && slot.hash == hash && std::strcmp(slot.owner, owner) == 0) return true;
  }
  return false;
}

std::uint32_t HeldCount() noexcept {
  const std::uint32_t used = g_used.load(std::memory_order_acquire);
  std::uint32_t live = 0;
  for (std::uint32_t i = 0; i < used; ++i) {
    if (Live(g_slots[i].state.load(std::memory_order_acquire))) ++live;
  }
  return live;
}

void NoteLoad(const char* name) noexcept {
  const std::uint32_t used = g_used.load(std::memory_order_acquire);
  if (used == 0) return;
  std::uint64_t hash = 0;
  if (!ParseScriptName(name, &hash) || RedirectHolds(hash)) return;
  for (std::uint32_t i = 0; i < used; ++i) {
    Slot& slot = g_slots[i];
    if (slot.hash != hash) continue;
    std::uint8_t state = slot.state.load(std::memory_order_acquire);
    while ((state == kHeld || state == kPulling) &&
           !slot.state.compare_exchange_weak(state, kServed, std::memory_order_acq_rel)) {
    }
    if (state != kHeld && state != kPulling && state != kServed) continue;  // withdrawn: the game's load passes as before
    if (!slot.logged.exchange(true, std::memory_order_acq_rel)) {
      char hex[19];
      sentinel::LogFields(sentinel::LogLevel::kInfo, "map_script_served",
                          {{"tag", kMapsTag}, {"name", name}, {"owner", slot.owner}, {"hash", sentinel::HexString(hex, hash)},
                           {"route", "apk"}});
    }
    return;
  }
}

void ResetForTest() noexcept {
  const std::lock_guard<std::mutex> lock(g_writers());
  for (Slot& slot : g_slots) {
    slot.hash = 0;
    slot.owner[0] = '\0';
    slot.state.store(0, std::memory_order_relaxed);
    slot.logged.store(false, std::memory_order_relaxed);
    slot.sha256[0] = '\0';
  }
  g_used.store(0, std::memory_order_release);
  RevokedDigests().clear();
}

}  // namespace map_scripts

}  // namespace nevr_quest::script_redirect
