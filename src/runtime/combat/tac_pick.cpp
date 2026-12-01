// tac_pick.cpp: the EquipInit tac mod pick on PC (the owner of the pick, ADR 0039). Re-expressed from veilnet.cpp's
// PickTacMod, OnEquipInit, FilterSlot, HookClassicSlots and EquipInitObserved, read, not copied; the decisions are
// combat/equipment/equip_init_rules.h. The LOADOUTS swap and its bookkeeping stay in veilnet.cpp behind two seams
// (combat_wiring.h), which this component calls as inputs (ADR 0039 decision 2).

#include "runtime/combat/tac_pick.h"

#include <winsock2.h>
#include <windows.h>

#include <atomic>
#include <cstdint>

#include "combat/equipment/equip_init_rules.h"
#include "combat/equipment/equip_init_targets.h"
#include "combat/legacy_wire/send_gate_rules.h"
#include "core/logging.h"
#include "runtime/combat/combat_wiring.h"
#include "runtime/combat/fault_contain.h"
#include "runtime/combat/local_equip.h"
#include "runtime/patch/ec_rules.h"
#include "runtime/patch/equipment_refire.h"
#include "runtime/patch/equipment_refire_rules.h"

namespace nevr_combat::tac_pick {
namespace {

namespace eq = ::nevr_combat_equipment;
namespace rules = ::nevr_combat_equipment::equip_init;
namespace refire = ::nevr_equipment_refire;
namespace ecr = ::nevr_ec;
namespace gate = ::nevr_combat::gate;

// The EC page the pick reads (g_base + ecr::kPageRva). Set by Install on the boot thread; the observer loads
// g_equip_page_ready with acquire before it reads either pointer, and Install stores it with release after both are set
// (the batch 364 review N1 fix, moved from veilnet.cpp).
std::uint8_t* g_base = nullptr;
std::uint8_t* g_page = nullptr;
std::atomic<bool> g_equip_page_ready{false};

// The local player's equipment system, kept by the observer (veilnet.cpp's g_equip_cs).
volatile std::uint64_t g_equip_cs = 0;

// The selection PickTacMod recorded; veilnet's tick thread polls it and writes the "tac mod picked" line, so the hook
// itself never logs. One producer, one consumer.
volatile LONG64 g_selected_pending = 0;

// Whether the slot filter is in place.
bool g_slots_hooked = false;

// The raw local-equipment read veilnet.cpp's LocalEntry made, re-expressed: the local player's index at
// cs+kEquipInitLocalIndexOffset (low word; kNoPlayerIndex none), the index table at cs+kIndexTableOffset, the records at
// cs+kRecordsOffset, and the record's entry at records + table[idx * kIndexEntryStride] * kRecordStride. The index-table
// entry is a u16 dense index (equipment_refire_rules.h). The caller contains the read where the system may be gone; the
// observer reads a live, just-filled component and does not contain it, as veilnet.cpp's OnEquipInit did.
inline constexpr std::size_t kIndexEntryStride = 4;  // one sparse-index entry: u16 dense index, u16 generation
struct LocalEntryRead {
  std::uint32_t index = 0;
  std::uint8_t* entry = nullptr;
};
bool ReadLocalEntry(std::uint64_t cs, LocalEntryRead* out) {
  if (cs == 0) return false;
  const std::uint32_t idx = *reinterpret_cast<const volatile std::uint32_t*>(cs + eq::kEquipInitLocalIndexOffset) &
                            rules::kIndexMask;
  if (idx == eq::kNoPlayerIndex) return false;
  auto* map = *reinterpret_cast<std::uint8_t* const volatile*>(cs + refire::kIndexTableOffset);
  auto* entries = *reinterpret_cast<std::uint8_t* const volatile*>(cs + refire::kRecordsOffset);
  if (map == nullptr || entries == nullptr) return false;
  out->index = idx;
  out->entry = entries + static_cast<std::uint64_t>(*reinterpret_cast<const volatile std::uint16_t*>(
                              map + static_cast<std::uint64_t>(idx) * kIndexEntryStride)) *
                             refire::kRecordStride;
  return true;
}

// The selected tac mod the local player's slot (FilterSlot) or record (the observer) set: the selection the tac mod guard
// reads. Re-expressed from veilnet.cpp's PickTacMod.
void PickTacMod(std::uint64_t sym) {
  if (!gate::PickFromSlot(sym, ecr::Load64(g_page + ecr::kEquipSel))) return;
  ecr::StoreSelected(g_page, sym);                          // a new selection: re-runs allowed, then the symbol
  InterlockedExchange64(&g_selected_pending, static_cast<LONG64>(sym));  // veilnet's tick thread logs it
}

// What one EquipInit call does: the observer's body (veilnet.cpp's OnEquipInit, re-expressed). The edge reads the entry,
// the rule decides (equip_init_rules.h OnObservedInit), then the LOADOUTS reset and log run through veilnet's seam, and the
// selection is picked.
void OnEquipInit(const eq::equip_init::Fact& fact) noexcept {
  LocalEntryRead read;
  const bool found = ReadLocalEntry(fact.cs, &read);
  const std::uint64_t entryTacMod =
      found ? *reinterpret_cast<const volatile std::uint64_t*>(read.entry + rules::kRecordTacModOffset) : 0;
  const rules::InitVerdict v = rules::OnObservedInit(rules::LocalEquipment{g_equip_cs}, fact, found, read.index, entryTacMod);
  g_equip_cs = v.state.cs;
  if (v.own) {
    veilnet::OnLocalEquipInit(read.index, read.entry);  // LOADOUTS bookkeeping and the "own equipment" line
    PickTacMod(v.selection);
  }
}

// The local player's record, for the scenario reads, contained against a system that may be gone (veilnet.cpp's
// LocalEquipRecord, which wrapped LocalEntry in NEVR_FAULT_TRY).
bool LocalEquipRecord(std::uint64_t* cs, std::uint32_t* index) {
  const std::uint64_t c = g_equip_cs;
  volatile bool ok = false;
  volatile std::uint32_t idx = 0;
  ::nevr_combat::contain::Contained([&] {
    LocalEntryRead read;
    ok = ReadLocalEntry(c, &read);
    if (ok) idx = read.index;
  });
  *cs = ok ? c : 0;
  *index = ok ? idx : kLocalNoPlayer;
  return ok;
}

}  // namespace

bool Install(std::uintptr_t gameBase) {
  if (g_equip_page_ready.load(std::memory_order_acquire)) return true;
  g_base = reinterpret_cast<std::uint8_t*>(gameBase);
  g_page = g_base + ecr::kPageRva;
  g_equip_page_ready.store(true, std::memory_order_release);
  // The scenario reads (LocalEquipRecord) contain a read through a system that may be gone. Without the handler a fault there
  // reaches the crash path instead of coming back as a failed read, so a refused install is said here.
  if (!::nevr_combat::contain::Install()) {
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.COMBAT] fault containment not installed module=tac_pick (a fault in a local equipment read is not contained: "
        "the scenario reads cannot answer, and the read faults the game)");
  }
  return true;
}

