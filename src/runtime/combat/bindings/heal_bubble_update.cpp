// The PC binding of CR15NetHealBubbleCS::Update (docs/adr/0050-combat-message-schema.md section 10; ADR 0051 rule 3).
//
// The body is src/combat/medigun/cr15_net_heal_bubble_cs_update.cpp, kept byte for byte. This file includes it inside a namespace
// of its own and defines what the body needs from the PC build: the out-of-line functions it calls and the adapters that turn
// each call into the call the PC binary makes. The PC addresses, the call shapes and the field offsets are the ones pinned in
// src/combat/medigun/heal_bubble_update_targets.h.
//
// Debt (ADR 0051 rule 5, ledger row B008 7ar):
//   Debt: the body is graded REVIEW, not proven, and it is the per-frame update of the heal bubble system. The ledger states it
//     as "The heal-bubble Update (CR15NetHealBubbleCS::Update 0xD66310, per frame, a hot path) used at REVIEW grade in v6.20.0
//     to drive OVERCHARGE's per-frame hub (P7)".
//   Rule departed from: ADR 0038 and ADR 0050 section 10 (a hot path is fully reconstructed, and a reconstruction is proven
//     before it is kept). The ledger names the rules "ADR 0050 s10; ADR 0038/0051 rule 3 (a hot path is fully reconstructed)".
//   Why: the ledger gives "the same terms as R4 (7z) and AttackTarget; its body is in-tree", the exception row 7z records for
//     UpdateActiveHealBubble, which OVERCHARGE also needs at REVIEW grade, and the ADR 0038 measurement of calls per frame,
//     which is open (the last entry of kUnestablishedCallees).
//   Owner: nevr-pm (the ledger's owner column reads "nevr-runtime-two binds; nevr-giveyouup proves").
//   What ends it: an equivalence checker grades the body ACCEPT (ledger row 7ar: "v6.21.0: the body graded ACCEPT").
//
// Inert: nothing in the tree installs this binding, and it adds no detour of its own yet. No detour is installed on this function
// (BUBBLE_UPDATE_RVA, 0xd66310): the former powerboost detour is not installed, because nothing calls its Install or Start. At the
// cutover the seam installs this binding's one detour on the function (ADR 0050 section 10; ADR 0039, one owner for each hooked
// function). The install gate below (CheckInstall) refuses while a PC fact the body relies on is not
// established (the table kUnestablishedCallees names each one and its reason). Until the cutover g_pc is all null, so every
// adapter does nothing.
//
// This file includes no Windows header: the body must not see windows.h (ADR 0050 section 10), so the hook-manager call, the
// Rule 6 log of an install and the PC image base live in the cutover seam, which passes the resolved function pointers in g_pc.
#include <array>
#include <cstddef>
#include <cstdint>

#include "combat/medigun/heal_bubble_update_targets.h"
#include "combat/pipeline_prelude.h"

