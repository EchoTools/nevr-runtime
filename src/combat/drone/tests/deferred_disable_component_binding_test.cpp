// Tests for the PC binding of Component_Disable (src/runtime/combat/bindings/deferred_disable_component.cpp). The binding includes the
// body (src/combat/drone/deferred_disable_component.cpp) and defines the two functions the body calls: VCall_0x208, a call through
// vtable slot 0x208 of its receiver, and CDeferredMethodQueue_Add, which forwards to PcFunctions::deferred_method_queue_add once the
// cutover has set it. The body's own test is deferred_disable_component_test.cpp; this file tests the binding.

#include "runtime/combat/bindings/deferred_disable_component.cpp"

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace bdis = binding_deferred_disable_component;

namespace {

// The thunk at VA 0x1402b1e0c in echovr.exe, nine bytes: MOV RAX,[RCX] (48 8b 01), then JMP qword ptr [RAX+0x208] (ff a0 08 02 00 00).
// Pinned from the reference PE, sha256 b6d08277e5846900c81004b64b298df6acba834b69700a640b758bda94a52043. File offset 0x2b120c:
// section .text, RVA 0x2b1e0c - VA 0x1000 + PointerToRawData 0x400 (computed from the section table).
// Source: the PM's note; the bytes were checked against the PE once, off-tree, by a read-only check whose log is pe-check.log.
constexpr std::array<std::uint8_t, 9> kThunkBytes = {0x48, 0x8b, 0x01, 0xff, 0xa0, 0x08, 0x02, 0x00, 0x00};
constexpr std::size_t kJmpAt = 3;               // the JMP starts at thunk byte 3
constexpr std::size_t kJmpDispAt = 5;           // its disp32 is bytes 5..8
constexpr std::size_t kDispBytes = 4;
constexpr std::size_t kByteBits = 8;
constexpr std::uint8_t kJmpOpcode = 0xff;       // FF /4
constexpr std::uint8_t kJmpModrm = 0xa0;        // mod 10, reg 100, rm 000: [RAX+disp32]

// Named literals of this file (AGENTS.md "No magic numbers"). The slot is written here again, not read from the binding, so a change to
// the binding's constant fails the test.
constexpr std::size_t kSlotBytes = 0x208;                       // the thunk's JMP qword ptr [RAX+0x208]
constexpr std::size_t kPointerBytes = sizeof(void*);
constexpr std::size_t kSlotIndex = kSlotBytes / kPointerBytes;  // 0x208 / 8
constexpr std::size_t kBelowIndex = kSlotIndex - 1;             // slot 0x200
constexpr std::size_t kAboveIndex = kSlotIndex + 1;             // slot 0x210
constexpr std::size_t kSlotCount = kAboveIndex + 1;
constexpr std::size_t kGameSpaceOffset = 0x80;                  // *(self + 0x80), the game space
constexpr std::size_t kQueueOffset = 0x170;                     // the queue: *(game space) + 0x170
constexpr std::size_t kSystemBytes = 0x100;
constexpr std::size_t kGameSpaceBytes = 0x200;
constexpr std::uint32_t kArgA = 0x12345678u;                    // distinct constants: a swapped argument fails by name
constexpr std::uint16_t kArgB = 0xbeefu;
constexpr std::uint32_t kOtherArgA = 0x9a3c5e71u;
constexpr std::uint16_t kOtherArgB = 0x2b7du;
constexpr std::int32_t kMdisp = 0x10;
constexpr std::int32_t kPdisp = 0x20;
constexpr std::int32_t kVdisp = 0x30;

// Fake ids: each fake writes only its own record (trap 23(c)).
constexpr std::size_t kSlotFake = 0;
constexpr std::size_t kBelowFake = 1;
constexpr std::size_t kAboveFake = 2;
constexpr std::size_t kOtherObjectFake = 3;
constexpr std::size_t kFakeCount = 4;

struct VirtualRecord {
  int calls = 0;
  void* self = nullptr;
  std::uint32_t a = 0;
  std::uint16_t b = 0;
};
VirtualRecord g_virtual_records[kFakeCount];

template <std::size_t Id>
void FakeVirtual(void* self, std::uint32_t a, std::uint16_t b) {
  VirtualRecord& record = g_virtual_records[Id];
  ++record.calls;
  record.self = self;
  record.a = a;
  record.b = b;
}

struct AddRecord {
  int calls = 0;
  void* queue = nullptr;
  void* target = nullptr;
  bdis::RadMemberFnPtr method{};
  std::uint32_t a = 0;
  std::uint16_t b = 0;
};
AddRecord g_add;

void FakeAdd(void* queue, void* target, const bdis::RadMemberFnPtr* method, std::uint32_t a, std::uint16_t b) {
  ++g_add.calls;
  g_add.queue = queue;
  g_add.target = target;
  g_add.method = *method;
  g_add.a = a;
  g_add.b = b;
}

// An object whose first word is its vtable pointer, as the game's C++ objects are.
struct FakeObject {
  void** vptr = nullptr;
  void* slots[kSlotCount] = {};
};

}  // namespace

