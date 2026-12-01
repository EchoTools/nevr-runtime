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
#include <string>
#include <string_view>

namespace bdis = nevr_combat::binding_deferred_disable_component;

namespace {

// The thunk at VA 0x1402b1e0c in echovr.exe, nine bytes: MOV RAX,[RCX] (48 8b 01), then JMP qword ptr [RAX+0x208] (ff a0 08 02 00 00).
// Pinned from the reference PE, sha256 b6d08277e5846900c81004b64b298df6acba834b69700a640b758bda94a52043. File offset 0x2b120c:
// section .text, RVA 0x2b1e0c - VA 0x1000 + PointerToRawData 0x400 (computed from the section table).
// Re-read from the reference PE at file offset 0x2b120c (the same nine bytes), and again with objdump.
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

// ---- the call site of Component_Disable at VA 0x1409cb780 in echovr.exe (reference PE sha256 b6d08277...a52043) ----------------------
// Each pin is the bytes of one instruction, read from the PE (file offset = VA - 0x140000c00, section .text) and from objdump.
// The case below this block holds every byte of every row (the cases after it read the opcode, the register and the displacement).
constexpr std::uint64_t kThunkVa = 0x1402b1e0cull;
constexpr std::uint64_t kLeaFnVa = 0x1409cb78dull;     // LEA RCX,[rip+disp32]: the PMF's function pointer is the thunk
constexpr std::uint64_t kStoreFnVa = 0x1409cb797ull;   // MOV [RSP+0x30],RCX
constexpr std::uint64_t kXorVa = 0x1409cb7a1ull;       // XOR ECX,ECX: RCX is zero for both stores below
constexpr std::uint64_t kStoreAdjVa = 0x1409cb7a6ull;  // MOV [RSP+0x38],RCX: the adjustor qword
constexpr std::uint64_t kStoreLowVa = 0x1409cb7b0ull;  // MOV [RSP+0x40],ECX: the low dword
constexpr std::uint64_t kLoadSystemVa = 0x1409cb7b4ull;  // MOV RCX,[RAX+0x80]
constexpr std::uint64_t kLoadPmfTailVa = 0x1409cb7bbull;  // MOVSD XMM1,[RSP+0x40]
constexpr std::uint64_t kAddQueueVa = 0x1409cb7c1ull;  // ADD RCX,0x170

constexpr std::array<std::uint8_t, 7> kLeaFnBytes = {0x48, 0x8d, 0x0d, 0x78, 0x66, 0x8e, 0xff};
constexpr std::array<std::uint8_t, 5> kStoreFnBytes = {0x48, 0x89, 0x4c, 0x24, 0x30};
constexpr std::array<std::uint8_t, 2> kXorBytes = {0x33, 0xc9};
constexpr std::array<std::uint8_t, 5> kStoreAdjBytes = {0x48, 0x89, 0x4c, 0x24, 0x38};
constexpr std::array<std::uint8_t, 4> kStoreLowBytes = {0x89, 0x4c, 0x24, 0x40};
constexpr std::array<std::uint8_t, 7> kLoadSystemBytes = {0x48, 0x8b, 0x88, 0x80, 0x00, 0x00, 0x00};
constexpr std::array<std::uint8_t, 6> kLoadPmfTailBytes = {0xf2, 0x0f, 0x10, 0x4c, 0x24, 0x40};
constexpr std::array<std::uint8_t, 7> kAddQueueBytes = {0x48, 0x81, 0xc1, 0x70, 0x01, 0x00, 0x00};

// Named literals for the decodes below.
constexpr std::size_t kLeaDispAt = 3;         // LEA's disp32 is bytes 3..6
constexpr std::size_t kRspDisp8At = 4;        // MOV/MOVSD [RSP+disp8]: the disp8 is the last byte
constexpr std::size_t kLoadSystemDispAt = 3;  // MOV RCX,[RAX+disp32]: bytes 3..6
constexpr std::size_t kAddImmAt = 3;          // ADD RCX,imm32: bytes 3..6
constexpr std::uint32_t kPmfFnSlot = 0x30;    // the PMF copy on the stack: fn at 0x30, adjustor at 0x38, low dword at 0x40
constexpr std::uint32_t kPmfAdjSlot = 0x38;
constexpr std::uint32_t kPmfLowSlot = 0x40;
constexpr std::uint32_t kQwordBytes = 8;
constexpr std::uint32_t kDwordBytes = 4;
constexpr std::uint32_t kHighDwordSlot = 0x44;  // PMF +0x14: the dword no instruction of the path writes

template <std::size_t N>
std::uint32_t LoadU32(const std::array<std::uint8_t, N>& bytes, std::size_t at) {
  std::uint32_t value = 0;
  for (std::size_t i = 0; i < kDispBytes; ++i) {
    value |= static_cast<std::uint32_t>(bytes[at + i]) << (kByteBits * i);
  }
  return value;
}

// Every byte of every pinned row, against a second copy written out from the disassembly (objdump -d of echovr.exe at the row's VA).
// The cases below read the opcode, the register and the displacement; this case is the one that holds the bytes they do not read
// (the thunk's first three, the SIB bytes, the MOVSD's last byte), so a one-byte change to any row's constant fails here.
TEST(DisableCallSitePin, EveryByteOfEveryPinnedRowIsTheByteOfTheBinary) {
  constexpr std::array<std::uint8_t, 9> kThunkExpected = {0x48, 0x8b, 0x01, 0xff, 0xa0, 0x08, 0x02, 0x00, 0x00};
  constexpr std::array<std::uint8_t, 7> kLeaExpected = {0x48, 0x8d, 0x0d, 0x78, 0x66, 0x8e, 0xff};
  constexpr std::array<std::uint8_t, 5> kStoreFnExpected = {0x48, 0x89, 0x4c, 0x24, 0x30};
  constexpr std::array<std::uint8_t, 2> kXorExpected = {0x33, 0xc9};
  constexpr std::array<std::uint8_t, 5> kStoreAdjExpected = {0x48, 0x89, 0x4c, 0x24, 0x38};
  constexpr std::array<std::uint8_t, 4> kStoreLowExpected = {0x89, 0x4c, 0x24, 0x40};
  constexpr std::array<std::uint8_t, 7> kLoadSystemExpected = {0x48, 0x8b, 0x88, 0x80, 0x00, 0x00, 0x00};
  constexpr std::array<std::uint8_t, 6> kLoadPmfTailExpected = {0xf2, 0x0f, 0x10, 0x4c, 0x24, 0x40};
  constexpr std::array<std::uint8_t, 7> kAddQueueExpected = {0x48, 0x81, 0xc1, 0x70, 0x01, 0x00, 0x00};
  EXPECT_EQ(kThunkBytes, kThunkExpected) << "the thunk at 0x1402b1e0c";
  EXPECT_EQ(kLeaFnBytes, kLeaExpected) << "the LEA that loads the thunk";
  EXPECT_EQ(kStoreFnBytes, kStoreFnExpected) << "the store of the function pointer";
  EXPECT_EQ(kXorBytes, kXorExpected) << "the XOR that zeroes ECX";
  EXPECT_EQ(kStoreAdjBytes, kStoreAdjExpected) << "the store of the adjustor";
  EXPECT_EQ(kStoreLowBytes, kStoreLowExpected) << "the store of the low dword";
  EXPECT_EQ(kLoadSystemBytes, kLoadSystemExpected) << "the load of the game space";
  EXPECT_EQ(kLoadPmfTailBytes, kLoadPmfTailExpected) << "the MOVSD of the PMF tail";
  EXPECT_EQ(kAddQueueBytes, kAddQueueExpected) << "the ADD of the queue offset";
}

// Thunk 0x1402b1e0c: the nine bytes are the pin of the case above; the LEA below resolves to it.
TEST(DisableCallSitePin, LeaLoadsTheThunkAsTheMethodFunctionPointer) {
  const auto disp = static_cast<std::int32_t>(LoadU32(kLeaFnBytes, kLeaDispAt));
  EXPECT_EQ(kLeaFnBytes[0], 0x48u) << "REX.W";
  EXPECT_EQ(kLeaFnBytes[1], 0x8du) << "LEA";
  EXPECT_EQ(kLeaFnBytes[2], 0x0du) << "RCX, [rip+disp32]";
  EXPECT_EQ(kLeaFnVa + kLeaFnBytes.size() + static_cast<std::uint64_t>(static_cast<std::int64_t>(disp)), kThunkVa) << "the LEA resolves to the thunk";
}

TEST(DisableCallSitePin, StoreWritesTheFunctionPointerToStack0x30) {
  EXPECT_EQ(kStoreFnBytes[0], 0x48u) << "MOV r/m64,r64";
  EXPECT_EQ(kStoreFnBytes[1], 0x89u);
  EXPECT_EQ(kStoreFnBytes[2], 0x4cu) << "source RCX, base RSP with SIB";
  EXPECT_EQ(kStoreFnBytes[kRspDisp8At], kPmfFnSlot) << "the store is to [RSP+0x30]";
  EXPECT_GT(kStoreFnVa, kLeaFnVa) << "the store follows the LEA that loaded RCX";
}

TEST(DisableCallSitePin, XorZeroesEcxBeforeTheAdjustorAndLowDwordStores) {
  EXPECT_EQ(kXorBytes[0], 0x33u) << "XOR r32,r/m32";
  EXPECT_EQ(kXorBytes[1], 0xc9u) << "ECX with ECX";
  EXPECT_LT(kXorVa, kStoreAdjVa);
  EXPECT_LT(kStoreAdjVa, kStoreLowVa);
}

TEST(DisableCallSitePin, StoreWritesTheZeroAdjustorQwordToStack0x38) {
  EXPECT_EQ(kStoreAdjBytes[0], 0x48u) << "REX.W: a qword store";
  EXPECT_EQ(kStoreAdjBytes[1], 0x89u);
  EXPECT_EQ(kStoreAdjBytes[2], 0x4cu) << "source RCX, which the XOR zeroed";
  EXPECT_EQ(kStoreAdjBytes[kRspDisp8At], kPmfAdjSlot) << "the store is to [RSP+0x38]";
}

TEST(DisableCallSitePin, StoreWritesTheZeroLowDwordToStack0x40) {
  EXPECT_EQ(kStoreLowBytes[0], 0x89u) << "MOV r/m32,r32: a dword store, no REX.W";
  EXPECT_EQ(kStoreLowBytes[1], 0x4cu) << "source ECX, which the XOR zeroed";
  EXPECT_EQ(kStoreLowBytes[kStoreLowBytes.size() - 1], kPmfLowSlot) << "the store is to [RSP+0x40]";
}

TEST(DisableCallSitePin, LoadReadsTheGameSpaceFromThisPlus0x80) {
  EXPECT_EQ(kLoadSystemBytes[0], 0x48u);
  EXPECT_EQ(kLoadSystemBytes[1], 0x8bu) << "MOV r64,r/m64";
  EXPECT_EQ(kLoadSystemBytes[2], 0x88u) << "RCX from [RAX+disp32]";
  EXPECT_EQ(LoadU32(kLoadSystemBytes, kLoadSystemDispAt), kGameSpaceOffset) << "the load is from this+0x80";
}

TEST(DisableCallSitePin, AddMovesTheQueueTo0x170PastTheGameSpace) {
  EXPECT_EQ(kAddQueueBytes[0], 0x48u);
  EXPECT_EQ(kAddQueueBytes[1], 0x81u) << "ADD r/m64,imm32";
  EXPECT_EQ(kAddQueueBytes[2], 0xc1u) << "RCX";
  EXPECT_EQ(LoadU32(kAddQueueBytes, kAddImmAt), kQueueOffset) << "the queue is at +0x170";
  EXPECT_LT(kLoadSystemVa, kAddQueueVa);
}

TEST(DisableCallSitePin, MovsdReadsEightBytesFromStack0x40) {
  EXPECT_EQ(kLoadPmfTailBytes[0], 0xf2u) << "MOVSD prefix";
  EXPECT_EQ(kLoadPmfTailBytes[1], 0x0fu);
  EXPECT_EQ(kLoadPmfTailBytes[2], 0x10u) << "MOVSD xmm,m64: eight bytes";
  EXPECT_EQ(kLoadPmfTailBytes[3], 0x4cu) << "XMM1, base RSP with SIB";
  EXPECT_EQ(kLoadPmfTailBytes[kRspDisp8At + 1], kPmfLowSlot) << "the load is from [RSP+0x40]";
  EXPECT_GT(kLoadPmfTailVa, kStoreLowVa);
}

// The call site's uninitialised read: the three stores cover 0x30..0x43, the eight-byte load covers 0x40..0x47, so the dword at 0x44
// (PMF +0x14) is read and no instruction of the path wrote it. A fact about the call site, not an open gate.
TEST(DisableCallSitePin, TheLoadReadsTheHighDwordAtStack0x44WhichNoStoreWrites) {
  const std::uint32_t store_end = kPmfLowSlot + kDwordBytes;                         // the last store ends at 0x44
  const std::uint32_t load_end = static_cast<std::uint32_t>(kLoadPmfTailBytes[kRspDisp8At + 1]) + kQwordBytes;  // 0x48
  EXPECT_EQ(kPmfAdjSlot, kPmfFnSlot + kQwordBytes) << "the adjustor store follows the function store";
  EXPECT_EQ(kPmfLowSlot, kPmfAdjSlot + kQwordBytes) << "the low dword store follows the adjustor store";
  EXPECT_EQ(store_end, kHighDwordSlot) << "the stores end where the high dword begins";
  // The store side from the pinned bytes themselves: no pinned store writes at the high dword's slot, and none writes past 0x43.
  const std::array<std::uint32_t, 3> store_disps = {kStoreFnBytes[kRspDisp8At], kStoreAdjBytes[kRspDisp8At],
                                                    kStoreLowBytes[kStoreLowBytes.size() - 1]};
  for (const std::uint32_t disp : store_disps) {
    EXPECT_NE(disp, kHighDwordSlot) << "a pinned store writes the high dword's slot";
    EXPECT_LT(disp, kHighDwordSlot) << "a pinned store starts at or past the high dword's slot";
  }
  EXPECT_EQ(load_end - store_end, kDwordBytes) << "the load reads exactly one dword past the stores";
}

// The gate's entries are the facts still open. The queue offset is read (the pins above), so it is no entry; the receiver class and the
// consumer are the two entries that stay open.
TEST(DisableBindingGate, HoldsTheTwoOpenEntriesWithTheirReasons) {
  ASSERT_EQ(bdis::kUnestablishedItems.size(), 2u);
  EXPECT_EQ(std::string_view(bdis::kUnestablishedItems[0].what), "the receiver class of the thunk at 0x1402B1E0C");
  EXPECT_EQ(std::string_view(bdis::kUnestablishedItems[0].reason),
            "receiver class open: the thunk does not name it; callers not traced");
  EXPECT_EQ(std::string_view(bdis::kUnestablishedItems[1].what),
            "the consumer 0x140198B20 (CDeferredMethodQueue::Add) and the record layout it takes");
  EXPECT_EQ(std::string_view(bdis::kUnestablishedItems[1].reason),
            "consumer 0x140198B20 and the record layout open: not read; the high dword's consumer is open");
}

TEST(DisableBindingGate, NoEntryNamesTheQueueOffsetWhichIsRead) {
  for (const auto& item : bdis::kUnestablishedItems) {
    EXPECT_EQ(std::string_view(item.what).find("this+0x80"), std::string_view::npos) << item.what;
    EXPECT_EQ(std::string_view(item.what).find("0x170"), std::string_view::npos) << item.what;
  }
}

TEST(DisableBindingGate, InstallsOnlyWhenNoEntryIsOpen) {
  EXPECT_EQ(bdis::CheckInstall(0).result, bdis::InstallResult::kInstall);
}

// The install gate refuses while any entry is open: nothing installs.
TEST(DisableBindingGate, RefusesWhileAnEntryIsOpen) {
  const auto check = bdis::CheckInstall(bdis::kUnestablishedItems.size());
  EXPECT_EQ(check.result, bdis::InstallResult::kUnestablished);
}

}  // namespace
