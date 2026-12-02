// Consistent calls through the two wrapper shapes other than Log(): NEVR_PRINTF_FMT (format, ...) and
// NEVR_PRINTF_CHANNEL (level, channel, format, ...). It must compile with the PC build's flags.
#include "nevr/printf_format.h"

NEVR_PRINTF_FMT void FmtWrapper(const char* format, ...);
NEVR_PRINTF_CHANNEL void ChannelWrapper(int level, const char* channel, const char* format, ...);

void ConsistentWrapperCalls() {
  FmtWrapper("fixture %llu %s", static_cast<unsigned long long>(5), "text");
  ChannelWrapper(1, "chan", "fixture %d %s", 7, "text");
}
