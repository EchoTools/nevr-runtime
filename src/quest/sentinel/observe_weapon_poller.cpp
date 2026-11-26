// Built with exceptions (nlohmann::json). What it writes, and the window it keeps: observe_weapon_poller.h. It includes no combat header:
// those include callback_thunk.h, which refuses to be built with exceptions. The pins are the hook file's, behind observe_weapon_hook.h.
#include "quest/sentinel/observe_weapon_poller.h"

#include <pthread.h>
#include <time.h>

#include <cerrno>
#include <cstdio>
#include <exception>
#include <string>

#include <nlohmann/json.hpp>

#include "quest/sentinel/observe_log.h"
#include "quest/sentinel/observe_weapon_hook.h"
#include "quest/sentinel/sentinel_log.h"

namespace nevr_quest::observe_weapon {
namespace {

using Json = nlohmann::json;

constexpr std::uint64_t kMillisPerSecond = 1000;
constexpr std::uint64_t kNanosPerMilli = 1000000;
constexpr std::size_t kHexBytes = 32;
constexpr std::size_t kHookCount = 2;
constexpr const char* kMeasurement = "ADR 0038 decision 2";
constexpr const char* kDepartsFrom = "ADR 0051 rule 3";
constexpr const char* kFunctionBullet = "FireBullet";
constexpr const char* kFunctionLocal = "FireBulletLocal";
constexpr const char* kStartConsequence =
    "counts only: each hook calls the game's function and adds one to a counter; no line is written on the game's call path";

std::uint64_t MonotonicMs() noexcept {
  timespec now{};
  clock_gettime(CLOCK_MONOTONIC, &now);
  return static_cast<std::uint64_t>(now.tv_sec) * kMillisPerSecond + static_cast<std::uint64_t>(now.tv_nsec) / kNanosPerMilli;
}

void SleepUntilMs(std::uint64_t ms) noexcept {
  timespec deadline{};
  deadline.tv_sec = static_cast<time_t>(ms / kMillisPerSecond);
  deadline.tv_nsec = static_cast<long>((ms % kMillisPerSecond) * kNanosPerMilli);
  while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &deadline, nullptr) == EINTR) {
  }
}

std::string HexU64(std::uint64_t value) {
  char buf[kHexBytes];
  std::snprintf(buf, sizeof buf, "0x%016llx", static_cast<unsigned long long>(value));
  return buf;
}

// observe_log.h's StartLine names the observe build's own start (B1's observe_start), so this line is built with Line under its own event.
std::string StartLineText(build_variant::Variant variant, const char* version, const char* commit) {
  const std::string identity = std::string("NEVR-BUILD ") + version + " " + commit;
  Json line = observe_log::Line<Json>("observe_fire_start", {observe_log::Text("variant", build_variant::VariantName(variant)),
                                                            observe_log::Text("identity", identity.c_str())});
  line["measurement"] = kMeasurement;
  line["departs_from"] = kDepartsFrom;
  line["hooks"] = Json::array({kFunctionBullet, kFunctionLocal});
  line["window_ms"] = kWindowMs;
  line["heartbeat_ms"] = kHeartbeatMs;
  line["tick_ms"] = kTickMs;
  line["frame_source"] = kFrameSource;
  line["consequence"] = kStartConsequence;
  return observe_log::Dump(line);
}

// One line per hook at install: its function, its pinned slot and the status the install returned. A refused hook is a Warning.
std::string InstallLineText(const char* function, std::uint64_t slot, sentinel::GotStatus status) {
  const std::string slotText = HexU64(slot);
  Json line = observe_log::Line<Json>("observe_fire_install", {observe_log::Text("function", function),
                                                               observe_log::Text("slot", slotText.c_str()),
                                                               observe_log::Text("status", sentinel::GotStatusName(status))});
  return observe_log::Dump(line);
}

std::string HooksLineText(std::size_t installed) {
  Json line = observe_log::Line<Json>("observe_fire_hooks", {observe_log::Uint("installed", installed), observe_log::Uint("of", kHookCount)});
  return observe_log::Dump(line);
}

std::string CountsLineText(const FireWindow::Verdict& verdict) {
  Json line = observe_log::Line<Json>("observe_fire_counts", {observe_log::Uint("window_ms", verdict.windowMs),
                                                              observe_log::Uint(kFunctionBullet, verdict.fireBullet),
                                                              observe_log::Uint(kFunctionLocal, verdict.fireBulletLocal),
                                                              observe_log::Text("frame_source", kFrameSource),
                                                              observe_log::Uint("frames", verdict.frames)});
  return observe_log::Dump(line);
}

void EmitLine(const std::string& line, nevr_quest::LogLevel level) { sentinel::Emit(level, line); }

LineSink g_sink = nullptr;
FireWindow* g_window = nullptr;

// One tick: drain the counts, feed the window, write its line when it closes with one. The only caller is the poller thread (and the
// test seam, which runs with no thread): the window is never touched from the game's call path.
int Tick(std::uint64_t nowMs) {
  const Counts counts = TakeCounts();
  const FireWindow::Verdict verdict = g_window->Tick(nowMs, counts.fireBullet, counts.fireBulletLocal);
  if (!verdict.write) return 0;
  g_sink(CountsLineText(verdict), nevr_quest::LogLevel::kInfo);
  return 1;
}

