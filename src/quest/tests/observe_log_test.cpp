// Host test for the observe build's log helpers (#2875, seam B0; quest/sentinel/observe_log.h). What it pins:
//   RateCap      the first `lines` of a window are written, the rest are counted, the window ends exactly at windowMs, the count of
//                an ended window comes back with the line that closes it (once, and per window), a backwards clock closes the
//                window, and a poller's Flush returns the count only after the window has ended.
//   ChangeFilter a float is logged on its first value, not for a difference of exactly epsilon, when it differs by more than
//                epsilon from the last LOGGED value (so a slow drift is seen), and a non-finite value is a change when it appears
//                or vanishes.
//   Line/Start   the JSON object carries each field with its own type; a line dumps to one line of UTF-8 that parses back; the
//                start line names its event, variant, identity and caps; invalid UTF-8 still parses.
//
// Built and run by `just test-quest-hooks`, with exceptions (the JSON parse), like build_log_test.cpp. Plain main and QCHECK, as the
// other Quest host tests (quest/tests/test_check.h). Each case prints PASS or FAIL with its name; a case that throws is a FAIL with
// the exception's text. Every number other than 0 and 1 is a named constant (AGENTS.md "No magic numbers").

#include "quest/sentinel/observe_log.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <limits>
#include <string>

#include <nlohmann/json.hpp>

#include "quest/tests/test_check.h"

