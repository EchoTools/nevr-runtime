/* The observe build's fire poller (#2875, seam B2): the thread that drains the fire counters of observe_weapon_hook.h and writes
 * their lines. Built with exceptions (nlohmann::json), like observe_sampler.cpp; nothing here is on a game call path.
 *
 * Lines (one JSON object each, through the sink; the event names are the ones the observe build's readers match):
 *   observe_fire_start    once, first, when the variant is `observe`: variant, identity, measurement, departs_from, hooks,
 *                         window_ms, heartbeat_ms, tick_ms, frame_source, consequence. It always says this is the ADR 0038 decision 2
 *                         measurement install and that ADR 0051 rule 3 is departed from for it.
 *   observe_fire_install  once per hook: function, symbol, slot, status (Warning when the status is not ok)
 *   observe_fire_hooks    once: installed, of
 *   observe_fire_counts   per window with a non-zero count, and once per heartbeat: window_ms, FireBullet, FireBulletLocal,
 *                         frame_source, frames
 *
 * Frames. The game's frame count is not readable from this file: render_config_hook.cpp keeps it in an anonymous-namespace atomic
 * (g_frames, incremented once per rendered frame and read with a plain load), so it cannot be read from here without a read-only getter
 * in that file. So `frames` counts this poller's own ticks in the window (frame_source "poller_ticks"), against the wall clock. It is
 * not the game's frame count. Calls per second is the call count over window_ms; calls per frame is that quotient divided by the
 * headset's refresh rate, a division done by hand on the log.
 *
 * Documented practice: ADR 0038 decision 2 (a measurement counts calls and frames in one window; the window here is 10 s, a named
 * constant, and the heartbeat is 60 s); ADR 0039 rule 2 (an observer in the chain changes nothing); logging.md Rules 1 and 13 (one
 * record per window, carrying its event and its counts).
 */
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include "quest/sentinel/build_variant.h"
#include "quest/sentinel/got_hook.h"
#include "quest/sentinel/quest_config.h"

namespace nevr_quest::observe_weapon {

// The window of one counts line, the heartbeat that writes a line with no count, and the poller's tick. Named here; the start line
// states them.
inline constexpr std::uint64_t kWindowMs = 10000;
inline constexpr std::uint64_t kHeartbeatMs = 60000;
inline constexpr std::uint64_t kTickMs = 100;
inline constexpr const char* kFrameSource = "poller_ticks";

// The poller thread's name. Linux keeps 15 characters and a NUL (pthread_setname_np fails on a longer name), so the length is a
// compile-time fact: observe_weapon_poller.cpp checks it again against the name it sets.
inline constexpr char kFireThreadName[] = "nevr-obs-fire";
inline constexpr std::size_t kThreadNameLimit = 15;
static_assert(sizeof(kFireThreadName) - 1 <= kThreadNameLimit, "the poller thread's name is longer than 15 characters");

// The window arithmetic, pure: the caller passes the time and the counts drained since its last tick. A window opens at the first tick
// after the previous one closed and closes at the first tick at least kWindowMs after it opened. A clock that goes backwards closes the
// window at once (its window_ms is 0) and restarts both clocks there, so no window sticks.
class FireWindow {
 public:
  struct Verdict {
    bool write = false;                 // this tick closed a window that writes a line
    std::uint64_t windowMs = 0;         // the window's length
    std::uint64_t fireBullet = 0;       // FireBullet calls in the window
    std::uint64_t fireBulletLocal = 0;  // FireBulletLocal calls in the window
    std::uint64_t frames = 0;           // poller ticks in the window, this one included
  };

  explicit FireWindow(std::uint64_t nowMs) noexcept;

  // One tick at nowMs with the counts drained since the last tick. The verdict is non-empty only on the tick that closes a window.
  // A closed window writes when it counted at least one call, or when kHeartbeatMs has passed since the last line this window wrote.
  Verdict Tick(std::uint64_t nowMs, std::uint64_t fireBullet, std::uint64_t fireBulletLocal) noexcept;

 private:
  std::uint64_t start_;
  std::uint64_t lastWrite_;
  std::uint64_t fireBullet_ = 0;
  std::uint64_t fireBulletLocal_ = 0;
  std::uint64_t frames_ = 0;
};

// The poller's next deadline: one tick after the previous one, or now when the poller is late (a late tick is not made up for).
std::uint64_t NextDeadlineMs(std::uint64_t previousMs, std::uint64_t nowMs) noexcept;

// A line is handed to the sink with its level: one JSON object without a newline. The production sink is sentinel::Emit.
using LineSink = void (*)(const std::string& line, nevr_quest::LogLevel level);

// Installs the hooks (observe_weapon_hook.h) and, when at least one took, starts the poller thread with the window opened at startMs.
// False, and nothing written but the start line, when the variant is not `observe` (in which case nothing is written at all), or when no
// hook took. `startThread` false is the test seam: PollOnceForTest drives the poller instead.
bool InstallAt(sentinel::ImageLookup lookup, build_variant::Variant variant, const char* version, const char* commit, LineSink sink,
               bool startThread, std::uint64_t startMs) noexcept;

// The production install: sentinel::FindLoadedImage, the monotonic clock, sentinel::Emit, the poller thread.
bool Install(build_variant::Variant variant, const char* version, const char* commit) noexcept;

// Test seam: one tick at nowMs through the installed sink. Returns the lines written (0 or 1).
int PollOnceForTest(std::uint64_t nowMs);

// Test seam: forgets the sink and the window. It does not release the hooks: observe_weapon_hook.h's ResetForTest does that.
void ResetPollerForTest() noexcept;

}  // namespace nevr_quest::observe_weapon
