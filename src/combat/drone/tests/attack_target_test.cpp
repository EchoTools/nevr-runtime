// Tests for combat/drone/attack_target.cpp, the PC body of CR15NetAutoTargetCS::AttackTarget (echovr.exe VA 0x140caf9b0,
// 1806 bytes, RVA 0xCAF9B0; the image base is 0x140000000). A drone's per-frame attack: it leads the target and fires along
// the drone's forward, once its timer reaches the interval. drone_observer_targets.h and runtime/combat/bindings/drone_observers.cpp name the same address.
//
// Reconstruction: ReVault project echovr, binary echovr.exe (sha256 b6d08277e5846900c81004b64b298df6acba834b69700a640b758bda94a52043),
// node 100895213 (reconstructed, grade M, parent raw node 100084729), read from the listing of 0x140caf9b0 (415 instructions).
// The record offsets below (stride 0x90, +0x63 .. +0x88) are that node's AutoTargetEntry offsets, and the stack ref's layout is
// its ComponentRef (0x58 bytes); NodeRefLayoutIsTheNodesComponentRef pins the body's NodeRef to it. The B008 7af marks for the
// decisions not tested are in this file: the retry mark beside decision 6, the decision 15 mark among the cases.
// The decision numbers in the test names are this file's own numbering of the body's branches (31 decisions).
//
// Every game call is a fake that records each argument in its own vector. The body's objects are byte arrays laid out at the
// offsets the body reads (its own comments name them), so a mutant that reads another offset reads zeros or another field
// and fails a named case rather than crashing.

#include "combat/drone/attack_target.cpp"

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <future>
#include <limits>
#include <thread>
#include <vector>

// Named literals of this file (AGENTS.md "No magic numbers"): each has the type of the literal it names.
constexpr auto kLit_3 = 3;
constexpr auto kLit_1_5f = 1.5f;
constexpr auto kLit_2_5f = 2.5f;
constexpr auto kLit_3_5f = 3.5f;
constexpr auto kLit_2 = 2;
constexpr auto kLit_16 = 16;
constexpr auto kLit_4 = 4;

