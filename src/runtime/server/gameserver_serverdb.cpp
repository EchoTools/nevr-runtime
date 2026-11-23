#include "runtime/server/gameserver.h"
#include "core/hex_dump.h"
#include "core/remote_text.h"
#include "core/curl_global.h"
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <exception>
#include <string>
#include <thread>
#include <curl/curl.h>
#include <nlohmann/json.hpp>
#include "core/auth_token.h"
#include "core/auth_token_refresh.h"
#include "runtime/lifecycle/return_to_lobby.h"
#include "runtime/server/constants.h"
#include "runtime/server/failure_detail.h"
#include "runtime/server/protobuf_transport.h"
#include "runtime/server/registration_envelope.h"
#include "runtime/server/registration_metadata.h"
#include "runtime/server/serialized_mint.h"
#include "runtime/server/serverdb_uri.h"
#include "runtime/server/session_success_dispatch.h"
#include "runtime/server/session_unregister.h"
#include "runtime/server/callback_unregistration.h"
#include "runtime/log/security_diagnostics.h"
#include "runtime/log/url_diagnostics.h"
#include "abi/echovr.h"
#include "abi/echovr_functions.h"
#include "core/globals.h"
#include "core/login_session.h"
#include "core/build_identity.h"  // N112: NEVR build identity
#include "runtime/server/messages.h"
#include "runtime/lifecycle/config.h"
#include "runtime/lifecycle/service_config.h"  // NevrCfgGetFlat / NevrCfgGetFlatCsv (N133 S4b: config.yaml reads)
#include "runtime/compat/ws_bridge.h"
#include "runtime/lifecycle/crash_recovery.h"
#include "runtime/hook/patching.h"
#include "core/nevr_curl.h"
#include "core/pch.h"
#include "runtime/server/upnp.h"
#include "gameservice/v1/gameservice.pb.h"
#include "runtime/server/gameserver_internal.h"

#include "core/logging.h"

using namespace nevr_game_server;

// ServerDB socket: server authentication, token acquisition, registration and unregistration (#47).

