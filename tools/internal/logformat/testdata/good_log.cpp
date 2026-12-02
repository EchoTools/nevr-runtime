// A consistent Log() call: the conversions match the arguments. It must compile with the PC build's flags.
#include "core/logging.h"

void ConsistentLogCall() {
  Log(EchoVR::LogLevel::Info, "fixture %llu %s %d", static_cast<unsigned long long>(5), "text", 7);
}
