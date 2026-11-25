// The PC binding of CR15NetDamageableCS::ProcessDamageServer (docs/adr/0050-combat-message-schema.md section 10; ADR 0051 rule 3).
//
// The body is src/combat/overcharge/process_damage_server.cpp, the nevr-giveyouup ACCEPT import, kept byte for byte. This file
// includes it inside a namespace of its own and defines the things the body needs from the PC build: the data the body reads by
// address, the out-of-line functions it calls, and the adapters that turn each call into the call the PC binary makes. The PC
// listing that each adapter follows is cited at the adapter: docs/reference / the 3-D1-pc answer, "raw" listings of echovr.exe
// (sha256 b6d08277e5846900c81004b64b298df6acba834b69700a640b758bda94a52043).
//
// Inert: nothing in the tree installs this binding. The install gate below (CheckInstall) refuses to install while a PC callee
// the body makes is not established (the table kUnestablishedCallees names each one and its reason), and the cutover seam that
// installs the detour is the one that reads them. Until then g_pc is all null, so every adapter does nothing.
//
// This file includes no Windows header: the body must not see windows.h (ADR 0050 section 10), so the PatchDetour call, the
// Rule 6 log of an install and the PC image base live in the cutover seam, which passes the resolved function pointers in g_pc.
#include <array>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstring>

#include "combat/overcharge/process_damage_server_targets.h"