// Authenticate the server with Nakama using the operator's discord_id + password.
// Returns a session access JWT, or empty string on failure.
//
// Uses the non-interactive password RPC (docs/adr/0001-serverdb-token-auth.md):
//   POST {nevr_http_uri}/v2/rpc/account/authenticate/password?http_key=<key>&unwrap
//   body {"discord_id","password"} -> {"token","refresh_token"}
// (nakama server/evr_runtime_rpc.go:1137 AuthenticatePasswordRPC, RequireAuth:false;
//  http_key is the transport credential, not server_key Basic auth.) The access
// token's uid is the operator's discord-linked account, which carries the
// server-host role checked at registration (gg.IsServerHost). Verified live
// 2026-06-29: uid=metis.sprock, access token (no vrs.refresh), TTL ~1h.
static std::string AuthenticateServer(std::string& reason) {
    // N133 S4b: config.yaml (nevr_config), not the game JSON. auth.http_key is a
    // SECRET; its ${VAR:?} form fails loud at config load in server mode.
    const char* httpUri = NevrCfgGetFlat("nevr_http_uri");
    const char* httpKey = NevrCfgGetFlat("nevr_http_key");
    const char* discordId = NevrCfgGetFlat("nevr_discord_id");
    const char* password = NevrCfgGetFlat("nevr_password");

    if (!httpUri || !httpKey || !discordId || !password ||
        httpUri[0] == '\0' || httpKey[0] == '\0' || discordId[0] == '\0' || password[0] == '\0') {
        std::string missingKeysCsv;
        if (!httpUri || httpUri[0] == '\0') missingKeysCsv += "nevr_http_uri,";
        if (!httpKey || httpKey[0] == '\0') missingKeysCsv += "nevr_http_key,";
        if (!discordId || discordId[0] == '\0') missingKeysCsv += "nevr_discord_id,";
        if (!password || password[0] == '\0') missingKeysCsv += "nevr_password,";
        if (!missingKeysCsv.empty()) missingKeysCsv.pop_back();  // drop trailing comma
        Log(EchoVR::LogLevel::Warning,
            "[NEVR.GAMESERVER] cannot authenticate — missing config keys: %s", missingKeysCsv.c_str());
        reason = "password auth: missing config keys " + missingKeysCsv;
        return "";
    }

    std::string url = std::string(httpUri) +
        "/v2/rpc/account/authenticate/password?http_key=" + httpKey + "&unwrap";
    nlohmann::json body;
    body["discord_id"] = discordId;
    body["password"] = password;

    nevr::EnsureCurlGlobalInit();
    CURL* curl = curl_easy_init();
    if (!curl) {
        reason = "password auth: curl_easy_init failed";
        return "";
    }

    std::string response;
    std::string postData = body.dump();
    struct curl_slist* headers = nullptr;
    headers = curl_slist_append(headers, "Content-Type: application/json");

    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, postData.c_str());
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, nevr::CurlWriteCallback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 10L);

    CURLcode res = curl_easy_perform(curl);
    long http_code = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http_code);
    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);

    if (res != CURLE_OK) {
        const std::string diagnostic =
            nevr_log_diagnostics::FormatCurlFailureDiagnostic("[NEVR.GAMESERVER] Server auth failed ", static_cast<int>(res));
        Log(EchoVR::LogLevel::Warning, "%s", diagnostic.c_str());
        reason = nevr_failure_detail::PasswordAuthRequestFailed(httpUri, curl_easy_strerror(res), static_cast<int>(res));
        return "";
    }

    if (http_code != 200) {
        nevr_log_diagnostics::LogHttpResponseSummary(EchoVR::LogLevel::Warning,
                                               "[NEVR.GAMESERVER] Server auth rejected ", http_code, response);
        reason = nevr_failure_detail::PasswordAuthHttpStatus(httpUri, http_code);
        return "";
    }

    std::string token = nevr_failure_detail::ExtractAuthToken(response, reason);
    if (token.empty()) {
        Log(EchoVR::LogLevel::Warning, "[NEVR.GAMESERVER] Server auth response carried no usable token");
    } else {
        Log(EchoVR::LogLevel::Info, "[NEVR.GAMESERVER] Server authenticated (token acquired)");
    }
    return token;
}

// Mints a ServerDB access token: refresh-token exchange first, password auth as
// the fallback. Returns "" when neither produced one. Called from
// RequestRegistration (game thread) and, since #39, from the WebSocketClient's
// token refresher on ixwebsocket's thread after ServerDB answers 401. Config
// reads go through NevrCfgGetFlat's mutex-guarded intern pool. RefreshAuthToken
// also rewrites the on-disk credential cache (auth_token_refresh.h SaveAuthToken)
// without a lock, and three callers can mint at once (this function on the game
// thread, the ServerDB socket's 401 refresher, the telemetry socket's), so the
// whole mint runs under nevr_serverdb_auth::RunSerializedMint.
static std::string AcquireServerDbTokenUnserialized(std::string& reason);

std::string AcquireServerDbToken(std::string& reason) {
    return nevr_serverdb_auth::RunSerializedMint([&reason]() { return AcquireServerDbTokenUnserialized(reason); });
}

