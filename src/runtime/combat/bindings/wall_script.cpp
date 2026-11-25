// Ported from he_is_the_cat's veil_fx.py (read as text at 82ad7ba).
// PC binding of the UMBRAL VEIL wall's checked patch of its global data length: RVA 0x5CC0 of ac4e9374a146d3a4 (the barrier wall
// actor, src/runtime/combat/wall_script.h, GlobalLenSite). The patch of veil_fx.py, `mov eax,158h; ret` becomes `mov eax,160h;
// ret`, which reserves the eight bytes the decision cell and POINT's state need. Inert: nothing calls RegisterGlobalLenRow, so no
// wall's global block changes size. The old registration (src/runtime/combat/wall_script.cpp) keeps running until the cutover
// that installs the show site (KNOWN-WRONG #2760).
//
// The expected bytes are read from the stock file, not from a mnemonic: ac4e9374a146d3a4.dll, sha256
// 8b979664138be815a0c0b28ce8d2f9474745fb9d212b194f58c592109bc2dd2b, file offset 0x50C0 (RVA 0x5CC0, image base 0x180000000),
// b8 58 01 00 00 c3. The patched bytes are the same instruction with imm32 0x160 (kGlobalLenWithDecision).
//
// Consequence named for the cutover (ADR 0051 rule 5, what ends it): this row must not be installed before the show site writes
// the decision cell (wall_script.h, the NOT DONE sites 0x6D78 and 0x6D30). Alone it grows every wall's global block and does
// nothing else.
#include <cstddef>
#include <cstdint>

#include "runtime/combat/wall_script.h"
#include "runtime/hook/script_hooks.h"

namespace binding_wall_script {

// The stock bytes at 0x5CC0 and the patched bytes, as read from the file (see the header comment).
inline constexpr std::uint8_t kGlobalLenStockBytes[6] = {0xb8, 0x58, 0x01, 0x00, 0x00, 0xc3};
inline constexpr std::uint8_t kGlobalLenPatchedBytes[6] = {0xb8, 0x60, 0x01, 0x00, 0x00, 0xc3};

// The row: one checked patch of the wall script's global data length function.
inline constexpr nevr_script_hooks::Patch kGlobalLenRow = {
    nevr_combat::wall_script::kScript, nevr_combat::wall_script::kGlobalLenFnRva, kGlobalLenStockBytes, kGlobalLenPatchedBytes,
    sizeof kGlobalLenStockBytes, "UMBRAL VEIL wall: global data length (the decision cell and POINT's state)"};

// Adds the row to the script table. Not called in this build: the cutover that installs the show site calls it.
void RegisterGlobalLenRow() {
  const nevr_script_hooks::Patch rows[] = {kGlobalLenRow};
  nevr_script_hooks::Register(rows, 1);
}

}  // namespace binding_wall_script
