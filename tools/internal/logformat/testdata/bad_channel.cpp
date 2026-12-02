// A mismatched call through NEVR_PRINTF_CHANNEL: %llu with an int. It must NOT compile with -Werror=format.
#include "nevr/printf_format.h"

NEVR_PRINTF_CHANNEL void ChannelWrapper(int level, const char* channel, const char* format, ...);

void MismatchedChannelCall() {
  ChannelWrapper(1, "chan", "fixture %llu", 5);
}
