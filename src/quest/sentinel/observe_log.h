/* The observe build's log helpers (#2875, seam B0): the per-window line budget (RateCap), the float change filter (ChangeFilter)
 * and the JSON line builder (Line, StartLine, Dump) that the observe records are written with. Seams B1 (observe_input_hook) and
 * B2 (observe_weapon_hook) use these; nothing here installs a hook, reads game memory or writes a line by itself.
 *
 * Documented practice this follows.
 *   - ADR 0038 (hot-path rule): a hooked function that runs at least once a frame logs nothing on its call path; it stores into
 *     atomics and a poller thread decides what to write, through RateCap and ChangeFilter. callback_thunk.h rule 1 says the same
 *     for the handler's own thread.
 *   - docs/standards/logging.md Rule 1 (a record names its event and its outcome) and Rule 13 (INFO is a summary): the caller
 *     chooses the event name and the fields; the budget keeps a per-event line rate bounded and counts what it does not write.
 *   - AGENTS.md "No hand-built serialization": every line is a JSON value built field by field and dumped once. No string is
 *     joined into JSON.
 *   - RateCap has the window shape of RepeatLimiter (quest/social/lobby_full_layout.h) and RecordLimiter
 *     (runtime/compat/lobby_frame.h), with one kind per instance. Those two keep their enums and their tests. This is another
 *     instance of the shape, not a replacement.
 *
 * Why the JSON part is a template and not a function. The sentinel's hook translation units are built with -fno-exceptions
 * (src/quest/sentinel/CMakeLists.txt, and the NOEXC flag of the host tests), and nlohmann::json throws. So this header names no
 * nlohmann type and includes none. Line and StartLine take the JSON type as a parameter; a translation unit built with exceptions
 * instantiates them with nlohmann::json (texture_menu.h is the precedent: the NOEXC hook reaches nlohmann-using code only through a
 * seam).
 *
 * RateCap and ChangeFilter allocate nothing, take no lock and read no clock: the caller passes the time in milliseconds, and each
 * object belongs to one thread (the poller's). The line builders allocate (strings, the JSON object) and are for the poller thread only,
 * never for a hooked function's own call path. A Field built from a null `text` or a null `key` is not a value: no function here tests
 * for one, the caller passes literals.
 */
#pragma once

#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <string>

namespace nevr_quest::observe_log {

// The lines a window admits, and the window's length. Each call site passes its own budget; nothing here picks one.
//
// A window opens at the first line after the previous window ended. The first `lines` lines of a window are written, the rest are
// counted. A window has ended once `windowMs` has passed since it opened (nowMs - start >= windowMs). The line that finds the window
// ended closes it, and its Verdict carries what the window did not write, so the caller can log that count before its own line. A clock
// that goes backwards (nowMs < start) makes the difference wrap, so the window reads as ended and closes: no window is stuck.
class RateCap {
 public:
  struct Verdict {
    bool write = false;            // this line is written
    std::uint64_t suppressed = 0;  // lines the window that ended before this call did not write; 0 when none ended
  };

  constexpr RateCap(unsigned lines, std::uint64_t windowMs) noexcept : lines_(lines), windowMs_(windowMs) {}

  // A line at nowMs: the window that ended is closed first (its count comes back in the verdict), then this line is written or counted.
  Verdict Admit(std::uint64_t nowMs) noexcept {
    Verdict verdict;
    verdict.suppressed = Flush(nowMs);
    if (!open_) {
      open_ = true;
      start_ = nowMs;
    }
    if (written_ < lines_) {
      ++written_;
      verdict.write = true;
    } else {
      ++suppressed_;
    }
    return verdict;
  }

  // Closes the window if it has ended by nowMs and returns what it did not write (0 while it is open, or when none is open).
  // For a caller that has no line to send with the count: a poller calls this when its own tick comes.
  std::uint64_t Flush(std::uint64_t nowMs) noexcept {
    if (!open_ || nowMs - start_ < windowMs_) return 0;
    const std::uint64_t suppressed = suppressed_;
    open_ = false;
    start_ = 0;
    written_ = 0;
    suppressed_ = 0;
    return suppressed;
  }

