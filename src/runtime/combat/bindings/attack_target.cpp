// PC binding of AttackTarget: the game function at VA 0x140caf9b0 (RVA 0xcaf9b0 under the image base 0x140000000). Its body is
// src/combat/drone/attack_target.cpp, included unchanged inside a namespace of this file's own (ADR 0050 section 10). This file
// defines what the body needs from the PC build: the fifteen game functions it calls, the module data it reads by address, and
// the stand-ins that answer while nothing is resolved.
//
// Status: UNPROVEN. The body is written from the PC disassembly and no checker ACCEPT covers it in this tree.
// KNOWN-WRONG #2849: the body is compiled into the runtime without a grade; it is used unproven in this release, and its
// checker ACCEPT grade is due in v6.21.0. Inert: nothing installs this binding. The one detour installed on this address is
// src/runtime/combat/bindings/drone_observers.cpp (InstallChase, a wrapper that calls the game's AttackTarget), which keeps the ADR
// 0039 owner role; this file adds no second owner.
//
// Open debt (ADR 0051 rule 5; the five fields of each row are in the commit's ## Decisions section):
//   1. The body is compiled without a grade. Owner #2849. Ends with a checker ACCEPT in v6.21.0.
//   2. Fn_140467be0 is an empty stub where the game writes three floats and a dirty bit (see the thunks below). Owner #2859.
//      Ends with a later change that forwards the callback to the game's function through the module base, or a decision under
//      #2859 that makes the stub correct, landed before the binding is installed.
//   3. Four vtable sites of the body stay open (attack_target.cpp:132, :235, :241, :284). Owner #2859. The PC binary confirms the
//      call sites for :132, :235 and :241 (pinned by bytes below); the function or class behind each slot is not established, and
//      :284 has no PC call site (the body makes a call the PC does not make). Each entry stays open until its identity is proven;
//      the install gate below refuses while any is open.
//
// The contract for the change that installs it: that change calls ResolveCallees(module base) once, and RefreshGameVec(module base)
// before each call of AttackTarget. Until then every callee answers as its stand-in does.
//
// The include of <intrin.h> at file scope comes first: the body includes the same header inside its namespace, and the include
// guard makes that second include a no-op.
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <intrin.h>

#include "combat/pipeline_prelude.h"