static std::string AcquireServerDbTokenUnserialized(std::string& reason) {
    std::string token;
    auto auth = LoadCachedAuthToken();
    if (auth.HasValidToken()) {
        token = auth.token;
        Log(EchoVR::LogLevel::Debug, "[NEVR.GAMESERVER] Using cached auth token for ServerDB");
    } else if (auth.HasValidRefreshToken()) {
        // N106: exchange the refresh token for an access token.
        //
        // This branch was MISSING, which made the OAuth2 device-flow path
        // unreachable on a dedicated server. 571a41b ("access token in-memory
        // only, 60s lifetime, refresh token on disk") stopped persisting the
        // access token — SaveAuthToken writes only refresh_token — so
        // LoadCachedAuthToken().token is ALWAYS empty and HasValidToken() is
        // ALWAYS false in a fresh process. The consumer here was never updated to
        // match, so every server fell through to password auth while a perfectly
        // valid refresh token sat unused on disk.
        //
        // Nothing else refreshes in server mode either: nevr_token_auth::Init returns
        // early on is_server, before the background refresh thread starts. This
        // function is the only place a server can mint an access token.
        const char* httpUri = NevrCfgGetFlat("nevr_http_uri");
        const char* httpKey = NevrCfgGetFlat("nevr_http_key");
        if (httpUri && httpKey && httpUri[0] != '\0' && httpKey[0] != '\0' &&
            RefreshAuthToken(auth, httpUri, httpKey)) {
            token = auth.token;
            Log(EchoVR::LogLevel::Info,
                "[NEVR.GAMESERVER] ServerDB auth via refreshed OAuth2 token (device-flow credential)");
        } else {
            Log(EchoVR::LogLevel::Warning,
                "[NEVR.GAMESERVER] Refresh token present but exchange failed — falling back to password auth");
            reason = "refresh-token exchange failed; ";
        }
    }

    if (token.empty()) {
        std::string passwordReason;
        token = AuthenticateServer(passwordReason);
        reason += passwordReason;
    }
    return token;
}

// N133 S4b: NEVR keys are read from config.yaml (nevr_config), not from the game-passed
// config JSON. The IServerLib vtable slot passes the game's localConfig pointer, but the
// runtime does not read NEVR keys from it, so the parameter is intentionally unnamed.
VOID GameServerLib::RequestRegistration(INT64 serverId, CHAR*, EchoVR::SymbolId regionId, EchoVR::SymbolId versionLock,
                                        const EchoVR::Json*) {
  // Update session state
  SessionState state = m_context->GetSessionState();
  state.serverId = serverId;
  state.regionId = regionId;
  state.versionLock = versionLock;
  m_context->UpdateSessionState(state);

  // Issue #21: the engine derives these from its own config, and version_lock is
  // what ServerDB groups servers by. Logged so a config change (e.g. an absent or
  // different _local/config.json) can be checked for a changed registration
  // identity from the log alone, instead of by inference.
  Log(EchoVR::LogLevel::Info,
      "[NEVR.GAMESERVER] RequestRegistration server_id=%lld region=0x%016llx version_lock=0x%016llx",
      static_cast<long long>(serverId), static_cast<unsigned long long>(regionId),
      static_cast<unsigned long long>(versionLock));

  // A registration still held for an earlier UPnP mapping carries the earlier token and parts: drop it before the
  // cancel flag is cleared, so PollPendingRegistration cannot send it while the new mint runs.
  m_pendingRegistration.reset();
  // A new registration is not cancelled by an earlier unregister or shutdown.
  m_registrationCancelled.store(false, std::memory_order_release);
  // The session JWT for the operator's server-host account (token auth, BAC-1) is minted off the game thread
  // (serverdb_token_wait.h), the same shape as the UPnP mapping below. This call starts the mint and returns.
  // PollPendingToken, from Update(), continues the registration with the token, or with none when the bound has
  // passed. Re-auth each registration: the access token TTL is ~1h (BAC-5).
  m_pendingToken.reset();
  auto pending = std::make_unique<PendingToken>();
  pending->serverId = serverId;
  pending->regionId = regionId;
  pending->versionLock = versionLock;
  pending->state = state;
  const nevr_serverdb_token_wait::TokenWait::Clock::time_point startedAt =
      nevr_serverdb_token_wait::TokenWait::Clock::now();
  Log(EchoVR::LogLevel::Info, "%s",
      nevr_serverdb_token_wait::FormatStarted(static_cast<long long>(serverId),
                                              static_cast<long long>(nevr_serverdb_token_wait::kTokenBound.count()))
          .c_str());
  // The mint captures nothing of the game object: it runs AcquireServerDbToken, which is safe on any thread (its
  // mint is serialised, RunSerializedMint).
  pending->startedAt = startedAt;
  pending->wait.Start(
      []() {
        nevr_serverdb_token_wait::MintResult result;
        result.token = AcquireServerDbToken(result.reason);
        return result;
      },
      startedAt);
  m_pendingToken = std::move(pending);
}