void* PollerMain(void*) {
  std::uint64_t deadline = MonotonicMs();
  for (;;) {
    deadline = NextDeadlineMs(deadline, MonotonicMs());
    SleepUntilMs(deadline);
    try {
      Tick(MonotonicMs());
    } catch (const std::exception&) {
      sentinel::EmitFixed(nevr_quest::LogLevel::kError, "observe_fire: a poller tick threw; the next tick goes on");
    }
  }
  return nullptr;
}

// The poller thread's name, at most kThreadNameLimit characters (the header's static_assert; pthread_setname_np fails on a longer one).
constexpr std::size_t kFireThreadNameLength = sizeof(kFireThreadName) - 1;
static_assert(kFireThreadNameLength <= kThreadNameLimit, "the poller thread's name is longer than 15 characters");

}  // namespace

std::uint64_t NextDeadlineMs(std::uint64_t previousMs, std::uint64_t nowMs) noexcept {
  const std::uint64_t next = previousMs + kTickMs;
  return next < nowMs ? nowMs : next;
}

FireWindow::FireWindow(std::uint64_t nowMs) noexcept : start_(nowMs), lastWrite_(nowMs) {}

FireWindow::Verdict FireWindow::Tick(std::uint64_t nowMs, std::uint64_t fireBullet, std::uint64_t fireBulletLocal) noexcept {
  fireBullet_ += fireBullet;
  fireBulletLocal_ += fireBulletLocal;
  ++frames_;
  Verdict verdict;
  if (nowMs < start_) {
    verdict.windowMs = 0;  // the clock went backwards: the window closes now, with no length to report
  } else if (nowMs - start_ >= kWindowMs) {
    verdict.windowMs = nowMs - start_;
  } else {
    return verdict;
  }
  verdict.fireBullet = fireBullet_;
  verdict.fireBulletLocal = fireBulletLocal_;
  verdict.frames = frames_;
  const bool counted = fireBullet_ + fireBulletLocal_ > 0;
  bool heartbeat = false;
  if (nowMs < lastWrite_) {
    lastWrite_ = nowMs;  // the heartbeat clock restarts with the clock
  } else {
    heartbeat = nowMs - lastWrite_ >= kHeartbeatMs;
  }
  verdict.write = counted || heartbeat;
  if (verdict.write) lastWrite_ = nowMs;
  start_ = nowMs;
  fireBullet_ = 0;
  fireBulletLocal_ = 0;
  frames_ = 0;
  return verdict;
}

bool InstallAt(sentinel::ImageLookup lookup, build_variant::Variant variant, const char* version, const char* commit, LineSink sink,
               bool startThread, std::uint64_t startMs) noexcept {
  if (variant != build_variant::Variant::kObserve) return false;
  try {
    sink(StartLineText(variant, version, commit), nevr_quest::LogLevel::kInfo);
    const InstallResult result = InstallHooks(lookup);
    std::size_t installed = 0;
    const struct {
      const char* function;
      std::uint64_t slot;
      sentinel::GotStatus status;
    } rows[kHookCount] = {{kFunctionBullet, result.fireBulletSlot, result.fireBullet},
                          {kFunctionLocal, result.fireBulletLocalSlot, result.fireBulletLocal}};
    for (const auto& row : rows) {
      const bool ok = row.status == sentinel::GotStatus::kOk;
      if (ok) ++installed;
      sink(InstallLineText(row.function, row.slot, row.status),
           ok ? nevr_quest::LogLevel::kInfo : nevr_quest::LogLevel::kWarn);
    }
    sink(HooksLineText(installed), installed == kHookCount ? nevr_quest::LogLevel::kInfo : nevr_quest::LogLevel::kWarn);
    if (installed == 0) return false;
    g_sink = sink;
    delete g_window;
    g_window = new FireWindow(startMs);
    if (startThread) {
      pthread_t thread;
      const int rc = pthread_create(&thread, nullptr, &PollerMain, nullptr);
      if (rc != 0) {
        sentinel::EmitFixed(nevr_quest::LogLevel::kError, "observe_fire: the poller thread did not start; the counts are not written");
        return false;
      }
      pthread_setname_np(thread, kFireThreadName);
    }
    return true;
  } catch (const std::exception&) {
    sentinel::EmitFixed(nevr_quest::LogLevel::kError, "observe_fire: the install threw; the fire counts are not written");
    return false;
  }
}

bool Install(build_variant::Variant variant, const char* version, const char* commit) noexcept {
  return InstallAt(&sentinel::FindLoadedImage, variant, version, commit, &EmitLine, true, MonotonicMs());
}

int PollOnceForTest(std::uint64_t nowMs) {
  if (g_window == nullptr || g_sink == nullptr) return 0;
  return Tick(nowMs);
}

void ResetPollerForTest() noexcept {
  g_sink = nullptr;
  delete g_window;
  g_window = nullptr;
}

}  // namespace nevr_quest::observe_weapon
