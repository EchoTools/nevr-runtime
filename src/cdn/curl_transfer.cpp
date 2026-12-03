#include "cdn/curl_transfer.h"

#include <memory>
#include <utility>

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

// The options of one GET, set on an easy handle before it is performed. Every option a GET uses is set on each GET, so none carries over
// from the GET before it on a reused handle. The CDN serves each object at its own URL: a redirect is not followed, and it is a failure.
// The TLS settings are libcurl's defaults, as every other PC libcurl caller in the runtime has them (no CAINFO is set). `state` is the
// transfer's own: its curl, on_body and keep_going are set by the caller before this call.
void SetGetOptions(CURL* curl, const std::string& url, const CurlPolicy& policy, TransferState* state) {
  state->cancelled = false;
  curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
  curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, policy.allow_plain_http ? kPlainHttpProtocols : kAllowedProtocols);
  curl_easy_setopt(curl, CURLOPT_HTTP_VERSION, CURL_HTTP_VERSION_2TLS);
  curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 0L);
  curl_easy_setopt(curl, CURLOPT_FAILONERROR, 0L);
  curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
  curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, kConnectTimeoutSeconds);
  curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, kMinBytesPerSecond);
  curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, policy.stall_seconds);
  curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, &WriteBody);
  curl_easy_setopt(curl, CURLOPT_WRITEDATA, state);
  curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
  curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, &CheckKeepGoing);
  curl_easy_setopt(curl, CURLOPT_XFERINFODATA, state);
}

}  // namespace

// One GET in flight. Its callbacks are copies: the caller's functors live only for the Start call. The state points into this object, which
// the active map owns, so the pointers the callbacks see stay valid until the GET is reported.
struct CurlMultiGets::Flight {
  std::size_t id = 0;
  CURL* easy = nullptr;
  HttpBody on_body;
  std::function<bool()> keep_going;
  TransferState state;
};

CurlSession::CurlSession(const CurlPolicy& policy) : policy_(policy) {}

CurlSession::~CurlSession() { End(); }

void CurlSession::End() {
  if (curl_ != nullptr) {
    curl_easy_cleanup(curl_);
    curl_ = nullptr;
  }
}

HttpResult CurlSession::Get(const std::string& url, const HttpBody& on_body, const std::function<bool()>& keep_going) {
  return GetFrom(url, 0, on_body, keep_going);
}

HttpResult CurlSession::GetFrom(const std::string& url, std::uint64_t from, const HttpBody& on_body, const std::function<bool()>& keep_going) {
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
  SetGetOptions(curl_, url, policy_, &state);
  // A GET from `from` asks for the rest of the object (206); a GET from the start clears the range an earlier GET left on this handle.
  const std::string range = from > 0 ? std::to_string(from) + "-" : std::string();
  curl_easy_setopt(curl_, CURLOPT_RANGE, from > 0 ? range.c_str() : nullptr);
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

CurlMultiGets::CurlMultiGets(const CurlPolicy& policy, std::size_t max_in_flight)
    : policy_(policy), max_in_flight_(max_in_flight) {
  nevr::EnsureCurlGlobalInit();
  multi_ = curl_multi_init();
  if (multi_ != nullptr) {
    // The connections of the GETs in flight stay cached for the GETs after them (up to one per GET in flight), and the GETs in flight
    // share one HTTP/2 connection where libcurl has HTTP/2 (CURLPIPE_MULTIPLEX).
    curl_multi_setopt(multi_, CURLMOPT_MAXCONNECTS, static_cast<long>(max_in_flight_));
    curl_multi_setopt(multi_, CURLMOPT_PIPELINING, CURLPIPE_MULTIPLEX);
  }
}

CurlMultiGets::~CurlMultiGets() {
  for (auto& entry : active_) {
    if (multi_ != nullptr) curl_multi_remove_handle(multi_, entry.first);
    curl_easy_cleanup(entry.first);
  }
  active_.clear();
  for (CURL* easy : idle_) curl_easy_cleanup(easy);
  idle_.clear();
  if (multi_ != nullptr) curl_multi_cleanup(multi_);
}

void CurlMultiGets::Start(std::size_t id, const std::string& url, const HttpBody& on_body, const std::function<bool()>& keep_going) {
  nevr::EnsureCurlGlobalInit();
  CURL* easy = nullptr;
  if (!idle_.empty()) {
    easy = idle_.back();
    idle_.pop_back();
  } else {
    easy = curl_easy_init();
  }
  if (multi_ == nullptr || easy == nullptr) {
    if (easy != nullptr) idle_.push_back(easy);
    HttpResult out;
    out.code = static_cast<int>(CURLE_FAILED_INIT);
    failed_to_start_.emplace_back(id, out);
    return;
  }
  std::unique_ptr<Flight> flight = std::make_unique<Flight>();
  flight->id = id;
  flight->easy = easy;
  flight->on_body = on_body;
  flight->keep_going = keep_going;
  flight->state.curl = easy;
  flight->state.on_body = &flight->on_body;
  flight->state.keep_going = &flight->keep_going;
  SetGetOptions(easy, url, policy_, &flight->state);
  // A GET waits for a connection an earlier GET is still opening, and rides it when it can multiplex, rather than opening its own.
  curl_easy_setopt(easy, CURLOPT_PIPEWAIT, 1L);
  if (curl_multi_add_handle(multi_, easy) != CURLM_OK) {
    idle_.push_back(easy);
    HttpResult out;
    out.code = static_cast<int>(CURLE_FAILED_INIT);
    failed_to_start_.emplace_back(id, out);
    return;
  }
  active_.emplace(easy, std::move(flight));
}

void CurlMultiGets::Drive(std::uint64_t wait_ms, std::vector<std::pair<std::size_t, HttpResult>>* ended) {
  for (const auto& report : failed_to_start_) ended->push_back(report);
  failed_to_start_.clear();
  if (multi_ == nullptr || active_.empty()) return;
  int running = 0;
  curl_multi_perform(multi_, &running);
  if (running > 0) {
    curl_multi_poll(multi_, nullptr, 0, static_cast<int>(wait_ms), nullptr);
    curl_multi_perform(multi_, &running);
  }
  CURLMsg* message = nullptr;
  int left = 0;
  while ((message = curl_multi_info_read(multi_, &left)) != nullptr) {
    if (message->msg != CURLMSG_DONE) continue;
    const auto found = active_.find(message->easy_handle);
    if (found == active_.end()) continue;
    std::unique_ptr<Flight> flight = std::move(found->second);
    active_.erase(found);
    curl_multi_remove_handle(multi_, flight->easy);
    long status = 0;
    curl_easy_getinfo(flight->easy, CURLINFO_RESPONSE_CODE, &status);
    HttpResult out;
    out.completed = message->data.result == CURLE_OK;
    out.status = status;
    out.code = static_cast<int>(message->data.result);
    out.cancelled = flight->state.cancelled;
    ended->emplace_back(flight->id, out);
    idle_.push_back(flight->easy);
  }
}

}  // namespace nevr_cdn
