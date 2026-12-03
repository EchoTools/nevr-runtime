// #1774 / ADR 0034 rule 1: PatchBytes is the one PC byte write. It writes only over the bytes it was written against,
// refuses a second owner of a site, records what it wrote in HookGuard, and logs each refusal at Warning.

#include <gtest/gtest.h>

#include <cstring>
#include <string>
#include <vector>

#include "core/logging.h"
#include "runtime/hook/hook_guard.h"
#include "runtime/hook/patching.h"
#include "runtime/hook/write_ranges.h"

namespace {

std::vector<std::string> g_lines;
std::vector<EchoVR::LogLevel> g_levels;

void CaptureLog(EchoVR::LogLevel level, const CHAR* message) {
  g_levels.push_back(level);
  g_lines.push_back(message);
}

bool AnyLineContains(const char* needle) {
  for (const std::string& line : g_lines) {
    if (line.find(needle) != std::string::npos) return true;
  }
  return false;
}

bool AnyWarningContains(const char* needle) {
  for (std::size_t i = 0; i < g_lines.size(); ++i) {
    if (g_levels[i] == EchoVR::LogLevel::Warning && g_lines[i].find(needle) != std::string::npos) return true;
  }
  return false;
}

// Writes `bytes` into a page the test owns, lifting its protection for the store as the game's own pages need.
void Poke(void* site, const void* bytes, std::size_t size) {
  DWORD old = 0;
  ASSERT_TRUE(VirtualProtect(site, size, PAGE_EXECUTE_READWRITE, &old));
  std::memcpy(site, bytes, size);
  DWORD ignored = 0;
  ASSERT_TRUE(VirtualProtect(site, size, old, &ignored));
}

class PatchBytesTest : public ::testing::Test {
 protected:
  void SetUp() override {
    nevr_hook_guard::ResetForTest();
    nevr_write_ranges::ResetForTest();
    g_lines.clear();
    g_levels.clear();
    SetBootLogSink(&CaptureLog);
    page_ = VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READ);
    ASSERT_NE(page_, nullptr);
    site_ = static_cast<unsigned char*>(page_) + 0x40;
  }

  void TearDown() override {
    VirtualFree(page_, 0, MEM_RELEASE);
    nevr_hook_guard::ResetForTest();
    nevr_write_ranges::ResetForTest();
    SetBootLogSink(nullptr);
  }

  void* page_ = nullptr;
  unsigned char* site_ = nullptr;
};

// The stock bytes of the game's `test al, 1` at a headless gate (#1774 row P1): stock A8 01, patched A8 00.
constexpr unsigned char kStock[2] = {0xA8, 0x01};
constexpr unsigned char kPatched[2] = {0xA8, 0x00};

TEST_F(PatchBytesTest, WritesOverTheExpectedBytesRecordsTheOwnerAndIsNoDetour) {
  Poke(site_, kStock, sizeof(kStock));
  ASSERT_TRUE(PatchBytes(site_, kStock, kPatched, "headless renderer gate"));
  EXPECT_EQ(std::memcmp(site_, kPatched, sizeof(kPatched)), 0);
  const char* owner = nevr_hook_guard::OwnerOf(site_);
  ASSERT_NE(owner, nullptr) << "the site must be recorded in HookGuard";
  EXPECT_STREQ(owner, "headless renderer gate");
  EXPECT_FALSE(nevr_hook_guard::IsOurDetour(site_)) << "a patched address is no function's detour";
  nevr_hook_guard::Overlap hit{};
  ASSERT_TRUE(nevr_hook_guard::FindOverlap(site_, 1, &hit));
  EXPECT_STREQ(hit.kind, "bytes") << "the record is a byte patch, not a detour or a slot";
  EXPECT_STREQ(hit.name, "headless renderer gate");
}

TEST_F(PatchBytesTest, RefusesAWrongExpectedAndWritesNothingButLogsAtWarning) {
  const unsigned char wrong[2] = {0x00, 0x00};
  Poke(site_, kStock, sizeof(kStock));
  EXPECT_FALSE(PatchBytes(site_, wrong, kPatched, "headless renderer gate"));
  EXPECT_EQ(std::memcmp(site_, kStock, sizeof(kStock)), 0) << "nothing is written when the bytes differ";
  EXPECT_EQ(nevr_hook_guard::OwnerOf(site_), nullptr) << "a refused write records nothing";
  EXPECT_TRUE(AnyWarningContains("reason=bytes_changed")) << "the refusal is logged at Warning";
  EXPECT_TRUE(AnyWarningContains("expected=0000")) << "Rule 6: the expected bytes are logged";
  EXPECT_TRUE(AnyWarningContains("actual=a801")) << "Rule 6: the actual bytes are logged";
}

TEST_F(PatchBytesTest, RefusesASecondOwnerOfASiteAndNamesTheFirst) {
  Poke(site_, kStock, sizeof(kStock));
  ASSERT_TRUE(PatchBytes(site_, kStock, kPatched, "first owner"));
  const unsigned char other[2] = {0xA8, 0x02};
  EXPECT_FALSE(PatchBytes(site_, kPatched, other, "second owner"));
  EXPECT_EQ(std::memcmp(site_, kPatched, sizeof(kPatched)), 0) << "the second owner writes nothing";
  EXPECT_STREQ(nevr_hook_guard::OwnerOf(site_), "first owner") << "the record keeps the first owner";
  EXPECT_TRUE(AnyWarningContains("reason=owned")) << "the refusal says why";
  EXPECT_TRUE(AnyWarningContains("owner=first owner")) << "the refusal names the owner";
}

