#pragma once

// The printf format check of the logging wrappers (docs/standards/logging.md, Rule 18).
//
// A wrapper that takes a printf format and its arguments carries one of these macros on its declaration. The compiler then
// checks each call's conversions against its arguments, and the PC build's -Werror=format makes a mismatch fail the build.
// The attribute's argument positions are named constants here, one pair per shape, and every wrapper names its shape instead of
// repeating the attribute. A constexpr int is accepted as an attribute position by the MinGW compiler (measured: the same
// format attribute with constexpr positions fails a deliberate mismatch with -Werror=format, exit 1, and compiles a consistent
// call, exit 0; enum constants and literals behave the same way).
//
// On MinGW the check follows the CRT's own declarations (__MINGW_PRINTF_FORMAT, which <stdio.h> sets from the CRT in use), so
// %llu, %zu and %s are checked as the runtime formats them. On other GCC and Clang compilers the GNU printf rules apply. A
// compiler without the attribute gets empty macros: the check is then the compiler's, not this header's.
//
// This header is part of the SDK (sdk/include), so it includes nothing of src/.

namespace nevr_printf {
// GCC's format(archetype, string-index, first-to-check): the 1-based position of the format, then of the first argument it checks.
// (level, format, ...): Log(), and the wrappers shaped like it.
inline constexpr int kLogFormatIndex = 2;
inline constexpr int kLogFirstArg = 3;
// (format, ...): the wrappers that log at one fixed level or none.
inline constexpr int kFmtFormatIndex = 1;
inline constexpr int kFmtFirstArg = 2;
// (level, channel, format, ...): the game's WriteLog and the combat wrappers that forward to it.
inline constexpr int kChannelFormatIndex = 3;
inline constexpr int kChannelFirstArg = 4;
}  // namespace nevr_printf

#if defined(__GNUC__) || defined(__clang__)
#include <stdio.h>
#if defined(__MINGW32__)
#define NEVR_PRINTF_KIND __MINGW_PRINTF_FORMAT
#else
#define NEVR_PRINTF_KIND printf
#endif
// (level, format, ...): Log(), and the wrappers shaped like it.
#define NEVR_PRINTF_LOG __attribute__((format(NEVR_PRINTF_KIND, nevr_printf::kLogFormatIndex, nevr_printf::kLogFirstArg)))
// (format, ...): the wrappers that log at one fixed level or none.
#define NEVR_PRINTF_FMT __attribute__((format(NEVR_PRINTF_KIND, nevr_printf::kFmtFormatIndex, nevr_printf::kFmtFirstArg)))
// (level, channel, format, ...): the game's WriteLog and the combat wrappers that forward to it.
#define NEVR_PRINTF_CHANNEL __attribute__((format(NEVR_PRINTF_KIND, nevr_printf::kChannelFormatIndex, nevr_printf::kChannelFirstArg)))
#else
#define NEVR_PRINTF_LOG
#define NEVR_PRINTF_FMT
#define NEVR_PRINTF_CHANNEL
#endif
