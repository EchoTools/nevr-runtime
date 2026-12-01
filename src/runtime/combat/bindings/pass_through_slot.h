#pragma once
// The install order of a pass-through hook, for any stock function type (option B): the pinned bytes are checked before any attach; the
// target is published into the stock slot before the attach, because a detour can run on another thread as soon as the hook is enabled;
// and a refused attach clears the slot again, so the stock function is never called through a stale pointer.
//
// The edges are passed in, so the native tests run the order on fakes and the PC install passes the checked resolve, the prologue check,
// the hook manager (PatchDetour: HookGuard and its own Warning) and the Rule 6 refusal line:
//   resolve()            the game's address for the pinned VA, or nullptr when it does not resolve
//   matches(target)      true when the live bytes at target are the pinned prologue
//   attach(slot, name)   installs the pass-through through the hook manager: *slot holds the target on entry and the trampoline on success
//   refuse(target)       reports a refusal (target is nullptr when the VA does not resolve)
// This header includes no Windows header.
#include <cstdint>

namespace nevr_combat::binding_pass_through {

template <typename Fn, typename Resolve, typename Matches, typename Attach, typename Refuse>
bool InstallPassThroughSlot(Fn& slot, Resolve resolve, Matches matches, Attach attach, Refuse refuse, const char* name) {
  void* const target = resolve();
  if (target == nullptr || !matches(target)) {
    refuse(target);
    return false;
  }
  slot = reinterpret_cast<Fn>(target);
  if (!attach(&slot, name)) {
    slot = nullptr;
    return false;
  }
  return true;
}

}  // namespace nevr_combat::binding_pass_through
