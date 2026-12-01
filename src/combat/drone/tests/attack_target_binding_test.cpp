// Tests for the PC binding of AttackTarget (src/runtime/combat/bindings/attack_target.cpp). The binding includes the body
// (src/combat/drone/attack_target.cpp, UNPROVEN) and defines what the body calls and reads: the fifteen game callees at their
// PC addresses, the module data g_vec_1420a27c0, and the stand-ins that answer while nothing is resolved. Nothing installs the
// binding. These cases prove the address table against the PC call graph, the resolution through the module base, the module
// data read at its RVA, each thunk's forwarding to its own callee, and the stand-in answers. The body's own behaviour is tested
// by attack_target_test.cpp.
#include "runtime/combat/bindings/attack_target.cpp"

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string_view>
#include <vector>

#include "combat/drone/drone_observer_targets.h"

namespace bat = nevr_combat::binding_attack_target;

namespace {

// ---- the PC addresses, as the PC call graph gives them (written here, not copied from the binding) ----------------------------
constexpr std::uint64_t kVaImageBase = 0x140000000ULL;
constexpr std::uint64_t kVaAttackTarget = 0x140caf9b0ULL;
constexpr std::uint64_t kVaGameVec = 0x1420a27c0ULL;
constexpr std::uint64_t kRvaGameVec = 0x20a27c0ULL;
// BULLET_DAMAGE (src/runtime/combat/bindings/drone_observers.cpp, kBulletDamageVa): the body does not call it.
constexpr std::uint64_t kVaBulletDamageNotCalled = 0x140cc02f0ULL;
// Fn_140467be0: the callback the body passes to Fn_140198c40 (body line 114). The game calls that pointer, at once or from its
// deferred queue, and the game's own function at this VA writes the component's floats; the binding's stub does not
// (KNOWN-WRONG #2859). The callee table must not hold it, because it is a callback the game calls, not a callee of the body.
constexpr std::uint64_t kVaCallback = 0x140467be0ULL;

struct ReadCallee {
  std::uint64_t va;
  const char* name;
};
constexpr std::uint64_t kVaFn140198c40 = 0x140198c40ULL;
constexpr std::uint64_t kVaGetTargetTransform = 0x140d5fe40ULL;
constexpr std::uint64_t kVaGetTransform = 0x1403c4470ULL;
constexpr std::uint64_t kVaResolveSpace = 0x1400da1c0ULL;
constexpr std::uint64_t kVaFindComponentWithRef = 0x140169e30ULL;
constexpr std::uint64_t kVaRefInitialize = 0x14011c680ULL;
constexpr std::uint64_t kVaActorSpaceGetTransform = 0x1404eb4c0ULL;
constexpr std::uint64_t kVaActorSpaceFindActor = 0x1404f3570ULL;
constexpr std::uint64_t kVaSortedArraySort = 0x1400d1660ULL;
constexpr std::uint64_t kVaNextActor = 0x140363600ULL;
constexpr std::uint64_t kVaNodeRefLock = 0x14011c8a0ULL;
constexpr std::uint64_t kVaMatrixToQuat = 0x1401e6500ULL;
constexpr std::uint64_t kVaSetRotation = 0x1402f00a0ULL;
constexpr std::uint64_t kVaGetClock = 0x1404f3950ULL;
constexpr std::uint64_t kVaFireProjectile = 0x140ce2550ULL;

// The fifteen callees, in the order the body's declarations list them.
constexpr std::size_t kCalleeTotal = 15;
constexpr std::array<ReadCallee, kCalleeTotal> kReadCallees = {{
    {kVaFn140198c40, "Fn_140198c40"},
    {kVaGetTargetTransform, "GetTargetTransform_140d5fe40"},
    {kVaGetTransform, "GetTransform_1403c4470"},
    {kVaResolveSpace, "ResolveSpace_1400da1c0"},
    {kVaFindComponentWithRef, "FindComponentWithRef_140169e30"},
    {kVaRefInitialize, "RefInitialize_14011c680"},
    {kVaActorSpaceGetTransform, "ActorSpaceGetTransform_1404eb4c0"},
    {kVaActorSpaceFindActor, "ActorSpaceFindActor_1404f3570"},
    {kVaSortedArraySort, "SortedArraySort_1400d1660"},
    {kVaNextActor, "NextActor_140363600"},
    {kVaNodeRefLock, "NodeRefLock_14011c8a0"},
    {kVaMatrixToQuat, "MatrixToQuat_1401e6500"},
    {kVaSetRotation, "SetRotation_1402f00a0"},
    {kVaGetClock, "GetClock_1404f3950"},
    {kVaFireProjectile, "FireProjectile_140ce2550"},
}};

// Fake module base: an integer that is never dereferenced, so the resolution is checked as arithmetic only.
constexpr std::uintptr_t kFakeModuleBase = 0x70000000u;
// The offset of the frame timer the body reads from the clock object (the body's at<float>(clock, 0x3c)).
constexpr std::size_t kClockDtOffset = 0x3c;
// The clock object a resolved GetClock returns in the fake: large enough for the timer the body reads.
unsigned char g_fake_game_clock[kClockDtOffset + sizeof(float)] = {};

void* FakeGetClock() { return g_fake_game_clock; }

// ---- one fake per callee: each records its own calls and its first two arguments in its own record ------------------------
struct CallRecord {
  int calls = 0;
  std::uintptr_t arg0 = 0;
  std::uintptr_t arg1 = 0;
};
CallRecord g_rec_fn140198c40;
CallRecord g_rec_get_target_transform;
CallRecord g_rec_get_transform;
CallRecord g_rec_resolve_space;
CallRecord g_rec_find_component_with_ref;
CallRecord g_rec_ref_initialize;
CallRecord g_rec_actor_space_get_transform;
CallRecord g_rec_actor_space_find_actor;
CallRecord g_rec_sorted_array_sort;
CallRecord g_rec_next_actor;
CallRecord g_rec_node_ref_lock;
CallRecord g_rec_matrix_to_quat;
CallRecord g_rec_set_rotation;
CallRecord g_rec_get_clock;
CallRecord g_rec_fire_projectile;

void FakeFn140198c40(void* a, void* owner, void* callback, uint32_t id, bat::Vec3* io) {
  (void)callback;
  (void)id;
  (void)io;
  g_rec_fn140198c40.calls += 1;
  g_rec_fn140198c40.arg0 = reinterpret_cast<std::uintptr_t>(a);
  g_rec_fn140198c40.arg1 = reinterpret_cast<std::uintptr_t>(owner);
}
void FakeGetTargetTransform(void* sys, bat::XForm* out, uint32_t id) {
  (void)out;
  (void)id;
  g_rec_get_target_transform.calls += 1;
  g_rec_get_target_transform.arg0 = reinterpret_cast<std::uintptr_t>(sys);
}
void FakeGetTransform(void* xformSys, bat::XForm* out, uint32_t handle) {
  (void)out;
  (void)handle;
  g_rec_get_transform.calls += 1;
  g_rec_get_transform.arg0 = reinterpret_cast<std::uintptr_t>(xformSys);
}
void* FakeResolveSpace(void* holder) {
  g_rec_resolve_space.calls += 1;
  g_rec_resolve_space.arg0 = reinterpret_cast<std::uintptr_t>(holder);
  return nullptr;
}
void FakeFindComponentWithRef(bat::NodeRef* ref, void* holder, uint64_t id, int64_t m1) {
  (void)ref;
  (void)m1;
  g_rec_find_component_with_ref.calls += 1;
  g_rec_find_component_with_ref.arg0 = reinterpret_cast<std::uintptr_t>(holder);
  g_rec_find_component_with_ref.arg1 = static_cast<std::uintptr_t>(id);
}
void FakeRefInitialize(bat::NodeRef* ref) {
  g_rec_ref_initialize.calls += 1;
  g_rec_ref_initialize.arg0 = reinterpret_cast<std::uintptr_t>(ref);
}
bat::Key16* FakeActorSpaceGetTransform(void* space, void* scratch, bat::Key16* key) {
  (void)scratch;
  g_rec_actor_space_get_transform.calls += 1;
  g_rec_actor_space_get_transform.arg0 = reinterpret_cast<std::uintptr_t>(space);
  g_rec_actor_space_get_transform.arg1 = reinterpret_cast<std::uintptr_t>(key);
  return key;
}
void* FakeActorSpaceFindActor(void* space, uint64_t keyLo) {
  g_rec_actor_space_find_actor.calls += 1;
  g_rec_actor_space_find_actor.arg0 = reinterpret_cast<std::uintptr_t>(space);
  g_rec_actor_space_find_actor.arg1 = static_cast<std::uintptr_t>(keyLo);
  return nullptr;
}
void FakeSortedArraySort(void* arr, uint64_t n, uint8_t* a, uint8_t* b) {
  (void)a;
  (void)b;
  g_rec_sorted_array_sort.calls += 1;
  g_rec_sorted_array_sort.arg0 = reinterpret_cast<std::uintptr_t>(arr);
  g_rec_sorted_array_sort.arg1 = static_cast<std::uintptr_t>(n);
}
int FakeNextActor(void** actorInOut, uint64_t* keyHi) {
  g_rec_next_actor.calls += 1;
  g_rec_next_actor.arg0 = reinterpret_cast<std::uintptr_t>(actorInOut);
  g_rec_next_actor.arg1 = reinterpret_cast<std::uintptr_t>(keyHi);
  return 0;
}
void FakeNodeRefLock(bat::NodeRef* ref) {
  g_rec_node_ref_lock.calls += 1;
  g_rec_node_ref_lock.arg0 = reinterpret_cast<std::uintptr_t>(ref);
}
void FakeMatrixToQuat(bat::Quat* out, const float* m3x3) {
  g_rec_matrix_to_quat.calls += 1;
  g_rec_matrix_to_quat.arg0 = reinterpret_cast<std::uintptr_t>(out);
  g_rec_matrix_to_quat.arg1 = reinterpret_cast<std::uintptr_t>(m3x3);
}
void FakeSetRotation(void* xformSys, uint32_t handle, const bat::Quat* q) {
  g_rec_set_rotation.calls += 1;
  g_rec_set_rotation.arg0 = reinterpret_cast<std::uintptr_t>(xformSys);
  g_rec_set_rotation.arg1 = static_cast<std::uintptr_t>(handle);
  (void)q;
}
void* FakeGetClockRecorded() {
  g_rec_get_clock.calls += 1;
  return g_fake_game_clock;
}
void FakeFireProjectile(void* self, uint32_t index, const bat::Vec3* vel, uint32_t zero) {
  (void)vel;
  (void)zero;
  g_rec_fire_projectile.calls += 1;
  g_rec_fire_projectile.arg0 = reinterpret_cast<std::uintptr_t>(self);
  g_rec_fire_projectile.arg1 = static_cast<std::uintptr_t>(index);
}

// Every fake's record, in callee order, so a case can assert that exactly one was called.
std::array<CallRecord*, kCalleeTotal> AllRecords() {
  return {{&g_rec_fn140198c40, &g_rec_get_target_transform, &g_rec_get_transform, &g_rec_resolve_space,
           &g_rec_find_component_with_ref, &g_rec_ref_initialize, &g_rec_actor_space_get_transform,
           &g_rec_actor_space_find_actor, &g_rec_sorted_array_sort, &g_rec_next_actor, &g_rec_node_ref_lock,
           &g_rec_matrix_to_quat, &g_rec_set_rotation, &g_rec_get_clock, &g_rec_fire_projectile}};
}

// Resolves every callee to its fake, as a module with all fifteen functions would.
void ResolveAllToFakes() {
  bat::g_pc.address[bat::kCalleeFn140198c40] = reinterpret_cast<std::uintptr_t>(&FakeFn140198c40);
  bat::g_pc.address[bat::kCalleeGetTargetTransform] = reinterpret_cast<std::uintptr_t>(&FakeGetTargetTransform);
  bat::g_pc.address[bat::kCalleeGetTransform] = reinterpret_cast<std::uintptr_t>(&FakeGetTransform);
  bat::g_pc.address[bat::kCalleeResolveSpace] = reinterpret_cast<std::uintptr_t>(&FakeResolveSpace);
  bat::g_pc.address[bat::kCalleeFindComponentWithRef] = reinterpret_cast<std::uintptr_t>(&FakeFindComponentWithRef);
  bat::g_pc.address[bat::kCalleeRefInitialize] = reinterpret_cast<std::uintptr_t>(&FakeRefInitialize);
  bat::g_pc.address[bat::kCalleeActorSpaceGetTransform] = reinterpret_cast<std::uintptr_t>(&FakeActorSpaceGetTransform);
  bat::g_pc.address[bat::kCalleeActorSpaceFindActor] = reinterpret_cast<std::uintptr_t>(&FakeActorSpaceFindActor);
  bat::g_pc.address[bat::kCalleeSortedArraySort] = reinterpret_cast<std::uintptr_t>(&FakeSortedArraySort);
  bat::g_pc.address[bat::kCalleeNextActor] = reinterpret_cast<std::uintptr_t>(&FakeNextActor);
  bat::g_pc.address[bat::kCalleeNodeRefLock] = reinterpret_cast<std::uintptr_t>(&FakeNodeRefLock);
  bat::g_pc.address[bat::kCalleeMatrixToQuat] = reinterpret_cast<std::uintptr_t>(&FakeMatrixToQuat);
  bat::g_pc.address[bat::kCalleeSetRotation] = reinterpret_cast<std::uintptr_t>(&FakeSetRotation);
  bat::g_pc.address[bat::kCalleeGetClock] = reinterpret_cast<std::uintptr_t>(&FakeGetClockRecorded);
  bat::g_pc.address[bat::kCalleeFireProjectile] = reinterpret_cast<std::uintptr_t>(&FakeFireProjectile);
}

// Asserts that exactly the record at `index` was called, once, and every other record was not.
void ExpectOnlyCalled(std::size_t index) {
  auto records = AllRecords();
  for (std::size_t i = 0; i < records.size(); ++i) {
    SCOPED_TRACE(kReadCallees[i].name);
    EXPECT_EQ(records[i]->calls, i == index ? 1 : 0);
  }
}

// Distinct argument values, so a swapped argument is a failed case.
constexpr std::uintptr_t kArgA = 0x1111u;
constexpr std::uintptr_t kArgB = 0x2222u;
constexpr std::uintptr_t kArgC = 0x3333u;
// The m1 argument FindComponentWithRef_140169e30 is given in its case, and the dt the clock case starts from.
constexpr std::int64_t kArgM1 = -1;
constexpr float kDtSentinel = -1.0f;

// Literals the cases share: a handle, an index, a poison byte pattern, a key count, the vector and matrix sizes.
constexpr std::uint32_t kHandle = 3u;
constexpr std::uint32_t kIndex = 7u;
constexpr std::uint32_t kZeroWord = 0u;
constexpr std::size_t kScratchKeys = 6;
constexpr unsigned char kPoisonA = 0xABu;
constexpr unsigned char kPoisonB = 0xCDu;
constexpr std::size_t kVecCount = 3;
constexpr std::size_t kMatrixCells = 9;

class AttackTargetBinding : public ::testing::Test {
 protected:
  void SetUp() override { Reset(); }
  void TearDown() override { Reset(); }