 private:
  unsigned lines_;
  std::uint64_t windowMs_;
  bool open_ = false;
  std::uint64_t start_ = 0;
  unsigned written_ = 0;
  std::uint64_t suppressed_ = 0;
};

// A float is logged when it differs from the last value that was logged by more than `epsilon`; a difference of exactly epsilon is
// not a change. The first value is always logged. The last logged value is the basis of the comparison, so a slow drift is logged once
// it has moved more than epsilon from that value, not once per step. A non-finite value (NaN, infinity) is a change exactly when it
// is non-finite and the last logged value was finite, or the reverse: NaN compares unequal to everything, so it is never measured by
// distance.
class ChangeFilter {
 public:
  constexpr explicit ChangeFilter(double epsilon) noexcept : epsilon_(epsilon) {}

  // True when `value` is logged; it then becomes the last logged value. False leaves the last logged value as it was.
  bool Changed(double value) noexcept {
    bool changed = !has_;
    if (has_) {
      const bool finite = std::isfinite(value);
      if (finite != std::isfinite(last_)) {
        changed = true;
      } else if (finite) {
        changed = std::fabs(value - last_) > epsilon_;
      }
    }
    if (changed) {
      has_ = true;
      last_ = value;
    }
    return changed;
  }

  bool HasValue() const noexcept { return has_; }
  double Last() const noexcept { return last_; }

 private:
  double epsilon_;
  bool has_ = false;
  double last_ = 0.0;
};

// One typed field of a line. The JSON type of the value is the one the constructor below names: Int (a signed integer), Uint (an
// unsigned integer), Real (a double), Flag (true or false), Text (a string). Every key and string argument in this header is a C string
// the caller holds for the call (a literal in practice); a null pointer is not a value here, so no branch tests for one.
struct Field {
  enum class Kind : std::uint8_t { kInt, kUint, kReal, kFlag, kText };
  const char* key;
  Kind kind;
  std::int64_t integer;
  std::uint64_t unsignedValue;
  double real;
  bool flag;
  const char* text;
};

constexpr Field Int(const char* key, std::int64_t value) noexcept {
  return Field{key, Field::Kind::kInt, value, 0, 0.0, false, nullptr};
}
constexpr Field Uint(const char* key, std::uint64_t value) noexcept {
  return Field{key, Field::Kind::kUint, 0, value, 0.0, false, nullptr};
}
constexpr Field Real(const char* key, double value) noexcept {
  return Field{key, Field::Kind::kReal, 0, 0, value, false, nullptr};
}
constexpr Field Flag(const char* key, bool value) noexcept {
  return Field{key, Field::Kind::kFlag, 0, 0, 0.0, value, nullptr};
}
constexpr Field Text(const char* key, const char* value) noexcept {
  return Field{key, Field::Kind::kText, 0, 0, 0.0, false, value};
}

// The object of one line: "event" first, then each field in the order given. Json is nlohmann::json at every call site.
template <typename Json>
Json Line(const char* event, std::initializer_list<Field> fields) {
  Json line = Json::object();
  line["event"] = event;
  for (const Field& field : fields) {
    switch (field.kind) {
      case Field::Kind::kInt:
        line[field.key] = field.integer;
        break;
      case Field::Kind::kUint:
        line[field.key] = field.unsignedValue;
        break;
      case Field::Kind::kReal:
        line[field.key] = field.real;
        break;
      case Field::Kind::kFlag:
        line[field.key] = field.flag;
        break;
      case Field::Kind::kText:
        line[field.key] = field.text;
        break;
    }
  }
  return line;
}

// The first line of an observe build: {"event":"observe_start","variant":<word>,"identity":<NEVR-BUILD literal>,"caps":<object>}.
// `caps` is the caller's object of the capabilities it reads. B1 adds its own fields (source_offsets) to the same line.
template <typename Json>
Json StartLine(const char* variant, const char* identity, const Json& caps) {
  Json line = Json::object();
  line["event"] = "observe_start";
  line["variant"] = variant;
  line["identity"] = identity;
  line["caps"] = caps;
  return line;
}

// The text of a line: compact, on one line, with an invalid UTF-8 byte replaced rather than failing the dump (the same call
// sentinel_log.cpp makes), so every written line parses.
template <typename Json>
std::string Dump(const Json& line) {
  constexpr int kCompact = -1;  // nlohmann's indent argument: a negative one writes the compact form on one line
  constexpr char kIndentChar = ' ';  // unused in the compact form; the call needs it to reach the error handler argument
  return line.dump(kCompact, kIndentChar, false, Json::error_handler_t::replace);
}

}  // namespace nevr_quest::observe_log
