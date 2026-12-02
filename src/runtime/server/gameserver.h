#pragma once

#include <atomic>
#include "nevr/printf_format.h"
#include <memory>
#include <string>
#include <thread>

#include "runtime/server/constants.h"
#include "abi/echovr.h"
#include "core/pch.h"
#include "runtime/lifecycle/server_timestep.h"
#include "runtime/server/ended_session_watchdog.h"
#include "runtime/server/main_thread_handoff.h"
#include "runtime/server/registration_envelope.h"
#include "runtime/server/server_context.h"
#include "runtime/server/serverdb_token_wait.h"
#include "runtime/server/slot_index.h"
#include "runtime/server/telemetry_streamer.h"
#include "runtime/server/upnp_announce.h"
#include "runtime/server/websocket_client.h"

// IServerLib implementation connecting to NEVR's ServerDB service.
// Manages game server registration, sessions, and player lifecycle.
class GameServerLib : public EchoVR::IServerLib {
 public:
  GameServerLib();
  ~GameServerLib();

  // IServerLib interface (vtable order matters)
  INT64 UnkFunc0(VOID* unk1, INT64 a2, INT64 a3) override;
  VOID* Initialize(EchoVR::Lobby* lobby, EchoVR::Broadcaster* broadcaster, VOID* unk2, const CHAR* logPath) override;
  VOID Terminate() override;
  VOID Update() override;
  VOID UnkFunc1(UINT64 unk) override;

  VOID RequestRegistration(INT64 serverId, CHAR* radId, EchoVR::SymbolId regionId, EchoVR::SymbolId lockedVersion,
                           const EchoVR::Json* localConfig) override;
  VOID Unregister() override;
  VOID EndSession() override;
  VOID LockPlayerSessions() override;
  VOID UnlockPlayerSessions() override;
  VOID AcceptPlayerSessions(EchoVR::Array<GUID>* playerUuids) override;
  VOID RemovePlayerSession(GUID* playerUuid) override;

  // Context accessor for callback handlers
  nevr_game_server::ServerContext& GetContext() { return *m_context; }
  const nevr_game_server::ServerContext& GetContext() const { return *m_context; }

  // WebSocketClient accessor for SendProtobufEnvelope
  WebSocketClient& GetWsClient() { return *m_wsClient; }

  // TelemetryStreamer accessor
  TelemetryStreamer& GetTelemetry() { return *m_telemetry; }

  /// Initiate graceful shutdown: disable reconnection, wait for round end (if active),
  /// have the game thread run EndSession + Unregister (GH #44), then exit via
  /// ForceFatalExit(0).
  /// @param registrationFailed  true if we're shutting down because registration was rejected.
  void BeginGracefulShutdown(bool registrationFailed);

  /// Stops the exit watchdog a CODE_ENDED armed (#1756): a new session started on this server.
  void CancelEndedSessionWatchdog();

 private:
  std::unique_ptr<nevr_game_server::ServerContext> m_context;
  std::unique_ptr<WebSocketClient> m_wsClient;
  std::unique_ptr<TelemetryStreamer> m_telemetry;

  // The WebSocket worker only records a reconnect. Update() handles game-owned
  // broadcaster state on the game thread before processing ServerDB messages.
  std::atomic<bool> m_reconnectPending{false};
  std::atomic<bool> m_reconnectRegistrationEnabled{true};

  // Set by the graceful-shutdown thread when it finishes.
  // Destructor waits on this before tearing down members.
  std::atomic<bool> m_shutdownComplete{false};

  // GH #44: the shutdown thread hands EndSession + Unregister to the game thread
  // through this; Update() services it. Declared before m_shutdownThread so it
  // outlives the thread that waits on it.
  nevr_game_server::MainThreadHandoff m_gameThreadHandoff;

  // Thread that registered the broadcaster callbacks (the game thread). The
  // callback registry is only safe on that thread; UnregisterAllCallbacks logs
  // a warning when it is reached from any other.
  std::atomic<DWORD> m_registryThreadId{0};

  // #1756: ends the process when a session the service ended is still running after the exit grace. Armed from the
  // ServerDB receive thread on CODE_ENDED; cancelled by a new session. Destroyed (and its thread joined) with this.
  nevr_game_server::EndedSessionWatchdog m_endedSessionWatchdog;

