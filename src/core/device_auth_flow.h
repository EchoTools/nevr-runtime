#pragma once
// The device-code login loop (request a code, send the player to a login URL,
// poll until verified / expired / error / deadline / cancelled), with every
// side effect behind an injected operation so it runs under a fake clock and a
// fake server. Shared by the Windows token-auth module and the Quest shim.
//
// The flow itself never blocks on anything but the injected `sleep` and `poll`;
// callers decide which thread runs it. It does not apply or persist the result.

#include "core/auth_types.h"
#include "core/device_poll_response.h"

#include <chrono>
#include <cstdint>
#include <functional>
#include <string>

namespace nevr::auth {

inline constexpr std::chrono::steady_clock::duration kDeviceAuthLifetime = std::chrono::minutes(5);
inline constexpr std::chrono::steady_clock::duration kDeviceAuthPollInterval = std::chrono::seconds(3);

// open_browser returns a platform status; values above this mean "accepted"
// (the ShellExecute convention: Windows returns it directly, Quest's link presenter
// returns a value above it on success and 0 on failure).
inline constexpr intptr_t kBrowserOpenAcceptedAbove = 32;

// How a flow ended, reported once through DeviceFlowOps::on_end.
enum class FlowEnd {
  Verified,
  NoCode,          // the device code request failed
  BrowserFailed,   // the browser could not be opened and the player dismissed the notice
  CodeExpired,     // the server answered that the code expired
  TimedOut,        // the five-minute deadline passed
  PollErrors,      // too many consecutive failed polls
  Cancelled,       // the game is closing
};

struct DeviceFlowOps {
  using Clock = std::chrono::steady_clock;
  std::function<Clock::time_point()> now;
  std::function<std::string()> request_device_code;  // empty = failed
  std::function<intptr_t(const std::string&)> open_browser;  // arg: login URL carrying the code
  // Called when open_browser reports failure; returns 0 to abort the flow.
  std::function<int(const std::string&, const std::string&, intptr_t)> show_open_failure;
  std::function<nevr_token_auth::DevicePollResponse(const std::string&)> poll;
  std::function<void(Clock::duration)> sleep;
  std::function<void(LogLevel, const std::string&)> log;
  // Optional: true once the flow should stop (the game is closing while it waits, #37).
  std::function<bool()> cancelled;
  // Optional: the code is issued and about to be sent to the browser (login_url carries no code). The
  // Windows client shows it to the player here; both arguments are secrets' neighbours: do not log the code.
  std::function<void(const std::string& code, const std::string& login_url)> on_code_issued;
  // Optional: called once when the flow ends after a code was requested, with how it ended.
  std::function<void(FlowEnd)> on_end;
  // True when the caller answers a code that runs out with a new one (the Quest session does):
  // the expiry and deadline lines then say so, at Info, instead of asking the player to restart.
  bool renews_expired_codes = false;
  // True when the platform never opens a browser: the sign-in screen shows the code and the player types it on
  // another device (Quest). The log then says "code shown", not "browser opening requested".
  bool shows_code_only = false;
  // Whether that platform's log line may carry the code (the full link). A Quest release build sets false (#2927): the code is
  // the poll credential for its five minutes, so the line gives the page only. Every platform's line follows this (debt 7da:
  // the PC client's release build sets it false too, and a browser platform's line then gives the page; the browser was still
  // sent the full link).
  bool log_code = true;
  // Consecutive failed polls (timeout, transport error) the wait tolerates before it gives up; an
  // answered poll resets the run. The Windows module sets 5 (#202); 1 ends the wait on the first error.
  unsigned max_consecutive_poll_errors = 1;
};

struct DeviceFlowResult {
  bool verified = false;
  nevr_token_auth::DevicePollResponse response;  // meaningful only when verified
};

// `login_url` is the page the player opens, without the code ("?code=<code>" is
// appended). Returns verified=false for every non-success ending, having logged
// which one. A poll that answers "verified" is honoured even when it returns after the
// five-minute deadline: the server hands the tokens out once and then deletes the code. Requires now, request_device_code, open_browser, show_open_failure,
// poll, sleep and log; returns unverified (and logs if it can) when one is missing.
DeviceFlowResult RunDeviceCodeFlow(const DeviceFlowOps& ops, const std::string& login_url);

// A dedicated server with no password waits at its code prompt until the host approves it (#1532). One attempt is one
// RunDeviceCodeFlow; this keeps asking until an attempt is verified. A code that ran out (CodeExpired, TimedOut) costs
// nothing: the next attempt asks for a fresh one, as the Quest session does, for as long as the host takes. A code that
// could not be requested or a wait that lost the service (NoCode, PollErrors) is a failed attempt, retried after
// `retry_delay`; `max_consecutive_failures` of them in a row end the wait, so a service that is down is reported, not
// waited on for ever. Cancelled and BrowserFailed end it at once.
struct SignInAttempt {
  bool verified = false;
  FlowEnd end = FlowEnd::Cancelled;  // how the attempt ended; read when !verified
};

struct RenewPolicy {
  unsigned max_consecutive_failures = 3;
  DeviceFlowOps::Clock::duration retry_delay = std::chrono::seconds(5);
};

// True once an attempt was verified; false when the wait ended on a failure (logged through `log` with the cause).
bool RunUntilApproved(const std::function<SignInAttempt()>& attempt,
                      const std::function<void(DeviceFlowOps::Clock::duration)>& sleep,
                      const std::function<void(LogLevel, const std::string&)>& log, const RenewPolicy& policy = {});

}  // namespace nevr::auth