namespace {

class DisableBindingFixture : public ::testing::Test {
 protected:
  void SetUp() override {
    for (auto& record : g_virtual_records) {
      record = VirtualRecord{};
    }
    g_add = AddRecord{};
    bdis::g_pc.deferred_method_queue_add = nullptr;

    obj_.vptr = obj_.slots;
    obj_.slots[kSlotIndex] = reinterpret_cast<void*>(&FakeVirtual<kSlotFake>);
    obj_.slots[kBelowIndex] = reinterpret_cast<void*>(&FakeVirtual<kBelowFake>);
    obj_.slots[kAboveIndex] = reinterpret_cast<void*>(&FakeVirtual<kAboveFake>);
    other_.vptr = other_.slots;
    other_.slots[kSlotIndex] = reinterpret_cast<void*>(&FakeVirtual<kOtherObjectFake>);

    std::memset(system_, 0, sizeof system_);
    std::memset(game_space_, 0, sizeof game_space_);
    void* game_space = game_space_;
    std::memcpy(system_ + kGameSpaceOffset, &game_space, sizeof game_space);
  }

  FakeObject obj_;
  FakeObject other_;
  alignas(8) std::byte system_[kSystemBytes];
  alignas(8) std::byte game_space_[kGameSpaceBytes];
};

// The thunk calls vtable slot 0x208 of its receiver, with the receiver and the two arguments. Its neighbours, 0x200 and 0x210, are
// filled with fakes that must not run.
TEST_F(DisableBindingFixture, VCallCallsSlot0x208OfItsReceiverWithTheArguments) {
  bdis::VCall_0x208(&obj_, kArgA, kArgB);
  EXPECT_EQ(g_virtual_records[kSlotFake].calls, 1) << "slot 0x208 runs once";
  EXPECT_EQ(g_virtual_records[kSlotFake].self, static_cast<void*>(&obj_)) << "the receiver is passed as self";
  EXPECT_EQ(g_virtual_records[kSlotFake].a, kArgA) << "the first argument, passed through";
  EXPECT_EQ(g_virtual_records[kSlotFake].b, kArgB) << "the second argument, passed through as a word";
  EXPECT_EQ(g_virtual_records[kBelowFake].calls, 0) << "slot 0x200 does not run";
  EXPECT_EQ(g_virtual_records[kAboveFake].calls, 0) << "slot 0x210 does not run";
}

// The thunk reads the vtable from the receiver it was given, so a second object runs its own slot.
TEST_F(DisableBindingFixture, VCallReadsTheVtableOfTheReceiverItWasGiven) {
  bdis::VCall_0x208(&other_, kOtherArgA, kOtherArgB);
  EXPECT_EQ(g_virtual_records[kOtherObjectFake].calls, 1) << "the other object's slot 0x208 runs";
  EXPECT_EQ(g_virtual_records[kOtherObjectFake].self, static_cast<void*>(&other_));
  EXPECT_EQ(g_virtual_records[kOtherObjectFake].a, kOtherArgA);
  EXPECT_EQ(g_virtual_records[kOtherObjectFake].b, kOtherArgB);
  EXPECT_EQ(g_virtual_records[kSlotFake].calls, 0) << "the first object's slot is not the one that runs";
}

// Component_Disable, through the binding: the body queues the call on the game space's queue at +0x170, with the system as the target,
// the two arguments, and a PMF whose fn is the binding's VCall_0x208 and whose displacements are zero.
TEST_F(DisableBindingFixture, ComponentDisableDefersTheVirtualThunkWithTheBodysArguments) {
  bdis::g_pc.deferred_method_queue_add = FakeAdd;
  bdis::Component_Disable(reinterpret_cast<char*>(system_), kArgA, kArgB);
  ASSERT_EQ(g_add.calls, 1);
  EXPECT_EQ(g_add.queue, static_cast<void*>(game_space_ + kQueueOffset)) << "the queue is game space +0x170";
  EXPECT_EQ(g_add.target, static_cast<void*>(system_)) << "the target is the system";
  EXPECT_EQ(g_add.a, kArgA);
  EXPECT_EQ(g_add.b, kArgB);
  EXPECT_EQ(g_add.method.fn, reinterpret_cast<void*>(&bdis::VCall_0x208)) << "fn is the binding's thunk";
  EXPECT_EQ(g_add.method.mdisp, 0);
  EXPECT_EQ(g_add.method.pdisp, 0);
  EXPECT_EQ(g_add.method.vdisp, 0);
  EXPECT_EQ(g_virtual_records[kSlotFake].calls, 0) << "the body defers; the thunk is not called by Component_Disable";
}

// Once the cutover has set the PC function, CDeferredMethodQueue_Add forwards all five arguments, each to its own parameter.
TEST_F(DisableBindingFixture, AddForwardsEveryArgumentWhenTheCutoverHasSetIt) {
  bdis::g_pc.deferred_method_queue_add = FakeAdd;
  char queue_object = 0;
  char target_object = 0;
  char function_object = 0;
  bdis::RadMemberFnPtr method{};
  method.fn = &function_object;
  method.mdisp = kMdisp;
  method.pdisp = kPdisp;
  method.vdisp = kVdisp;
  bdis::CDeferredMethodQueue_Add(&queue_object, &target_object, &method, kArgA, kArgB);
  ASSERT_EQ(g_add.calls, 1);
  EXPECT_EQ(g_add.queue, static_cast<void*>(&queue_object)) << "arg 1 is the queue";
  EXPECT_EQ(g_add.target, static_cast<void*>(&target_object)) << "arg 2 is the target";
  EXPECT_EQ(g_add.method.fn, static_cast<void*>(&function_object)) << "arg 3 is the method's fn";
  EXPECT_EQ(g_add.method.mdisp, kMdisp);
  EXPECT_EQ(g_add.method.pdisp, kPdisp);
  EXPECT_EQ(g_add.method.vdisp, kVdisp);
  EXPECT_EQ(g_add.a, kArgA) << "arg 4 is the first argument";
  EXPECT_EQ(g_add.b, kArgB) << "arg 5 is the word";
}

// Before the cutover sets the PC function the call does nothing: it returns, and nothing it would have forwarded is recorded.
TEST_F(DisableBindingFixture, AddDoesNothingWhileTheCutoverHasNotSetIt) {
  char queue_object = 0;
  char target_object = 0;
  bdis::RadMemberFnPtr method{};
  bdis::CDeferredMethodQueue_Add(&queue_object, &target_object, &method, kArgA, kArgB);
  EXPECT_EQ(g_add.calls, 0);
  EXPECT_EQ(g_virtual_records[kSlotFake].calls, 0);
}

// The slot the binding calls, decoded from the pinned thunk bytes, is the binding's constant. A change to 0x208 in either place fails here.
TEST(DisableBindingSlotPin, BindingSlotMatchesTheDisp32OfThePinnedJump) {
  ASSERT_EQ(kThunkBytes[kJmpAt], kJmpOpcode) << "the thunk's byte 3 is the JMP opcode FF";
  ASSERT_EQ(kThunkBytes[kJmpAt + 1], kJmpModrm) << "the JMP's modrm is [RAX+disp32]";
  std::uint32_t disp = 0;
  for (std::size_t i = 0; i < kDispBytes; ++i) {
    disp |= static_cast<std::uint32_t>(kThunkBytes[kJmpDispAt + i]) << (kByteBits * i);
  }
  EXPECT_EQ(disp, kSlotBytes) << "the pinned thunk's disp32 is the slot the test names";
  EXPECT_EQ(static_cast<std::size_t>(disp), bdis::kVCallSlotOffset) << "the binding's slot constant matches the pinned thunk";
}

// The install gate refuses while the queue-layout entry is open: the binding stays uninstalled until the PC layout is read.
TEST(DisableBindingGate, RefusesWhileTheQueueLayoutEntryIsOpen) {
  const auto check = bdis::CheckInstall(bdis::kUnestablishedItems.size());
  EXPECT_EQ(check.result, bdis::InstallResult::kUnestablished);
}

}  // namespace
