// The PC binding of CR15NetDamageableCS::ApplyDamageAndNotify (VA 0x140CC10B0, 96 bytes; docs/adr/0050-combat-message-schema.md
// section 10; ADR 0051 rule 3).
//
// The body is src/combat/overcharge/apply_damage_and_notify.cpp, kept byte for byte. This file includes it inside a namespace of its
// own and supplies what the body needs from the PC build: the two continuation chunks it hands state on to (0x140CC1110 and
// 0x140CC1395), reached through PcFunctions, and nothing else. The body makes no other call.
//
// Debt: the body is unproven and its two chunks are faked. The body is unproven on the terms of B008 (row 7l: a full read against the disassembly plus a host test per decision), and its two
// continuation chunks 0x140CC1110 and 0x140CC1395 are faked here and in the body's test (row 7ae). The binding debt for 0x140CC10B0,
// among the four unbound bodies, is row 7v.
// Rule departed from: ADR 0050 section 10 imports a body that is complete and proven; this body is imported unproven.
// Why: B008 requires a full read against the disassembly plus a host test per decision (rows 7l, 7ae, 7v). The state the body hands to its chunks is not read on PC, so the chunks cannot yet be called.
// Owner: nevr-pm.
// What ends it: the chunks 0x140CC1110 and 0x140CC1395 are reconstructed or proven (row 7ae), or a live run shows the damage path.
// Where the chunks are, read in the disassembly of echovr.exe 0x140CC10B0 (169 instructions): the 96-byte
// body is 0x140CC10B0 to 0x140CC110F and holds no CALL. 0x140CC1110 is the first byte past it, and is the rest of the stock
// function itself, reached by the JZ at 0x140CC1103 and by the fall-through of the JZ at 0x140CC110A. The stock function's state at
// 0x140CC1110 is in registers and in its frame (for example RSI = self, R12 = arg4, RDI = a8 loaded from [RSP+0xE8]), so the
// chunk_1110 signature below, which names id, damage, entry and def as arguments, is not established by that listing.
// 0x140CC1395 is the shared epilogue (ADD RSP,0x78; six POPs; RET), reached by the JZ at 0x140CC110A when the gate fails.
//
// Inert: nothing in the tree installs this binding in this step. The gate (CheckInstall) refuses to install while a chunk is open, and
// the cutover seam that installs the detour is the one that reads it. On a server the apply pass-through, installed by overcharge_cutover::Start,
// installs a detour at 0x140CC10B0; that pass-through is the one owner of that address (ADR 0039), and this binding is not. Until then every PcFunctions member is
// null, so each chunk does nothing.
//
// This file includes no Windows header (ADR 0050 section 10): the PatchDetour call and the Rule 6 log of an install live in the cutover
// seam, which passes the resolved functions in g_pc. The Rule 6 line of a refused install is built here as text, for that seam to log.
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>

#include "combat/overcharge/process_damage_server_targets.h"

