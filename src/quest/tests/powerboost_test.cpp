// Host test of POWER BOOST (src/quest/combat/powerboost.cpp + src/runtime/patch/powerboost_rules.h, rows R53, R55, R56, #2187): the real thunk
// and the real entry, installed by the real GotHook into the two words of a libr15 image built in memory (combat_libr15_image.h), and called
// through the slots; the engine functions are fakes that record their arguments. The arm64 entry cannot run on this x86 host
// (src/quest/combat/check/powerboost.sh runs it under qemu); its continuation (ConeAt) is tested directly here.
//
// The image also carries the heal-marker words (CR15NetDamageableHealNode::Enter's and CR15NetDamageableCS::Heal's JUMP_SLOTs, Heal's
// GLOB_DAT word, DamageFromClient's JUMP_SLOT) at their store addresses, each holding its fake: the module reads no heal amount and sends
// nothing (powerboost.h, "Link messages"), so no stage, refusal or scope may change one of those words, and a marker amount reaches Heal as
// the game sent it.
//
// From the combat plugin's powerboost_test (#1591): the assertions on the link line, the cone and its hysteresis are the same. What changed
// is the fixture (the plugin's fake slot pages are a libr15 image and the manager's install), the log form (structured `combat_powerboost_*`
// records, matched by event and field), and the install's statuses (GotStatus names and the module's tokens). New here: the arena scope
// (nothing acts while an Echo Arena level is loaded, or before a game tick saw a level), the scope's cadence, a full tick table, the stage
// numbers, and the slots held by the module alone.
//
// Built and run by `just test-quest-combat powerboost`.
#include "quest/combat/powerboost.h"

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "nevr/symbol_hash.h"
#include "quest/combat/combat_level.h"
#include "quest/combat/combat_scope.h"
#include "quest/combat/combat_tick.h"
#include "quest/combat/safe_read.h"
#include "quest/sentinel/hook_install.h"
#include "quest/tests/combat_libr15_image.h"
#include "quest/tests/combat_scope_world.h"
#include "quest/tests/test_check.h"
#include "runtime/patch/powerboost_rules.h"
// The arena path's read count, through safe_read.h's test seam: every SafeRead after StartReadCount adds one.
namespace {
std::atomic<std::uint64_t> g_arenaReads{0};
[[maybe_unused]] void StartReadCount() {
  g_arenaReads.store(0);
  nevr_quest::combat::SetReadCounterForTest(&g_arenaReads);
}
[[maybe_unused]] std::uint64_t ReadCount() { return g_arenaReads.load(); }
// The arena path's level scans, through combat_level.h's process count: ScanCount is the scans since StartScanCount.
std::uint64_t g_scanBase = 0;
[[maybe_unused]] void StartScanCount() { g_scanBase = nevr_quest::combat::level::ScanCalls(); }
[[maybe_unused]] std::uint64_t ScanCount() { return nevr_quest::combat::level::ScanCalls() - g_scanBase; }
}  // namespace

