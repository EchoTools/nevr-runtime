// The PC's CDN GET on one reused handle (src/cdn/curl_transfer.h, docs/adr/0045). A loopback HTTP/1.1 server (loopback_http_server.h) answers
// four paths and counts the connections it accepts: /ok (200, five bytes), /missing (404), /big (1 MiB), /stall (headers, then no body for
// kStallSleepMs). The checks: one session reuses its handle and its connection across GETs; a 404 and a refused body leave the next GET
// working; a GET with no bytes for the stall window is ended and the next one works; an http URL is refused, with no connection, unless the
// policy admits it.
#include <chrono>
#include <cstddef>
#include <cstdio>
#include <functional>
#include <string>
#include <thread>

#include "cdn/curl_transfer.h"
#include "quest/tests/loopback_http_server.h"

namespace {

constexpr int kHttpOkStatus = 200;
constexpr int kHttpNotFoundStatus = 404;
constexpr const char* kOkBody = "hello";
constexpr const char* kMissingBody = "no such object";
constexpr std::size_t kBigBodyBytes = 1048576;  // a body a GET is refused in the middle of
constexpr unsigned kStallSleepMs = 2000;        // the server holds the /stall body this long: longer than kStallPolicySeconds
constexpr long kStallPolicySeconds = 1;         // the stall window the stall check gives its GET
constexpr long kPolicyStallSeconds = 30;        // the production window, for the checks that do not stall
constexpr std::size_t kReuseGets = 3;
constexpr std::size_t kHandlesAfterEnd = 2;      // the first handle, then the one a GET after End makes
constexpr int kConnectionsAfterEnd = 2;          // the first connection, then the one after End

int failures = 0;

void Check(bool ok, const char* what) {
  if (!ok) {
    std::printf("FAIL: %s\n", what);
    ++failures;
  }
}

// The four paths of this test's server.
bool Respond(int fd, const std::string& path) {
  if (path == "/ok") return loopback::SendBody(fd, kHttpOkStatus, "OK", std::string(kOkBody));
  if (path == "/missing") return loopback::SendBody(fd, kHttpNotFoundStatus, "Not Found", std::string(kMissingBody));
  if (path == "/big") return loopback::SendBody(fd, kHttpOkStatus, "OK", std::string(kBigBodyBytes, 'x'));
  if (path == "/stall") {
    const std::string body(kOkBody);
    if (!loopback::Send(fd, loopback::Head(kHttpOkStatus, "OK", body.size()))) return false;
    std::this_thread::sleep_for(std::chrono::milliseconds(kStallSleepMs));
    return loopback::Send(fd, body);
  }
  return loopback::SendBody(fd, kHttpNotFoundStatus, "Not Found", std::string());
}

nevr_cdn::HttpBody Collect(std::string* body) {
  return [body](long, const void* data, std::size_t length) -> bool {
    body->append(static_cast<const char*>(data), length);
    return true;
  };
}

std::function<bool()> Always() {
  return [] { return true; };
}

void TestReusesHandleAndConnection(const loopback::LoopbackServer& server) {
  const int before = server.connections();
  nevr_cdn::CurlSession session(nevr_cdn::CurlPolicy{true, kPolicyStallSeconds});
  for (std::size_t i = 0; i < kReuseGets; ++i) {
    std::string body;
    const nevr_cdn::HttpResult r = session.Get(server.Url("/ok"), Collect(&body), Always());
    Check(r.completed && r.status == kHttpOkStatus && body == kOkBody, "reuse: every GET completes with 200 and its body");
  }
  Check(session.handles_made() == 1, "reuse: one easy handle serves every GET of the session");
  Check(server.connections() - before == 1, "reuse: one connection serves every GET of the session");
  session.End();
  std::string body;
  const nevr_cdn::HttpResult again = session.Get(server.Url("/ok"), Collect(&body), Always());
  Check(again.completed && body == kOkBody, "reuse: a GET after End completes");
  Check(session.handles_made() == kHandlesAfterEnd, "reuse: a GET after End makes a new handle");
  Check(server.connections() - before == kConnectionsAfterEnd, "reuse: a GET after End opens a new connection");
}

void TestFailedGetsDoNotPoisonNext(const loopback::LoopbackServer& server) {
  nevr_cdn::CurlSession session(nevr_cdn::CurlPolicy{true, kPolicyStallSeconds});
  std::string missing_body;
  const nevr_cdn::HttpResult missing = session.Get(server.Url("/missing"), Collect(&missing_body), Always());
  Check(missing.completed && missing.status == kHttpNotFoundStatus, "failed: a 404 completes with its status");
  std::size_t seen = 0;
  const nevr_cdn::HttpResult refused = session.Get(
      server.Url("/big"),
      [&seen](long, const void*, std::size_t length) -> bool {
        seen += length;
        return false;
      },
      Always());
  Check(!refused.completed && seen > 0, "failed: a body the core refuses ends the transfer");
  std::string body;
  const nevr_cdn::HttpResult ok = session.Get(server.Url("/ok"), Collect(&body), Always());
  Check(ok.completed && ok.status == kHttpOkStatus && body == kOkBody, "failed: the next GET on the session completes");
}

void TestStalledGetEndsAndNextSucceeds(const loopback::LoopbackServer& server) {
  nevr_cdn::CurlSession session(nevr_cdn::CurlPolicy{true, kStallPolicySeconds});
  std::string stalled_body;
  const nevr_cdn::HttpResult stalled = session.Get(server.Url("/stall"), Collect(&stalled_body), Always());
  Check(!stalled.completed, "stall: a GET with no bytes for the window is ended");
  Check(stalled_body.empty(), "stall: no body is delivered for a stalled GET");
  std::string body;
  const nevr_cdn::HttpResult ok = session.Get(server.Url("/ok"), Collect(&body), Always());
  Check(ok.completed && body == kOkBody, "stall: the next GET on the session completes");
}

void TestHttpRefusedUnlessAdmitted(const loopback::LoopbackServer& server) {
  const int before = server.connections();
  nevr_cdn::CurlSession session(nevr_cdn::CurlPolicy{false, kPolicyStallSeconds});
  std::string body;
  const nevr_cdn::HttpResult r = session.Get(server.Url("/ok"), Collect(&body), Always());
  Check(!r.completed && body.empty(), "https only: an http GET is refused");
  Check(server.connections() == before, "https only: a refused URL opens no connection");
}

}  // namespace

int main() {
  loopback::LoopbackServer server(&Respond);
  Check(server.port() != 0, "server: listening on loopback");
  TestReusesHandleAndConnection(server);
  TestFailedGetsDoNotPoisonNext(server);
  TestStalledGetEndsAndNextSucceeds(server);
  TestHttpRefusedUnlessAdmitted(server);
  if (failures == 0) {
    std::printf("curl_session_test: OK (0 failed checks)\n");
    return 0;
  }
  std::printf("curl_session_test: FAIL (%d failed checks)\n", failures);
  return 1;
}
