// Issue #39: the ServerDB bearer token on reconnect.
//
// WebSocketClient::Connect hands the bearer token to ixwebsocket once, as an
// extra header. ixwebsocket's automatic reconnect calls WebSocket::connect()
// again, and that copies the STORED _extraHeaders (IXWebSocket.cpp:210 in
// v11.4.6) — so every reconnect presents the token that was valid at the first
// Connect. Nakama rejects an expired JWT at the upgrade with 401
// (socket_ws.go / nevr_ws_acceptor.go -> parseToken, jwt.WithExpirationRequired),
// so a reconnect after the token's TTL can never succeed on its own.
//
// These tests drive the real ixwebsocket client against a scripted upgrade
// server on loopback and record the Authorization header of every handshake.

#include <winsock2.h>
#include <ws2tcpip.h>

#include <gtest/gtest.h>

#include <ixwebsocket/IXNetSystem.h>
#include <ixwebsocket/IXWebSocket.h>
#include <ixwebsocket/IXWebSocketHandshakeKeyGen.h>
#include <ixwebsocket/IXWebSocketMessage.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <condition_variable>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <future>
#include <memory>
#include <mutex>
#include <new>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "abi/symbols.h"
#include "runtime/server/bearer_reconnect_auth.h"
#include "runtime/server/serialized_mint.h"
#include "runtime/server/websocket_client.h"
#include "runtime/tests/test_log_cap.h"

namespace {
std::mutex g_logMutex;
std::vector<std::string> g_logLines;
}  // namespace

VOID Log(EchoVR::LogLevel, const CHAR* format, ...) {
  char buffer[1024] = {};
  va_list args;
  va_start(args, format);
  std::vsnprintf(buffer, sizeof(buffer), format, args);
  va_end(args);
  std::lock_guard<std::mutex> lock(g_logMutex);
  nevr_test_log_cap::Append(g_logLines, buffer);
}

