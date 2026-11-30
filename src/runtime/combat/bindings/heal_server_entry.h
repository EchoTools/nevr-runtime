#pragma once
// The entry points of the HealServer binding that the install (heal_server_install.cpp) attaches: the damageable subsystem's entry, which
// routes OVERCHARGE's markers to their input and runs the reconstructed body for every other amount (the stock function while the body is
// not enabled). This header includes no Windows header, so the binding, its native tests and the install can all see it.
//
// Ported from he_is_the_cat's plugin/powerboost.cpp (heisthecat31/EchoCombat, c3ff4b54): its Hooked_Heal, which routes the markers
// before Real_Heal and calls Real_Heal for every other amount.
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>

#include "combat/overcharge/heal_server_targets.h"

namespace nevr_combat::overcharge {
struct OverchargeUse;
struct DeclinedReport;
struct OverchargeLink;
struct OverchargeUnlink;
struct ClientUse;
}  // namespace nevr_combat::overcharge

namespace binding_heal_server {

// The stock HealServer: (damageable system, index, amount, a4, a5). Its trampoline is what MinHook writes when the install attaches.
using StockHealFn = void (*)(void* self, std::uint32_t index, float amount, std::uint64_t a4, std::uint64_t a5);
extern StockHealFn g_stock_heal;

// The cutover's seam for the marker route (heal_server.cpp): the sink a client's use goes to (the OVERCHARGE use message), the clock the
// route reads, and whether this process is the server (a server takes no marker here: the use comes to it as the OVERCHARGE message).
// Call it before InstallPassThrough attaches the hook; the route reads these under its marker lock.
void SetMarkerRoute(void (*sendUse)(const nevr_combat::overcharge::OverchargeUse& use), std::uint64_t (*nowMs)(), bool server);

// The cutover's seam for the lines a declined marker writes (heal_marker.h DeclinedCount): the line of each decline (its DeclinedReport, the
// amount and the damageable) and the count the flush writes. Call it before InstallPassThrough attaches the hook.
void SetDeclinedSinks(void (*reportDeclined)(const nevr_combat::overcharge::DeclinedReport& report, float amount, std::uint32_t damageable),
                      void (*reportFlushed)(std::uint32_t count));

// Writes, through the flush sink, the count of declined markers no line covered, once none has come for the quiet period. Cheap and
// lock-guarded: the cutover calls it every frame on both roles.
void FlushDeclinedMarkers();

// Turns the marker input on or off (on by default). Off, a marker is an ordinary heal amount and the entry does not route it. The cutover
// turns it off when OVERCHARGE's damage hook did not install, so no marker is swallowed while nothing is wired to take it.
void SetMarkerInput(bool on);

// The PC addresses the reconstructed body calls, and the value of its one data word. The install fills it from the live image after it
// has checked each callee's prologue (heal_server_install.cpp), then calls EnableBody.
struct HealCallees {
  void* update_weapon_system;
  void* is_player_unassigned_weapon_state;
  void* compare_sync_fields;
  void* resolve_handle;
  void* send_message;
  std::uint32_t invalid_handle;
};

// Turns the reconstructed body on for ordinary heals: from now on every amount that is not a marker runs the body (heal_server.cpp Heal)
// and not the stock function. Call it before the hook attaches. Until it is called the entry runs the stock function (the trampoline).
void EnableBody(const HealCallees& callees);

// True once EnableBody has been called.
bool BodyEnabled();

// This client's OVERCHARGE use (the ClientUse a link marker reads), filled by the heal entry when the client's own use passes through it.
nevr_combat::overcharge::ClientUse* ClientUseState();

// The subsystem's entry for HealServer (ADR 0039 decision 5): a marker is routed to its input and never reaches the body or the stock
// function; every other amount runs the reconstructed body when it is enabled, else g_stock_heal with its arguments unchanged.
void HealServerEntry(void* self, std::uint32_t id, float amount, std::uint64_t a4, std::uint64_t a5);

// The prologue check the install makes before it writes: true when the live bytes at the target are the pinned ones.
inline bool PrologueMatches(const std::uint8_t* live) {
  return std::memcmp(live, nevr_combat_overcharge::kHealServerPrologue.data(), nevr_combat_overcharge::kHealServerPrologueBytes) == 0;
}

// The index of the first byte of `live` that differs from the pinned prologue, or kHealServerPrologueBytes when none does. The install's
// refusal line names it (logging.md Rule 6).
inline std::size_t FirstPrologueDifference(const std::uint8_t* live) {
  for (std::size_t i = 0; i < nevr_combat_overcharge::kHealServerPrologueBytes; ++i) {
    if (live[i] != nevr_combat_overcharge::kHealServerPrologue[i]) return i;
  }
  return nevr_combat_overcharge::kHealServerPrologueBytes;
}

// The install's order (heal_server_install.cpp runs it on PC; the native test runs it on fakes). The pinned bytes are checked before any
// attach. The target is published into g_stock_heal before the hook is attached, because a detour can run on another thread as soon as
// the hook is enabled, and it calls g_stock_heal for every amount that is not a marker. A refused attach clears the slot again.
//   resolve()            the game's address for the pinned VA, or nullptr when it does not resolve
//   matches(target)      true when the live bytes at target are the pinned prologue
//   attach(slot, name)   installs the pass-through through the hook manager: *slot holds the target on entry and the trampoline on success
//   refuse(target)       reports a prologue mismatch or an unresolved target (target is nullptr when it does not resolve)
inline constexpr const char* kHealHookName = "HealServer pass-through";

template <typename Resolve, typename Matches, typename Attach, typename Refuse>
bool InstallPassThrough(Resolve resolve, Matches matches, Attach attach, Refuse refuse) {
  void* const target = resolve();
  if (target == nullptr || !matches(target)) {
    refuse(target);
    return false;
  }
  g_stock_heal = reinterpret_cast<StockHealFn>(target);
  if (!attach(&g_stock_heal, kHealHookName)) {
    g_stock_heal = nullptr;
    return false;
  }
  return true;
}

}  // namespace binding_heal_server

