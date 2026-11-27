#pragma once

// Whether the PC device-flow line may carry the code (the full link). The PC client follows the build's development flag like the
// Quest build (#2927): a release build's line gives the page only, because the code is the poll credential for its five minutes.
// The PC server logs the code in every build: its console check under -no-console reads it (debt 7da).

namespace nevr_token_auth {

constexpr bool PcDeviceFlowLogsCode(bool is_server, bool is_dev) { return is_server || is_dev; }

}  // namespace nevr_token_auth