namespace binding_process_damage_server {

#include "combat/overcharge/process_damage_server.cpp"

// ---- the PC values the body reads by address (3-D1-pc.md section 2) --------------------------------------------------------
// Each DAT_ array holds, little-endian, the CSymbol64 value the PC binary holds at the address named in its comment. The body
// reads them as `*(CSymbol64*)(addr & ~7)`, so the array's bytes are the value. Bytes below are written from the value; the test
// file reads each back and compares it with the listed value.

// DAT_032cf5c4: EmitOnShieldsDestroyed; PC 0x141ca6278, value 0x056e33d8cedc6a80 (in 0x140ccffa0).
alignas(8) const char DAT_032cf5c4[8] = {'\x80', '\x6a', '\xdc', '\xce', '\xd8', '\x33', '\x6e', '\x05'};
// DAT_032cf5f0: EmitOnDeath; PC 0x141ca62a8, value 0xa4c9beeed373373e (in 0x140ccf3a0).
alignas(8) const char DAT_032cf5f0[8] = {'\x3e', '\x37', '\x73', '\xd3', '\xee', '\xbe', '\xc9', '\xa4'};
// DAT_032cf611: the per-hit event, sent last; PC 0x141ca6250, value 0xd7c8d476f727e09a (in 0x140ccf310).
alignas(8) const char DAT_032cf611[8] = {'\x9a', '\xe0', '\x27', '\xf7', '\x76', '\xd4', '\xc8', '\xd7'};
// DAT_032c9968: the kill event's type; PC 0x141cb3e80, value 0x39e39f1e25f38162 (5th argument of SendEventGlobal, size 0x30).
alignas(8) const char DAT_032c9968[8] = {'\x62', '\x81', '\xf3', '\x25', '\x1e', '\x9f', '\xe3', '\x39'};
// DAT_032c99b5: the damaged event's type; PC 0x141cb3ed8, value 0x4cb6adb3f92330be (5th argument, size 0x20).
alignas(8) const char DAT_032c99b5[8] = {'\xbe', '\x30', '\x23', '\xf9', '\xb3', '\xad', '\xb6', '\x4c'};
// DAT_02cb19b1: the kill event's name; PC 0x1416d9eb8, value 0xafe628092d712412 (2nd argument, size 0x30).
alignas(8) const char DAT_02cb19b1[8] = {'\x12', '\x24', '\x71', '\x2d', '\x09', '\x28', '\xe6', '\xaf'};
// DAT_02cb1987: the damaged event's name; PC 0x1416d9e88, value 0x943402535a6dae4c (2nd argument, size 0x20).
alignas(8) const char DAT_02cb1987[8] = {'\x4c', '\xae', '\x6d', '\x5a', '\x53', '\x02', '\x34', '\x94'};

// DAT_032c997a: the DEATH log format; PC 0x141cb3ea0, the same bytes (WriteLog level 2, 0x140d29bea).
const char DAT_032c997a[] = "[DAMAGEABLE][DEATH][%s][%s][%d][%s][%.2f,%.2f,%.2f]";
// DAT_032c99c8: the table-full log format; PC 0x141cb3f00, the same bytes (WriteLog level 4, 0x140d29d07).
const char DAT_032c99c8[] = "[CR15NetDamageableCS](ProcessDamageServer): Max damage types exceeded";

// DAT_038af970: the "head" body part. PC: a bss global at 0x1420d3618, set at static init from the symbol at 0x1416cef8f; it
// holds 0xc8c33e4832761fb4 (= CSymbol64("head"), read from the PC bytes, 3-D1-pc.md section 2 and 4). The test checks the constant
// against the hash function and the PC value.
constexpr std::int64_t kHeadSymbolValue = static_cast<std::int64_t>(0xc8c33e4832761fb4ull);
const int64_t DAT_038af970 = kHeadSymbolValue;

// DAT_032c7650: the invalid SActorGUID, 14 bytes of ff then 00 00. PC builds the same 16 bytes by immediates in the out-of-line
// helper 0x1401c76f0 on the failed id-check path (3-D1-pc.md section 2): gameSpace -1, actor index -1, generation 0xffff, uid 0xffff.
constexpr std::uint16_t kPcInvalidActorIndex = 0xffff;
constexpr std::uint16_t kPcInvalidActorGeneration = 0xffff;
constexpr std::uint32_t kPcInvalidActorUid = 0x0000ffff;
alignas(16) const NRadEngine::SActorGUID DAT_032c7650 = {
    ~std::uint64_t{0}, {static_cast<std::int16_t>(kPcInvalidActorIndex), kPcInvalidActorGeneration, kPcInvalidActorUid}};

// SR15NetUserId::kInvalid: the value of an invalid user id, all 32 bits set. Not read from the binary (see kUnestablishedCallees).
constexpr std::uint32_t kInvalidUserIdValue = 0xffffffffu;

// kR15MaxDamageTypes: PC 0x1416cc1c8, a read-only qword of value 0x10 (3-D1-pc.md section 2).
constexpr std::uint64_t kPcMaxDamageTypes = 0x10;

// ---- the PC functions the adapters call. Set by the cutover seam; null until then (the binding is inert). ---------------------
// Each member's comment names the listing the call's ABI was read from (the Win64 convention: RCX, RDX, R8, R9, then the stack).
struct PcFunctions {
  // CncaGameSpace::SendEventGlobal, PC 0x1405100a0. Read from the call sites 0x140d29aa5 and 0x140d29c87: RCX = the game space
  // (this), RDX = the event symbol, R8 = the payload, R9 = its size, [RSP+0x20] = the type symbol, [RSP+0x28] = the flags.
  void (*send_event_global)(void* self, std::uint64_t event, const void* data, std::uint64_t size, std::uint64_t type,
                            unsigned int flags);
  // NWriteLog::WriteLog, PC 0x1400ebe50. Read from the call sites 0x140d29bea and 0x140d29d07: ECX = the level, EDX = the channel,
  // R8 = the format, then the variadic arguments, as the body passes them.
  void (*write_log)(unsigned int level, std::uint64_t channel, const char* format, ...);
  // CR15NetGame::UserName, PC 0x1401c9a20. Read from the call sites 0x140d29b0c and 0x140d29b78: RCX = the net game (this),
  // EDX = the user id, RAX = the name.
  const char* (*user_name)(const void* self, std::uint32_t id);
};
inline PcFunctions g_pc{};

// ---- the PC layouts (3-D1-pc.md sections 1, 3 and 4): the body's structs must have these sizes and offsets ---------------
// The tests compare the body's structs with these values, so a change to either one fails a named case.
namespace pc_layout {
// Game space and users. [this+0x80] is m_gameSpace and [this+0xb8] m_netGame (read at 0x140d29b0c's RCX); the rest are read in
// the same listing.
constexpr std::size_t kThisGameSpace = 0x80;
constexpr std::size_t kThisNetGame = 0xb8;
constexpr std::size_t kThisProps = 0xc0;
constexpr std::size_t kThisHandleTable = 0xd0;
constexpr std::size_t kThisRows = 0x100;
// The row (CI). Stride 0xb8 (IMUL R14,RDX,0xb8 at 0x140d297b4); flags at +2; the pools; the timestamp; the table and its count.
constexpr std::size_t kRowStride = 0xb8;
constexpr std::size_t kRowFlags = 0x2;
constexpr std::size_t kRowShield = 0x1c;
constexpr std::size_t kRowHealth = 0x20;
constexpr std::size_t kRowTimestamp = 0x24;
constexpr std::size_t kRowDamageTable = 0x70;
constexpr std::size_t kRowDamageTableCount = 0xa0;
constexpr std::size_t kRowLastHitGun = 0xb0;
// The stats record (CD). Stride 0x38 (0x140d297c0); the two caps.
constexpr std::size_t kStatsStride = 0x38;
constexpr std::size_t kStatsMaxShield = 0x20;
constexpr std::size_t kStatsMaxHealth = 0x24;
// The user records. m_users starts at 0x63558; the team slot is at +0x94 of a 0xa8-byte record (0x635ec + slot*0xa8, 0x140d29b57).
constexpr std::size_t kUsersBase = 0x63558;
constexpr std::size_t kUserTeamSlot = 0x94;
constexpr std::size_t kUserRecordBytes = 0xa8;
// The events. The killed event is 0x30 bytes (MOV R9D,0x30 at 0x140d29a28) and its washeadshot word sits at +0x24 (the store
// at RBP-0x24, 0x140d29a48..0x140d29a6a); the damaged event is 0x20 bytes (0x140d29c3f).
constexpr std::size_t kKilledEventBytes = 0x30;
constexpr std::size_t kKilledWasHeadshot = 0x24;
constexpr std::size_t kDamagedEventBytes = 0x20;
}  // namespace pc_layout

// ---- the call adapters (the body's calls, mapped to the PC calls) ---------------------------------------------------------

// The body's `NWriteLog::WriteLog` is variadic and the PC WriteLog is too, but C++ cannot forward `...` to another variadic
// function. The body makes exactly two calls, one per format pointer above, so the adapter reads the arguments of each call and
// passes them on in the PC order. A call with any other format is refused: nothing is written, and the binding writes no line
// of its own (the body's log lines are the PC ones).
namespace NRadEngine::NWriteLog {
void WriteLog(ELogLevel level, unsigned long long channel, const char* format, ...) {
  if (g_pc.write_log == nullptr) {
    return;
  }
  va_list args;
  va_start(args, format);
  if (format == DAT_032c99c8) {
    g_pc.write_log(static_cast<unsigned int>(level), channel, format);
  } else if (format == DAT_032c997a) {
    // Order of the body's arguments: killer name, victim name, team slot (uint16, promoted to int), gun name, x, y, z.
    const char* killer = va_arg(args, const char*);
    const char* victim = va_arg(args, const char*);
    const int team = va_arg(args, int);
    const char* gun = va_arg(args, const char*);
    const double x = va_arg(args, double);
    const double y = va_arg(args, double);
    const double z = va_arg(args, double);
    g_pc.write_log(static_cast<unsigned int>(level), channel, format, killer, victim, team, gun, x, y, z);
  }
  va_end(args);
}
}  // namespace NRadEngine::NWriteLog

namespace NRadEngine {

// PC 0x1400d0a40 (lasthitguntype String, site 0x140d29ba9). Not established: its ABI was not read. See kUnestablishedCallees.
const char* CSymbol64::String() const { return ""; }

// The body's CMemory::Fill zeroes the table entry's reserved word. This is the body's own helper; no PC address is involved.
void CMemory::Fill(void* dst, unsigned char value, unsigned long long size) { std::memset(dst, value, size); }

const SPeer SPeer::kAllPeers = {~std::uint64_t{0}};          // ADR 0050 section 1 (dest = ~0): not read from the binary
const uint64_t CBroadcaster::kReliable = 1;                   // not read from the binary: kUnestablishedCallees
const uint64_t kR15MaxDamageTypes = kPcMaxDamageTypes;

void CncaGameSpace::SendEventGlobal(CSymbol64 event, const void* data, unsigned long long size, CSymbol64 type,
                                    unsigned int flags) {
  if (g_pc.send_event_global == nullptr) {
    return;
  }
  g_pc.send_event_global(this, static_cast<std::uint64_t>(event.value), data, size, static_cast<std::uint64_t>(type.value),
                         flags);
}

// Not established (0x140510060 behind the three wrappers; its ABI was not read): no call is made here.
void CncaGameSpace::SendComponentEventGlobal(CSymbol64, SActor, CSymbol64, unsigned int) {}

// Not established: the PC address of GlobalClock was not read. The clock is a zeroed stand-in until it is.
namespace {
CClock g_unestablished_clock{};
}  // namespace
const CClock* CncaGameSpace::GlobalClock() const { return &g_unestablished_clock; }

template <typename T>
void CComponentHandle<T>::RefreshCache() const {}  // Not established: the PC refresh was not read.

// The body's out-of-line helper for a component handle (asm label: the C2 constructor). Not established: its PC address was not read.
void ConstructHandle(CComponentHandle<CTransformCS>*, CncaGameSpaceMT*, const SActorGUID&, CSymbol64) __asm__(
    "_ZN10NRadEngine16CComponentHandleINS_12CTransformCSEEC2EPNS_15CncaGameSpaceMTERKNS_10SActorGUIDENS_9CSymbol64E");
void ConstructHandle(CComponentHandle<CTransformCS>*, CncaGameSpaceMT*, const SActorGUID&, CSymbol64) {}

CTransformQ CTransformCS::ComputeLocalToWorldTransfQ(SCompactPoolHandle) const { return CTransformQ{}; }

template <unsigned long long N, typename P, typename C, typename Q>
void Sort(P, unsigned long long, const C&, const Q&) {}  // Not established: the PC sort was not read.

template <typename T>
void CTable<T>::Insert(unsigned long long, const T*, unsigned long long) {}  // Not established: the PC insert was not read.

}  // namespace NRadEngine

namespace NRadEngine::NRadGame {

const SR15NetUserId SR15NetUserId::kInvalid = {kInvalidUserIdValue};  // not read from the binary: kUnestablishedCallees

SR15NetUserId CR15NetGame::UserId(SActorGUID) const { return SR15NetUserId::kInvalid; }  // Not established (the owner check)
SActorGUID CR15NetGame::UserActor(unsigned short) const { return SActorGUID{}; }        // Not established (0x1401c76f0)

// PC 0x1401c9a20, read at the two UserName call sites (see PcFunctions::user_name).
const char* CR15NetGame::UserName(SR15NetUserId id) const {
  if (g_pc.user_name == nullptr) {
    return "";
  }
  return g_pc.user_name(this, id.value);
}

// Not established (0x140c566c0; its ABI was not read): no broadcast is sent.
template <typename T>
void CR15NetGame::Broadcast(const T&, const void*, unsigned long long, SPeer, unsigned long long) {}

}  // namespace NRadEngine::NRadGame

// The body's CComponentSystem virtuals (IsComponentValid, ComponentID, ComponentOwner) are called through the object's vtable,
// so this translation unit needs no definition of them. Their PC slots are open: see kUnestablishedCallees.

}  // namespace binding_process_damage_server