namespace {

// Body offsets. Each names the instruction the body reads or writes it at (its comments give the VAs).
constexpr std::size_t kSelfClockHolderOffset = 0x80;   // self+0x80 -> clock holder
constexpr std::size_t kSelfHandleTableOffset = 0xc8;   // self+0xc8 -> u16 per 4-byte slot: row of the index
constexpr std::size_t kSelfRecordsOffset = 0xf8;       // self+0xf8 -> dense records, stride 0x90
constexpr std::size_t kSelfXformSysOffset = 0x130;     // self+0x130 -> transform system
constexpr std::size_t kSelfOwnerOffset = 0x138;        // self+0x138 -> owner
constexpr std::size_t kRecordStride = 0x90;
constexpr std::size_t kRecordActiveOffset = 0x63;      // byte: 0 returns at once
constexpr std::size_t kRecordIntervalOffset = 0x6c;    // float
constexpr std::size_t kRecordSpeedOffset = 0x74;       // float
constexpr std::size_t kRecordTimerOffset = 0x78;       // float
constexpr std::size_t kRecordHandleOffset = 0x7c;      // u32: the drone's own handle
constexpr std::size_t kRecordTargetIdOffset = 0x80;    // u32: the target's id
constexpr std::size_t kRecordAuxIdOffset = 0x84;       // u32: the id passed to 0x140198c40
constexpr std::size_t kRecordSystemOffset = 0x88;      // pointer: the target's component system
constexpr std::size_t kHolderKeyOffset = 0x58;         // u64 at the holder: key0
constexpr std::size_t kSystemHolderOffset = 0x80;      // the target system's holder pointer
constexpr std::size_t kSpaceGenerationOffset = 0x2138; // i64 at the space: the generation
constexpr std::size_t kSpaceBytes = 0x2200;
constexpr std::size_t kClockHolderClockOffset = 0x10;  // clock holder +0x10 -> clock
constexpr std::size_t kClockDtOffset = 0x3c;           // float at the clock: the frame dt
constexpr std::size_t kActorCountOffset = 0x450;       // u64
constexpr std::size_t kActorDirtyOffset = 0x458;       // u32 (low bit: dirty)
constexpr std::size_t kActorArrayOffset = 0x420;       // pointer to {i64 key, void* value} items, 16 bytes each
constexpr std::size_t kActorBytes = 0x500;
constexpr std::size_t kCompHandleTableOffset = 0xc8;   // comp+0xc8 -> u16 table indexed by the slot word
constexpr std::size_t kCompRecordsOffset = 0xf8;       // comp+0xf8 -> dense records
constexpr std::size_t kCompRecordStride = 0x1f8;
constexpr std::size_t kCompVelXYOffset = 0x1c4;        // u64: vel.x and vel.y
constexpr std::size_t kCompVelZOffset = 0x1cc;         // float: vel.z
constexpr std::size_t kCompBytes = 0x400;
constexpr std::size_t kVtableBytes = 0x1e8;
constexpr std::size_t kSlotValid = 0x1c8;
constexpr std::size_t kSlotSlot = 0x1a8;
constexpr std::size_t kSlotRefs = 0x1e0;
constexpr std::size_t kHandleTableBytes = 0x40000;     // (u16)index * 4 for every 16-bit index
constexpr std::size_t kSelfBytes = 0x140;
constexpr std::size_t kOwnerBytes = 0x200;
constexpr std::size_t kOwnerHolderOffset = 0x80;
constexpr std::size_t kOwnerQueueOffset = 0x170;
constexpr std::size_t kClockHolderBytes = 0x20;
constexpr std::size_t kClockBytes = 0x40;
constexpr std::size_t kXformSysBytes = 0x40;
constexpr std::size_t kSystemBytes = 0x100;
constexpr std::size_t kHolderBytes = 0x100;
constexpr std::size_t kCompCount = 3;
constexpr std::size_t kRecordCount = 4;
constexpr std::size_t kCompRecordCount = 2;
constexpr std::size_t kIndexSlotBytes = 4;
constexpr std::size_t kVecLen = 3;
constexpr std::size_t kItemCount = 3;
constexpr std::int64_t kKeyA = 1;
constexpr std::int64_t kKeyB = 2;
constexpr std::int64_t kKeyC = 3;
constexpr std::int64_t kKeyD = 5;
constexpr std::int64_t kKeyMiss = 4;
constexpr std::int64_t kKeyNull = 7;
constexpr std::uint32_t kSlotTwo = 2;
constexpr float kPrevTimer = 0.9f;
constexpr float kHalfTimer = 0.5f;
constexpr float kTimerAfter = 0.75f;
constexpr float kLeadLength = 5.0f;
constexpr std::uint16_t kSlotUnset = 0xffffu;
constexpr std::uint32_t kIndexAllBits = 0xffffffffu;

// Values. Distinct constants, so a swapped argument fails by name.
constexpr std::uint32_t kIndex = 0x0007u;
constexpr std::uint16_t kRow = 1;
constexpr std::uint32_t kSelfHandle = 0x00a1b2c3u;
constexpr std::uint32_t kTargetId = 0x00d4e5f6u;
constexpr std::uint32_t kAuxId = 0x00123456u;
constexpr std::uint64_t kHolderKey = 0x0fedcba987654321ull;
constexpr std::uint64_t kRefIdLo = 0x1122334455667788ull;
constexpr std::uint64_t kRefIdHi = 0x99aabbccddeeff00ull;
constexpr std::uint64_t kTransformLo = 0x0a0b0c0d0e0f1011ull;
constexpr std::uint64_t kTransformHi = 0x1213141516171819ull;
constexpr std::uint32_t kSlotValue = 0x00000005u;       // the 1a8 result: a slot distinct from the find's slot 1
constexpr std::uint32_t kFoundSlotA = 1;                 // the find's slot word: low 16 bits 1
constexpr std::uint32_t kFoundSlotB = 0;
constexpr std::int64_t kWantType = 3;
constexpr std::int64_t kNoGeneration = -1;
constexpr std::int64_t kSpaceGenerationValue = 7;
constexpr std::uint64_t kAllBits = ~std::uint64_t{0};
constexpr float kDt = 0.25f;
constexpr float kInterval = 1.0f;
constexpr float kSpeed = 2.0f;
constexpr float kStartTimer = 0.0f;
constexpr float kTolerance = 1e-4f;
constexpr float kTargetZ = 5.0f;
constexpr float kLeadSpeedX = 3.0f;                      // velocity (3,4,0): |v| = 5
constexpr float kLeadSpeedY = 4.0f;
constexpr float kLeadTargetX = 10.0f;
constexpr float kLeadHalf = 0.5f;
constexpr std::size_t kBitsOfIndex = 16;
constexpr std::uint16_t kFoundRow = kRow;
constexpr std::size_t kMatrixSize = 9;
constexpr std::size_t kForwardX = 6;                     // m[6..8] is the forward row, m[3..5] the up row
constexpr std::size_t kForwardY = 7;
constexpr std::size_t kForwardZ = 8;

// Fake state. Each stub writes its own arguments into its own vector.
struct Item {
  std::int64_t key;
  void* value;
};

std::vector<void*> g_gfn_a;          // Fn_140198c40: a
std::vector<void*> g_gfn_owner;      // Fn_140198c40: owner
std::vector<void*> g_gfn_callback;   // Fn_140198c40: callback
std::vector<std::uint32_t> g_gfn_id; // Fn_140198c40: id
std::vector<Vec3> g_gfn_io;          // Fn_140198c40: the vector the body passes, as it is at the call
int g_fn_140467be0_unused = 0;
std::vector<void*> g_gtt_sys;        // GetTargetTransform_140d5fe40: sys
std::vector<std::uint32_t> g_gtt_id; // GetTargetTransform_140d5fe40: id
std::vector<void*> g_gt_xsys;        // GetTransform_1403c4470: xformSys
std::vector<std::uint32_t> g_gt_handle;  // GetTransform_1403c4470: handle
std::vector<void*> g_rs_holder;      // ResolveSpace_1400da1c0: holder
std::vector<void*> g_fwr_ref;        // FindComponentWithRef_140169e30: ref
std::vector<void*> g_fwr_holder;     // FindComponentWithRef_140169e30: holder
std::vector<std::uint64_t> g_fwr_id; // FindComponentWithRef_140169e30: id
std::vector<std::int64_t> g_fwr_m1;  // FindComponentWithRef_140169e30: m1
std::vector<void*> g_ri_ref;         // RefInitialize_14011c680: ref
std::vector<void*> g_asgt_space;     // ActorSpaceGetTransform_1404eb4c0: space
std::vector<void*> g_asfa_space;     // ActorSpaceFindActor_1404f3570: space
std::vector<std::uint64_t> g_asfa_key;  // ActorSpaceFindActor_1404f3570: keyLo
std::vector<void*> g_sort_arr;       // SortedArraySort_1400d1660: arr
std::vector<std::uint64_t> g_sort_n; // SortedArraySort_1400d1660: n
std::vector<void*> g_sort_a;         // SortedArraySort_1400d1660: a
std::vector<void*> g_sort_b;         // SortedArraySort_1400d1660: b
std::vector<void*> g_next_actor_in;  // NextActor_140363600: actorInOut (its value before the call)
std::vector<void*> g_lock_ref;       // NodeRefLock_14011c8a0: ref
std::vector<std::array<float, kMatrixSize>> g_mtq_m;  // MatrixToQuat_1401e6500: m3x3
std::vector<void*> g_sr_xsys;        // SetRotation_1402f00a0: xformSys
std::vector<std::uint32_t> g_sr_handle;  // SetRotation_1402f00a0: handle
std::vector<Quat> g_sr_q;            // SetRotation_1402f00a0: q
std::vector<std::uint32_t> g_clock_calls;  // GetClock_1404f3950: one entry per call
std::vector<void*> g_fire_self;      // FireProjectile_140ce2550: self
std::vector<std::uint32_t> g_fire_index;  // FireProjectile_140ce2550: index
std::vector<Vec3> g_fire_vel;        // FireProjectile_140ce2550: vel
std::vector<std::uint32_t> g_fire_zero;   // FireProjectile_140ce2550: zero
std::vector<void*> g_vref_sys;       // the 0x1e0 vtable slot of a target system: sys
std::vector<std::uint32_t> g_vref_id;    // the 0x1e0 slot: id
std::vector<void*> g_vslot_comp;     // the 0x1a8 slot of a component: comp
std::vector<std::uint64_t> g_vslot_keyhi;  // the 0x1a8 slot: keyHi
std::vector<std::uint64_t> g_vslot_c30;    // the 0x1a8 slot: c30
std::vector<void*> g_valid_comp;     // the 0x1c8 slot of a component: comp
std::vector<std::uint32_t> g_valid_slot;   // the 0x1c8 slot: slot

// Configuration the stubs answer with.
float g_target_pos[kLit_3] = {0.0f, 0.0f, kTargetZ};
float g_own_pos[kLit_3] = {0.0f, 0.0f, 0.0f};
void* g_resolve_space = nullptr;
std::int64_t g_find_type_key = kWantType;
std::uint16_t g_find_slot_a = static_cast<std::uint16_t>(kFoundSlotA);
std::uint16_t g_find_slot_b = static_cast<std::uint16_t>(kFoundSlotB);
std::uint32_t g_find_flags = 0;
void* g_find_actor = nullptr;
std::function<void(NodeRef*)> g_on_find;         // a hook the Find stub calls with the ref (decision 6's holder thread)
NodeRef* g_lock_probe = nullptr;                  // the ref whose lock word the actor lookup records
std::vector<std::uint32_t> g_lock_at_actor_find;  // the lock word read at each actor lookup
std::uint64_t g_key_transform_lo = kTransformLo;
std::uint64_t g_key_transform_hi = kTransformHi;
void* g_next_actor = nullptr;
int g_next_result = 0;
int g_is_valid = 0;
std::uint32_t g_slot_value = kSlotValue;
std::uint64_t g_ref_id_lo = kRefIdLo;
std::uint64_t g_ref_id_hi = kRefIdHi;
bool g_sort_empties = false;
void* g_global_clock = nullptr;

}  // namespace

// The body's external globals and functions, defined with the body's own declared signatures.
Vec3 g_vec_1420a27c0 = {kLit_1_5f, kLit_2_5f, kLit_3_5f};  // the default vector the body copies; distinct constants

extern "C" void Fn_140198c40(void* a, void* owner, void* callback, uint32_t id, Vec3* io) {
  g_gfn_a.push_back(a);
  g_gfn_owner.push_back(owner);
  g_gfn_callback.push_back(callback);
  g_gfn_id.push_back(id);
  g_gfn_io.push_back(*io);
}

extern "C" void Fn_140467be0() { ++g_fn_140467be0_unused; }

extern "C" void GetTargetTransform_140d5fe40(void* sys, XForm* out, uint32_t id) {
  g_gtt_sys.push_back(sys);
  g_gtt_id.push_back(id);
  for (std::size_t i = 0; i < kVecLen; ++i) out->pos[i] = g_target_pos[i];
}

extern "C" void GetTransform_1403c4470(void* xformSys, XForm* out, uint32_t handle) {
  g_gt_xsys.push_back(xformSys);
  g_gt_handle.push_back(handle);
  for (std::size_t i = 0; i < kVecLen; ++i) out->pos[i] = g_own_pos[i];
}