  // Joinable handle for the shutdown thread — replaces detached thread.
  // Joined in ~GameServerLib to prevent use-after-free on member destruction.
  std::thread m_shutdownThread;

  // Helper methods
  void RegisterBroadcasterCallbacks();
  void RegisterTcpCallbacks();
  void ArmEndedSessionWatchdog(const std::string& sessionId);
  void ProcessPendingReconnect();
  void UnregisterAllCallbacks();

  // Connects the telemetry streamer when telemetry is enabled and configured (gameserver_telemetry.cpp);
  // `wsToken` is the ServerDB token, used when no telemetry_token is configured.
  void ConnectTelemetry(const std::string& wsToken);

  // Unregister() body. touchCallbackRegistry=false skips UnregisterAllCallbacks
  // and is the only form allowed off the game thread.
  void UnregisterFromServerDb(bool touchCallbackRegistry);

  // Shutdown-thread work, split by the thread it may run on (GH #44).
  void ShutdownUnregisterOnGameThread();   // EndSession + full Unregister
  void ShutdownUnregisterOffGameThread();  // EndSession + ServerDB unregister, registry untouched

  // EndSession() body. #2109: `cause` decides whether the server goes back to the idle step
  // (nevr_server_timestep::IdlesAfterSessionEnd): the game's own call does, the shutdown paths do not.
  void EndServerSession(nevr_server_timestep::SessionEndCause cause);
  // Once per tick: forwards a session start the server held for its content, or ends the session when its content failed
  // (PLAN-v5 R6-a-2b, session_demand.h). Game thread only.
  void PollSessionDemand();

  // The initial registration, held while its UPnP mapping runs off the game thread (RequestRegistration,
  // PollPendingRegistration). Game thread only; the worker touches only `announce`.
  struct PendingRegistration {
    nevr_game_server::RegistrationParams params;  // everything but the address and port the mapping decides
    std::string wsToken;
    std::string internalIp;
    std::string externalIpOverride;  // the config's external_ip, empty when none
    uint16_t broadcasterPort = 0;    // the raw port
    uint16_t externalPort = 0;       // the port the mapping asks for
    nevr_upnp_announce::UpnpAnnounce announce;
  };
  std::unique_ptr<PendingRegistration> m_pendingRegistration;
  // The ServerDB token a registration waits for, minted off the game thread (RequestRegistration starts it,
  // PollPendingToken continues it). Game thread only; the worker touches only `wait`'s own shared state.
  struct PendingToken {
    INT64 serverId = 0;
    EchoVR::SymbolId regionId = 0;
    EchoVR::SymbolId versionLock = 0;
    nevr_game_server::SessionState state;
    nevr_serverdb_token_wait::TokenWait::Clock::time_point startedAt{};
    nevr_serverdb_token_wait::TokenWait wait;
  };
  std::unique_ptr<PendingToken> m_pendingToken;
  // Once per Update(): continues the registration whose token is in, or whose bound has passed (no token then).
  void PollPendingToken();
  // Continues a registration with the token its mint produced (empty when it produced none, or the bound passed):
  // the route, the ServerDB connection, the broadcaster's address, UPnP and the registration itself. Game thread only.
  void ContinueRegistration(const PendingToken& held, const std::string& wsToken,
                            const std::string& tokenFailureReason);
  // Set by the unregister and graceful-shutdown paths (before they run), read by PollPendingRegistration and
  // PollPendingToken on the game thread: a held registration is dropped, not sent. Reset by RequestRegistration.
  std::atomic<bool> m_registrationCancelled{false};
  // Once per Update(): sends the held registration when its mapping has a result or its bound passed.
  void PollPendingRegistration();
  // Builds the envelope from `pending.params` with the address and port the mapping decided, sends it and
  // connects telemetry. An empty `externalIp` falls back to the broadcaster's internal address.
  // `mapping` names what decided the port, for the log: mapped, failed, timed_out or off.
  void SendInitialRegistration(PendingRegistration& pending, const std::string& externalIp, uint16_t port,
                               const char* mapping);
};

// Logging helper (uses game's logging system)
void Log(EchoVR::LogLevel level, const CHAR* format, ...) NEVR_PRINTF_LOG;

// Callback registration helpers
uint16_t ListenForBroadcasterMessage(GameServerLib* self, EchoVR::SymbolId msgId, BOOL isMsgReliable, VOID* func);
