// NEVR-NATIVE-UNIT-EXCLUDED: needs the PC binding of the UMBRAL VEIL wall script on a fake image, and its include of winsock2.h, fatal error winsock2.h No such file
// test_wall_script_binding: the PC binding of the UMBRAL VEIL wall's checked patch of its global data length (RVA 0x5CC0 of
// ac4e9374a146d3a4, src/runtime/combat/bindings/wall_script.cpp). The binding is inert: nothing in the tree calls its
// Register function, so this test calls it itself, against a fake image laid out as the stock script is.
//
// The stock bytes at the site are pinned here as literals taken from the file: ac4e9374a146d3a4.dll, sha256
// 8b979664138be815a0c0b28ce8d2f9474745fb9d212b194f58c592109bc2dd2b, file offset 0x50C0 (RVA 0x5CC0, image base 0x180000000),
// b8 58 01 00 00 c3 (mov eax,0x158; ret). The patched bytes, b8 60 01 00 00 c3 (mov eax,0x160; ret), are the header's
// kGlobalLenWithDecision.
#include <winsock2.h>
#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <cstring>

#include "gtest/gtest.h"
#include "runtime/combat/bindings/wall_script.cpp"
#include "runtime/combat/wall_script.h"
#include "runtime/hook/hook_guard.h"
#include "runtime/hook/script_hooks.h"
#include "runtime/patch/checked_patch.h"

namespace {

// The stock bytes and the patched bytes, from the file (see the header comment). A second copy of the binding's literals, on
// purpose: the test ties the binding to the file, not to itself.
constexpr std::uint8_t kFileStock[6] = {0xb8, 0x58, 0x01, 0x00, 0x00, 0xc3};
constexpr std::uint8_t kFilePatched[6] = {0xb8, 0x60, 0x01, 0x00, 0x00, 0xc3};
constexpr std::size_t kImageBytes = 0x6000;  // covers RVA 0x5CC0 + 6

std::uint32_t Imm32(const std::uint8_t* b) {
  return static_cast<std::uint32_t>(b[1]) | (static_cast<std::uint32_t>(b[2]) << 8) | (static_cast<std::uint32_t>(b[3]) << 16) |
         (static_cast<std::uint32_t>(b[4]) << 24);
}

class WallGlobalLenRow : public ::testing::Test {
 protected:
  void SetUp() override {
    nevr_hook_guard::ResetForTest();
    nevr_script_hooks::ResetForTest();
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

TEST(WallScriptBinding, RowIsTheWallScriptsGlobalLengthSite) {
  EXPECT_EQ(binding_wall_script::kGlobalLenRow.script, nevr_combat::wall_script::kScript);
  EXPECT_EQ(binding_wall_script::kGlobalLenRow.rva, 0x5CC0u);
  EXPECT_EQ(binding_wall_script::kGlobalLenRow.len, 6u);
}

TEST(WallScriptBinding, RowExpectedBytesAreTheStockFileBytes) {
  ASSERT_EQ(binding_wall_script::kGlobalLenRow.len, sizeof kFileStock);
  EXPECT_EQ(std::memcmp(binding_wall_script::kGlobalLenRow.expected, kFileStock, sizeof kFileStock), 0);
}

TEST(WallScriptBinding, RowPatchedBytesAreTheStockFilePatchedBytes) {
  ASSERT_EQ(binding_wall_script::kGlobalLenRow.len, sizeof kFilePatched);
  EXPECT_EQ(std::memcmp(binding_wall_script::kGlobalLenRow.patched, kFilePatched, sizeof kFilePatched), 0);
}

TEST(WallScriptBinding, ImmediatesAreTheHeadersStockAndPatchedLengths) {
  // The binding's own row bytes, compared with the header's stock and patched global lengths (not the test's literal).
  const std::uint8_t* stock = binding_wall_script::kGlobalLenRow.expected;
  const std::uint8_t* patched = binding_wall_script::kGlobalLenRow.patched;
  EXPECT_EQ(stock[0], 0xb8);
  EXPECT_EQ(stock[5], 0xc3);
  EXPECT_EQ(patched[0], 0xb8);
  EXPECT_EQ(patched[5], 0xc3);
  EXPECT_EQ(Imm32(stock), nevr_combat::wall_script::kGlobalLenStock);
  EXPECT_EQ(Imm32(patched), nevr_combat::wall_script::kGlobalLenWithDecision);
}

TEST_F(WallGlobalLenRow, RegisteredRowWritesThePatchedLengthWhenTheStockBytesAreThere) {
  std::memcpy(image_ + 0x5CC0, kFileStock, sizeof kFileStock);
  binding_wall_script::RegisterGlobalLenRow();
  nevr_script_hooks::OnLoaded(nevr_combat::wall_script::kScript, image_);
  EXPECT_EQ(std::memcmp(image_ + 0x5CC0, kFilePatched, sizeof kFilePatched), 0);
}

TEST_F(WallGlobalLenRow, RegisteredRowWritesNothingWhenTheSiteDiffers) {
  const std::uint8_t other[6] = {0xcc, 0xcc, 0xcc, 0xcc, 0xcc, 0xcc};
  std::memcpy(image_ + 0x5CC0, other, sizeof other);
  binding_wall_script::RegisterGlobalLenRow();
  nevr_script_hooks::OnLoaded(nevr_combat::wall_script::kScript, image_);
  EXPECT_EQ(std::memcmp(image_ + 0x5CC0, other, sizeof other), 0);
}

}  // namespace
