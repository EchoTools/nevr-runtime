// PC binding of the podium terminal's seven plan rows (podium_pages_rules.h, #2242 H-POD-a): the RULES page 2 rows (RESTART, MENU1, RULES,
// ENABLE, MATCH, ALIGN) and the TEAM READY press. The detours, the stock slots and the Rows() plan are those of the old registration
// (src/runtime/combat/podium_pages.cpp), copied here: this file is the second copy of the seven rows, and nothing calls it. The old
// registration still installs them until step B.
//
// Debt (ADR 0051 rule 5; the same debt is in the commit's Decisions):
//   Debt: the old registration and this binding both hold the seven plan rows until step B removes the old one. The six TEAM READY grey
//     rows are not here: a second definition of the extern "C" follow_node_chain and of the pause_allowed byte would collide with the old
//     file's at link time (team_ready_grey.cpp is included by its includer, which defines both).
//   Rule departed from: ADR 0050 section 10 (the rows of a body have one installing copy).
//   Why: the seam is inert, so step B's cutover is one reviewable swap of the old registration for this binding.
//   Owner: nevr-runtime-one.
//   What ends it: step B (the cutover that removes the old seven rows and installs this binding and the six grey rows).
//
// Register (the mailbox pointer and the install) is not here: it needs GetModuleHandleW, and the cutover seam wires it.
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>

#include "combat/podium_pages/podium_pages_rules.h"
#include "core/logging.h"
#include "runtime/combat/rules_state.h"
#include "runtime/hook/script_hook_calls.h"
#include "runtime/hook/script_hooks.h"

namespace binding_podium_pages {

namespace pp = nevr_combat::podium_pages;
namespace rules = nevr_combat::rules;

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

volatile std::uint8_t* g_mailbox = nullptr;  // echovr.exe's mailbox; set by the cutover seam (null here)
pp::PageState g_page;                        // the terminal's page state, read and written on the game loop thread only

std::uint8_t PayloadMap() { return g_mailbox != nullptr ? g_mailbox[rules::kPayloadMap] : 0; }

// NEXT on the rules page: the thread takes the next node the page's state gives, and the node returns 0. Off the rules page the stock
// body runs.
std::uint64_t RestartHook(void* ctx) {
  NEVR_SCRIPT_HOOK_CALL("podium RESTART");
  if (!pp::RestartIsOurs(pp::MenuPageOf(ctx))) return g_restart(ctx);
  const std::uint64_t next = pp::RestartNext(g_page, PayloadMap());
  std::memcpy(static_cast<std::uint8_t*>(ctx) + pp::kNodeNext, &next, sizeof next);
  return 0;
}

// The node that starts the rules page: the stock body sets MenuPage = 1 (and returns 0), then the page starts where the payload map says.
std::uint64_t Menu1Hook(void* ctx) {
  NEVR_SCRIPT_HOOK_CALL("podium MENU1");
  const std::uint64_t returned = g_menu1(ctx);
  pp::MenuOneStarts(g_page, PayloadMap());
  return returned;
}

// RULES and BACK: the page and the press flag are set, then the stock body runs with the press as it was.
std::uint64_t RulesHook(void* ctx) {
  NEVR_SCRIPT_HOOK_CALL("podium RULES");
  pp::RulesPress(g_page, pp::RulesPressIsBack(pp::MenuPageOf(ctx)), PayloadMap());
  return g_rules(ctx);
}

// The start button's enable checks: EXEC_TRUE on the rules page, the stock check otherwise.
std::uint64_t EnableHook(void* ctx) {
  NEVR_SCRIPT_HOOK_CALL("podium enable check");
  if (pp::EnableShowsTrue(pp::MenuPageOf(ctx))) return pp::kExecTrue;
  return g_enable(ctx);
}

std::uint64_t MatchHook(void* ctx) {
  NEVR_SCRIPT_HOOK_CALL("podium match check");
  if (pp::EnableShowsTrue(pp::MenuPageOf(ctx))) return pp::kExecTrue;
  return g_match(ctx);
}

// The podium's alignment check returns 1 (his `mov al, 1; ret`): the layout pass runs. Its stock body is not called.
std::uint64_t AlignHook(void* /*ctx*/) {
  NEVR_SCRIPT_HOOK_CALL("podium alignment check");
  return pp::kAlignResult;
}

// TEAM READY while the match is live asks PAUSE of the server, and the node ends its thread with the value TeamReadyPress gives. Not live:
// the stock TeamReady body runs.
std::uint64_t TeamReadyHook(void* ctx) {
  NEVR_SCRIPT_HOOK_CALL("podium TEAM READY");
  const std::optional<std::uint64_t> end = pp::TeamReadyPress(g_mailbox);
  if (!end) return g_teamReady(ctx);
  std::memcpy(static_cast<std::uint8_t*>(ctx) + pp::kNodeNext, &*end, sizeof *end);
  // One Info line per press taken (ADR 0038: a user event, not a frame). The ask is read back from the mailbox the press wrote.
  Log(EchoVR::LogLevel::Info,
      "[NEVR.COMBAT] podium TEAM READY pressed while live: PAUSE %s asked count=%u script=%016llx (the server decides; the "
      "button text follows its answer)",
      (g_mailbox[pp::kAskValue] & 1) != 0 ? "on" : "off", static_cast<unsigned>(g_mailbox[pp::kAskCount]),
      static_cast<unsigned long long>(pp::kScript));
  return 0;
}

}  // namespace

// The seven plan rows, in the plan's order, each with its detour and its stock slot. Pure: it installs nothing.
void Rows(nevr_script_hooks::Hook (&out)[pp::kRowCount]) {
  void* const detours[pp::kRowCount] = {reinterpret_cast<void*>(&RestartHook), reinterpret_cast<void*>(&Menu1Hook),
                                        reinterpret_cast<void*>(&RulesHook),   reinterpret_cast<void*>(&EnableHook),
                                        reinterpret_cast<void*>(&MatchHook),   reinterpret_cast<void*>(&AlignHook),
                                        reinterpret_cast<void*>(&TeamReadyHook)};
  void** const stocks[pp::kRowCount] = {reinterpret_cast<void**>(&g_restart), reinterpret_cast<void**>(&g_menu1),
                                        reinterpret_cast<void**>(&g_rules),   reinterpret_cast<void**>(&g_enable),
                                        reinterpret_cast<void**>(&g_match),   &g_alignStock,
                                        reinterpret_cast<void**>(&g_teamReady)};
  for (std::size_t i = 0; i < pp::kRowCount; ++i) {
    const pp::RowSpec& spec = pp::kRowSpecs[i];
    out[i] = {pp::kScript, spec.rva, spec.bytes, spec.size, detours[i], stocks[i], spec.name};
  }
}

}  // namespace binding_podium_pages