// Game thread, once per Update(). Continues the held registration when its token is in or its bound has passed.
// A token that did not come (the mint gave none, or the bound passed) continues with no token, which stops the server
// (N102). An unregister or a shutdown since the mint started drops the registration: nothing is connected or sent.
void GameServerLib::PollPendingToken() {
  if (!m_pendingToken) return;
  const nevr_serverdb_token_wait::TokenWait::Clock::time_point now = nevr_serverdb_token_wait::TokenWait::Clock::now();
  const nevr_serverdb_token_wait::Outcome outcome = m_pendingToken->wait.Poll(now);
  const bool cancelled = m_registrationCancelled.load(std::memory_order_acquire);
  const nevr_serverdb_token_wait::Decision decision = nevr_serverdb_token_wait::DecideContinue(cancelled, outcome);
  if (decision == nevr_serverdb_token_wait::Decision::kWait) return;

  std::unique_ptr<PendingToken> held = std::move(m_pendingToken);
  const long long serverId = static_cast<long long>(held->serverId);
  if (decision == nevr_serverdb_token_wait::Decision::kCancel) {
    Log(EchoVR::LogLevel::Info, "%s", nevr_serverdb_token_wait::FormatDropped(serverId).c_str());
    return;
  }
  const long long waitedMs =
      static_cast<long long>(std::chrono::duration_cast<std::chrono::milliseconds>(now - held->startedAt).count());
  const long long boundMs = static_cast<long long>(nevr_serverdb_token_wait::kTokenBound.count());
  if (outcome == nevr_serverdb_token_wait::Outcome::kTimedOut) {
    Log(EchoVR::LogLevel::Warning, "%s", nevr_serverdb_token_wait::FormatTimedOut(serverId, boundMs).c_str());
    ContinueRegistration(*held, std::string(), nevr_serverdb_token_wait::kTimedOutReason);
    return;
  }
  const std::string token = held->wait.Token();
  if (token.empty()) {
    Log(EchoVR::LogLevel::Warning, "%s", nevr_serverdb_token_wait::FormatNoToken(serverId, waitedMs).c_str());
    ContinueRegistration(*held, token, held->wait.Reason());
    return;
  }
  Log(EchoVR::LogLevel::Info, "%s", nevr_serverdb_token_wait::FormatObtained(serverId, waitedMs).c_str());
  ContinueRegistration(*held, token, std::string());
}