namespace binding_heal_server_install {

// Attaches the pass-through at echovr.exe's image base (heal_server_install.cpp). Returns false, with nothing attached, when the pinned
// bytes do not match or the hook does not attach; a mismatch is reported at Warning there. A second call, from any thread, returns true
// without writing.
bool InstallHealServer(std::uintptr_t imageBase);

}  // namespace binding_heal_server_install

// The damageable subsystem's other binding, CR15NetHealBubbleCS::UpdateActiveHealBubble (update_active_heal_bubble.cpp), declares its cutover
// seams here beside the entry's: one header for the two bindings the damageable subsystem installs (ADR 0039 decision 5).
namespace binding_update_active_heal_bubble {

// The link cone's route: the two OVERCHARGE message sends and this client's use, set by the cutover once the edge's messages are registered.
void SetConeRoute(void (*sendLink)(const nevr_combat::overcharge::OverchargeLink& link),
                  void (*sendUnlink)(const nevr_combat::overcharge::OverchargeUnlink& unlink),
                  nevr_combat::overcharge::ClientUse* const clientUse);

// The component virtuals' adapter (the body's three calls reach the object's PC slots): on after the body's install gate has passed.
void SetPcVirtuals(bool on);

// The body's install gate and its data, for the cutover seam (heal_server_install.cpp): the pinned VA and prologue, the count of
// kUnestablishedCallees entries still open, and the Rule 6 text of a refusal. Nothing here writes.
enum class InstallGate : std::uint8_t { kPass, kPrologueMismatch, kUnestablished };
std::uintptr_t UpdateActiveHealBubbleVa();
std::size_t UpdateActiveHealBubblePrologueBytes();
const std::uint8_t* UpdateActiveHealBubblePrologue();
std::size_t UnestablishedCalleeCount();
InstallGate CheckInstallGate(const std::uint8_t* live, std::size_t* firstDifference);
std::string PrologueRefusalText(const std::uint8_t* live, std::size_t firstDifference);

}  // namespace binding_update_active_heal_bubble

namespace binding_update_active_heal_bubble_install {

// The install seam: resolve the body at the image base + the pinned VA, read its 16 live bytes, ask the gate, and (when it passes)
// attach the detour and turn the component-virtual adapter on. Returns false, with nothing written, while the gate refuses.
bool InstallUpdateActiveHealBubble(std::uintptr_t imageBase);

}  // namespace binding_update_active_heal_bubble_install
