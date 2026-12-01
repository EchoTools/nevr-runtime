// The scenario's pass edge (#2876, the B1 tac-mod scenario spec items 2 and 7): the four use counters, the skip counter and the
// selected tac mod, read from the EC page, written as one pass record. Rehomed from veilnet.cpp when the Cat-era combat net was
// deleted; it reads the page the item-use relay writes and needs nothing from that net.
//
// PC only: the Quest has no scenario pass mark. Called from the control thread, never per frame.

#include "runtime/combat/pass_edge.h"

#include <windows.h>

#include <cstdint>
#include <optional>

#include "runtime/combat/pass_records.h"
#include "core/logging.h"
#include "runtime/combat/equip_cell.h"
#include "runtime/patch/ec_rules.h"

namespace nevr_combat::pass_edge {
namespace {

namespace ecr = ::nevr_ec;

nevr_combat::pass_records::Pass g_pass;
SRWLOCK g_pass_lock = SRWLOCK_INIT;

const char *TacMod(std::uint64_t s) {
  switch (s) {
    case 0xe32dc7c9d4804fb5ull: return "UMBRAL VEIL (smoke)";
    case 0xe32dc7cad6864aa4ull: return "POINT (point)";
    case 0xc8c33e48386618b6ull: return "OVERCHARGE (buff)";
    case 0xc8c33e4832761fbcull: return "Repair Matrix (heal)";
    case 0x41d2d43513260b1aull: return "barrier (shield)";
    case 0x41d2d4381430080cull: return "sensor";
    case 0x41d2d02f1b2a1316ull: return "wraith";
    default: return "?";
  }
}

// The page the runtime writes the cells into, and the game base, resolved on each call: the scenario's thread may run before any
// other module cached them, and a null resolves to zero, which Load32/Load64 read as zero.
nevr_combat::pass_records::Counters PassCounters() {
  auto *base = reinterpret_cast<std::uint8_t *>(GetModuleHandleW(nullptr));
  std::uint8_t *page = base != nullptr ? base + ecr::kPageRva : nullptr;
  nevr_combat::pass_records::Counters c;
  if (page == nullptr) return c;
  for (std::size_t k = 0; k < nevr_combat::pass_records::kUseTypes; ++k)
    c.uses[k] = ecr::Load32(page + ecr::UseOf(static_cast<int>(k)));
  c.skips = ecr::Load32(base + nevr_combat::kEquipCellRva + nevr_combat::kEquipSkipsOffset);
  c.selected = ecr::Load64(page + ecr::kEquipSel);
  return c;
}

}  // namespace

bool PassEdge(bool start) {
  AcquireSRWLockExclusive(&g_pass_lock);
  const nevr_combat::pass_records::Counters now = PassCounters();
  std::optional<nevr_combat::pass_records::Record> record;
  if (start) g_pass.Start(now);
  else record = g_pass.End(now);
  ReleaseSRWLockExclusive(&g_pass_lock);
  if (start) return true;
  if (!record) {
    Log(EchoVR::LogLevel::Warning, "pass end with no pass start: no pass records written (the counts need the counters at the pass start)");
    return false;
  }
  Log(EchoVR::LogLevel::Info, "%s", nevr_combat::pass_records::SelectedText(TacMod(record->selected)).c_str());
  Log(EchoVR::LogLevel::Info, "%s", nevr_combat::pass_records::CountsText(*record).c_str());
  return true;
}

}  // namespace nevr_combat::pass_edge
