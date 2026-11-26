// The observe build's fire counters (#2875, seam B2): observe_weapon_hook.h and observe_weapon_poller.h, on a fake libr15 image
// (combat_libr15_image.h) whose two JUMP_SLOTs are the pinned ones. Built without exceptions, like the hook it tests: the pins come
// from combat's targets headers, which include callback_thunk.h. The lines are checked as text the poller wrote (no JSON parse here).
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "quest/combat/dronekill_targets.h"
#include "quest/combat/dronemuzzle_targets.h"
#include "quest/sentinel/build_variant.h"
#include "quest/sentinel/observe_weapon_hook.h"
#include "quest/sentinel/observe_weapon_poller.h"
#include "quest/tests/combat_libr15_image.h"
#include "quest/tests/test_check.h"

namespace ow = nevr_quest::observe_weapon;
namespace bv = nevr_quest::build_variant;
namespace combat = nevr_quest::combat;

// The two liblog calls sentinel_log.cpp makes (its Emit is the production sink; this test passes its own sink). Stand-ins that only
// satisfy the link, as observe_sampler_test.cpp does.
extern "C" int __android_log_write(int, const char*, const char*) { return 1; }
extern "C" int __android_log_print(int, const char*, const char*, ...) { return 1; }

namespace {

// ---- values --------------------------------------------------------------------------------------------------------------------
constexpr std::uint64_t kStartMs = 50000;  // the poller's window opens here; above one window so an earlier clock is still positive
constexpr std::uint64_t kEarlierMs = kStartMs - ow::kWindowMs;
constexpr std::uint64_t kFirstTickMs = 1;  // a tick one millisecond after the open
constexpr std::uint64_t kCountedOpen = kStartMs + ow::kWindowMs;  // the close of the first window
constexpr std::uint64_t kFirstBulletCount = 2;
constexpr std::uint64_t kSecondBulletCount = 3;
constexpr std::uint64_t kLocalCount = 1;
constexpr std::uint64_t kTicksInFirstWindow = 3;
constexpr std::uint64_t kTicksInSecondWindow = 1;
constexpr std::uint64_t kTicksBeforeClose = 2;  // the tick at the open and the one that closes it

constexpr std::uint64_t kBackwardsCount = 4;  // the calls counted in the window a backwards clock closes
constexpr std::size_t kInstallLineCount = 4;  // the start, one line per hook, and the aggregate
constexpr std::size_t kHooksLine = kInstallLineCount - 1;  // the aggregate is the last line
constexpr int kHookCount = 2;
constexpr std::uint64_t kBulletCalls = 3;
constexpr std::uint64_t kLocalCalls = 2;
constexpr std::uint64_t kTwoShots = 2;

// The fixture's values. Every argument has its own constant, so a swap or a dropped argument shows (trap 23d).
constexpr std::uintptr_t kBcsAddr = 0x0000700010000000ULL;
constexpr std::uintptr_t kGunAddr = 0x0000700020000000ULL;
constexpr std::uintptr_t kQuatAddr = 0x0000700030000000ULL;
constexpr std::uintptr_t kVelAddr = 0x0000700040000000ULL;
constexpr std::uint64_t kHandleValue = 0x00000000c0de0001ULL;
constexpr std::uint64_t kRemoteValue = 0x00000000c0de0002ULL;
constexpr std::uint64_t kFlagValue = 0x00000000c0de0003ULL;
constexpr float kDamageValue = 2.5f;
constexpr std::uint64_t kBulletResult = 0x5a5a000011112222ULL;

constexpr std::uintptr_t kSelfAddr = 0x0000700050000000ULL;
constexpr std::uint32_t kLocalHandleValue = 0xd00d0001U;
constexpr std::uint32_t kLocalFlagValue = 0xd00d0002U;
constexpr float kVecX = 1.25f;
constexpr float kVecY = 2.5f;
constexpr float kVecZ = 3.75f;

// The fixture's game functions sit at their pinned ELF addresses; a mismatch fixture points the slot one word past the pinned function.
constexpr std::uint64_t kBulletFn = combat::dronemuzzle::kPins.fireFn;
constexpr std::uint64_t kLocalFn = combat::dronekill::kPins.fireFn;
constexpr std::uint64_t kBulletSlot = combat::dronemuzzle::kPins.fireSlot;
constexpr std::uint64_t kLocalSlot = combat::dronekill::kPins.fireSlot;
constexpr std::uint64_t kWordStep = 0x10;
constexpr std::uint64_t kWrongFn = kBulletFn + kWordStep;

constexpr const char* kVersion = "1.2.3";
constexpr const char* kCommit = "0123456789abcdef0123456789abcdef01234567";

// ---- recorded arguments of the fake game functions: each in its own variable (trap 23c) --------------------------------------
int g_bulletCalls = 0;
std::uintptr_t g_bulletBcs = 0;
std::uint64_t g_bulletHandle = 0;
std::uintptr_t g_bulletGun = 0;
float g_bulletDamage = 0.0f;
std::uintptr_t g_bulletQuat = 0;
std::uintptr_t g_bulletVel = 0;
std::uint64_t g_bulletRemote = 0;
std::uint64_t g_bulletFlag = 0;

int g_localCalls = 0;
std::uintptr_t g_localSelf = 0;
std::uint32_t g_localHandle = 0;
ow::C3Vector g_localVel{};
std::uint32_t g_localFlag = 0;

std::uint64_t FakeFireBullet(std::uint8_t* bcs, std::uint64_t handle, const void* gun, float damage, const void* quat, const void* vel,
                             std::uint64_t remote, std::uint64_t flag) {
  ++g_bulletCalls;
  g_bulletBcs = reinterpret_cast<std::uintptr_t>(bcs);
  g_bulletHandle = handle;
  g_bulletGun = reinterpret_cast<std::uintptr_t>(gun);
  g_bulletDamage = damage;
  g_bulletQuat = reinterpret_cast<std::uintptr_t>(quat);
  g_bulletVel = reinterpret_cast<std::uintptr_t>(vel);
  g_bulletRemote = remote;
  g_bulletFlag = flag;
  return kBulletResult;
}

void FakeFireBulletLocal(void* self, std::uint32_t handle, ow::C3Vector vel, std::uint32_t flag) {
  ++g_localCalls;
  g_localSelf = reinterpret_cast<std::uintptr_t>(self);
  g_localHandle = handle;
  g_localVel = vel;
  g_localFlag = flag;
}

// ---- the fake libr15 --------------------------------------------------------------------------------------------------------------
combat_test::Image g_image;
sentinel::ElfImage g_elf;
std::vector<std::string> g_lines;
std::vector<nevr_quest::LogLevel> g_levels;

bool FixtureLookup(const char*, sentinel::ElfImage* out) {
  *out = g_elf;
  return true;
}
bool MissingLookup(const char*, sentinel::ElfImage*) { return false; }

void Capture(const std::string& line, nevr_quest::LogLevel level) {
  g_lines.push_back(line);
  g_levels.push_back(level);
}

void BuildFixture() {
  g_image.Build({{combat::dronemuzzle::kFireSymbol, kBulletSlot, false, false, 0},
                 {combat::dronekill::kFireSymbol, kLocalSlot, false, false, 0}});
  QCHECK(g_image.Present());
  g_image.Put<void*>(kBulletSlot, reinterpret_cast<void*>(g_image.Base() + kBulletFn));
  g_image.Put<void*>(kLocalSlot, reinterpret_cast<void*>(g_image.Base() + kLocalFn));
  g_image.Real(kBulletFn, reinterpret_cast<void*>(&FakeFireBullet));
  g_image.Real(kLocalFn, reinterpret_cast<void*>(&FakeFireBulletLocal));
  g_elf = g_image.Elf();
}

// Forgets the hooks and the poller, rebuilds the image, and clears the recorders.
void ResetAndBuild() {
  ow::ResetForTest();
  ow::ResetPollerForTest();
  BuildFixture();
  g_lines.clear();
  g_levels.clear();
  g_bulletCalls = 0;
  g_localCalls = 0;
}

std::uint64_t BulletSlotValue() { return reinterpret_cast<std::uintptr_t>(g_image.Get<void*>(kBulletSlot)); }
std::uint64_t LocalSlotValue() { return reinterpret_cast<std::uintptr_t>(g_image.Get<void*>(kLocalSlot)); }
std::uint64_t PinnedBulletValue() { return g_image.Base() + kBulletFn; }
std::uint64_t PinnedLocalValue() { return g_image.Base() + kLocalFn; }

// Calls FireBullet through its slot, the way the game does.
std::uint64_t CallFireBulletThroughSlot(std::uintptr_t bcs, std::uint64_t handle, std::uintptr_t gun, float damage, std::uintptr_t quat,
                                        std::uintptr_t vel, std::uint64_t remote, std::uint64_t flag) {
  auto fn = reinterpret_cast<ow::FireBulletSig*>(g_image.Get<void*>(kBulletSlot));
  return fn(reinterpret_cast<std::uint8_t*>(bcs), handle, reinterpret_cast<const void*>(gun), damage, reinterpret_cast<const void*>(quat),
            reinterpret_cast<const void*>(vel), remote, flag);
}

void CallFireBulletLocalThroughSlot(std::uintptr_t self, std::uint32_t handle, ow::C3Vector vel, std::uint32_t flag) {
  auto fn = reinterpret_cast<ow::FireBulletLocalSig*>(g_image.Get<void*>(kLocalSlot));
  fn(reinterpret_cast<void*>(self), handle, vel, flag);
}

bool Contains(const std::string& text, const std::string& needle) { return text.find(needle) != std::string::npos; }

int CountLinesWith(const char* needle) {
  int n = 0;
  for (const std::string& line : g_lines) {
    if (Contains(line, needle)) ++n;
  }
  return n;
}

// ---- the window arithmetic (pure) ------------------------------------------------------------------------------------------------
void CountsAccumulateAndCloseAtTheWindowBoundary() {
  ow::FireWindow window(kStartMs);
  ow::FireWindow::Verdict v = window.Tick(kStartMs + kFirstTickMs, kFirstBulletCount, 0);
  QCHECK(!v.write);
  v = window.Tick(kCountedOpen - kFirstTickMs, kSecondBulletCount, kLocalCount);  // one millisecond before the close: still open
  QCHECK(!v.write);
  v = window.Tick(kCountedOpen, 0, 0);  // the close
  QCHECK(v.write);
  QCHECK(v.windowMs == ow::kWindowMs);
  QCHECK(v.fireBullet == kFirstBulletCount + kSecondBulletCount);
  QCHECK(v.fireBulletLocal == kLocalCount);
  QCHECK(v.frames == kTicksInFirstWindow);
}

void QuietWindowsWriteNothingUntilTheHeartbeat() {
  ow::FireWindow window(kStartMs);
  // Every window closes with no call. The heartbeat is due 60 s after the last line, which the start counts as: the windows
  // that close before 60 s has passed write nothing; the one at kStartMs + kHeartbeatMs writes the heartbeat.
  for (std::uint64_t t = kStartMs + ow::kWindowMs; t < kStartMs + ow::kHeartbeatMs; t += ow::kWindowMs) {
    QCHECK(!window.Tick(t, 0, 0).write);
  }
  const ow::FireWindow::Verdict v = window.Tick(kStartMs + ow::kHeartbeatMs, 0, 0);
  QCHECK(v.write);
  QCHECK(v.fireBullet == 0 && v.fireBulletLocal == 0);
  QCHECK(v.windowMs == ow::kWindowMs);
}

void ACountedWindowRestartsTheHeartbeatClock() {
  ow::FireWindow window(kStartMs);
  const ow::FireWindow::Verdict counted = window.Tick(kCountedOpen, kLocalCount, 0);  // a counted window writes, and is the last line
  QCHECK(counted.write);
  // The heartbeat is due 60 s after that line: quiet windows up to there write nothing.
  for (std::uint64_t t = kCountedOpen + ow::kWindowMs; t < kCountedOpen + ow::kHeartbeatMs; t += ow::kWindowMs) {
    QCHECK(!window.Tick(t, 0, 0).write);
  }
  QCHECK(window.Tick(kCountedOpen + ow::kHeartbeatMs, 0, 0).write);
}

void AClockThatGoesBackwardsClosesTheWindowAndDoesNotStick() {
  ow::FireWindow window(kStartMs);
  // Backwards from the window's open, with no count: the window closes at once and writes nothing. No heartbeat is due, because the
  // last line is ahead of this clock, not behind it by 60 s.
  QCHECK(!window.Tick(kEarlierMs, 0, 0).write);
  // The window restarted at kEarlierMs: a count there is open, not written.
  QCHECK(!window.Tick(kEarlierMs, kBackwardsCount, 0).write);
  // Backwards again, with the count: the window closes now, writes its count, and reports no length (0).
  const ow::FireWindow::Verdict back = window.Tick(kEarlierMs - kFirstTickMs, 0, 0);
  QCHECK(back.write);
  QCHECK(back.windowMs == 0);
  QCHECK(back.fireBullet == kBackwardsCount);
  // The clocks restarted at the backwards tick: a quiet window one window later writes nothing.
  QCHECK(!window.Tick(kEarlierMs - kFirstTickMs + ow::kWindowMs, 0, 0).write);
}

void ALateCloseReportsItsOwnLength() {
  ow::FireWindow window(kStartMs);
  // The poller is late: the window closes one millisecond after its length, and the line reports that length, not kWindowMs.
  const ow::FireWindow::Verdict v = window.Tick(kStartMs + ow::kWindowMs + kFirstTickMs, kLocalCount, 0);
  QCHECK(v.write);
  QCHECK(v.windowMs == ow::kWindowMs + kFirstTickMs);
}

void ALateTickIsNotMadeUp() {
  // On time: the next deadline is one tick after the last. Late: the next deadline is now, and the missed ticks are not made up for.
  QCHECK(ow::NextDeadlineMs(kStartMs, kStartMs) == kStartMs + ow::kTickMs);
  QCHECK(ow::NextDeadlineMs(kStartMs, kStartMs + ow::kTickMs) == kStartMs + ow::kTickMs);
  QCHECK(ow::NextDeadlineMs(kStartMs, kStartMs + ow::kTickMs + kFirstTickMs) == kStartMs + ow::kTickMs + kFirstTickMs);
}

void FramesAreTicksOfTheirOwnWindow() {
  ow::FireWindow window(kStartMs);
  QCHECK(!window.Tick(kStartMs + kFirstTickMs, 0, 0).write);
  ow::FireWindow::Verdict first = window.Tick(kCountedOpen, 0, kLocalCount);
  QCHECK(first.write);
  QCHECK(first.frames == kTicksBeforeClose);  // the tick at kStartMs + kFirstTickMs, and the close
  // The next window counts only its own ticks.
  const ow::FireWindow::Verdict second = window.Tick(kCountedOpen + ow::kWindowMs, 0, kLocalCount);
  QCHECK(second.write);
  QCHECK(second.frames == kTicksInSecondWindow);
  QCHECK(second.fireBulletLocal == kLocalCount);
}

// ---- the hooks, on the fake libr15 -----------------------------------------------------------------------------------------------
void InstallCountsEachCall() {
  ResetAndBuild();
  const ow::InstallResult r = ow::InstallHooks(&FixtureLookup);
  QCHECK(r.libraryFound);
  QCHECK(r.fireBullet == sentinel::GotStatus::kOk);
  QCHECK(r.fireBulletLocal == sentinel::GotStatus::kOk);
  QCHECK(r.fireBulletSlot == kBulletSlot);
  QCHECK(r.fireBulletLocalSlot == kLocalSlot);
  QCHECK(BulletSlotValue() != PinnedBulletValue());  // the slot holds the hook now
  for (std::uint64_t i = 0; i < kBulletCalls; ++i) {
    CallFireBulletThroughSlot(kBcsAddr, kHandleValue, kGunAddr, kDamageValue, kQuatAddr, kVelAddr, kRemoteValue, kFlagValue);
  }
  for (std::uint64_t i = 0; i < kLocalCalls; ++i) {
    CallFireBulletLocalThroughSlot(kSelfAddr, kLocalHandleValue, ow::C3Vector{kVecX, kVecY, kVecZ}, kLocalFlagValue);
  }
  QCHECK(g_bulletCalls == static_cast<int>(kBulletCalls));  // the game's function ran on every call
  QCHECK(g_localCalls == static_cast<int>(kLocalCalls));
  const ow::Counts c = ow::TakeCounts();
  QCHECK(c.fireBullet == kBulletCalls);
  QCHECK(c.fireBulletLocal == kLocalCalls);
  const ow::Counts drained = ow::TakeCounts();  // one exchange each: nothing is left to count twice
  QCHECK(drained.fireBullet == 0 && drained.fireBulletLocal == 0);
}

void ForwardsEveryArgumentAndTheResult() {
  ResetAndBuild();
  QCHECK(ow::InstallHooks(&FixtureLookup).fireBullet == sentinel::GotStatus::kOk);
  const std::uint64_t result =
      CallFireBulletThroughSlot(kBcsAddr, kHandleValue, kGunAddr, kDamageValue, kQuatAddr, kVelAddr, kRemoteValue, kFlagValue);
  QCHECK(result == kBulletResult);  // the original's result, unchanged
  QCHECK(g_bulletBcs == kBcsAddr);
  QCHECK(g_bulletHandle == kHandleValue);
  QCHECK(g_bulletGun == kGunAddr);
  QCHECK(g_bulletDamage == kDamageValue);
  QCHECK(g_bulletQuat == kQuatAddr);
  QCHECK(g_bulletVel == kVelAddr);
  QCHECK(g_bulletRemote == kRemoteValue);
  QCHECK(g_bulletFlag == kFlagValue);

  CallFireBulletLocalThroughSlot(kSelfAddr, kLocalHandleValue, ow::C3Vector{kVecX, kVecY, kVecZ}, kLocalFlagValue);
  QCHECK(g_localSelf == kSelfAddr);
  QCHECK(g_localHandle == kLocalHandleValue);
  QCHECK(g_localVel.x == kVecX && g_localVel.y == kVecY && g_localVel.z == kVecZ);
  QCHECK(g_localFlag == kLocalFlagValue);
}

void AMismatchedSlotRefusesItsHookAndLeavesTheSlot() {
  ResetAndBuild();
  g_image.Put<void*>(kBulletSlot, reinterpret_cast<void*>(g_image.Base() + kWrongFn));
  const ow::InstallResult r = ow::InstallHooks(&FixtureLookup);
  QCHECK(r.fireBullet == sentinel::GotStatus::kOriginalMismatch);
  QCHECK(r.fireBulletLocal == sentinel::GotStatus::kOk);  // the other hook is independent of this one
  QCHECK(BulletSlotValue() == g_image.Base() + kWrongFn);  // nothing was written to the refused slot
  QCHECK(ow::TakeCounts().fireBullet == 0);
}

// Records the module name the install asks for, and answers with the fixture (the name is not otherwise checked).
std::string g_queriedModule;
bool RecordingLookup(const char* module, sentinel::ElfImage* out) {
  g_queriedModule = module;
  *out = g_elf;
  return true;
}

void TheLibraryIsLookedUpByItsPinnedModule() {
  ResetAndBuild();
  g_queriedModule.clear();
  QCHECK(ow::InstallHooks(&RecordingLookup).libraryFound);
  QCHECK(g_queriedModule == sentinel::pinned::kLibR15);  // the libr15 the pins name, and no other
}

void AMissingLibraryWritesNothing() {
  ResetAndBuild();
  const ow::InstallResult r = ow::InstallHooks(&MissingLookup);
  QCHECK(!r.libraryFound);
  QCHECK(r.fireBullet == sentinel::GotStatus::kModuleNotLoaded);
  QCHECK(r.fireBulletLocal == sentinel::GotStatus::kModuleNotLoaded);
  QCHECK(r.fireBulletSlot == kBulletSlot);  // the slot each hook names is reported even when nothing installs
  QCHECK(r.fireBulletLocalSlot == kLocalSlot);
  QCHECK(BulletSlotValue() == PinnedBulletValue());
  QCHECK(LocalSlotValue() == PinnedLocalValue());
}

// ---- the poller's lines ----------------------------------------------------------------------------------------------------------
void AnotherVariantInstallsNothing() {
  ResetAndBuild();
  QCHECK(!ow::InstallAt(&FixtureLookup, bv::Variant::kPerfProbe, kVersion, kCommit, &Capture, false, kStartMs));
  QCHECK(g_lines.empty());
  QCHECK(BulletSlotValue() == PinnedBulletValue());
  // The same fixture installs as `observe`, so the refusal above is the variant's and not the fixture's.
  QCHECK(ow::InstallAt(&FixtureLookup, bv::Variant::kObserve, kVersion, kCommit, &Capture, false, kStartMs));
  QCHECK(BulletSlotValue() != PinnedBulletValue());
}

void AnInstallThatTakesNoHookReturnsFalseAndOpensNoWindow() {
  ResetAndBuild();
  QCHECK(ow::PollOnceForTest(kCountedOpen) == 0);  // before any install there is no window to close
  g_image.Put<void*>(kBulletSlot, reinterpret_cast<void*>(g_image.Base() + kWrongFn));
  g_image.Put<void*>(kLocalSlot, reinterpret_cast<void*>(g_image.Base() + kWrongFn));
  QCHECK(!ow::InstallAt(&FixtureLookup, bv::Variant::kObserve, kVersion, kCommit, &Capture, false, kStartMs));
  QCHECK(CountLinesWith("\"installed\":0") == 1);  // the aggregate says none took
  QCHECK(CountLinesWith("\"event\":\"observe_fire_install\"") == kHookCount);
  QCHECK(CountLinesWith("\"status\":\"ok\"") == 0);
  QCHECK(ow::PollOnceForTest(kCountedOpen) == 0);  // and no window was opened for a refused install
}

void TheStartAndInstallLinesSayWhatTheInstallIs() {
  ResetAndBuild();
  QCHECK(ow::InstallAt(&FixtureLookup, bv::Variant::kObserve, kVersion, kCommit, &Capture, false, kStartMs));
  QCHECK(g_lines.size() == kInstallLineCount);
  if (g_lines.size() != kInstallLineCount || g_levels.size() != kInstallLineCount) return;
  const std::string& start = g_lines[0];
  QCHECK(Contains(start, "\"event\":\"observe_fire_start\""));
  QCHECK(Contains(start, "\"variant\":\"observe\""));
  QCHECK(Contains(start, "\"measurement\":\"ADR 0038 decision 2\""));
  QCHECK(Contains(start, "\"departs_from\":\"ADR 0051 rule 3\""));
  QCHECK(Contains(start, "\"frame_source\":\"poller_ticks\""));
  QCHECK(CountLinesWith("\"event\":\"observe_fire_install\"") == kHookCount);
  QCHECK(CountLinesWith("\"status\":\"ok\"") == kHookCount);
  QCHECK(Contains(g_lines[kHooksLine], "\"installed\":2"));
  QCHECK(Contains(g_lines[kHooksLine], "\"of\":2"));
  QCHECK(g_levels[0] == nevr_quest::LogLevel::kInfo);
}

void TheCountsLineIsWrittenOncePerWindowWithItsCounts() {
  ResetAndBuild();
  QCHECK(ow::InstallAt(&FixtureLookup, bv::Variant::kObserve, kVersion, kCommit, &Capture, false, kStartMs));
  g_lines.clear();
  for (std::uint64_t i = 0; i < kTwoShots; ++i) {
    CallFireBulletThroughSlot(kBcsAddr, kHandleValue, kGunAddr, kDamageValue, kQuatAddr, kVelAddr, kRemoteValue, kFlagValue);
  }
  QCHECK(ow::PollOnceForTest(kCountedOpen - kFirstTickMs) == 0);  // still inside the window
  QCHECK(ow::PollOnceForTest(kCountedOpen) == 1);                 // the window closes: one line
  QCHECK(g_lines.size() == 1);
  if (g_lines.size() != 1) return;
  const std::string& line = g_lines[0];
  QCHECK(Contains(line, "\"event\":\"observe_fire_counts\""));
  QCHECK(Contains(line, "\"window_ms\":" + std::to_string(ow::kWindowMs)));
  QCHECK(Contains(line, "\"FireBullet\":" + std::to_string(kTwoShots)));
  QCHECK(Contains(line, "\"FireBulletLocal\":0"));
  QCHECK(Contains(line, "\"frame_source\":\"poller_ticks\""));
  QCHECK(Contains(line, "\"frames\":" + std::to_string(kTwoShots)));  // two polls in the window
}

void ThePollerThreadNameFitsTheKernelLimit() {
  QCHECK(std::strlen(ow::kFireThreadName) <= ow::kThreadNameLimit);
}

int RunCase(const char* name, void (*body)()) {
  const int before = quest_test::Failures();
  body();
  const int failed = quest_test::Failures() > before ? 1 : 0;
  std::printf("%s %s\n", failed == 0 ? "ok  " : "FAIL", name);
  return failed;
}

}  // namespace

