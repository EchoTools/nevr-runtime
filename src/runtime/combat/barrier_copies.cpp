#include "runtime/combat/barrier_copies.h"

#include <winsock2.h>
#include <windows.h>

#include <atomic>

#include "core/logging.h"
#include "runtime/hook/script_hook_calls.h"
#include "runtime/hook/script_hooks.h"

namespace nevr_combat::barrier_copies {
namespace {

std::atomic_bool g_registered{false};
SendFn g_send = nullptr;                     // the send's trampoline, set by the table on each install
volatile std::int32_t* g_use_counter = nullptr;  // the EC page's veil use counter in echovr.exe (kVeilUseRva), set at Register

// The send of the UMBRAL VEIL copy: each call is one veil use (CountedSend), with the block and node passed through.
std::int64_t UseHook(void* block, void* node) {
  NEVR_SCRIPT_HOOK_CALL("BARRIER COPY: UMBRAL VEIL use counter");
  return CountedSend(g_use_counter, g_send, block, node);
}

}  // namespace

void Register() {
  if (g_registered.exchange(true)) return;
  g_use_counter = reinterpret_cast<volatile std::int32_t*>(reinterpret_cast<std::uint8_t*>(GetModuleHandleW(nullptr)) +
                                                           kVeilUseRva);
  const nevr_script_hooks::Hook hooks[kHookCount] = {
      {kSmokeScript, kSendRva, kSendBytes, sizeof kSendBytes, reinterpret_cast<void*>(&UseHook),
       reinterpret_cast<void**>(&g_send), "BARRIER COPY: UMBRAL VEIL use counter (SendCustomParams)"},
  };
  nevr_script_hooks::Register(hooks, kHookCount);
  const nevr_script_hooks::Patch rows[kRowCount] = {
      {kSmokeScript, kParamSymbolRva, kParamSymbolStock, kSmokeParamSymbol.data(), sizeof kParamSymbolStock,
       "BARRIER COPY: UMBRAL VEIL marker SMOK (param node symbol)"},
      {kSmokeScript, kPrimingShowRvaA, kShowOn, kShowOff, sizeof kShowOn,
       "BARRIER COPY: UMBRAL VEIL priming hologram off (ShowModel at 0x6668)"},
      {kSmokeScript, kPrimingShowRvaB, kShowOn, kShowOff, sizeof kShowOn,
       "BARRIER COPY: UMBRAL VEIL priming hologram off (ShowModel at 0x74F8)"},
      {kPointScript, kParamSymbolRva, kParamSymbolStock, kPointParamSymbol.data(), sizeof kParamSymbolStock,
       "BARRIER COPY: NEUTRON marker POIN (param node symbol)"},
      {kPointScript, kPrimingShowRvaA, kShowOn, kShowOff, sizeof kShowOn,
       "BARRIER COPY: NEUTRON priming hologram off (ShowModel at 0x6668)"},
      {kPointScript, kPrimingShowRvaB, kShowOn, kShowOff, sizeof kShowOn,
       "BARRIER COPY: NEUTRON priming hologram off (ShowModel at 0x74F8)"},
  };
  nevr_script_hooks::Register(rows, kRowCount);
  Log(EchoVR::LogLevel::Info,
      "[NEVR.COMBAT] barrier copies fix registered copies=2 hooks=%llu patches=%llu (the UMBRAL VEIL copy counts each veil "
      "use in the EC page's use counter, and the UMBRAL VEIL and NEUTRON barrier copies write their wall marker and show no "
      "priming hologram; the rows are written when each copy loads, and a changed byte refuses the copy, which then runs "
      "stock)",
      static_cast<unsigned long long>(kHookCount), static_cast<unsigned long long>(kRowCount));
}

std::int64_t CountedSend(volatile std::int32_t* counter, SendFn original, void* block, void* node) {
  InterlockedIncrement(reinterpret_cast<volatile LONG*>(counter));
  return original(block, node);
}

#ifdef NEVR_TEST_HOOKS
void ResetForTest() { g_registered = false; }
std::int64_t CallUseHookForTest(volatile std::int32_t* counter, SendFn original, void* block, void* node) {
  g_use_counter = counter;
  g_send = original;
  return UseHook(block, node);
}
volatile std::int32_t* UseCounterForTest() { return g_use_counter; }
#endif

}  // namespace nevr_combat::barrier_copies