TEST_F(PatchBytesTest, RefusesAPageThatCannotBeLiftedAndWritesNothing) {
  Poke(site_, kStock, sizeof(kStock));
  const bool wrote = PatchBytesWithOps(
      site_, kStock, kPatched, sizeof(kStock), "lift refused",
      [](LPVOID, SIZE_T, DWORD, PDWORD) -> BOOL {
        SetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
      },
      [](HANDLE, LPCVOID, SIZE_T) -> BOOL { return TRUE; });
  EXPECT_FALSE(wrote);
  EXPECT_EQ(std::memcmp(site_, kStock, sizeof(kStock)), 0);
  EXPECT_EQ(nevr_hook_guard::OwnerOf(site_), nullptr);
  EXPECT_TRUE(AnyWarningContains("reason=protect_failed"));
}

TEST_F(PatchBytesTest, RefusesAMissingNameAnEmptyPatchAndAnOversizedOne) {
  Poke(site_, kStock, sizeof(kStock));
  EXPECT_FALSE(PatchBytes(site_, kStock, kPatched, nullptr)) << "the name is required (N84)";
  EXPECT_FALSE(PatchBytes(site_, kStock, kPatched, 0, "empty")) << "a zero-size patch is refused";
  unsigned char big[nevr_patch_bytes::kMaxPatchBytes + 1] = {};
  EXPECT_FALSE(PatchBytes(site_, big, big, sizeof(big), "oversized")) << "a patch over the bound is refused";
  EXPECT_EQ(std::memcmp(site_, kStock, sizeof(kStock)), 0);
  EXPECT_TRUE(AnyWarningContains("reason=no_name"));
  EXPECT_TRUE(AnyWarningContains("reason=too_long"));
}

TEST_F(PatchBytesTest, AGuardedPatchReportsAnOverwriteByAnotherWriter) {
  Poke(site_, kStock, sizeof(kStock));
  ASSERT_TRUE(PatchBytes(site_, kStock, kPatched, "headless renderer gate"));
  EXPECT_EQ(nevr_hook_guard::VerifyAll("clean"), 0);
  const unsigned char rewritten[2] = {0xA8, 0x03};
  Poke(site_, rewritten, sizeof(rewritten));
  EXPECT_EQ(nevr_hook_guard::VerifyAll("after a rewrite"), 1) << "HookGuard watches the bytes the patch wrote";
  EXPECT_TRUE(AnyWarningContains("hook overwritten name=headless renderer gate"));
}

TEST_F(PatchBytesTest, AFlushFailureAfterAGoodWriteIsLoggedAndTheBytesStayRecorded) {
  Poke(site_, kStock, sizeof(kStock));
  const bool wrote = PatchBytesWithOps(
      site_, kStock, kPatched, sizeof(kStock), "flush failed",
      [](LPVOID address, SIZE_T size, DWORD newProtect, PDWORD oldProtect) -> BOOL {
        return VirtualProtect(address, size, newProtect, oldProtect);
      },
      [](HANDLE, LPCVOID, SIZE_T) -> BOOL {
        SetLastError(ERROR_GEN_FAILURE);
        return FALSE;
      });
  EXPECT_TRUE(wrote) << "the bytes landed and cannot be taken back, so the patch stands and the failure is reported";
  EXPECT_EQ(std::memcmp(site_, kPatched, sizeof(kPatched)), 0);
  EXPECT_STREQ(nevr_hook_guard::OwnerOf(site_), "flush failed");
  EXPECT_TRUE(AnyWarningContains("reason=flush_failed"));
}

// A writer that runs again under its own name (the matchmaker DLL reloads per lobby) is not a second owner: the rewrite
// retires the record it holds and writes again (#1774).
TEST_F(PatchBytesTest, RewriteByTheSameOwnerRetiresItsRecordAndWritesAgain) {
  Poke(site_, kStock, sizeof(kStock));
  ASSERT_TRUE(PatchBytes(site_, kStock, kPatched, "matchmaker host"));
  const unsigned char again[2] = {0xA8, 0x02};
  ASSERT_TRUE(PatchBytesRewrite(site_, kPatched, again, sizeof(again), "matchmaker host"));
  EXPECT_EQ(std::memcmp(site_, again, sizeof(again)), 0);
  EXPECT_STREQ(nevr_hook_guard::OwnerOf(site_), "matchmaker host") << "the rewrite records its owner again";
  EXPECT_FALSE(AnyWarningContains("reason=owned")) << "the same owner's rewrite is not a second owner";
}

TEST_F(PatchBytesTest, RewriteByAnotherOwnerIsRefusedAndNamesTheFirst) {
  Poke(site_, kStock, sizeof(kStock));
  ASSERT_TRUE(PatchBytes(site_, kStock, kPatched, "first owner"));
  const unsigned char other[2] = {0xA8, 0x02};
  EXPECT_FALSE(PatchBytesRewrite(site_, kPatched, other, sizeof(other), "second owner"));
  EXPECT_EQ(std::memcmp(site_, kPatched, sizeof(kPatched)), 0) << "the second owner writes nothing";
  EXPECT_STREQ(nevr_hook_guard::OwnerOf(site_), "first owner") << "the record keeps the first owner";
  EXPECT_TRUE(AnyWarningContains("reason=owned"));
  EXPECT_TRUE(AnyWarningContains("owner=first owner"));
}

}  // namespace
