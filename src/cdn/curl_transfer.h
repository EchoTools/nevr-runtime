/* libcurl GETs for the PC's CDN Env (env_windows.h; docs/adr/0045-cdn-texture-delivery.md, the PC fetch).
 *
 * A CurlSession is one reused libcurl easy handle. Its first GET creates the handle; a later GET uses the same handle, so the connection
 * an earlier GET opened is still open for it, and the objects of one fetch are requested over one connection rather than one connection
 * each. Every GET asks for HTTP/2 (CURL_HTTP_VERSION_2TLS): a server that speaks HTTP/2 over TLS carries the GETs as streams, and one that
 * does not answers HTTP/1.1 on the same handle. End() closes the handle's connections; the Env calls it when a prefetch ends, and the
 * destructor calls it too.
 *
 * A CurlMultiGets runs several GETs at once on one libcurl multi handle (cdn_env.h's ConcurrentGets): each GET in flight has its own easy
 * handle, taken from a pool, and the multi handle keeps the connections for the GETs that follow. Where libcurl speaks HTTP/2 the GETs in
 * flight share one connection as streams (CURLPIPE_MULTIPLEX, CURLOPT_PIPEWAIT); where it does not, each GET in flight opens its own
 * connection, and the connections are kept for the next GETs.
 *
 * The rules a GET keeps are those of a GET on its own handle: https only (unless the policy admits http), no redirects, a connect timeout,
 * the stall window of the policy, and keep_going polled while the transfer runs.
 *
 * Built without exceptions. The PC runtime and the Quest host tree's native test compile it alike.
 */
#pragma once

#include <curl/curl.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "cdn/cdn_env.h"

namespace nevr_cdn {

// What a GET may do: whether http:// is admitted (production leaves it off; the loopback tests turn it on), and the stall window in
// seconds (libcurl's low-speed time: a transfer slower than the floor for this long is given up).
struct CurlPolicy {
  bool allow_plain_http = false;
  long stall_seconds = 30;
};

class CurlSession {
 public:
  explicit CurlSession(const CurlPolicy& policy);
  ~CurlSession();
  CurlSession(const CurlSession&) = delete;
  CurlSession& operator=(const CurlSession&) = delete;

  // One GET; the body goes to on_body as it arrives, and keep_going is polled while the transfer runs.
  HttpResult Get(const std::string& url, const HttpBody& on_body, const std::function<bool()>& keep_going);
  // One GET from byte `from` (0: from the start, as Get). The range is set on this GET alone: the handle is reused, so a GET from the start
  // clears the range a resume left on it.
  HttpResult GetFrom(const std::string& url, std::uint64_t from, const HttpBody& on_body, const std::function<bool()>& keep_going);

  // Closes the handle and its connections. The next Get makes a new handle.
  void End();

  // The easy handles this session has created: one for a session whose GETs all reuse it.
  std::size_t handles_made() const noexcept { return handles_made_; }

  // What the last GET saw: the HTTP version the server answered with (libcurl's CURL_HTTP_VERSION_* value) and the connections that GET
  // opened (0 when it rode a connection an earlier GET left open). Both are 0 before the first GET.
  long last_http_version() const noexcept { return last_http_version_; }
  long last_connects() const noexcept { return last_connects_; }

 private:
  CurlPolicy policy_;
  CURL* curl_ = nullptr;
  std::size_t handles_made_ = 0;
  long last_http_version_ = 0;
  long last_connects_ = 0;
};

// The GETs of one run in flight together, on one multi handle. The caller keeps the number in flight within its window (cdn_prefetch.cpp);
// the easy handles are made as the GETs need them and kept for the next one, and the multi handle keeps up to max_in_flight connections
// open between them. Every callback runs inside Start or Drive, on the caller's thread. Destroying it ends the transfers still in flight
// and closes the connections.
class CurlMultiGets : public ConcurrentGets {
 public:
  CurlMultiGets(const CurlPolicy& policy, std::size_t max_in_flight);
  ~CurlMultiGets() override;
  CurlMultiGets(const CurlMultiGets&) = delete;
  CurlMultiGets& operator=(const CurlMultiGets&) = delete;

  void Start(std::size_t id, const std::string& url, const HttpBody& on_body, const std::function<bool()>& keep_going) override;
  void Drive(std::uint64_t wait_ms, std::vector<std::pair<std::size_t, HttpResult>>* ended) override;
  std::size_t in_flight() const override { return active_.size() + failed_to_start_.size(); }

 private:
  struct Flight;  // one GET in flight: its id, its easy handle, its callbacks and what they saw (defined in the .cpp)

  CurlPolicy policy_;
  CURLM* multi_ = nullptr;
  std::size_t max_in_flight_;
  std::vector<CURL*> idle_;                                    // easy handles not in flight, kept for the next GET
  std::map<CURL*, std::unique_ptr<Flight>> active_;            // the GETs in flight, by their easy handle
  std::vector<std::pair<std::size_t, HttpResult>> failed_to_start_;  // GETs that could not start; Drive reports them
};

}  // namespace nevr_cdn