namespace nevr_combat::binding_heal_bubble_update {

#include "combat/medigun/cr15_net_heal_bubble_cs_update.cpp"

// ---- the PC functions the adapters call. Set by the cutover seam; null until then (the binding is inert). ---------------------
// Each member's comment names the pin its address and call shape come from (Win64: RCX, RDX, R8, R9, then the stack).
struct PcFunctions {
  // GetNetGameFromContext, PC 0x140113a90 (kCalleeGetNetGameFromContext). Call site 0x140d66457: RCX = [gamespace+0x8], the game.
  NRadEngine::NRadGame::CR15NetGame* (*get_net_game)(const NRadEngine::NRadGame::CR15Game* game);
  // The net game's authority peer, PC 0x1401ab5c0 (kCalleeGetAuthorityPeer, INFERRED). RCX = the net game, RAX = the peer value.
  NRadEngine::SPeer (*authority_peer)(const NRadEngine::NRadGame::CR15NetGame* self);
  // Broadcast of the param update, PC 0x140c5b510 (kCalleeBroadcast, INFERRED). RCX = the net game, RDX = the message, R8 = 0,
  // R9 = 0, [RSP+0x20] = the peer value, [RSP+0x28] = the flags.
  void (*broadcast)(NRadEngine::NRadGame::CR15NetGame* self, const void* message, const void* data, std::uint64_t size,
                    std::uint64_t peer, std::uint64_t flags);
  // CncaGameSpace::GlobalClock, PC 0x1404f3950 (kCalleeGlobalClock, INFERRED). RCX = the game space, RAX = the clock.
  NRadEngine::CClock* (*global_clock)(const NRadEngine::CncaGameSpace* self);
  // UpdateActiveHealBubble, PC 0x140d6d1d0 (kCalleeUpdateActiveHealBubble, INFERRED). RCX = this, EDX = the handle, XMM2 = dt.
  void (*update_active)(NRadEngine::NRadGame::CR15NetHealBubbleCS* self, NRadEngine::SCompactPoolHandle handle, float dt);
  // DeactivateHealBubbleLocally, PC 0x140cc0d00 (kCalleeDeactivateHealBubbleLocally, INFERRED). RCX = this, EDX = the handle,
  // R8 = the send-event flag.
  void (*deactivate)(NRadEngine::NRadGame::CR15NetHealBubbleCS* self, NRadEngine::SCompactPoolHandle handle,
                     unsigned int send_event);
};
inline PcFunctions g_pc{};

// The flags the PC passes to Broadcast: the call site loads the 8-byte value at 0x141ccfb90 (kBroadcastFlagsAddress), a qword
// in .rdata that the PE file holds as ff*8 (read from the PC binary, not in the tree).
inline constexpr std::uint64_t kBroadcastFlagsValue = ~std::uint64_t{0};

// ---- the call adapters (the body's calls, mapped to the PC calls) ---------------------------------------------------------

namespace NRadEngine {

// The body's reliable-queue flag is the value the PC loads from kBroadcastFlagsAddress (see kBroadcastFlagsValue).
const uint64_t CBroadcaster::kReliable = kBroadcastFlagsValue;

// Stand-ins that keep an inert binding from dereferencing a null object: a zeroed clock and an empty net game.
namespace {
CClock g_inert_clock{};
NRadGame::CR15NetGame g_inert_net_game{};
}  // namespace

CClock* CncaGameSpace::GlobalClock() const {
  if (g_pc.global_clock == nullptr) {
    return &g_inert_clock;
  }
  return g_pc.global_clock(this);
}

namespace NRadGame {

CR15NetGame* CR15Game::NetGameMT() const {
  if (g_pc.get_net_game == nullptr) {
    return &g_inert_net_game;
  }
  return g_pc.get_net_game(this);
}

SPeer CR15NetGame::Server() const {
  if (g_pc.authority_peer == nullptr) {
    return SPeer{};
  }
  return g_pc.authority_peer(this);
}

template <class T>
void CR15NetGame::Broadcast(const T& msg, const void* data, unsigned long long size, SPeer peer, unsigned long long flags) {
  if (g_pc.broadcast == nullptr) {
    return;
  }
  g_pc.broadcast(this, &msg, data, size, peer.value, flags);
}

void CR15NetHealBubbleCS::UpdateActiveHealBubble(SCompactPoolHandle hhealbubble, float dt) {
  if (g_pc.update_active == nullptr) {
    return;
  }
  g_pc.update_active(this, hhealbubble, dt);
}

void CR15NetHealBubbleCS::DeactivateHealBubbleLocally(SCompactPoolHandle hhealbubble, unsigned int sendevent) {
  if (g_pc.deactivate == nullptr) {
    return;
  }
  g_pc.deactivate(this, hhealbubble, sendevent);
}

}  // namespace NRadGame
}  // namespace NRadEngine

// ---- the entry and the install gate ----------------------------------------------------------------------------------------

// KNOWN-WRONG #2846: the body reads vtable slot kBodyValidSlot, which is Valid only in Quest's numbering; PC's Valid is slot
// nevr_combat_medigun::kVtableIsComponentValidSlot. The binding stays uninstalled on PC until #2846 closes (ledger row B008 7az
// is the footnote). The two addresses below are NOT CHECKED: their basis is an earlier read of the PC binary recorded outside
// this tree (#2846, "Not shown"); neither was re-read in this seam.
// The body's vtable slot (the Quest numbering, inside Valid).
inline constexpr std::size_t kBodyValidSlot = 0x1d0;
// NOT CHECKED (basis: an earlier read of the PC binary recorded outside this tree; #2846 "Not shown"): PC's IsComponentValid,
// the function in slot nevr_combat_medigun::kVtableIsComponentValidSlot (0x1c8).
inline constexpr std::uint64_t kPcIsComponentValidVa = 0x140331990;
// NOT CHECKED (basis: an earlier read of the PC binary recorded outside this tree; #2846 "Not shown"): the function in slot
// kBodyValidSlot. The unchecked claim is that it is a ComponentGUID-style writer, so the binding must not call it.
inline constexpr std::uint64_t kPcSlot1d0WriterVa = 0x1402D51A0;

// The facts the body relies on that the PC binary has not established. The install gate refuses while any is listed. Each
// reason names what would establish it. Keep this table in step with the adapters above.
struct UnestablishedCallee {
  const char* what;
  const char* reason;
};
// The number of entries in kUnestablishedCallees below.
inline constexpr std::size_t kUnestablishedCalleeCount = 5;
inline constexpr std::array<UnestablishedCallee, kUnestablishedCalleeCount> kUnestablishedCallees = {{
    {"the virtual slot of IsComponentValid",
     "KNOWN-WRONG #2846 (ledger row B008 7az): the body calls it at vtable offset 0x1d0 (the Quest slot, inside Valid), which on PC is, by an unchecked earlier read, the function kPcSlot1d0WriterVa; the PC calls Valid at 0x1c8 (heal_bubble_update_targets.h, kVtableIsComponentValidSlot; kPcIsComponentValidVa). The body's text is not edited, so the binding stays uninstalled on PC until #2846 closes: a binding-side fix makes PC call slot 0x1c8, a test pins the PC slot, and this entry is removed (docs/adr/0050-combat-message-schema.md section 10)."},
    {"the callees' names and call shapes",
     "heal_bubble_update_targets.h grades the net game's authority peer (0x1401ab5c0), Broadcast (0x140c5b510), GlobalClock (0x1404f3950), UpdateActiveHealBubble (0x140d6d1d0) and DeactivateHealBubbleLocally (0x140cc0d00) INFERRED: the call sites were read, the callees were not read to their ends."},
    {"the layout of the param update the Broadcast call receives",
     "the body's SR15NetHealBubbleParamUpdate field order is the Quest's; the PC stack stores at [RSP+0x30] to [RSP+0x60] read the same CI fields in that order (heal_bubble_update_targets.h), but the message's size and its last word were not read."},
    {"the body's grade",
     "REVIEW, not ACCEPT (the ledger's row 7ar): an equivalence checker has not graded it."},
    {"calls per frame (ADR 0038 measurement)",
     "not measured: no run of the PC game and no performance probe. ADR 0050 section 10 owes the measurement before a binding replaces the original of a per-frame function."},
}};

inline constexpr std::size_t kPrologueBytesChecked = nevr_combat_medigun::kPrologueSize;

enum class InstallResult : std::uint8_t { kInstall, kPrologueMismatch, kUnestablished };

struct InstallCheck {
  InstallResult result;
  std::size_t first_difference;  // index of the first byte that differs, or kPrologueBytesChecked when none
};

// The gate, before any write. `live` is the bytes at the resolved target (kPrologueSize of them). `unestablished` is how many
// entries of kUnestablishedCallees the cutover has left open (0 means all are closed), counted by the caller, which owns the
// table's state.
inline InstallCheck CheckInstall(const std::uint8_t* live, std::size_t unestablished) {
  std::size_t first = kPrologueBytesChecked;
  for (std::size_t i = 0; i < kPrologueBytesChecked; ++i) {
    if (live[i] != nevr_combat_medigun::kPrologueBytes[i]) {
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

// The replacement the cutover seam puts behind the existing detour. It is a full replacement (ADR 0038 decision 3, ADR 0051
// rule 3): the body runs and the original is not called. The Win64 convention gives the body's signature the PC shape: RCX = this
// (the heal bubble system), no other argument.
inline void HealBubbleUpdateDetour(NRadEngine::NRadGame::CR15NetHealBubbleCS* self) { self->Update(); }

}  // namespace nevr_combat::binding_heal_bubble_update
