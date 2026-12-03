/* libcurl GETs for the PC's CDN Env (env_windows.h; docs/adr/0045-cdn-texture-delivery.md, the PC fetch).
 *
 * A CurlSession is one reused libcurl easy handle. Its first GET creates the handle; a later GET uses the same handle, so the connection
 * an earlier GET opened is still open for it, and the objects of one fetch are requested over one connection rather than one connection
 * each. Every GET asks for HTTP/2 (CURL_HTTP_VERSION_2TLS): a server that speaks HTTP/2 over TLS carries the GETs as streams, and one that
 * does not answers HTTP/1.1 on the same handle. End() closes the handle's connections; the Env calls it when a prefetch ends, and the
 * destructor calls it too.
 *
 * The rules a GET keeps are those of a GET on its own handle: https only (unless the policy admits http), no redirects, a connect timeout,
 * the stall window of the policy, and keep_going polled while the transfer runs.
 *
 * Built without exceptions. The PC runtime and the Quest host tree's native test compile it alike.
 */
#pragma once

#include <curl/curl.h>

#include <cstddef>
#include <functional>
#include <string>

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

}  // namespace nevr_cdn
