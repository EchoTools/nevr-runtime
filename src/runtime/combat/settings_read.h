#pragma once

// The combat settings' values, read from config.yaml's `combat.settings.<section>.<key>`, then from the values the EchoCombat
// release ships (shipped_settings.h), then from the caller's literal. The keys and the shipped values are the release's; the
// reads, the source line and the counts are the runtime's.
//
// A shipped value is decided once and kept, so the pointer a caller gets stays valid. Each key's source is one Debug line, the
// first time the key is read; the counts are logged once at Info by combat.cpp (log-rules Rule 11).

#include <windows.h>

#include <cstdint>

namespace nevr_combat::settings_read {

/// The key's value from config.yaml, else the shipped value, else nullptr (the caller's literal wins).
const char* Text(const char* section, const char* key);

/// The key as an integer: the leading digits, as GetPrivateProfileInt read them; `fallback` when absent or not a number.
int Int(const char* section, const char* key, int fallback);

/// The key as text into `out`; the number of bytes written without the terminator, as GetPrivateProfileString answered.
DWORD String(const char* section, const char* key, const char* fallback, char* out, DWORD size);

/// How many keys read so far came from config.yaml, from the shipped values, and from the code's own literal; each key counted
/// once, the first time it is read.
struct SourceCounts {
  int config = 0;
  int shipped = 0;
  int code = 0;
};
SourceCounts Sources();

}  // namespace nevr_combat::settings_read
