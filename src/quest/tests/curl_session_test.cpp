// The PC's CDN GET on one reused handle (src/cdn/curl_transfer.h, docs/adr/0045). A loopback HTTP/1.1 server answers four paths and counts
// the connections it accepts: /ok (200, five bytes), /missing (404), /big (1 MiB), /stall (headers, then no body for kStallSleepMs). The
// checks: one session reuses its handle and its connection across GETs; a 404 and a refused body leave the next GET working; a GET with no
// bytes for the stall window is ended and the next one works; an http URL is refused, with no connection, unless the policy admits it.
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdio>
#include <functional>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "cdn/curl_transfer.h"

namespace {

constexpr int kListenBacklog = 16;
constexpr std::size_t kReadChunkBytes = 4096;
constexpr std::size_t kHeaderEndBytes = 4;  // "\r\n\r\n"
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

// A loopback HTTP/1.1 server with one thread per connection (a stalled connection does not hold up the next).
class LoopbackServer {
 public:
  LoopbackServer() {
    listen_fd_ = socket(AF_INET, SOCK_STREAM, 0);
    int reuse = 1;
    setsockopt(listen_fd_, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof reuse);
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = 0;
    bind(listen_fd_, reinterpret_cast<sockaddr*>(&address), sizeof address);
    listen(listen_fd_, kListenBacklog);
    socklen_t length = sizeof address;
    getsockname(listen_fd_, reinterpret_cast<sockaddr*>(&address), &length);
    port_ = ntohs(address.sin_port);
    accepter_ = std::thread([this] { AcceptLoop(); });
  }

  ~LoopbackServer() {
    shutdown(listen_fd_, SHUT_RDWR);
    close(listen_fd_);
    if (accepter_.joinable()) accepter_.join();
    {
      std::lock_guard<std::mutex> lock(mutex_);
      for (const int fd : open_) shutdown(fd, SHUT_RDWR);
    }
    for (std::thread& worker : workers_) worker.join();
  }

  LoopbackServer(const LoopbackServer&) = delete;
  LoopbackServer& operator=(const LoopbackServer&) = delete;

  unsigned port() const { return port_; }
  int connections() const { return connections_.load(); }
  std::string Url(const char* path) const { return "http://127.0.0.1:" + std::to_string(port_) + path; }

 private:
  void AcceptLoop() {
    while (true) {
      const int fd = accept(listen_fd_, nullptr, nullptr);
      if (fd < 0) return;  // the listening socket was shut down
      connections_.fetch_add(1);
      {
        std::lock_guard<std::mutex> lock(mutex_);
        open_.insert(fd);
      }
      workers_.emplace_back([this, fd] { Serve(fd); });
    }
  }

  void Serve(int fd) {
    std::string buffer;
    bool open = true;
    while (open) {
      const std::size_t end = buffer.find("\r\n\r\n");
      if (end == std::string::npos) {
        char chunk[kReadChunkBytes];
        const ssize_t got = recv(fd, chunk, sizeof chunk, 0);
        if (got <= 0) break;
        buffer.append(chunk, static_cast<std::size_t>(got));
        continue;
      }
      const std::string head = buffer.substr(0, end);
      buffer.erase(0, end + kHeaderEndBytes);
      open = Respond(fd, PathOf(head));
    }
    {
      std::lock_guard<std::mutex> lock(mutex_);
      open_.erase(fd);
    }
    close(fd);
  }

  static std::string PathOf(const std::string& head) {
    const std::size_t first = head.find(' ');
    const std::size_t second = first == std::string::npos ? std::string::npos : head.find(' ', first + 1);
    if (first == std::string::npos || second == std::string::npos) return "";
    return head.substr(first + 1, second - first - 1);
  }

  static bool Respond(int fd, const std::string& path) {
    if (path == "/ok") return SendBody(fd, kHttpOkStatus, "OK", std::string(kOkBody));
    if (path == "/missing") return SendBody(fd, kHttpNotFoundStatus, "Not Found", std::string(kMissingBody));
    if (path == "/big") return SendBody(fd, kHttpOkStatus, "OK", std::string(kBigBodyBytes, 'x'));
    if (path == "/stall") {
      const std::string body(kOkBody);
      if (!Send(fd, Head(kHttpOkStatus, "OK", body.size()))) return false;
      std::this_thread::sleep_for(std::chrono::milliseconds(kStallSleepMs));
      return Send(fd, body);
    }
    return SendBody(fd, kHttpNotFoundStatus, "Not Found", std::string());
  }

  static bool SendBody(int fd, int status, const char* reason, const std::string& body) {
    return Send(fd, Head(status, reason, body.size())) && Send(fd, body);
  }

  static std::string Head(int status, const char* reason, std::size_t length) {
    return "HTTP/1.1 " + std::to_string(status) + " " + reason + "\r\nContent-Length: " + std::to_string(length) + "\r\n\r\n";
  }

  static bool Send(int fd, const std::string& data) {
    std::size_t sent = 0;
    while (sent < data.size()) {
      const ssize_t n = send(fd, data.data() + sent, data.size() - sent, MSG_NOSIGNAL);
      if (n <= 0) return false;
      sent += static_cast<std::size_t>(n);
    }
    return true;
  }

  int listen_fd_ = -1;
  unsigned port_ = 0;
  std::atomic<int> connections_{0};
  std::thread accepter_;
  std::vector<std::thread> workers_;
  std::mutex mutex_;
  std::set<int> open_;
};

nevr_cdn::HttpBody Collect(std::string* body) {
  return [body](long, const void* data, std::size_t length) -> bool {
    body->append(static_cast<const char*>(data), length);
    return true;
  };
}

std::function<bool()> Always() {
  return [] { return true; };
}

void TestReusesHandleAndConnection(const LoopbackServer& server) {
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

void TestFailedGetsDoNotPoisonNext(const LoopbackServer& server) {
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

void TestStalledGetEndsAndNextSucceeds(const LoopbackServer& server) {
  nevr_cdn::CurlSession session(nevr_cdn::CurlPolicy{true, kStallPolicySeconds});
  std::string stalled_body;
  const nevr_cdn::HttpResult stalled = session.Get(server.Url("/stall"), Collect(&stalled_body), Always());
  Check(!stalled.completed, "stall: a GET with no bytes for the window is ended");
  Check(stalled_body.empty(), "stall: no body is delivered for a stalled GET");
  std::string body;
  const nevr_cdn::HttpResult ok = session.Get(server.Url("/ok"), Collect(&body), Always());
  Check(ok.completed && body == kOkBody, "stall: the next GET on the session completes");
}

void TestHttpRefusedUnlessAdmitted(const LoopbackServer& server) {
  const int before = server.connections();
  nevr_cdn::CurlSession session(nevr_cdn::CurlPolicy{false, kPolicyStallSeconds});
  std::string body;
  const nevr_cdn::HttpResult r = session.Get(server.Url("/ok"), Collect(&body), Always());
  Check(!r.completed && body.empty(), "https only: an http GET is refused");
  Check(server.connections() == before, "https only: a refused URL opens no connection");
}

}  // namespace

int main() {
  LoopbackServer server;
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
