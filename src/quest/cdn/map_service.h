/* The custom-map channel on the Quest (docs/adr/0048-custom-maps-channel.md; ADR 0045 decision 7): the core's start (core/map_channel.h)
 * over the POSIX cache under <internalDataPath>/nevr/cache/maps/, mounting each cached group's maps at boot with no network, then one
 * detached thread that waits for the game's manifest (the resource request hook sees the first request), mounts the sets against it,
 * and fetches the planned groups in the background. What the fetch stored mounts in this run, on the same thread, as a later mount
 * (MountLaterNow); a map is never withdrawn once mounted.
 *
 * The map scripts (route B) and aliases are granted with their set, all or nothing (map_mount.h). Recipes rebuild through the Deriver
 * the caller gives (the stock source over the game's data root and the APK, map_start.cpp); with none, a recipe map is refused
 * derived_unsupported. The session pin's group request is armed by Start once the channel runs, and the fetch's groups are the
 * session pin's requests merged with the cache index (RecordedGroupSeams); no local copy is listed (no reader exists on the Quest).
 *
 * Built without exceptions, like the cargo service.
 */
#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <string>

#include "cdn/cdn_env.h"
#include "core/map_channel.h"
#include "core/map_run.h"
#include "core/resource_shadow.h"
#include "quest/cdn/map_mount.h"
#include "quest/sentinel/quest_config.h"

namespace nevr_quest::maps {

inline constexpr const char* kDefaultCacheDir = "/data/data/com.readyatdawn.r15/files/nevr/cache/maps";
// How long the process end (OnGameProcessEnd, production_steps.cpp) waits for the fetch worker's pass. The map stop aborts no transfer
// (it waits for the pass to see the stop), and the process-end callback runs inside the hook's before-exit budget
// (sentinel/process_end_hook.h kFlushBudgetMs, checked in map_service.cpp): the plugin records come before it, the report after it.
inline constexpr std::chrono::milliseconds kProcessEndStopWait{100};

// How long one attempt of the first mount waits for the game's manifest; an attempt that runs out is tried again (#2764).
inline constexpr std::uint32_t kManifestWaitMs = 120000;

// The channel's config for the Quest: the cache directory and the platform; the rest comes from the core's settings.
nevr_maps::ChannelConfig MakeChannelConfig(const std::string& cache_dir = kDefaultCacheDir);

// The UTC time the core compares expiries with: "YYYY-MM-DDTHH:MM:SSZ".
std::string NowUtc();

// Waits (polling, at most `wait_ms`, while `keep_going`) until `records` reports a built manifest, then mounts the registered sets
// against `has` and publishes them with `publish`. One attempt: a wait that runs out logs maps_mount result=deferred and leaves the
// registration open for another attempt (nevr_map_channel::FirstMountGate); a stop (`keep_going` false) abandons it. True when it mounted.
bool MountWhenManifestReady(std::uint64_t (*records)(), bool (*has)(std::uint64_t type, std::uint64_t name),
                            void (*publish)(const nevr_shadow::Shadow*), std::uint32_t wait_ms,
                            const std::function<bool()>& keep_going);

// A later mount of the run, on the calling thread (ADR 0048 decision 16): mounts the map sets registered since the last mount against
// `has` and publishes the new shadow, which holds every mounted set. Nothing waits: the manifest was built when the first mount ran.
// False (and nothing mounted) when `records` reports no manifest. True when it mounted a set.
bool MountLaterNow(std::uint64_t (*records)(), bool (*has)(std::uint64_t type, std::uint64_t name),
                   void (*publish)(const nevr_shadow::Shadow*));

// The boot mount on the calling thread, then the thread that mounts and fetches. `env` (the POSIX env over the app's transport) and
// `deriver` (null: no recipe rebuild) outlive the process. False when the channel does not run (its refusal or not_configured is
// logged by the core) or when it was started before.
bool Start(nevr_cdn::Env* env, const nevr_map_channel::Settings& settings, nevr_maps::Deriver* deriver) noexcept;

// Stops the request entry and the background fetch at process end, waiting at most `wait` for the worker's pass (the PC's StopFetch,
// through the same core StopChannel; the Quest passes less than the PC's kStopWait, since its process end has a budget of its own).
// Safe when the channel never ran. A pass that outlasts `wait` writes the sentinel `map_stop` record.
void Stop(std::chrono::milliseconds wait) noexcept;

// Production (map_start.cpp; production_steps.cpp calls it beside the cargo start): the core's settings from the Quest config's maps
// section, then, only when the channel runs, the libcurl transport, the POSIX env, the stock source over the game's data root and the
// APK, and Start. With no maps.base_url it writes one Info record (the core's reason) and makes no directory, thread or hook.
bool StartFromConfig(const MapsConfig& config) noexcept;

}  // namespace nevr_quest::maps