namespace nevr_combat::binding_attack_target {

#include "combat/drone/attack_target.cpp"

// ---- the image, the body's VA and the module data ---------------------------------------------------------------------------------
// echovr.exe's image base (AGENTS.md "Reverse engineering"). Every VA below is this base plus an RVA.
inline constexpr std::uint64_t kImageBase = 0x140000000;
// AttackTarget: RVA 0xcaf9b0, VA 0x140caf9b0. The observer pin in src/combat/drone/drone_observer_targets.h names the same VA.
inline constexpr std::uint64_t kAttackTargetRva = 0xcaf9b0;
inline constexpr std::uint64_t kAttackTargetVa = kImageBase + kAttackTargetRva;
// g_vec_1420a27c0: the module data the body reads, at RVA 0x20a27c0 (VA 0x1420a27c0). Its twelve bytes are read from game memory at
// each refresh; no constant is assigned.
inline constexpr std::uint64_t kGameVecRva = 0x20a27c0;
inline constexpr std::uint64_t kGameVecVa = kImageBase + kGameVecRva;

// ---- the game's fifteen callees: their RVAs, read from echovr.exe --------------------------------------------------------------
// The distinct callees of AttackTarget, from the PC call graph (ReVault revault_callees on 0x140caf9b0, 15 distinct callees, the
// 32 measured call edges). The names are the ones the body's own declarations use. Fn_140467be0 is not among them: the body only
// takes its address, as the callback it passes to Fn_140198c40, and never calls it.
inline constexpr std::uint64_t kFn140198c40Rva = 0x140198c40 - kImageBase;
inline constexpr std::uint64_t kGetTargetTransformRva = 0x140d5fe40 - kImageBase;
inline constexpr std::uint64_t kGetTransformRva = 0x1403c4470 - kImageBase;
inline constexpr std::uint64_t kResolveSpaceRva = 0x1400da1c0 - kImageBase;
inline constexpr std::uint64_t kFindComponentWithRefRva = 0x140169e30 - kImageBase;
inline constexpr std::uint64_t kRefInitializeRva = 0x14011c680 - kImageBase;
inline constexpr std::uint64_t kActorSpaceGetTransformRva = 0x1404eb4c0 - kImageBase;
inline constexpr std::uint64_t kActorSpaceFindActorRva = 0x1404f3570 - kImageBase;
inline constexpr std::uint64_t kSortedArraySortRva = 0x1400d1660 - kImageBase;
inline constexpr std::uint64_t kNextActorRva = 0x140363600 - kImageBase;
inline constexpr std::uint64_t kNodeRefLockRva = 0x14011c8a0 - kImageBase;
inline constexpr std::uint64_t kMatrixToQuatRva = 0x1401e6500 - kImageBase;
inline constexpr std::uint64_t kSetRotationRva = 0x1402f00a0 - kImageBase;
inline constexpr std::uint64_t kGetClockRva = 0x1404f3950 - kImageBase;
inline constexpr std::uint64_t kFireProjectileRva = 0x140ce2550 - kImageBase;

struct PcCallee {
  const char* name;
  std::uint64_t rva;
};
enum CalleeIndex : std::size_t {
  kCalleeFn140198c40,
  kCalleeGetTargetTransform,
  kCalleeGetTransform,
  kCalleeResolveSpace,
  kCalleeFindComponentWithRef,
  kCalleeRefInitialize,
  kCalleeActorSpaceGetTransform,
  kCalleeActorSpaceFindActor,
  kCalleeSortedArraySort,
  kCalleeNextActor,
  kCalleeNodeRefLock,
  kCalleeMatrixToQuat,
  kCalleeSetRotation,
  kCalleeGetClock,
  kCalleeFireProjectile,
  kCalleeCount,
};
inline constexpr std::array<PcCallee, kCalleeCount> kPcCallees = {{
    {"Fn_140198c40", kFn140198c40Rva},
    {"GetTargetTransform_140d5fe40", kGetTargetTransformRva},
    {"GetTransform_1403c4470", kGetTransformRva},
    {"ResolveSpace_1400da1c0", kResolveSpaceRva},
    {"FindComponentWithRef_140169e30", kFindComponentWithRefRva},
    {"RefInitialize_14011c680", kRefInitializeRva},
    {"ActorSpaceGetTransform_1404eb4c0", kActorSpaceGetTransformRva},
    {"ActorSpaceFindActor_1404f3570", kActorSpaceFindActorRva},
    {"SortedArraySort_1400d1660", kSortedArraySortRva},
    {"NextActor_140363600", kNextActorRva},
    {"NodeRefLock_14011c8a0", kNodeRefLockRva},
    {"MatrixToQuat_1401e6500", kMatrixToQuatRva},
    {"SetRotation_1402f00a0", kSetRotationRva},
    {"GetClock_1404f3950", kGetClockRva},
    {"FireProjectile_140ce2550", kFireProjectileRva},
}};

// The resolved addresses, filled by ResolveCallees from the module base. Zero means unresolved: each thunk then answers as its
// stand-in does.
struct PcCallees {
  std::uintptr_t module_base = 0;
  std::array<std::uintptr_t, kCalleeCount> address{};
};
inline PcCallees g_pc{};

// The address of an image RVA in the module loaded at module_base.
inline std::uintptr_t ResolveAddress(std::uintptr_t module_base, std::uint64_t rva) {
  return module_base + static_cast<std::uintptr_t>(rva);
}

inline void ResolveCallees(std::uintptr_t module_base) {
  g_pc.module_base = module_base;
  for (std::size_t i = 0; i < kCalleeCount; ++i) {
    g_pc.address[i] = ResolveAddress(module_base, kPcCallees[i].rva);
  }
}

inline bool Resolved(std::size_t index) { return g_pc.address[index] != 0; }

template <class Fn>
inline Fn As(std::size_t index) {
  return reinterpret_cast<Fn>(g_pc.address[index]);
}

// ---- the module data g_vec_1420a27c0 ------------------------------------------------------------------------------------------
// The body declares `extern Vec3 g_vec_1420a27c0;`, so this file defines the object. It is copied from game memory at each refresh
// and is never assigned a constant.
Vec3 g_vec_1420a27c0{};

// Copies the three floats at src into the module data. A memcpy, so no aliasing rule of the game's layout is involved.
void RefreshGameVecFrom(const void* src) { std::memcpy(&g_vec_1420a27c0, src, sizeof g_vec_1420a27c0); }

// Copies the module data from the module loaded at module_base: the twelve bytes at its RVA 0x20a27c0.
void RefreshGameVec(std::uintptr_t module_base) {
  RefreshGameVecFrom(reinterpret_cast<const void*>(ResolveAddress(module_base, kGameVecRva)));
}

// ---- the stand-in clock ---------------------------------------------------------------------------------------------------------
// An unresolved GetClock returns this: zeroed, and large enough for the frame timer the body reads at +0x3c of the clock.
inline constexpr std::size_t kClockStandinBytes = 0x40;
alignas(std::uint64_t) unsigned char g_clock_standin[kClockStandinBytes] = {};

// ---- the thunks: the body's extern "C" callees, each calling the game's function when it is resolved ------------------------
// A stand-in answers as the body's null path needs: no object is returned, no out-parameter is left unwritten, and nothing is
// written to game memory.
//
// Fn_140467be0 is not a callee: it is the callback AttackTarget passes to Fn_140198c40 (body src/combat/drone/attack_target.cpp,
// line 114). The game calls that pointer at once when the int at +0x1f8 of Fn_140198c40's first argument is nonzero, and
// otherwise later from its deferred-call queue, where Fn_140198c40 stores it. The game's own function at 0x140467be0 writes the
// three floats at +0xd4, +0xd8 and +0xdc of the component, and sets bit 0x80 at +0x40 (a dirty flag). It writes when the new
// vector differs from the stored one in any component, in either direction, and only when the entry's guards pass: the dword at
// +0x48 is not -1, and the 64-bit value at +0x40 equals the game's global at 0x1420bb210. This stub does not do that write: it is
// empty. KNOWN-WRONG #2859: the binding must not be installed while the callback is this stub, because every deferred call would
// drop the write and its dirty flag without a trace.
extern "C" {

void Fn_140198c40(void* a, void* owner, void* callback, uint32_t id, Vec3* io) {
  if (!Resolved(kCalleeFn140198c40)) {
    return;
  }
  As<void (*)(void*, void*, void*, uint32_t, Vec3*)>(kCalleeFn140198c40)(a, owner, callback, id, io);
}

void Fn_140467be0() {}

void GetTargetTransform_140d5fe40(void* sys, XForm* out, uint32_t id) {
  if (!Resolved(kCalleeGetTargetTransform)) {
    *out = XForm{};
    return;
  }
  As<void (*)(void*, XForm*, uint32_t)>(kCalleeGetTargetTransform)(sys, out, id);
}

void GetTransform_1403c4470(void* xformSys, XForm* out, uint32_t handle) {
  if (!Resolved(kCalleeGetTransform)) {
    *out = XForm{};
    return;
  }
  As<void (*)(void*, XForm*, uint32_t)>(kCalleeGetTransform)(xformSys, out, handle);
}

void* ResolveSpace_1400da1c0(void* holder) {
  if (!Resolved(kCalleeResolveSpace)) {
    return nullptr;
  }
  return As<void* (*)(void*)>(kCalleeResolveSpace)(holder);
}

void FindComponentWithRef_140169e30(NodeRef* ref, void* holder, uint64_t id, int64_t m1) {
  if (!Resolved(kCalleeFindComponentWithRef)) {
    return;
  }
  As<void (*)(NodeRef*, void*, uint64_t, int64_t)>(kCalleeFindComponentWithRef)(ref, holder, id, m1);
}

void RefInitialize_14011c680(NodeRef* ref) {
  if (!Resolved(kCalleeRefInitialize)) {
    return;
  }
  As<void (*)(NodeRef*)>(kCalleeRefInitialize)(ref);
}

Key16* ActorSpaceGetTransform_1404eb4c0(void* space, void* scratch, Key16* key) {
  if (!Resolved(kCalleeActorSpaceGetTransform)) {
    return key;
  }
  return As<Key16* (*)(void*, void*, Key16*)>(kCalleeActorSpaceGetTransform)(space, scratch, key);
}

void* ActorSpaceFindActor_1404f3570(void* space, uint64_t keyLo) {
  if (!Resolved(kCalleeActorSpaceFindActor)) {
    return nullptr;
  }
  return As<void* (*)(void*, uint64_t)>(kCalleeActorSpaceFindActor)(space, keyLo);
}

void SortedArraySort_1400d1660(void* arr, uint64_t n, uint8_t* a, uint8_t* b) {
  if (!Resolved(kCalleeSortedArraySort)) {
    return;
  }
  As<void (*)(void*, uint64_t, uint8_t*, uint8_t*)>(kCalleeSortedArraySort)(arr, n, a, b);
}

int NextActor_140363600(void** actorInOut, uint64_t* keyHi) {
  if (!Resolved(kCalleeNextActor)) {
    return 0;
  }
  return As<int (*)(void**, uint64_t*)>(kCalleeNextActor)(actorInOut, keyHi);
}

void NodeRefLock_14011c8a0(NodeRef* ref) {
  if (!Resolved(kCalleeNodeRefLock)) {
    return;
  }
  As<void (*)(NodeRef*)>(kCalleeNodeRefLock)(ref);
}

void MatrixToQuat_1401e6500(Quat* out, const float* m3x3) {
  if (!Resolved(kCalleeMatrixToQuat)) {
    return;
  }
  As<void (*)(Quat*, const float*)>(kCalleeMatrixToQuat)(out, m3x3);
}

void SetRotation_1402f00a0(void* xformSys, uint32_t handle, const Quat* q) {
  if (!Resolved(kCalleeSetRotation)) {
    return;
  }
  As<void (*)(void*, uint32_t, const Quat*)>(kCalleeSetRotation)(xformSys, handle, q);
}

void* GetClock_1404f3950() {
  if (!Resolved(kCalleeGetClock)) {
    return g_clock_standin;
  }
  return As<void* (*)()>(kCalleeGetClock)();
}

void FireProjectile_140ce2550(void* self, uint32_t index, const Vec3* vel, uint32_t zero) {
  if (!Resolved(kCalleeFireProjectile)) {
    return;
  }
  As<void (*)(void*, uint32_t, const Vec3*, uint32_t)>(kCalleeFireProjectile)(self, index, vel, zero);
}

}  // extern "C"

// ---- the install gate ----------------------------------------------------------------------------------------------------------
// The vtable sites of the body whose identity no read of the PC binary has settled. Each is open until its identity is proven and
// its entry here is removed (debt 3, #2859); a confirmed call site alone does not close it. Keep this table in step
// with the body's sites (src/combat/drone/attack_target.cpp). KNOWN-WRONG #2859: while any site is open, the binding must not be installed.
struct OpenVtableSite {
  const char* site;
  const char* reason;
};
inline constexpr std::size_t kOpenVtableSiteCount = 4;
inline constexpr std::array<OpenVtableSite, kOpenVtableSiteCount> kOpenVtableSites = {{
    {"attack_target.cpp:132 vfn<VGetRef_1e0>(sys, 0x1e0)",
     "function at slot 0x1E0 open: receiver class not established"},
    {"attack_target.cpp:235 vfn<VSlot_1a8>(comp, 0x1a8)",
     "receiver class and function at slot 0x1A8 open"},
    {"attack_target.cpp:241 vfn<VIsValid_1c8>(comp, 0x1c8)",
     "identity as IsComponentValid inferred, receiver class open"},
    {"attack_target.cpp:284 vfn<VIsValid_1c8>(comp, 0x1c8)",
     "no PC call site: the body's virtual call has no PC counterpart; divergence recorded under #2849 and #2859; open until "
     "v6.21.0's proof decides it"},
}};

// ---- the confirmed call sites, pinned by their bytes ------------------------------------------------------------------------------
// The three vtable call sites of AttackTarget that the PC binary shows (echovr.exe, sha256
// b6d08277e5846900c81004b64b298df6acba834b69700a640b758bda94a52043, image base 0x140000000). Each is `CALL qword ptr [RAX + disp32]`,
// the six bytes FF 90 <disp32 little endian>. A pin says the SITE is confirmed in the binary; it does not say which function sits
// behind the slot, which stays open in kOpenVtableSites.
inline constexpr std::size_t kCallSiteBytes = 6;
struct CallSitePin {
  const char* site;
  std::uint64_t va;
  std::uint32_t slot;
  std::array<std::uint8_t, kCallSiteBytes> bytes;
};
inline constexpr std::size_t kCallSitePinCount = 3;
inline constexpr std::array<CallSitePin, kCallSitePinCount> kCallSitePins = {{
    {"attack_target.cpp:132 vtable slot 0x1e0", 0x140CAFAC1, 0x1E0, {{0xFF, 0x90, 0xE0, 0x01, 0x00, 0x00}}},
    {"attack_target.cpp:235 vtable slot 0x1a8", 0x140CAFD62, 0x1A8, {{0xFF, 0x90, 0xA8, 0x01, 0x00, 0x00}}},
    {"attack_target.cpp:241 vtable slot 0x1c8", 0x140CAFD7F, 0x1C8, {{0xFF, 0x90, 0xC8, 0x01, 0x00, 0x00}}},
}};

// True when the bytes at `at` (the first kCallSiteBytes of them) are the pinned call instruction.
inline bool CallSiteMatches(const CallSitePin& pin, const std::uint8_t* at) {
  return std::memcmp(at, pin.bytes.data(), kCallSiteBytes) == 0;
}

// A site is closed (true) only when its answer is in. Today all four are open.
inline constexpr std::array<bool, kOpenVtableSiteCount> kVtableSiteClosed = {{false, false, false, false}};

// The gate, before any write: installation is allowed only when every site is closed.
inline bool InstallAllowed(const std::array<bool, kOpenVtableSiteCount>& closed) {
  for (const bool site_closed : closed) {
    if (!site_closed) {
      return false;
    }
  }
  return true;
}

}  // namespace nevr_combat::binding_attack_target
