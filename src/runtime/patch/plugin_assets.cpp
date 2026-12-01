/*
 * plugin_assets.cpp — serve plugin-carried assets to the engine's resource manager.
 *
 * How the engine loads a resource (echovr.exe, decompilation):
 *   LoadResource 0x140fa2820 -> SyncResourceLoad 0x140fa36f0 / 0x140fa1890 -> factory by type 0x140fa1c50 ->
 *   0x140fa3220 (submit). 0x140fa3220 asks the resource object for the key of each buffer through its
 *   vfunc[0x48], records which buffers are outstanding at +0x68, and queues one read per buffer through
 *   0x140fa1fe0 (table lookup, package handle, chunk) / 0x1415261a0, with completion callback 0x140fa16d0.
 *   0x140fa16d0 stores the buffer at +0x40+idx*8 / +0x50+idx*8, clears the buffer's bit in +0x68 and, on the
 *   last one, schedules the resource's initialization (or runs it inline when there is no scheduler).
 *
 * A plugin asset has no package, so there is nothing to read. For a registered (type, name) the submit hook
 * does what 0x140fa3220 does before it queues, then completes each buffer itself through 0x140fa16d0 with a copy of
 * the plugin's bytes made through the engine's allocator (game_buffer.h): the engine's own completion and
 * initialization run, and the buffer it later frees is one its allocator made.
 */

#include "runtime/patch/plugin_assets.h"

#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <set>
#include <unordered_map>
#include <vector>
#include <utility>

#include <winsock2.h>
#include <windows.h>
#include <MinHook.h>

#include "cdn/cdn_resolver.h"
#include "core/globals.h"
#include "core/logging.h"
#include "core/resource_shadow.h"
#include "nevr/symbol_hash.h"
#include "runtime/hook/patching.h"
#include "runtime/hook/symbol_corpus.h"
#include "runtime/patch/game_buffer.h"
#include "runtime/patch/resource_buffer_key.h"
#include "runtime/patch/resource_sets.h"
#include "runtime/patch/resource_label.h"

