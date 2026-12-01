#include "combat/equipment/equip_init.h"

#include <winsock2.h>
#include <windows.h>

#include <atomic>
#include <cstring>
#include <string>

#include "core/logging.h"
#include "nevr/pc/nevr_common.h"
#include "runtime/combat/write_gate.h"
#include "runtime/hook/patching.h"

namespace nevr_combat_equipment::equip_init {
namespace {

// The game's signature, as the decompilation of FUN_140cf5e60 gives it.
using EquipInitFn = std::uint64_t(__fastcall*)(std::uint64_t, std::uint64_t, std::uint64_t, std::uint64_t*, std::uint32_t);

SRWLOCK g_lock = SRWLOCK_INIT;  // guards g_target and the install / removal
void* g_target = nullptr;       // the hooked address while the detour is in place
// The trampoline while the detour is in place. PatchDetour publishes it before it enables the detour (core/hook_lifecycle.h),
// so the first call through the detour already finds it.
EquipInitFn g_real = nullptr;
std::atomic<FactSink> g_sink{nullptr};

std::uint32_t ReadRecordIndex(std::uint64_t cs) {
  return *reinterpret_cast<const volatile std::uint32_t*>(cs + kEquipInitLocalIndexOffset);
}

std::uint64_t __fastcall Detour(std::uint64_t cs, std::uint64_t entry, std::uint64_t data, std::uint64_t* ref,
                                std::uint32_t index) {
  const Args args{cs, entry, data, ref, index};
  return ObserveCall(
      args, [](const Args& a) { return g_real(a.cs, a.entry, a.data, a.ref, a.index); }, &ReadRecordIndex,
      g_sink.load(std::memory_order_acquire));
}

std::uint64_t AsVa(const void* p) { return reinterpret_cast<std::uintptr_t>(p); }

void Warn(const std::string& line) { Log(EchoVR::LogLevel::Warning, "%s", line.c_str()); }

}  // namespace

bool Install(std::uintptr_t gameBase, FactSink sink) {
  AcquireSRWLockExclusive(&g_lock);
  if (g_target != nullptr) {
    ReleaseSRWLockExclusive(&g_lock);
    return true;
  }
  void* const target = nevr::ResolveVA_Checked(gameBase, kEquipInitVa);
  if (target == nullptr) {
    Warn(RefusedLine(gameBase + kEquipInitRva, "unresolved", nullptr));
    ReleaseSRWLockExclusive(&g_lock);
    return false;
  }
  if (!nevr::ValidatePrologue(target, kEquipInitPrologue.data(), kEquipInitPrologueSize)) {
    Prologue actual{};
    std::memcpy(actual.data(), target, kEquipInitPrologueSize);
    Warn(RefusedLine(AsVa(target), actual, CheckPrologue(actual)));
    ReleaseSRWLockExclusive(&g_lock);
    return false;
  }
  // GateWrite logs the runtime's range it met; the line below says what this component loses.
  if (!nevr_combat::GateWrite(target, kEquipInitPrologueSize, kHookName)) {
    Warn(RefusedLine(AsVa(target), "overlap", nullptr));
    ReleaseSRWLockExclusive(&g_lock);
    return false;
  }
  g_sink.store(sink, std::memory_order_release);
  g_real = reinterpret_cast<EquipInitFn>(target);
  if (!PatchDetour(&g_real, reinterpret_cast<PVOID>(&Detour), kHookName)) {  // PatchDetour logs the failed stage (N126)
    g_real = nullptr;
    g_sink.store(nullptr, std::memory_order_release);
    Warn(RefusedLine(AsVa(target), "detour_failed", nevr_hooking::LastAttachError()));
    ReleaseSRWLockExclusive(&g_lock);
    return false;
  }
  g_target = target;
  Log(EchoVR::LogLevel::Info, "%s", AppliedLine(AsVa(target)).c_str());
  ReleaseSRWLockExclusive(&g_lock);
  return true;
}

bool Remove() {
  AcquireSRWLockExclusive(&g_lock);
  if (g_target == nullptr) {
    ReleaseSRWLockExclusive(&g_lock);
    return true;
  }
  const MH_STATUS status = PatchRetire(g_target);
  if (status != MH_OK && status != MH_ERROR_NOT_CREATED) {
    Warn(Head("hook not removed", AsVa(g_target)) + " status=" + MH_StatusToString(status) +
         " consequence=\"the detour stays in place and keeps observing\"");
    ReleaseSRWLockExclusive(&g_lock);
    return false;
  }
  Log(EchoVR::LogLevel::Info, "%s status=%s", Head("hook removed", AsVa(g_target)).c_str(), MH_StatusToString(status));
  g_sink.store(nullptr, std::memory_order_release);
  // The game's bytes are back: a call that reads g_real after this store reaches the game's own function, never a freed
  // trampoline through a null pointer. (A thread already inside Detour before PatchRetire freed the trampoline is not covered:
  // Remove runs only from equip_init_bind::Remove, which combat.cpp calls when the combat net does not start, and nothing in
  // the tree calls veilnet's Uninstall while the game runs.)
  g_real = reinterpret_cast<EquipInitFn>(g_target);
  g_target = nullptr;
  ReleaseSRWLockExclusive(&g_lock);
  return true;
}

bool Installed() {
  AcquireSRWLockShared(&g_lock);
  const bool on = g_target != nullptr;
  ReleaseSRWLockShared(&g_lock);
  return on;
}

}  // namespace nevr_combat_equipment::equip_init
