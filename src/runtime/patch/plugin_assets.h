#pragma once

// Plugin-carried assets: levels and resources a plugin ships inside its own image, served to the engine's
// resource manager from the plugin's memory. See asset_registry.h for the bookkeeping and docs/reference/
// plugin-assets.md for the contract plugin authors build against.

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "cdn/cdn_resolver.h"
#include "runtime/patch/asset_registry.h"

namespace nevr_shadow {
class Shadow;
}

namespace nevr::assets {

// ADR 0045: publishes the CDN's mounted shadow to the resolver hook (the one nevr_cdn::Resolver, src/cdn/cdn_resolver.h). A request
// whose key the shadow holds is filled from it, ahead of the resource sets and the game's own manifest; the shadow is never freed.
void PublishCdnShadow(const nevr_shadow::Shadow* shadow) noexcept;

// Register an asset the plugin carries. Installs the engine hooks on first use. Returns why it was refused;
// every refusal is also a Warning in the log naming the label, type and name.
RegisterStatus RegisterPluginAsset(uint64_t type, uint64_t name, const void* data, uint64_t size,
                                   const char* label);

// Remove every asset whose data lies in [start, end). Plugins call this from their shutdown with their own
// image range; the host also calls it with the image range of each plugin it unloads.
size_t DeregisterPluginAssets(const void* start, const void* end);

// Remove the hooks and drop the registry. Idempotent.
void ShutdownPluginAssets();

// #2161: installs the resolver hook (and the submit hook beside it) when they are not yet installed. True when the
// resolver hook (FillResourceFileRequest, 0x140fa1fe0) is in place, which the resource sets need.
bool EnsureResolverHook();

// #2161: the game's live manifest (*(resource manager + 8)), read with the game's own CPackageManifest::FindEntry
// (0x140f9eee0). StockRecordCount is 0 before the manifest exists; StockHas is false then.
uint64_t StockRecordCount();
bool StockHas(uint64_t type, uint64_t name);
// #2161: the same question of the manifest of `manager` (a CResourceManager, *(manager + 8)), the manager a request
// was made to. False for a null manager or manifest.
bool ManagerHas(const void* manager, uint64_t type, uint64_t name);
// #2161: the keys a manifest names each plugin asset by, for a resource set's registration to refuse. An asset is
// keyed by its logical type (the type at CResource + 0x28 its submit hook matches), a manifest record by the on-disk
// type the game reads a buffer by (nevr_resource_key::OnDiskType, buffers 0 and 1), so each asset gives three keys:
// its own and the two on-disk ones, each with the asset's label.
struct AssetManifestKey {
    uint64_t type = 0;
    uint64_t name = 0;
    std::string label;
};
std::vector<AssetManifestKey> AssetManifestKeys();

// #2671: one read of a name the CDN holds, as the CDN read log writes it (DEBUG; the log is bounded, see CdnReadBudget). `pin` is
// "stored", "found" or "missing" and `source` is "published" or "pinned", the words of nevr_cdn::SelectReport. `stock` is true when the
// answer was the stock package (no shadow answered): then `bytes` is 0 and no call was made (`ret=none`).
struct CdnReadRecord {
    uint64_t type = 0;
    uint64_t name = 0;
    uint64_t index = 0;
    unsigned long thread_id = 0;
    const char* pin = "missing";
    uint64_t generation = 0;
    const char* source = "published";
    bool stock = false;
    uint32_t bytes = 0;
    uint64_t ret = 0;
};
std::string FormatCdnRead(const CdnReadRecord& record);
// The words the line names for a resolver report: the pin ("stored", "found", "missing") and the source ("published", "pinned").
const char* CdnPinWord(nevr_cdn::SelectReport::Pin pin) noexcept;
const char* CdnSourceWord(nevr_cdn::SelectReport::Source source) noexcept;

// #2671: a bound on a log that a hot path writes. Take() is true for the first `limit` calls and false after; each refusal is counted.
class CdnReadBudget {
public:
    explicit CdnReadBudget(uint32_t limit) noexcept : limit_(limit) {}
    bool Take() noexcept {
        uint32_t taken = taken_.load(std::memory_order_relaxed);
        while (taken < limit_) {
            if (taken_.compare_exchange_weak(taken, taken + 1, std::memory_order_relaxed)) return true;
        }
        suppressed_.fetch_add(1, std::memory_order_relaxed);
        return false;
    }
    uint32_t Suppressed() const noexcept { return suppressed_.load(std::memory_order_relaxed); }
    void Reset() noexcept {  // test support: ResetCdnForTest starts each test's budget at zero
        taken_.store(0, std::memory_order_relaxed);
        suppressed_.store(0, std::memory_order_relaxed);
    }

private:
    uint32_t limit_;
    std::atomic<uint32_t> taken_{0};
    std::atomic<uint32_t> suppressed_{0};
};

// #2671, #2877: the names the CDN served this session (the read path notes each one it serves; a name past the registry's slots is not
// noted). The game's failure line for a served name, in either of its two texts ("Failed to serialize resource (type: 'T', name: 'N')"
// or "Failed loading resource T:N"), is answered by CdnServedFailureLines; any other game line is answered with nothing. The observer
// never calls the game's logger.
void NoteCdnServed(uint64_t name) noexcept;
bool CdnServedName(uint64_t name) noexcept;
// The lines of one failure, from one snapshot of the name's record: the cdn_served_failed header, then one cdn_served_read line for each
// type of the name that was read, in the order each was first read, with that type's reads at index 0 and index 1. Empty when the line
// is not the failure of a served name. The observer writes these lines.
std::vector<std::string> CdnServedFailureLines(const char* game_line);
// Each part of CdnServedFailureLines on its own: the header, and the read lines. Each takes its own snapshot.
std::string CdnServedFailureLine(const char* game_line);
std::vector<std::string> CdnServedReadLines(const char* game_line);

#ifdef NEVR_TEST_HOOKS
// Test-only: installs one hook the way the engine hooks are installed, through PatchDetour, so HookGuard records it
// under `name`. On entry *original holds the game's function; on success it holds the trampoline.
bool InstallHookForTest(void* target, void* detour, void** original, const char* name);
// Test-only: retires one engine hook the way ShutdownPluginAssets does (PatchRetire, with the same status handling).
void RetireHookForTest(void* target, const char* what);
// Test-only (#2161): the resolver hook's own body, with `original` standing in for the game's FillResourceFileRequest.
// It replaces the trampoline the hook calls: null leaves the hook with nothing to call, so a test that sets one puts
// null back when it ends and installs no real hook meanwhile.
using RequestFnForTest = uint64_t(__cdecl*)(void*, uint64_t, uint64_t, uint64_t, uint64_t, void*, uint64_t, void*);
void SetRequestOriginalForTest(RequestFnForTest original);
uint64_t CallRequestHookForTest(void* manager, uint64_t type, uint64_t name);
// Test-only (ADR 0045): the CDN read path with an explicit buffer index; forgets the published shadow and every thread's pin.
uint64_t CallRequestHookForTest(void* manager, uint64_t type, uint64_t name, uint64_t index);
void ResetCdnForTest();
#endif

}  // namespace nevr::assets

extern "C" {

// Plugin ABI (v6). Return values are nevr::assets::RegisterStatus.
int NEVR_RegisterAsset(uint64_t type_hash, uint64_t name_hash, const void* data, uint64_t size,
                       const char* label);
void NEVR_DeregisterAssets(const void* data_start, const void* data_end);

}  // extern "C"