namespace nevr_combat::binding_apply_damage_and_notify {

#include "combat/overcharge/apply_damage_and_notify.cpp"

// ---- the pin --------------------------------------------------------------------------------------------------------------------
// The VA is nevr_combat_overcharge::kApplyDamageAndNotify (process_damage_server_targets.h). The prologue is the 13 bytes that the
// former PC check compared (APPLY_BYTES, in the former powerboost.cpp; that check is not installed now), through Check() (memcmp over
// all 13 bytes). The bytes decode as the body's own prologue reads them: movss [rsp+0x18],xmm2;
// mov [rsp+0x10],edx; push rbx; push rbp; push rsi.
// The bytes are the targets header's (kApplyDamageAndNotifyPrologue, one copy for the binding and the apply pass-through).
inline constexpr std::size_t kPrologueBytes = nevr_combat_overcharge::kApplyPrologueBytes;
inline constexpr std::array<std::uint8_t, kPrologueBytes> kApplyDamageAndNotifyPrologue =
    nevr_combat_overcharge::kApplyDamageAndNotifyPrologue;

// The continuations the body hands state to, both open (row 7ae): 0x140CC1110 and 0x140CC1395.
inline constexpr std::size_t kOpenCalleeCount = 2;

// Text of the Rule 6 line. The hook's name and the consequence are fixed; the rest is read from the pin and the live bytes.
inline constexpr const char* kHookName = "ApplyDamageAndNotify";
inline constexpr const char* kConsequence = "binding not installed; the stock damage path runs unchanged";
inline constexpr std::size_t kByteTextBytes = 3;  // two hex digits and the terminating NUL
inline constexpr std::size_t kVaTextBytes = 16;   // "0x" and up to 9 hex digits, and the terminating NUL

// ---- the PC functions the body's chunks reach. Set by the cutover seam; null until then (the binding is inert). -------------------
struct PcFunctions {
  // The continuation at 0x140CC1110: the state the body hands on (self, id, damage, arg4, entry, def). It is a range of the same
  // function, not a function of its own, so the PC binding cannot call it until it is reconstructed (row 7ae).
  void (*chunk_1110)(char* self, std::uint32_t id, float damage, std::uint64_t arg4, char* entry, char* def);
  // The shared epilogue at 0x140CC1395: add rsp,0x78; pop x6; ret. It takes no arguments (row 7ae).
  void (*chunk_1395)();
};
inline PcFunctions g_pc{};

// ---- the gate and the Rule 6 line ----------------------------------------------------------------------------------------------

enum class InstallResult : std::uint8_t { kInstall, kPrologueMismatch, kUnestablished };

struct InstallCheck {
  InstallResult result;
  std::size_t first_difference;  // index of the first byte that differs, or kPrologueBytes when none
};

// The gate, before any write. `live` is the bytes at the resolved target. `unestablished` is how many chunks are still open; the cutover
// passes the count it has closed, so 0 means every chunk is established. A changed prologue is reported before an open chunk.
inline InstallCheck CheckInstall(const std::uint8_t* live, std::size_t unestablished) {
  std::size_t first = kPrologueBytes;
  for (std::size_t i = 0; i < kPrologueBytes; ++i) {
    if (live[i] != kApplyDamageAndNotifyPrologue[i]) {
      first = i;
      break;
    }
  }
  if (first != kPrologueBytes) {
    return {InstallResult::kPrologueMismatch, first};
  }
  if (unestablished != 0) {
    return {InstallResult::kUnestablished, first};
  }
  return {InstallResult::kInstall, first};
}

// The Rule 6 Warning line of a refused install, for the cutover to log: the hook, its address, the expected and the actual bytes, the
// first byte that differs, and the consequence in words.
inline std::string Rule6MismatchLine(const std::uint8_t* live, std::size_t first_difference) {
  std::string expected;
  std::string actual;
  for (std::size_t i = 0; i < kPrologueBytes; ++i) {
    std::array<char, kByteTextBytes> text{};
    std::snprintf(text.data(), text.size(), "%02x", static_cast<unsigned>(kApplyDamageAndNotifyPrologue[i]));
    expected += text.data();
    std::snprintf(text.data(), text.size(), "%02x", static_cast<unsigned>(live[i]));
    actual += text.data();
  }
  std::array<char, kVaTextBytes> va{};
  std::snprintf(va.data(), va.size(), "0x%llX", static_cast<unsigned long long>(nevr_combat_overcharge::kApplyDamageAndNotify));
  return std::string("[NEVR.PATCH] hook failed name=") + kHookName + " va=" + va.data() + " expected=" + expected + " actual=" +
         actual + " first_difference=" + std::to_string(first_difference) + " consequence=" + kConsequence;
}

// ---- the detour ----------------------------------------------------------------------------------------------------------------

// The detour, installed at the cutover in place of ApplyDamageAndNotify. It is a full replacement (ADR 0038 decision 3, ADR 0051 rule 3):
// the body runs and the original is not called, so there is no trampoline. The Win64 convention gives the body's parameters their PC
// registers: RCX = self, EDX = id, XMM2 = damage, R9 = arg4 (the body's header, 0x140CC10B0).
inline void ApplyDamageAndNotifyDetour(char* self, std::uint32_t id, float damage, std::uint64_t arg4) {
  ApplyDamageAndNotify(self, id, damage, arg4);
}

}  // namespace nevr_combat::binding_apply_damage_and_notify

// ---- the two chunks the body declares, defined here through g_pc. A null pointer does nothing. ----------------------------------

namespace nevr_combat::binding_apply_damage_and_notify {

void ApplyDamageAndNotify_Chunk_140CC1110(char* self, uint32_t id, float damage, uint64_t arg4, char* entry, char* def) {
  if (g_pc.chunk_1110 != nullptr) {
    g_pc.chunk_1110(self, id, damage, arg4, entry, def);
  }
}

void ApplyDamageAndNotify_Chunk_140CC1395() {
  if (g_pc.chunk_1395 != nullptr) {
    g_pc.chunk_1395();
  }
}

}  // namespace nevr_combat::binding_apply_damage_and_notify
