// Ported from he_is_the_cat's veil_fx.py (read as text at 82ad7ba).
// PC binding of the UMBRAL VEIL wall's sites: the two node entries (bindings/wall_script_nodes.cpp: 0x6D30 and 0x7190) and the
// checked patch of the script's global data length (RVA 0x5CC0 of ac4e9374a146d3a4, src/runtime/combat/wall_script.h,
// GlobalLenSite). The patch of veil_fx.py, `mov eax,158h; ret` becomes `mov eax,160h; ret`, which reserves the eight bytes the
// decision cell and POINT's state need.
//
// Order matters: the node entries are registered first and the patch after them, because the patch grows the global block the
// entries' wall reads. The script table installs a script's rows all-or-nothing, so a refused entry row also leaves the length
// unpatched.
//
// The expected bytes are read from the stock file, not from a mnemonic: ac4e9374a146d3a4.dll, sha256
// 8b979664138be815a0c0b28ce8d2f9474745fb9d212b194f58c592109bc2dd2b, file offset 0x50C0 (RVA 0x5CC0, image base 0x180000000),
// b8 58 01 00 00 c3. The patched bytes are the same instruction with imm32 0x160 (kGlobalLenWithDecision).
#include <cstddef>
#include <cstdint>

#include <atomic>

#include "core/logging.h"
#include "runtime/combat/wall_script.h"
#include "runtime/hook/script_hooks.h"

namespace nevr_combat::binding_wall_script_nodes {
void RegisterNodeRows();
}  // namespace nevr_combat::binding_wall_script_nodes

namespace nevr_combat::binding_wall_script {

// The stock bytes at 0x5CC0 and the patched bytes, as read from the file (see the header comment).
inline constexpr std::uint8_t kGlobalLenStockBytes[6] = {0xb8, 0x58, 0x01, 0x00, 0x00, 0xc3};
inline constexpr std::uint8_t kGlobalLenPatchedBytes[6] = {0xb8, 0x60, 0x01, 0x00, 0x00, 0xc3};

// The row: one checked patch of the wall script's global data length function.
inline constexpr nevr_script_hooks::Patch kGlobalLenRow = {
    nevr_combat::wall_script::kScript, nevr_combat::wall_script::kGlobalLenFnRva, kGlobalLenStockBytes, kGlobalLenPatchedBytes,
    sizeof kGlobalLenStockBytes, "UMBRAL VEIL wall: global data length (the decision cell and POINT's state)"};

namespace {
std::atomic<bool> g_registered{false};
}  // namespace

// Adds the row to the script table.
void RegisterGlobalLenRow() {
  const nevr_script_hooks::Patch rows[] = {kGlobalLenRow};
  nevr_script_hooks::Register(rows, 1);
}

/// The wall's one registration, called from combat.cpp's veil group before the game loads the script: the two node-entry
/// detour rows, then the global-length patch. Once per process.
void Register() {
  if (g_registered.exchange(true)) return;
  nevr_combat::binding_wall_script_nodes::RegisterNodeRows();
  RegisterGlobalLenRow();
  Log(EchoVR::LogLevel::Info,
      "[NEVR.COMBAT] wall script registered script=%016llx entries=two global_length=0x%x->0x%x (the two node entries, then "
      "the checked global-length patch)",
      static_cast<unsigned long long>(nevr_combat::wall_script::kScript), nevr_combat::wall_script::kGlobalLenStock,
      nevr_combat::wall_script::kGlobalLenWithDecision);
}

/// Test only: clears the once-per-process guard (the script table's ResetForTest does not reach it).
void ResetForTest() { g_registered.store(false); }

}  // namespace nevr_combat::binding_wall_script