extern "C" void* ResolveSpace_1400da1c0(void* holder) {
  g_rs_holder.push_back(holder);
  return g_resolve_space;
}

extern "C" void FindComponentWithRef_140169e30(NodeRef* ref, void* holder, uint64_t id, int64_t m1) {
  g_fwr_ref.push_back(ref);
  g_fwr_holder.push_back(holder);
  g_fwr_id.push_back(id);
  g_fwr_m1.push_back(m1);
  ref->typeKey = g_find_type_key;
  ref->slotA = g_find_slot_a;
  ref->slotB = g_find_slot_b;
  ref->flags = g_find_flags;
  ref->comp = nullptr;
  if (g_on_find) g_on_find(ref);
}

extern "C" void RefInitialize_14011c680(NodeRef* ref) { g_ri_ref.push_back(ref); }

extern "C" Key16* ActorSpaceGetTransform_1404eb4c0(void* space, void* /*scratch*/, Key16* key) {
  g_asgt_space.push_back(space);
  key->lo = g_key_transform_lo;
  key->hi = g_key_transform_hi;
  return key;
}

extern "C" void* ActorSpaceFindActor_1404f3570(void* space, uint64_t keyLo) {
  g_asfa_space.push_back(space);
  g_asfa_key.push_back(keyLo);
  if (g_lock_probe != nullptr) {
    const std::uint32_t word = g_lock_probe->lock;  // a volatile read: the body's lock word as it is now
    g_lock_at_actor_find.push_back(word);
  }
  return g_find_actor;
}

extern "C" void SortedArraySort_1400d1660(void* arr, uint64_t n, uint8_t* a, uint8_t* b) {
  g_sort_arr.push_back(arr);
  g_sort_n.push_back(n);
  g_sort_a.push_back(a);
  g_sort_b.push_back(b);
  if (g_sort_empties) {
    // The sort leaves no items: the caller's count reads zero afterwards.
    auto* actor = static_cast<char*>(g_find_actor);
    *reinterpret_cast<std::uint64_t*>(actor + kActorCountOffset) = 0;
  }
}

extern "C" int NextActor_140363600(void** actorInOut, uint64_t* /*keyHi*/) {
  g_next_actor_in.push_back(*actorInOut);
  *actorInOut = g_next_actor;
  return g_next_result;
}

extern "C" void NodeRefLock_14011c8a0(NodeRef* ref) { g_lock_ref.push_back(ref); }

extern "C" void MatrixToQuat_1401e6500(Quat* out, const float* m3x3) {
  std::array<float, kMatrixSize> m{};
  for (std::size_t i = 0; i < kMatrixSize; ++i) m[i] = m3x3[i];
  g_mtq_m.push_back(m);
  out->x = 0.0f;
  out->y = 0.0f;
  out->z = 0.0f;
  out->w = 1.0f;
}

extern "C" void SetRotation_1402f00a0(void* xformSys, uint32_t handle, const Quat* q) {
  g_sr_xsys.push_back(xformSys);
  g_sr_handle.push_back(handle);
  g_sr_q.push_back(*q);
}

extern "C" void* GetClock_1404f3950() {
  g_clock_calls.push_back(static_cast<std::uint32_t>(g_clock_calls.size()));
  return g_global_clock;
}

extern "C" void FireProjectile_140ce2550(void* self, uint32_t index, const Vec3* vel, uint32_t zero) {
  g_fire_self.push_back(self);
  g_fire_index.push_back(index);
  g_fire_vel.push_back(*vel);
  g_fire_zero.push_back(zero);
}

namespace {

// Vtable slots. Each records its own arguments.
void FakeRefs1e0(void* sys, uint64_t out[kLit_2], uint32_t id) {
  g_vref_sys.push_back(sys);
  g_vref_id.push_back(id);
  out[0] = g_ref_id_lo;
  out[1] = g_ref_id_hi;
}

std::uint32_t* FakeSlot1a8(void* comp, void* /*out*/, uint64_t keyHi, uint64_t c30) {
  g_vslot_comp.push_back(comp);
  g_vslot_keyhi.push_back(keyHi);
  g_vslot_c30.push_back(c30);
  static std::uint32_t slot_storage = 0;
  slot_storage = g_slot_value;
  return &slot_storage;
}

int FakeValid1c8(void* comp, uint32_t slot) {
  g_valid_comp.push_back(comp);
  g_valid_slot.push_back(slot);
  return g_is_valid;
}

template <typename T>
T Get(const std::byte* base, std::size_t offset) {
  T value{};
  std::memcpy(&value, base + offset, sizeof value);
  return value;
}

template <typename T>
void Put(std::byte* base, std::size_t offset, T value) {
  std::memcpy(base + offset, &value, sizeof value);
}

void StorePointer(std::byte* base, std::size_t offset, const void* value) {
  std::memcpy(base + offset, &value, sizeof value);
}

class AttackFixture : public ::testing::Test {
 protected:
  void SetUp() override {
    ClearVectors();
    g_target_pos[0] = 0.0f; g_target_pos[1] = 0.0f; g_target_pos[kLit_2] = kTargetZ;
    g_own_pos[0] = 0.0f; g_own_pos[1] = 0.0f; g_own_pos[kLit_2] = 0.0f;
    g_resolve_space = space_;
    g_find_type_key = kWantType;
    g_find_slot_a = static_cast<std::uint16_t>(kFoundSlotA);
    g_find_slot_b = static_cast<std::uint16_t>(kFoundSlotB);
    g_find_flags = 0;
    g_find_actor = actor_;
    g_key_transform_lo = kTransformLo;
    g_key_transform_hi = kTransformHi;
    g_next_actor = nullptr;
    g_next_result = 0;
    g_is_valid = 0;
    g_slot_value = kSlotValue;
    g_ref_id_lo = kRefIdLo;
    g_ref_id_hi = kRefIdHi;
    g_sort_empties = false;
    g_global_clock = global_clock_;

    std::memset(self_, 0, sizeof self_);
    std::memset(sys_, 0, sizeof sys_);
    std::memset(holder_, 0, sizeof holder_);
    std::memset(space_, 0, sizeof space_);
    std::memset(actor_, 0, sizeof actor_);
    std::memset(clock_holder_, 0, sizeof clock_holder_);
    std::memset(clock_, 0, sizeof clock_);
    std::memset(global_clock_, 0, sizeof global_clock_);
    std::memset(owner_, 0, sizeof owner_);
    std::memset(owner_holder_, 0, sizeof owner_holder_);
    std::memset(xform_sys_, 0, sizeof xform_sys_);
    std::memset(sys_vtable_, 0, sizeof sys_vtable_);
    std::memset(comp_vtable_, 0, sizeof comp_vtable_);
    handles_.assign(kHandleTableBytes, std::byte{0});
    records_.assign(kRecordCount * kRecordStride, std::byte{0});
    comp_table_.assign(kHandleTableBytes, std::byte{0});
    comp_records_.assign(kCompRecordCount * kCompRecordStride, std::byte{0});
    for (auto& comp : comps_) std::memset(comp, 0, sizeof comp);

    StorePointer(self_, kSelfClockHolderOffset, clock_holder_);
    StorePointer(self_, kSelfHandleTableOffset, handles_.data());
    StorePointer(self_, kSelfRecordsOffset, records_.data());
    StorePointer(self_, kSelfXformSysOffset, xform_sys_);
    StorePointer(self_, kSelfOwnerOffset, owner_);
    StorePointer(owner_, kOwnerHolderOffset, owner_holder_);
    StorePointer(clock_holder_, kClockHolderClockOffset, clock_);
    Put<float>(clock_, kClockDtOffset, kDt);
    Put<float>(global_clock_, kClockDtOffset, kDt);

    StorePointer(sys_vtable_, kSlotRefs, reinterpret_cast<const void*>(&FakeRefs1e0));
    StorePointer(sys_, 0, sys_vtable_);
    StorePointer(sys_, kSystemHolderOffset, holder_);
    Put<std::uint64_t>(holder_, kHolderKeyOffset, kHolderKey);
    Put<std::int64_t>(space_, kSpaceGenerationOffset, kSpaceGenerationValue);

    StorePointer(comp_vtable_, kSlotSlot, reinterpret_cast<const void*>(&FakeSlot1a8));
    StorePointer(comp_vtable_, kSlotValid, reinterpret_cast<const void*>(&FakeValid1c8));
    for (auto& comp : comps_) {
      StorePointer(comp, 0, comp_vtable_);
      StorePointer(comp, kCompHandleTableOffset, comp_table_.data());
      StorePointer(comp, kCompRecordsOffset, comp_records_.data());
    }
    // The shared slot of the lead: comp slot 1 is row 1.
    Put<std::uint16_t>(comp_table_.data(), kFoundSlotA * kIndexSlotBytes, kFoundRow);
    // The default actor: three items, sorted, clean: keys 1, 2, 3 on comps 0, 1, 2.
    SetActorItems({{kKeyA, comps_[0]}, {kKeyB, comps_[1]}, {kKeyC, comps_[kLit_2]}});
    Put<std::uint64_t>(actor_, kActorCountOffset, static_cast<std::uint64_t>(kItemCount));
    Put<std::uint32_t>(actor_, kActorDirtyOffset, 0u);

    // The index maps to the row, and the row is an active drone.
    MapIndex(kIndex, kRow);
    SetRecord(kRow, /*active=*/1, kStartTimer, kInterval, kSpeed);
  }

