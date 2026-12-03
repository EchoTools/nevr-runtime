// NEVR-NATIVE-UNIT-EXCLUDED: needs the PC binding of the UMBRAL VEIL wall script on a fake image, and its include of winsock2.h, fatal error winsock2.h No such file
// test_wall_script_binding: the PC binding of the UMBRAL VEIL wall's detour of its global data length (RVA 0x5CC0 of
// ac4e9374a146d3a4, src/runtime/combat/bindings/wall_script.cpp). The binding's Register is called from combat.cpp at boot;
// this test calls it itself, against a fake image laid out as the stock script is.
//
// The stock bytes at the site are pinned here as literals taken from the file: ac4e9374a146d3a4.dll, sha256
// 8b979664138be815a0c0b28ce8d2f9474745fb9d212b194f58c592109bc2dd2b. RVA 0x5CC0 -> file offset 0x50C0, b8 58 01 00 00 c3
// (mov eax,0x158; ret). The detour returns the immediate of the same instruction with 0x160 (b8 60 01 00 00 c3, the header's
// kGlobalLenWithDecision). RVA 0x6D30 -> file offset 0x6130, 40 53 48 83 ec 50 (the show node's entry); RVA 0x7190 -> file
// offset 0x6590, 4c 8b dc 53 48 83 ec 50 (the physics node's entry).
#include <winsock2.h>
#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

#include "gtest/gtest.h"
#include "runtime/combat/bindings/wall_script_nodes.cpp"
#include "runtime/combat/bindings/wall_script.cpp"
#include "runtime/combat/wall_script.h"
#include "runtime/hook/hook_guard.h"
#include "runtime/hook/script_hooks.h"