 private:
  static void Reset() {
    bat::g_pc = bat::PcCallees{};
    bat::g_vec_1420a27c0 = bat::Vec3{};
    bat::g_clock_standin[0] = 0;
    for (CallRecord* record : AllRecords()) {
      *record = CallRecord{};
    }
  }
};

// ---- the address table ----------------------------------------------------------------------------------------------------------

TEST_F(AttackTargetBinding, AddressTableMatchesTheCalleesReadFromThePcBinary) {
  ASSERT_EQ(bat::kPcCallees.size(), kReadCallees.size());
  for (std::size_t i = 0; i < kReadCallees.size(); ++i) {
    SCOPED_TRACE(kReadCallees[i].name);
    EXPECT_EQ(bat::kImageBase + bat::kPcCallees[i].rva, kReadCallees[i].va);
    EXPECT_STREQ(bat::kPcCallees[i].name, kReadCallees[i].name);
  }
}

TEST_F(AttackTargetBinding, TableHoldsNeitherBulletDamageNorTheCallbackOnly) {
  for (std::size_t i = 0; i < bat::kPcCallees.size(); ++i) {
    SCOPED_TRACE(bat::kPcCallees[i].name);
    EXPECT_NE(bat::kImageBase + bat::kPcCallees[i].rva, kVaBulletDamageNotCalled);
    EXPECT_NE(bat::kImageBase + bat::kPcCallees[i].rva, kVaCallback);
  }
}

TEST_F(AttackTargetBinding, ImageBaseAndBodyVaAgreeWithTheObserverPin) {
  EXPECT_EQ(bat::kImageBase, kVaImageBase);
  EXPECT_EQ(bat::kAttackTargetVa, nevr_combat_drone_observers::kAttackTargetVa);
  EXPECT_EQ(bat::kAttackTargetVa, kVaAttackTarget);
}

// ---- resolution through the module base ------------------------------------------------------------------------------------------

TEST_F(AttackTargetBinding, CalleesResolveThroughTheModuleBase) {
  bat::ResolveCallees(kFakeModuleBase);
  EXPECT_EQ(bat::g_pc.module_base, kFakeModuleBase);
  for (std::size_t i = 0; i < kReadCallees.size(); ++i) {
    SCOPED_TRACE(kReadCallees[i].name);
    EXPECT_EQ(bat::g_pc.address[i], kFakeModuleBase + (kReadCallees[i].va - kVaImageBase));
  }
}

TEST_F(AttackTargetBinding, GameVecIsAtItsRvaAboveTheModuleBase) {
  EXPECT_EQ(bat::kGameVecRva, kRvaGameVec);
  EXPECT_EQ(bat::kGameVecVa, kVaGameVec);
  EXPECT_EQ(bat::ResolveAddress(kFakeModuleBase, bat::kGameVecRva), kFakeModuleBase + kRvaGameVec);
}

// ---- g_vec_1420a27c0 is read from game memory at each refresh, never a constant ----------------------------------------------------

// Floats around the module data, distinct from the values it holds, so a read from a shifted address fails a named case.
constexpr float kVecFirst[kVecCount] = {1.5f, 2.5f, 3.5f};
constexpr float kVecSecond[kVecCount] = {4.5f, 5.5f, 6.5f};
// The index of the z component in the three-float vectors above.
constexpr std::size_t kAxisZ = 2;
constexpr float kDecoyBefore = 91.0f;
constexpr float kDecoyAfter = 92.0f;
constexpr std::size_t kFloatBytes = sizeof(float);

TEST_F(AttackTargetBinding, RefreshGameVecReadsTwelveBytesAtTheModuleBasePlusRva) {
  // A real buffer as large as the module's data offset plus the three floats, so the read is of real memory.
  std::vector<unsigned char> module(kRvaGameVec + kVecCount * kFloatBytes + kFloatBytes, 0);
  const std::uintptr_t base = reinterpret_cast<std::uintptr_t>(module.data());
  std::memcpy(module.data() + kRvaGameVec - kFloatBytes, &kDecoyBefore, kFloatBytes);
  std::memcpy(module.data() + kRvaGameVec, kVecFirst, sizeof kVecFirst);
  std::memcpy(module.data() + kRvaGameVec + kVecCount * kFloatBytes, &kDecoyAfter, kFloatBytes);

  bat::RefreshGameVec(base);
  EXPECT_EQ(bat::g_vec_1420a27c0.x, kVecFirst[0]);
  EXPECT_EQ(bat::g_vec_1420a27c0.y, kVecFirst[1]);
  EXPECT_EQ(bat::g_vec_1420a27c0.z, kVecFirst[kAxisZ]);
}

TEST_F(AttackTargetBinding, RefreshGameVecIsReadAgainAtEachRefresh) {
  std::vector<unsigned char> module(kRvaGameVec + kVecCount * kFloatBytes, 0);
  const std::uintptr_t base = reinterpret_cast<std::uintptr_t>(module.data());
  std::memcpy(module.data() + kRvaGameVec, kVecFirst, sizeof kVecFirst);
  bat::RefreshGameVec(base);
  EXPECT_EQ(bat::g_vec_1420a27c0.x, kVecFirst[0]);

  std::memcpy(module.data() + kRvaGameVec, kVecSecond, sizeof kVecSecond);
  bat::RefreshGameVec(base);
  EXPECT_EQ(bat::g_vec_1420a27c0.x, kVecSecond[0]);
  EXPECT_EQ(bat::g_vec_1420a27c0.y, kVecSecond[1]);
  EXPECT_EQ(bat::g_vec_1420a27c0.z, kVecSecond[kAxisZ]);
}

TEST_F(AttackTargetBinding, RefreshGameVecFromCopiesEachCallNotAConstant) {
  bat::RefreshGameVecFrom(kVecFirst);
  EXPECT_EQ(bat::g_vec_1420a27c0.x, kVecFirst[0]);
  EXPECT_EQ(bat::g_vec_1420a27c0.y, kVecFirst[1]);
  EXPECT_EQ(bat::g_vec_1420a27c0.z, kVecFirst[kAxisZ]);
  bat::RefreshGameVecFrom(kVecSecond);
  EXPECT_EQ(bat::g_vec_1420a27c0.x, kVecSecond[0]);
  EXPECT_EQ(bat::g_vec_1420a27c0.y, kVecSecond[1]);
  EXPECT_EQ(bat::g_vec_1420a27c0.z, kVecSecond[kAxisZ]);
}

// ---- each thunk forwards to its own callee, and only to it -----------------------------------------------------------------------

TEST_F(AttackTargetBinding, Fn140198c40ForwardsToItsCallee) {
  ResolveAllToFakes();
  bat::Vec3 io{};
  bat::Fn_140198c40(reinterpret_cast<void*>(kArgA), reinterpret_cast<void*>(kArgB), nullptr, kIndex, &io);
  ExpectOnlyCalled(bat::kCalleeFn140198c40);
  EXPECT_EQ(g_rec_fn140198c40.arg0, kArgA);
  EXPECT_EQ(g_rec_fn140198c40.arg1, kArgB);
}

TEST_F(AttackTargetBinding, GetTargetTransformForwardsToItsCallee) {
  ResolveAllToFakes();
  bat::XForm out{};
  bat::GetTargetTransform_140d5fe40(reinterpret_cast<void*>(kArgA), &out, kHandle);
  ExpectOnlyCalled(bat::kCalleeGetTargetTransform);
  EXPECT_EQ(g_rec_get_target_transform.arg0, kArgA);
}

TEST_F(AttackTargetBinding, GetTransformForwardsToItsCallee) {
  ResolveAllToFakes();
  bat::XForm out{};
  bat::GetTransform_1403c4470(reinterpret_cast<void*>(kArgB), &out, kHandle);
  ExpectOnlyCalled(bat::kCalleeGetTransform);
  EXPECT_EQ(g_rec_get_transform.arg0, kArgB);
}

TEST_F(AttackTargetBinding, ResolveSpaceForwardsToItsCallee) {
  ResolveAllToFakes();
  int holder = 0;
  bat::ResolveSpace_1400da1c0(&holder);
  ExpectOnlyCalled(bat::kCalleeResolveSpace);
  EXPECT_EQ(g_rec_resolve_space.arg0, reinterpret_cast<std::uintptr_t>(&holder));
}

TEST_F(AttackTargetBinding, FindComponentWithRefForwardsToItsCallee) {
  ResolveAllToFakes();
  bat::NodeRef ref{};
  int holder = 0;
  bat::FindComponentWithRef_140169e30(&ref, &holder, kArgC, kArgM1);
  ExpectOnlyCalled(bat::kCalleeFindComponentWithRef);
  EXPECT_EQ(g_rec_find_component_with_ref.arg0, reinterpret_cast<std::uintptr_t>(&holder));
  EXPECT_EQ(g_rec_find_component_with_ref.arg1, kArgC);
}

TEST_F(AttackTargetBinding, RefInitializeForwardsToItsCallee) {
  ResolveAllToFakes();
  bat::NodeRef ref{};
  bat::RefInitialize_14011c680(&ref);
  ExpectOnlyCalled(bat::kCalleeRefInitialize);
  EXPECT_EQ(g_rec_ref_initialize.arg0, reinterpret_cast<std::uintptr_t>(&ref));
}

TEST_F(AttackTargetBinding, ActorSpaceGetTransformForwardsToItsCallee) {
  ResolveAllToFakes();
  int space = 0;
  bat::Key16 key{kArgA, kArgB};
  bat::Key16 scratch[kScratchKeys] = {};
  bat::ActorSpaceGetTransform_1404eb4c0(&space, scratch, &key);
  ExpectOnlyCalled(bat::kCalleeActorSpaceGetTransform);
  EXPECT_EQ(g_rec_actor_space_get_transform.arg0, reinterpret_cast<std::uintptr_t>(&space));
  EXPECT_EQ(g_rec_actor_space_get_transform.arg1, reinterpret_cast<std::uintptr_t>(&key));
}

TEST_F(AttackTargetBinding, ActorSpaceFindActorForwardsToItsCallee) {
  ResolveAllToFakes();
  int space = 0;
  bat::ActorSpaceFindActor_1404f3570(&space, kArgC);
  ExpectOnlyCalled(bat::kCalleeActorSpaceFindActor);
  EXPECT_EQ(g_rec_actor_space_find_actor.arg0, reinterpret_cast<std::uintptr_t>(&space));
  EXPECT_EQ(g_rec_actor_space_find_actor.arg1, kArgC);
}

TEST_F(AttackTargetBinding, SortedArraySortForwardsToItsCallee) {
  ResolveAllToFakes();
  int arr = 0;
  std::uint8_t a = 0;
  std::uint8_t b = 0;
  bat::SortedArraySort_1400d1660(&arr, kArgB, &a, &b);
  ExpectOnlyCalled(bat::kCalleeSortedArraySort);
  EXPECT_EQ(g_rec_sorted_array_sort.arg0, reinterpret_cast<std::uintptr_t>(&arr));
  EXPECT_EQ(g_rec_sorted_array_sort.arg1, kArgB);
}

TEST_F(AttackTargetBinding, NextActorForwardsToItsCallee) {
  ResolveAllToFakes();
  void* actor = nullptr;
  std::uint64_t keyHi = 0;
  bat::NextActor_140363600(&actor, &keyHi);
  ExpectOnlyCalled(bat::kCalleeNextActor);
  EXPECT_EQ(g_rec_next_actor.arg0, reinterpret_cast<std::uintptr_t>(&actor));
  EXPECT_EQ(g_rec_next_actor.arg1, reinterpret_cast<std::uintptr_t>(&keyHi));
}

TEST_F(AttackTargetBinding, NodeRefLockForwardsToItsCallee) {
  ResolveAllToFakes();
  bat::NodeRef ref{};
  bat::NodeRefLock_14011c8a0(&ref);
  ExpectOnlyCalled(bat::kCalleeNodeRefLock);
  EXPECT_EQ(g_rec_node_ref_lock.arg0, reinterpret_cast<std::uintptr_t>(&ref));
}

TEST_F(AttackTargetBinding, MatrixToQuatForwardsToItsCallee) {
  ResolveAllToFakes();
  bat::Quat out{};
  const float m[kMatrixCells] = {};
  bat::MatrixToQuat_1401e6500(&out, m);
  ExpectOnlyCalled(bat::kCalleeMatrixToQuat);
  EXPECT_EQ(g_rec_matrix_to_quat.arg0, reinterpret_cast<std::uintptr_t>(&out));
  EXPECT_EQ(g_rec_matrix_to_quat.arg1, reinterpret_cast<std::uintptr_t>(m));
}

TEST_F(AttackTargetBinding, SetRotationForwardsToItsCallee) {
  ResolveAllToFakes();
  int sys = 0;
  bat::Quat q{};
  bat::SetRotation_1402f00a0(&sys, kArgB, &q);
  ExpectOnlyCalled(bat::kCalleeSetRotation);
  EXPECT_EQ(g_rec_set_rotation.arg0, reinterpret_cast<std::uintptr_t>(&sys));
  EXPECT_EQ(g_rec_set_rotation.arg1, kArgB);
}

TEST_F(AttackTargetBinding, FireProjectileForwardsToItsCallee) {
  ResolveAllToFakes();
  int self = 0;
  bat::Vec3 vel{};
  bat::FireProjectile_140ce2550(&self, kArgC, &vel, kZeroWord);
  ExpectOnlyCalled(bat::kCalleeFireProjectile);
  EXPECT_EQ(g_rec_fire_projectile.arg0, reinterpret_cast<std::uintptr_t>(&self));
  EXPECT_EQ(g_rec_fire_projectile.arg1, kArgC);
}

// ---- the stand-in answers while nothing is resolved -----------------------------------------------------------------------------

TEST_F(AttackTargetBinding, UnresolvedCalleesAnswerTheNullPath) {
  int holder = 0;
  EXPECT_EQ(bat::ResolveSpace_1400da1c0(&holder), nullptr);
  EXPECT_EQ(bat::ActorSpaceFindActor_1404f3570(&holder, kArgA), nullptr);

  void* actor = &holder;
  std::uint64_t keyHi = kArgB;
  EXPECT_EQ(bat::NextActor_140363600(&actor, &keyHi), 0);

  bat::Key16 key{kArgA, kArgB};
  bat::Key16 scratch[kScratchKeys] = {};
  EXPECT_EQ(bat::ActorSpaceGetTransform_1404eb4c0(&holder, scratch, &key), &key);

  bat::XForm out{};
  std::memset(&out, kPoisonA, sizeof out);
  bat::GetTransform_1403c4470(&holder, &out, kHandle);
  unsigned char zero[sizeof out] = {};
  EXPECT_EQ(std::memcmp(&out, zero, sizeof out), 0);
}

TEST_F(AttackTargetBinding, UnresolvedGetTargetTransformZeroesItsOutput) {
  bat::XForm out{};
  std::memset(&out, kPoisonB, sizeof out);
  bat::GetTargetTransform_140d5fe40(nullptr, &out, kHandle);
  unsigned char zero[sizeof out] = {};
  EXPECT_EQ(std::memcmp(&out, zero, sizeof out), 0);
}

TEST_F(AttackTargetBinding, UnresolvedClockIsAZeroedStandIn) {
  auto* clock = static_cast<unsigned char*>(bat::GetClock_1404f3950());
  ASSERT_NE(clock, nullptr);
  float dt = kDtSentinel;
  std::memcpy(&dt, clock + kClockDtOffset, sizeof dt);
  EXPECT_EQ(dt, 0.0f);
}

TEST_F(AttackTargetBinding, GetClockForwardsToItsCallee) {
  ResolveAllToFakes();
  EXPECT_EQ(bat::GetClock_1404f3950(), static_cast<void*>(g_fake_game_clock));
  ExpectOnlyCalled(bat::kCalleeGetClock);
}

TEST_F(AttackTargetBinding, ResolvedGetClockReturnsTheGameObject) {
  bat::g_pc.address[bat::kCalleeGetClock] = reinterpret_cast<std::uintptr_t>(&FakeGetClock);
  EXPECT_EQ(bat::GetClock_1404f3950(), static_cast<void*>(g_fake_game_clock));
}

// ---- the install gate: the four vtable sites of the body stay open until each PC slot is read and pinned (debt 3, #2859) ----

TEST_F(AttackTargetBinding, GateRefusesWithTheFourVtableSitesOpen) {
  constexpr std::array<const char*, bat::kOpenVtableSiteCount> kSites = {{
      "attack_target.cpp:132", "attack_target.cpp:235", "attack_target.cpp:241", "attack_target.cpp:284"}};
  ASSERT_EQ(bat::kOpenVtableSites.size(), kSites.size());
  for (std::size_t i = 0; i < kSites.size(); ++i) {
    SCOPED_TRACE(kSites[i]);
    EXPECT_NE(std::string_view(bat::kOpenVtableSites[i].site).find(kSites[i]), std::string_view::npos);
  }
  EXPECT_FALSE(bat::InstallAllowed(bat::kVtableSiteClosed));
}

TEST_F(AttackTargetBinding, GateRefusesOnAnySingleOpenSite) {
  for (std::size_t open = 0; open < bat::kOpenVtableSiteCount; ++open) {
    SCOPED_TRACE(bat::kOpenVtableSites[open].site);
    std::array<bool, bat::kOpenVtableSiteCount> closed{};
    for (std::size_t i = 0; i < closed.size(); ++i) {
      closed[i] = (i != open);
    }
    EXPECT_FALSE(bat::InstallAllowed(closed));
  }
  // The positive control: the gate opens only when every site is closed.
  std::array<bool, bat::kOpenVtableSiteCount> all_closed{};
  all_closed.fill(true);
  EXPECT_TRUE(bat::InstallAllowed(all_closed));
}

// ---- the confirmed call sites: each pinned by the bytes read from the PC binary ----------------------------------------------------
// echovr.exe sha256 b6d08277e5846900c81004b64b298df6acba834b69700a640b758bda94a52043, image base 0x140000000. Each site is
// `CALL qword ptr [RAX + disp32]`: FF 90 and the slot as a little-endian dword. The site is confirmed; the function behind the slot is not.
constexpr std::size_t kCallBytes = 6;
constexpr std::array<std::uint8_t, kCallBytes> kBytesCall1e0 = {0xFF, 0x90, 0xE0, 0x01, 0x00, 0x00};  // 0x140CAFAC1
constexpr std::array<std::uint8_t, kCallBytes> kBytesCall1a8 = {0xFF, 0x90, 0xA8, 0x01, 0x00, 0x00};  // 0x140CAFD62
constexpr std::array<std::uint8_t, kCallBytes> kBytesCall1c8 = {0xFF, 0x90, 0xC8, 0x01, 0x00, 0x00};  // 0x140CAFD7F
constexpr std::uint64_t kVaSite1e0 = 0x140CAFAC1ULL;
constexpr std::uint64_t kVaSite1a8 = 0x140CAFD62ULL;
constexpr std::uint64_t kVaSite1c8 = 0x140CAFD7FULL;
constexpr std::uint32_t kSlotCall1e0 = 0x1E0u;
constexpr std::uint32_t kSlotCall1a8 = 0x1A8u;
constexpr std::uint32_t kSlotCall1c8 = 0x1C8u;
constexpr std::size_t kDispOffset = 2;
constexpr std::uint8_t kFlipBit = 0x01u;
constexpr std::uint64_t kVaDataLoad = 0x140CAFDC4ULL;

// One pin, checked three ways: the table holds the read address, the read bytes and the slot; the bytes decode to that slot; and the
// matcher accepts them in an image buffer and refuses each single-byte change (every byte, so a mask or an index cannot hide).
void ExpectPin(const bat::CallSitePin& pin, std::uint64_t va, const std::array<std::uint8_t, kCallBytes>& bytes,
               std::uint32_t slot, const char* site) {
  SCOPED_TRACE(site);
  EXPECT_NE(std::string_view(pin.site).find(site), std::string_view::npos);
  EXPECT_EQ(pin.va, va);
  EXPECT_EQ(pin.slot, slot);
  EXPECT_EQ(pin.bytes, bytes);
  std::uint32_t disp = 0;
  std::memcpy(&disp, bytes.data() + kDispOffset, sizeof disp);
  EXPECT_EQ(disp, slot);
  std::array<std::uint8_t, kCallBytes> image = bytes;
  EXPECT_TRUE(bat::CallSiteMatches(pin, image.data()));
  for (std::size_t i = 0; i < kCallBytes; ++i) {
    SCOPED_TRACE(i);
    std::array<std::uint8_t, kCallBytes> changed = bytes;
    changed[i] = static_cast<std::uint8_t>(changed[i] ^ kFlipBit);
    EXPECT_FALSE(bat::CallSiteMatches(pin, changed.data()));
  }
}

TEST_F(AttackTargetBinding, CallSitePinAt140CAFAC1IsCallSlot1E0) {
  ExpectPin(bat::kCallSitePins[0], kVaSite1e0, kBytesCall1e0, kSlotCall1e0, "attack_target.cpp:132");
}

TEST_F(AttackTargetBinding, CallSitePinAt140CAFD62IsCallSlot1A8) {
  ExpectPin(bat::kCallSitePins[1], kVaSite1a8, kBytesCall1a8, kSlotCall1a8, "attack_target.cpp:235");
}

TEST_F(AttackTargetBinding, CallSitePinAt140CAFD7FIsCallSlot1C8) {
  ExpectPin(bat::kCallSitePins[2], kVaSite1c8, kBytesCall1c8, kSlotCall1c8, "attack_target.cpp:241");
}

TEST_F(AttackTargetBinding, NoPinForTheBodyLine284BecauseThePcMakesNoCallThere) {
  // The other 0x1C8 hit in the PC function, 0x140CAFDC4, is `MOV RBX,[RAX+0x1C8]`, a data load. No pin may name it.
  for (const bat::CallSitePin& pin : bat::kCallSitePins) {
    SCOPED_TRACE(pin.site);
    EXPECT_NE(pin.va, kVaDataLoad);
    EXPECT_EQ(std::string_view(pin.site).find("attack_target.cpp:284"), std::string_view::npos);
  }
}

// ---- the open entries keep their reasons (the PM's ruling on the vtable sites) -------------------------------------------------------
TEST_F(AttackTargetBinding, OpenEntriesCarryTheirReasons) {
  constexpr std::array<const char*, bat::kOpenVtableSiteCount> kReasons = {{
      "function at slot 0x1E0 open: receiver class not established",
      "receiver class and function at slot 0x1A8 open",
      "identity as IsComponentValid inferred, receiver class open",
      "no PC call site: the body's virtual call has no PC counterpart; divergence recorded under #2849 and #2859; open until "
      "v6.21.0's proof decides it"}};
  for (std::size_t i = 0; i < kReasons.size(); ++i) {
    SCOPED_TRACE(bat::kOpenVtableSites[i].site);
    EXPECT_STREQ(bat::kOpenVtableSites[i].reason, kReasons[i]);
  }
}

}  // namespace