  void TearDown() override {
    g_global_clock = nullptr;
    g_on_find = nullptr;
    g_lock_probe = nullptr;
    g_lock_at_actor_find.clear();
  }

  static void ClearVectors() {
    g_gfn_a.clear(); g_gfn_owner.clear(); g_gfn_callback.clear(); g_gfn_id.clear(); g_gfn_io.clear();
    g_gtt_sys.clear(); g_gtt_id.clear(); g_gt_xsys.clear(); g_gt_handle.clear(); g_rs_holder.clear();
    g_fwr_ref.clear(); g_fwr_holder.clear(); g_fwr_id.clear(); g_fwr_m1.clear(); g_ri_ref.clear();
    g_asgt_space.clear(); g_asfa_space.clear(); g_asfa_key.clear(); g_sort_arr.clear(); g_sort_n.clear();
    g_sort_a.clear(); g_sort_b.clear(); g_next_actor_in.clear(); g_lock_ref.clear(); g_mtq_m.clear();
    g_sr_xsys.clear(); g_sr_handle.clear(); g_sr_q.clear(); g_clock_calls.clear(); g_fire_self.clear();
    g_fire_index.clear(); g_fire_vel.clear(); g_fire_zero.clear(); g_vref_sys.clear(); g_vref_id.clear();
    g_vslot_comp.clear(); g_vslot_keyhi.clear(); g_vslot_c30.clear(); g_valid_comp.clear(); g_valid_slot.clear();
    g_fn_140467be0_unused = 0;
  }

  void SetActorItems(std::vector<Item> items) {
    items_ = std::move(items);
    StorePointer(actor_, kActorArrayOffset, items_.data());
    Put<std::uint64_t>(actor_, kActorCountOffset, static_cast<std::uint64_t>(items_.size()));
  }

  void MapIndex(std::uint32_t index, std::uint16_t row) {
    const auto slot = static_cast<std::uint16_t>(index);
    Put<std::uint16_t>(handles_.data(), static_cast<std::size_t>(slot) * kIndexSlotBytes, row);
  }

  std::byte* Record(std::uint16_t row) { return records_.data() + static_cast<std::size_t>(row) * kRecordStride; }

  void SetRecord(std::uint16_t row, std::uint8_t active, float timer, float interval, float speed) {
    std::byte* rec = Record(row);
    Put<std::uint8_t>(rec, kRecordActiveOffset, active);
    Put<float>(rec, kRecordTimerOffset, timer);
    Put<float>(rec, kRecordIntervalOffset, interval);
    Put<float>(rec, kRecordSpeedOffset, speed);
    Put<std::uint32_t>(rec, kRecordHandleOffset, kSelfHandle);
    Put<std::uint32_t>(rec, kRecordTargetIdOffset, kTargetId);
    Put<std::uint32_t>(rec, kRecordAuxIdOffset, kAuxId);
    StorePointer(rec, kRecordSystemOffset, sys_);
  }

  // The comp's velocity, in the record the comp's slot table names (row 1).
  void SetVelocity(float x, float y, float z) {
    std::byte* rec = comp_records_.data() + kFoundRow * kCompRecordStride;
    const float pair[kLit_2] = {x, y};
    std::memcpy(rec + kCompVelXYOffset, pair, sizeof pair);
    Put<float>(rec, kCompVelZOffset, z);
  }

  void Run(std::uint32_t index) { AttackTarget(self_, index); }

  // A control for the negative cases: the default drone, active, with a target, is aimed (the body runs). A negative case that
  // passes on a stub that does nothing would test nothing, so each negative case first proves the body runs.
  void Control() {
    Run(kIndex);
    ASSERT_EQ(g_mtq_m.size(), 1u) << "control: the default active drone is aimed";
    ClearVectors();
  }

  float TimerOf(std::uint16_t row) { return Get<float>(Record(row), kRecordTimerOffset); }

