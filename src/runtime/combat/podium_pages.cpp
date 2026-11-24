// #2242 (H-POD-a): the podium terminal's rules page 2, its page state and its start-button gate. See podium_pages.h for the seven
// rows, what each does, why they are hooks and not Cat's caves, and the debt note.

#include "runtime/combat/podium_pages.h"

#include <winsock2.h>
#include <windows.h>

#include <atomic>
#include <cstring>

#include "core/logging.h"
#include "runtime/combat/rules_state.h"
#include "runtime/hook/script_hook_calls.h"
#include "runtime/hook/script_hooks.h"

namespace nevr_combat::podium_pages {
namespace {

using NodeFn = std::uint64_t (*)(void* ctx);

// The stock bodies, set by the script hook table when each row installs (the trampolines). Null until then.
NodeFn g_restart = nullptr;
NodeFn g_menu1 = nullptr;
NodeFn g_rules = nullptr;
NodeFn g_enable = nullptr;
NodeFn g_match = nullptr;
NodeFn g_teamReady = nullptr;
void* g_alignStock = nullptr;  // the alignment row never calls its stock body; the table still wants a slot for it

volatile std::uint8_t* g_mailbox = nullptr;  // echovr.exe's mailbox (rules::kMailboxRva), set at Register; the press writes its ask
std::atomic_bool g_registered{false};
PageState g_page;  // the terminal's page state. Written and read on the game loop thread only (every row runs there).

std::uint8_t PayloadMap() { return g_mailbox != nullptr ? g_mailbox[rules::kPayloadMap] : 0; }

// --- the detours -------------------------------------------------------------------------------------------------------

// NEXT on the rules page: the thread takes the next node the page's state gives, and the node returns 0 (the stock body's
// own pin: it ends here, as its cave did). Off the rules page the stock body runs.
std::uint64_t RestartHook(void* ctx) {
  NEVR_SCRIPT_HOOK_CALL("podium RESTART");
  if (!RestartIsOurs(MenuPageOf(ctx))) return g_restart(ctx);
  const std::uint64_t next = RestartNext(g_page, PayloadMap());
  std::memcpy(static_cast<std::uint8_t*>(ctx) + kNodeNext, &next, sizeof next);
  return 0;
}

// The node that starts the rules page: the stock body sets MenuPage = 1 (and returns 0), then the page starts where the
// payload map says.
std::uint64_t Menu1Hook(void* ctx) {
  NEVR_SCRIPT_HOOK_CALL("podium MENU1");
  const std::uint64_t returned = g_menu1(ctx);
  MenuOneStarts(g_page, PayloadMap());
  return returned;
}

// RULES and BACK: the page and the press flag are set, then the stock body runs with the press as it was.
std::uint64_t RulesHook(void* ctx) {
  NEVR_SCRIPT_HOOK_CALL("podium RULES");
  RulesPress(g_page, RulesPressIsBack(MenuPageOf(ctx)), PayloadMap());
  return g_rules(ctx);
}

// The start button's enable checks: EXEC_TRUE on the rules page, the stock check otherwise.
std::uint64_t EnableHook(void* ctx) {
  NEVR_SCRIPT_HOOK_CALL("podium enable check");
  if (EnableShowsTrue(MenuPageOf(ctx))) return kExecTrue;
  return g_enable(ctx);
}

std::uint64_t MatchHook(void* ctx) {
  NEVR_SCRIPT_HOOK_CALL("podium match check");
  if (EnableShowsTrue(MenuPageOf(ctx))) return kExecTrue;
  return g_match(ctx);
}

// The podium's alignment check returns 1 (his `mov al, 1; ret`): the layout pass runs. Its stock body is not called.
std::uint64_t AlignHook(void* /*ctx*/) {
  NEVR_SCRIPT_HOOK_CALL("podium alignment check");
  return kAlignResult;
}

// TEAM READY while the match is live asks PAUSE of the server, and the node ends its thread with the value TeamReadyPress gives
// (the binding stores it at the context's next slot and returns 0, as NEXT does). Not live: the stock TeamReady body runs.
std::uint64_t TeamReadyHook(void* ctx) {
  NEVR_SCRIPT_HOOK_CALL("podium TEAM READY");
  const std::optional<std::uint64_t> end = TeamReadyPress(g_mailbox);
  if (!end) return g_teamReady(ctx);
  std::memcpy(static_cast<std::uint8_t*>(ctx) + kNodeNext, &*end, sizeof *end);
  // One Info line per press taken (ADR 0038: a user event, not a frame). The ask is read back from the mailbox the press wrote.
  Log(EchoVR::LogLevel::Info,
      "[NEVR.COMBAT] podium TEAM READY pressed while live: PAUSE %s asked count=%u script=%016llx (the server decides; the "
      "button text follows its answer)",
      (g_mailbox[kAskValue] & 1) != 0 ? "on" : "off", static_cast<unsigned>(g_mailbox[kAskCount]),
      static_cast<unsigned long long>(kScript));
  return 0;
}

}  // namespace

void Rows(nevr_script_hooks::Hook (&out)[kRowCount]) {
  void* const detours[kRowCount] = {reinterpret_cast<void*>(&RestartHook), reinterpret_cast<void*>(&Menu1Hook),
                                    reinterpret_cast<void*>(&RulesHook),   reinterpret_cast<void*>(&EnableHook),
                                    reinterpret_cast<void*>(&MatchHook),   reinterpret_cast<void*>(&AlignHook),
                                    reinterpret_cast<void*>(&TeamReadyHook)};
  void** const stocks[kRowCount] = {reinterpret_cast<void**>(&g_restart), reinterpret_cast<void**>(&g_menu1),
                                    reinterpret_cast<void**>(&g_rules),   reinterpret_cast<void**>(&g_enable),
                                    reinterpret_cast<void**>(&g_match),   &g_alignStock,
                                    reinterpret_cast<void**>(&g_teamReady)};
  for (std::size_t i = 0; i < kRowCount; ++i) {
    const RowSpec& spec = kRowSpecs[i];
    out[i] = {kScript, spec.rva, spec.bytes, spec.size, detours[i], stocks[i], spec.name};
  }
}

void Register() {
  auto* exe = reinterpret_cast<std::uint8_t*>(GetModuleHandleW(nullptr));
  if (exe == nullptr || g_registered.exchange(true)) return;
  g_mailbox = exe + rules::kMailboxRva;
  nevr_script_hooks::Hook rows[kRowCount];
  Rows(rows);
  nevr_script_hooks::Register(rows, kRowCount);
  Log(EchoVR::LogLevel::Info,
      "[NEVR.COMBAT] podium pages fix registered script=%016llx hooks=%zu (NEXT pages the rules page, RULES/BACK set its "
      "page, the start button is enabled on the rules page, TEAM READY asks PAUSE while the match is live; installed when the "
      "terminal loads; NAMED DEBT, PLAN-v7 section 16)",
      static_cast<unsigned long long>(kScript), kRowCount);
}

#ifdef NEVR_TEST_HOOKS
void ResetForTest() {
  g_page = PageState{};
  g_mailbox = nullptr;
  g_registered.store(false);
}

void SetMailboxForTest(volatile std::uint8_t* mailbox) { g_mailbox = mailbox; }
#endif

}  // namespace nevr_combat::podium_pages
