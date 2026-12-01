#pragma once

// The UMBRAL VEIL wall (#2242, H-WALL-a and H-WALL-b): the barrier wall script (ac4e9374a146d3a4, symcache name
// mp_combat_ability_barrier_actor) that takes a veil token and becomes the veil, and in point builds takes a point token
// and goes off as POINT, a stun field. Ported from he_is_the_cat's veil_fx.py (read as text at 82ad7ba; never run). The
// stock wall's show and physics nodes ask VeilNet's token blocks whether this wall is the veil or POINT; this file holds the
// decisions, POINT's state, the mute rule, the FX queue writer and the renew rule as pure C++, and the byte sites Cat's tool
// writes in place.
//
// INSTALLED (bindings/wall_script.cpp and bindings/wall_script_nodes.cpp, registered from combat.cpp's veil group before the
// game loads this script):
//   0x5CC0  global data length: the checked patch `mov eax,158h; ret` -> `mov eax,160h; ret` (GlobalLenSite), which reserves
//           the eight bytes the decision cell and POINT's state need. Expected bytes are the file's, b8 58 01 00 00 c3 at RVA
//           0x5CC0 of ac4e9374a146d3a4.dll (sha256 8b979664138be815a0c0b28ce8d2f9474745fb9d212b194f58c592109bc2dd2b, file
//           offset 0x50C0). Installed after the two entry rows, so a refused entry row leaves the length unpatched.
//   0x6D30  ShowModel node entry, `40 53 48 83 ec 50` -> a detour row to ShowModelNodeEvaluate (wall_script_nodes.h).
//   0x7190  EnablePhysics node entry, `4c 8b dc 53 48 83 ec 50` -> a detour row to EnableComponentNodeEvaluate.
// Both entries are ordinary detour rows of the script hook table (the shape bindings/barrier_copies.cpp uses): the table
// checks the bytes at load and installs the row, and the hook manager's trampoline holds the stock entry. The bodies are the
// stock functions written in C++ (wall_script_nodes.h): the show node's defaults, D1/D2 and its three pin reads; the physics
// node's actor chain, D1/D2 and its five pin reads. The entries are rewritten at load and put back when the script is
// freed; no other byte of the script is written.
//
// DEBT (ADR 0051 rule 5), five fields each. Nothing here stops the install; a disagreement is written down and owned.
//   1. debt — no checker has compared the bodies with FUN_180006D30 and FUN_180007190 on the same inputs (B008 7ab, J608/J610). rule departed —
//      ADR 0050 section 10's proven-body rule. why — the stock listing is mnemonic-only for 0x6D30's leading REX byte, and the
//      bodies' calls go through .data slots and pin ids read from the file, not from a run. owner — nr-one (F-BARRIER-WALL).
//      ends — a body-vs-stock comparison on the same inputs, or a live run in which a wall shows and collides as a barrier.
//   2. debt — the two mid-function decision stores are not written by this module: 0x6D78 (`mov byte [rsp+48h],1`, the show
//      node's show byte) and 0x71E9 (`mov byte [rsp+48h],1`, the physics node's enable byte). rule departed — the wall's
//      decision (Decide) was to be applied there. why — the stores sit inside the bodies our entry rows replace, after the
//      pin reads, and the install rewrites the entry only. owner — nr-one (F-BARRIER-WALL). ends — a body that writes the
//      decided byte after its pin reads, with a test that pins it.
//   3. debt — POINT's path is outside this install: no point token is taken and no wall goes off as POINT in this build (POINT's
//      state, its FX queue writer, the mute rule, the three-argument DecideWithPoint and the adopt window are written and
//      host-tested but no site calls them). rule departed — H-WALL-b's acceptance. why — its sites are engine calls and
//      transplanted script classes the entry rows do not reach. owner — nr-one (F-BARRIER-WALL). ends — a POINT entry whose
//      sites are reconstructed and installed.
//   4. debt — the slot and pin-id addresses the entry thunks read (wall_script_nodes.h) are unconfirmed against the stock
//      listing. rule departed — citation-by-address. why — the VAs come from the file's .data as Cat's tool names them and no
//      stock byte names the pin ids. owner — nr-one (F-BARRIER-WALL). ends — a listing or run that reads each slot.
//   5. debt — no measurement of either entry's call rate (ADR 0038 decision 4). rule departed — a measured rate for a hook
//      whose rate is not plainly per event. why — no mingw-measure run has been made; both detours carry the counter
//      (NEVR_SCRIPT_HOOK_CALL), so one run reports them. owner — nr-one (F-BARRIER-WALL). ends — a mingw-measure run's
//      `[NEVR.PERF] script_hook calls=<n> frames=<n> row=<name>` lines for the two rows.
//   6. debt — the renew rule is not installed at the entries: wall_script::RenewOnEntry (wall_script.cpp:141) was to run at
//      0x6D30 and 0x7190 before the stock body. rule departed — the site the renew rule was written for. why — the install's
//      detours run the reconstructed bodies, which do not call it. owner — nr-one (F-BARRIER-WALL). ends — a body that calls
//      RenewOnEntry with the wall's cell, or a ruling that drops the renew rule.
//   7. debt — the 0x3DE0 bind rewire is not installed: setup_bindings' call to register_context stays the stock one, and the
//      bind stub's sub-node identity is unconfirmed. rule departed — the bind half of Cat's patch. why — the target's
//      identity is unconfirmed and this install covers entries only. owner — nr-one (F-BARRIER-WALL). ends — a read that
//      identifies the sub-node, then a row that rewires the call.
//
// Sites, with what the stock code shows at each (the PC script ac4e9374a146d3a4, read as data from its llvm-objdump listing
// and its PE bytes). The three rows above are the install; the sites below are the debt entries above, named so a reader can
// find them.
//   0x6D78  ShowModel node, `mov byte [rsp+48h],1` -> call the decision (:141, :196). Stock: CONFIRMED: VA 0x180006D78 is
//           `movb $0x1, 0x48(%rsp)` inside the function at 0x180006D30, and the byte is then passed to an accessor
//           (0x180006DD6) as the show field. The point build's show dispatch (show_dispatch, :625) is at the same site.
//   0x6D30  ShowModel node entry (`40 53 48 83 ec 50`, :785): this install's detour row runs the reconstructed body; the renew
//           stub (:1097) is debt row 6. Stock: CONFIRMED by the file's bytes at RVA 0x6D30.
//   0x7190  EnablePhysics node entry (`4c 8b dc 53 48 83 ec 50`): this install's detour row runs the reconstructed body; the
//           renew stub with RENEW_AFTER_PHYS (:1098) is debt row 6. Stock: CONFIRMED by mnemonic: `movq %rsp, %r11; pushq
//           %rbx; subq $0x50, %rsp` at VA 0x180007190, and by the file's bytes.
//   0x71E9  EnablePhysics's `mov byte [rsp+48h],1` -> call the physics decision (:1101). Stock: CONFIRMED: VA 0x1800071E9 is
//           `movb $0x1, 0x48(%rsp)`; the byte at 0x1800071D1 is `movb $0x0, 0x48(%rsp)`.
//   0x3DE0  setup_bindings' call, `e8 0b da ff ff` (:1095, checked at :937), rewired to a bind stub. Stock: CONFIRMED that the
//           call is there and that its target is 0x1800017F0, which the export names register_context (Cat's name, "Bind", is
//           his; the stock name is register_context). The bind stub binds the wall's own sub-node, whose identity is
//           unconfirmed; the rewire is debt row 7.
//   0x27D0  the wall's PLAYSOUNDNODE exec (:145, :614 mute_stub, :1105). Stock: the entry bytes `48 89 5c 24 08` are CONFIRMED
//           (the listing's VA 0x1800027D0 starts `movq %rbx, 0x8(%rsp); pushq %rdi`). The function reads the node's inputs
//           through accessors into node+08h..+68h and tail-jumps to the base Execute stored at 0x180012290. Whether it is the
//           PLAYSOUNDNODE exec is UNCONFIRMED: no sound call is named there, and the node constructor at 0x180002720 writes a
//           class hash (0x38ee950426ea8a62) that this file does not resolve to a name. MutesSound is its decision, and the stub
//           is written only in point builds.
// Cat claims, unconfirmed: the decision rules in this file (TakeToken, Decide, DecideWithPoint, the renew clock, MutesSound),
// the token blocks' layout and the adopt window. They are his design. The stock listing has no code for them, so nothing
// here confirms them against the game.
//
// H-WALL-b's remaining pieces (the point block's wait/fire/sound and charge-up indicator, the four FX stand-ins, the spawn
// stubs and the adopt window) are debt row 3 above: written and host-tested, no site installs them.