bool InstallSlots() {
  if (g_slots_hooked) return true;
  for (int i = 0; i < static_cast<int>(refire::kSlotCount); ++i) {
    if (refire::OriginalSetter(i) == nullptr) {
      Log(EchoVR::LogLevel::Warning,
          "[NEVR.COMBAT] slot setters not filtered module=tac_pick reason=setters_not_hooked (the tac mod pick and LOADOUTS "
          "cannot filter equipment)");
      return false;
    }
  }
  if (!refire::SetSlotFilter(&SlotFilter)) {
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.COMBAT] slot setters not filtered module=tac_pick reason=filter_refused (the tac mod pick and LOADOUTS cannot "
        "filter equipment)");
    return false;
  }
  g_slots_hooked = true;
  Log(EchoVR::LogLevel::Info,
      "[NEVR.COMBAT] slot setters filtered module=tac_pick (the tac mod pick and LOADOUTS ride the runtime's hooks)");
  return true;
}

bool SlotFilterInstalled() { return g_slots_hooked; }

void EquipInitObserved(const eq::equip_init::Fact& fact) noexcept {
  // The binding goes in before Install sets g_base and g_page (combat.cpp installs it first): a call in that window has no
  // EC page to read, so it is not observed. The flag is read first, with acquire: it is the one publication of g_base and
  // g_page to this thread.
  if (!g_equip_page_ready.load(std::memory_order_acquire)) return;
  OnEquipInit(fact);
}

std::uint64_t SlotFilter(int slot, void* component, std::uint32_t handle, std::uint64_t item) {
  const std::uint64_t sys = reinterpret_cast<std::uint64_t>(component);
  const rules::SetterVerdict v = rules::ReadSetterCall(
      rules::LocalEquipment{g_equip_cs}, static_cast<refire::Slot>(slot), sys, handle, item, [](std::uint64_t cs) {
        return *reinterpret_cast<const volatile std::uint32_t*>(cs + eq::kEquipInitLocalIndexOffset);
      });
  const std::uint64_t swap = veilnet::LoadoutFilter(slot, handle, item, v.local);  // the LOADOUTS input
  // The pick runs only when its page is set (the pick is gated by combat.equip_init and the page is published with the flag);
  // LOADOUTS rides the same filter without it.
  if (g_equip_page_ready.load(std::memory_order_acquire) && v.pick.has_value()) PickTacMod(*v.pick);
  return swap != 0 ? swap : item;
}

std::uint64_t TakeSelected() { return static_cast<std::uint64_t>(InterlockedExchange64(&g_selected_pending, 0)); }

std::uint64_t LocalEquipSystem() { return g_equip_cs; }

void ClearLocalEquipSystem() noexcept { g_equip_cs = 0; }

std::uint64_t LocalEquipComponent() {
  std::uint64_t cs = 0;
  std::uint32_t idx = 0;
  LocalEquipRecord(&cs, &idx);
  return cs;
}

std::uint32_t LocalEquipIndex() {
  std::uint64_t cs = 0;
  std::uint32_t idx = 0;
  LocalEquipRecord(&cs, &idx);
  return idx;
}

}  // namespace nevr_combat::tac_pick