namespace nevr::assets {

namespace {

// ── Engine addresses (RVA from the ImageBase 0x140000000), all read from the decompilation ───────────────

constexpr uintptr_t kRvaSubmit = 0xFA3220;       // FUN_140fa3220(manager, resource, queue)
constexpr uintptr_t kRvaRequest = 0xFA1FE0;      // FUN_140fa1fe0: table lookup + request build
constexpr uintptr_t kRvaCompletion = 0xFA16D0;   // CResourceManager::AsyncResourceIOCallback
constexpr uintptr_t kRvaIsLoaded = 0xFA3410;     // FUN_140fa3410({type, name}) -> loaded?
constexpr uintptr_t kRvaManager = 0x20A2AB8;     // DAT_1420a2ab8: the resource manager
constexpr uintptr_t kRvaFindEntry = 0xF9EEE0;    // CPackageManifest::FindEntry(manifest, {type, name}, &index) -> 1 on a hit
// The resource manager's live manifest: *(manager + 8). Its record count is at +0x30 (docs/engine/asset-system.md).
constexpr size_t kManagerManifest = 0x8;
constexpr size_t kManifestCount = 0x30;
constexpr uintptr_t kRvaSymbolTable = 0x209FE18; // DAT_14209fe18: symbol table used by 0x140fa3410
constexpr uintptr_t kRvaScheduler = 0x209FE20;   // DAT_14209fe20: task scheduler (0 = initialize inline)
constexpr uintptr_t kRvaSecondaryOn = 0x20A8A68; // DAT_1420a8a68: 0 turns the second buffer off

// Resource object layout, as read by 0x140fa3220 / 0x140fa16d0 and by the existing override hook.
constexpr size_t kObjType = 0x28;
constexpr size_t kObjName = 0x38;
constexpr size_t kObjState = 0x60;
constexpr size_t kObjOutstanding = 0x64;
constexpr size_t kObjPendingMask = 0x68;
constexpr size_t kVtableBufferKey = 0x48 / sizeof(void*);  // vfunc[0x48](obj, scratch, idx) -> *u64, -1 = none

// SIORequestCallbackData, as read by 0x140fa16d0 (and documented in resource_override.cpp).
struct CompletionData {
    uint64_t status;      // 4 = success
    void* resource;
    uint32_t bufferIndex;
    uint32_t pad;
    const void* buffer;
    uint64_t size;
};
static_assert(offsetof(CompletionData, resource) == 0x08, "SIORequestCallbackData layout");
static_assert(offsetof(CompletionData, bufferIndex) == 0x10, "SIORequestCallbackData layout");
static_assert(offsetof(CompletionData, buffer) == 0x18, "SIORequestCallbackData layout");
static_assert(offsetof(CompletionData, size) == 0x20, "SIORequestCallbackData layout");

constexpr uint64_t kStatusSuccess = 4;

using SubmitFn = uint64_t(__cdecl*)(void* manager, void* resource, void* queue);
using RequestFn = uint64_t(__cdecl*)(void*, uint64_t, uint64_t, uint64_t, uint64_t, void*, uint64_t, void*);
using CompletionFn = void(__cdecl*)(void* completion);
using IsLoadedFn = uint64_t(__cdecl*)(uint64_t* key);
using FindEntryFn = int(__cdecl*)(const void* manifest, const uint64_t* key, uint64_t* index);
using BufferKeyFn = const uint64_t*(__cdecl*)(void* resource, void* scratch, uint32_t index);

// ── State ────────────────────────────────────────────────────────────────────────────────────────────────

bool EngineSymbolsReady();
bool EngineHasLoaded(uint64_t type, uint64_t name);

std::atomic<bool> g_hooksInstalled{false};
std::atomic<bool> g_hookAttemptFailed{false};
std::mutex g_installMutex;

SubmitFn g_origSubmit = nullptr;
RequestFn g_origRequest = nullptr;
void* g_submitTarget = nullptr;
void* g_requestTarget = nullptr;

// ADR 0045: the CDN's published shadow and the per-thread pins. A function-local static, as the Quest's (src/quest/sentinel/
// resource_request_hook.cpp, Cdn()): the Resolver's constructor takes its id from a counter at run time.
nevr_cdn::Resolver& CdnResolver() noexcept {
    static nevr_cdn::Resolver resolver;
    return resolver;
}
std::atomic<bool> g_cdnServedSaid{false};

// #2671: the CDN read log and the served-name registry. A read of a CDN-held name is one INFO line, bounded per process by the
// budget; the failure lines for a served name are CdnServedFailureLines's, which builtin_filter.cpp emits. The served names are a map
// under a mutex: a new name allocates once, and a read takes the lock to note or look up its name.
// The read log is bounded per process: kCdnReadLogLimit lines, then one Info line says the limit was reached. The volume is fixed, so
// the lines are Info (the logging standard's tie-break: when in doubt, one level higher). DEBUG is off at the default level, so a
// field log would never hold them.
constexpr uint32_t kCdnReadLogLimit = 64;
constexpr std::size_t kCdnLineBytes = 256;
constexpr std::size_t kHashTextBytes = 19;  // "0x" + 16 hex digits + NUL
constexpr std::size_t kHexNameLength = 18;  // "0x" + 16 hex digits, the form the game prints for a resource it has no string for
constexpr std::size_t kHexNamePrefix = 2;
constexpr unsigned kHexDigitBits = 4;
constexpr int kHexLetterBase = 10;
// The resolver's record of each texture name in this process: whether the CDN answered a read of it, and the last read at each of its two
// indexes (index 0 and index 1), so a failure line can name them without a per-read line past the log's bound. A map from name to its
// record. Its entries are the names of the sets published in this process (a stock read of a name a published set holds makes one
// too). Each name holds the reads of each of its types, two slots each (index 0 and index 1); no literal caps the names or the types.
constexpr std::size_t kReadSlots = 2;
struct ReadSlot {
    bool seen = false;
    unsigned long thread_id = 0;
    const char* pin = "none";
    const char* source = "none";
    bool stock = false;
    uint32_t bytes = 0;
};
// The last read of one type of a name, at index 0 and at index 1.
struct TypeReads {
    uint64_t type = 0;
    ReadSlot slots[kReadSlots];
};
struct ServedName {
    bool served = false;           // a read of this name was answered from the CDN's set
    std::vector<TypeReads> types;  // the types of this name that were read, in the order each was first read
};
std::mutex g_servedMutex;
std::unordered_map<uint64_t, ServedName> g_servedNames;
std::atomic<bool> g_cdnReadLimitSaid{false};

CdnReadBudget& CdnReadLogBudget() noexcept {
    static CdnReadBudget budget(kCdnReadLogLimit);
    return budget;
}

// The game prints a resource it has no string for as its symbol: "0x" or "0X" and 16 hex digits (the symcache's scanner takes both).
// Returns the value, or false for any other text.
bool ParseHexName(const std::string& text, uint64_t* value) noexcept {
    if (text.size() != kHexNameLength || text[0] != '0' || (text[1] != 'x' && text[1] != 'X')) return false;
    uint64_t parsed = 0;
    for (std::size_t i = kHexNamePrefix; i < text.size(); ++i) {
        const char c = text[i];
        int digit = 0;
        if (c >= '0' && c <= '9') {
            digit = c - '0';
        } else if (c >= 'a' && c <= 'f') {
            digit = c - 'a' + kHexLetterBase;
        } else if (c >= 'A' && c <= 'F') {
            digit = c - 'A' + kHexLetterBase;
        } else {
            return false;
        }
        parsed = (parsed << kHexDigitBits) | static_cast<uint64_t>(digit);
    }
    *value = parsed;
    return true;
}

// Keeps the read as the last one at its index, for its type and its name. Only indexes 0 and 1 are kept (a texture's two reads);
// other indexes are not. Not bounded by the log's budget: a failure line reads these records, and a failed read may be past the budget.
void RecordReadSlot(uint64_t nameKey, uint64_t index, const CdnReadRecord& record) {
    if (nameKey == 0 || index >= kReadSlots) return;
    std::lock_guard<std::mutex> lock(g_servedMutex);
    ServedName& name = g_servedNames[nameKey];
    TypeReads* reads = nullptr;
    for (TypeReads& candidate : name.types) {
        if (candidate.type == record.type) {
            reads = &candidate;
            break;
        }
    }
    if (reads == nullptr) {
        name.types.push_back(TypeReads{});
        reads = &name.types.back();
        reads->type = record.type;
    }
    ReadSlot& slot = reads->slots[index];
    slot.seen = true;
    slot.thread_id = record.thread_id;
    slot.pin = record.pin;
    slot.source = record.source;
    slot.stock = record.stock;
    slot.bytes = record.bytes;
}

void NoteCdnRead(uint64_t typeKey, uint64_t nameKey, uint64_t index, const nevr_cdn::SelectReport& report, bool stock,
                 uint32_t bytes, uint64_t ret) {
    CdnReadRecord record;
    record.type = typeKey;
    record.name = nameKey;
    record.index = index;
    record.thread_id = GetCurrentThreadId();
    record.pin = CdnPinWord(report.pin);
    record.generation = report.generation;
    record.source = CdnSourceWord(report.source);
    record.stock = stock;
    record.bytes = bytes;
    record.ret = ret;
    RecordReadSlot(nameKey, index, record);
    if (!CdnReadLogBudget().Take()) {
        if (!g_cdnReadLimitSaid.exchange(true, std::memory_order_relaxed)) {
            Log(EchoVR::LogLevel::Info, "[NEVR.CDN] cdn_request log limit reached limit=%u; later reads are not logged",
                kCdnReadLogLimit);
        }
        return;
    }
    Log(EchoVR::LogLevel::Info, "%s", FormatCdnRead(record).c_str());
}

std::mutex g_warnedMutex;
std::set<std::pair<uint64_t, uint64_t>> g_warned;

uintptr_t Base() { return reinterpret_cast<uintptr_t>(EchoVR::g_GameBaseAddress); }

template <typename T>
T ReadAt(uintptr_t rva) {
    T v;
    std::memcpy(&v, reinterpret_cast<const void*>(Base() + rva), sizeof(T));
    return v;
}

// Warn once per key: a retried load of a declined asset must not flood the log.
bool FirstWarningFor(uint64_t type, uint64_t name) {
    std::lock_guard<std::mutex> lock(g_warnedMutex);
    return g_warned.insert({type, name}).second;
}

bool EngineSymbolsReady() {
    if (!EchoVR::g_GameBaseAddress) return false;
    return ReadAt<uintptr_t>(kRvaManager) != 0 && ReadAt<uintptr_t>(kRvaSymbolTable) != 0;
}

// The engine's own "has this resource been loaded" predicate, the one 0x140fa09f0 uses before it refuses a
// manifest. Before the manager exists nothing can have been loaded.
bool EngineHasLoaded(uint64_t type, uint64_t name) {
    if (!EngineSymbolsReady()) return false;
    uint64_t key[2] = {type, name};
    auto fn = reinterpret_cast<IsLoadedFn>(Base() + kRvaIsLoaded);
    return fn(key) != 0;
}

// Registered assets are served only through the engine's own submit path. Anything the engine asks for that
// this cannot complete exactly the way the engine would is handed back to the engine untouched.
bool ServeFromPlugin(void* resource, const Asset& asset) {
    // Which buffers does the engine expect? Exactly what 0x140fa3220 computes: bit i when vfunc[0x48](i) is
    // not -1, and the second buffer off when the global at 0x1420a8a68 is 0.
    const auto* vtable = *reinterpret_cast<void* const* const*>(resource);
    const auto bufferKey = reinterpret_cast<BufferKeyFn>(vtable[kVtableBufferKey]);
    uint32_t mask = 0;
    for (uint32_t i = 0; i < 2; ++i) {
        uint64_t scratch[2] = {0, 0};
        const uint64_t* key = bufferKey(resource, scratch, i);
        uint64_t value = key ? *key : ~0ULL;
        if (i == 1 && ReadAt<uint32_t>(kRvaSecondaryOn) == 0) value = ~0ULL;
        if (value != ~0ULL) mask |= 1u << i;
    }
    if (mask != 1u) {
        if (FirstWarningFor(asset.type, asset.name)) {
            Log(EchoVR::LogLevel::Warning,
                "[NEVR.ASSET] not served label=%s type=0x%016llx name=0x%016llx reason=buffer_mask_0x%x "
                "(only single-buffer resources are carried)",
                nevr_resource_sets::Printable(asset.label.c_str()).c_str(), static_cast<unsigned long long>(asset.type),
                static_cast<unsigned long long>(asset.name), mask);
        }
        return false;
    }
    // With no scheduler the engine initializes the resource inline on whichever thread completes the last
    // buffer (0x140fa16d0, "Performing asset initialization on the IO thread."). That is this thread, which
    // may hold the manager's lock, so decline rather than risk a self-deadlock.
    if (ReadAt<uintptr_t>(kRvaScheduler) == 0) {
        if (FirstWarningFor(asset.type, asset.name)) {
            Log(EchoVR::LogLevel::Warning,
                "[NEVR.ASSET] not served label=%s type=0x%016llx name=0x%016llx reason=no_task_scheduler",
                nevr_resource_sets::Printable(asset.label.c_str()).c_str(), static_cast<unsigned long long>(asset.type),
                static_cast<unsigned long long>(asset.name));
        }
        return false;
    }

    // The engine frees buffer 0 of a resource through its own allocator when the resource unloads (game_buffer.h), so the
    // plugin's bytes are copied into that heap first. A plugin's buffer never reaches the engine: the plugin may unload it
    // at any time, and the engine would free a pointer its allocator did not make. Copied before any engine state changes,
    // so a refusal leaves the resource as the engine made it.
    void* gameCopy = nullptr;
    const auto* contextSlot = reinterpret_cast<void* const*>(Base() + nevr_game_buffer::kMemoryContextRva);
    const nevr_game_buffer::Copy copied =
        nevr_game_buffer::CopyIntoGameHeapFor(contextSlot, asset.data, asset.size, &gameCopy);
    if (copied != nevr_game_buffer::Copy::Copied) {
        if (FirstWarningFor(asset.type, asset.name)) {
            Log(EchoVR::LogLevel::Warning,
                "[NEVR.ASSET] not served label=%s type=0x%016llx name=0x%016llx bytes=%llu reason=%s",
                nevr_resource_sets::Printable(asset.label.c_str()).c_str(), static_cast<unsigned long long>(asset.type),
                static_cast<unsigned long long>(asset.name), static_cast<unsigned long long>(asset.size),
                nevr_game_buffer::CopyName(copied));
        }
        return false;
    }

    // The part of 0x140fa3220 that precedes the queueing: the pending mask, the state, the outstanding count.
    auto* bytes = static_cast<uint8_t*>(resource);
    *reinterpret_cast<volatile uint32_t*>(bytes + kObjPendingMask) = mask;
    *reinterpret_cast<volatile uint32_t*>(bytes + kObjState) = 0;
    InterlockedIncrement(reinterpret_cast<volatile LONG*>(bytes + kObjOutstanding));

    CompletionData done = {};
    done.status = kStatusSuccess;
    done.resource = resource;
    done.bufferIndex = 0;
    done.buffer = gameCopy;
    done.size = asset.size;
    auto complete = reinterpret_cast<CompletionFn>(Base() + kRvaCompletion);
    complete(&done);

    Log(EchoVR::LogLevel::Info,
        "[NEVR.ASSET] served from plugin label=%s type=0x%016llx name=0x%016llx bytes=%llu buffers=1",
        nevr_resource_sets::Printable(asset.label.c_str()).c_str(), static_cast<unsigned long long>(asset.type),
        static_cast<unsigned long long>(asset.name), static_cast<unsigned long long>(asset.size));
    return true;
}

uint64_t __cdecl Hook_Submit(void* manager, void* resource, void* queue) {
    if (resource != nullptr && !Global().Empty()) {
        const auto* bytes = static_cast<const uint8_t*>(resource);
        uint64_t type = 0;
        uint64_t name = 0;
        std::memcpy(&type, bytes + kObjType, sizeof(type));
        std::memcpy(&name, bytes + kObjName, sizeof(name));
        Asset asset;
        if (Global().Find(type, name, &asset) && ServeFromPlugin(resource, asset)) return 0;
    }
    return g_origSubmit(manager, resource, queue);
}

// 0x140fa1fe0 is also reached directly (texture mip streaming, archive loads) without going through the submit
// hook. A registered key arriving there has no package to read; say so by name instead of letting the engine
// fail with its generic "Cannot find resource" assert.
uint64_t __cdecl Hook_Request(void* manager, uint64_t typeKey, uint64_t nameKey, uint64_t a4, uint64_t a5,
                              void* resource, uint64_t index, void* request) {
    // #2161: a key a plugin's resource set holds, and the game's manifests do not, is filled from the resource sets'
    // shadow manifest: the game's own function fills the request from it, and the game's own reader reads the
    // plugin's file. Every other key goes to the game's manifest unchanged.
    nevr_resource_sets::NoteRequest();
    // ADR 0045: the CDN first, in the order of the Quest's Handler (resource_request_hook.cpp): Select pins the shadow of a texture's
    // index 0 for its index 1, so it runs for every request; a key the shadow holds is filled by the game's own function from the
    // shadow, and CDN replaces stock; any other key falls through to the resource sets and the game's manifest below.
    nevr_cdn::SelectReport report;
    if (const nevr_shadow::Shadow* cdn = CdnResolver().Select(nameKey, index, &report)) {
        nevr_shadow::Found found;
        if (cdn->Find(typeKey, nameKey, &found)) {
            const uint64_t ret = g_origRequest(const_cast<void*>(cdn->manager()), typeKey, nameKey, a4, a5, resource, index, request);
            NoteCdnServed(nameKey);
            NoteCdnRead(typeKey, nameKey, index, report, /*stock=*/false, found.size, ret);
            if (!g_cdnServedSaid.exchange(true, std::memory_order_relaxed)) {
                Log(EchoVR::LogLevel::Info,
                    "[NEVR.CDN] cdn_served first type=0x%016llx name=0x%016llx index=%llu bytes=%u ret=%llu "
                    "consequence=\"the engine reads this resource from the CDN's mounted set\"",
                    static_cast<unsigned long long>(typeKey), static_cast<unsigned long long>(nameKey),
                    static_cast<unsigned long long>(index), found.size, static_cast<unsigned long long>(ret));
            }
            return ret;
        }
    } else if (report.source == nevr_cdn::SelectReport::Source::kPinned) {
        // #2671: the pin answered stock for this name. If the published set holds the name, the pair stays stock whole, and the read
        // says so: that is the split a texture's two reads can make.
        nevr_shadow::Found held;
        const nevr_shadow::Shadow* published = CdnResolver().published();
        if (published != nullptr && published->Find(typeKey, nameKey, &held)) {
            NoteCdnRead(typeKey, nameKey, index, report, /*stock=*/true, 0, 0);
        }
    }
    if (const void* shadowManager = nevr_resource_sets::ManagerFor(manager, typeKey, nameKey)) {
        return g_origRequest(const_cast<void*>(shadowManager), typeKey, nameKey, a4, a5, resource, index, request);
    }
    if (!Global().Empty()) {
        Asset asset;
        if (Global().Find(typeKey, nameKey, &asset) && FirstWarningFor(typeKey, nameKey ^ 1)) {
            Log(EchoVR::LogLevel::Warning,
                "[NEVR.ASSET] registered asset requested through a loader path that reads packages "
                "label=%s type=0x%016llx name=0x%016llx index=%llu (texture mip or archive load); the "
                "engine will fail this read",
                nevr_resource_sets::Printable(asset.label.c_str()).c_str(), static_cast<unsigned long long>(typeKey),
                static_cast<unsigned long long>(nameKey), static_cast<unsigned long long>(index));
        }
    }
    return g_origRequest(manager, typeKey, nameKey, a4, a5, resource, index, request);
}

// One engine hook, through PatchDetour, so HookGuard records it under `name`. PatchDetour reads the game's function from
// the slot on entry and leaves the trampoline there on success; on failure the slot is put back to the game's function,
// and PatchDetour's own Warning names the hook.
bool InstallOne(void* target, void* detour, void** original, const char* name) {
    *original = target;
    return PatchDetour(original, detour, name) != FALSE;
}

// Removes one engine hook and its HookGuard record. MH_ERROR_NOT_CREATED and MH_ERROR_NOT_INITIALIZED mean the hook is
// already gone: on a dynamic unload, platform_compat's module shutdown (boot.cpp registers it) calls nevr_hooking::Shutdown,
// which runs MH_Uninitialize and restores every hook before this runs. A removal that fails leaves the hook in place; it
// is no longer guarded, and that is logged.
void RetireEngineHook(void* target, const char* what) {
    const MH_STATUS status = PatchRetire(target);
    if (status != MH_OK && status != MH_ERROR_NOT_CREATED && status != MH_ERROR_NOT_INITIALIZED) {
        Log(EchoVR::LogLevel::Warning,
            "[NEVR.ASSET] hook remove failed what=%s target=%p status=%s; the hook stays in place and is no longer guarded",
            what, target, MH_StatusToString(status));
    }
}

void EnsureHooksInstalled() {
    if (g_hooksInstalled.load(std::memory_order_acquire)) return;
    std::lock_guard<std::mutex> lock(g_installMutex);
    if (g_hooksInstalled.load() || g_hookAttemptFailed.load()) return;
    if (!EchoVR::g_GameBaseAddress) {
        g_hookAttemptFailed = true;
        Log(EchoVR::LogLevel::Warning, "[NEVR.ASSET] no game base address; plugin assets will not be served");
        return;
    }

    // Each hook is installed on its own, and either works without the other: the submit hook serves plugin assets, the
    // request hook (the resolver, 0x140fa1fe0) serves resource sets (#2161) and names an asset read through a path
    // that reads packages. PatchDetour's own Warning names a hook that failed.
    g_submitTarget = reinterpret_cast<void*>(Base() + kRvaSubmit);
    if (!InstallOne(g_submitTarget, reinterpret_cast<void*>(Hook_Submit),
                    reinterpret_cast<void**>(&g_origSubmit), "plugin_assets submit")) {
        g_submitTarget = nullptr;
    }
    g_requestTarget = reinterpret_cast<void*>(Base() + kRvaRequest);
    if (!InstallOne(g_requestTarget, reinterpret_cast<void*>(Hook_Request),
                    reinterpret_cast<void**>(&g_origRequest), "plugin_assets request")) {
        g_requestTarget = nullptr;
    }
    g_hooksInstalled = true;
    const bool both = g_submitTarget != nullptr && g_requestTarget != nullptr;
    Log(both ? EchoVR::LogLevel::Info : EchoVR::LogLevel::Warning,
        "[NEVR.ASSET] hooks installed submit=%s request=%s%s%s", g_submitTarget ? "yes" : "no",
        g_requestTarget ? "yes" : "no", g_submitTarget ? "" : " (plugin assets are not served)",
        g_requestTarget ? "" : " (resource sets are not served)");
}

}  // namespace

void PublishCdnShadow(const nevr_shadow::Shadow* shadow) noexcept { CdnResolver().Publish(shadow); }

void NoteCdnServed(uint64_t name) noexcept {
    if (name == 0) return;
    std::lock_guard<std::mutex> lock(g_servedMutex);
    g_servedNames[name].served = true;
}

bool CdnServedName(uint64_t name) noexcept {
    if (name == 0) return false;
    std::lock_guard<std::mutex> lock(g_servedMutex);
    const auto found = g_servedNames.find(name);
    return found != g_servedNames.end() && found->second.served;
}

const char* CdnPinWord(nevr_cdn::SelectReport::Pin pin) noexcept {
    switch (pin) {
        case nevr_cdn::SelectReport::Pin::kStored: return "stored";
        case nevr_cdn::SelectReport::Pin::kFound: return "found";
        case nevr_cdn::SelectReport::Pin::kMissing: break;
    }
    return "missing";
}

const char* CdnSourceWord(nevr_cdn::SelectReport::Source source) noexcept {
    return source == nevr_cdn::SelectReport::Source::kPinned ? "pinned" : "published";
}

std::string FormatCdnRead(const CdnReadRecord& record) {
    char head[kCdnLineBytes];
    std::snprintf(head, sizeof(head),
                  "[NEVR.CDN] cdn_request name=0x%016llx type=0x%016llx index=%llu thread=%lu pin=%s generation=%llu source=%s "
                  "answer=%s bytes=%u ret=",
                  static_cast<unsigned long long>(record.name), static_cast<unsigned long long>(record.type),
                  static_cast<unsigned long long>(record.index), record.thread_id, record.pin,
                  static_cast<unsigned long long>(record.generation), record.source, record.stock ? "stock" : "cdn", record.bytes);
    std::string line(head);
    line += record.stock ? "none" : std::to_string(static_cast<unsigned long long>(record.ret));
    return line;
}

// The value as 0x and 16 hex digits: the form the failure line uses for keys and hashes.
std::string Hex64(uint64_t value) {
    char text[kHashTextBytes];
    std::snprintf(text, sizeof(text), "0x%016llx", static_cast<unsigned long long>(value));
    return text;
}

// The fields of one index's read, for a cdn_served_read line: the thread, the pin, the copy that answered, the answer and the bytes.
// An index that was never read is named none, with bytes 0.
std::string SlotFields(std::size_t index, const ReadSlot& slot) {
    const std::string key = "index" + std::to_string(index) + "_";
    if (!slot.seen) {
        return key + "thread=none " + key + "pin=none " + key + "source=none " + key + "answer=none " + key + "bytes=0";
    }
    return key + "thread=" + std::to_string(slot.thread_id) + " " + key + "pin=" + slot.pin + " " + key + "source=" + slot.source +
           " " + key + "answer=" + (slot.stock ? "stock" : "cdn") + " " + key + "bytes=" + std::to_string(slot.bytes);
}

bool IsLineEnd(char c) { return c == '\r' || c == '\n'; }

// The game's failure text for a resource: "Failed to serialize resource (type: 'T', name: 'N')", or "Failed loading resource T:N".
// Returns false for any other line.
bool ParseFailureText(const char* line, std::string* typeText, std::string* nameText) {
    static constexpr char kSerialize[] = "Failed to serialize resource (type: '";
    static constexpr char kNameMarker[] = ", name: '";
    static constexpr char kLoading[] = "Failed loading resource ";
    if (const char* at = std::strstr(line, kSerialize)) {
        const char* typeBegin = at + (sizeof(kSerialize) - 1);
        const char* typeEnd = std::strchr(typeBegin, '\'');
        if (typeEnd == nullptr) return false;
        const char* nameAt = std::strstr(typeEnd, kNameMarker);
        if (nameAt == nullptr) return false;
        const char* nameBegin = nameAt + (sizeof(kNameMarker) - 1);
        const char* nameEnd = std::strchr(nameBegin, '\'');
        if (nameEnd == nullptr) return false;
        typeText->assign(typeBegin, static_cast<std::size_t>(typeEnd - typeBegin));
        nameText->assign(nameBegin, static_cast<std::size_t>(nameEnd - nameBegin));
        return true;
    }
    if (const char* at = std::strstr(line, kLoading)) {
        // The format ends the game's line ("%s:%s"): the type is up to the first colon, and the name is the rest of the line less
        // a trailing CR or LF, so a name with a `~`, `.`, `-` or a space is whole.
        const char* typeBegin = at + (sizeof(kLoading) - 1);
        const char* colon = std::strchr(typeBegin, ':');
        if (colon == nullptr || colon == typeBegin) return false;
        const char* nameBegin = colon + 1;
        const char* nameEnd = nameBegin + std::strlen(nameBegin);
        while (nameEnd > nameBegin && IsLineEnd(nameEnd[-1])) --nameEnd;
        typeText->assign(typeBegin, static_cast<std::size_t>(colon - typeBegin));
        nameText->assign(nameBegin, static_cast<std::size_t>(nameEnd - nameBegin));
        return true;
    }
    return false;
}

namespace {
// What a game failure line says about a name this runtime served: the name, its hash, the type text, and the reads of each of the
// name's types (copied under the lock). `served` is false for a line that is not the failure of a served name.
struct ServedFailure {
    bool served = false;
    std::string name;
    uint64_t hash = 0;
    std::string type;
    std::vector<TypeReads> types;
};

ServedFailure MatchServedFailure(const char* game_line) {
    ServedFailure out;
    if (game_line == nullptr || !ParseFailureText(game_line, &out.type, &out.name)) return out;
    if (!ParseHexName(out.name, &out.hash)) out.hash = EchoVR::CSymbol64Hash(out.name.c_str());
    std::lock_guard<std::mutex> lock(g_servedMutex);
    const auto found = g_servedNames.find(out.hash);
    if (found == g_servedNames.end() || !found->second.served) return ServedFailure{};
    out.types = found->second.types;
    out.served = true;
    return out;
}
}  // namespace

namespace {
std::string HeaderLine(const ServedFailure& failure) {
    return "[NEVR.CDN] cdn_served_failed name=" + failure.name + " hash=" + Hex64(failure.hash) + " type=" + failure.type +
           " read_types=" + std::to_string(failure.types.size()) +
           " consequence=\"a name this runtime served from the CDN has a resource that failed to create; each cdn_served_read line "
           "after this one gives the reads of one type of the name, at index 0 and index 1\"";
}

std::string ReadLine(const ServedFailure& failure, const TypeReads& reads) {
    return "[NEVR.CDN] cdn_served_read name=" + failure.name + " hash=" + Hex64(failure.hash) + " read_type=" + Hex64(reads.type) +
           " " + SlotFields(0, reads.slots[0]) + " " + SlotFields(1, reads.slots[1]);
}
}  // namespace

std::vector<std::string> CdnServedFailureLines(const char* game_line) {
    std::vector<std::string> lines;
    const ServedFailure failure = MatchServedFailure(game_line);
    if (!failure.served) return lines;
    lines.push_back(HeaderLine(failure));
    for (const TypeReads& reads : failure.types) lines.push_back(ReadLine(failure, reads));
    return lines;
}

std::string CdnServedFailureLine(const char* game_line) {
    const std::vector<std::string> lines = CdnServedFailureLines(game_line);
    return lines.empty() ? std::string() : lines.front();
}

std::vector<std::string> CdnServedReadLines(const char* game_line) {
    std::vector<std::string> lines = CdnServedFailureLines(game_line);
    if (!lines.empty()) lines.erase(lines.begin());
    return lines;
}

bool EnsureResolverHook() {
    EnsureHooksInstalled();
    return g_requestTarget != nullptr;
}

// The game's live manifest, or null before the resource manager or its manifest exists.
static const void* LiveManifest() {
    if (!EchoVR::g_GameBaseAddress) return nullptr;
    const uintptr_t managerAt = ReadAt<uintptr_t>(kRvaManager);
    if (managerAt == 0) return nullptr;
    const void* manifest = nullptr;
    std::memcpy(&manifest, reinterpret_cast<const void*>(managerAt + kManagerManifest), sizeof(manifest));
    return manifest;
}

uint64_t StockRecordCount() {
    const void* manifest = LiveManifest();
    if (manifest == nullptr) return 0;
    uint64_t count = 0;
    std::memcpy(&count, static_cast<const uint8_t*>(manifest) + kManifestCount, sizeof(count));
    return count;
}

static bool ManifestHas(const void* manifest, uint64_t type, uint64_t name) {
    if (manifest == nullptr) return false;
    const uint64_t key[2] = {type, name};
    uint64_t index = 0;
    const auto findEntry = reinterpret_cast<FindEntryFn>(Base() + kRvaFindEntry);
    return findEntry(manifest, key, &index) != 0;
}

bool StockHas(uint64_t type, uint64_t name) { return ManifestHas(LiveManifest(), type, name); }

bool ManagerHas(const void* manager, uint64_t type, uint64_t name) {
    if (manager == nullptr) return false;
    const void* manifest = nullptr;
    std::memcpy(&manifest, static_cast<const uint8_t*>(manager) + kManagerManifest, sizeof(manifest));
    return ManifestHas(manifest, type, name);
}

std::vector<AssetManifestKey> AssetManifestKeys() {
    std::vector<AssetManifestKey> keys;
    for (const Asset& asset : Global().Snapshot()) {
        keys.push_back({asset.type, asset.name, asset.label});
        keys.push_back({nevr_resource_key::OnDiskType(asset.type, 0), asset.name, asset.label});
        keys.push_back({nevr_resource_key::OnDiskType(asset.type, 1), asset.name, asset.label});
    }
    return keys;
}

#ifdef NEVR_TEST_HOOKS
bool InstallHookForTest(void* target, void* detour, void** original, const char* name) {
    return InstallOne(target, detour, original, name);
}
void RetireHookForTest(void* target, const char* what) { RetireEngineHook(target, what); }
void SetRequestOriginalForTest(RequestFnForTest original) { g_origRequest = original; }
uint64_t CallRequestHookForTest(void* manager, uint64_t type, uint64_t name, uint64_t index) {
    return Hook_Request(manager, type, name, 0, 0, nullptr, index, nullptr);
}
void ResetCdnForTest() {
    CdnResolver().Reset();
    g_cdnServedSaid = false;
    {
        std::lock_guard<std::mutex> lock(g_servedMutex);
        g_servedNames.clear();
    }
    CdnReadLogBudget().Reset();
    g_cdnReadLimitSaid = false;
}
uint64_t CallRequestHookForTest(void* manager, uint64_t type, uint64_t name) {
    return Hook_Request(manager, type, name, 0, 0, nullptr, 0, nullptr);
}
#endif

RegisterStatus RegisterPluginAsset(uint64_t type, uint64_t name, const void* data, uint64_t size,
                                   const char* label) {
    Global().SetLoadedProbe(&EngineHasLoaded);
    // A label outside the rule is refused before any line is written: no line carries a plugin's bytes, only their length
    // and the rule (#2225). Registry::Register applies the same rule itself, so it cannot be skipped by another caller.
    if (!nevr_resource_label::Ok(label)) {
        Log(EchoVR::LogLevel::Warning,
            "[NEVR.ASSET] register refused status=%d reason=%s label_bytes=%zu type=0x%016llx name=0x%016llx bytes=%llu "
            "rule=\"%s\" - nothing is registered",
            static_cast<int>(RegisterStatus::BadArgument), nevr_resource_label::kReason,
            nevr_resource_label::Bytes(label), static_cast<unsigned long long>(type),
            static_cast<unsigned long long>(name), static_cast<unsigned long long>(size), nevr_resource_label::kRule);
        return RegisterStatus::BadArgument;
    }
    const char* shown = label;  // follows the rule, so it is safe to write
    RegisterStatus status = RegisterStatus::Ok;
    {
        // #2161: a resource a plugin's resource set holds is the set's; the two would be served by different hooks.
        // The check and the Register hold the lock a set's registration holds over its check of the assets and its Add.
        const std::unique_lock<std::mutex> claim = nevr_resource_sets::LockKeyClaims();
        if (nevr_resource_sets::HoldsKey(type, name)) {
            Log(EchoVR::LogLevel::Warning,
                "[NEVR.ASSET] register refused label=%s type=0x%016llx name=0x%016llx bytes=%llu reason=%s (a "
                "plugin's resource set holds this key)",
                shown, static_cast<unsigned long long>(type), static_cast<unsigned long long>(name),
                static_cast<unsigned long long>(size), ToString(RegisterStatus::Duplicate));
            return RegisterStatus::Duplicate;
        }
        status = Global().Register(type, name, data, size, label);
    }
    if (status != RegisterStatus::Ok) {
        Log(EchoVR::LogLevel::Warning,
            "[NEVR.ASSET] register refused label=%s type=0x%016llx name=0x%016llx bytes=%llu reason=%s", shown,
            static_cast<unsigned long long>(type), static_cast<unsigned long long>(name),
            static_cast<unsigned long long>(size), ToString(status));
        return status;
    }
    const char* typeName = EchoVR::LookupSymbolName(type);
    const char* resName = EchoVR::LookupSymbolName(name);
    Log(EchoVR::LogLevel::Info,
        "[NEVR.ASSET] registered label=%s type=0x%016llx%s%s%s name=0x%016llx%s%s%s bytes=%llu", shown,
        static_cast<unsigned long long>(type), typeName ? " (" : "", typeName ? typeName : "",
        typeName ? ")" : "", static_cast<unsigned long long>(name), resName ? " (" : "",
        resName ? resName : "", resName ? ")" : "", static_cast<unsigned long long>(size));
    EnsureHooksInstalled();
    return status;
}

size_t DeregisterPluginAssets(const void* start, const void* end) {
    std::vector<Asset> removed;
    const size_t count = Global().Deregister(start, end, &removed);
    for (const Asset& a : removed) {
        Log(EchoVR::LogLevel::Info, "[NEVR.ASSET] deregistered label=%s type=0x%016llx name=0x%016llx",
            nevr_resource_sets::Printable(a.label.c_str()).c_str(), static_cast<unsigned long long>(a.type),
            static_cast<unsigned long long>(a.name));
    }
    return count;
}

void ShutdownPluginAssets() {
    std::lock_guard<std::mutex> lock(g_installMutex);
    if (g_requestTarget) {
        RetireEngineHook(g_requestTarget, "plugin_assets request");
        g_requestTarget = nullptr;
    }
    if (g_submitTarget) {
        RetireEngineHook(g_submitTarget, "plugin_assets submit");
        g_submitTarget = nullptr;
    }
    g_origSubmit = nullptr;
    g_origRequest = nullptr;
    g_hooksInstalled = false;
    Log(EchoVR::LogLevel::Info, "[NEVR.ASSET] shutdown complete");
}

}  // namespace nevr::assets

extern "C" {

int NEVR_RegisterAsset(uint64_t type_hash, uint64_t name_hash, const void* data, uint64_t size,
                       const char* label) {
    return static_cast<int>(
        nevr::assets::RegisterPluginAsset(type_hash, name_hash, data, size, label));
}

void NEVR_DeregisterAssets(const void* data_start, const void* data_end) {
    nevr::assets::DeregisterPluginAssets(data_start, data_end);
}

}  // extern "C"