// The decision: a wall takes at most one token of each kind. A point build tries a point token first (DecideWithPoint),
// then a veil token (Decide). Taking one needs an unexpired token with a count above 0; the count goes down by one
// (compare-and-swap) and the +10 counter of that token's block goes up. A wall with no token becomes a barrier when it is
// decided for good (the veil block's +14 goes up), and stays undecided when only looked at. The decision is kept per wall in
// the wall's global data (the decision cell at +158h); a pooled wall that starts a new life after RENEW_AFTER without a run
// clears it.
//
// ADR 0038: the two node entries are hooked (detour rows above), and each runs once per node evaluation — per event, not per
// frame by the script's shape. That rate is not measured: both detours carry the measurement counter, and the run that would
// divide its counts by frames is debt row 5. The decision functions run once per wall spawn or per queued effect.
//
// Quest: not applicable in this change (PLAN-v5 decision 3 puts Quest out of the plan; the Quest wall is the sentinel's
// ecfx path, quest/combat/ecfx.cpp, which this module does not touch).

#include <cstddef>
#include <cstdint>

#include "runtime/patch/checked_patch.h"
#include "runtime/patch/ec_rules.h"

namespace nevr_combat::wall_script {

// The script and its byte site (values from the records named in each comment).
inline constexpr std::uint64_t kScript = 0xac4e9374a146d3a4ULL;  // ac4e9374a146d3a4.dll (src/runtime/log/symcache_data.cpp)
inline constexpr std::uint32_t kGlobalLenFnRva = 0x5CC0;         // script_get_global_data_len (veil_fx.py)
inline constexpr std::uint32_t kGlobalLenStock = 0x158;          // the stock global block: `mov eax, 158h` (veil_fx.py)
inline constexpr std::uint32_t kGlobalLenWithDecision = kGlobalLenStock + 8;  // the patch's block (:195)
inline constexpr std::size_t kGlobalLenSize = 6;                              // mov eax, imm32; ret

// The wall's cell: one u32 at +158h, the first of the 8 bytes the patch adds to the global block. Its low byte is the
// Decision of this wall; the upper 24 bits are its renew clock (renew units, kClockMask). Decide and the renew keep the
// byte each does not write. The cell ends at +15Bh: +15Ch is POINT's state (kPointStateOffset), a dword of its own.
inline constexpr std::uint32_t kCellOffset = kGlobalLenStock;
inline constexpr std::uint32_t kCellClockShift = 8;
inline constexpr std::uint32_t kDecisionMask = 0xFF;

// POINT's state: the dword at +15Ch, the last of the 8 bytes the patch adds (veil_fx.py, POINT_STATE = GLOBAL_LEN + 4).
// 0 not started, 1 gone off, anything else the charge-up's start stamp (PointStartStamp). It is cleared by the renew rule
// with the decision (veil_fx.py renew_stub, `mov dword [r8+15Ch], 0`), which this module does not yet install.
inline constexpr std::uint32_t kPointStateOffset = kGlobalLenStock + 4;
static_assert(kPointStateOffset + sizeof(std::uint32_t) == kGlobalLenWithDecision,
              "POINT's state is the last dword of the 8 bytes the patch adds to the global block");
inline constexpr std::uint32_t kPointNotStarted = 0;
inline constexpr std::uint32_t kPointGoneOff = 1;
// The start stamp is the interrupt time's low dword with this bit set, so a stamp is never 0 or 1 (the two states above).
// veil_fx.py uses `| 1`, and a charge-up that started at a time whose low dword was 0 or 1 then read as gone off.
inline constexpr std::uint32_t kPointStampBit = 2;

// The veil token block: the EC page's cell (ec_rules.h kVeilTok, 0x2104CC0). Layout as VeilNet writes it: +00 count (LONG),
// +08 expiry (u64, interrupt time in 100 ns), +10 walls that became the veil, +14 walls that stayed barriers.
inline constexpr std::uint32_t kVeilTokenRva = nevr_ec::kPageRva + nevr_ec::kVeilTok;
static_assert(kVeilTokenRva == 0x2104CC0, "the veil token block is the EC page's kVeilTok");
// POINT's token block: the same layout, with +10 counting the walls that went off as POINT (no +14 is written for it).
inline constexpr std::uint32_t kPointTokenRva = nevr_ec::kPageRva + nevr_ec::kPointTok;
static_assert(kPointTokenRva == 0x2104CE0, "the point token block is the EC page's kPointTok");
inline constexpr std::uint32_t kTokenCount = 0x00;
inline constexpr std::uint32_t kTokenExpiry = 0x08;
inline constexpr std::uint32_t kTokenShown = 0x10;     // +10: walls that became the veil, or went off as POINT
inline constexpr std::uint32_t kTokenBarriers = 0x14;  // +14: walls that stayed barriers (the veil block only)

// The FX queue of a POINT wall (veil_fx.py FX_QUEUE_RVA, FX_DEFER_RVA, :656-658): 6 x { node, word } and the defer flag that
// DroneFix.dll sets on a client. The drain that runs the queue is runtime/patch/ecfx_rules.h (nevr_ecfx::Drain), called by
// runtime/combat/bindings/drone_observers.cpp. POINT's own use counter and its fired counter are in the EC page too (ec_rules.h kPointUse,
// veil_fx.py POINT_FIRED_RVA).
inline constexpr std::uint32_t kFxQueueRva = nevr_ec::kPageRva + 0xDA0;  // 6 x 16 bytes, to 0x2104E00
inline constexpr std::uint32_t kFxDeferRva = nevr_ec::kPageRva + 0xE20;  // dword, set by DroneFix.dll on clients
inline constexpr std::uint32_t kPointFiredRva = nevr_ec::kPageRva + 0xD44;  // POINTs that went off on this machine

// The renew clock: 2^20 x 100 ns units (about 0.105 s), 24 bits, wrapping after about 20 days (veil_fx.py).
inline constexpr std::uint32_t kTimeShift = 20;
inline constexpr std::uint32_t kClockMask = 0xFFFFFF;
inline constexpr std::uint64_t kHundredNsPerSecond = 10'000'000;
inline constexpr std::uint32_t kRenewAfterUnits = static_cast<std::uint32_t>(8 * kHundredNsPerSecond >> kTimeShift);     // 8 s
inline constexpr std::uint32_t kRenewAfterPhysUnits = static_cast<std::uint32_t>(14 * kHundredNsPerSecond >> kTimeShift);  // 14 s

/// The wall's decision: the low byte of its cell. kPoint is veil_fx.py's eax 3 (its DECIDED_POINT is 'P'); this module's
/// encoding is its own, and nothing reads Cat's bytes. A byte that holds no other value reads as undecided.
enum class Decision : std::uint32_t { kUndecided = 0, kVeil = 1, kBarrier = 2, kPoint = 3 };

/// The decision the cell holds.
Decision CellDecision(std::uint32_t cell);
/// The cell with its decision byte set to `decision` and its clock kept.
std::uint32_t WithDecision(std::uint32_t cell, Decision decision);
/// The renew clock the cell holds (renew units, 24 bits).
std::uint32_t CellClock(std::uint32_t cell);

/// What the show node asks: the veil (1), a barrier (0), POINT (3), or no decision yet (2), as the stock contract decide()
/// gave. kPoint is only returned by DecideWithPoint, or for a cell a point build decided.
enum class Verdict { kBarrier, kVeil, kUndecided, kPoint };

/// Takes one token from a token block with the shared layout (the veil's block at kVeilTokenRva, POINT's at kPointTokenRva)
/// when one is held at `now`: the count is above 0 and `now` is before the expiry. A compare-and-swap on the count, then the
/// +10 counter goes up. Returns whether one was taken.
bool TakeToken(std::uint8_t* token, std::uint64_t now);

/// The show node's decision for one wall. `cell` is the wall's cell (see kCellOffset). A decided wall keeps its decision and
/// takes nothing. An undecided one takes a held veil token (kVeil, +10); failing that, when `decideForGood` it becomes a
/// barrier (kBarrier, the veil block's +14); when only looked at it stays undecided (kUndecided).
Verdict Decide(std::uint8_t* token, std::uint32_t& cell, std::uint64_t now, bool decideForGood);

/// A point build's decision (veil_fx.py decide_code with point): an undecided wall takes a held point token first (kPoint, +10
/// of POINT's block); otherwise it is Decide with the veil token. A decided wall keeps its decision and takes nothing.
Verdict DecideWithPoint(std::uint8_t* pointToken, std::uint8_t* veilToken, std::uint32_t& cell, std::uint64_t now,
                        bool decideForGood);

/// A pooled wall's renew check, at a spawn node's entry. The cell's clock is moved to `now` on every call. Returns true when
/// the wall starts a new life (no run for at least `afterUnits`).
bool NewLife(std::uint32_t& cell, std::uint64_t now, std::uint32_t afterUnits);

/// NewLife for a wall: a new life clears the decision (to undecided). An `aborting` node (being torn down) touches neither the
/// clock nor the decision. Returns whether the wall started a new life.
bool RenewOnEntry(std::uint32_t& cell, bool aborting, std::uint64_t now, std::uint32_t afterUnits);

/// The mute rule for a wall's own sound (veil_fx.py, mute_stub): a veil wall's and a point wall's own sounds are done at
/// once, silently; a barrier's and an undecided wall's pass through. The stub's `cmp al,'P'; je` and `cmp al,'S'; jne` bytes silence
/// both decisions, so this is Cat's rule. The plan row ("mute only for a point wall") does not match it. The stub is written only
/// in point builds.
bool MutesSound(Decision decision);

/// POINT's start stamp for a charge-up that starts at `now` (interrupt time): its low dword with kPointStampBit set.
std::uint32_t PointStartStamp(std::uint64_t now);
/// Whether POINT is charging up, given its state dword: not started (0) and gone off (1) are the two states that are not.
bool PointIsCharging(std::uint32_t state);
/// The units (100 ns) since POINT's charge-up started, as point_block computes them: unsigned, in 32 bits.
std::uint32_t PointElapsed(std::uint32_t state, std::uint64_t now);
/// Whether the charge-up is over: its elapsed time is at least `delay` (100 ns).
bool PointChargeDone(std::uint32_t state, std::uint64_t now, std::uint32_t delay);

/// The result of writing one queued effect (EnqueueWallFx).
enum class EnqueueResult { kQueued, kFull, kNoNode, kNoEntry, kMisaligned, kBadKind };

/// Queues one effect for the drain (nevr_ecfx::Drain): claims a free slot of the 6 { node, word } queue at `queue` (a slot
/// is free when its node is 0) and writes word = entry | kind. Refused, and nothing written, when ctx is 0 (the slot would
/// read as free), entry is 0, entry is not 16-aligned (the drain takes the kind from the low bits, so an unaligned entry
/// would run as another kind), or kind is not one of the four kinds. The caller checks the defer flag first.
EnqueueResult EnqueueWallFx(std::uint64_t* queue, std::uint64_t ctx, std::uint64_t entry, int kind);

/// The 6-byte check-and-patch of the global data length (0x5CC0): Cat's `mov eax,158h; ret` to `mov eax,160h; ret`; the stock
/// bytes are the file's at RVA 0x5CC0, `b8 58 01 00 00 c3` (see the Sites note above).
nevr_checked_patch::Site GlobalLenSite();

/// What one checked application of the length patch found and did. `found` is the six bytes the site held BEFORE any write
/// (on a success Apply writes over them, so the record must not read the site afterwards); `writeError` is the writer's Win32
/// error (WriteErrorFn; 0 when no write failed).
struct GlobalLenOutcome {
  nevr_checked_patch::Result result;
  std::uint8_t found[kGlobalLenSize];
  std::uint32_t writeError;
};

/// Applies GlobalLenSite to the function at `fn` and reports the outcome. Writes nothing on a mismatch. The caller resets the
/// writer's WriteErrors before the call (as mode_patches.cpp does); the error is read after the write.
GlobalLenOutcome ApplyGlobalLen(std::uint8_t* fn, nevr_checked_patch::WriteFn write, nevr_checked_patch::WriteErrorFn writeError);

/// The Rule 6 / Rule 10 record of a patch that did not apply (a mismatch, a failed write, or a write that reported an error),
/// as one `[NEVR.COMBAT]` line: name, va, expected, actual (the bytes found before the write), result, and write_error on a
/// write that failed or reported one, then a consequence. Written to `out` (NUL-terminated, truncated at `cap`); returns
/// snprintf's result.
int FormatGlobalLenRecord(char* out, std::size_t cap, std::uintptr_t va, const GlobalLenOutcome& outcome);

/// ApplyGlobalLen, and a Warning (FormatGlobalLenRecord) when the patch did not apply. Not called in a run: see the header note.
nevr_checked_patch::Result PatchGlobalLen(std::uint8_t* fn, std::uintptr_t va, nevr_checked_patch::WriteFn write,
                                          nevr_checked_patch::WriteErrorFn writeError);

}  // namespace nevr_combat::wall_script
