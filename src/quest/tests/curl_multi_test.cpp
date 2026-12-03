// The PC's concurrent CDN GETs on one multi handle (src/cdn/curl_transfer.h, CurlMultiGets; cdn_env.h's ConcurrentGets). A loopback HTTP/1.1
// server (loopback_http_server.h) answers /object/<n> with the body "object-<n>" after kObjectSleepMs, /missing (404), /stall (headers, then no
// body for kStallSleepMs) and anything else (404). The checks: GETs started together run at the same time; each GET's result is the one for
// its own id; a second round of GETs on the same multi handle rides the connections the first round left open (the prefetch keeps one multi
// handle for a whole run, so its connections serve the batches that follow); a 404 does not stop the next GET; a stalled GET ends with its
// window and the next one completes; keep_going that says stop ends a GET as cancelled; an http URL is refused unless the policy admits it,
// with no connection; ending the multi with GETs in flight is safe.
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <map>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "cdn/curl_transfer.h"
#include "quest/tests/loopback_http_server.h"

namespace {

constexpr std::size_t kWindow = 8;              // the GETs started together in a round
constexpr unsigned kObjectSleepMs = 150;        // the server holds each /object body this long, so the GETs of a round overlap
constexpr unsigned kStallSleepMs = 2000;        // the server holds the /stall body this long: longer than kStallPolicySeconds
constexpr long kStallPolicySeconds = 1;         // the stall window the stall check gives its GET
constexpr long kPolicyStallSeconds = 30;        // the production window, for the checks that do not stall
constexpr long kDriveMs = 100;                  // the wait Drive is given per call
constexpr int kMaxDrives = 600;                 // a round that has not ended after this many Drive calls has hung: the test fails it
constexpr int kOverlapAtLeast = 2;              // the GETs of a round that must be in flight at the server at one moment
constexpr std::size_t kPairOfGets = 2;          // the GETs of the failed-then-next check
constexpr int kHttpOkStatus = 200;
constexpr int kHttpNotFoundStatus = 404;
const char* const kObjectPrefix = "/object/";
const char* const kObjectBodyPrefix = "object-";

int failures = 0;

void Check(bool ok, const char* what) {
  if (!ok) {
    std::printf("FAIL: %s\n", what);
    ++failures;
  }
}

// The routes of this test's server.
bool Respond(int fd, const std::string& path) {
  const std::string prefix = kObjectPrefix;
  if (path.compare(0, prefix.size(), prefix) == 0) {
    const std::string n = path.substr(prefix.size());
    std::this_thread::sleep_for(std::chrono::milliseconds(kObjectSleepMs));
    return loopback::SendBody(fd, kHttpOkStatus, "OK", std::string(kObjectBodyPrefix) + n);
  }
  if (path == "/missing") return loopback::SendBody(fd, kHttpNotFoundStatus, "Not Found", std::string());
  if (path == "/stall") {
    const std::string body = "late";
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

// Drives the GETs until `expected` have ended, and returns each one's result by id. An id that ends twice is a failure.
std::map<std::size_t, nevr_cdn::HttpResult> DriveUntil(nevr_cdn::CurlMultiGets& gets, std::size_t expected) {
  std::map<std::size_t, nevr_cdn::HttpResult> out;
  std::vector<std::pair<std::size_t, nevr_cdn::HttpResult>> ended;
  for (int i = 0; i < kMaxDrives && out.size() < expected; ++i) {
    ended.clear();
    gets.Drive(static_cast<std::uint64_t>(kDriveMs), &ended);
    for (const auto& [id, result] : ended) {
      Check(out.count(id) == 0, "drive: a GET is reported once");
      out[id] = result;
    }
  }
  return out;
}

// One round of `count` GETs started together on `gets`, with ids from `first_id`. Each one's body must be its own object's.
void RunRound(const loopback::LoopbackServer& server, nevr_cdn::CurlMultiGets& gets, std::size_t first_id, std::size_t count,
              const char* what) {
  std::vector<std::string> bodies(count);
  for (std::size_t i = 0; i < count; ++i) {
    const std::string path = kObjectPrefix + std::to_string(first_id + i);
    gets.Start(first_id + i, server.Url(path.c_str()), Collect(&bodies[i]), Always());
  }
  Check(gets.in_flight() == count, what);
  const std::map<std::size_t, nevr_cdn::HttpResult> results = DriveUntil(gets, count);
  Check(results.size() == count, "round: every GET ends");
  Check(gets.in_flight() == 0, "round: nothing is in flight after every GET ended");
  for (std::size_t i = 0; i < count; ++i) {
    const auto it = results.find(first_id + i);
    Check(it != results.end() && it->second.completed && it->second.status == kHttpOkStatus, "round: each GET completes with 200");
    Check(bodies[i] == kObjectBodyPrefix + std::to_string(first_id + i), "round: each GET's body is its own object's");
  }
}

void TestConcurrentGetsRunTogetherAndKeepTheirOwnResults(const loopback::LoopbackServer& server, nevr_cdn::CurlMultiGets& gets) {
  RunRound(server, gets, 0, kWindow, "concurrent: every GET started is in flight");
  Check(server.peak_in_flight() >= kOverlapAtLeast, "concurrent: the GETs of a round are in flight at the server together");
  Check(server.peak_in_flight() <= static_cast<int>(kWindow), "concurrent: the server never sees more than the window");
}

// The second round has as many GETs as the first round opened connections, all in flight together. Those connections are idle, so the
// round must open none: it rides the connections the first round left open on the same multi handle.
void TestSecondRoundRidesOpenConnections(const loopback::LoopbackServer& server, nevr_cdn::CurlMultiGets& gets, int first_round_connections) {
  const int before = server.connections();
  Check(first_round_connections >= 1 && first_round_connections <= static_cast<int>(kWindow),
        "reuse: the first round opened at most one connection per GET");
  const std::size_t second_round = static_cast<std::size_t>(first_round_connections);
  RunRound(server, gets, kWindow, second_round, "reuse: every GET of the second round started");
  std::printf("reuse: first round opened %d connections; second round of %zu GETs opened %d\n", first_round_connections, second_round,
              server.connections() - before);
  Check(server.connections() == before, "reuse: the second round rides the connections the first left open");
}

void TestFailedGetDoesNotPoisonNext(const loopback::LoopbackServer& server) {
  nevr_cdn::CurlMultiGets gets(nevr_cdn::CurlPolicy{true, kPolicyStallSeconds}, kWindow);
  std::string missing_body;
  std::string body;
  gets.Start(0, server.Url("/missing"), Collect(&missing_body), Always());
  gets.Start(1, server.Url("/object/500"), Collect(&body), Always());
  const std::map<std::size_t, nevr_cdn::HttpResult> results = DriveUntil(gets, kPairOfGets);
  Check(results.count(0) == 1 && results.at(0).completed && results.at(0).status == kHttpNotFoundStatus, "failed: a 404 ends with its status");
  Check(results.count(1) == 1 && results.at(1).completed && body == "object-500", "failed: the GET after a 404 completes with its body");
}

void TestStalledGetEndsAndNextSucceeds(const loopback::LoopbackServer& server) {
  nevr_cdn::CurlMultiGets gets(nevr_cdn::CurlPolicy{true, kStallPolicySeconds}, kWindow);
  std::string stalled_body;
  gets.Start(0, server.Url("/stall"), Collect(&stalled_body), Always());
  const std::map<std::size_t, nevr_cdn::HttpResult> stalled = DriveUntil(gets, 1);
  Check(stalled.count(0) == 1 && !stalled.at(0).completed, "stall: a GET with no bytes for the window is ended");
  Check(stalled_body.empty(), "stall: no body is delivered for a stalled GET");
  std::string body;
  gets.Start(1, server.Url("/object/7"), Collect(&body), Always());
  const std::map<std::size_t, nevr_cdn::HttpResult> next = DriveUntil(gets, 1);
  Check(next.count(1) == 1 && next.at(1).completed && body == "object-7", "stall: the next GET completes");
}

void TestKeepGoingStopsAGet(const loopback::LoopbackServer& server) {
  nevr_cdn::CurlMultiGets gets(nevr_cdn::CurlPolicy{true, kPolicyStallSeconds}, kWindow);
  std::string body;
  gets.Start(0, server.Url("/stall"), Collect(&body), [] { return false; });
  const std::map<std::size_t, nevr_cdn::HttpResult> results = DriveUntil(gets, 1);
  Check(results.count(0) == 1 && !results.at(0).completed && results.at(0).cancelled, "keep_going: a GET told to stop ends as cancelled");
}

void TestHttpRefusedUnlessAdmitted(const loopback::LoopbackServer& server) {
  const int before = server.connections();
  nevr_cdn::CurlMultiGets gets(nevr_cdn::CurlPolicy{false, kPolicyStallSeconds}, kWindow);
  std::string body;
  gets.Start(0, server.Url("/object/1"), Collect(&body), Always());
  const std::map<std::size_t, nevr_cdn::HttpResult> results = DriveUntil(gets, 1);
  Check(results.count(0) == 1 && !results.at(0).completed && body.empty(), "https only: an http GET is refused");
  Check(server.connections() == before, "https only: a refused URL opens no connection");
}

void TestEndingWithGetsInFlightIsSafe(const loopback::LoopbackServer& server) {
  {
    nevr_cdn::CurlMultiGets gets(nevr_cdn::CurlPolicy{true, kPolicyStallSeconds}, kWindow);
    std::vector<std::string> bodies(kWindow);
    for (std::size_t i = 0; i < kWindow; ++i) {
      const std::string path = kObjectPrefix + std::to_string(i);
      gets.Start(i, server.Url(path.c_str()), Collect(&bodies[i]), Always());
    }
    std::vector<std::pair<std::size_t, nevr_cdn::HttpResult>> ended;
    gets.Drive(static_cast<std::uint64_t>(kDriveMs), &ended);
    Check(gets.in_flight() + ended.size() == kWindow, "end: every GET is either in flight or ended after one drive");
  }
  nevr_cdn::CurlSession session(nevr_cdn::CurlPolicy{true, kPolicyStallSeconds});
  std::string body;
  const nevr_cdn::HttpResult r = session.Get(server.Url("/object/9"), Collect(&body), Always());
  Check(r.completed && body == "object-9", "end: the server still answers after the multi is ended");
}

}  // namespace

int main() {
  loopback::LoopbackServer server(&Respond);
  Check(server.port() != 0, "server: listening on loopback");
  {
    // One multi handle for the whole run, as the prefetch keeps one for a run: its connections outlive a batch.
    nevr_cdn::CurlMultiGets gets(nevr_cdn::CurlPolicy{true, kPolicyStallSeconds}, kWindow);
    const int before = server.connections();
    TestConcurrentGetsRunTogetherAndKeepTheirOwnResults(server, gets);
    const int first_round_connections = server.connections() - before;
    TestSecondRoundRidesOpenConnections(server, gets, first_round_connections);
  }
  TestFailedGetDoesNotPoisonNext(server);
  TestStalledGetEndsAndNextSucceeds(server);
  TestKeepGoingStopsAGet(server);
  TestHttpRefusedUnlessAdmitted(server);
  TestEndingWithGetsInFlightIsSafe(server);
  if (failures == 0) {
    std::printf("curl_multi_test: OK (0 failed checks)\n");
    return 0;
  }
  std::printf("curl_multi_test: FAIL (%d failed checks)\n", failures);
  return 1;
}
