// Host test for the lobby-full hooks' handlers (quest/social/lobby_full_hooks.cpp, #1160). The translation unit under test is
// included, so the test reaches the handlers OnJoin and OnFailure themselves (the same functions the thunks call) with a fake
// lobby client, a fake failure message and a fake `original` that does nothing. What it does not run: the thunk entries and
// the trampolines, which execute AArch64 (row_hooks_install_test installs them, on a synthetic image).
//
// Run: lobby_full_hooks_test [name-filter]

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "mini_test.h"
#include "quest/social/lobby_full_hooks.cpp"  // NOLINT: the handlers are in its anonymous namespace
#include "runtime/log/symcache.h"

// The generated symbol cache is linked into the sentinel; these tests never look a name up.
namespace nevr_symbol_cache {
extern const SymCacheEntry kSymCacheData[] = {{1, "stub"}};
extern const int kSymCacheCount = 1;
}  // namespace nevr_symbol_cache

namespace {

namespace rules = nevr_lobby_failure_message;
using namespace quest_social::lobby_full;

struct Line {
  sentinel::LogLevel level;
  std::string text;
};
std::vector<Line> g_lines;
void CaptureLine(sentinel::LogLevel level, const char* line) { g_lines.push_back({level, line}); }

struct Capture {
  sentinel::LogSink previous;
  Capture() : previous(sentinel::SetLogSink(&CaptureLine)) { g_lines.clear(); }
  ~Capture() { sentinel::SetLogSink(previous); }
};

bool Has(const std::string& s, const std::string& part) { return s.find(part) != std::string::npos; }

// The first captured line holding every part, or nullptr.
const Line* Find(std::initializer_list<const char*> parts) {
  for (const Line& l : g_lines) {
    bool all = true;
    for (const char* p : parts) all = all && Has(l.text, p);
    if (all) return &l;
  }
  return nullptr;
}

// How many captured lines hold every part.
int Count(std::initializer_list<const char*> parts) {
  int n = 0;
  for (const Line& l : g_lines) {
    bool all = true;
    for (const char* p : parts) all = all && Has(l.text, p);
    if (all) ++n;
  }
  return n;
}

// The first captured line at `level` holding every part, or nullptr.
const Line* FindAt(sentinel::LogLevel level, std::initializer_list<const char*> parts) {
  for (const Line& l : g_lines) {
    if (l.level != level) continue;
    bool all = true;
    for (const char* p : parts) all = all && Has(l.text, p);
    if (all) return &l;
  }
  return nullptr;
}

// How many captured lines at `level` hold every part.
int CountAt(sentinel::LogLevel level, std::initializer_list<const char*> parts) {
  int n = 0;
  for (const Line& l : g_lines) {
    if (l.level != level) continue;
    bool all = true;
    for (const char* p : parts) all = all && Has(l.text, p);
    if (all) ++n;
  }
  return n;
}

int g_originalCalls = 0;
void FakeJoin(void*, const void*, const void*) { ++g_originalCalls; }
void FakeFailure(void*, const void*) { ++g_originalCalls; }

// The clock the handlers read in this file: the window tests move g_fakeNowMs (g_nowMs in lobby_full_hooks.cpp).
std::uint64_t g_fakeNowMs = 0;
std::uint64_t FakeNow() noexcept { return g_fakeNowMs; }

// Clears the refusal records' once state, their repeat budget and the clock, so each case starts from none.
void FreshRefusalState() {
  Sayings() = RefusalSayings();
  Declines() = rules::DeclineLog();
  Repeats() = RepeatLimiter();
  g_nowMs = &FakeNow;
  g_fakeNowMs = 0;
}

constexpr std::size_t kGameSize = rules::kErrorBlockOffset + 1 + rules::kErrorLines * rules::kErrorLineBytes;

// A lobby client whose +8 holds `game`, +0x910 holds `other` and +0x448 holds `status`.
struct Rig {
  std::vector<std::uint8_t> game = std::vector<std::uint8_t>(kGameSize, 0xAA);
  std::vector<std::uint8_t> other = std::vector<std::uint8_t>(kGameSize, 0xBB);
  std::vector<std::uint8_t> client = std::vector<std::uint8_t>(0x1000, 0);
  std::vector<std::uint8_t> data = std::vector<std::uint8_t>(0x60, 0);  // data + 0x18 code, data + 0x20 message
  std::vector<std::uint8_t> failure = std::vector<std::uint8_t>(0x20, 0);
  std::vector<std::uint8_t> join = std::vector<std::uint8_t>(0x30, 0);  // msg + 0x18 key