namespace binding_process_damage_server {

// ---- the entry and the install gate ----------------------------------------------------------------------------------------

// The callees the body makes on PC whose address, ABI or slot has not been read. The install gate refuses while any is
// listed here. Each reason names the read that would establish it. Keep this table in step with the adapters above.
struct UnestablishedCallee {
  const char* what;
  const char* reason;
};
// The number of entries in kUnestablishedCallees below: one for each callee, check or measurement still open.
inline constexpr std::size_t kUnestablishedCalleeCount = 13;
inline constexpr std::array<UnestablishedCallee, kUnestablishedCalleeCount> kUnestablishedCallees = {{
    {"virtual slots of ComponentID, ComponentOwner and IsComponentValid",
     "the body calls IsComponentValid at vtable slot 0x1d0 (Quest); PC calls it at 0x1c8 (heal bubble targets). The PC slots of ComponentID and ComponentOwner were not read."},
    {"CR15NetGame::UserId and UserActor, and the owner check",
     "PC 0x1401c76f0 is the user-actor helper; the owner check is a call at 0x140d09db0 on PC. Neither was read for its ABI or result."},
    {"CR15NetGame::Broadcast", "PC 0x140c566c0 (site 0x140d29af9): its ABI was not read."},
    {"CncaGameSpace::SendComponentEventGlobal", "PC 0x140510060 behind the three wrappers 0x140ccffa0, 0x140ccf3a0, 0x140ccf310: its ABI was not read."},
    {"CncaGameSpace::GlobalClock", "its PC address was not read; the body reads microseconds at +0x28."},
    {"CSymbol64::String", "PC 0x1400d0a40 (site 0x140d29ba9): its ABI was not read."},
    {"ConstructHandle, CComponentHandle::RefreshCache, CTransformCS::ComputeLocalToWorldTransfQ",
     "their PC addresses were not read."},
    {"CTable::Insert and the Sort template", "their PC addresses were not read (the PC search is 0x1400d0fc0)."},
    {"SR15NetUserId::kInvalid, SPeer::kAllPeers, CBroadcaster::kReliable",
     "their PC values were not read (kAllPeers is ~0 in ADR 0050 section 1 only)."},
    {"CR15NetGame::m_userSlots (offset 0x138)", "the PC offset was not read."},
    {"the install's prologue check covers 16 bytes", "the targets header's 16 bytes end inside PUSH R15 (41 57); the 17th byte was not read."},
    {"the owner check's branch", "the body computes it inline; the PC binary makes it a call, and the two were not compared."},
    {"calls per frame (ADR 0038 measurement)", "not measured: no echovr.exe on the build machine, and no run. Owed to the cutover seam."},
}};

inline constexpr std::size_t kPrologueBytesChecked = nevr_combat_overcharge::kPrologueBytes;

enum class InstallResult : std::uint8_t { kInstall, kPrologueMismatch, kUnestablished };

struct InstallCheck {
  InstallResult result;
  std::size_t first_difference;  // index of the first byte that differs, or kPrologueBytesChecked when none
};

// The gate, before any write. `live` is the 16 bytes at the resolved target. `unestablished` is how many entries of
// kUnestablishedCallees the cutover has closed (0 means all of them), counted by the caller, which owns the table's state.
inline InstallCheck CheckInstall(const std::uint8_t* live, std::size_t unestablished) {
  std::size_t first = kPrologueBytesChecked;
  for (std::size_t i = 0; i < kPrologueBytesChecked; ++i) {
    if (live[i] != nevr_combat_overcharge::kProcessDamageServerPrologue[i]) {
      first = i;
      break;
    }
  }
  if (first != kPrologueBytesChecked) {
    return {InstallResult::kPrologueMismatch, first};
  }
  if (unestablished != 0) {
    return {InstallResult::kUnestablished, first};
  }
  return {InstallResult::kInstall, first};
}

// The detour, installed at the cutover in place of ProcessDamageServer. It is a full replacement (ADR 0038 decision 3, ADR 0051
// rule 3): the body runs and the original is never called, so there is no trampoline. The Win64 convention gives the body's
// signature the PC shape: RCX = this, EDX = hdamage, XMM2 = damage, R9 = dmgtype, the fifth argument on the stack (3-D1-pc.md section 3).
inline void ProcessDamageServerDetour(NRadEngine::NRadGame::CR15NetDamageableCS* self, NRadEngine::SCompactPoolHandle hdamage,
                                      float damage, NRadEngine::CSymbol64 dmgtype, NRadEngine::CSymbol64 bodyparthit) {
  self->ProcessDamageServer(hdamage, damage, dmgtype, bodyparthit);
}

}  // namespace binding_process_damage_server
