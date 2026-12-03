// A loopback HTTP/1.1 server for the CDN transport's native tests (curl_session_test.cpp, curl_multi_test.cpp). Each accepted connection is
// served on a thread of its own, so a stalled connection does not hold up the next one; a connection stays open for the requests that follow
// on it, as a keep-alive server's does. The server counts the connections it accepts and the requests being answered at the same moment.
// The answer to a request comes from the route the test gives it.
#pragma once

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

#include <atomic>
#include <cstddef>
#include <functional>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace loopback {

constexpr int kListenBacklog = 16;
constexpr std::size_t kReadChunkBytes = 4096;
constexpr std::size_t kHeaderEndBytes = 4;  // "\r\n\r\n"

// Sends all of `data`, or reports that the peer is gone.
inline bool Send(int fd, const std::string& data) {
  std::size_t sent = 0;
  while (sent < data.size()) {
    const ssize_t n = send(fd, data.data() + sent, data.size() - sent, MSG_NOSIGNAL);
    if (n <= 0) return false;
    sent += static_cast<std::size_t>(n);
  }
  return true;
}

inline std::string Head(int status, const char* reason, std::size_t length) {
  return "HTTP/1.1 " + std::to_string(status) + " " + reason + "\r\nContent-Length: " + std::to_string(length) + "\r\n\r\n";
}

inline bool SendBody(int fd, int status, const char* reason, const std::string& body) {
  return Send(fd, Head(status, reason, body.size())) && Send(fd, body);
}

// The request path of a request head ("GET /x HTTP/1.1" gives "/x").
inline std::string PathOf(const std::string& head) {
  const std::size_t first = head.find(' ');
  const std::size_t second = first == std::string::npos ? std::string::npos : head.find(' ', first + 1);
  if (first == std::string::npos || second == std::string::npos) return "";
  return head.substr(first + 1, second - first - 1);
}

class LoopbackServer {
 public:
  // A route answers the request for `path` on `fd`; it returns false when the connection must close.
  using Route = std::function<bool(int fd, const std::string& path)>;

  explicit LoopbackServer(Route route) : route_(std::move(route)) {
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
  // The most requests the server was answering at one moment, since the server started.
  int peak_in_flight() const { return peak_.load(); }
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
      open = Answer(fd, PathOf(head));
    }
    {
      std::lock_guard<std::mutex> lock(mutex_);
      open_.erase(fd);
    }
    close(fd);
  }

  bool Answer(int fd, const std::string& path) {
    const int now = answering_.fetch_add(1) + 1;
    int peak = peak_.load();
    while (now > peak && !peak_.compare_exchange_weak(peak, now)) {
    }
    const bool open = route_(fd, path);
    answering_.fetch_sub(1);
    return open;
  }

  Route route_;
  int listen_fd_ = -1;
  unsigned port_ = 0;
  std::atomic<int> connections_{0};
  std::atomic<int> answering_{0};
  std::atomic<int> peak_{0};
  std::thread accepter_;
  std::vector<std::thread> workers_;
  std::mutex mutex_;
  std::set<int> open_;
};

}  // namespace loopback