// The registration after its token. It is the route, the ServerDB connection, the broadcaster's address, the UPnP
// step and the registration itself; it runs on the game thread from PollPendingToken.
void GameServerLib::ContinueRegistration(const PendingToken& held, const std::string& wsToken,
                                         const std::string& tokenFailureReason) {
  const INT64 serverId = held.serverId;
  const EchoVR::SymbolId regionId = held.regionId;
  const EchoVR::SymbolId versionLock = held.versionLock;
  const SessionState& state = held.state;

  // An explicit ServerDB URI (services.serverdb) is dialed as given; without one, ChooseServerDbRoute
  // below builds the token-route or URL-parameter URI.
  const char* serverDbUri = NevrCfgGetFlat("serverdb_host");

  // N102: no token means every ServerDB connection below will be rejected.
  // Continuing produces a server that logs connection failures forever
  // instead of exiting with a cause.
  if (wsToken.empty()) {
    const std::string message = nevr_failure_detail::WithCause(
        "Server authentication failed — no valid token for ServerDB connection", tokenFailureReason);
    ServerFatal("%s", message.c_str());
  }

  // Owns the constructed URI for the rest of this call; Connect() copies it
  // (websocket_client.cpp setUrl(std::string(uri))).
  std::string constructedUri;
  const auto orEmpty = [](const char* value) { return value ? std::string_view(value) : std::string_view(); };
  // #1266: the route is chosen once, from what config.yaml sets, and logged; a server with no route stops here
  // instead of dialing an address nothing serves. The token route is opt-in (docs/adr/0001-serverdb-token-auth.md).
  const char* configuredTokenUri = NevrCfgGetFlat("nevr_serverdb_uri");
  const char* socketUri = NevrCfgGetFlat("nevr_socket_uri");
  const char* discordId = NevrCfgGetFlat("nevr_discord_id");
  // #1532: a server with no password registers on the token route at the built-in address without any config.
  const std::string_view tokenUri = nevr_serverdb_uri::TokenRouteUriOrDefault(
      orEmpty(configuredTokenUri), orEmpty(socketUri), orEmpty(NevrCfgGetFlat("nevr_password")));
  const nevr_serverdb_uri::ServerDbRoute route = nevr_serverdb_uri::ChooseServerDbRoute(
      orEmpty(serverDbUri), tokenUri, !wsToken.empty(), orEmpty(socketUri), orEmpty(discordId));
  const auto presence = [](const char* value) { return (value && value[0] != '\0') ? "present" : "absent"; };
  Log(EchoVR::LogLevel::Info,
      "[NEVR.GAMESERVER] serverdb route=%s services.serverdb=%s services.serverdb_uri=%s token=%s "
      "services.socket_uri=%s identity.discord_id=%s",
      nevr_serverdb_uri::ServerDbRouteName(route), presence(serverDbUri),
      !orEmpty(configuredTokenUri).empty() ? "present" : (tokenUri.empty() ? "absent" : "default"),
      wsToken.empty() ? "absent" : "present", presence(socketUri), presence(discordId));

  if (route == nevr_serverdb_uri::ServerDbRoute::kNone) {
    ServerFatal("%s", nevr_serverdb_uri::kNoServerDbUriCause);
    return;
  }
  if (route != nevr_serverdb_uri::ServerDbRoute::kExplicitUri) {
    // guilds/regions are list-shaped registration metadata; read CSV so a yaml
    // list `[a, b]` and a scalar CSV both build the same guilds=/regions= param.
    const char* guilds = NevrCfgGetFlatCsv("nevr_guilds");
    const char* regions = NevrCfgGetFlatCsv("nevr_regions");

    if (route == nevr_serverdb_uri::ServerDbRoute::kTokenRoute) {
      // Token auth (BAC-2): identity via the Bearer JWT (sent by Connect()); discord_id/
      // password dropped; guilds/regions stay as registration metadata. nevr_serverdb_uri
      // points at the token route that forwards the real Authorization header
      // (docs/adr/0001-serverdb-token-auth.md).
      // Issue #41: query values are percent-encoded by ServerDbUri, not snprintf.
      std::optional<std::string> built =
          nevr_serverdb_uri::BuildTokenRouteUri(tokenUri, orEmpty(guilds), orEmpty(regions));
      if (!built) {
        Log(EchoVR::LogLevel::Error, "[NEVR.GAMESERVER] could not percent-encode the token-route serverdb URI");
        ServerFatal("Could not build the ServerDB URI (token route)");
        return;
      }
      constructedUri = std::move(*built);
      serverDbUri = constructedUri.c_str();
      const std::string diagnostic = nevr_log_diagnostics::FormatUrlDiagnostic(
          "[NEVR.GAMESERVER] constructed serverdb URI for token auth: ", constructedUri);
      Log(EchoVR::LogLevel::Debug, "%s", diagnostic.c_str());
    } else {
      // URL-parameter auth (no nevr_serverdb_uri configured): connect via
      // nevr_socket_uri with discord_id+password.
      const char* password = NevrCfgGetFlat("nevr_password");
      // Issue #41: every value is percent-encoded, so a password containing
      // '&', '=', '#', '%', '+' or whitespace can no longer rewrite the query.
      std::optional<std::string> built = nevr_serverdb_uri::BuildLegacyUri(
          socketUri, discordId, orEmpty(password), orEmpty(guilds), orEmpty(regions));
      if (!built) {
        Log(EchoVR::LogLevel::Error, "[NEVR.GAMESERVER] could not percent-encode the legacy serverdb URI");
        ServerFatal("Could not build the ServerDB URI (legacy url-param auth)");
        return;
      }
      constructedUri = std::move(*built);
      serverDbUri = constructedUri.c_str();
      const std::string diagnostic = nevr_log_diagnostics::FormatUrlDiagnostic(
          "[NEVR.GAMESERVER] constructed serverdb URI (legacy url-param auth, percent-encoded): ", constructedUri);
      Log(EchoVR::LogLevel::Debug, "%s", diagnostic.c_str());
    }
  }

  // #39: the header is stored once, and ixwebsocket's automatic reconnect
  // re-presents it. Once the ~1h token has expired, ServerDB answers every
  // reconnect with 401; this lets the client mint a fresh token instead.
  m_wsClient->SetBearerTokenRefresher([]() {
    std::string reason;  // the refresher has no operator to tell; each step already logged its cause
    return AcquireServerDbToken(reason);
  });

  // Connect with the JWT as Authorization: Bearer; the token route forwards it
  // to Nakama's acceptor, which sets the operator identity (BAC-2/3).
  if (!m_wsClient->Connect(serverDbUri, wsToken)) {
    const std::string diagnostic = nevr_log_diagnostics::FormatUrlDiagnostic(
        "[NEVR.GAMESERVER] failed to initiate WebSocket connection uri=", serverDbUri ? serverDbUri : "");
    Log(EchoVR::LogLevel::Error, "%s", diagnostic.c_str());
    return;
  }

  // Build registration request
  auto* broadcaster = m_context->GetBroadcaster();
  if (!broadcaster || !broadcaster->data) {
    Log(EchoVR::LogLevel::Error, "[NEVR.GAMESERVER] broadcaster unavailable — initial registration aborted");
    return;
  }

  uint16_t broadcasterPort = broadcaster->data->broadcastSocketInfo.port;

  // Resolve IP addresses and apply UPnP / config overrides
  std::string internalIp = nevr_game_server::BroadcasterInternalIp(broadcaster->data->addr, "registration");
  std::string externalIp;  // empty = let UPnP fill it, or falls back to internalIp

  NevrUPnPConfig upnpCfg = {};
  const bool haveUpnpCfg = ReadUPnPConfig(upnpCfg);
  if (haveUpnpCfg) {
    if (upnpCfg.internalIp[0] != '\0') internalIp = upnpCfg.internalIp;
    if (upnpCfg.externalIp[0] != '\0') externalIp = upnpCfg.externalIp;
  }

  // The registration's own parts. With UPnP on they wait in m_pendingRegistration until the mapping has a
  // result (PollPendingRegistration, from Update()): the game thread is not held for the mapping.
  m_pendingRegistration.reset();
  auto pending = std::make_unique<PendingRegistration>();
  const nevr_build_identity::Info& buildId = nevr_build_identity::Get();  // N112: the version is the build's one semver version
  pending->params.loginSessionId = GuidToUuidString(nevr_login_session::Get());
  pending->params.serverId = static_cast<uint64_t>(serverId);
  pending->params.regionId = regionId;
  pending->params.versionLock = versionLock;
  pending->params.timeStepUsecs = state.defaultTimeStepUsecs;
  pending->params.version = nevr_game_server::FormatRegistrationVersion(buildId.project_version);
  nevr_game_server::FillRegistrationMetadata(pending->params);  // #990: installed levels, regions, guilds
  pending->wsToken = wsToken;
  pending->internalIp = internalIp;
  pending->externalIpOverride = externalIp;
  pending->broadcasterPort = broadcasterPort;

  if (haveUpnpCfg && upnpCfg.enabled) {
    pending->externalPort = (upnpCfg.port != 0) ? upnpCfg.port : broadcasterPort;
    pending->announce.Start(&UPnPHelper::OpenPort, broadcasterPort, pending->externalPort, externalIp,
                            nevr_upnp_announce::UpnpAnnounce::Clock::now());
    Log(EchoVR::LogLevel::Info,
        "[NEVR.UPNP] mapping started off the game thread internal=%u external=%u bound_ms=%lld; "
        "the registration is sent when the mapping has a result or the bound passes",
        broadcasterPort, pending->externalPort,
        static_cast<long long>(nevr_upnp_announce::kAnnounceBound.count()));
    m_pendingRegistration = std::move(pending);
    return;
  }
  if (haveUpnpCfg) {
    // N122. The disabled branch was SILENT, so a server that never attempted a
    // mapping looked identical in the log to one where the attempt was never
    // reached at all. Registration announces this port to ServerDB either way,
    // so whether it was forwarded is exactly the thing an operator needs to know.
    Log(EchoVR::LogLevel::Info,
        "[NEVR.UPNP] disabled — announcing raw broadcaster port %u, no mapping attempted "
        "(set \"upnp\" in config or pass -upnp)", broadcasterPort);
  }

  SendInitialRegistration(*pending, externalIp, broadcasterPort, "off");
}

