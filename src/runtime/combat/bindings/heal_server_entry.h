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

namespace nevr_combat::binding_heal_server {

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

}  // namespace nevr_combat::binding_heal_server

namespace nevr_combat::binding_heal_server_install {

// Attaches the pass-through at echovr.exe's image base (heal_server_install.cpp). Returns false, with nothing attached, when the pinned
// bytes do not match or the hook does not attach; a mismatch is reported at Warning there. A second call, from any thread, returns true
// without writing.
bool InstallHealServer(std::uintptr_t imageBase);

}  // namespace nevr_combat::binding_heal_server_install

// The damageable subsystem's other binding, CR15NetHealBubbleCS::UpdateActiveHealBubble (update_active_heal_bubble.cpp), declares its cutover
// seams here beside the entry's: one header for the two bindings the damageable subsystem installs (ADR 0039 decision 5).
namespace nevr_combat::binding_update_active_heal_bubble {

// The link cone's route: the two OVERCHARGE message sends and this client's use, set by the cutover once the edge's messages are registered.
void SetConeRoute(void (*sendLink)(const nevr_combat::overcharge::OverchargeLink& link),
                  void (*sendUnlink)(const nevr_combat::overcharge::OverchargeUnlink& unlink),
                  nevr_combat::overcharge::ClientUse* const clientUse);

// The component virtuals' adapter (the body's three calls reach the object's PC slots): on after the body's install gate has passed.
void SetPcVirtuals(bool on);

// The detour the install attaches in place of the game's function: one full replacement (ADR 0038 decision 3, ADR 0051 rule 3), the body
// runs and the original is never called, so there is no trampoline. The arguments are the PC call's shape as bytes (RCX = the bubble,
// EDX = the bubble handle, XMM2 = dt; heal_bubble_update_targets.h), because the body's own types belong to the binding.
void UpdateActiveHealBubbleDetour(void* self, std::uint32_t hhealbubble, float dt);

// The stacking switch the body reads as its file value (0): its pinned PC address, and the install's gate over its live word. A word
// that differs means the game runs the non-default stacking path, which the body would take with 0, so the install refuses.
std::uintptr_t StackingSwitchVa();
bool StackingSwitchAllowsBody(std::uint64_t live);

// The heals the body queued on the game space's deferred method queue, which the binding's queue stand-in dropped (its debt row). The
// cutover reads the count every frame and logs a rise once; reading it clears it.
std::uint64_t TakeDeferredDrops();

// The body's install gate and its data, for the cutover seam (heal_server_install.cpp): the pinned VA and prologue, the count of open
// gate entries (0: every callee and datum the body needs on PC is read; its debt rows are the binding's, not gate entries), and the Rule 6
// text of a refusal. Nothing here writes.
enum class InstallGate : std::uint8_t { kPass, kPrologueMismatch, kUnestablished };
std::uintptr_t UpdateActiveHealBubbleVa();
std::size_t UpdateActiveHealBubblePrologueBytes();
const std::uint8_t* UpdateActiveHealBubblePrologue();
std::size_t UnestablishedCalleeCount();
InstallGate CheckInstallGate(const std::uint8_t* live, std::size_t* firstDifference);
std::string PrologueRefusalText(const std::uint8_t* live, std::size_t firstDifference);

// The Rule 6 text of the install's other two refusals (docs/standards/logging.md, Rule 6: name, VA, expected and actual):
//   CalleePinRefusalText  a callee whose live bytes are not the pin's; live is the bytes read at its resolved address, nullptr when the
//                         address did not resolve (the line then says actual=unresolved)
//   UnresolvedBodyRefusalText  the body's own address does not resolve; expected is its prologue, actual=unresolved
std::string CalleePinRefusalText(const char* name, std::uint64_t va, const std::uint8_t* live, std::size_t liveBytes);
std::string UnresolvedBodyRefusalText();

// The hook name the install's Rule 6 and success lines carry, the replaced function's extent (its .pdata size), and the byte count of
// each callee pin (the install reads that many bytes at a failed pin for its Rule 6 line).
const char* HookName();
std::uint32_t UpdateActiveHealBubbleSize();
std::size_t CalleePinBytes();

// The PC callees the body calls, and the install's resolution of them. resolve(va) answers the live address or nullptr; matches(at,
// expected, count) compares the live bytes with the pin. Every callee must resolve and match; the table is filled only when all do (a
// partial fill would call some function through an address whose bytes were never seen). False means nothing was set, and the out
// parameters name the first pin that failed.
bool ResolvePcCallees(void* (*resolve)(std::uint64_t va), bool (*matches)(const void*, const std::uint8_t*, std::size_t),
                      const char** failedCallee, std::uint64_t* failedVa);

// The install's order, on the seam's own callables, so the native test drives every refusal without a game (heal_server_install.cpp
// binds each one to the game and logs the result):
//   gate()        the prologue and open-entry check (CheckInstallGate), already run; answers which refusal, if any
//   callees()     resolves and pins the body's PC callees (ResolvePcCallees)
//   stacking()    reads the stacking switch's live word and answers StackingSwitchAllowsBody
//   adapter(on)   SetPcVirtuals
//   attach()      PatchDetour of the detour
// A refusal stops the sequence: a callee that does not pin stops before the adapter is turned on, and a failed attach turns it off
// again. Only kInstalled means the game's function is replaced.
enum class ConeInstallResult : std::uint8_t { kInstalled, kRefusedPrologue, kRefusedUnestablished, kRefusedCallee, kRefusedStackingSwitch, kRefusedAttach };

template <typename Gate, typename Callees, typename Stacking, typename Adapter, typename Attach>
ConeInstallResult InstallConeInOrder(Gate gate, Callees callees, Stacking stacking, Adapter adapter, Attach attach) {
  switch (gate()) {
    case InstallGate::kPrologueMismatch:
      return ConeInstallResult::kRefusedPrologue;
    case InstallGate::kUnestablished:
      return ConeInstallResult::kRefusedUnestablished;
    case InstallGate::kPass:
      break;
  }
  if (!callees()) return ConeInstallResult::kRefusedCallee;
  if (!stacking()) return ConeInstallResult::kRefusedStackingSwitch;
  adapter(true);
  if (!attach()) {
    adapter(false);
    return ConeInstallResult::kRefusedAttach;
  }
  return ConeInstallResult::kInstalled;
}

}  // namespace nevr_combat::binding_update_active_heal_bubble

namespace nevr_combat::binding_update_active_heal_bubble_install {

// The install seam: resolve the body at the image base + the pinned VA, read its 16 live bytes, ask the gate, and (when it passes)
// attach the detour and turn the component-virtual adapter on. Returns false, with nothing written, while the gate refuses.
bool InstallUpdateActiveHealBubble(std::uintptr_t imageBase);

}  // namespace nevr_combat::binding_update_active_heal_bubble_install