namespace {

namespace ol = nevr_quest::observe_log;
using Json = nlohmann::json;

constexpr unsigned kLines = 3;
constexpr std::uint64_t kWindowMs = 100;
constexpr std::uint64_t kStartMs = 1000;
constexpr std::uint64_t kOne = 1;
constexpr std::uint64_t kCountedInWindow = 4;
constexpr std::uint64_t kCountedBeforeRoll = 2;
constexpr std::int64_t kNegativeLines = -3;
constexpr unsigned char kNotUtf8 = 0xFF;
constexpr char kUtf8Lead = static_cast<char>(0xC3);  // U+00E9 (e with acute) as two UTF-8 bytes
constexpr char kUtf8Tail = static_cast<char>(0xA9);
constexpr std::size_t kLineKeys = 7;  // "event" and the six fields of ALineHoldsEachFieldWithItsJsonType

constexpr double kEpsilon = 0.25;
constexpr double kBase = 1.0;
constexpr double kBasePlusEpsilon = 1.25;    // exactly epsilon above kBase: not a change
constexpr double kBasePlusMore = 1.5;        // more than epsilon above kBase: a change
constexpr double kBasePlusMoreStill = 1.75;  // exactly epsilon above kBasePlusMore: not a change
constexpr double kBaseDouble = 2.0;          // more than epsilon above kBasePlusMore: a change
constexpr double kDriftStep = 1.125;         // within epsilon of kBase: not a change
constexpr double kDriftPast = 1.3125;        // more than epsilon above kBase, though each step was small: a change

using Verdict = ol::RateCap::Verdict;

bool Is(const Verdict& verdict, bool write, std::uint64_t suppressed) {
  return verdict.write == write && verdict.suppressed == suppressed;
}

// --- RateCap ---------------------------------------------------------------------------------------------------------------------

void TheFirstLinesOfAWindowAreWritten() {
  ol::RateCap cap(kLines, kWindowMs);
  for (unsigned i = 0; i < kLines; ++i) {
    QCHECK(Is(cap.Admit(kStartMs), true, 0));
  }
}

void LinesPastTheBudgetAreCountedNotWritten() {
  ol::RateCap cap(kLines, kWindowMs);
  for (unsigned i = 0; i < kLines; ++i) cap.Admit(kStartMs);
  QCHECK(Is(cap.Admit(kStartMs), false, 0));
  QCHECK(Is(cap.Admit(kStartMs), false, 0));
}

void TheCountOfAWindowComesWithTheLineThatEndsIt() {
  ol::RateCap cap(kLines, kWindowMs);
  for (unsigned i = 0; i < kLines; ++i) cap.Admit(kStartMs);
  for (std::uint64_t i = 0; i < kCountedInWindow; ++i) QCHECK(Is(cap.Admit(kStartMs), false, 0));
  QCHECK(Is(cap.Admit(kStartMs + kWindowMs), true, kCountedInWindow));
}

void TheCountIsReportedOnceAndTheNewWindowAdmitsItsBudgetAgain() {
  ol::RateCap cap(kLines, kWindowMs);
  for (unsigned i = 0; i < kLines; ++i) cap.Admit(kStartMs);
  cap.Admit(kStartMs);
  QCHECK(Is(cap.Admit(kStartMs + kWindowMs), true, 1));
  QCHECK(Is(cap.Admit(kStartMs + kWindowMs), true, 0));
  QCHECK(Is(cap.Admit(kStartMs + kWindowMs), true, 0));
  QCHECK(Is(cap.Admit(kStartMs + kWindowMs), false, 0));
}

// Two windows in a row each report their own count: a count that is not reset when a window closes would report the first one again.
void TwoWindowsInARowEachReportTheirOwnCount() {
  ol::RateCap cap(1, kWindowMs);
  QCHECK(Is(cap.Admit(kStartMs), true, 0));
  QCHECK(Is(cap.Admit(kStartMs + kOne), false, 0));
  QCHECK(Is(cap.Admit(kStartMs + kWindowMs), true, 1));
  QCHECK(Is(cap.Admit(kStartMs + kWindowMs + kOne), false, 0));
  QCHECK(Is(cap.Admit(kStartMs + kWindowMs + kOne + kWindowMs), true, 1));
}

// Exhaustive over the window boundary: a line one millisecond before the window ends is still in the window, the line at its end
// closes it. Each offset is a fresh cap, so no earlier line can explain the verdict.
void TheWindowEndsExactlyAtWindowMs() {
  const std::uint64_t offsets[] = {kWindowMs - kOne - kOne, kWindowMs - kOne, kWindowMs, kWindowMs + kOne};
  for (std::uint64_t offset : offsets) {
    ol::RateCap cap(1, kWindowMs);
    QCHECK(Is(cap.Admit(kStartMs), true, 0));
    const bool ended = offset >= kWindowMs;
    const Verdict second = cap.Admit(kStartMs + offset);
    QCHECK(second.write == ended);
    QCHECK(second.suppressed == 0);
  }
}

void TheCountAtTheBoundaryIsWhatTheEndedWindowDidNotWrite() {
  ol::RateCap cap(1, kWindowMs);
  QCHECK(Is(cap.Admit(kStartMs), true, 0));
  QCHECK(Is(cap.Admit(kStartMs + kOne), false, 0));
  QCHECK(Is(cap.Admit(kStartMs + kWindowMs - kOne), false, 0));
  QCHECK(Is(cap.Admit(kStartMs + kWindowMs), true, kCountedBeforeRoll));
}

void AClockThatGoesBackwardsClosesTheWindow() {
  ol::RateCap cap(1, kWindowMs);
  QCHECK(Is(cap.Admit(kStartMs), true, 0));
  QCHECK(Is(cap.Admit(kStartMs - kOne), true, 0));
}

void FlushReturnsTheCountOnlyAfterTheWindowEnds() {
  ol::RateCap cap(1, kWindowMs);
  cap.Admit(kStartMs);
  cap.Admit(kStartMs + kOne);
  QCHECK(cap.Flush(kStartMs + kWindowMs - kOne) == 0);
  QCHECK(cap.Flush(kStartMs + kWindowMs) == 1);
  QCHECK(cap.Flush(kStartMs + kWindowMs) == 0);
}

// --- ChangeFilter ----------------------------------------------------------------------------------------------------------------

void TheFirstValueIsLogged() {
  ol::ChangeFilter filter(kEpsilon);
  QCHECK(!filter.HasValue());
  QCHECK(filter.Changed(kBase));
  QCHECK(filter.HasValue());
  QCHECK(filter.Last() == kBase);
}

void ADifferenceOfExactlyEpsilonIsNotAChange() {
  ol::ChangeFilter filter(kEpsilon);
  QCHECK(filter.Changed(kBase));
  QCHECK(!filter.Changed(kBasePlusEpsilon));
  QCHECK(filter.Last() == kBase);
}

void ADifferenceMoreThanEpsilonIsAChangeAndBecomesTheLastLoggedValue() {
  ol::ChangeFilter filter(kEpsilon);
  QCHECK(filter.Changed(kBase));
  QCHECK(filter.Changed(kBasePlusMore));
  QCHECK(!filter.Changed(kBasePlusMoreStill));
  QCHECK(filter.Changed(kBaseDouble));
  QCHECK(filter.Last() == kBaseDouble);
}

// Each step is within epsilon of the last one, but the second step is measured from the last LOGGED value (kBase), not from the last
// value seen: the drift is logged when it passes epsilon from kBase.
void SlowDriftIsMeasuredFromTheLastLoggedValue() {
  ol::ChangeFilter filter(kEpsilon);
  QCHECK(filter.Changed(kBase));
  QCHECK(!filter.Changed(kDriftStep));
  QCHECK(!filter.Changed(kBasePlusEpsilon));
  QCHECK(filter.Changed(kDriftPast));
}

void NonFiniteValuesAreChangesWhenTheyAppearOrVanish() {
  constexpr double kNan = std::numeric_limits<double>::quiet_NaN();
  constexpr double kInfinity = std::numeric_limits<double>::infinity();
  ol::ChangeFilter filter(kEpsilon);
  QCHECK(filter.Changed(kBase));
  QCHECK(filter.Changed(kNan));
  QCHECK(!filter.Changed(kNan));
  QCHECK(!filter.Changed(kInfinity));
  QCHECK(filter.Changed(kBaseDouble));
  // Two non-finite values of different sign are both non-finite: not a change, from a finite start as well.
  ol::ChangeFilter toInfinity(kEpsilon);
  QCHECK(toInfinity.Changed(kBase));
  QCHECK(toInfinity.Changed(kInfinity));
  QCHECK(!toInfinity.Changed(-kInfinity));
}

// --- Line, StartLine, Dump -------------------------------------------------------------------------------------------------------

void ALineHoldsEachFieldWithItsJsonType() {
  constexpr std::uint64_t kCount = kLines;
  const Json line = ol::Line<Json>(
      "observe_hand", {ol::Text("hand", "left"), ol::Int("delta", kNegativeLines), ol::Uint("count", kCount), ol::Real("x", kEpsilon),
                       ol::Flag("held", true), ol::Text("unset", "")});
  QCHECK(line.at("event") == "observe_hand");
  QCHECK(line.at("hand") == "left");
  QCHECK(line.at("delta").is_number_integer() && line.at("delta").get<std::int64_t>() == kNegativeLines);
  QCHECK(line.at("count").is_number_unsigned() && line.at("count").get<std::uint64_t>() == kCount);
  QCHECK(line.at("x").is_number_float() && line.at("x").get<double>() == kEpsilon);
  QCHECK(line.at("held") == true);
  QCHECK(line.at("unset") == "");
  QCHECK(line.size() == kLineKeys);
}

void ALineDumpsToOneLineThatParsesBack() {
  const Json line = ol::Line<Json>("observe_hand", {ol::Text("note", "a \"quoted\" value"), ol::Uint("count", kLines)});
  const std::string text = ol::Dump(line);
  QCHECK(text.find('\n') == std::string::npos);
  const Json parsed = Json::parse(text, nullptr, false);
  QCHECK(!parsed.is_discarded());
  QCHECK(parsed == line);
}

void TheStartLineNamesItsEventVariantIdentityAndCaps() {
  Json caps = Json::object();
  caps["hands"] = kLines;
  const Json line = ol::StartLine<Json>("observe", "NEVR-BUILD 1.0.0 0123456789abcdef", caps);
  QCHECK(line.at("event") == "observe_start");
  QCHECK(line.at("variant") == "observe");
  QCHECK(line.at("identity") == "NEVR-BUILD 1.0.0 0123456789abcdef");
  QCHECK(line.at("caps").at("hands") == kLines);
  const Json parsed = Json::parse(ol::Dump(line), nullptr, false);
  QCHECK(!parsed.is_discarded());
  QCHECK(parsed == line);
}

// A valid UTF-8 text is written as its own bytes, not escaped: the dump of the accented letter holds those two bytes and no \u escape.
void AValidUtf8TextIsWrittenAsItsOwnBytes() {
  const std::string accented{kUtf8Lead, kUtf8Tail};
  const Json line = ol::Line<Json>("observe_hand", {ol::Text("name", accented.c_str())});
  const std::string text = ol::Dump(line);
  QCHECK(text.find(accented) != std::string::npos);
  QCHECK(text.find("\\u") == std::string::npos);
}

void InvalidUtf8StillDumpsToAParsingLine() {
  const char bad[] = {static_cast<char>(kNotUtf8), '\0'};
  const Json line = ol::Line<Json>("observe_hand", {ol::Text("raw", bad)});
  std::string text;
  try {
    text = ol::Dump(line);
  } catch (const nlohmann::json::exception&) {
    QCHECK(false);  // Dump threw: the replacement handler is missing, so the line is not written at all
    return;
  }
  const Json parsed = Json::parse(text, nullptr, false);
  QCHECK(!parsed.is_discarded());
  QCHECK(parsed.at("event") == "observe_hand");
}

// Runs one case and prints its name: PASS when it adds no failure, FAIL otherwise. A case that throws is a FAIL with its text.
void RunCase(const char* name, void (*check)()) {
  const int before = quest_test::Failures();
  try {
    check();
  } catch (const std::exception& error) {
    QCHECK(false);  // the case threw: its text is printed next
    std::fprintf(stderr, "%s: threw %s\n", name, error.what());
  }
  std::printf("%s %s\n", quest_test::Failures() == before ? "PASS" : "FAIL", name);
}

#define OBSERVE_CASE(check) RunCase(#check, check)

}  // namespace