// Game thread, once per Update(). Sends the held registration when its mapping has a result, or when the
// bound has passed without one. The mapping's own result is never waited for here.
void GameServerLib::PollPendingRegistration() {
  if (!m_pendingRegistration) return;
  const nevr_upnp_announce::Outcome outcome =
      m_pendingRegistration->announce.Poll(nevr_upnp_announce::UpnpAnnounce::Clock::now());
  const bool cancelled = m_registrationCancelled.load(std::memory_order_acquire);
  const nevr_upnp_announce::SendDecision decision =
      nevr_upnp_announce::DecideSend(true, outcome, cancelled);
  if (decision == nevr_upnp_announce::SendDecision::kWait) return;

  std::unique_ptr<PendingRegistration> pending = std::move(m_pendingRegistration);
  if (decision == nevr_upnp_announce::SendDecision::kCancel) {
    // An unregister or a graceful shutdown ran while the mapping was held: nothing is sent.
    Log(EchoVR::LogLevel::Info,
        "[NEVR.UPNP] held registration dropped server_id=%llu: the server is unregistering or shutting down; nothing is sent",
        static_cast<unsigned long long>(pending->params.serverId));
    return;
  }
  const uint16_t rawPort = pending->broadcasterPort;
  if (outcome == nevr_upnp_announce::Outcome::kMapped) {
    SendInitialRegistration(*pending, pending->announce.ExternalIp(), pending->externalPort, "mapped");
    return;
  }
  if (outcome == nevr_upnp_announce::Outcome::kFailed) {
    // The cause is the mapping thread's error text (a what() or a system error): quoted and escaped, its full length beside it (Rule 4).
    const std::string& cause = pending->announce.Error();
    const std::string shownCause = nevr_remote_text::Escape(cause);
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.GAMESERVER] UPnP port mapping failed (internal=%u external=%u) — using raw broadcaster port %u%s%s cause_len=%zu",
        rawPort, pending->externalPort, rawPort, cause.empty() ? "" : " cause=", shownCause.c_str(), cause.size());
    SendInitialRegistration(*pending, pending->announce.ExternalIp(), rawPort, "failed");
    return;
  }
  // kTimedOut: the bound passed with no result. The raw port is announced now; a mapping that completes
  // later is not announced, because the registration has been sent.
  Log(EchoVR::LogLevel::Warning,
      "[NEVR.UPNP] announced without a UPnP mapping result bound_ms=%lld port=%u — the registration carries the "
      "raw broadcaster port; a mapping that completes later is not announced",
      static_cast<long long>(nevr_upnp_announce::kAnnounceBound.count()), rawPort);
  SendInitialRegistration(*pending, pending->externalIpOverride, rawPort, "timed_out");
}