namespace {

namespace pb = nevr_quest::combat::powerboost;
namespace cb = nevr_quest::combat;
namespace level = nevr_quest::combat::level;
using pb::PhTarget;
using combat_test::Image;
using EchoVR::CSymbol64Hash;

int g_fail = 0;
#define CHECK(cond, ...)                               \
  do {                                                 \
    if (!(cond)) {                                     \
      ++g_fail;                                        \
      std::printf("FAIL %s:%d: ", __FILE__, __LINE__); \
      std::printf(__VA_ARGS__);                        \
      std::printf("\n");                               \
    }                                                  \
  } while (0)

struct Line {
  sentinel::LogLevel level;
  std::string text;
};
std::vector<Line> g_lines;
void Capture(sentinel::LogLevel level, const char* line) {
  if (std::getenv("PB_LOG")) std::printf("LOG %s\n", line);  // PB_LOG=1: every record as it is emitted
  g_lines.push_back({level, line});
}
// Lines holding every needle (an event name is matched as "event":"<name>").
int Count(std::initializer_list<const char*> needles, int level = -1) {
  int n = 0;
  for (const Line& l : g_lines) {
    bool all = level < 0 || static_cast<int>(l.level) == level;
    for (const char* needle : needles) all = all && l.text.find(needle) != std::string::npos;
    n += all ? 1 : 0;
  }
  return n;
}
std::string Ev(const char* event) { return std::string("\"event\":\"combat_powerboost_") + event + "\""; }
int Events(const char* event, int level = -1) {
  const std::string e = Ev(event);
  return Count({e.c_str()}, level);
}
int EventsWith(const char* event, const char* field, int level = -1) {
  const std::string e = Ev(event);
  return Count({e.c_str(), field}, level);
}
constexpr int kInfo = static_cast<int>(sentinel::LogLevel::kInfo);
constexpr int kError = static_cast<int>(sentinel::LogLevel::kError);


// ---- the heal-marker words: the store libr15's relocations of the functions that carried POWER BOOST's heal-amount markers. The module
// hooks none of them; the image holds them so the test can show it.
constexpr const char* kNodeSymbol = "_ZN10NRadEngine8NRadGame25CR15NetDamageableHealNode5EnterERKNS0_29SR15NetDamageableHealNodeDataE";
constexpr const char* kHealSymbol = "_ZN10NRadEngine8NRadGame19CR15NetDamageableCS4HealENS_18SCompactPoolHandleEfNS0_13SR15NetUserIdE";
constexpr const char* kSendSymbol =
    "_ZN10NRadEngine8NRadGame19CR15NetDamageableCS16DamageFromClientENS_18SCompactPoolHandleEfNS0_24ER15NetDamageableHitBodyENS_9CSymbol64E";
constexpr std::uint64_t kNodeSlot = 0x36e3868ULL;     // HealNode::Enter's JUMP_SLOT
constexpr std::uint64_t kHealSlot = 0x36f7820ULL;     // Heal's JUMP_SLOT
constexpr std::uint64_t kHealGlobDat = 0x3725b80ULL;  // Heal's GLOB_DAT word (the node's queued heal)
constexpr std::uint64_t kSendSlot = 0x36e5778ULL;     // DamageFromClient's JUMP_SLOT
constexpr float kUseMarker = 1250030.0f;              // a heal amount EchoCombat's script patch sent as "I used POWER BOOST"

// ---- fakes
struct HealCall {
  void* cs;
  uint64_t handle;
  float amount;
  uint64_t user;
};
std::vector<HealCall> g_heals;
int g_node_calls = 0, g_send_calls = 0, g_link_calls = 0;
const void *g_link_cs = nullptr, *g_link_target = nullptr, *g_link_pos = nullptr;
uint64_t g_link_bubble = 0, g_link_argv = 0;

Image g_image;
pb::Pins g_pins = pb::kPins;

using HealFn = void (*)(void*, uint64_t, float, uint64_t);
using LinkFn = void (*)(void*, uint64_t, const void*, const void*, uint64_t);
using ResolveFn = const uint8_t* (*)(const PhTarget*);
HealFn HealSlot() { return reinterpret_cast<HealFn>(*g_image.Slot(kHealSlot)); }
HealFn QueuedSlot() { return reinterpret_cast<HealFn>(*g_image.Slot(kHealGlobDat)); }
LinkFn LinkSlot() { return reinterpret_cast<LinkFn>(*g_image.Slot(g_pins.linkSlot)); }
void* SlotWord(std::uint64_t slot) { return *g_image.Slot(slot); }

extern "C" __attribute__((noinline)) void FakeHeal(void* cs, uint64_t handle, float amount, uint64_t user) {
  g_heals.push_back({cs, handle, amount, user});
}
extern "C" __attribute__((noinline)) void FakeNode(void*, const uint8_t*) { ++g_node_calls; }
extern "C" __attribute__((noinline)) void FakeSend(void*, uint64_t, float, uint32_t, uint64_t) { ++g_send_calls; }
extern "C" __attribute__((noinline)) void FakeLink(void* cs, uint64_t bubble, const void* target, const void* pos, uint64_t arg) {
  ++g_link_calls;
  g_link_cs = cs;
  g_link_bubble = bubble;
  g_link_target = target;
  g_link_pos = pos;
  g_link_argv = arg;
}
extern "C" __attribute__((noinline)) void ForeignFn() {}  // a function that is not the pinned one: a word somebody else put in a slot

// cone world: bodies by key, the owner's key is 100
alignas(16) uint8_t g_body_a[0xf40], g_body_b[0xf40], g_body_owner[0xf40];
alignas(16) uint8_t g_frame[0x100], g_rec[0x60], g_phys[32];
uint64_t g_primary_physics = 0;
uint32_t g_primary_handle = 0;
int g_resolve_calls = 0;
extern "C" __attribute__((noinline)) const uint8_t* FakeResolve(const PhTarget* t) {
  ++g_resolve_calls;
  switch (t->w[0]) {
    case 1: return g_body_a;
    case 2: return g_body_b;
    case 100: return g_body_owner;
    default: return nullptr;
  }
}
uint64_t g_owner_key = 100;
extern "C" __attribute__((noinline)) PhTarget FakePrimary(const void* physics, uint32_t handle) {
  g_primary_physics = reinterpret_cast<uint64_t>(physics);
  g_primary_handle = handle;
  return PhTarget{{g_owner_key, 0, 0}};
}

uint64_t g_now = 1000;
uint64_t Clock() { return g_now; }
// The combat level answer's own clock (combat_scope.h), in ms: each test frame moves it one look spacing, so each frame's refresh looks at the game.
std::int64_t g_scopeMs = 1000;
// Armed (g_armedReads >= 0): the first clock read is the record's own (LastLook's staleness test), every later read sees the look older than
// kStaleAfterMs. A decision made from a second read of the record, or from a live read, sees the answer stale (the block headed "the one look" in main()).
int g_armedReads = -1;
// Every read of the scope's clock (LookIsFresh, LastLook, Refresh), so the arena block can show its path reads none: the freshness test is in the
// in-scope bodies, after the handlers' test of the cached answer (README rule 9).
int g_scopeClockReads = 0;
std::int64_t ScopeClock() noexcept {
  ++g_scopeClockReads;
  if (g_armedReads >= 0 && g_armedReads++ >= 1) return g_scopeMs + nevr_quest::combat::scope::kStaleAfterMs + 1;
  return g_scopeMs;
}

pb::Fns Fns() {
  pb::Fns f{};
  f.resolve = &FakeResolve;
  f.primary = &FakePrimary;
  return f;
}

void SetPos(uint8_t* body, float x, float y, float z) {
  const float p[3] = {x, y, z};
  std::memcpy(body + 0x8f8, p, 12);
}
void SetQuat(uint8_t* body, float x, float y, float z, float w) {
  const float q[4] = {x, y, z, w};
  std::memcpy(body + 0xbd0, q, 16);
}

bool Lookup(const char* module, sentinel::ElfImage* out) {
  if (!g_image.Present() || std::strcmp(module, sentinel::pinned::kLibR15) != 0) return false;
  *out = g_image.Elf();
  return true;
}

// The image: every relocation at its pin, every slot holding its (fake) function, and the cone's call word; the heal-marker words too. A row's
// function field is what the image defines its symbol at; the heal-marker words' symbols are defined at the base (no install reads them).
void Build() {
  g_pins = pb::kPins;
  g_image.Build({{kNodeSymbol, kNodeSlot, false, false, 0},
                 {kHealSymbol, kHealSlot, false, false, 0},
                 {kHealSymbol, kHealGlobDat, true, false, 0},
                 {kSendSymbol, kSendSlot, false, false, 0},
                 {pb::kLinkSymbol, g_pins.linkSlot, false, false, g_pins.linkFn},
                 {pb::kResolveSymbol, g_pins.resolveSlot, false, false, g_pins.resolveFn}});
  const std::uintptr_t base = g_image.Base();
  // The real functions are not in the image: the pins hold the fakes' offsets from it.
  g_pins.linkFn = reinterpret_cast<std::uintptr_t>(&FakeLink) - base;
  g_pins.resolveFn = reinterpret_cast<std::uintptr_t>(&FakeResolve) - base;
  g_pins.primaryFn = reinterpret_cast<std::uintptr_t>(&FakePrimary) - base;
  *g_image.Slot(kNodeSlot) = reinterpret_cast<void*>(&FakeNode);
  *g_image.Slot(kHealSlot) = reinterpret_cast<void*>(&FakeHeal);
  *g_image.Slot(kHealGlobDat) = reinterpret_cast<void*>(&FakeHeal);
  *g_image.Slot(kSendSlot) = reinterpret_cast<void*>(&FakeSend);
  *g_image.Slot(g_pins.linkSlot) = reinterpret_cast<void*>(&FakeLink);
  *g_image.Slot(g_pins.resolveSlot) = reinterpret_cast<void*>(&FakeResolve);
  g_image.Put<std::uint32_t>(g_pins.coneCall, pb::kConeCallWord);
}

// ---- the game: CR15Game's gamespace table, one gamespace with a level ------------------------------------------------------------------
alignas(16) uintptr_t g_game[0x2000 / 8], g_gs[0x500 / 8], g_table[2], g_dcs[0x140 / 8];
uintptr_t Game() { return reinterpret_cast<uintptr_t>(g_game); }
void BuildWorld(const char* level = "mpl_combat_dyson") {
  std::memset(g_game, 0, sizeof g_game);
  std::memset(g_gs, 0, sizeof g_gs);
  const uintptr_t gs = reinterpret_cast<uintptr_t>(g_gs);
  g_table[0] = 0x5555;
  g_table[1] = gs;
  g_game[0x1f48 / 8] = reinterpret_cast<uintptr_t>(g_table);
  g_game[0x1f78 / 8] = 1;
  g_gs[0x8 / 8] = Game();
  g_gs[0x58 / 8] = static_cast<uintptr_t>(CSymbol64Hash(level));
}

// One game frame as the tick runs it: the combat level answer's refresh (the scope row registers it before this module's callback), then the module's
// game tick, which asks the answer when the game pointer is new and once every kScopeEveryFrames frames of one game.
void Frame() {
  g_scopeMs += nevr_quest::combat::scope::kLookEveryMs;
  nevr_quest::combat::scope::Refresh(Game());
  pb::GameTick(Game());
}
// A libr15 image with the tick's slot row, on which the tick is installed and the scope row registers its refresh: the combat level answer can
// change, as the shipped table leaves it before this module's row.
Image g_tickImage;
bool TickImageLookup(const char* module, sentinel::ElfImage* out) {
  if (!g_tickImage.Present() || std::strcmp(module, sentinel::pinned::kLibR15) != 0) return false;
  *out = g_tickImage.Elf();
  return true;
}
void StartTheScope() {
  nevr_quest::combat::tick::ResetForTest();
  nevr_quest::combat::scope::ResetForTest();
  nevr_quest::combat::scope::SetClockForTest(&ScopeClock);
  g_scopeMs = 1000;
  g_tickImage.Build({combat_test::scope_world::TickRow()});
  combat_test::scope_world::PutTickSlot(g_tickImage);
  QCHECK(combat_test::scope_world::StartScope(&TickImageLookup));
}
// Makes the module ask the level now (a frame with no game, then one with it).
void Rescope() {
  pb::GameTick(0);
  Frame();
}

// The look seam (combat_scope.h SetLookReadSeamForTest), set only inside the block headed "the one look" in main(): the second LastLook of the armed tick runs it between
// the record's classes and its level, and it writes the arena level's look there, so a caller that reads the record a second time sees another look.
int g_lookReads = 0;
void SecondLookWritesArena() {
  if (++g_lookReads != 2) return;
  BuildWorld("mpl_arena_a");
  nevr_quest::combat::scope::Refresh(Game());
}
// One raw line that holds every needle (the sentinel's JSON text, as the scope line writes it).
bool HasRawLine(std::initializer_list<const char*> needles) {
  for (const Line& l : g_lines) {
    bool all = true;
    for (const char* n : needles) all = all && l.text.find(n) != std::string::npos;
    if (all) return true;
  }
  return false;
}
// The JSON fragment of a level field: `"level":"0x%016llx"` for the level's symbol hash, as the scope's records write it (combat_scope.h).
std::string LevelField(const char* name) {
  char buf[64];
  std::snprintf(buf, sizeof buf, "\"level\":\"0x%016llx\"", static_cast<unsigned long long>(CSymbol64Hash(name)));
  return buf;
}

void Fresh(const char* level = "mpl_combat_dyson") {
  g_lines.clear();
  g_heals.clear();
  g_node_calls = g_send_calls = g_link_calls = 0;
  g_resolve_calls = 0;
  g_now = 1000;
  pb::ResetForTest();
  StartTheScope();
  Build();
  pb::SetImageLookupForTest(&Lookup);
  pb::SetPinsForTest(&g_pins);
  pb::SetClockForTest(&Clock);
  sentinel::SetLogSink(&Capture);
  BuildWorld(level);
}

nevr_quest::combat::ModuleResult Inst(int stage, const pb::Fns* fns) {
  const nevr_quest::combat::ModuleResult r = pb::InstallAt(&Lookup, g_pins, stage, fns);
  Frame();  // the game tick has seen the game
  return r;
}

bool Untouched(std::initializer_list<std::uint64_t> slots) {
  bool all = true;
  for (std::uint64_t s : slots) {
    const void* want = s == g_pins.linkSlot      ? reinterpret_cast<void*>(&FakeLink)
                       : s == g_pins.resolveSlot ? reinterpret_cast<void*>(&FakeResolve)
                       : s == kNodeSlot          ? reinterpret_cast<void*>(&FakeNode)
                       : s == kSendSlot          ? reinterpret_cast<void*>(&FakeSend)
                                                 : reinterpret_cast<void*>(&FakeHeal);
    all = all && SlotWord(s) == want;
  }
  return all;
}
// The heal-marker words hold their own functions.
bool HealWordsUntouched() { return Untouched({kNodeSlot, kHealSlot, kHealGlobDat, kSendSlot}); }
// A marker amount through Heal's two words reaches the game's Heal as it was sent, and nothing is sent back.
bool MarkerReachesHeal(void* cs) {
  g_heals.clear();
  const int sends = g_send_calls;
  HealSlot()(cs, 0x10001, kUseMarker, 5);
  QueuedSlot()(cs, 0x10003, kUseMarker, 1);
  return g_heals.size() == 2 && g_heals[0].amount == kUseMarker && g_heals[1].amount == kUseMarker && g_send_calls == sends;
}

}  // namespace

