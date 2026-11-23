/* SYNTHESIS -- custom tool code, not from binary */
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>

#include "core/log_level.h"

/* The console sink's colour rule (the built-in filter, builtin_filter.cpp, EmitLine).
 *
 * The filter writes each line to stderr for whoever started the process. A line carries ANSI escapes only when the
 * `console_color` key allows colour AND stderr is a terminal: a stderr redirected to a file or a pipe (a harness's capture,
 * `2>&1 | tee`) gets the plain text, so a log read from it holds no ESC bytes. The main log file never carries them
 * (ADR 0027).
 *
 * Pure: the probe of the stream (GetFileType and GetConsoleMode on the stderr handle) is made by the caller, at filter
 * init and again when the headless console is made (RefreshConsoleColor), and passed in as a StderrProbe, so a test
 * drives every case without a console. */
namespace nevr_console_color {

/* GetFileType's results (winbase.h): the values of FILE_TYPE_UNKNOWN, FILE_TYPE_DISK, FILE_TYPE_CHAR, FILE_TYPE_PIPE. */
inline constexpr uint32_t kFileTypeUnknown = 0x0000;
inline constexpr uint32_t kFileTypeDisk = 0x0001;
inline constexpr uint32_t kFileTypeChar = 0x0002;
inline constexpr uint32_t kFileTypePipe = 0x0003;

/* What the probe read from the stderr handle: its file type, and whether GetConsoleMode accepted it (a character device that
 * is not a console, such as NUL, fails it). */
struct StderrProbe {
  uint32_t file_type;
  bool console_mode_ok;
};

enum class Reason {
  Terminal,           /* colour allowed: configured and stderr is a console */
  ConfigOff,          /* console_color is off */
  NotCharacterDevice, /* stderr is a file, a pipe or of unknown type */
  ConsoleModeFailed,  /* stderr is a character device but not a console */
};

struct Decision {
  bool allowed;
  Reason reason;
};

inline Decision Decide(bool configured, const StderrProbe& probe) {
  if (!configured) return {false, Reason::ConfigOff};
  if (probe.file_type != kFileTypeChar) return {false, Reason::NotCharacterDevice};
  if (!probe.console_mode_ok) return {false, Reason::ConsoleModeFailed};
  return {true, Reason::Terminal};
}

inline const char* ReasonName(Reason reason) {
  switch (reason) {
    case Reason::Terminal: return "terminal";
    case Reason::ConfigOff: return "config_off";
    case Reason::NotCharacterDevice: return "not_character_device";
    case Reason::ConsoleModeFailed: return "console_mode_failed";
  }
  return "unknown";
}

inline const char* FileTypeName(uint32_t file_type) {
  switch (file_type) {
    case kFileTypeUnknown: return "unknown";
    case kFileTypeDisk: return "disk";
    case kFileTypeChar: return "char";
    case kFileTypePipe: return "pipe";
    default: return "other";
  }
}

/* What a player or an operator reads on the line that states the decision (logging.md Category G). */
inline const char* ConsequenceText(Reason reason) {
  switch (reason) {
    case Reason::Terminal: return "console lines are coloured";
    case Reason::ConfigOff: return "console lines are plain: console_color is off";
    case Reason::NotCharacterDevice: return "console lines are plain: stderr is not a terminal";
    case Reason::ConsoleModeFailed: return "console lines are plain: stderr is a character device that is not a console";
  }
  return "console lines are plain";
}

inline constexpr const char kColorDebug[] = "\033[36m";
inline constexpr const char kColorInfo[] = "\033[0m";
inline constexpr const char kColorWarning[] = "\033[33m";
inline constexpr const char kColorError[] = "\033[31m";
inline constexpr const char kColorReset[] = "\033[0m";
inline constexpr const char kColorDim[] = "\033[90m";

inline const char* ColorForLevel(bool color, uint32_t level) {
  if (!color) return "";
  switch (level) {
    case nevr_log_level::kDebug: return kColorDebug;
    case nevr_log_level::kInfo: return kColorInfo;
    case nevr_log_level::kWarning: return kColorWarning;
    case nevr_log_level::kError: return kColorError;
    default: return kColorInfo;
  }
}

inline const char* ColorReset(bool color) { return color ? kColorReset : ""; }

inline const char* ColorDim(bool color) { return color ? kColorDim : ""; }

/* One console line, newline included: `[<dim>ts<reset> ]<level colour>lvl<reset> message<reset>\n`, the escapes empty
 * when `color` is false. `ts` is used only when `timestamps` is set. A message stops at its first NUL or at `len`. */
inline std::string FormatConsoleLine(bool color, bool timestamps, const char* ts, const char* lvl, uint32_t level,
                                     const char* message, int len) {
  std::string out;
  if (timestamps) {
    out += ColorDim(color);
    out += ts;
    out += ColorReset(color);
    out += ' ';
  }
  out += ColorForLevel(color, level);
  out += lvl;
  out += ColorReset(color);
  out += ' ';
  if (len > 0) {
    const void* nul = std::memchr(message, '\0', static_cast<std::size_t>(len));
    const std::size_t take = nul != nullptr ? static_cast<std::size_t>(static_cast<const char*>(nul) - message)
                                            : static_cast<std::size_t>(len);
    out.append(message, take);
  }
  out += ColorReset(color);
  out += '\n';
  return out;
}

}  // namespace nevr_console_color