// Builds the held registration's envelope with the address and port the mapping (or its absence) decided, and
// sends it. An empty address falls back to the broadcaster's internal address.
void GameServerLib::SendInitialRegistration(PendingRegistration& pending, const std::string& externalIp,
                                            uint16_t port, const char* mapping) {
  nevr_game_server::RegistrationParams params = pending.params;
  params.externalIp = externalIp.empty() ? pending.internalIp : externalIp;  // public-facing IP
  params.port = static_cast<uint32_t>(port);
  const gameservice::v1::Envelope envelope = nevr_game_server::BuildRegistrationEnvelope(params);

  if (!SendProtobufEnvelope(this, envelope)) {
    Log(EchoVR::LogLevel::Warning, "[NEVR.GAMESERVER] protobuf serialize failed for initial registration");
  }

  ConnectTelemetry(pending.wsToken);

  Log(EchoVR::LogLevel::Info,
      "[NEVR.GAMESERVER] requested game server registration server_id=%lld region=0x%llX mapping=%s port=%u",
      static_cast<long long>(params.serverId), static_cast<unsigned long long>(params.regionId), mapping,
      static_cast<unsigned int>(port));
}

VOID GameServerLib::Unregister() {
  // IServerLib entry point: the game calls this on its own thread.
  UnregisterFromServerDb(true);
}