int main() {
  void* cs = reinterpret_cast<void*>(0xc0);
  const pb::Fns fns = Fns();
  using namespace nevr_powerboost;  // the shared rules (#2339); the PC GTest is runtime/tests/test_powerboost_rules.cpp

  // ---- the cone's angle (runtime/patch/powerboost_rules.h): a radius that is not finite carries no angle (#2339)
  for (const float bad : {std::nanf(""), INFINITY, -INFINITY}) {
    volatile float r = bad;
    CHECK(ConeAngle(r) == 0 && BubbleOf(ConeAngle(r)) == Bubble::kNeither, "ConeAngle(%g) = %d", (double)bad, ConeAngle(r));
  }

  // ---- off: nothing installed
  Fresh();
  {
    const auto r = pb::InstallAt(&Lookup, g_pins, 0, nullptr);
    CHECK(!r.installed && std::strcmp(r.status, "off") == 0, "off status %s", r.status);
    CHECK(Untouched({g_pins.linkSlot, g_pins.resolveSlot}) && HealWordsUntouched(), "off changed a slot");
    CHECK(EventsWith("install", "\"result\":\"off\"", kInfo) == 1 && pb::CurrentStats().stage == 0, "off not logged");
    CHECK(nevr_quest::combat::tick::Count() == 1, "off registered a tick (the one callback is the scope row's refresh)");
  }

  // ---- the combat level answer cannot change (the tick is not installed, so the scope row registered no refresh): refused before the image,
  // nothing hooked or registered; off by its stage wins
  Fresh();
  {
    nevr_quest::combat::tick::ResetForTest();
    nevr_quest::combat::scope::ResetForTest();
    const auto r = pb::InstallAt(&Lookup, g_pins, pb::kCone, &fns);
    CHECK(!r.installed && std::strcmp(r.status, "scope_not_live") == 0 && nevr_quest::combat::tick::Count() == 0, "a scope that cannot change: %s", r.status);
    CHECK(Untouched({g_pins.linkSlot, g_pins.resolveSlot}) && HealWordsUntouched(), "a scope that cannot change: a slot was hooked");
    CHECK(EventsWith("install", "\"reason\":\"scope_not_live\"", kError) == 1, "scope_not_live is not an Error line");
    pb::ResetForTest();
    const auto off = pb::InstallAt(&Lookup, g_pins, 0, &fns);
    CHECK(!off.installed && std::strcmp(off.status, "off") == 0, "off with a dead scope: %s", off.status);
    pb::ResetForTest();
    const auto noImage = pb::InstallAt([](const char*, sentinel::ElfImage*) { return false; }, g_pins, pb::kCone, &fns);
    CHECK(std::strcmp(noImage.status, "scope_not_live") == 0, "a dead scope is asked after the image: %s", noImage.status);
  }

  // ---- a full tick table: refused, nothing hooked (the scope comes from the tick)
  Fresh();
  {
    struct Filler {
      static void Tick(std::uintptr_t) noexcept {}
    };
    while (nevr_quest::combat::tick::Add(&Filler::Tick)) {
    }
    const auto r = pb::InstallAt(&Lookup, g_pins, pb::kCone, &fns);
    CHECK(!r.installed && std::strcmp(r.status, "tick_table_full") == 0, "full tick table: %s", r.status);
    CHECK(Untouched({g_pins.linkSlot, g_pins.resolveSlot}) && HealWordsUntouched(), "full tick table: a slot was hooked");
  }

  // ---- stage 1 (read-only): the link word hooked, nothing else
  Fresh();
  auto r = Inst(pb::kRead, &fns);
  CHECK(r.installed && std::strcmp(r.status, "installed") == 0, "stage 1 install: %s", r.status);
  CHECK(!Untouched({g_pins.linkSlot}), "the stage-1 slot not hooked");
  CHECK(Untouched({g_pins.resolveSlot}) && HealWordsUntouched(), "stage 1 touched ResolveBody or a heal-marker word");
  CHECK(Events("hook", kInfo) == 1 && EventsWith("install", "\"result\":\"installed\"", kInfo) == 1 && pb::CurrentStats().stage == 1, "stage 1 lines: %d",
        Events("hook", kInfo));
  CHECK(nevr_quest::combat::tick::Count() == 2, "stage 1: the game tick is not registered beside the scope row's refresh");
  CHECK(pb::InScope() && MarkerReachesHeal(cs), "stage 1, in combat: a marker amount did not reach Heal as sent (%zu heals)", g_heals.size());
  // link: the real call first; one line per (bubble, target) change, a repeat only after 1 s
  {
    g_lines.clear();
    alignas(16) uint8_t target[0x60] = {};
    const uint32_t h1 = 0x30011, h2 = 0x30012;
    float pos[3] = {1.5f, 2.5f, 3.5f};
    std::memcpy(target + 0x48, &h1, 4);
    LinkSlot()(cs, 0x50005, target, pos, 3);
    CHECK(g_link_calls == 1 && g_link_cs == cs && g_link_bubble == 0x50005 && g_link_target == target && g_link_pos == pos && g_link_argv == 3, "link args");
    CHECK(Count({Ev("link").c_str(), "\"bubble\":5,", "\"target\":17,", "\"x\":\"1.5\"", "\"z\":\"3.5\""}) == 1, "link line: %s",
          g_lines.empty() ? "" : g_lines[0].text.c_str());
    g_now += 500;
    LinkSlot()(cs, 0x50005, target, pos, 3);
    CHECK(Events("link") == 1, "repeat within 1 s logged");
    g_now += 600;
    LinkSlot()(cs, 0x50005, target, pos, 3);
    CHECK(Events("link") == 2, "repeat after 1 s not logged");
    std::memcpy(target + 0x48, &h2, 4);
    LinkSlot()(cs, 0x50005, target, pos, 3);
    CHECK(Events("link") == 3, "a new target not logged");
    LinkSlot()(cs, 0x50005, target, reinterpret_cast<const void*>(0x1000), 3);  // unreadable position
    g_now += 2000;
    LinkSlot()(cs, 0x50005, target, reinterpret_cast<const void*>(0x1000), 3);
    CHECK(EventsWith("link", "\"at\":\"unreadable\"") == 1 && g_link_calls == 6, "unreadable position: %d lines, %d calls",
          EventsWith("link", "\"at\":\"unreadable\""), g_link_calls);
    // the target pointer itself unreadable: still passed on, no fault
    LinkSlot()(cs, 0x50006, reinterpret_cast<const void*>(0x1000), pos, 3);
    CHECK(g_link_calls == 7, "link with an unreadable target not passed on");
    // line cap
    g_lines.clear();
    for (int i = 0; i < 400; ++i) {
      g_now += 1100;
      LinkSlot()(cs, 0x50005, target, pos, 3);
    }
    CHECK(Events("link", kInfo) <= 160 && EventsWith("capped", "\"kind\":\"link\"") == 1, "link cap: %d", Events("link", kInfo));
    CHECK(pb::CurrentStats().links >= 400, "link counter");
  }

  // ---- the link word holds something else: refused, nothing hooked, loud
  Fresh();
  *g_image.Slot(g_pins.linkSlot) = reinterpret_cast<void*>(&ForeignFn);
  r = Inst(pb::kCone, &fns);
  CHECK(!r.installed && std::strcmp(r.status, "hook_failed") == 0, "a foreign link word: %s", r.status);
  CHECK(SlotWord(g_pins.linkSlot) == reinterpret_cast<void*>(&ForeignFn), "the foreign word was touched");
  CHECK(Untouched({g_pins.resolveSlot}) && HealWordsUntouched(), "a refused install touched another slot");
  CHECK(EventsWith("install", "\"result\":\"refused\"", kError) == 1 && pb::CurrentStats().stage == 0, "no ERROR / stage after a refused install");
  CHECK(EventsWith("hook", "\"status\":\"original_mismatch\"", kError) == 1, "the refused hook is not an ERROR line of its own");
  CHECK(EventsWith("install", "\"failed_hook\":\"link\"", kError) == 1, "the refusal does not name the hook");

  // engine functions that cannot be resolved (no libr15 on this host): stage 1 only, ERROR
  Fresh();
  r = Inst(pb::kCone, nullptr);
  CHECK(std::strcmp(r.status, "partial") == 0 && pb::CurrentStats().stage == 1 && Events("fns", kError) == 1, "unresolved engine functions: %s stage %d", r.status,
        pb::CurrentStats().stage);
  {
    pb::Fns none{};
    CHECK(!pb::ResolveFns(g_image.Base(), g_pins, &none), "ResolveFns succeeded without a game library");
  }

  // ---- stage 2 (cone): the install
  Fresh();
  r = Inst(pb::kCone, &fns);
  CHECK(r.installed && pb::CurrentStats().stage == 2, "stage 2 install: %s stage %d", r.status, pb::CurrentStats().stage);
  CHECK(!Untouched({g_pins.resolveSlot}) && SlotWord(g_pins.resolveSlot) != nullptr, "ResolveBody's word not hooked");
  CHECK(HealWordsUntouched(), "stage 2 touched a heal-marker word");
  CHECK(EventsWith("install", "\"stage\":2", kInfo) == 1 && Events("hook", kInfo) == 2, "stage 2 lines");
  CHECK(EventsWith("install", "\"return_address_vaddr\":\"0x000000000215799c\"") == 1, "the return address is not named in the log");
  CHECK(pb::CurrentStats().coneArmed, "stage 2 is on but the cone is not armed");
  CHECK(pb::ConeRetForTest() == g_image.Base() + pb::kPins.coneRet, "the entry's return-address word is not base + 0x215799c");
  CHECK(pb::NextForTest() == reinterpret_cast<std::uintptr_t>(&FakeResolve), "the entry's next word is not the slot's ResolveBody");
  CHECK(pb::InScope() && MarkerReachesHeal(cs), "stage 2, in combat: a marker amount did not reach Heal as sent (%zu heals)", g_heals.size());
  {
    // a pass-through call through the slot reaches the real ResolveBody (the host stand-in calls the next word)
    const auto resolve = reinterpret_cast<ResolveFn>(SlotWord(g_pins.resolveSlot));
    PhTarget t{{1, 0, 0}};
    g_resolve_calls = 0;
    CHECK(resolve(&t) == g_body_a && g_resolve_calls == 1, "the hooked word does not reach the real ResolveBody");
  }
  // the entry stays the newest hook on its slot: a handler that asks to join above it is refused (callback_thunk.h rule 7)
  {
    struct LaterTag {};
    using LaterThunk = sentinel::CallbackThunk<LaterTag, const uint8_t*(const PhTarget*)>;
    sentinel::GotHook later;
    CHECK(sentinel::InstallThunk<LaterThunk>(later, pb::ResolveTarget(g_image.Base(), g_pins).Owned("later"), &Lookup) == sentinel::GotStatus::kSlotHeldByEntry,
          "a later handler joined above the entry");
  }
  // refusals leave stage 1 on, the ResolveBody word alone, and are loud
  struct ConeRefuse {
    const char* what;
    int variant;
  } cone_refusals[] = {{"call site is not the bl", 1}, {"ResolveBody slot holds something else", 2}, {"no PrimaryBody", 3}};
  for (const ConeRefuse& rf : cone_refusals) {
    Fresh();
    pb::Fns f3 = Fns();
    if (rf.variant == 1) g_image.Put<std::uint32_t>(g_pins.coneCall, pb::kConeCallWord ^ 1);
    if (rf.variant == 2) *g_image.Slot(g_pins.resolveSlot) = reinterpret_cast<void*>(&ForeignFn);
    if (rf.variant == 3) f3.primary = nullptr;
    r = Inst(pb::kCone, &f3);
    CHECK(std::strcmp(r.status, "partial") == 0 && pb::CurrentStats().stage == 1 && Events("cone_off", kError) == 1, "%s: status %s stage %d", rf.what, r.status,
          pb::CurrentStats().stage);
    CHECK(rf.variant == 2 ? SlotWord(g_pins.resolveSlot) == reinterpret_cast<void*>(&ForeignFn) : Untouched({g_pins.resolveSlot}), "%s: ResolveBody's word was touched",
          rf.what);
    CHECK(!pb::CurrentStats().coneArmed && pb::ConeRetForTest() == 0, "%s: the cone is armed although it was refused", rf.what);
    CHECK(EventsWith("install", "\"stage\":1", kError) == 1, "%s: stage 1 lost", rf.what);
  }

  // ---- stage 2: ConeAt (what the entry's continuation runs for the one call it acts on)
  Fresh();
  r = Inst(pb::kCone, &fns);
  CHECK(pb::CurrentStats().stage == 2, "stage 2 for the cone tests");
  {
    const uintptr_t dcs = reinterpret_cast<uintptr_t>(g_dcs);
    std::memset(g_body_a, 0, sizeof g_body_a);
    std::memset(g_body_b, 0, sizeof g_body_b);
    std::memset(g_body_owner, 0, sizeof g_body_owner);
    SetPos(g_body_owner, 100, 100, 100);
    SetQuat(g_body_owner, 0, 0, 0, 1);  // identity: the owner's +z is world +z
    // the frame as UpdateActiveHealBubble leaves it at the call: [sp+0xe8] -> radius (record + 0x38), [sp+0xa0] = the target's handle word
    std::memset(g_frame, 0, sizeof g_frame);
    std::memset(g_rec, 0, sizeof g_rec);
    const uint64_t physics = reinterpret_cast<uint64_t>(g_phys);
    std::memcpy(g_rec + 0, &physics, 8);
    const uint32_t owner_handle = 0x77;
    std::memcpy(g_rec + 8, &owner_handle, 4);
    const float radius = 15.0f + 60.0f / 100000.0f;  // 15 m, a 60 degree cone
    std::memcpy(g_rec + 0x38, &radius, 4);
    const uint64_t radius_at = reinterpret_cast<uint64_t>(g_rec + 0x38);
    std::memcpy(g_frame + 0xe8, &radius_at, 8);
    const uint32_t index = 0x40021;
    std::memcpy(g_frame + 0xa0, &index, 4);
    const PhTarget ta{{1, 0, 0}}, tb{{2, 0, 0}};

    // a target 10 m straight ahead of the owner: linked, the real body is returned
    SetPos(g_body_a, 100, 100, 110);
    g_now = 5000;
    g_resolve_calls = 0;
    const uint8_t* got = pb::ConeAtForTest(&ta, g_frame, dcs);
    CHECK(got == g_body_a, "a target in the cone did not get its own body");
    CHECK(g_primary_physics == physics && g_primary_handle == owner_handle, "the owner was not asked for with the record's physics system and handle");
    // the line names the target by the index in UpdateActiveHealBubble's frame ([sp+0xa0], 0x40021: target 33)
    CHECK(Count({Ev("cone").c_str(), "\"target\":33,", "\"verdict\":\"LINK\""}) == 1, "the cone line does not name the frame's target index");
    CHECK(g_resolve_calls == 2, "ResolveBody calls: %d (target, owner)", g_resolve_calls);
    // a target 10 m off to the side (90 degrees): outside the 60 degree cone: the far stand-in body
    SetPos(g_body_b, 110, 100, 100);
    got = pb::ConeAtForTest(&tb, g_frame, dcs);
    CHECK(got != g_body_b && got != nullptr, "a target outside the cone kept its body");
    float sp[3];
    std::memcpy(sp, got + 0x8f8, 12);
    CHECK(sp[0] == 1e30f && sp[1] == 0.0f && sp[2] == 0.0f, "stand-in position %g %g %g", (double)sp[0], (double)sp[1], (double)sp[2]);
    // the stand-in is the size UpdateActiveHealBubble indexes (body stride 0xf38) and is zero but for the position
    bool zero = true;
    for (size_t i = 0; i < 0xf38; ++i)
      if ((i < 0x8f8 || i >= 0x8f8 + 12) && got[i] != 0) zero = false;
    CHECK(zero, "stand-in has stray non-zero bytes");
    // beyond floor(radius) = 15 m, straight ahead: rejected
    SetPos(g_body_b, 100, 100, 120);
    got = pb::ConeAtForTest(&tb, g_frame, dcs);
    CHECK(got != g_body_b, "a target beyond the range kept its body");
    // the owner itself (closer than 0.3 m): never self-linked
    SetPos(g_body_b, 100, 100, 100.1f);  // dead ahead (0 degrees) and 0.1 m away: only the 0.3 m rule rejects it
    got = pb::ConeAtForTest(&tb, g_frame, dcs);
    CHECK(got != g_body_b, "the owner itself kept its body");
    // a bubble that is not POWER BOOST's (no angle in the radius, or an angle above 180): left alone
    const float plain = 15.0f, big = 15.0f + 200.0f / 100000.0f;
    SetPos(g_body_b, 110, 100, 100);  // 90 degrees off: a 60 degree cone would reject it
    std::memcpy(g_rec + 0x38, &plain, 4);
    CHECK(pb::ConeAtForTest(&tb, g_frame, dcs) == g_body_b, "a bubble without an angle was filtered");
    SetPos(g_body_b, 100, 100, 130);  // 30 m ahead: out of range, but not inside any cone of an angle above 180
    std::memcpy(g_rec + 0x38, &big, 4);
    CHECK(pb::ConeAtForTest(&tb, g_frame, dcs) == g_body_b, "an angle above 180 was filtered");
    // MEDIGUN's band (501..590) is PC's: the Quest leaves that bubble to the game, as it does a radius that is not finite (#2339)
    const float medi = 15.0f + 545.0f / 100000.0f, nanRadius = std::nanf("");
    SetPos(g_body_b, 100, 100, 130);  // 30 m ahead: past floor(radius) = 15 m, so a cone would reject it
    std::memcpy(g_rec + 0x38, &medi, 4);
    CHECK(pb::ConeAtForTest(&tb, g_frame, dcs) == g_body_b, "a MEDIGUN-band bubble was filtered");
    std::memcpy(g_rec + 0x38, &nanRadius, 4);
    CHECK(pb::ConeAtForTest(&tb, g_frame, dcs) == g_body_b, "a NaN radius was filtered");
    std::memcpy(g_rec + 0x38, &radius, 4);
    // unreadable frame / radius pointer / record: the real body
    CHECK(pb::ConeAtForTest(&tb, nullptr, dcs) == g_body_b, "unreadable frame: not the real body");
    uint8_t bad_frame[0x100] = {};
    const uint64_t junk = 0x1000;
    std::memcpy(bad_frame + 0xe8, &junk, 8);
    CHECK(pb::ConeAtForTest(&tb, bad_frame, dcs) == g_body_b, "unreadable radius: not the real body");
    // ResolveBody returned null for the target: null passes (UpdateActiveHealBubble's own path), nothing else is read
    const PhTarget tnull{{0xdead, 0, 0}};
    CHECK(pb::ConeAtForTest(&tnull, g_frame, dcs) == nullptr, "a null body was replaced");
    // the owner has no body: reject with the stand-in
    g_owner_key = 0xdead;
    got = pb::ConeAtForTest(&ta, g_frame, dcs);
    CHECK(got != g_body_a && got != nullptr, "no owner body: not rejected");
    g_owner_key = 100;
    // physics pointer unreadable: the real body
    const uint64_t zero_phys = 0;
    std::memcpy(g_rec + 0, &zero_phys, 8);
    CHECK(pb::ConeAtForTest(&ta, g_frame, dcs) == g_body_a, "unreadable physics system: not the real body");
    std::memcpy(g_rec + 0, &physics, 8);
    CHECK(pb::CurrentStats().coneCalls >= 10 && pb::CurrentStats().coneRejects >= 4, "cone counters %u / %u", pb::CurrentStats().coneCalls,
          pb::CurrentStats().coneRejects);
    // the diagnostic line is rate-limited (2 / s), not per call
    const int lines_before = Events("cone");
    for (int i = 0; i < 300; ++i) pb::ConeAtForTest(&ta, g_frame, dcs);
    CHECK(Events("cone") - lines_before <= 1, "cone diagnostics per call: %d", Events("cone") - lines_before);
  }

  // ---- the cone's hysteresis and rate limit: linked, the cone is 5 degrees wider; a change is due at most every 250 ms (ConeDecide's `send`, which has no Quest sender)
  {
    ConeTable t;
    ConeVerdict v = ConeDecide(t, 1, 2, 3, 15.0f, 60, 10.0f, 62.0f, 1000);
    CHECK(!v.ok && !v.send, "fresh target 62 deg off in a 60 deg cone: ok %d send %d", v.ok, v.send);
    v = ConeDecide(t, 1, 2, 3, 15.0f, 60, 10.0f, 58.0f, 1100);
    CHECK(v.ok && v.send, "58 deg: not linked / not sent");
    v = ConeDecide(t, 1, 2, 3, 15.0f, 60, 10.0f, 62.0f, 1200);
    CHECK(v.ok && !v.send, "linked target at 62 deg (5 deg slack): ok %d send %d", v.ok, v.send);
    v = ConeDecide(t, 1, 2, 3, 15.0f, 60, 10.0f, 66.0f, 1300);
    CHECK(!v.ok && !v.send, "66 deg is out, but the change is 200 ms after the last send: ok %d send %d", v.ok, v.send);
    v = ConeDecide(t, 1, 2, 3, 15.0f, 60, 10.0f, 66.0f, 1400);
    CHECK(!v.ok && v.send, "300 ms after the last send the unlink goes out: ok %d send %d", v.ok, v.send);
    v = ConeDecide(t, 1, 2, 3, 15.0f, 60, 16.0f, 0.0f, 1500);
    CHECK(!v.ok, "beyond floor(radius) = 15 m");
    // a bubble record unseen for 2 s is a new bubble: its linked targets are forgotten, so the 5 degree slack no longer holds one
    ConeTable kept, renewed;
    CHECK(ConeDecide(kept, 1, 2, 3, 15.0f, 60, 10.0f, 58.0f, 1000).ok && ConeDecide(kept, 1, 2, 3, 15.0f, 60, 10.0f, 62.0f, 2900).ok,
          "a bubble seen 1.9 s ago lost its linked target");
    CHECK(ConeDecide(renewed, 1, 2, 3, 15.0f, 60, 10.0f, 58.0f, 1000).ok && !ConeDecide(renewed, 1, 2, 3, 15.0f, 60, 10.0f, 62.0f, 3000).ok,
          "a bubble unseen for 2 s kept its linked target");
  }

  // ---- arena (same APK): with an Echo Arena level loaded, stage 2 installed does NOTHING: every call goes on unchanged, nothing is logged or
  // filtered. The same with no game seen yet, and in an arena lobby. A combat map then makes it act.
  for (const char* level : {"mpl_arena_a", "mpl_lobby_b2", static_cast<const char*>(nullptr)}) {
    Fresh(level != nullptr ? level : "mpl_arena_a");
    r = pb::InstallAt(&Lookup, g_pins, pb::kCone, &fns);
    CHECK(r.installed, "arena: stage 2 not installed: %s", r.status);
    if (level != nullptr) Frame();  // nullptr: no game tick has run
    CHECK(!pb::InScope(), "arena (%s): in scope", level != nullptr ? level : "no game");
    g_lines.clear();
    const pb::Stats before = pb::CurrentStats();
    StartReadCount();  // what follows is the arena path: no read of game memory, no scan of the levels (count, not only the game's view)
    StartScanCount();
    g_scopeClockReads = 0;  // and no clock read: the freshness test is in the in-scope bodies only
    alignas(16) uint8_t target[0x60] = {};
    float pos[3] = {1, 2, 3};
    LinkSlot()(cs, 0x50005, target, pos, 3);
    // g_frame still holds the POWER BOOST bubble the cone tests built: in combat it would reject this target (90 degrees off)
    SetPos(g_body_a, 110, 100, 100);
    const PhTarget ta{{1, 0, 0}};
    const uint8_t* body = pb::ConeAtForTest(&ta, g_frame, reinterpret_cast<uintptr_t>(g_dcs));
    CHECK(g_scopeClockReads == 0, "arena (%s): %d reads of the scope's clock on the arena path", level != nullptr ? level : "no game", g_scopeClockReads);
    CHECK(ReadCount() == 0 && ScanCount() == 0, "arena (%s): %llu reads and %llu scans on the arena path",
          level != nullptr ? level : "no game", static_cast<unsigned long long>(ReadCount()),
          static_cast<unsigned long long>(ScanCount()));
    CHECK(g_link_calls == 1 && body == g_body_a, "arena (%s): a call was changed", level != nullptr ? level : "no game");
    const pb::Stats after = pb::CurrentStats();
    CHECK(after.links == before.links && after.coneCalls == before.coneCalls && after.coneRejects == before.coneRejects,
          "arena (%s): the module counted something", level != nullptr ? level : "no game");
    CHECK(Events("link") + Events("cone") == 0, "arena (%s): %zu lines logged", level != nullptr ? level : "no game", g_lines.size());
    // a combat map loads: the next frames ask the level and the module acts
    BuildWorld("mpl_combat_fission");
    Rescope();
    CHECK(pb::InScope() && Events("scope") >= 1 && EventsWith("scope", "\"in_combat\":1") == 1, "combat after arena: not in scope");
    CHECK(pb::ConeAtForTest(&ta, g_frame, reinterpret_cast<uintptr_t>(g_dcs)) != g_body_a, "combat after arena: the cone kept a target 90 degrees off");
  }
  // the combat lobby is in scope; an arena level loaded beside a combat map wins (combat_level.h)
  {
    Fresh("mpl_lobby_b_combat");
    Inst(pb::kRead, &fns);
    CHECK(pb::InScope(), "the combat lobby is not in scope");
    BuildWorld("mpl_arena_b");
    Rescope();
    CHECK(!pb::InScope() && EventsWith("scope", "\"kind\":\"echo_arena\"") == 1, "an arena level did not take the scope away");
  }
  // the module's ask reads a look older than kStaleAfterMs (the game tick still runs; the stopped-tick case is the held block below): the answer
  // is not combat, and its line names the class `stale`
  {
    Fresh();
    Inst(pb::kRead, &fns);
    CHECK(pb::InScope(), "a combat map is not in scope");
    g_scopeMs += nevr_quest::combat::scope::kStaleAfterMs + 1;
    for (uint32_t i = 0; i < pb::kScopeEveryFrames; ++i) pb::GameTick(Game());  // the module's game tick alone
    CHECK(!pb::InScope() && EventsWith("scope", "\"kind\":\"stale\"") == 1, "a stale combat answer kept the scope");
    // the stale line names the class and the level the answer was held for (the record's level, not zero)
    CHECK(HasRawLine({"\"in_combat\":0,\"kind\":\"stale\"", LevelField("mpl_combat_dyson").c_str()}), "the stale line does not name the held level");
  }
  // a stopped tick (README rule 9, powerboost.md "Arena"): no Refresh and no GameTick, and the scope's clock moves on 60 s. Nothing asks again, so the
  // tick's copy still says combat; every in-scope body judges the answer at its call (scope::LookIsFresh first), so the link wrapper only passes
  // its call on and the cone returns ResolveBody's own body: nothing is counted or logged. The tick back: the next frame looks again, and the
  // module acts.
  {
    Fresh();
    r = pb::InstallAt(&Lookup, g_pins, pb::kCone, &fns);
    CHECK(r.installed, "stopped: stage 2 not installed: %s", r.status);
    Frame();
    CHECK(pb::InScope(), "stopped: a combat map is not in scope");
    g_scopeMs += 60000;
    CHECK(!nevr_quest::combat::scope::LookIsFresh(), "stopped: the scope still believes its look 60 s on");
    CHECK(pb::InScope(), "stopped: the tick's copy changed with no tick");
    g_lines.clear();
    g_link_calls = 0;
    const pb::Stats before = pb::CurrentStats();
    alignas(16) uint8_t target[0x60] = {};
    float pos[3] = {1, 2, 3};
    LinkSlot()(cs, 0x50005, target, pos, 3);
    SetPos(g_body_a, 110, 100, 100);  // g_frame holds the POWER BOOST bubble the cone tests built: in scope it would reject this target
    const PhTarget ta{{1, 0, 0}};
    const uint8_t* body = pb::ConeAtForTest(&ta, g_frame, reinterpret_cast<uintptr_t>(g_dcs));
    CHECK(g_link_calls == 1 && body == g_body_a, "stopped: a call was changed");
    const pb::Stats after = pb::CurrentStats();
    CHECK(after.links == before.links && after.coneCalls == before.coneCalls && after.coneRejects == before.coneRejects, "stopped: the module counted something");
    CHECK(Events("link") + Events("cone") == 0 && Events("scope") == 0, "stopped: %zu lines logged", g_lines.size());
    Frame();  // the tick is back: a fresh look, and the copy still says combat
    CHECK(pb::ConeAtForTest(&ta, g_frame, reinterpret_cast<uintptr_t>(g_dcs)) != g_body_a, "the tick back: the cone kept a target 90 degrees off");
  }
  // the scope's cadence, as literals: 64 frames of one game ask the level twice (the new game at the first frame, then the frame 32 later), so
  // the cadence is 32 frames. The literal, not kScopeEveryFrames, so a changed constant fails here.
  {
    Fresh();
    Inst(pb::kRead, &fns);
    const uint32_t first = pb::CurrentStats().scopeChecks;
    for (uint32_t i = 0; i < 64; ++i) Frame();
    const uint32_t checks = pb::CurrentStats().scopeChecks - first;
    CHECK(checks == 2, "%u level reads in 64 frames, want 2 (one every 32 frames of one game)", checks);
    BuildWorld("mpl_arena_a");  // the level changes under the same game: seen within kScopeEveryFrames frames
    for (uint32_t i = 0; i < pb::kScopeEveryFrames; ++i) Frame();
    CHECK(!pb::InScope(), "an arena level was not seen within %u frames", pb::kScopeEveryFrames);
  }

  // ---- the one look (the case dronekill_test.cpp's TestTheRecordDecidesNotTheLiveRead states): the decision, the logged class and the logged level come from the one
  // record the tick reads. The clock is armed, so the record's own read is fresh and every later read sees it older than kStaleAfterMs; the second
  // read of the record writes the arena level's look, so a second read names another look. The one record must decide all three.
  {
    Fresh("mpl_arena_a");
    Inst(pb::kRead, &fns);  // the first line: echo_arena, out of scope
    CHECK(!pb::InScope() && HasRawLine({"\"in_combat\":0,\"kind\":\"echo_arena\"", LevelField("mpl_arena_a").c_str()}), "the arena line");
    BuildWorld("mpl_combat_fission");
    g_scopeMs += nevr_quest::combat::scope::kLookEveryMs;
    nevr_quest::combat::scope::Refresh(Game());  // the look the tick decides from: a combat map
    g_lookReads = 0;
    g_armedReads = 0;
    nevr_quest::combat::scope::SetLookReadSeamForTest(&SecondLookWritesArena);
    const uint32_t checks0 = pb::CurrentStats().scopeChecks;
    for (uint32_t i = 0; i <= pb::kScopeEveryFrames && pb::CurrentStats().scopeChecks == checks0; ++i) pb::GameTick(Game());
    nevr_quest::combat::scope::SetLookReadSeamForTest(nullptr);
    g_armedReads = -1;
    CHECK(pb::CurrentStats().scopeChecks == checks0 + 1, "the tick did not ask the answer once in %u frames", pb::kScopeEveryFrames);
    CHECK(pb::InScope(), "the record says a combat map, but the scope did not start: a live read decided it");
    CHECK(HasRawLine({"\"in_combat\":1,\"kind\":\"combat_or_lobby\"", LevelField("mpl_combat_fission").c_str()}),
          "the change line does not name the record's class and level");
  }

  // ---- the scope line's fields, per class (combat_scope.h LookClassName): a combat map, the combat lobby, another lobby, no look yet
  {
    Fresh("mpl_combat_dyson");
    Inst(pb::kRead, &fns);
    CHECK(HasRawLine({"\"in_combat\":1,\"kind\":\"combat_or_lobby\"", LevelField("mpl_combat_dyson").c_str(),
                      "\"msg\":\"a combat map or the combat lobby is loaded: POWER BOOST acts\""}),
          "combat map: the scope line");
  }
  {
    Fresh("mpl_lobby_b_combat");
    Inst(pb::kRead, &fns);
    CHECK(HasRawLine({"\"in_combat\":1,\"kind\":\"combat_or_lobby\"", LevelField("mpl_lobby_b_combat").c_str()}), "combat lobby: the scope line");
  }
  {
    Fresh("mpl_lobby_b");
    Inst(pb::kRead, &fns);
    CHECK(HasRawLine({"\"in_combat\":0,\"kind\":\"other\"", "\"msg\":\"no combat map or combat lobby is loaded: POWER BOOST only passes every call on\""}),
          "another lobby: the scope line");
  }
  {
    Fresh();  // no look yet: the first ask reads an answer that was never made
    pb::GameTick(Game());
    CHECK(HasRawLine({"\"in_combat\":0,\"kind\":\"no_look\"", "\"level\":\"0x0000000000000000\""}), "no look yet: the scope line");
  }
  // a class that changes while the scope stays out keeps its line: other (a lobby) to echo_arena, both out of scope
  {
    Fresh("mpl_lobby_b");
    Inst(pb::kRead, &fns);
    const int before = Events("scope");
    BuildWorld("mpl_arena_a");
    Rescope();
    CHECK(EventsWith("scope", "\"kind\":\"echo_arena\"") == 1 && Events("scope") == before + 1, "other -> echo arena, both out of scope: no change line");
  }

  // ---- the stage numbers: 1 and 2 install that stage, 0 and anything else nothing
  for (int stage : {-1, 0, 3, 99}) {
    Fresh();
    r = pb::InstallAt(&Lookup, g_pins, stage, &fns);
    CHECK(!r.installed && std::strcmp(r.status, "off") == 0 && Untouched({g_pins.linkSlot, g_pins.resolveSlot}), "stage %d: %s", stage, r.status);
  }
  // once per process: a second step installs nothing
  {
    Fresh();
    Inst(pb::kRead, &fns);
    const auto again = pb::InstallAt(&Lookup, g_pins, pb::kRead, &fns);
    CHECK(!again.installed && std::strcmp(again.status, "already_ran") == 0, "second install: %s", again.status);
  }
  // the build ID must be the patched libr15's
  {
    Fresh();
    g_image.Build({{pb::kLinkSymbol, g_pins.linkSlot, false, false, g_pins.linkFn}}, "0000000000000000000000000000000000000000");
    const auto wrong = pb::InstallAt(&Lookup, g_pins, pb::kRead, &fns);
    CHECK(!wrong.installed && std::strcmp(wrong.status, "build_id_mismatch") == 0, "wrong build id: %s", wrong.status);
  }

  pb::ResetForTest();
  nevr_quest::combat::tick::ResetForTest();
  g_image.Drop();
  sentinel::SetLogSink(nullptr);
  if (g_fail == 0 && quest_test::Failures() == 0) std::printf("powerboost_test: all checks passed\n");
  return g_fail == 0 && quest_test::Failures() == 0 ? 0 : 1;
}
