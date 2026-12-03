#include "cdn/curl_transfer.h"

#include "core/curl_global.h"

namespace nevr_cdn {

namespace {

// The protocols a GET may use: https, or http as well when the policy admits it.
constexpr const char* kAllowedProtocols = "https";
constexpr const char* kPlainHttpProtocols = "http,https";
// libcurl's progress callback returns this to end the transfer (non-zero: CURLE_ABORTED_BY_CALLBACK).
constexpr int kCurlAbortTransfer = 1;
// The Quest transport's numbers (quest/data/curl_transport.h): a connect may take 15 s, and a transfer slower than 1024 bytes a second
// for the stall window (CurlPolicy::stall_seconds) is given up, so a stalled object fails and the next one is tried.
constexpr long kConnectTimeoutSeconds = 15;
constexpr long kMinBytesPerSecond = 1024;

// The state of one transfer, seen from its callbacks.
struct TransferState {
  CURL* curl = nullptr;
  const HttpBody* on_body = nullptr;
  const std::function<bool()>* keep_going = nullptr;
  bool cancelled = false;
};

std::size_t WriteBody(char* data, std::size_t size, std::size_t count, void* userdata) {
  TransferState* state = static_cast<TransferState*>(userdata);
  const std::size_t length = size * count;
  long status = 0;
  curl_easy_getinfo(state->curl, CURLINFO_RESPONSE_CODE, &status);
  // A body the core refuses (over its limit, a status it does not take) ends the transfer as a failure, not as a stop: only
  // keep_going says stop (the Quest transport does the same, quest/data/curl_transport.cpp).
  if (!(*state->on_body)(status, data, length)) return 0;
  return length;
}

int CheckKeepGoing(void* userdata, curl_off_t, curl_off_t, curl_off_t, curl_off_t) {
  TransferState* state = static_cast<TransferState*>(userdata);
  if (state->keep_going != nullptr && *state->keep_going && !(*state->keep_going)()) {
    state->cancelled = true;
    return kCurlAbortTransfer;
  }
  return 0;
}

}  // namespace

CurlSession::CurlSession(const CurlPolicy& policy) : policy_(policy) {}

CurlSession::~CurlSession() { End(); }

void CurlSession::End() {
  if (curl_ != nullptr) {
    curl_easy_cleanup(curl_);
    curl_ = nullptr;
  }
}

HttpResult CurlSession::Get(const std::string& url, const HttpBody& on_body, const std::function<bool()>& keep_going) {
  nevr::EnsureCurlGlobalInit();
  HttpResult out;
  last_http_version_ = 0;
  last_connects_ = 0;
  if (curl_ == nullptr) {
    curl_ = curl_easy_init();
    if (curl_ == nullptr) {
      out.code = static_cast<int>(CURLE_FAILED_INIT);
      return out;
    }
    ++handles_made_;
  }
  TransferState state;
  state.curl = curl_;
  state.on_body = &on_body;
  state.keep_going = &keep_going;
  // Every option a GET uses is set on each GET, so none carries over from the GET before it on the reused handle. The CDN serves each
  // object at its own URL: a redirect is not followed, and it is a failure. The TLS settings are libcurl's defaults, as every other PC
  // libcurl caller in the runtime has them (no CAINFO is set).
  curl_easy_setopt(curl_, CURLOPT_URL, url.c_str());
  curl_easy_setopt(curl_, CURLOPT_PROTOCOLS_STR, policy_.allow_plain_http ? kPlainHttpProtocols : kAllowedProtocols);
  curl_easy_setopt(curl_, CURLOPT_HTTP_VERSION, CURL_HTTP_VERSION_2TLS);
  curl_easy_setopt(curl_, CURLOPT_FOLLOWLOCATION, 0L);
  curl_easy_setopt(curl_, CURLOPT_FAILONERROR, 0L);
  curl_easy_setopt(curl_, CURLOPT_NOSIGNAL, 1L);
  curl_easy_setopt(curl_, CURLOPT_CONNECTTIMEOUT, kConnectTimeoutSeconds);
  curl_easy_setopt(curl_, CURLOPT_LOW_SPEED_LIMIT, kMinBytesPerSecond);
  curl_easy_setopt(curl_, CURLOPT_LOW_SPEED_TIME, policy_.stall_seconds);
  curl_easy_setopt(curl_, CURLOPT_WRITEFUNCTION, &WriteBody);
  curl_easy_setopt(curl_, CURLOPT_WRITEDATA, &state);
  curl_easy_setopt(curl_, CURLOPT_NOPROGRESS, 0L);
  curl_easy_setopt(curl_, CURLOPT_XFERINFOFUNCTION, &CheckKeepGoing);
  curl_easy_setopt(curl_, CURLOPT_XFERINFODATA, &state);
  const CURLcode res = curl_easy_perform(curl_);
  long status = 0;
  curl_easy_getinfo(curl_, CURLINFO_RESPONSE_CODE, &status);
  curl_easy_getinfo(curl_, CURLINFO_HTTP_VERSION, &last_http_version_);
  curl_easy_getinfo(curl_, CURLINFO_NUM_CONNECTS, &last_connects_);
  out.completed = res == CURLE_OK;
  out.status = status;
  out.code = static_cast<int>(res);
  out.cancelled = state.cancelled;
  return out;
}

}  // namespace nevr_cdn
