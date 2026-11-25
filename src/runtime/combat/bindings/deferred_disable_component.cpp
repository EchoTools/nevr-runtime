// PC binding of the drone's disable-component deferral (src/combat/drone/deferred_disable_component.cpp: Component_Disable, echovr.exe
// VA 0x1409cb780, 93 bytes).
//
// UNGRADED: the body is unproven, and no checker ACCEPT covers it in this tree. The departure is ADR 0050 section 10 (an unproven
// reconstruction is not kept in this repository); its debt is recorded as ADR 0051 rule 5 requires. KNOWN-WRONG #2845: the body's grade
// is tracked there; the row ends when an x86 checker grades the body ACCEPT.
// Nothing installs or calls this binding: the later seam that installs it sits behind combat.drone.
// The install gate (CheckInstall, at the end of this file) refuses while kUnestablishedItems has an open entry: the PC deferred queue
// at *(this+0x80)+0x170 and the 24-byte record CDeferredMethodQueue::Add takes are not read on PC, so the binding stays uninstalled.
//
// ADR 0050 section 10: the binding includes the prelude first, then the body inside a namespace of its own.
//
// The body calls two functions it does not define, and this file defines both in the body's namespace:
//   VCall_0x208 is the virtual thunk at 0x1402b1e0c (MOV RAX,[RCX]; JMP [RAX+0x208], as the body's header cites it). It is a call through
//   vtable slot 0x208 of its receiver with the same arguments, so it needs no game address.
//   CDeferredMethodQueue_Add (0x140198b20) is the game's own function. It is reached through PcFunctions, which the cutover seam sets; it
//   is null until then, and a null pointer does nothing (the same rule as the chunks of the ApplyDamageAndNotify binding). A call made
//   while it is null drops the deferred call, so the cutover sets it before the switch that makes the body reachable.
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>

#include "combat/pipeline_prelude.h"

namespace binding_deferred_disable_component {

#include "combat/drone/deferred_disable_component.cpp"

// Named literals of this file (AGENTS.md "No magic numbers").
inline constexpr std::size_t kVCallSlotOffset = 0x208;  // JMP qword ptr [RAX+0x208] in the thunk at 0x1402b1e0c

using VCallFn = void (*)(void* self, std::uint32_t a, std::uint16_t b);
using DeferredAddFn = void (*)(void* queue, void* target, const RadMemberFnPtr* method, std::uint32_t a, std::uint16_t b);

// The PC functions the body reaches. Set by the cutover seam; null until then (the binding is inert).
struct PcFunctions {
  DeferredAddFn deferred_method_queue_add;  // CDeferredMethodQueue::Add at 0x140198b20
};
inline PcFunctions g_pc{};

// The virtual thunk: a call through vtable slot 0x208 of self, with the same arguments.
extern "C" void VCall_0x208(void* self, std::uint32_t a, std::uint16_t b) {
  void** vtable = *static_cast<void***>(self);
  const auto target = reinterpret_cast<VCallFn>(vtable[kVCallSlotOffset / sizeof(void*)]);
  target(self, a, b);
}

// CDeferredMethodQueue::Add: forwards to the PC function the cutover set. A null pointer does nothing.
extern "C" void CDeferredMethodQueue_Add(void* queue, void* target, const RadMemberFnPtr* method, std::uint32_t a, std::uint16_t b) {
  if (g_pc.deferred_method_queue_add != nullptr) {
    g_pc.deferred_method_queue_add(queue, target, method, a, b);
  }
}

// ---- the install gate ------------------------------------------------------------------------------------------------------------

// The PC facts the body needs that have not been read. The gate refuses while any entry is open.
struct UnestablishedItem {
  const char* what;
  const char* reason;
};
inline constexpr std::size_t kUnestablishedItemCount = 1;
inline constexpr std::array<UnestablishedItem, kUnestablishedItemCount> kUnestablishedItems = {{
    {"the deferred queue at *(this+0x80)+0x170 and the 24-byte record CDeferredMethodQueue::Add takes (SFunctor3 on PC)",
     "not read on PC. The body carries the Quest layout; its note at src/combat/drone/deferred_disable_component.cpp:5 names the "
     "uninitialised high dword at +0x14. The PM's note overcharge-uahb.md #9 says the PC queue and SFunctor3 layouts differ; that "
     "read is not re-checked here and no PC layout value is assigned. Tracked by #2845."},
}};

enum class InstallResult : std::uint8_t { kInstall, kUnestablished };

struct InstallCheck {
  InstallResult result;
};

// The gate, before any write. `unestablished` is how many entries of kUnestablishedItems are still open (0 means all are closed).
inline InstallCheck CheckInstall(std::size_t unestablished) {
  if (unestablished != 0) {
    return {InstallResult::kUnestablished};
  }
  return {InstallResult::kInstall};
}

}  // namespace binding_deferred_disable_component
