// A mismatched Log() call: %llu takes a 64-bit value, and an int is passed. It must NOT compile with -Werror=format.
#include "core/logging.h"

void MismatchedLogCall() {
  Log(EchoVR::LogLevel::Info, "fixture %llu", 5);
}