void GameServerLib::ShutdownUnregisterOnGameThread() {
  EndServerSession(nevr_server_timestep::SessionEndCause::kShutdown);
  UnregisterFromServerDb(true);
}

void GameServerLib::ShutdownUnregisterOffGameThread() {
  // Everything here is safe off the game thread: ServerContext state is
  // mutex-guarded and WebSocketClient is documented thread-safe. The callback
  // registry is not, so it is skipped (GH #44).
  EndServerSession(nevr_server_timestep::SessionEndCause::kShutdown);
  UnregisterFromServerDb(false);
}

void GameServerLib::UnregisterFromServerDb(bool touchCallbackRegistry) {
  // A registration still held for its UPnP mapping is dropped, not sent after the unregister.
  m_registrationCancelled.store(true, std::memory_order_release);
  const auto sendEnvelope = [this](const gameservice::v1::Envelope& envelope) {
    return nevr_game_server::SendProtobufEnvelope(*m_wsClient, envelope);
  };
  nevr_game_server::ServerLifecycleAction unregisterCallbacks;
  if (touchCallbackRegistry) unregisterCallbacks = [this]() { UnregisterAllCallbacks(); };
  const auto endResult = nevr_game_server::UnregisterRegisteredServer(
      *m_context, sendEnvelope, [this]() { m_wsClient->DiscardPendingMessages(); }, unregisterCallbacks,
      [this]() { m_wsClient->Disconnect(); });
  if (endResult.attempted && endResult.sendResult == nevr_game_server::ProtobufSendResult::TransportRejected) {
    Log(EchoVR::LogLevel::Warning, "[NEVR.SERVER] CODE_ENDED transport rejected during unregister");
  } else if (endResult.sendResult == nevr_game_server::ProtobufSendResult::AcceptedQueued) {
    Log(EchoVR::LogLevel::Debug, "[NEVR.SERVER] CODE_ENDED was queued; ServerDB delivery is unconfirmed");
  }

  // Remove UPnP port mapping if we added one
  UPnPHelper::ClosePort();

  // Disconnect telemetry before unregistering
  if (m_telemetry) {
    m_telemetry->Stop();
    m_telemetry->Disconnect();
  }

  Log(EchoVR::LogLevel::Info, "[NEVR.GAMESERVER] Unregistered game server");
}
