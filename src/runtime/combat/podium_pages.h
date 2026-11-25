#pragma once

// KNOWN-WRONG #2760: NOT DONE (H-POD-a, PLAN-v7 8.2 a). The seven rows' stock bytes are Cat's recorded bytes
// (fix_rules_pages.py). A ReVault disassembly reading of the terminal script gives the same six RVAs and byte pins, and the
// TEAM READY pin 48 83 ec 58 33 d2 at 0x1D5E0, which supports them; it does not replace the check against the shipped
// echovr.exe: PLAN-v7 section 16 debt, to be reconstructed through nevr-giveyouup after the release. NOT shown by this
// change: that the shipped echovr.exe's terminal matches these bytes (no game run here); the stock path of the enable and
// match checks on a page other than 1 (the Wine fake image runs the stock MenuPage body, the RULES tail and the TEAM READY
// tail, and only those paths); the call rate of ENABLE and MATCH (ADR 0038 measurement not taken). combat.cpp
// calls Register() when VeilNet's match control starts, beside the other fixes that read the RULES mailbox. Rows() is the
// pure plan.
//
// The podium terminal's RULES page 2 (LOADOUTS), the page state and the start-button gate (#2242, H-POD-a). Ported from
// he_is_the_cat's fix_rules_pages.py, read as text at 82ad7ba (never run). The terminal script d4653fc2065e8184 is the one
// the RULES button already hooks (runtime/combat/rules_button.h); this module hooks seven other functions of the same script,
// each through the script hook table (runtime/hook/script_hooks.h), which checks each row's prologue before it installs
// anything, so a script whose bytes differ runs stock with a Rule 6 Warning per row.
//
// The seven rows (his site, his form, ours):
//   RESTART  0x1A1C0 RestartButtonPressed    (fix_rules_pages.py) E: on page 1 of the rules page, NEXT flips
//            the page and sets the thread's next node (page 2 hides the labels, page 1 shows them; a payload map keeps the
//            page and only hides). Otherwise the stock body.
//   MENU1    0x209C0 the node that sets MenuPage = 1 (fix_rules_pages.py) E: the stock body (it sets MenuPage), then the page
//            starts at the payload map's value. Returns 0 as the stock body does.
//   RULES    0x11310 RulesButtonPressed's MenuPage check (fix_rules_pages.py) E: sets the page and the press flag (BACK on page 1,
//            RULES otherwise), then the stock body.
//   ENABLE   0x23810 start_button enable check 1 (fix_rules_pages.py) E: EXEC_TRUE while MenuPage is 1, else the stock body.
//   MATCH    0x209E0 start_button enable check 2 (fix_rules_pages.py) E: the same.
//   ALIGN    0x35720 the podium's alignment check (fix_rules_pages.py) N: returns 1 without the stock body (his `mov al,1; ret`).
//   TEAM READY 0x1D5E0 the TEAM READY press (fix_rules_pages.py, brief 13 S2): while the match is live it writes the PAUSE
//            ask (TeamReadyPress, podium_pages_rules.h) and ends the node's thread; otherwise the stock body. Seventh row.
//
// Why hooks and not Cat's `jmp rel32` into a new `.rules` section: each of his cave sites needs new executable memory,
// which this tree has no pattern for. A script hook row is the tree's own pattern (MinHook trampolines, prologue checked),
// so the seven sites are rows and none is a cave. ALIGN_CHECK is a row, not his three-byte write: the row returns the same 1
// and needs no patch-row kind in the table.
//
// The page and the press flag are this module's own state (PageState below), not bytes of the game's mailbox: his caves
// keep them at mailbox +10h and +17h, and no reader on main owns those bytes, so they are podium_pages' own (PLAN-v7 8.2).
// The payload map (mailbox +30h, rules::kPayloadMap) is read from the mailbox.
//
// ADR 0038 (frequency): RESTART, MENU1, RULES and TEAM READY run per event (a press, a menu transition). ALIGN runs from the podium's
// layout update. ENABLE and MATCH run when the terminal evaluates its start button; that call rate is NOT MEASURED (no live
// run here). Their cost on a page other than 1 is the stock call through the trampoline plus one pointer load and one
// compare. Decision for this piece: a hook, the form the tree uses; a measurement (ADR 0038 rule 2) decides it later.
//
// Registration: Rows() is pure; Register() hands the rows to the script hook table and logs once with its consequence. It is
// called from combat.cpp when match control starts. The TEAM READY row writes one Info line per press taken while the match is
// live; the other six rows log nothing per event.

#include <cstddef>
#include <cstdint>

#include "combat/podium_pages/podium_pages_rules.h"
#include "runtime/hook/script_hooks.h"

namespace nevr_combat::podium_pages {

// The logic (the page state, the page gate, the constants and the row plan kRowSpecs) is combat/podium_pages/podium_pages_rules.h,
// which has no Windows include and is tested on the host. This header and podium_pages.cpp are the Windows binding.

/// The registration plan: the seven rows, in the order Register hands them to the script hook table. Pure: it names the
/// detours and the bytes, and installs nothing.
void Rows(nevr_script_hooks::Hook (&out)[kRowCount]);

/// Registers the seven rows and the six TEAM READY grey rows with the script hook table. Once. Called from combat.cpp when match control
/// starts.
//
// TEAM READY grey (S3, #2242, brief 13, the owner's ruling on mechanism A): the six Cat sites of the script's TEAM READY
// (0x25510, 0x11F20, 0x149E0, 0x193F0, 0x1B1A0, 0x1F520) are one handler template; the read that shows it is not recorded in this tree.
// Six rows replace them with one detour (podium_pages.cpp GreyNodeHook) whose body is combat/podium_pages/team_ready_grey.cpp: the
// same node run as the original, with the PAUSE choice that Cat's cave makes at the store. They are full replacements, so the
// stock function is never called. Their pins are the first 105 bytes the six functions share, through the DisableButton store.
void Register();

#ifdef NEVR_TEST_HOOKS
/// Forgets the page state and the registration. Tests only.
void ResetForTest();
/// Points the detours at a mailbox buffer (tests only: Register points them at echovr.exe's mailbox).
void SetMailboxForTest(volatile std::uint8_t* mailbox);
#endif

}  // namespace nevr_combat::podium_pages
