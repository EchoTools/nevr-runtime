#pragma once

// The podium terminal's RULES page 2 (LOADOUTS): the page state, the page gate and the row plan, with no Windows include
// (#2242, H-POD-a; brief 13 item 2, S1). The logic half of runtime/combat/podium_pages.h, which is the thin Windows binding
// (the detours, the stock-body slots and the registration with the script hook table). Host-testable: the test in
// src/combat/podium_pages/tests/ builds with the host compiler. Ported from he_is_the_cat's fix_rules_pages.py, read as text
// at 82ad7ba (never run); the stock bytes are his recorded bytes (KNOWN-WRONG #2760, PLAN-v7 section 16 debt), checked at
// run time by the script hook table, and their proof against the shipped echovr.exe is the owner's live run.

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>

#include "runtime/combat/rules_state.h"

namespace nevr_combat::podium_pages {

inline constexpr std::uint64_t kScript = 0xd4653fc2065e8184ULL;  // the podium terminal, d4653fc2065e8184.dll

// The stock RVAs and the bytes each row is written against (fix_rules_pages.py, quoted at each row in podium_pages.h). A row whose bytes
// differ refuses the whole script.
inline constexpr std::uint32_t kRestartRva = 0x1A1C0;
inline constexpr std::uint32_t kMenu1Rva = 0x209C0;
inline constexpr std::uint32_t kRulesCheckRva = 0x11310;
inline constexpr std::uint32_t kEnableCheckRva = 0x23810;
inline constexpr std::uint32_t kMatchCheckRva = 0x209E0;
inline constexpr std::uint32_t kAlignCheckRva = 0x35720;

inline constexpr std::uint8_t kRestartBytes[] = {0x48, 0x81, 0xec, 0xa8, 0x04, 0x00, 0x00};  // sub rsp, 4A8h
inline constexpr std::uint8_t kMenu1Bytes[] = {0x48, 0x8b, 0x01, 0x48, 0x8b, 0x48, 0x68, 0x33, 0xc0, 0xc7, 0x81,
                                                0xa8, 0x01, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0xc3};  // the whole body:
// mov rax,[rcx]; mov rcx,[rax+68h]; xor eax,eax; mov [rcx+1A8h],1; ret (fix_rules_pages.py MENU1_BODY, :107)
inline constexpr std::uint8_t kRulesCheckBytes[] = {0x48, 0x83, 0xec, 0x58, 0x33, 0xd2};  // sub rsp, 58h; xor edx, edx
inline constexpr std::uint8_t kEnableCheckBytes[] = {0x48, 0x83, 0xec, 0x28, 0xe8};       // sub rsp, 28h; call cond
inline constexpr std::uint8_t kMatchCheckBytes[] = {0x48, 0x83, 0xec, 0x58, 0x33, 0xd2};  // sub rsp, 58h; xor edx, edx
inline constexpr std::uint8_t kAlignCheckBytes[] = {0x40, 0x53, 0x48, 0x81, 0xec, 0x70, 0x06};  // push rbx; sub rsp, 670h

// The script's MenuPage: the node context's first quadword is the node pointer, the node's data pointer is at [node + 68h],
// and the int MenuPage is at data + 1A8h (menu_check, fix_rules_pages.py). The stock MENU1 body, in that file, loads
// rcx = data and stores MenuPage there, so the reader and the writer name the same field, data + 1A8h.
inline constexpr std::uint32_t kDataPointer = 0x68;
inline constexpr std::uint32_t kMenuPage = 0x1A8;
inline constexpr std::int32_t kMenuPageRules = 1;  // MenuPage 1 is the rules page

// The thread's next-node slot ([context + 10h] = the next node, then the node returns 0).
inline constexpr std::uint32_t kNodeNext = 0x10;

// The next nodes NEXT writes: HideMenuSettingsLabels' exit (page 2) and ShowMenuSettingsLabels' exit (page 1).
inline constexpr std::uint64_t kHideFrom = 0xF8953074ULL;
inline constexpr std::uint64_t kShowFrom = 0x9A09FD90ULL;

// The value the enable checks return while MenuPage is 1 (fix_rules_pages.py EXEC_TRUE: a node id of the script's graph).
inline constexpr std::uint64_t kExecTrue = 0x56CCD1BD99A59D3BULL;
// The alignment check returns 1 (his `mov al, 1; ret`).
inline constexpr std::uint64_t kAlignResult = 1;

// The page values (the page byte, the press flag). 0 is page 1; 1 is page 2.
inline constexpr std::uint8_t kPageOne = 0;
inline constexpr std::uint8_t kPageTwo = 1;
inline constexpr std::uint8_t kPressBack = 1;
inline constexpr std::uint8_t kPressRules = 2;

/// The page state this module keeps: the page (0 page 1, 1 page 2) and the press flag last set by RULES or BACK. Process
/// state, not the game's: nothing outside this module reads it (a later piece's press chain reads the press flag).
struct PageState {
  std::uint8_t page = kPageOne;
  std::uint8_t press = 0;
};

/// The MenuPage of the script's node context `ctx`: the int at ((*ctx) + kDataPointer) + kMenuPage, read as fix_rules_pages.py's
/// menu_check reads it. A null pointer on the way reads as 0 (not the rules page), so the stock body runs.
inline std::int32_t MenuPageOf(const void* ctx) {
  if (ctx == nullptr) return 0;
  std::uint64_t node = 0;  // [ctx] is the script's node pointer
  std::memcpy(&node, ctx, sizeof node);
  if (node == 0) return 0;
  std::uint64_t data = 0;  // [node + kDataPointer] is the script's data
  std::memcpy(&data, reinterpret_cast<const std::uint8_t*>(static_cast<std::uintptr_t>(node)) + kDataPointer, sizeof data);
  if (data == 0) return 0;
  std::int32_t menuPage = 0;
  std::memcpy(&menuPage, reinterpret_cast<const std::uint8_t*>(static_cast<std::uintptr_t>(data)) + kMenuPage,
              sizeof menuPage);
  return menuPage;
}

/// Whether an enable check returns EXEC_TRUE: the script's MenuPage is the rules page.
inline bool EnableShowsTrue(std::int32_t menuPage) { return menuPage == kMenuPageRules; }

/// Whether NEXT is ours: only on the rules page; off it the stock body runs.
inline bool RestartIsOurs(std::int32_t menuPage) { return menuPage == kMenuPageRules; }

/// Whether a RULES-button press is BACK: only when MenuPage is the rules page; off it the press is RULES.
inline bool RulesPressIsBack(std::int32_t menuPage) { return menuPage == kMenuPageRules; }

/// RESTART on the rules page (MenuPage is 1): NEXT. A payload map keeps the page and only hides the labels; otherwise the
/// page flips, and the labels are hidden on page 2 and shown on page 1. Returns the next node the thread takes.
inline std::uint64_t RestartNext(PageState& state, std::uint8_t payloadMap) {
  if (payloadMap != 0) return kHideFrom;  // a payload map has one page: NEXT keeps it and only hides the labels
  state.page = (state.page == kPageOne) ? kPageTwo : kPageOne;
  return state.page == kPageTwo ? kHideFrom : kShowFrom;
}

/// The node that sets MenuPage = 1 has run: the page starts on page 1, or on page 2 for a payload map (the payload byte).
inline void MenuOneStarts(PageState& state, std::uint8_t payloadMap) {
  state.page = payloadMap != 0 ? kPageTwo : kPageOne;
}

/// RULES or BACK was pressed (RulesButtonPressed's check). BACK (`backNow`: MenuPage was 1) goes to page 1 with the press
/// flag BACK; RULES starts the page the payload map gives, with the flag RULES.
inline void RulesPress(PageState& state, bool backNow, std::uint8_t payloadMap) {
  if (backNow) {
    state.page = kPageOne;
    state.press = kPressBack;
    return;
  }
  state.page = payloadMap != 0 ? kPageTwo : kPageOne;
  state.press = kPressRules;
}

// The TEAM READY press (the seventh row, TEAM_READY_NODE 0x1D5E0, fix_rules_pages.py, its TEAM READY row). The game's mailbox bytes it reads and
// writes: PAUSE in effect (0 running, 1 paused, 2 resuming), the match live, the
// ask's count (the server reads a change of it) and the ask itself (bit 0 the value; kWantPause marks a PAUSE ask, veilnet.cpp's WANT_PAUSE).
// The offsets are the mailbox's one definition (runtime/combat/rules_state.h), which VeilNet reads too: one copy, no tie to keep.
inline constexpr std::uint32_t kPausedShown = rules::kPausedShown;
inline constexpr std::uint32_t kMatchLive = rules::kMatchLive;
inline constexpr std::uint32_t kAskCount = rules::kClassicRequests;
inline constexpr std::uint32_t kAskValue = rules::kClassicWant;
inline constexpr std::uint8_t kWantPause = static_cast<std::uint8_t>(rules::kWantPause);
inline constexpr std::uint32_t kTeamReadyRva = 0x1D5E0;
inline constexpr std::uint8_t kTeamReadyBytes[] = {0x48, 0x83, 0xec, 0x58, 0x33, 0xd2};  // sub rsp, 58h; xor edx, edx
// The value the TEAM READY node ends its thread with (Cat's TEAM_READY_END_FROM, fix_rules_pages.py), stored at the context's next slot.
inline constexpr std::uint64_t kTeamReadyEndFrom = 0x3D138079ULL;

/// The TEAM READY press while the match is live: the ask is PAUSE on when the game is not paused, PAUSE off when it is, with the value
/// bit (paused ^ 1) & 1, and the count moves once so the server reads the ask. Returns the value the node ends its thread with; the
/// binding stores it at the context's next slot and returns 0. nullopt when the match is not live (or there is no mailbox): the stock
/// TeamReady body runs. The server decides; the button's text follows its answer (VeilNet).
inline std::optional<std::uint64_t> TeamReadyPress(volatile std::uint8_t* mailbox) {
  if (mailbox == nullptr || mailbox[kMatchLive] == 0) return std::nullopt;
  const std::uint8_t value = static_cast<std::uint8_t>((mailbox[kPausedShown] ^ 1) & 1);
  mailbox[kAskValue] = static_cast<std::uint8_t>(value | kWantPause);
  mailbox[kAskCount] = static_cast<std::uint8_t>(mailbox[kAskCount] + 1);
  return kTeamReadyEndFrom;
}

inline constexpr std::size_t kRowCount = 7;

/// One row of the plan, without its detour: where it hooks, the bytes it is written against and its name. The binding pairs
/// each with its detour in this order (RESTART, MENU1, RULES, ENABLE, MATCH, ALIGN, TEAM READY).
struct RowSpec {
  std::uint32_t rva;
  const std::uint8_t* bytes;
  std::size_t size;
  const char* name;
};

inline constexpr RowSpec kRowSpecs[kRowCount] = {
    {kRestartRva, kRestartBytes, sizeof kRestartBytes, "podium RESTART: NEXT on the rules page"},
    {kMenu1Rva, kMenu1Bytes, sizeof kMenu1Bytes, "podium MENU1: the rules page starts on page 1 or 2"},
    {kRulesCheckRva, kRulesCheckBytes, sizeof kRulesCheckBytes, "podium RULES/BACK: the page and the press flag"},
    {kEnableCheckRva, kEnableCheckBytes, sizeof kEnableCheckBytes, "podium start enable check 1: true on the rules page"},
    {kMatchCheckRva, kMatchCheckBytes, sizeof kMatchCheckBytes, "podium start enable check 2: true on the rules page"},
    {kAlignCheckRva, kAlignCheckBytes, sizeof kAlignCheckBytes, "podium alignment check: 1 (the layout pass runs)"},
    {kTeamReadyRva, kTeamReadyBytes, sizeof kTeamReadyBytes, "podium TEAM READY: a press while live asks PAUSE"},
};

}  // namespace nevr_combat::podium_pages