int main() {
  OBSERVE_CASE(TheFirstLinesOfAWindowAreWritten);
  OBSERVE_CASE(LinesPastTheBudgetAreCountedNotWritten);
  OBSERVE_CASE(TheCountOfAWindowComesWithTheLineThatEndsIt);
  OBSERVE_CASE(TheCountIsReportedOnceAndTheNewWindowAdmitsItsBudgetAgain);
  OBSERVE_CASE(TwoWindowsInARowEachReportTheirOwnCount);
  OBSERVE_CASE(TheWindowEndsExactlyAtWindowMs);
  OBSERVE_CASE(TheCountAtTheBoundaryIsWhatTheEndedWindowDidNotWrite);
  OBSERVE_CASE(AClockThatGoesBackwardsClosesTheWindow);
  OBSERVE_CASE(FlushReturnsTheCountOnlyAfterTheWindowEnds);
  OBSERVE_CASE(TheFirstValueIsLogged);
  OBSERVE_CASE(ADifferenceOfExactlyEpsilonIsNotAChange);
  OBSERVE_CASE(ADifferenceMoreThanEpsilonIsAChangeAndBecomesTheLastLoggedValue);
  OBSERVE_CASE(SlowDriftIsMeasuredFromTheLastLoggedValue);
  OBSERVE_CASE(NonFiniteValuesAreChangesWhenTheyAppearOrVanish);
  OBSERVE_CASE(ALineHoldsEachFieldWithItsJsonType);
  OBSERVE_CASE(ALineDumpsToOneLineThatParsesBack);
  OBSERVE_CASE(TheStartLineNamesItsEventVariantIdentityAndCaps);
  OBSERVE_CASE(AValidUtf8TextIsWrittenAsItsOwnBytes);
  OBSERVE_CASE(InvalidUtf8StillDumpsToAParsingLine);
  if (quest_test::Failures() != 0) {
    std::fprintf(stderr, "observe_log_test: %d check(s) failed\n", quest_test::Failures());
    return 1;
  }
  std::puts("observe_log_test: all checks passed");
  return 0;
}
