<!-- moved from ADR 0027, lines 120-157 (Q3): API code sketch with field-constructor signatures; looked up when implementing -->
```cpp
namespace nevr_log {

enum class Level : std::uint8_t { Debug, Info, Warning, Error };

// One entry per row of the "Subsystem Tags" table of docs/standards/logging.md; TagName(Tag::Ws) is "NEVR.WS".
enum class Tag : std::uint8_t { Ws, GameServer, Patch, Headless, Module, Plugin, Telemetry, Xpid, Config, Crash, Auth /* ... */ };

// A string literal: snake_case ASCII, at most 48 bytes. A std::string or a const char* does not convert; the source
// check (Tests, 4) makes sure the array is a literal, so text known only at run time is never an event or a msg.
class Event {
 public:
  template <std::size_t N> constexpr Event(const char (&name)[N]) noexcept : name_(name) {}
  const char* name() const noexcept { return name_; }
 private:
  const char* name_;
};
class Msg;    // the same shape: a literal sentence, or none

class Field;  // a literal key, a kind and a value; a string is copied into the record before Log() returns
template <std::size_t N> Field Str(const char (&key)[N], std::string_view value) noexcept;     // string, UTF-8 checked
template <std::size_t N> Field Int(const char (&key)[N], std::int64_t value) noexcept;         // number
template <std::size_t N> Field UInt(const char (&key)[N], std::uint64_t value) noexcept;       // number: a size, a count
template <std::size_t N> Field Bool(const char (&key)[N], bool value) noexcept;                // true or false
template <std::size_t N> Field Num(const char (&key)[N], double value) noexcept;               // number; NaN, infinities as strings
template <std::size_t N> Field Hex(const char (&key)[N], std::uint64_t value) noexcept;        // "0x..": an image address, a hash
template <std::size_t N> Field Id(const char (&key)[N], std::uint64_t value) noexcept;         // decimal string: an account, a session
template <std::size_t N> Field HexBytes(const char (&key)[N], const std::uint8_t* bytes, std::size_t count) noexcept;  // "4883ec28"
template <std::size_t N> Field Len(const char (&key)[N], std::string_view text) noexcept;      // <key>_bytes: the size, never the text
template <std::size_t N> Field Fp(const char (&key)[N], std::string_view secret) noexcept;     // <key>_fp: 8 hex digits, salted by run
template <std::size_t N, typename T> Field Bool(const char (&key)[N], const T* pointer) = delete;  // a pointer is not a flag

bool Enabled(Level level) noexcept;  // one relaxed atomic load
}  // namespace nevr_log

void Log(nevr_log::Level level, nevr_log::Tag tag, nevr_log::Event event,
         std::initializer_list<nevr_log::Field> fields = {}, nevr_log::Msg msg = {}) noexcept;
```