int main() {
  int failed = 0;
  failed += RunCase("CountsAccumulateAndCloseAtTheWindowBoundary", &CountsAccumulateAndCloseAtTheWindowBoundary);
  failed += RunCase("QuietWindowsWriteNothingUntilTheHeartbeat", &QuietWindowsWriteNothingUntilTheHeartbeat);
  failed += RunCase("ACountedWindowRestartsTheHeartbeatClock", &ACountedWindowRestartsTheHeartbeatClock);
  failed += RunCase("AClockThatGoesBackwardsClosesTheWindowAndDoesNotStick", &AClockThatGoesBackwardsClosesTheWindowAndDoesNotStick);
  failed += RunCase("FramesAreTicksOfTheirOwnWindow", &FramesAreTicksOfTheirOwnWindow);
  failed += RunCase("InstallCountsEachCall", &InstallCountsEachCall);
  failed += RunCase("ForwardsEveryArgumentAndTheResult", &ForwardsEveryArgumentAndTheResult);
  failed += RunCase("AMismatchedSlotRefusesItsHookAndLeavesTheSlot", &AMismatchedSlotRefusesItsHookAndLeavesTheSlot);
  failed += RunCase("TheLibraryIsLookedUpByItsPinnedModule", &TheLibraryIsLookedUpByItsPinnedModule);
  failed += RunCase("AMissingLibraryWritesNothing", &AMissingLibraryWritesNothing);
  failed += RunCase("AnotherVariantInstallsNothing", &AnotherVariantInstallsNothing);
  failed += RunCase("AnInstallThatTakesNoHookReturnsFalseAndOpensNoWindow", &AnInstallThatTakesNoHookReturnsFalseAndOpensNoWindow);
  failed += RunCase("ALateCloseReportsItsOwnLength", &ALateCloseReportsItsOwnLength);
  failed += RunCase("ALateTickIsNotMadeUp", &ALateTickIsNotMadeUp);
  failed += RunCase("TheStartAndInstallLinesSayWhatTheInstallIs", &TheStartAndInstallLinesSayWhatTheInstallIs);
  failed += RunCase("TheCountsLineIsWrittenOncePerWindowWithItsCounts", &TheCountsLineIsWrittenOncePerWindowWithItsCounts);
  failed += RunCase("ThePollerThreadNameFitsTheKernelLimit", &ThePollerThreadNameFitsTheKernelLimit);
  if (failed == 0 && quest_test::Failures() == 0) {
    std::printf("observe_weapon_test: all checks passed\n");
    return 0;
  }
  std::printf("observe_weapon_test: %d case(s) failed\n", failed);
  return 1;
}
