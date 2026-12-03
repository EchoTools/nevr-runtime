// Ported from he_is_the_cat's veil_fx.py (read as text at 82ad7ba).
// PC binding of the UMBRAL VEIL wall's sites: the two node entries (bindings/wall_script_nodes.cpp: 0x6D30 and 0x7190) and the
// detour of the script's global data length function (RVA 0x5CC0 of ac4e9374a146d3a4, src/runtime/combat/wall_script.h). The
// stock function is `mov eax,158h; ret`; the detour is that body with its one change, which returns 160h and reserves the eight
// bytes the decision cell and POINT's state need.
//
// The three rows are one script's rows and install all or nothing (script_hooks.h). The entries read the decision cell at
// +158h, which exists only in the block the length function grows, so no entry runs over a block that was not grown.
//
// The expected bytes are read from the stock file, not from a mnemonic: ac4e9374a146d3a4.dll, sha256
// 8b979664138be815a0c0b28ce8d2f9474745fb9d212b194f58c592109bc2dd2b, file offset 0x50C0 (RVA 0x5CC0, image base 0x180000000),
// b8 58 01 00 00 c3. The engine reaches the function through the vtable slot that setup_bindings fills with its address:
// `*(void**)(vtable + 0x168) = data_180005cc0;`, the only reference to 0x180005CC0 (revault, ac4e9374a146d3a4.dll, xref
// from 0x180003D13 inside setup_bindings at 0x180003B70). The detour replaces the code the slot points at.
#include <cstddef>
#include <cstdint>

#include <atomic>

#include "core/logging.h"
#include "runtime/combat/wall_script.h"
#include "runtime/hook/script_hook_calls.h"
#include "runtime/hook/script_hooks.h"

namespace nevr_combat::binding_wall_script_nodes {
void RegisterNodeRows();
}  // namespace nevr_combat::binding_wall_script_nodes

namespace nevr_combat::binding_wall_script {

// The stock bytes at 0x5CC0, as read from the file (see the header comment).
inline constexpr std::uint8_t kGlobalLenStockBytes[nevr_combat::wall_script::kGlobalLenSize] = {0xb8, 0x58, 0x01, 0x00, 0x00, 0xc3};
// The row's name: the log's and the measurement counter's text (NEVR_SCRIPT_HOOK_CALL).
inline constexpr const char* kGlobalLenRowName = "UMBRAL VEIL wall: global data length (0x5CC0, the decision cell and POINT's state)";

namespace {

std::atomic<bool> g_registered{false};

// The table's original: the stock function, then its trampoline, set on each install. The detour is a full replacement, so
// nothing calls it; the table writes it and removes it with the row.
void* g_global_len_original = nullptr;

}  // namespace

/// The global data length function as its detour: the stock body with its one change, 160h for the stock 158h. The
/// measurement of its call rate is debt row 5 of wall_script.h (ADR 0038 decision 4).
std::uint32_t GlobalLenEntry() {
  NEVR_SCRIPT_HOOK_CALL(kGlobalLenRowName);
  return nevr_combat::wall_script::kGlobalLenWithDecision;
}

/// The length row, built once: the table checks the stock bytes at the site when the script loads, and refuses the script when
/// they differ.
const nevr_script_hooks::Hook& GlobalLenRow() {
  static const nevr_script_hooks::Hook row = {
      nevr_combat::wall_script::kScript,
      nevr_combat::wall_script::kGlobalLenFnRva,
      kGlobalLenStockBytes,
      sizeof kGlobalLenStockBytes,
      reinterpret_cast<void*>(&GlobalLenEntry),
      &g_global_len_original,
      kGlobalLenRowName,
  };
  return row;
}

// Adds the length row to the script table.
void RegisterGlobalLenRow() {
  const nevr_script_hooks::Hook rows[] = {GlobalLenRow()};
  nevr_script_hooks::Register(rows, 1);
}

/// The wall's one registration, called from combat.cpp's veil group before the game loads the script: the two node-entry rows,
/// then the global-length row. Once per process.
void Register() {
  if (g_registered.exchange(true)) return;
  nevr_combat::binding_wall_script_nodes::RegisterNodeRows();
  RegisterGlobalLenRow();
  Log(EchoVR::LogLevel::Info,
      "[NEVR.COMBAT] wall script registered script=%016llx (the two node entries and the global data length detour, which "
      "grows the block by eight bytes; installed together per load)",
      static_cast<unsigned long long>(nevr_combat::wall_script::kScript));
}

/// Test only: clears the once-per-process guard (the script table's ResetForTest does not reach it).
void ResetForTest() { g_registered.store(false); }

}  // namespace nevr_combat::binding_wall_script
