#pragma once
// The EVR wire codec: frame parse/build, the LoginRequest payload layout, and the small pure
// policy functions that decide what a login frame and its upgrade request carry.
//
// Platform neutral by construction: no Windows headers, no Winsock, no logging, no game state.
// The PCVR runtime (compat/ws_bridge.cpp) and the Quest target (src/quest) compile this one file,
// so a framing or login-layout fix lands once (ADR 0003, contract 2).
//
// Wire format of one message:   [marker(8)][symbol(8)][length(8)][payload(length)]
// A WebSocket binary frame carries one or more messages back to back. Integers are little endian.
// LoginRequest payload:         [session UUID(16)][platform code(8)][account id(8)][profile JSON][NUL]
// The profile JSON is built by nevr_login_profile::BuildLoginProfileJson (nlohmann::json); this codec only
// frames it.

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace nevr_evr_codec {

constexpr std::size_t kMarkerSize = 8;
constexpr std::size_t kHeaderSize = 24;  // marker + symbol + length
constexpr std::size_t kUuidSize = 16;
constexpr std::size_t kLoginRequestFixedSize = kUuidSize + 8 + 8;  // UUID + platform + account

inline constexpr uint8_t kMarker[kMarkerSize] = {0xf6, 0x40, 0xbb, 0x78, 0xa2, 0xe7, 0x8c, 0xbb};

inline constexpr uint64_t kSymLoginRequest = 0xbdb41ea9e67b200aULL;
inline constexpr uint64_t kSymLoginSuccess = 0xa5acc1a90d0cce47ULL;
inline constexpr uint64_t kSymLoginFailure = 0xa5b9d5a3021ccf51ULL;
// The first data frame a Quest game connection sends names its role (libr15/libpnsovr, ADR 0003):
// the config connection always opens with SNSConfigRequestv2; a matchmaker connection with one of the
// lobby requests below; the login connection sends nothing until LogInRequestv2.
inline constexpr uint64_t kSymConfigRequest = 0x82869f0b37eb4378ULL;                // SNSConfigRequestv2
inline constexpr uint64_t kSymMatchmakerStatusRequest = 0x128b777ae0ebb650ULL;      // SNSLobbyMatchmakerStatusRequest
inline constexpr uint64_t kSymFindSessionRequest = 0x312c2a01819aa3f5ULL;           // SNSLobbyFindSessionRequestv11
inline constexpr uint64_t kSymCreateSessionRequest = 0x599a6b1bbda3cc13ULL;         // SNSLobbyCreateSessionRequestv9
inline constexpr uint64_t kSymJoinSessionRequest = 0x2f03468f77ffb211ULL;           // SNSLobbyJoinSessionRequestv7
inline constexpr uint64_t kSymDirectoryRequest = 0x15a861716705052cULL;             // SNSLobbyDirectoryRequestJsonv2
inline constexpr uint64_t kSymPendingSessionCancel = 0x8da9eb83ffee9fd6ULL;         // SNSLobbyPendingSessionCancelv2
inline constexpr uint64_t kSymPlayerSessionsRequest = 0x9af2fab2a0c81a05ULL;        // SNSLobbyPlayerSessionsRequestv5
inline constexpr uint64_t kSymLobbyPingResponse = 0x6047d0043033ae4fULL;            // SNSLobbyPingResponse

// Server-to-game messages that answer a request made on the login connection (or announce its settings).
// Every one is delivered only to the game's login connection: libpnsovr drops these when they arrive on
// any other peer (CNSUser::ProfileSuccessCB and the other login-peer checks).
inline constexpr uint64_t kSymLoginSettings = 0xed5be2c3632155f1ULL;                // SNSLoginSettings
inline constexpr uint64_t kSymLoggedInUserProfileSuccess = 0xfb763a5037fc8d77ULL;
inline constexpr uint64_t kSymLoggedInUserProfileFailure = 0xfb632e5a38ec8c61ULL;
inline constexpr uint64_t kSymDocumentSuccess = 0xd07ffd782fb7b509ULL;
inline constexpr uint64_t kSymDocumentFailure = 0xd06ae97220a7b41fULL;
inline constexpr uint64_t kSymOtherUserProfileSuccess = 0x1230073227050cb5ULL;
inline constexpr uint64_t kSymOtherUserProfileFailure = 0x1225133828150da3ULL;
inline constexpr uint64_t kSymUpdateProfileSuccess = 0xf25491d001cef757ULL;
inline constexpr uint64_t kSymUpdateProfileFailure = 0xf24185da0edef641ULL;
inline constexpr uint64_t kSymServerProfileUpdateSuccess = 0xd299785ba56b9c75ULL;   // SNSUserServerProfileUpdateSuccess
inline constexpr uint64_t kSymServerProfileUpdateFailure = 0xd28c6c51aa7b9d63ULL;
// Lowers the connection's outstanding-request count on the peer it arrives on.
inline constexpr uint64_t kSymConnectionUnrequire = 0x43e6963ac76beee4ULL;          // STcpConnectionUnrequireEvent
// Requests that raise the connection's outstanding-request count (libr15 `SConnection+0x154` bits 2-9, raised
// by a Send with the require flag), so the service's STcpConnectionUnrequireEvent for each has to reach the
// connection that sent it. LogInRequestv2, SNSConfigRequestv2 and the lobby requests above are the others
// (every lobby request but MatchmakerStatusRequest, including the PingResponse to the service's ping).
inline constexpr uint64_t kSymLoggedInUserProfileRequest = 0xfb772a4221fc8d70ULL;
inline constexpr uint64_t kSymDocumentRequest = 0xfcced6f169822bb8ULL;              // SNSDocumentRequestv2
inline constexpr uint64_t kSymOtherUserProfileRequest = 0x1231172031050cb2ULL;
inline constexpr uint64_t kSymUpdateProfile = 0x6d54a19a3ff24415ULL;                // SNSUpdateProfile
inline constexpr uint64_t kSymServerProfileUpdateRequest = 0xd2986849b36b9c72ULL;   // SNSUserServerProfileUpdateRequest
// More login-connection requests that raise the count, and the ones that do not (RE, libpnsovr/libpnsrad
// Send calls): LogOut, TelemetryEvent and RemoteLogSetv3 are sent without the require flag.
inline constexpr uint64_t kSymChannelInfoRequest = 0x90758e58515724e0ULL;           // SNSChannelInfoRequest
inline constexpr uint64_t kSymGenericMessage = 0x013e99cb47eb3669ULL;               // SNSGenericMessage
inline constexpr uint64_t kSymMatchEnded = 0x80119c19ac72d695ULL;                   // SNSMatchEndedv5
inline constexpr uint64_t kSymLeaderboardRequest = 0x5160e81e45abc6a4ULL;           // SNSLeaderboardRequestv2
inline constexpr uint64_t kSymLogOut = 0x0e9e6e53d0b0c0f6ULL;                       // SNSLogOut (no require flag)
inline constexpr uint64_t kSymTelemetryEvent = 0xf9bc2a364e230214ULL;               // (no require flag)
inline constexpr uint64_t kSymRemoteLogSet = 0x244b47685187eae1ULL;                 // SNSRemoteLogSetv3 (no require flag)
// The service's answer to SNSChannelInfoRequest; the service follows it with an Unrequire.
inline constexpr uint64_t kSymChannelInfoResponse = 0x6c8f16cd9f8964c5ULL;          // SNSChannelInfoResponse
// The service's answers to SNSConfigRequestv2, on the session remote; each is followed by an Unrequire.
inline constexpr uint64_t kSymConfigSuccess = 0xb9cdaf586f7bd012ULL;                // SNSConfigSuccessv2
inline constexpr uint64_t kSymConfigFailure = 0x9e687a63dddd3870ULL;                // SNSConfigFailurev2
// A message the service starts itself, followed by its own Unrequire (nakama's ping discovery).
inline constexpr uint64_t kSymLobbyPingRequest = 0xfabf5f8719bfebf3ULL;             // SNSLobbyPingRequestv3

// SNSLoginRemovedNotify: the service tells a logged-in game its login is gone. The game's own handler
// (CNSUser::LoginRemovedCB libr15 0x1933a28 -> CR15NetGame::LoginRemovedCB 0x125f908) puts a logged-in game on
// the login-failed screen, whose RETRY runs the game's own login. DERIVED from the callbacks, never captured:
// no frame, struct or sender exists in our logs, captures or the service sources (the name only).
//   fixed part, 0x18 bytes (CTcpBroadcaster::ListenProxy 0x1938358 takes size - 0x18 as the variable part):
//     +0x00  the user's id, 16 bytes, compared with the game's own (SNSUserID::Compare 0x12ca74c)
//     +0x10  4 bytes the callbacks do not read
//     +0x14  reason: 1 = text from the JSON "message" (login-failed screen), 0 = "login replaced"
//     +0x15  3 bytes padding
//   then, for reason 1, the JSON (not NUL terminated).
// The two UNMEASURED parts are one-line constants, the first falsifiers of a headset run.
inline constexpr uint64_t kSymLoginRemovedNotify = 0x73c0a8cbf5c697abULL;           // SNSLoginRemovedNotify
inline constexpr std::size_t kLoginRemovedFixedSize = 0x18;
inline constexpr uint32_t kLoginRemovedWord10 = 0;           // UNMEASURED: the 4 bytes at +0x10
inline constexpr bool kLoginRemovedUserIdSwapped = false;    // UNMEASURED: (platform, account) as in LoginSuccess
inline constexpr uint8_t kLoginRemovedReasonText = 1;

// The friend-list subscribe the bridge sends after LoginSuccess (payload ignored by the server).
inline constexpr uint64_t kSymFriendListSubscribe = 0xcdc02fd1dbee3aaaULL;
// The friend list answer to the subscribe above (ws_bridge.cpp decodes it as FriendListResponse).
inline constexpr uint64_t kSymFriendListResponse = 0xa78aeb2a4e89b10bULL;
constexpr std::size_t kFriendListSubscribePayloadSize = 0x20;

// The platform the bridge logs in as. It MUST equal the provider the bridge forces into the game's own
// CNSUser, because the game names itself with that platform in every later request and Nakama looks the
// requester up under the platform the LoginRequest carried. OVR_ORG in the game's numbering.
inline constexpr uint64_t kBridgeLoginPlatform = 4;

// The platform a client the game marks No VR logs in as (DMO in the game's and Nakama's numbering). The same
// rule holds: it is the provider forced into the CNSUser, and the one the game's provider-prefix detour
// answers for that nibble.
inline constexpr uint64_t kNoVrLoginPlatform = 7;

// Little-endian 64-bit integer helpers, shared with compat/legacy_codec.
uint64_t ReadLE64(const uint8_t* p);
void AppendLE64(std::string& buffer, uint64_t value);

// ---- building -------------------------------------------------------------------------------

// One message: marker, symbol, payload length, payload.
std::string BuildMessage(uint64_t symbol, std::string_view payload);

// A LoginRequest message with an all-zero session UUID (no previous session). nullopt when
// profileJson contains a NUL byte: the payload is NUL terminated, so the server would read a
// truncated profile. nevr_login_profile::BuildLoginProfileJson never emits one (JSON escapes it).
std::optional<std::string> BuildLoginRequest(uint64_t platformCode, uint64_t accountId,
                                             std::string_view profileJson);

// The LoginSuccess a dedicated server synthesizes when the service answers LoginRequest with a
// failure: a "NEVRSRVR" session id, then platform and account.
std::string BuildLoginSuccess(uint64_t platformCode, uint64_t accountId);

// A LoginFailure the bridge answers a game login with itself (#1446), laid out as the service's own: the session
// UUID (zero: no previous session), the status, then the NUL-terminated text. nullopt when the text holds a NUL.
std::optional<std::string> BuildLoginFailure(uint64_t statusCode, std::string_view text);

std::string BuildFriendListSubscribe();

// An account as the service names it in LoginSuccess (and the game in SNSUserID): platform code, account id.
struct UserId {
  uint64_t platformCode = 0;
  uint64_t accountId = 0;
};

// A SNSRemoteLogSetv3 message (kSymRemoteLogSet): `user` as the log's EvrId, the session id and the 16 text
// bytes left zero, `level` (the game's WriteLog mask: 2 info, 4 warning, 8 error), then the log strings as the
// game's own string table: u32 count, u32 offsets[count] (offsets[0] is 0, then cumulative), each string NUL
// terminated. The game service reads the count as a u64 whose high half is offsets[0]; that is the same bytes.
// Sent without the require flag (see kSymRemoteLogSet). The service keeps at most 50 strings and 256 KiB.
std::string BuildRemoteLogSet(const UserId& user, uint64_t level, const std::vector<std::string>& logs);

// The SNSLoginRemovedNotify for `user` (see kSymLoginRemovedNotify above). `json` is the whole JSON document.
std::string BuildLoginRemovedNotify(const UserId& user, uint8_t reason, std::string_view json);

// ---- parsing --------------------------------------------------------------------------------

struct Message {
  uint64_t symbol = 0;
  uint64_t length = 0;               // as declared by the header
  const uint8_t* payload = nullptr;  // points into the caller's buffer; valid when status is Ok
};

enum class ReadStatus {
  Ok,         // `out` holds a message that lies wholly inside the buffer
  End,        // fewer than kHeaderSize bytes remain: nothing (more) to read
  BadMarker,  // a header's worth of bytes that do not start with the marker
  Truncated,  // the header declares more payload than remains; out->symbol/length are set
};

// Reads the message at byte `offset` of `frame`. `*out` is reset first, so `payload` is nullptr unless the
// status is Ok. On Ok the message occupies kHeaderSize + out->length bytes (which cannot overflow: it fits
// in what remains of the frame).
ReadStatus ReadMessage(const std::string& frame, std::size_t offset, Message* out);

// The first message's symbol, or 0 when the frame is shorter than a header. Does not check the marker.
uint64_t FirstSymbol(const std::string& frame);

struct LoginFailure {
  uint64_t statusCode = 0;
  std::size_t messageBytes = 0;  // length of the server's message text; the text is never read out
};

// The user id a LoginSuccess names (payload offsets 16..32: after the session UUID); nullopt when the frame's
// first message is not a complete LoginSuccess.
std::optional<UserId> ParseLoginSuccessUserId(const std::string& frame);

// The numeric diagnostics of a LoginFailure that is the frame's first message; nullopt when the frame is
// not one or is truncated.
std::optional<LoginFailure> ParseLoginFailure(const std::string& frame);

// ---- login policy ---------------------------------------------------------------------------

// Short platform name for an XPID prefix, from the game's 1-indexed provider enum, which is also
// Nakama's PlatformCode: STM=1, DSC=2, XBX=3, OVR_ORG=4, OVR=5, BOT=6, DMO=7; anything else is "UNK".
// Code 2 is "PSN" in the game's string table and reads "DSC" only after PatchDscProvider rewrites it;
// the game's own fallback prefix for an unknown provider is "???".
const char* PlatformPrefix(uint64_t platformCode);

// The platform code the login carries and the game's CNSUser provider nibble takes: DMO (7) when the game's
// own No VR login flag is set (`noVr`, nevr_hmd_serial::LoginIsNoVr), else the bridge's OVR_ORG (4). A No VR
// client is thereby a different session identity (`DMO-<account>`) from the same account's VR client
// (`OVR-ORG-<account>`). `hasUrlCredentials` does not influence the result.
uint64_t SelectPlatformCode(bool hasUrlCredentials, bool noVr);

// Which Bearer goes on the remote upgrade. The game front's /nevr ingress forwards the caller's
// Authorization header unchanged. A token-auth client sends its JWT, which authenticates the session.
// A client logging in with URL credentials (discordid/password) sends the SERVER KEY instead: Nakama
// treats a token equal to the server key as the legacy unauthenticated session and then authenticates it
// from the discordid/password query parameters, as the /ws catch-all does. Empty means "attach no
// Authorization header".
std::string SelectRemoteBearer(bool hasUrlCredentials, const std::string& jwt, const std::string& serverKey);

// True when the URL's path is the /ws catch-all, whose front replaces the client's Bearer with the server
// key: a token-auth login sent there arrives unauthenticated.
bool IsBearerReplacingPath(const std::string& url);

// ---- config request and reply keys --------------------------------------------------------------
//
// A config request names a resource by two strings and the service echoes them in its reply, so the pair
// identifies the reply's request:
//   SNSConfigRequestv2  payload: [pad byte][JSON {"type": "...", "id": "..."}][NUL]
//   SNSConfigSuccessv2  payload: [type symbol(8)][id symbol(8)][zstd JSON resource]
//   SNSConfigFailurev2  payload: [0(8)][0(8)][JSON {"type": "...", "identifier": "...", ...}]
// The success carries the strings as symbols (ToSymbol of the request's strings), the failure as the
// strings themselves, so a key is the pair of symbols. The service's ToSymbol is not always a hash.

struct ConfigKey {
  uint64_t type = 0;
  uint64_t id = 0;
  bool operator==(const ConfigKey& other) const { return type == other.type && id == other.id; }
};

// The service's string to symbol conversion for a resource name (nakama server/evr ToSymbol), byte for byte: an
// empty string is 0, an 18-character "0x" + 16 hex digits string is that number, and anything else is the
// CSymbol64 hash over the bytes as given, upper-case A-Z folded to lower case and a byte >= 0x80 sign-extended, as
// the game does. It reproduces the service because the service computes the reply symbols; it is not
// EchoVR::CSymbol64Hash, which differs for "" and "0x" + hex. If the service's hash changes, this changes in the
// same release.
uint64_t ConfigSymbol(std::string_view text);

// The key of a config request payload; nullopt when the payload is not a pad byte (any value, '{' included) and a JSON object whose
// "type" and "id" (matched without regard to ASCII case, the last one winning, null leaving the value empty)
// are strings.
std::optional<ConfigKey> ParseConfigRequestKey(std::string_view payload);

// The key of a config reply message payload: SNSConfigSuccessv2 (the two symbols) or SNSConfigFailurev2 (the
// "type" and "identifier" strings through ConfigSymbol). nullopt for any other symbol or a malformed payload.
std::optional<ConfigKey> ParseConfigReplyKey(uint64_t symbol, std::string_view payload);

}  // namespace nevr_evr_codec