namespace {

void ClearLog() {
  std::lock_guard<std::mutex> lock(g_logMutex);
  g_logLines.clear();
}

bool LogContains(const std::string& needle) {
  std::lock_guard<std::mutex> lock(g_logMutex);
  return std::any_of(g_logLines.begin(), g_logLines.end(),
                     [&needle](const std::string& line) { return line.find(needle) != std::string::npos; });
}

std::string Lower(std::string text) {
  std::transform(text.begin(), text.end(), text.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return text;
}

// Returns the value of `name` (case-insensitive) from a raw HTTP request head,
// or "<absent>" when the request did not carry it.
std::string HeaderValue(const std::string& request, const std::string& name) {
  const std::string wanted = Lower(name) + ":";
  size_t lineStart = 0;
  while (lineStart < request.size()) {
    size_t lineEnd = request.find("\r\n", lineStart);
    if (lineEnd == std::string::npos) lineEnd = request.size();
    const std::string line = request.substr(lineStart, lineEnd - lineStart);
    if (Lower(line.substr(0, wanted.size())) == wanted) {
      size_t valueStart = wanted.size();
      while (valueStart < line.size() && line[valueStart] == ' ') ++valueStart;
      return line.substr(valueStart);
    }
    lineStart = lineEnd + 2;
  }
  return "<absent>";
}

std::string EncodeServerDbMessage(EchoVR::SymbolId messageId, const std::string& payload);

// RFC 6455 frame header bytes a server writes: FIN with the binary opcode, FIN with the close opcode.
constexpr unsigned char kFinalBinaryFrameByte = 0x82;
constexpr unsigned char kCloseFrameByte = 0x88;
// The one-byte payload of a BroadcasterRegistrationFailure: code 10 is BroadcasterRegistration_Failure
// (nakama server/evr/broadcaster_registration_failure.go, the 11th value of the iota list).
constexpr int kRefusalCodeByte = 10;
// What the frame observer records for a frame with no payload byte.
constexpr int kNoCodeByte = -1;
// The close code ixwebsocket reports for a close frame with no body (WebSocketCloseConstants::kNoStatusCodeErrorCode).
constexpr uint16_t kNoStatusCloseCode = 1005;
// A frame payload up to this many bytes has a one-byte length field (RFC 6455 section 5.2).
constexpr size_t kShortPayloadLimit = 126;

// Accepts one connection per script step and answers its upgrade request with
// the scripted reply. Records the Authorization header of every handshake.
class ScriptedUpgradeServer {
 public:
  enum class Reply {
    AcceptThenDrop,  // 101, then close the socket: the client sees a dropped link
    AcceptAndHold,   // 101, keep the socket open until teardown
    Reject401,       // what Nakama answers to an expired or invalid JWT
    Reject503,       // a failure that has nothing to do with the token
    RefuseFrameThenClose,  // 101, one binary frame carrying the refusal, then an empty close frame (errFailedRegistration)
  };

  explicit ScriptedUpgradeServer(std::vector<Reply> script) : script_(std::move(script)) {
    WSADATA wsaData = {};
    started_ = WSAStartup(MAKEWORD(2, 2), &wsaData) == 0;
    listener_ = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    sockaddr_in addr = {};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = 0;
    if (listener_ == INVALID_SOCKET ||
        bind(listener_, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) != 0 ||
        listen(listener_, 8) != 0) {
      return;
    }
    sockaddr_in bound = {};
    int boundLen = sizeof(bound);
    if (getsockname(listener_, reinterpret_cast<sockaddr*>(&bound), &boundLen) != 0) return;
    port_ = ntohs(bound.sin_port);
    thread_ = std::thread([this]() { Serve(); });
  }

  ~ScriptedUpgradeServer() {
    if (listener_ != INVALID_SOCKET) closesocket(listener_);
    if (thread_.joinable()) thread_.join();
    for (SOCKET held : held_) closesocket(held);
    if (started_) WSACleanup();
  }

  ScriptedUpgradeServer(const ScriptedUpgradeServer&) = delete;
  ScriptedUpgradeServer& operator=(const ScriptedUpgradeServer&) = delete;

  uint16_t Port() const { return port_; }

  bool WaitForHandshakes(size_t count, std::chrono::milliseconds timeout) {
    std::unique_lock<std::mutex> lock(mutex_);
    return cv_.wait_for(lock, timeout, [this, count]() { return authorizations_.size() >= count; });
  }

  std::vector<std::string> Authorizations() {
    std::lock_guard<std::mutex> lock(mutex_);
    return authorizations_;
  }

 private:
  void Serve() {
    for (Reply reply : script_) {
      SOCKET client = accept(listener_, nullptr, nullptr);
      if (client == INVALID_SOCKET) return;
      const std::string request = ReadRequestHead(client);
      {
        std::lock_guard<std::mutex> lock(mutex_);
        authorizations_.push_back(HeaderValue(request, "Authorization"));
      }
      cv_.notify_all();
      switch (reply) {
        case Reply::AcceptThenDrop:
          SendAll(client, UpgradeResponse(request));
          shutdown(client, SD_BOTH);
          closesocket(client);
          break;
        case Reply::AcceptAndHold:
          SendAll(client, UpgradeResponse(request));
          held_.push_back(client);
          break;
        case Reply::Reject401:
          SendAll(client, "HTTP/1.1 401 Unauthorized\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
          shutdown(client, SD_BOTH);
          closesocket(client);
          break;
        case Reply::Reject503:
          SendAll(client, "HTTP/1.1 503 Service Unavailable\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
          shutdown(client, SD_BOTH);
          closesocket(client);
          break;
        case Reply::RefuseFrameThenClose:
          SendAll(client, UpgradeResponse(request));
          SendAll(client, ServerFrame(kFinalBinaryFrameByte,
                                      EncodeServerDbMessage(EchoVR::Symbols::Tcp::LobbyRegistrationFailure,
                                                            std::string(1, static_cast<char>(kRefusalCodeByte)))));
          SendAll(client, ServerFrame(kCloseFrameByte, std::string()));
          shutdown(client, SD_BOTH);
          closesocket(client);
          break;
      }
    }
  }

  static std::string ReadRequestHead(SOCKET client) {
    std::string request;
    char chunk[512];
    while (request.find("\r\n\r\n") == std::string::npos && request.size() < 16384) {
      const int received = recv(client, chunk, sizeof(chunk), 0);
      if (received <= 0) break;
      request.append(chunk, static_cast<size_t>(received));
    }
    return request;
  }

  static std::string UpgradeResponse(const std::string& request) {
    char accept[29] = {};
    // WebSocketHandshakeKeyGen is in the global namespace in ixwebsocket 11.4.6.
    ::WebSocketHandshakeKeyGen::generate(HeaderValue(request, "Sec-WebSocket-Key"), accept);
    return std::string("HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n") +
           "Sec-WebSocket-Accept: " + accept + "\r\n\r\n";
  }

  // One unmasked server-to-client frame. A payload past the one-byte length field is not written: the test then
  // sees no frame and fails on that.
  static std::string ServerFrame(unsigned char firstByte, const std::string& payload) {
    if (payload.size() >= kShortPayloadLimit) return std::string();
    std::string frame;
    frame.push_back(static_cast<char>(firstByte));
    frame.push_back(static_cast<char>(payload.size()));
    return frame + payload;
  }

  static void SendAll(SOCKET client, const std::string& data) {
    size_t sent = 0;
    while (sent < data.size()) {
      const int n = send(client, data.data() + sent, static_cast<int>(data.size() - sent), 0);
      if (n <= 0) return;
      sent += static_cast<size_t>(n);
    }
  }

  std::vector<Reply> script_;
  bool started_ = false;
  SOCKET listener_ = INVALID_SOCKET;
  uint16_t port_ = 0;
  std::thread thread_;
  std::vector<SOCKET> held_;
  std::mutex mutex_;
  std::condition_variable cv_;
  std::vector<std::string> authorizations_;
};

constexpr std::chrono::milliseconds kHandshakeWait(10000);

std::string UriFor(const ScriptedUpgradeServer& server) {
  return "ws://127.0.0.1:" + std::to_string(server.Port()) + "/nevr";
}

void DeliverForTest(WebSocketClient& client, ix::WebSocketMessageType type, const std::string& body,
                    bool binary = false, int httpStatus = 0) {
  ix::WebSocketErrorInfo error;
  error.http_status = httpStatus;
  auto message = std::make_unique<ix::WebSocketMessage>(type, body, body.size(), error,
                                                         ix::WebSocketOpenInfo(), ix::WebSocketCloseInfo(), binary);
  client.TestDeliverMessage(message);
}

// One ServerDB message as the wire carries it: the magic, the message id, the payload length, the payload.
std::string EncodeServerDbMessage(EchoVR::SymbolId messageId, const std::string& payload) {
  constexpr uint64_t kWireMagic = 0xBB8CE7A278BB40F6ULL;
  std::string frame(sizeof(kWireMagic) + sizeof(messageId) + sizeof(uint64_t) + payload.size(), '\0');
  const uint64_t length = payload.size();
  std::memcpy(frame.data(), &kWireMagic, sizeof(kWireMagic));
  std::memcpy(frame.data() + sizeof(kWireMagic), &messageId, sizeof(messageId));
  std::memcpy(frame.data() + sizeof(kWireMagic) + sizeof(messageId), &length, sizeof(length));
  if (!payload.empty()) std::memcpy(frame.data() + frame.size() - payload.size(), payload.data(), payload.size());
  return frame;
}

}  // namespace

TEST(WebSocketClientCallbackBoundary, ContainsConnectionHandlerExceptionAndAcceptsNextEvent) {
  ClearLog();
  WebSocketClient client;
  client.SetConnectionHandler([](BOOL) { throw std::runtime_error("connection-secret-sentinel"); });
  const std::string empty;
  EXPECT_NO_THROW(DeliverForTest(client, ix::WebSocketMessageType::Open, empty));
  EXPECT_TRUE(client.IsConnected());
  EXPECT_TRUE(LogContains("callback threw and was CONTAINED at=WebSocketClient::OnMessage"));
  EXPECT_FALSE(LogContains("connection-secret-sentinel"));

  int laterCalls = 0;
  client.SetConnectionHandler([&](BOOL) { ++laterCalls; });
  EXPECT_NO_THROW(DeliverForTest(client, ix::WebSocketMessageType::Open, empty));
  EXPECT_EQ(laterCalls, 1);
}

TEST(WebSocketClientCallbackBoundary, ContainsBearerRefreshExceptionAndAcceptsNextError) {
  ClearLog();
  WebSocketClient client;
  client.TestSetBearerToken("original-token");
  client.SetBearerTokenRefresher([]() -> std::string { throw std::runtime_error("token-secret-sentinel"); });
  const std::string empty;
  EXPECT_NO_THROW(DeliverForTest(client, ix::WebSocketMessageType::Error, empty, false, 401));
  EXPECT_TRUE(LogContains("callback threw and was CONTAINED at=WebSocketClient::OnMessage"));
  EXPECT_FALSE(LogContains("token-secret-sentinel"));

  client.SetBearerTokenRefresher([] { return std::string("replacement-token"); });
  EXPECT_NO_THROW(DeliverForTest(client, ix::WebSocketMessageType::Error, empty, false, 401));
  EXPECT_TRUE(LogContains("Bearer token replaced after HTTP 401 refresh_count=1"));
}

TEST(WebSocketClientCallbackBoundary, QueueAppendExceptionReleasesLockForNextMessage) {
  ClearLog();
  WebSocketClient encoder;
  const std::uint8_t payload = 0x42;
  ASSERT_TRUE(encoder.Send(0x1234, &payload, 1));
  const auto queued = encoder.TestCopyPendingMessages();
  ASSERT_EQ(queued.size(), 1U);

  // Owned by a shared_ptr so the probe thread below can outlive this function on the failure path.
  auto client = std::make_shared<WebSocketClient>();
  client->TestSetBeforeReceiveEnqueue([] { throw std::bad_alloc(); });
  EXPECT_NO_THROW(DeliverForTest(*client, ix::WebSocketMessageType::Message, queued.front(), true));
  EXPECT_TRUE(LogContains("callback threw and was CONTAINED at=WebSocketClient::OnMessage"));
  EXPECT_TRUE(LogContains("failure=1"));

  // The lock must be free for another thread. Re-locking on this thread proves nothing: a leaked std::mutex is
  // undefined behaviour to re-lock, and a leaked recursive lock would pass. The probe waits on the receive mutex
  // from a second thread, with a deadline.
  auto probed = std::make_shared<std::promise<void>>();
  std::future<void> probedDone = probed->get_future();
  std::thread probe([client, probed]() {
    client->TestCopyPendingMessages();
    probed->set_value();
  });
  constexpr auto kProbeDeadline = std::chrono::seconds(5);
  const bool released = probedDone.wait_for(kProbeDeadline) == std::future_status::ready;
  if (released) {
    probe.join();
  } else {
    probe.detach();
  }
  EXPECT_TRUE(released) << "receive mutex still held by the thread that threw";

  client->TestSetBeforeReceiveEnqueue({});
  EXPECT_NO_THROW(DeliverForTest(*client, ix::WebSocketMessageType::Message, queued.front(), true));
  int received = 0;
  client->SetMessageHandler([&](EchoVR::SymbolId id, VOID* bytes, UINT64 size) {
    EXPECT_EQ(id, 0x1234U);
    ASSERT_NE(bytes, nullptr);
    ASSERT_EQ(size, 1U);
    EXPECT_EQ(*static_cast<std::uint8_t*>(bytes), payload);
    ++received;
  });
  client->ProcessReceivedMessages();
  EXPECT_EQ(received, 1);
}

// The log sink is capped: a loop that logs on every pass ends the process instead of growing the sink until
// memory runs out. The handler is replaced here to observe the overflow.
static size_t g_capOverflowCalls = 0;
static void CountCapOverflow(size_t) { ++g_capOverflowCalls; }

// A frame whose messages are more than the receive queue takes: the receive observer sees every message of the frame, and the
// queue's drop Warning counts the messages it could not queue and names the first one, so a dropped registration answer or
// session end is visible to the watchdogs and to the log.
TEST(WebSocketClientReceive, AFullQueueStillShowsEveryMessageToTheObserverAndNamesTheFirstDropped) {
  ClearLog();
  WebSocketClient client;
  std::vector<EchoVR::SymbolId> observed;
  client.SetReceiveObserver([&observed](EchoVR::SymbolId msgId, VOID*, UINT64) { observed.push_back(msgId); });
  constexpr size_t kQueueLimit = 1024;
  constexpr EchoVR::SymbolId kDroppedId = 0x2222;
  std::string frame;
  for (size_t i = 0; i < kQueueLimit; ++i) frame += EncodeServerDbMessage(1, "");
  frame += EncodeServerDbMessage(kDroppedId, "");
  DeliverForTest(client, ix::WebSocketMessageType::Message, frame, true);
  EXPECT_EQ(observed.size(), kQueueLimit + 1);
  ASSERT_FALSE(observed.empty());
  EXPECT_EQ(observed.back(), kDroppedId);
  EXPECT_TRUE(LogContains("dropped 1 frame message"));
  EXPECT_TRUE(LogContains("first msgId 0x2222"));
}

// The refusal is the frame the service sends just before it closes (nakama errFailedRegistration: the frame, then Close's
// empty close frame). Over the real socket, ixwebsocket hands the frame to the receive observer before it reports the
// close, which is the order the registration tracker depends on (#2374).
TEST(WebSocketClientReceive, ARefusalFrameBeforeAnEmptyCloseReachesTheObserverBeforeTheClose) {
  using Reply = ScriptedUpgradeServer::Reply;
  ScriptedUpgradeServer server({Reply::RefuseFrameThenClose});
  ASSERT_NE(server.Port(), 0);

  // Declared before the client: the client's destructor can still run a close callback, so the state must outlive it.
  std::mutex mutex;
  std::condition_variable cv;
  std::vector<std::string> order;  // "frame" or "close", in the order the callbacks ran
  std::vector<EchoVR::SymbolId> frameIds;
  std::vector<int> frameCodes;
  std::vector<int> closeCodes;

  WebSocketClient client;
  // One connection only: the server accepts once, so a reconnect would wait on a listener nobody serves.
  client.DisableReconnection();
  client.SetReceiveObserver([&](EchoVR::SymbolId msgId, VOID* data, UINT64 size) {
    std::lock_guard<std::mutex> lock(mutex);
    order.push_back("frame");
    frameIds.push_back(msgId);
    frameCodes.push_back(size == 0 ? kNoCodeByte : static_cast<const unsigned char*>(data)[0]);
  });
  client.SetCloseObserver([&](int closeCode, uint64_t) {
    std::lock_guard<std::mutex> lock(mutex);
    order.push_back("close");
    closeCodes.push_back(closeCode);
    cv.notify_all();
  });

  const std::string uri = UriFor(server);
  ASSERT_TRUE(client.Connect(uri.c_str()));
  std::unique_lock<std::mutex> waitLock(mutex);
  ASSERT_TRUE(cv.wait_for(waitLock, kHandshakeWait, [&closeCodes]() { return !closeCodes.empty(); }));
  EXPECT_EQ(order, (std::vector<std::string>{"frame", "close"}));
  EXPECT_EQ(frameIds, (std::vector<EchoVR::SymbolId>{EchoVR::Symbols::Tcp::LobbyRegistrationFailure}));
  EXPECT_EQ(frameCodes, (std::vector<int>{kRefusalCodeByte}));
  EXPECT_EQ(closeCodes, (std::vector<int>{kNoStatusCloseCode}));
}

TEST(WebSocketClientAuth, ASpinningLoggerStopsGrowingTheLogSinkAtTheCap) {
  ClearLog();
  g_capOverflowCalls = 0;
  nevr_test_log_cap::g_overflowHandler = CountCapOverflow;
  for (size_t i = 0; i < nevr_test_log_cap::kMaxLines + 20; ++i) Log(EchoVR::LogLevel::Info, "spin %zu", i);
  // Empty the sink before the default handler comes back (see test_behavioral.cpp).
  size_t held = 0;
  {
    std::lock_guard<std::mutex> lock(g_logMutex);
    held = g_logLines.size();
    g_logLines.clear();
  }
  nevr_test_log_cap::g_overflowHandler = nevr_test_log_cap::EndProcessOnOverflow;
  EXPECT_EQ(held, 10000u);
  EXPECT_EQ(nevr_test_log_cap::kMaxLines, 10000u);
  EXPECT_EQ(g_capOverflowCalls, 20u);
}

// The library behaviour the fix depends on, pinned: with nothing to replace it,
// every automatic reconnect presents the header stored at Connect — including
// after the server has said 401 to it.
TEST(WebSocketClientAuth, ReconnectWithoutRefresherReusesTheConnectTimeToken) {
  ClearLog();
  using Reply = ScriptedUpgradeServer::Reply;
  ScriptedUpgradeServer server({Reply::AcceptThenDrop, Reply::Reject401, Reply::AcceptAndHold});
  ASSERT_NE(server.Port(), 0);

  WebSocketClient client;
  const std::string uri = UriFor(server);
  ASSERT_TRUE(client.Connect(uri.c_str(), "token-at-connect"));
  ASSERT_TRUE(server.WaitForHandshakes(3, kHandshakeWait));
  client.DisableReconnection();

  const auto seen = server.Authorizations();
  ASSERT_GE(seen.size(), 3U);
  EXPECT_EQ(seen[0], "Bearer token-at-connect");
  EXPECT_EQ(seen[1], "Bearer token-at-connect");
  EXPECT_EQ(seen[2], "Bearer token-at-connect");
}

// The fix: a 401 on reconnect makes the client mint a token, and the next
// attempt presents it.
TEST(WebSocketClientAuth, Reconnect401MintsAFreshTokenForTheNextAttempt) {
  ClearLog();
  using Reply = ScriptedUpgradeServer::Reply;
  ScriptedUpgradeServer server({Reply::AcceptThenDrop, Reply::Reject401, Reply::AcceptAndHold});
  ASSERT_NE(server.Port(), 0);

  WebSocketClient client;
  std::atomic<int> refreshes{0};
  client.SetBearerTokenRefresher([&refreshes]() {
    ++refreshes;
    return std::string("token-after-401");
  });
  const std::string uri = UriFor(server);
  ASSERT_TRUE(client.Connect(uri.c_str(), "token-at-connect"));
  ASSERT_TRUE(server.WaitForHandshakes(3, kHandshakeWait));
  client.DisableReconnection();

  const auto seen = server.Authorizations();
  ASSERT_GE(seen.size(), 3U);
  EXPECT_EQ(seen[0], "Bearer token-at-connect");
  EXPECT_EQ(seen[1], "Bearer token-at-connect");  // the drop alone does not mint
  EXPECT_EQ(seen[2], "Bearer token-after-401");
  EXPECT_EQ(refreshes.load(), 1);
  EXPECT_TRUE(LogContains("rejected the bearer token (HTTP 401) — re-acquiring"));
  EXPECT_TRUE(LogContains("Bearer token replaced after HTTP 401 refresh_count=1"));
}

// A failure that is not about the token must not call the auth endpoint.
TEST(WebSocketClientAuth, NonAuthFailureDoesNotMintAToken) {
  ClearLog();
  using Reply = ScriptedUpgradeServer::Reply;
  ScriptedUpgradeServer server({Reply::AcceptThenDrop, Reply::Reject503, Reply::AcceptAndHold});
  ASSERT_NE(server.Port(), 0);

  WebSocketClient client;
  std::atomic<int> refreshes{0};
  client.SetBearerTokenRefresher([&refreshes]() {
    ++refreshes;
    return std::string("unexpected");
  });
  const std::string uri = UriFor(server);
  ASSERT_TRUE(client.Connect(uri.c_str(), "token-at-connect"));
  ASSERT_TRUE(server.WaitForHandshakes(3, kHandshakeWait));
  client.DisableReconnection();

  const auto seen = server.Authorizations();
  ASSERT_GE(seen.size(), 3U);
  EXPECT_EQ(seen[2], "Bearer token-at-connect");
  EXPECT_EQ(refreshes.load(), 0);
}

// When minting fails the stored token stays, and the failure is logged loudly.
TEST(WebSocketClientAuth, FailedMintKeepsTheTokenAndLogsTheFailure) {
  ClearLog();
  using Reply = ScriptedUpgradeServer::Reply;
  ScriptedUpgradeServer server({Reply::AcceptThenDrop, Reply::Reject401, Reply::AcceptAndHold});
  ASSERT_NE(server.Port(), 0);

  WebSocketClient client;
  client.SetBearerTokenRefresher([]() { return std::string(); });
  const std::string uri = UriFor(server);
  ASSERT_TRUE(client.Connect(uri.c_str(), "token-at-connect"));
  ASSERT_TRUE(server.WaitForHandshakes(3, kHandshakeWait));
  client.DisableReconnection();

  const auto seen = server.Authorizations();
  ASSERT_GE(seen.size(), 3U);
  EXPECT_EQ(seen[2], "Bearer token-at-connect");
  EXPECT_TRUE(LogContains("Bearer token re-acquisition failed"));
}

// ---------------------------------------------------------------------------
// #114: BearerReconnectAuth, the telemetry socket's equivalent of the above. The same scripted
// server and a bare ix::WebSocket wired the way TelemetryStreamer::Connect wires it.
// ---------------------------------------------------------------------------
namespace {

class BearerSocket {
 public:
  BearerSocket(const std::string& uri, const std::string& token, BearerReconnectAuth::Refresher refresher)
      : auth_("[TEST.BEARER]") {
    ix::initNetSystem();
    ws_.setUrl(uri);
    auth_.Attach(ws_, token, std::move(refresher));
    ws_.enableAutomaticReconnection();
    ws_.setMinWaitBetweenReconnectionRetries(50);
    ws_.setMaxWaitBetweenReconnectionRetries(200);
    ws_.setOnMessageCallback([this](const ix::WebSocketMessagePtr& msg) {
      if (msg->type == ix::WebSocketMessageType::Error) auth_.OnError(msg->errorInfo.http_status);
    });
    ws_.start();
  }
  void StopReconnecting() {
    ws_.disableAutomaticReconnection();
    ws_.stop();
  }
  ~BearerSocket() { ws_.stop(); }
  BearerReconnectAuth& Auth() { return auth_; }

 private:
  ix::WebSocket ws_;
  BearerReconnectAuth auth_;
};

}  // namespace

TEST(BearerReconnectAuth, Reconnect401MintsAFreshTokenForTheNextAttempt) {
  ClearLog();
  using Reply = ScriptedUpgradeServer::Reply;
  ScriptedUpgradeServer server({Reply::AcceptThenDrop, Reply::Reject401, Reply::AcceptAndHold});
  ASSERT_NE(server.Port(), 0);

  std::atomic<int> refreshes{0};
  BearerSocket socket(UriFor(server), "token-at-connect", [&refreshes]() {
    ++refreshes;
    return std::string("token-after-401");
  });
  ASSERT_TRUE(server.WaitForHandshakes(3, kHandshakeWait));
  socket.StopReconnecting();

  const auto seen = server.Authorizations();
  ASSERT_GE(seen.size(), 3U);
  EXPECT_EQ(seen[0], "Bearer token-at-connect");
  EXPECT_EQ(seen[1], "Bearer token-at-connect");  // the drop alone does not mint
  EXPECT_EQ(seen[2], "Bearer token-after-401");
  EXPECT_EQ(refreshes.load(), 1);
  EXPECT_EQ(socket.Auth().RefreshCount(), 1U);
  EXPECT_TRUE(LogContains("rejected the bearer token (HTTP 401) — re-acquiring"));
}

// A configured telemetry_token has no refresher: the 401 is logged and the token is presented again.
TEST(BearerReconnectAuth, FixedTokenIsNotReplacedAndTheRejectionIsLogged) {
  ClearLog();
  using Reply = ScriptedUpgradeServer::Reply;
  ScriptedUpgradeServer server({Reply::AcceptThenDrop, Reply::Reject401, Reply::AcceptAndHold});
  ASSERT_NE(server.Port(), 0);

  BearerSocket socket(UriFor(server), "configured-token", nullptr);
  ASSERT_TRUE(server.WaitForHandshakes(3, kHandshakeWait));
  socket.StopReconnecting();

  const auto seen = server.Authorizations();
  ASSERT_GE(seen.size(), 3U);
  EXPECT_EQ(seen[2], "Bearer configured-token");
  EXPECT_EQ(socket.Auth().RefreshCount(), 0U);
  EXPECT_TRUE(LogContains("not refreshable (configured token)"));
}

TEST(BearerReconnectAuth, NonAuthFailureDoesNotMintAToken) {
  ClearLog();
  using Reply = ScriptedUpgradeServer::Reply;
  ScriptedUpgradeServer server({Reply::AcceptThenDrop, Reply::Reject503, Reply::AcceptAndHold});
  ASSERT_NE(server.Port(), 0);

  std::atomic<int> refreshes{0};
  BearerSocket socket(UriFor(server), "token-at-connect", [&refreshes]() {
    ++refreshes;
    return std::string("unexpected");
  });
  ASSERT_TRUE(server.WaitForHandshakes(3, kHandshakeWait));
  socket.StopReconnecting();

  const auto seen = server.Authorizations();
  ASSERT_GE(seen.size(), 3U);
  EXPECT_EQ(seen[2], "Bearer token-at-connect");
  EXPECT_EQ(refreshes.load(), 0);
}

TEST(BearerReconnectAuth, FailedMintKeepsTheTokenAndLogsTheFailure) {
  ClearLog();
  using Reply = ScriptedUpgradeServer::Reply;
  ScriptedUpgradeServer server({Reply::AcceptThenDrop, Reply::Reject401, Reply::AcceptAndHold});
  ASSERT_NE(server.Port(), 0);

  BearerSocket socket(UriFor(server), "token-at-connect", []() { return std::string(); });
  ASSERT_TRUE(server.WaitForHandshakes(3, kHandshakeWait));
  socket.StopReconnecting();

  const auto seen = server.Authorizations();
  ASSERT_GE(seen.size(), 3U);
  EXPECT_EQ(seen[2], "Bearer token-at-connect");
  EXPECT_TRUE(LogContains("bearer token re-acquisition failed"));
}

// #246: a server that rejects even a fresh token must not cost a mint per 401. A bare ix::WebSocket
// that is never started is enough: OnError only needs automatic reconnection enabled.
TEST(BearerReconnectAuth, RepeatedRejectionsMintOncePerInterval) {
  ClearLog();
  ix::WebSocket ws;
  ws.enableAutomaticReconnection();
  std::atomic<int> mints{0};
  BearerReconnectAuth auth("[TEST.BEARER]", std::chrono::hours(1));
  auth.Attach(ws, "t0", [&mints]() {
    ++mints;
    return std::string("t-fresh");
  });
  for (int i = 0; i < 5; ++i) auth.OnError(401);
  EXPECT_EQ(mints.load(), 1);
  EXPECT_EQ(auth.RefreshCount(), 1U);
  EXPECT_TRUE(LogContains("not re-acquiring again within"));
}

// #254: Disconnect() joins ixwebsocket's thread; a 401 arriving during the stop must not start another
// mint (a mint can block 10 s in HTTP). Attach() re-arms for the next Connect.
TEST(BearerReconnectAuth, CancelStopsFurtherMintsUntilTheNextAttach) {
  ix::WebSocket ws;
  ws.enableAutomaticReconnection();
  std::atomic<int> mints{0};
  BearerReconnectAuth auth("[TEST.BEARER]", std::chrono::milliseconds(0));
  const auto refresher = [&mints]() {
    ++mints;
    return std::string("t-fresh");
  };
  auth.Attach(ws, "t0", refresher);
  auth.OnError(401);
  EXPECT_EQ(mints.load(), 1);

  auth.Cancel();
  auth.OnError(401);
  auth.OnError(401);
  EXPECT_EQ(mints.load(), 1) << "no mint after Cancel";
  EXPECT_EQ(auth.RefreshCount(), 1U);

  auth.Attach(ws, "t1", refresher);
  auth.OnError(401);
  EXPECT_EQ(mints.load(), 2) << "Attach re-arms";
}

TEST(BearerReconnectAuth, ZeroIntervalMintsOnEveryRejection) {
  ix::WebSocket ws;
  ws.enableAutomaticReconnection();
  std::atomic<int> mints{0};
  BearerReconnectAuth auth("[TEST.BEARER]", std::chrono::milliseconds(0));
  auth.Attach(ws, "t0", [&mints]() {
    ++mints;
    return std::string("t-fresh");
  });
  for (int i = 0; i < 3; ++i) auth.OnError(401);
  EXPECT_EQ(mints.load(), 3);
}

// #246: the ServerDB refresher, the telemetry refresher and RequestRegistration all end in an unlocked
// write of .credentials.json, so no two mints may overlap.
TEST(SerializedMint, ConcurrentMintsNeverOverlap) {
  std::atomic<int> active{0};
  std::atomic<int> maxActive{0};
  auto mint = [&]() {
    const int now = ++active;
    int seen = maxActive.load();
    while (now > seen && !maxActive.compare_exchange_weak(seen, now)) {
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    --active;
    return std::string("tok");
  };
  std::vector<std::thread> threads;
  for (int i = 0; i < 4; ++i) {
    threads.emplace_back([&]() { EXPECT_EQ(nevr_serverdb_auth::RunSerializedMint(mint), "tok"); });
  }
  for (auto& t : threads) t.join();
  EXPECT_EQ(maxActive.load(), 1);
}