  alignas(kLit_16) std::byte self_[kSelfBytes];
  alignas(kLit_16) std::byte sys_[kSystemBytes];
  alignas(kLit_16) std::byte holder_[kHolderBytes];
  alignas(kLit_16) std::byte space_[kSpaceBytes];
  alignas(kLit_16) std::byte actor_[kActorBytes];
  alignas(kLit_16) std::byte clock_holder_[kClockHolderBytes];
  alignas(kLit_16) std::byte clock_[kClockBytes];
  alignas(kLit_16) std::byte global_clock_[kClockBytes];
  alignas(kLit_16) std::byte owner_[kOwnerBytes];
  alignas(kLit_16) std::byte owner_holder_[kOwnerBytes];
  alignas(kLit_16) std::byte xform_sys_[kXformSysBytes];
  alignas(kLit_16) std::byte sys_vtable_[kVtableBytes];
  alignas(kLit_16) std::byte comp_vtable_[kVtableBytes];
  alignas(kLit_16) std::byte comps_[kCompCount][kCompBytes];
  std::vector<std::byte> handles_;
  std::vector<std::byte> records_;
  std::vector<std::byte> comp_table_;
  std::vector<std::byte> comp_records_;
  std::vector<Item> items_;
};

// --- decisions -------------------------------------------------------------------------------------------------------

// Decision 1: an inactive record returns at once: no callee runs and the record is unchanged.
TEST_F(AttackFixture, Decision01InactiveRecordReturnsAtOnce) {
  Control();
  SetRecord(kRow, /*active=*/0, kStartTimer, kInterval, kSpeed);
  std::array<std::byte, kRecordStride> before{};
  std::memcpy(before.data(), Record(kRow), before.size());
  Run(kIndex);
  EXPECT_TRUE(g_gfn_a.empty()) << "0x140198c40 is not called";
  EXPECT_TRUE(g_gtt_sys.empty()) << "the target transform is not read";
  EXPECT_TRUE(g_sr_q.empty()) << "no rotation is set";
  EXPECT_TRUE(g_fire_self.empty()) << "no shot";
  EXPECT_EQ(std::memcmp(before.data(), Record(kRow), before.size()), 0) << "the record is unchanged";
}

// Decision 2: a null holder (the target system has no holder): ResolveSpace and FindComponentWithRef are not called, no lead,
// and the aim is the target position.
TEST_F(AttackFixture, Decision02NullHolderSkipsTheResolveAndAimsAtTheTarget) {
  StorePointer(sys_, kSystemHolderOffset, nullptr);
  Run(kIndex);
  EXPECT_TRUE(g_rs_holder.empty()) << "ResolveSpace is not called";
  EXPECT_TRUE(g_fwr_ref.empty()) << "FindComponentWithRef is not called";
  ASSERT_EQ(g_mtq_m.size(), 1u);
  EXPECT_NEAR(g_mtq_m[0][kForwardZ], 1.0f, kTolerance) << "aim = target (0,0,5): forward is +Z";
  EXPECT_NEAR(g_mtq_m[0][kForwardX], 0.0f, kTolerance);
}

// Decision 3: ResolveSpace gives no space: no lock is taken, the generation is -1, and the aim is the target.
TEST_F(AttackFixture, Decision03NullSpaceAfterFindTakesNoLock) {
  g_resolve_space = nullptr;
  Run(kIndex);
  ASSERT_EQ(g_fwr_ref.size(), 1u) << "FindComponentWithRef is called once with the holder";
  EXPECT_EQ(g_fwr_holder[0], static_cast<void*>(holder_));
  EXPECT_TRUE(g_lock_ref.empty()) << "no space, no lock";
  EXPECT_TRUE(g_asfa_space.empty()) << "no actor lookup";
  ASSERT_EQ(g_mtq_m.size(), 1u);
  EXPECT_NEAR(g_mtq_m[0][kForwardZ], 1.0f, kTolerance) << "aim = target";
}

// Decision 4: the generation is equal before the lock (the space's generation is -1, as the body's init): no lock, no lookup,
// and the comp read is the one FindComponentWithRef wrote as null.
TEST_F(AttackFixture, Decision04EqualGenerationBeforeTheLockSkipsTheLock) {
  Control();
  Put<std::int64_t>(space_, kSpaceGenerationOffset, kNoGeneration);
  Run(kIndex);
  EXPECT_TRUE(g_lock_ref.empty()) << "no lock";
  EXPECT_TRUE(g_asfa_space.empty()) << "no FindActor";
  EXPECT_TRUE(g_valid_comp.empty()) << "no comp, so no valid check";
}

// Decision 5: the spin is not entered when the lock is free: the first cmpxchg takes it and the lookup runs.
TEST_F(AttackFixture, Decision05FreeLockIsTakenWithoutSpinning) {
  Run(kIndex);
  ASSERT_EQ(g_asfa_space.size(), 1u) << "the lock was taken and the lookup ran at once";
  EXPECT_EQ(g_asfa_space[0], static_cast<void*>(space_));
}

// Decision 6: the compare-exchange that takes the lock fails while another thread holds it, and the body does not take the
// lock from the holder. A holder thread stores the lock; the Find stub hands the ref to it and waits for that store, so the
// body's first read of the lock sees the lock held. The holder releases the lock after a bounded number of yields, and the
// body takes it only after the release: the lock word at the actor lookup is the value the body's compare-exchange stores.
//
// Retry not tested (B008 7af): a race residual: the retry runs only when another thread stores the lock between the spin's
// last read and the compare-exchange at 0x140cafb9e, and the host model has no point between those two where a holder can
// store, so no fake can interleave it.
TEST_F(AttackFixture, Decision06CompareExchangeWaitsForAnotherThreadsLock) {
  constexpr std::uint32_t kHeldLockWord = 1u;       // what the holder stores
  constexpr std::uint32_t kTakenLockWord = 0xffffffffu;  // what the body's compare-exchange stores (0x140cafb9e)
  constexpr std::size_t kHoldYields = 1000;         // yields the holder makes before the release
  std::promise<NodeRef*> ref_ready;
  std::future<NodeRef*> ref_future = ref_ready.get_future();
  std::promise<void> held;
  std::future<void> held_future = held.get_future();
  bool hooked = false;
  g_on_find = [&](NodeRef* ref) {
    hooked = true;
    g_lock_probe = ref;
    ref_ready.set_value(ref);
    held_future.wait();  // the holder has stored the lock before the body reads it
  };
  std::thread holder([&] {
    NodeRef* ref = ref_future.get();
    if (ref == nullptr) return;  // the body never reached the Find stub
    ref->lock = kHeldLockWord;   // another thread holds the lock
    held.set_value();
    for (std::size_t i = 0; i < kHoldYields; ++i) std::this_thread::yield();
    ref->lock = 0;               // the release
  });
  Run(kIndex);
  if (!hooked) ref_ready.set_value(nullptr);  // let the holder finish when the Find stub was never reached
  holder.join();
  ASSERT_EQ(g_lock_at_actor_find.size(), 1u) << "the body reaches the actor lookup once, after the lock";
  EXPECT_EQ(g_lock_at_actor_find[0], kTakenLockWord) << "the body holds the lock it took, after the holder released it";
}

// Decision 7: the generation is equal under the lock. The first check (before the lock) sees the space's generation at 7, so the
// body enters the lock path; the holder then stores the generation -1, which is the ref's generation, and releases the lock.
// The recheck under the lock finds them equal and takes no lookup. The holder changes the generation after the body's first
// check: the body reads that check straight after the Find stub returns, and the holder waits kHoldYields yields first.
TEST_F(AttackFixture, Decision07GenerationEqualUnderTheLockSkipsTheLookup) {
  constexpr std::uint32_t kHeldLockWord = 1u;  // what the holder stores
  constexpr std::size_t kHoldYields = 1000;    // yields the holder makes before it changes the generation
  std::promise<NodeRef*> ref_ready;
  std::future<NodeRef*> ref_future = ref_ready.get_future();
  std::promise<void> held;
  std::future<void> held_future = held.get_future();
  bool hooked = false;
  g_on_find = [&](NodeRef* ref) {
    hooked = true;
    ref_ready.set_value(ref);
    held_future.wait();  // the holder has stored the lock before the body reads it
  };
  std::thread holder([&] {
    NodeRef* ref = ref_future.get();
    if (ref == nullptr) return;  // the body never reached the Find stub
    ref->lock = kHeldLockWord;   // another thread holds the lock
    held.set_value();
    for (std::size_t i = 0; i < kHoldYields; ++i) std::this_thread::yield();
    Put<std::int64_t>(space_, kSpaceGenerationOffset, kNoGeneration);  // equal to the ref's generation
    ref->lock = 0;               // the release
  });
  Run(kIndex);
  if (!hooked) ref_ready.set_value(nullptr);  // let the holder finish when the Find stub was never reached
  holder.join();
  ASSERT_EQ(g_fwr_ref.size(), 1u) << "the body reaches FindComponentWithRef, then the lock path";
  EXPECT_TRUE(g_asfa_space.empty()) << "the generation is equal under the lock: the body takes no lookup";
}

// Decision 8: slot A is 0xffff: RefInitialize runs once.
TEST_F(AttackFixture, Decision08SlotAUnsetRunsRefInitialize) {
  g_find_slot_a = kSlotUnset;
  g_find_slot_b = 0;
  Run(kIndex);
  EXPECT_EQ(g_ri_ref.size(), 1u) << "slot A is 0xffff: RefInitialize runs";
}

// Decision 9: the stock tests the ref's id low word (+0x18), not slot B (+0x22), at 0x140cafbbb..0x140cafbcf. An id low
// word of 0xffff with slot A set runs RefInitialize; slot B alone at 0xffff does not.
TEST_F(AttackFixture, Decision09IdLoUnsetRunsRefInitializeSlotBAloneDoesNot) {
  g_ref_id_lo = 0x00000000ffffull;  // the ref's id low word (+0x18) is 0xffff
  g_find_slot_a = 1;
  g_find_slot_b = 0;
  Run(kIndex);
  EXPECT_EQ(g_ri_ref.size(), 1u) << "id low word is 0xffff: RefInitialize runs";
  g_ri_ref.clear();
  g_ref_id_lo = kRefIdLo;           // id low word 0x7788: not unset
  g_find_slot_a = 1;
  g_find_slot_b = kSlotUnset;       // slot B 0xffff alone: the stock does not test it
  Run(kIndex);
  EXPECT_TRUE(g_ri_ref.empty()) << "slot B is 0xffff, the id and slot A are set: RefInitialize does not run";
}

// Decision 10: flags bit 0 takes the key through the space transform; without it the key is the holder's key.
TEST_F(AttackFixture, Decision10FlagBit0SelectsTheKeySource) {
  g_find_flags = 1;
  Run(kIndex);
  ASSERT_EQ(g_asgt_space.size(), 1u) << "bit 0 set: the space transform is read";
  EXPECT_EQ(g_asgt_space[0], static_cast<void*>(space_));
  ASSERT_EQ(g_asfa_key.size(), 1u);
  EXPECT_EQ(g_asfa_key[0], kTransformLo) << "FindActor gets the transform's low word";

  g_asgt_space.clear();
  g_asfa_key.clear();
  g_find_flags = 0;
  Run(kIndex);
  EXPECT_TRUE(g_asgt_space.empty()) << "bit 0 clear: no space transform";
  ASSERT_EQ(g_asfa_key.size(), 1u);
  EXPECT_EQ(g_asfa_key[0], kHolderKey) << "FindActor gets the holder's key";
}

// Decision 11: no actor found: the comp is null, no lock is taken, the aim is the target.
TEST_F(AttackFixture, Decision11NoActorMeansNoCompAndNoLead) {
  g_find_actor = nullptr;
  Run(kIndex);
  EXPECT_EQ(g_asfa_space.size(), 1u) << "the lookup ran";
  EXPECT_TRUE(g_lock_ref.empty()) << "no comp, no lock";
  EXPECT_TRUE(g_valid_comp.empty()) << "no comp, no valid check";
  ASSERT_EQ(g_mtq_m.size(), 1u);
  EXPECT_NEAR(g_mtq_m[0][kForwardZ], 1.0f, kTolerance);
}

// Decision 12: an actor with a zero count is not found: no sort, no comp.
TEST_F(AttackFixture, Decision12ZeroCountIsNotFoundWithoutASort) {
  Control();
  Put<std::uint64_t>(actor_, kActorCountOffset, 0u);
  Run(kIndex);
  EXPECT_TRUE(g_sort_arr.empty()) << "no sort of an empty array";
  EXPECT_TRUE(g_valid_comp.empty()) << "not found: no comp";
  EXPECT_TRUE(g_next_actor_in.empty()) << "flags 0: the search does not step to another actor";
}

// Decision 13: a dirty array is sorted with the count, and the dirty bit is cleared.
TEST_F(AttackFixture, Decision13DirtyArrayIsSortedAndTheBitCleared) {
  Put<std::uint32_t>(actor_, kActorDirtyOffset, 1u);
  Run(kIndex);
  ASSERT_EQ(g_sort_arr.size(), 1u);
  EXPECT_EQ(g_sort_arr[0], static_cast<void*>(items_.data())) << "the sort gets the item array";
  EXPECT_EQ(g_sort_n[0], static_cast<std::uint64_t>(kItemCount)) << "and its count";
  EXPECT_NE(g_sort_a[0], nullptr);
  EXPECT_NE(g_sort_b[0], nullptr);
  EXPECT_EQ(Get<std::uint32_t>(actor_, kActorDirtyOffset) & 1u, 0u) << "the dirty bit is cleared";
}

// Decision 14: the sort leaves the array empty: not found.
TEST_F(AttackFixture, Decision14SortLeavingNoItemsIsNotFound) {
  Put<std::uint32_t>(actor_, kActorDirtyOffset, 1u);
  g_sort_empties = true;
  Run(kIndex);
  EXPECT_EQ(g_sort_arr.size(), 1u) << "the sort ran";
  EXPECT_TRUE(g_valid_comp.empty()) << "not found: no comp";
  EXPECT_TRUE(g_lock_ref.empty()) << "no comp, no lock";
}

// Decision 15, not tested (B008 7af): cannot be reached from the host model: no call sits between the paired checks, so no fake
// can change the value.

// Decision 16: keys 1, 2, 3 with want 3: the search finds index 2, whose comp is comps_[2].
TEST_F(AttackFixture, Decision16SearchFindsTheMatchingKeyAbove) {
  g_find_flags = 0;
  Run(kIndex);
  ASSERT_EQ(g_valid_comp.size(), 1u) << "resolved: the cached comp is checked";
  EXPECT_EQ(g_valid_comp[0], static_cast<void*>(comps_[kLit_2])) << "key 3 is at index 2";
}

// Decision 17: keys 1, 2, 3 with want 1: the search finds index 0.
TEST_F(AttackFixture, Decision17SearchFindsTheMatchingKeyBelow) {
  g_find_type_key = kKeyA;
  Run(kIndex);
  ASSERT_EQ(g_valid_comp.size(), 1u);
  EXPECT_EQ(g_valid_comp[0], static_cast<void*>(comps_[0])) << "key 1 is at index 0";
}

// Decision 18: keys 1, 3, 5 with want 4: no match, the search ends with the comp null.
TEST_F(AttackFixture, Decision18NoMatchEndsWithNullComp) {
  Control();
  SetActorItems({{kKeyA, comps_[0]}, {kKeyC, comps_[1]}, {kKeyD, comps_[kLit_2]}});
  g_find_type_key = kLit_4;
  Run(kIndex);
  EXPECT_TRUE(g_valid_comp.empty()) << "no comp";
  EXPECT_TRUE(g_lock_ref.empty()) << "no comp, no lock";
  EXPECT_TRUE(g_next_actor_in.empty()) << "flags 0: no step to another actor";
}

// Decision 19: a match whose value is null is treated as not found.
TEST_F(AttackFixture, Decision19MatchWithNullValueIsNotFound) {
  Control();
  SetActorItems({{kKeyNull, nullptr}});
  Put<std::uint64_t>(actor_, kActorCountOffset, 1u);
  g_find_type_key = kKeyNull;
  Run(kIndex);
  EXPECT_TRUE(g_valid_comp.empty()) << "the null value is not a comp";
  EXPECT_TRUE(g_lock_ref.empty());
}

// Decision 20: flags 2 (bit 1 set, bit 0 clear): the 0x1a8 slot is called with the comp, the key's high word, and c30 = -1; its
// result is the slot the valid check takes.
TEST_F(AttackFixture, Decision20FlagsWithBit1CallSlot1a8AndTakeItsSlot) {
  g_find_flags = kLit_2;
  g_is_valid = 1;
  Run(kIndex);
  ASSERT_EQ(g_vslot_comp.size(), 1u) << "the 0x1a8 slot runs once";
  EXPECT_EQ(g_vslot_comp[0], static_cast<void*>(comps_[kLit_2])) << "on the found comp (key 3, index 2)";
  EXPECT_EQ(g_vslot_keyhi[0], kRefIdLo) << "with the key's high word (the id from 0x1e0)";
  EXPECT_EQ(g_vslot_c30[0], kAllBits) << "c30 is -1";
  ASSERT_GE(g_valid_slot.size(), 1u);
  EXPECT_EQ(g_valid_slot[0], kSlotValue) << "the valid check takes the slot the 0x1a8 slot returned";
}

// Decision 21: flags bit 1 clear after a match: no 0x1a8 call, and the search's valid check does not run (the resolved one does).
TEST_F(AttackFixture, Decision21MatchWithBit1ClearSkipsSlot1a8AndSearchCheck) {
  g_find_flags = 0;
  g_is_valid = 1;
  Run(kIndex);
  EXPECT_TRUE(g_vslot_comp.empty()) << "flags 0: no 0x1a8 call";
  EXPECT_EQ(g_valid_comp.size(), 1u) << "only the resolved check runs";
}

// Decision 22: the search's valid check is nonzero: the search stops (no step to another actor).
TEST_F(AttackFixture, Decision22NonzeroValidCheckStopsTheSearch) {
  g_find_flags = kLit_2;
  g_is_valid = 1;
  Run(kIndex);
  EXPECT_TRUE(g_next_actor_in.empty()) << "the search stops: NextActor is not called";
  ASSERT_GE(g_valid_slot.size(), 1u);
  EXPECT_EQ(g_valid_slot[0], kSlotValue) << "the slot the check gets is slotCache";
}

// Decision 23: flags bit 1 set and no match: the search steps to the next actor; with flags 0 it does not.
TEST_F(AttackFixture, Decision23BitOneSetStepsToTheNextActorOnNoMatch) {
  SetActorItems({{kKeyA, comps_[0]}, {kKeyC, comps_[1]}, {kKeyD, comps_[kLit_2]}});
  g_find_type_key = kKeyMiss;
  g_find_flags = kLit_2;
  Run(kIndex);
  EXPECT_EQ(g_next_actor_in.size(), 1u) << "flags bit 1 set: NextActor is called";
  g_next_actor_in.clear();
  g_find_flags = 0;
  Run(kIndex);
  EXPECT_TRUE(g_next_actor_in.empty()) << "flags 0: NextActor is not called";
}

// Decision 24: NextActor returns 0: the search ends with the comp null.
TEST_F(AttackFixture, Decision24NextActorZeroEndsTheSearch) {
  SetActorItems({{kKeyA, comps_[0]}, {kKeyC, comps_[1]}, {kKeyD, comps_[kLit_2]}});
  g_find_type_key = kKeyMiss;
  g_find_flags = kLit_2;
  g_next_result = 0;
  Run(kIndex);
  EXPECT_EQ(g_next_actor_in.size(), 1u);
  EXPECT_TRUE(g_lock_ref.empty()) << "comp null: no lock";
}

// Decision 25: NextActor returns nonzero and writes a null actor: the comp is null.
TEST_F(AttackFixture, Decision25NullNextActorMeansNullComp) {
  SetActorItems({{kKeyA, comps_[0]}, {kKeyC, comps_[1]}, {kKeyD, comps_[kLit_2]}});
  g_find_type_key = kKeyMiss;
  g_find_flags = kLit_2;
  g_next_result = 1;
  g_next_actor = nullptr;
  Run(kIndex);
  EXPECT_EQ(g_next_actor_in.size(), 1u);
  EXPECT_TRUE(g_lock_ref.empty()) << "comp null: no lock";
  EXPECT_TRUE(g_valid_comp.empty());
}

// Decision 26: the space is null at the use: no lock, the aim is the target. (ResolveSpace returns null; the body checks the
// space again before it locks.)
TEST_F(AttackFixture, Decision26NullSpaceAtUseTakesNoLock) {
  g_resolve_space = nullptr;
  Run(kIndex);
  EXPECT_TRUE(g_lock_ref.empty()) << "space null: no lock";
  EXPECT_TRUE(g_valid_comp.empty());
  ASSERT_EQ(g_mtq_m.size(), 1u);
  EXPECT_NEAR(g_mtq_m[0][kForwardZ], 1.0f, kTolerance) << "aim = target";
}

// Decision 27: the comp is null at the use: no lock, the aim is the target. (The actor lookup finds nothing.)
TEST_F(AttackFixture, Decision27NullCompAtUseTakesNoLock) {
  g_find_actor = nullptr;
  Run(kIndex);
  EXPECT_TRUE(g_lock_ref.empty()) << "comp null: no lock";
  ASSERT_EQ(g_mtq_m.size(), 1u);
  EXPECT_NEAR(g_mtq_m[0][kForwardZ], 1.0f, kTolerance) << "aim = target";
}

// Decision 28: the valid check at the use is 0: the lock is taken once and there is no lead.
TEST_F(AttackFixture, Decision28InvalidCompAtUseLocksOnceAndDoesNotLead) {
  g_is_valid = 0;
  Run(kIndex);
  EXPECT_EQ(g_lock_ref.size(), 1u) << "the lock is taken once, before the check";
  ASSERT_EQ(g_mtq_m.size(), 1u);
  EXPECT_NEAR(g_mtq_m[0][kForwardZ], 1.0f, kTolerance) << "no lead: aim = target";
}

// Decision 29: the lead. Velocity (3,4,0) with |v|^2 = 25 > 1 leads the target by half its unit velocity: aim (10.3, 0.4, 0).
// Velocity (0,1,0) with |v|^2 = 1 is not > 1: no lead. A NaN velocity is not > 1: no lead.
TEST_F(AttackFixture, Decision29LeadOnlyWhenSquaredSpeedIsAboveOne) {
  g_is_valid = 1;
  g_target_pos[0] = kLeadTargetX;
  g_target_pos[1] = 0.0f;
  g_target_pos[kLit_2] = 0.0f;
  SetVelocity(kLeadSpeedX, kLeadSpeedY, 0.0f);
  Run(kIndex);
  ASSERT_EQ(g_mtq_m.size(), 1u);
  const float aim_x = kLeadTargetX + kLeadHalf * (kLeadSpeedX / kLeadLength);
  const float aim_y = kLeadHalf * (kLeadSpeedY / kLeadLength);
  const float len = std::sqrt(aim_x * aim_x + aim_y * aim_y);
  EXPECT_NEAR(g_mtq_m[0][kForwardX], aim_x / len, kTolerance) << "lead along +X";
  EXPECT_NEAR(g_mtq_m[0][kForwardY], aim_y / len, kTolerance) << "lead along +Y";

  g_mtq_m.clear();
  // Unit speed along +Y: a lead (were the test >= instead of >) would tilt the aim toward +Y and show in forward Y.
  SetVelocity(0.0f, 1.0f, 0.0f);
  Run(kIndex);
  ASSERT_EQ(g_mtq_m.size(), 1u);
  EXPECT_NEAR(g_mtq_m[0][kForwardX], 1.0f, kTolerance) << "|v|^2 = 1: no lead";
  EXPECT_NEAR(g_mtq_m[0][kForwardY], 0.0f, kTolerance) << "|v|^2 = 1: no lead toward +Y";

  g_mtq_m.clear();
  SetVelocity(std::numeric_limits<float>::quiet_NaN(), 0.0f, 0.0f);
  Run(kIndex);
  ASSERT_EQ(g_mtq_m.size(), 1u);
  EXPECT_NEAR(g_mtq_m[0][kForwardX], 1.0f, kTolerance) << "NaN velocity: no lead";
}

// Decision 30: the clock holder's clock is null: the global clock is read, and its dt is the one the timer takes.
TEST_F(AttackFixture, Decision30NullClockUsesTheGlobalClock) {
  StorePointer(clock_holder_, kClockHolderClockOffset, nullptr);
  Run(kIndex);
  EXPECT_EQ(g_clock_calls.size(), 1u) << "the global clock is read once";
  EXPECT_FLOAT_EQ(TimerOf(kRow), kStartTimer + kDt) << "the timer takes the global clock's dt";
}

// Decision 31: the shot. A timer at or above the interval fires along forward * speed and resets; below it, it does not.
TEST_F(AttackFixture, Decision31TimerAtIntervalFiresAndResets) {
  SetRecord(kRow, 1, kPrevTimer, kInterval, kSpeed);
  Run(kIndex);
  ASSERT_EQ(g_fire_self.size(), 1u) << "timer 0.9 + dt 0.25 >= interval 1.0: fires";
  EXPECT_EQ(g_fire_self[0], static_cast<void*>(self_));
  EXPECT_EQ(g_fire_index[0], kIndex);
  EXPECT_NEAR(g_fire_vel[0].x, 0.0f, kTolerance);
  EXPECT_NEAR(g_fire_vel[0].y, 0.0f, kTolerance);
  EXPECT_NEAR(g_fire_vel[0].z, kSpeed, kTolerance) << "forward (0,0,1) * speed 2";
  EXPECT_EQ(g_fire_zero[0], 0u);
  EXPECT_FLOAT_EQ(TimerOf(kRow), 0.0f) << "the timer is reset";

  SetRecord(kRow, 1, kHalfTimer, kInterval, kSpeed);
  g_fire_self.clear(); g_fire_index.clear(); g_fire_vel.clear(); g_fire_zero.clear();
  Run(kIndex);
  EXPECT_TRUE(g_fire_self.empty()) << "timer 0.5 + 0.25 < 1.0: no shot";
  EXPECT_FLOAT_EQ(TimerOf(kRow), kTimerAfter) << "the timer keeps the dt";

  SetRecord(kRow, 1, std::numeric_limits<float>::quiet_NaN(), kInterval, kSpeed);
  g_fire_self.clear();
  Run(kIndex);
  EXPECT_TRUE(g_fire_self.empty()) << "a NaN timer does not fire";

  // The edge: 0.75 + 0.25 is exactly the interval, and the body fires at equality (jc skips only below it).
  SetRecord(kRow, 1, kTimerAfter, kInterval, kSpeed);
  g_fire_self.clear();
  Run(kIndex);
  EXPECT_EQ(g_fire_self.size(), 1u) << "a timer exactly at the interval fires";
}

// --- beyond the NOTES list, from the body ----------------------------------------------------------------------------------

// The record is the one the index's low 16 bits name, for every single bit of the index (and the all-bits index): a mask,
// a shift or a stride that loses a bit leaves the record inactive and fails the named case for that bit.
TEST_F(AttackFixture, EveryBitOfTheIndexSelectsItsRecord) {
  for (std::size_t bit = 0; bit < kBitsOfIndex; ++bit) {
    SCOPED_TRACE(::testing::Message() << "index bit " << bit);
    const auto index = static_cast<std::uint32_t>(std::uint32_t{1} << bit);
    MapIndex(index, kRow);
    Put<float>(Record(kRow), kRecordTimerOffset, kStartTimer);
    Run(index);
    EXPECT_FLOAT_EQ(TimerOf(kRow), kDt) << "the record was selected and its timer advanced";
  }
  MapIndex(kIndexAllBits, kRow);
  Put<float>(Record(kRow), kRecordTimerOffset, kStartTimer);
  Run(kIndexAllBits);
  EXPECT_FLOAT_EQ(TimerOf(kRow), kDt) << "the all-bits index selects the record too";
}

// The calls get the body's own values: the 0x1e0 slot is called with the system and the target id; the 0x140198c40 call gets
// the callback, the aux id and the default vector; the transforms get the target and the drone's own handle. The fakes record
// each call in its own vector; no case here asserts the order between two calls.
TEST_F(AttackFixture, CallsGetTheRecordsOwnValues) {
  Run(kIndex);
  ASSERT_EQ(g_gfn_callback.size(), 1u);
  EXPECT_EQ(g_gfn_callback[0], reinterpret_cast<void*>(&Fn_140467be0)) << "the callback is 0x140467be0";
  EXPECT_EQ(g_gfn_id[0], kAuxId) << "the aux id at +0x84";
  EXPECT_EQ(g_gfn_owner[0], static_cast<void*>(owner_));
  EXPECT_EQ(g_gfn_a[0], static_cast<void*>(owner_holder_ + kOwnerQueueOffset)) << "a is owner+0x80+0x170";
  EXPECT_FLOAT_EQ(g_gfn_io[0].x, g_vec_1420a27c0.x) << "the default vector's x";
  EXPECT_FLOAT_EQ(g_gfn_io[0].z, g_vec_1420a27c0.z) << "the default vector's z";
  ASSERT_EQ(g_gtt_id.size(), 1u);
  EXPECT_EQ(g_gtt_id[0], kTargetId) << "the target transform by the target id";
  EXPECT_EQ(g_gtt_sys[0], static_cast<void*>(sys_));
  ASSERT_EQ(g_gt_handle.size(), 1u);
  EXPECT_EQ(g_gt_handle[0], kSelfHandle) << "the own transform by the drone's handle";
  EXPECT_EQ(g_gt_xsys[0], static_cast<void*>(xform_sys_));
  ASSERT_EQ(g_sr_handle.size(), 1u);
  EXPECT_EQ(g_sr_handle[0], kSelfHandle) << "the rotation is set on the drone's handle";
  EXPECT_EQ(g_sr_xsys[0], static_cast<void*>(xform_sys_));
  ASSERT_EQ(g_vref_id.size(), 1u);
  EXPECT_EQ(g_vref_id[0], kTargetId) << "the 0x1e0 slot gets the target id";
}

// The body's stack ref (NodeRef) is node 100895213's ComponentRef: rsp+0x50..rsp+0xa8, with each field at the offset the
// listing reads or writes it. A body field that moves or changes width fails here by name.
TEST(AttackTargetNode, NodeRefLayoutIsTheNodesComponentRef) {
  constexpr std::size_t kNodeRefBytes = 0x58;       // rsp+0x50..rsp+0xa8
  constexpr std::size_t kTypeKeyOffset = 0x10;      // rsp+0x60, the binary-search key
  constexpr std::size_t kIdLoOffset = 0x18;         // rsp+0x68, tested at 0x140cafbbb
  constexpr std::size_t kIdMidOffset = 0x1a;        // rsp+0x6a
  constexpr std::size_t kIdHiOffset = 0x1e;         // rsp+0x6e
  constexpr std::size_t kSlotAOffset = 0x20;        // rsp+0x70
  constexpr std::size_t kSlotBOffset = 0x22;        // rsp+0x72
  constexpr std::size_t kFlagsOffset = 0x24;        // rsp+0x74
  constexpr std::size_t kGenerationOffset = 0x38;   // rbp-0x78
  constexpr std::size_t kCompOffset = 0x40;         // rbp-0x70
  constexpr std::size_t kSlotCacheOffset = 0x48;    // rbp-0x68
  constexpr std::size_t kLockOffset = 0x4c;         // rbp-0x64
  constexpr std::size_t kLockPtrOffset = 0x50;      // rbp-0x60
  EXPECT_EQ(sizeof(NodeRef), kNodeRefBytes);
  EXPECT_EQ(offsetof(NodeRef, typeKey), kTypeKeyOffset);
  EXPECT_EQ(offsetof(NodeRef, idLo), kIdLoOffset);
  EXPECT_EQ(offsetof(NodeRef, idMid), kIdMidOffset);
  EXPECT_EQ(offsetof(NodeRef, idHi), kIdHiOffset);
  EXPECT_EQ(offsetof(NodeRef, slotA), kSlotAOffset);
  EXPECT_EQ(offsetof(NodeRef, slotB), kSlotBOffset);
  EXPECT_EQ(offsetof(NodeRef, flags), kFlagsOffset);
  EXPECT_EQ(offsetof(NodeRef, generation), kGenerationOffset);
  EXPECT_EQ(offsetof(NodeRef, comp), kCompOffset);
  EXPECT_EQ(offsetof(NodeRef, slotCache), kSlotCacheOffset);
  EXPECT_EQ(offsetof(NodeRef, lock), kLockOffset);
  EXPECT_EQ(offsetof(NodeRef, lockPtr), kLockPtrOffset);
}

}  // namespace