  Rig(std::int32_t status, std::uint8_t seed) {
    std::uint8_t* gamePtr = game.data();
    std::uint8_t* otherPtr = other.data();
    std::memcpy(client.data() + 0x8, &gamePtr, sizeof gamePtr);
    std::memcpy(client.data() + 0x910, &otherPtr, sizeof otherPtr);
    std::memcpy(client.data() + 0x448, &status, sizeof status);
    data[0x18] = 8;
    std::memcpy(data.data() + 0x20, "Lobby is full, try another", sizeof "Lobby is full, try another");
    const std::uint8_t* dataPtr = data.data();
    std::memcpy(failure.data() + 0x10, &dataPtr, sizeof dataPtr);
    for (std::size_t i = 0; i < 16; ++i) join[0x18 + i] = static_cast<std::uint8_t>(seed + i);
  }
  void* Self() { return client.data(); }
  bool GameUntouched() const { return game == std::vector<std::uint8_t>(kGameSize, 0xAA); }
  bool OtherUntouched() const { return other == std::vector<std::uint8_t>(kGameSize, 0xBB); }
};

TEST(ALobbyFullRefusalWritesTheErrorPageIntoTheGameAtPlusEightAndLogsMessageShown) {
  Capture capture;
  Rig rig(5, 0x21);  // status 5 is inside the game's gate (status - 4 < 3)
  g_originalCalls = 0;
  OnJoin(&FakeJoin, rig.Self(), rig.join.data(), nullptr);  // records the lobby, so the cooldown path runs
  CHECK_EQ(g_originalCalls, 1);
  OnFailure(&FakeFailure, rig.Self(), rig.failure.data());
  CHECK_EQ(g_originalCalls, 2);  // the game's own callback still ran

  const std::uint8_t* block = rig.game.data() + rules::kErrorBlockOffset;
  CHECK_EQ(block[0], rules::kErrorFlagFourLines);
  CHECK(std::string(reinterpret_cast<const char*>(block + 1)) == "lobby full");
  CHECK(std::string(reinterpret_cast<const char*>(block + 1 + rules::kErrorLineBytes)) == "Lobby is full, try another");
  CHECK(rig.OtherUntouched());

  const Line* shown = Find({"\"event\":\"lobby_full\"", "\"status\":\"message_shown\""});
  CHECK(shown != nullptr);
  if (shown != nullptr) {
    CHECK(shown->level == sentinel::LogLevel::kInfo);
    CHECK(Has(shown->text, "\"code\":8"));
    CHECK(Has(shown->text, "\"lobby\":\"0x2122232425262728292a2b2c2d2e2f30\""));
    CHECK(Has(shown->text, "\"message_bytes\":26"));
  }
  const Line* wait = Find({"\"status\":\"wait\"", "\"lobby\":\"0x2122232425262728292a2b2c2d2e2f30\""});
  CHECK(wait != nullptr);
}

TEST(ARefusalWhileTheStatusIsOutOfRangeWritesNothingAndSaysTheDroppedReasonOnce) {
  Capture capture;
  FreshRefusalState();
  for (const std::int32_t status : {0, 3, 7, 9}) {
    Rig rig(status, 0x41);
    g_originalCalls = 0;
    OnJoin(&FakeJoin, rig.Self(), rig.join.data(), nullptr);
    OnFailure(&FakeFailure, rig.Self(), rig.failure.data());
    CHECK_EQ(g_originalCalls, 2);
    CHECK(rig.GameUntouched());
    CHECK(rig.OtherUntouched());
    CHECK(Find({"\"status\":\"message_shown\""}) == nullptr);
    CHECK(Find({"\"status\":\"wait\""}) == nullptr);  // not counted either
  }
  // Said at Info once for the four statuses; the three repeats are Debug records of the same reason.
  CHECK_EQ(CountAt(sentinel::LogLevel::kInfo, {"\"status\":\"refusal_dropped\"", "\"reason\":\"status_gate_closed\""}), 1);
  CHECK_EQ(CountAt(sentinel::LogLevel::kDebug, {"\"status\":\"refusal_dropped\"", "\"reason\":\"status_gate_closed\""}),
           3);
  // Each status is in its own record: the first is Info, and each repeat is Debug with the status it saw.
  CHECK_EQ(CountAt(sentinel::LogLevel::kInfo, {"\"status\":\"refusal_dropped\"", "\"game_status\":0"}), 1);
  CHECK_EQ(CountAt(sentinel::LogLevel::kDebug, {"\"status\":\"refusal_dropped\"", "\"game_status\":3"}), 1);
  CHECK_EQ(CountAt(sentinel::LogLevel::kDebug, {"\"status\":\"refusal_dropped\"", "\"game_status\":7"}), 1);
  CHECK_EQ(CountAt(sentinel::LogLevel::kDebug, {"\"status\":\"refusal_dropped\"", "\"game_status\":9"}), 1);
  const Line* dropped = FindAt(sentinel::LogLevel::kInfo, {"\"status\":\"refusal_dropped\""});
  CHECK(dropped != nullptr);
  if (dropped != nullptr) {
    CHECK(Has(dropped->text, "\"event\":\"lobby_full\""));
    CHECK(Has(dropped->text, "\"code\":8"));
    CHECK(Has(dropped->text,
              "\"msg\":\"the game ignored this refusal, so the back-off does not count it and no message is shown\""));
  }
}

// A refusal no join went through: the page is still shown, the back-off has no lobby to count it against, and the first
// record is Info (each repeat is a Debug record).
TEST(ARefusalWithNoJoinRecordedIsSaidOnceAsUncountedAndStillShowsThePage) {
  Capture capture;
  FreshRefusalState();
  g_haveLastJoin = false;
  Rig rig(5, 0xc1);
  g_originalCalls = 0;
  OnFailure(&FakeFailure, rig.Self(), rig.failure.data());
  CHECK_EQ(g_originalCalls, 1);
  const std::uint8_t* block = rig.game.data() + rules::kErrorBlockOffset;
  CHECK_EQ(block[0], rules::kErrorFlagFourLines);  // the page is still shown
  CHECK(Find({"\"status\":\"wait\""}) == nullptr);
  const Line* uncounted = FindAt(sentinel::LogLevel::kInfo, {"\"status\":\"refusal_uncounted\""});
  CHECK(uncounted != nullptr);
  if (uncounted != nullptr) {
    CHECK(Has(uncounted->text, "\"event\":\"lobby_full\""));
    CHECK(Has(uncounted->text, "\"code\":8"));
    CHECK(Has(uncounted->text, "\"reason\":\"no_join_recorded\""));
    CHECK(Has(uncounted->text,
              "\"msg\":\"no join went through this hook, so the back-off has no lobby to count this refusal against; "
              "the page is still shown\""));
  }
  OnFailure(&FakeFailure, rig.Self(), rig.failure.data());  // the repeat is a Debug record, not a second Info line
  CHECK_EQ(g_originalCalls, 2);
  CHECK_EQ(CountAt(sentinel::LogLevel::kInfo, {"\"status\":\"refusal_uncounted\""}), 1);
  CHECK_EQ(CountAt(sentinel::LogLevel::kDebug, {"\"status\":\"refusal_uncounted\""}), 1);
}

// Both refusal records in one process: each is said at Info once and each repeat is a Debug record. Each record has its own
// once bit, so the first write of one does not make the other's first write a repeat.
TEST(BothRefusalRecordsInOneProcessAreEachSaidAtInfoOnce) {
  Capture capture;
  FreshRefusalState();
  g_haveLastJoin = false;
  Rig dropped(0, 0x11);    // status 0 is outside the game's gate: refusal_dropped
  Rig uncounted(5, 0x12);  // inside the gate with no join recorded: refusal_uncounted
  OnFailure(&FakeFailure, dropped.Self(), dropped.failure.data());
  OnFailure(&FakeFailure, uncounted.Self(), uncounted.failure.data());
  CHECK_EQ(CountAt(sentinel::LogLevel::kInfo, {"\"status\":\"refusal_dropped\""}), 1);
  CHECK_EQ(CountAt(sentinel::LogLevel::kInfo, {"\"status\":\"refusal_uncounted\""}), 1);
  OnFailure(&FakeFailure, dropped.Self(), dropped.failure.data());
  OnFailure(&FakeFailure, uncounted.Self(), uncounted.failure.data());
  CHECK_EQ(CountAt(sentinel::LogLevel::kInfo, {"\"status\":\"refusal_dropped\""}), 1);
  CHECK_EQ(CountAt(sentinel::LogLevel::kInfo, {"\"status\":\"refusal_uncounted\""}), 1);
  CHECK_EQ(CountAt(sentinel::LogLevel::kDebug, {"\"status\":\"refusal_dropped\""}), 1);
  CHECK_EQ(CountAt(sentinel::LogLevel::kDebug, {"\"status\":\"refusal_uncounted\""}), 1);
}

TEST(AnotherFailureCodeIsPassedThroughUntouched) {
  Capture capture;
  Rig rig(5, 0x61);
  rig.data[0x18] = 7;
  g_originalCalls = 0;
  OnFailure(&FakeFailure, rig.Self(), rig.failure.data());
  CHECK_EQ(g_originalCalls, 1);
  CHECK(rig.GameUntouched());
  CHECK(rig.OtherUntouched());
  CHECK(g_lines.empty());
}

// An empty message on an open gate: the game keeps its page. The decline is said at Info once; each repeat is a Debug
// page_unchanged record.
TEST(AnEmptyMessageOnAnOpenGateIsSaidOnceAsNoMessage) {
  Capture capture;
  FreshRefusalState();
  Rig rig(5, 0x81);
  rig.data[0x20] = 0;  // the message is empty
  g_originalCalls = 0;
  OnJoin(&FakeJoin, rig.Self(), rig.join.data(), nullptr);
  OnFailure(&FakeFailure, rig.Self(), rig.failure.data());
  CHECK_EQ(g_originalCalls, 2);
  CHECK(rig.GameUntouched());
  CHECK_EQ(Count({"\"status\":\"message_not_shown\""}), 1);
  const Line* said = Find({"\"status\":\"message_not_shown\""});
  if (said != nullptr) {
    CHECK(said->level == sentinel::LogLevel::kInfo);
    CHECK(Has(said->text, "\"event\":\"lobby_full\""));
    CHECK(Has(said->text, "\"code\":8"));
    CHECK(Has(said->text, "\"title\":\"lobby full\""));
    CHECK(Has(said->text, "\"reason\":\"no_message\""));
    CHECK(Has(said->text, "\"msg\":\"the game shows its fixed literal for this code instead\""));
  }
  OnFailure(&FakeFailure, rig.Self(), rig.failure.data());  // the repeat is a Debug page_unchanged record
  CHECK_EQ(g_originalCalls, 3);
  CHECK_EQ(CountAt(sentinel::LogLevel::kInfo, {"\"status\":\"message_not_shown\""}), 1);
  CHECK_EQ(CountAt(sentinel::LogLevel::kDebug, {"\"status\":\"page_unchanged\"", "\"reason\":\"no_message\""}), 1);
  CHECK(Find({"\"status\":\"message_shown\""}) == nullptr);
}

// No game object: the decline names it, whatever the message says, and is said at Info once.
TEST(ANoGameBaseIsSaidOnceAsNoGameBaseEvenWithAMessage) {
  Capture capture;
  FreshRefusalState();
  Rig rig(5, 0xa1);
  std::uint8_t* noGame = nullptr;
  std::memcpy(rig.client.data() + 0x8, &noGame, sizeof noGame);  // +8 holds no game object
  g_originalCalls = 0;
  OnFailure(&FakeFailure, rig.Self(), rig.failure.data());
  CHECK_EQ(g_originalCalls, 1);  // the game's own callback still ran
  CHECK_EQ(Count({"\"status\":\"message_not_shown\"", "\"reason\":\"no_game_base\""}), 1);
  CHECK_EQ(Count({"\"status\":\"message_not_shown\"", "\"reason\":\"no_message\""}), 0);
  OnFailure(&FakeFailure, rig.Self(), rig.failure.data());  // the repeat is a Debug page_unchanged record
  CHECK_EQ(g_originalCalls, 2);
  CHECK_EQ(CountAt(sentinel::LogLevel::kInfo, {"\"status\":\"message_not_shown\""}), 1);
  CHECK_EQ(CountAt(sentinel::LogLevel::kDebug, {"\"status\":\"page_unchanged\"", "\"reason\":\"no_game_base\""}), 1);
  CHECK(rig.OtherUntouched());
}

// No lobby client: the status word is not read, so refusal_dropped leaves game_status out rather than reporting 0.
TEST(ARefusalWithNoLobbyClientLeavesGameStatusOutOfTheDroppedRecord) {
  Capture capture;
  FreshRefusalState();
  Rig rig(5, 0x71);
  g_originalCalls = 0;
  OnFailure(&FakeFailure, nullptr, rig.failure.data());
  CHECK_EQ(g_originalCalls, 1);  // the game's own callback still ran
  CHECK_EQ(CountAt(sentinel::LogLevel::kInfo, {"\"status\":\"refusal_dropped\"", "\"reason\":\"status_gate_closed\""}), 1);
  CHECK_EQ(CountAt(sentinel::LogLevel::kInfo, {"\"status\":\"refusal_dropped\"", "\"game_status\""}), 0);
}

// Eleven repeats of one kind in one window: ten are Debug records and the eleventh is counted. The other kind has its own
// budget, so its repeat is written inside the same window. In the next window the first record is the counted summary.
TEST(ElevenRepeatsInOneWindowWriteTenAndTheNextWindowSaysOneWasCounted) {
  Capture capture;
  FreshRefusalState();
  Rig first(0, 0x31);
  OnFailure(&FakeFailure, first.Self(), first.failure.data());  // the first in the process: Info
  for (int i = 0; i < 11; ++i) {
    Rig repeat(0, 0x31);
    OnFailure(&FakeFailure, repeat.Self(), repeat.failure.data());
  }
  CHECK_EQ(CountAt(sentinel::LogLevel::kInfo, {"\"status\":\"refusal_dropped\""}), 1);
  CHECK_EQ(CountAt(sentinel::LogLevel::kDebug, {"\"status\":\"refusal_dropped\""}), 10);
  CHECK_EQ(CountAt(sentinel::LogLevel::kDebug, {"\"status\":\"repeats_suppressed\""}), 0);

  Rig uncountedFirst(5, 0x32);
  g_haveLastJoin = false;
  OnFailure(&FakeFailure, uncountedFirst.Self(), uncountedFirst.failure.data());  // Info
  OnFailure(&FakeFailure, uncountedFirst.Self(), uncountedFirst.failure.data());  // its repeat, in the same window
  CHECK_EQ(CountAt(sentinel::LogLevel::kDebug, {"\"status\":\"refusal_uncounted\""}), 1);

  g_lines.clear();
  g_fakeNowMs = RepeatLimiter::kWindowMs;
  Rig next(0, 0x31);
  OnFailure(&FakeFailure, next.Self(), next.failure.data());
  CHECK_EQ(g_lines.size(), 2u);
  if (g_lines.size() == 2) {
    CHECK(g_lines[0].level == sentinel::LogLevel::kDebug);
    CHECK(Has(g_lines[0].text, "\"status\":\"repeats_suppressed\""));
    CHECK(Has(g_lines[0].text, "\"record\":\"refusal_dropped\""));
    CHECK(Has(g_lines[0].text, "\"count\":1,"));
    CHECK(Has(g_lines[0].text, "\"window_ms\":10000"));
    CHECK(g_lines[1].level == sentinel::LogLevel::kDebug);
    CHECK(Has(g_lines[1].text, "\"status\":\"refusal_dropped\""));
  }
}

// The window lasts kWindowMs and no longer: a repeat one millisecond short of it is still counted, and one at kWindowMs opens
// the next window and says how many the old one did not write.
TEST(TheRepeatWindowLastsTenSecondsAndNoLonger) {
  Capture capture;
  FreshRefusalState();
  Rig first(0, 0x41);
  OnFailure(&FakeFailure, first.Self(), first.failure.data());  // the first in the process: Info
  for (int i = 0; i < 10; ++i) {
    Rig repeat(0, 0x41);
    OnFailure(&FakeFailure, repeat.Self(), repeat.failure.data());
  }
  CHECK_EQ(CountAt(sentinel::LogLevel::kDebug, {"\"status\":\"refusal_dropped\""}), 10);

  g_fakeNowMs = RepeatLimiter::kWindowMs - 1;
  Rig inside(0, 0x41);
  OnFailure(&FakeFailure, inside.Self(), inside.failure.data());
  CHECK_EQ(CountAt(sentinel::LogLevel::kDebug, {"\"status\":\"refusal_dropped\""}), 10);
  CHECK_EQ(CountAt(sentinel::LogLevel::kDebug, {"\"status\":\"repeats_suppressed\""}), 0);

  g_fakeNowMs = RepeatLimiter::kWindowMs;
  Rig after(0, 0x41);
  OnFailure(&FakeFailure, after.Self(), after.failure.data());
  CHECK_EQ(CountAt(sentinel::LogLevel::kDebug, {"\"status\":\"refusal_dropped\""}), 11);
  CHECK_EQ(CountAt(sentinel::LogLevel::kDebug, {"\"status\":\"repeats_suppressed\"", "\"count\":1,"}), 1);
}

// The counted repeats of a window come before the next refusal record of any kind: here a first uncounted refusal.
TEST(TheCountedRepeatsComeBeforeTheNextRecordOfAnyKind) {
  Capture capture;
  FreshRefusalState();
  Rig first(0, 0x51);
  OnFailure(&FakeFailure, first.Self(), first.failure.data());
  for (int i = 0; i < 11; ++i) {
    Rig repeat(0, 0x51);
    OnFailure(&FakeFailure, repeat.Self(), repeat.failure.data());
  }
  g_lines.clear();
  g_fakeNowMs = RepeatLimiter::kWindowMs;
  g_haveLastJoin = false;
  Rig uncounted(5, 0x52);
  OnFailure(&FakeFailure, uncounted.Self(), uncounted.failure.data());
  CHECK(g_lines.size() >= 2);
  if (g_lines.size() >= 2) {
    CHECK(Has(g_lines[0].text, "\"status\":\"repeats_suppressed\""));
    CHECK(Has(g_lines[0].text, "\"record\":\"refusal_dropped\""));
    CHECK(Has(g_lines[1].text, "\"status\":\"refusal_uncounted\""));
    CHECK(g_lines[1].level == sentinel::LogLevel::kInfo);
  }
}

// The decline's repeats are bounded the same way: ten Debug page_unchanged records, the eleventh counted, and the next window's
// first decline record is the counted summary for page_unchanged.
TEST(TheDeclineRepeatsAreBoundedToTenPerWindowToo) {
  Capture capture;
  FreshRefusalState();
  g_haveLastJoin = false;
  Rig rig(5, 0xb1);
  std::uint8_t* noGame = nullptr;
  std::memcpy(rig.client.data() + 0x8, &noGame, sizeof noGame);  // +8 holds no game object
  OnFailure(&FakeFailure, rig.Self(), rig.failure.data());       // the first decline: Info
  for (int i = 0; i < 11; ++i) {
    OnFailure(&FakeFailure, rig.Self(), rig.failure.data());
  }
  CHECK_EQ(CountAt(sentinel::LogLevel::kInfo, {"\"status\":\"message_not_shown\""}), 1);
  CHECK_EQ(CountAt(sentinel::LogLevel::kDebug, {"\"status\":\"page_unchanged\""}), 10);
  g_fakeNowMs = RepeatLimiter::kWindowMs;
  OnFailure(&FakeFailure, rig.Self(), rig.failure.data());
  CHECK_EQ(CountAt(sentinel::LogLevel::kDebug,
                   {"\"status\":\"repeats_suppressed\"", "\"record\":\"page_unchanged\"", "\"count\":1,"}),
           1);
  CHECK_EQ(CountAt(sentinel::LogLevel::kDebug, {"\"status\":\"page_unchanged\""}), 11);
}

// The uncounted refusal (no join recorded) has its own budget, apart from the dropped kind's: ten Debug records in one window,
// the eleventh counted, and the next window's first record is the counted summary for refusal_uncounted.
TEST(TheUncountedRepeatsAreBoundedToTenPerWindowToo) {
  Capture capture;
  FreshRefusalState();
  g_haveLastJoin = false;
  Rig rig(5, 0x61);  // inside the gate with no join recorded: refusal_uncounted
  OnFailure(&FakeFailure, rig.Self(), rig.failure.data());  // the first in the process: Info
  for (int i = 0; i < 11; ++i) {
    OnFailure(&FakeFailure, rig.Self(), rig.failure.data());
  }
  CHECK_EQ(CountAt(sentinel::LogLevel::kInfo, {"\"status\":\"refusal_uncounted\""}), 1);
  CHECK_EQ(CountAt(sentinel::LogLevel::kDebug, {"\"status\":\"refusal_uncounted\""}), 10);
  CHECK_EQ(CountAt(sentinel::LogLevel::kDebug, {"\"status\":\"repeats_suppressed\""}), 0);

  g_lines.clear();
  g_fakeNowMs = RepeatLimiter::kWindowMs;
  OnFailure(&FakeFailure, rig.Self(), rig.failure.data());
  CHECK(g_lines.size() >= 2);
  if (g_lines.size() >= 2) {
    CHECK(g_lines[0].level == sentinel::LogLevel::kDebug);
    CHECK(Has(g_lines[0].text, "\"status\":\"repeats_suppressed\""));
    CHECK(Has(g_lines[0].text, "\"record\":\"refusal_uncounted\""));
    CHECK(Has(g_lines[0].text, "\"count\":1,"));
    CHECK(g_lines[1].level == sentinel::LogLevel::kDebug);
    CHECK(Has(g_lines[1].text, "\"status\":\"refusal_uncounted\""));
  }
}

}  // namespace

int main(int argc, char** argv) { return mini_test::RunAll(argc, argv); }
