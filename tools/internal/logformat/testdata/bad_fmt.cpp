// A mismatched call through NEVR_PRINTF_FMT: %s with no argument. It must NOT compile with -Werror=format.
#include "nevr/printf_format.h"

NEVR_PRINTF_FMT void FmtWrapper(const char* format, ...);

void MismatchedFmtCall() {
  FmtWrapper("fixture %s");
}