namespace {

// The stock bytes and the decision block's bytes, from the file (see the header comment). A second copy of the binding's
// literals, on purpose: the test ties the binding to the file, not to itself.
constexpr std::uint8_t kFileStock[6] = {0xb8, 0x58, 0x01, 0x00, 0x00, 0xc3};
constexpr std::uint8_t kFileDecisionBlock[6] = {0xb8, 0x60, 0x01, 0x00, 0x00, 0xc3};
constexpr std::size_t kImageBytes = 0x8000;  // covers RVA 0x7190 + the physics entry's bytes
constexpr std::uint32_t kShowEntryRva = 0x6D30;
constexpr std::uint32_t kGlobalLenRva = 0x5CC0;
constexpr std::uint32_t kEnableEntryRva = 0x7190;
constexpr std::uint8_t kFileShowEntry[6] = {0x40, 0x53, 0x48, 0x83, 0xec, 0x50};
constexpr std::uint8_t kFileEnableEntry[8] = {0x4c, 0x8b, 0xdc, 0x53, 0x48, 0x83, 0xec, 0x50};

std::uint32_t Imm32(const std::uint8_t* b) {
  return static_cast<std::uint32_t>(b[1]) | (static_cast<std::uint32_t>(b[2]) << 8) | (static_cast<std::uint32_t>(b[3]) << 16) |
         (static_cast<std::uint32_t>(b[4]) << 24);
}

// The length row, and the trampoline slot the table sets when it installs it.
const nevr_script_hooks::Hook& GlobalLenRow() { return nevr_combat::binding_wall_script::GlobalLenRow(); }

class WallGlobalLenRow : public ::testing::Test {
 protected:
  void SetUp() override {
    nevr_hook_guard::ResetForTest();
    nevr_script_hooks::ResetForTest();
    nevr_combat::binding_wall_script::ResetForTest();
    image_ = static_cast<std::uint8_t*>(VirtualAlloc(nullptr, kImageBytes, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
    ASSERT_NE(image_, nullptr);
  }
  void TearDown() override {
    nevr_script_hooks::OnUnloading(nevr_combat::wall_script::kScript, image_);
    nevr_script_hooks::ResetForTest();
    nevr_hook_guard::ResetForTest();
    VirtualFree(image_, 0, MEM_RELEASE);
  }
  std::uint8_t* image_ = nullptr;
};

TEST(WallScriptBinding, RowIsTheWallScriptsGlobalLengthHook) {
  const nevr_script_hooks::Hook& row = GlobalLenRow();
  EXPECT_EQ(row.script, nevr_combat::wall_script::kScript);
  EXPECT_EQ(row.rva, kGlobalLenRva);
  EXPECT_EQ(row.expected_len, sizeof kFileStock);
  EXPECT_EQ(row.detour, reinterpret_cast<void*>(&nevr_combat::binding_wall_script::GlobalLenEntry));
  EXPECT_NE(row.original, nullptr);
  EXPECT_NE(row.name, nullptr);
}

TEST(WallScriptBinding, RowExpectedBytesAreTheStockFileBytes) {
  const nevr_script_hooks::Hook& row = GlobalLenRow();
  ASSERT_EQ(row.expected_len, sizeof kFileStock);
  EXPECT_EQ(std::memcmp(row.expected, kFileStock, sizeof kFileStock), 0);
}

TEST(WallScriptBinding, ImmediatesAreTheHeadersStockLength) {
  // The binding's own expected bytes, compared with the header's stock length (not the test's literal).
  EXPECT_EQ(Imm32(GlobalLenRow().expected), nevr_combat::wall_script::kGlobalLenStock);
  EXPECT_EQ(Imm32(kFileStock), nevr_combat::wall_script::kGlobalLenStock);
  EXPECT_EQ(Imm32(kFileDecisionBlock), nevr_combat::wall_script::kGlobalLenWithDecision);
}

TEST(WallScriptBinding, TheDetourReturnsTheDecisionBlockNotTheStockOne) {
  // The stock body is `mov eax, 158h; ret`; the detour is that body with its one change, the file's 160h immediate.
  EXPECT_EQ(nevr_combat::binding_wall_script::GlobalLenEntry(), Imm32(kFileDecisionBlock));
  EXPECT_EQ(nevr_combat::binding_wall_script::GlobalLenEntry(), nevr_combat::wall_script::kGlobalLenWithDecision);
  EXPECT_NE(nevr_combat::binding_wall_script::GlobalLenEntry(), Imm32(kFileStock));
}

TEST_F(WallGlobalLenRow, RegisteredRowInstallsTheHookAndKeepsTheStockFunction) {
  std::memcpy(image_ + kShowEntryRva, kFileShowEntry, sizeof kFileShowEntry);
  std::memcpy(image_ + kEnableEntryRva, kFileEnableEntry, sizeof kFileEnableEntry);
  std::memcpy(image_ + kGlobalLenRva, kFileStock, sizeof kFileStock);
  const nevr_script_hooks::Hook& row = GlobalLenRow();
  *row.original = nullptr;
  nevr_combat::binding_wall_script::Register();
  nevr_script_hooks::OnLoaded(nevr_combat::wall_script::kScript, image_);
  ASSERT_NE(*row.original, nullptr) << "the table installed the length hook and set its trampoline";
  // The trampoline is the stock function: it returns the stock length, not the detour's.
  using LengthFn = std::uint32_t (*)();
  EXPECT_EQ(reinterpret_cast<LengthFn>(*row.original)(), nevr_combat::wall_script::kGlobalLenStock);
}

TEST_F(WallGlobalLenRow, ADifferingLengthSiteRefusesTheLengthHookAndInstallsNothing) {
  const std::uint8_t other[sizeof kFileStock] = {0xcc, 0xcc, 0xcc, 0xcc, 0xcc, 0xcc};
  std::memcpy(image_ + kGlobalLenRva, other, sizeof other);
  const nevr_script_hooks::Hook& row = GlobalLenRow();
  *row.original = nullptr;
  nevr_combat::binding_wall_script::RegisterGlobalLenRow();
  nevr_script_hooks::OnLoaded(nevr_combat::wall_script::kScript, image_);
  EXPECT_EQ(*row.original, nullptr) << "a site whose bytes differ is refused, so no hook is installed";
  EXPECT_EQ(std::memcmp(image_ + kGlobalLenRva, other, sizeof other), 0);
}

TEST(WallScriptBinding, TheRegistrationIsTwoEntryRowsAndTheLengthHook) {
  EXPECT_EQ(nevr_combat::binding_wall_script_nodes::kNodeRowCount, 2u);
  EXPECT_EQ(nevr_combat::binding_wall_script_nodes::kShowEntryRva, kShowEntryRva);
  EXPECT_EQ(nevr_combat::binding_wall_script_nodes::kEnableEntryRva, kEnableEntryRva);
  EXPECT_EQ(nevr_combat::binding_wall_script_nodes::kShowEntryBytes[0], kFileShowEntry[0]);
  EXPECT_EQ(std::memcmp(nevr_combat::binding_wall_script_nodes::kShowEntryBytes, kFileShowEntry, sizeof kFileShowEntry), 0);
  EXPECT_EQ(std::memcmp(nevr_combat::binding_wall_script_nodes::kEnableEntryBytes, kFileEnableEntry, sizeof kFileEnableEntry), 0);
}

TEST_F(WallGlobalLenRow, TheRegistrationInstallsBothEntryHooksAndTheLengthHook) {
  std::memcpy(image_ + kShowEntryRva, kFileShowEntry, sizeof kFileShowEntry);
  std::memcpy(image_ + kEnableEntryRva, kFileEnableEntry, sizeof kFileEnableEntry);
  std::memcpy(image_ + kGlobalLenRva, kFileStock, sizeof kFileStock);
  const nevr_script_hooks::Hook& row = GlobalLenRow();
  *row.original = nullptr;
  nevr_combat::binding_wall_script::Register();
  nevr_script_hooks::OnLoaded(nevr_combat::wall_script::kScript, image_);
  EXPECT_NE(*row.original, nullptr);
  EXPECT_NE(std::memcmp(image_ + kShowEntryRva, kFileShowEntry, sizeof kFileShowEntry), 0);
  EXPECT_NE(std::memcmp(image_ + kEnableEntryRva, kFileEnableEntry, sizeof kFileEnableEntry), 0);
}

namespace {

// The fakes a registered load's thunk reaches through the image's call slots: the body calls them, so a thunk that read the
// wrong slot or skipped the body shows up as a wrong return or a missing call.
std::int64_t g_showPullCalls = 0;
std::int64_t g_enablePullCalls = 0;
std::int64_t g_showPullReturns = 0;
std::int64_t g_enablePullReturns = 0;
std::vector<std::uint32_t> g_showPinIds;
std::vector<std::uint32_t> g_enablePinIds;

std::int64_t FakeShowPull(nevr_combat::binding_wall_script_nodes::nevr_combat::wall_script_nodes::ShowNodeContext*, std::int32_t) {
  ++g_showPullCalls;
  return g_showPullReturns;
}
std::int64_t FakeEnablePull(nevr_combat::binding_wall_script_nodes::nevr_combat::wall_script_nodes::EnableNodeContext*, std::int32_t) {
  ++g_enablePullCalls;
  return g_enablePullReturns;
}
void FakeShowPin(void*, std::uint32_t pin, void*) { g_showPinIds.push_back(pin); }
void FakeEnablePin(void*, std::uint32_t pin, void*) { g_enablePinIds.push_back(pin); }

void PutPointer(std::uint8_t* image, std::uint32_t rva, const void* pointer) {
  const std::uintptr_t value = reinterpret_cast<std::uintptr_t>(pointer);
  std::memcpy(image + rva, &value, sizeof value);
}
void PutId(std::uint8_t* image, std::uint32_t rva, std::uint32_t id) { std::memcpy(image + rva, &id, sizeof id); }

}  // namespace

TEST_F(WallGlobalLenRow, TheRegisteredRowsDetourToTheThunksAndKeepTheOriginal) {
  std::memcpy(image_ + kShowEntryRva, kFileShowEntry, sizeof kFileShowEntry);
  std::memcpy(image_ + kEnableEntryRva, kFileEnableEntry, sizeof kFileEnableEntry);
  std::memcpy(image_ + kGlobalLenRva, kFileStock, sizeof kFileStock);
  nevr_combat::binding_wall_script::Register();
  nevr_script_hooks::OnLoaded(nevr_combat::wall_script::kScript, image_);
  const nevr_script_hooks::Hook* rows = nevr_combat::binding_wall_script_nodes::NodeRows();
  ASSERT_EQ(nevr_combat::binding_wall_script_nodes::kNodeRowCount, 2u);
  EXPECT_EQ(rows[0].rva, kShowEntryRva);
  EXPECT_EQ(rows[1].rva, kEnableEntryRva);
  EXPECT_EQ(rows[0].detour, reinterpret_cast<void*>(&nevr_combat::binding_wall_script_nodes::ShowEntry));
  EXPECT_EQ(rows[1].detour, reinterpret_cast<void*>(&nevr_combat::binding_wall_script_nodes::EnableEntry));
  EXPECT_NE(rows[0].original, nullptr);
  EXPECT_NE(rows[1].original, nullptr);
  EXPECT_NE(*rows[0].original, nullptr) << "the table keeps the stock entry";
  EXPECT_NE(*rows[1].original, nullptr) << "the table keeps the stock entry";
}

TEST_F(WallGlobalLenRow, TheShowThunkReadsTheSlotsAtCallTimeAndDoesNotCallTheOriginal) {
  constexpr std::int64_t kBodyResult = 4242;  // the slot's return: not a value the stock prologue could produce
  g_showPullCalls = 0;
  g_showPullReturns = kBodyResult;
  g_showPinIds.clear();
  std::memcpy(image_ + kShowEntryRva, kFileShowEntry, sizeof kFileShowEntry);
  std::memcpy(image_ + kEnableEntryRva, kFileEnableEntry, sizeof kFileEnableEntry);
  std::memcpy(image_ + kGlobalLenRva, kFileStock, sizeof kFileStock);
  PutPointer(image_, nevr_combat::binding_wall_script_nodes::nevr_combat::wall_script_nodes::kShowPullSlotRva,
             reinterpret_cast<const void*>(reinterpret_cast<std::uintptr_t>(&FakeShowPull)));
  PutPointer(image_, nevr_combat::binding_wall_script_nodes::nevr_combat::wall_script_nodes::kShowReadActorSlotRva,
             reinterpret_cast<const void*>(reinterpret_cast<std::uintptr_t>(&FakeShowPin)));
  PutPointer(image_, nevr_combat::binding_wall_script_nodes::nevr_combat::wall_script_nodes::kShowReadModelSlotRva,
             reinterpret_cast<const void*>(reinterpret_cast<std::uintptr_t>(&FakeShowPin)));
  PutPointer(image_, nevr_combat::binding_wall_script_nodes::nevr_combat::wall_script_nodes::kShowReadShowSlotRva,
             reinterpret_cast<const void*>(reinterpret_cast<std::uintptr_t>(&FakeShowPin)));
  PutId(image_, nevr_combat::binding_wall_script_nodes::nevr_combat::wall_script_nodes::kShowPinActorRva, 31);
  PutId(image_, nevr_combat::binding_wall_script_nodes::nevr_combat::wall_script_nodes::kShowPinModelRva, 32);
  PutId(image_, nevr_combat::binding_wall_script_nodes::nevr_combat::wall_script_nodes::kShowPinShowRva, 33);
  nevr_combat::binding_wall_script::Register();
  nevr_script_hooks::OnLoaded(nevr_combat::wall_script::kScript, image_);

  nevr_combat::binding_wall_script_nodes::nevr_combat::wall_script_nodes::ShowNodeContext ctx{};
  ctx.pendingCount = 1;  // D1 taken: the body reads the pins, pulls, and returns the pull's value
  EXPECT_EQ(nevr_combat::binding_wall_script_nodes::ShowEntry(&ctx), kBodyResult) << "the thunk returned the body's result";
  EXPECT_EQ(g_showPullCalls, 1);
  EXPECT_EQ(g_showPinIds, (std::vector<std::uint32_t>{31, 32, 33}));

  // Read at call time, not cached at install: the slot's pin id changes, and the next call sees the new one.
  PutId(image_, nevr_combat::binding_wall_script_nodes::nevr_combat::wall_script_nodes::kShowPinActorRva, 34);
  EXPECT_EQ(nevr_combat::binding_wall_script_nodes::ShowEntry(&ctx), kBodyResult);
  EXPECT_EQ(g_showPullCalls, 2);
  EXPECT_EQ(g_showPinIds, (std::vector<std::uint32_t>{31, 32, 33, 34, 32, 33}));
}

TEST_F(WallGlobalLenRow, TheEnableThunkReadsTheSlotsAtCallTimeAndDoesNotCallTheOriginal) {
  constexpr std::int64_t kBodyResult = 4343;
  g_enablePullCalls = 0;
  g_enablePullReturns = kBodyResult;
  g_enablePinIds.clear();
  std::memcpy(image_ + kShowEntryRva, kFileShowEntry, sizeof kFileShowEntry);
  std::memcpy(image_ + kEnableEntryRva, kFileEnableEntry, sizeof kFileEnableEntry);
  std::memcpy(image_ + kGlobalLenRva, kFileStock, sizeof kFileStock);
  PutPointer(image_, nevr_combat::binding_wall_script_nodes::nevr_combat::wall_script_nodes::kEnablePullSlotRva,
             reinterpret_cast<const void*>(reinterpret_cast<std::uintptr_t>(&FakeEnablePull)));
  PutPointer(image_, nevr_combat::binding_wall_script_nodes::nevr_combat::wall_script_nodes::kEnableReadActorSlotRva,
             reinterpret_cast<const void*>(reinterpret_cast<std::uintptr_t>(&FakeEnablePin)));
  PutPointer(image_, nevr_combat::binding_wall_script_nodes::nevr_combat::wall_script_nodes::kEnableReadGamespaceSlotRva,
             reinterpret_cast<const void*>(reinterpret_cast<std::uintptr_t>(&FakeEnablePin)));
  PutPointer(image_, nevr_combat::binding_wall_script_nodes::nevr_combat::wall_script_nodes::kEnableReadTypeSlotRva,
             reinterpret_cast<const void*>(reinterpret_cast<std::uintptr_t>(&FakeEnablePin)));
  PutPointer(image_, nevr_combat::binding_wall_script_nodes::nevr_combat::wall_script_nodes::kEnableReadComponentSlotRva,
             reinterpret_cast<const void*>(reinterpret_cast<std::uintptr_t>(&FakeEnablePin)));
  PutPointer(image_, nevr_combat::binding_wall_script_nodes::nevr_combat::wall_script_nodes::kEnableReadEnableSlotRva,
             reinterpret_cast<const void*>(reinterpret_cast<std::uintptr_t>(&FakeEnablePin)));
  PutId(image_, nevr_combat::binding_wall_script_nodes::nevr_combat::wall_script_nodes::kEnablePinActorRva, 41);
  PutId(image_, nevr_combat::binding_wall_script_nodes::nevr_combat::wall_script_nodes::kEnablePinGamespaceRva, 42);
  PutId(image_, nevr_combat::binding_wall_script_nodes::nevr_combat::wall_script_nodes::kEnablePinTypeRva, 43);
  PutId(image_, nevr_combat::binding_wall_script_nodes::nevr_combat::wall_script_nodes::kEnablePinComponentRva, 44);
  PutId(image_, nevr_combat::binding_wall_script_nodes::nevr_combat::wall_script_nodes::kEnablePinEnableRva, 45);
  nevr_combat::binding_wall_script::Register();
  nevr_script_hooks::OnLoaded(nevr_combat::wall_script::kScript, image_);

  nevr_combat::binding_wall_script_nodes::nevr_combat::wall_script_nodes::ActorContext actorCtx{};
  nevr_combat::binding_wall_script_nodes::nevr_combat::wall_script_nodes::NodeOwner owner{};
  owner.actorCtx = &actorCtx;
  nevr_combat::binding_wall_script_nodes::nevr_combat::wall_script_nodes::EnableNodeContext ctx{};
  ctx.owner = &owner;
  ctx.pendingCount = 1;
  EXPECT_EQ(nevr_combat::binding_wall_script_nodes::EnableEntry(&ctx), kBodyResult) << "the thunk returned the body's result";
  EXPECT_EQ(g_enablePullCalls, 1);
  EXPECT_EQ(g_enablePinIds, (std::vector<std::uint32_t>{41, 42, 43, 44, 45}));
}

TEST_F(WallGlobalLenRow, ADifferingShowEntryRowLeavesTheLengthUnhooked) {
  std::memcpy(image_ + kShowEntryRva, kFileShowEntry, sizeof kFileShowEntry);
  image_[kShowEntryRva] = 0xcc;  // the whole script is refused, so the length row is not installed either
  std::memcpy(image_ + kEnableEntryRva, kFileEnableEntry, sizeof kFileEnableEntry);
  std::memcpy(image_ + kGlobalLenRva, kFileStock, sizeof kFileStock);
  const nevr_script_hooks::Hook& row = GlobalLenRow();
  *row.original = nullptr;
  nevr_combat::binding_wall_script::Register();
  nevr_script_hooks::OnLoaded(nevr_combat::wall_script::kScript, image_);
  EXPECT_EQ(*row.original, nullptr);
  EXPECT_EQ(std::memcmp(image_ + kGlobalLenRva, kFileStock, sizeof kFileStock), 0);
  EXPECT_EQ(std::memcmp(image_ + kEnableEntryRva, kFileEnableEntry, sizeof kFileEnableEntry), 0);
}

}  // namespace
