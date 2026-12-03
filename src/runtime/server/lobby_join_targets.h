#pragma once
// The pins of the dedicated server's lobby join path: the two game functions lobby_join_rules.h reconstructs, and the
// offsets of the lobby, slot, record and message fields they read and write. Source for every value: echovr.exe
// (sha256 b6d08277e5846900c81004b64b298df6acba834b69700a640b758bda94a52043, image base 0x140000000), read in ReVault
// (project echovr, binary echovr.exe) with revault_disassemble, revault_read_memory and revault_xrefs; each constant
// names what it was read from. The names are ours (the game's symbols for these structs are not known); the types
// CNSLobby, SNSLobbyPlayerSession, SNSLobbyEntrantRecord, SNSLobbyJoinRequestv4Cb and SNSLobbyStartSessionv4Cb in ReVault
// carry the same offsets.

#include <array>
#include <cstddef>
#include <cstdint>

namespace nevr_lobby_join {

constexpr std::uint64_t kImageBase = 0x140000000ULL;

struct FunctionPin {
  std::uint64_t va;                      // the function's first instruction
  std::uint32_t size;                    // ReVault's function size: the last byte of the code is va + size - 1
  std::array<std::uint8_t, 16> prologue;  // the first 16 bytes, read with revault_read_memory
};

// CNSLobby::JoinRequestCBHost: the handler of SNSLobbyJoinRequestv4. Registered by RegisterHostCallbacks through
// CBroadcaster::Listen (0x140F80ED0): the callback is loaded at 0x14060F97C and the message symbol global 0x1420B2E68 is
// hashed from the text "SNSLobbyJoinRequestv4" at 0x141C3B230. 460 instructions, one ret at 0x14060B014.
constexpr FunctionPin kJoinRequestCBHost = {0x14060A920ULL, 1781, {0x48, 0x89, 0x5C, 0x24, 0x08, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57}};

// CNSLobby::StartSessionCBHost: the handler of SNSLobbyStartSessionv4. Registered by the same function: the callback is
// loaded at 0x14060F8D6 and the symbol global 0x1420B2E38 is hashed from the text "SNSLobbyStartSessionv4" at 0x141C3B1F8.
// 434 instructions, one ret at 0x1406171E1, a lazy-initialising tail at 0x1406171E2-0x140617228.
constexpr FunctionPin kStartSessionCBHost = {0x140616AE0ULL, 1869, {0x48, 0x89, 0x54, 0x24, 0x10, 0x55, 0x53, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41}};

// The two sentinel peers the game compares slots against. Their globals: 0x142025F20 holds 0xFFFFFFFFFFFFFFFC (the local
// peer), 0x142025F38 holds 0xFFFFFFFFFFFFFFFF (no peer: a free slot); 0x142025F28 and 0x142025F30 hold ...FD and ...FE.
constexpr std::uint64_t kLocalPeerGlobal = 0x142025F20ULL;
constexpr std::uint64_t kNoPeerGlobal = 0x142025F38ULL;

// The slot timeout: 60,000,000 (u64 at 0x1416CA3B8) converted to float and multiplied by 1e-6f (0x1416CCEEC), 60.0f
// (StartSessionCBHost 0x140616BC7-0x140616BF6; RemoveEntrant 0x140610AE6-0x140610B19).
constexpr std::uint64_t kSlotTimeoutTicksGlobal = 0x1416CA3B8ULL;
constexpr std::uint64_t kSlotTimeoutScaleGlobal = 0x1416CCEECULL;

// Lobby (CNSLobby, the first argument of both handlers): offsets read in the two functions.
namespace lobby {
constexpr std::size_t kBroadcaster = 0x08;            // log, send and disconnect through this object
constexpr std::size_t kHostingFlags = 0x1C;           // u32: bit 0 set = local accept, clear = the service; bit 3 gates the lock test
constexpr std::size_t kServerService = 0x38;          // object whose virtual +0x50 accepts player sessions and +0x58 refuses them
constexpr std::size_t kSlotChooserContext = 0x40;     // first argument of the slot chooser
constexpr std::size_t kSlotChooserFn = 0x58;          // optional slot chooser, called at 0x14060AB99
constexpr std::size_t kPendingConnections = 0x60;     // set of connections that have not yet sent their join request
constexpr std::size_t kPlayerSessions = 0xC8;         // SNSLobbyPlayerSession array
constexpr std::size_t kPlayerSessionCount = 0xD0;     // u64
constexpr std::size_t kPlayerSessionAllocator = 0xD8;
constexpr std::size_t kSessionId = 0x1CC;             // 16 bytes, first 16 bytes of every reject payload
constexpr std::size_t kGroupId = 0x1DC;               // 16 bytes
constexpr std::size_t kEntrantsLocked = 0x1EC;        // u32, set to 0 by StartSessionCBHost
constexpr std::size_t kOwnerSlot = 0x1F0;             // u64, -1 for none
constexpr std::size_t kOwnerChanged = 0x1F8;          // u32
constexpr std::size_t kStartSessionFlag = 0x1FF;      // u8, from the start message
constexpr std::size_t kEntrantRecords = 0x360;        // SNSLobbyEntrantRecord array
constexpr std::size_t kEntrantRecordCount = 0x368;    // u64
constexpr std::size_t kEntrantRecordAllocator = 0x370;
}  // namespace lobby

// SNSLobbyPlayerSession: the slot (JoinRequestCBHost 0x14060AE6B-0x14060AE97 writes it; StartSessionCBHost 0x140616BA1-0x140616BF6).
namespace slot {
constexpr std::size_t kStride = 0x28;
constexpr std::size_t kPeer = 0x00;
constexpr std::size_t kPlayerSessionId = 0x08;  // 16 bytes
constexpr std::size_t kJoinState = 0x18;        // u64
constexpr std::size_t kTimeoutSeconds = 0x24;   // float
}  // namespace slot

// SNSLobbyEntrantRecord (JoinRequestCBHost 0x14060AEA9-0x14060AECC; StartSessionCBHost 0x140616EDB-0x140616F1D).
namespace record {
constexpr std::size_t kStride = 0xD8;
constexpr std::size_t kPlayerId = 0x00;  // 16 bytes: platform word, account id
constexpr std::size_t kFlags = 0x88;     // u16
constexpr std::size_t kTeam = 0x8E;      // u16
}  // namespace record

// The callback argument of JoinRequestCBHost (RDX at 0x14060A93A) and its entries.
namespace join_request {
constexpr std::size_t kPeer = 0x00;
constexpr std::size_t kEntrants = 0x08;
constexpr std::size_t kEntrantCount = 0x10;
constexpr std::size_t kEntryStride = 0x28;
constexpr std::size_t kEntryPlayerId = 0x00;         // 16 bytes
constexpr std::size_t kEntryPlayerSessionId = 0x10;  // 16 bytes
constexpr std::size_t kEntryTeam = 0x24;             // u16
}  // namespace join_request

// The callback argument of StartSessionCBHost (RDX at 0x140616AFD) and its entries.
namespace start_session {
constexpr std::size_t kSessionId = 0x08;       // 16 bytes
constexpr std::size_t kGroupId = 0x18;         // 16 bytes
constexpr std::size_t kPlayerLimit = 0x28;     // u8
constexpr std::size_t kFlag = 0x29;            // u8
constexpr std::size_t kSettingsJson = 0x30;    // pointer
constexpr std::size_t kSettingsJsonSize = 0x38;
constexpr std::size_t kEntrants = 0x40;
constexpr std::size_t kEntrantCount = 0x48;
constexpr std::size_t kEntryStride = 0x28;
constexpr std::size_t kEntryPlayerSessionId = 0x00;  // 16 bytes
constexpr std::size_t kEntryPlayerId = 0x10;         // 16 bytes
constexpr std::size_t kEntryTeam = 0x24;             // u16
}  // namespace start_session

// The reject payload SendJoinRejectedInternal (0x140600330) sends: 0x14 bytes, the message text is "SNSLobbyJoinRejectedInternal"
// at 0x141C3A940, hashed from 0x141C3A941.
namespace reject_payload {
constexpr std::size_t kSize = 0x14;
constexpr std::size_t kSessionId = 0x00;  // 16 bytes, the lobby's session id
constexpr std::size_t kReason = 0x10;     // u8
}  // namespace reject_payload

}  // namespace nevr_lobby_join
