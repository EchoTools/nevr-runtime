// The requirements of brief 14, one test each (R1 to R5), plus the rules the table's reader keeps. The values in the fixtures are test data;
// the shipped table's values are checked only for shape (ShippedTableHasFourValidHashes).
#include <gtest/gtest.h>

#include <cstdint>
#include <string>
#include <vector>

#include "cdn/cdn_script_gate.h"
#include "cdn/cdn_scripts.h"
#include "cdn/combat_script_bundle.h"
#include "core/resource_set_registry.h"

namespace {

using namespace nevr_cdn;

constexpr std::uint64_t kOvercharge = 0x4b65d1b0088d2682ULL;
constexpr std::uint64_t kDotField = 0x4e8af51fe7d6af8cULL;
constexpr std::uint64_t kUmbralVeil = 0x94ba7ca09dcf7b0bULL;
constexpr std::uint64_t kNeutron = 0x94ba7ca39fc97e1aULL;
constexpr std::uint64_t kHeal = 0x6a0f689e5b91c666ULL;
constexpr std::uint64_t kDetonator = 0x190ed14fe3da5ed1ULL;
constexpr std::uint64_t kBarrier = 0xb87ba2039b049d5eULL;
constexpr std::uint64_t kOtherType = 0x7b9a4c9fd03f37ebULL;
constexpr std::size_t kFour = 4;
constexpr const char* kFixtureSha = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";

// The v1 manifest's shape: the label with its four script records and one other record, and no `scripts` list.
Manifest V1Manifest(const char* platform = kWindowsX64.name) {
  Manifest m;
  m.labels = {"lobby_posters", kBundleLabel};
  for (const std::uint64_t name : {kOvercharge, kDotField, kUmbralVeil, kNeutron}) {
    Entry e;
    e.label = kBundleLabel;
    e.platform = platform;
    e.type = nevr_resource_sets::kScriptType;
    e.name = name;
    m.entries.push_back(e);
  }
  Entry other;
  other.label = kBundleLabel;
  other.platform = platform;
  other.type = kOtherType;
  other.name = 0x1;
  m.entries.push_back(other);
  return m;
}

std::vector<BundledScript> FixtureRows(const char* sha) {
  std::vector<BundledScript> rows;
  for (std::size_t i = 0; i < kCombatScriptCount; ++i) {
    BundledScript r = kCombatScripts[i];
    r.stock_sha256 = sha;
    rows.push_back(r);
  }
  return rows;
}

// The gate over a manifest with no v2 manifest behind it: the registrar claims each copy (accepting the one stock hash the fixture knows),
// no script file is on disk, and the gate decides from what was held.
std::vector<GatedLabel> GateWithRegistrar(const Manifest& m, const std::string& acceptedSha) {
  const auto held = [](const std::string&, std::uint64_t) { return false; };
  const auto claim = [&acceptedSha](const std::string&, const ScriptEntry& s, bool) {
    ScriptClaim c;
    c.ok = s.stock_sha256 == acceptedSha;
    c.reason = c.ok ? "" : "stock_hash";
    return c;
  };
  const auto withdraw = [](const std::string&) {};
  const ScriptRegistration reg = RegisterScriptLabels(m, kWindowsX64, held, claim, withdraw, false);
  const auto present = [](std::uint64_t) { return false; };
  const auto heldAfter = [&reg](const std::string& label, std::uint64_t name) {
    for (const auto& h : reg.held) {
      if (h.first == label && h.second == name) return true;
    }
    return false;
  };
  const auto listed = [&m](const std::string& label, std::uint64_t name) { return ListsScript(m, kWindowsX64, label, name); };
  std::vector<GatedLabel> gated = GateRefusals(reg.refused);
  for (GatedLabel& g : GateScripts(m, kWindowsX64, present, heldAfter, listed)) {
    bool already = false;
    for (const GatedLabel& r : gated) already = already || r.label == g.label;
    if (!already) gated.push_back(std::move(g));
  }
  return gated;
}

// R1: the four names resolve from the table into ScriptEntry rows for windows-x86_64 with the right stock_source; another platform has none.
TEST(CombatScriptBundle, FourNamesResolveForWindowsWithTheirStockSource) {
  Manifest m = V1Manifest();
  const BundleOutcome o = ApplyBundledScripts(m, kWindowsX64, kBundleLabel, kCombatScripts, kCombatScriptCount);
  EXPECT_EQ(o.added, kFour);
  EXPECT_EQ(o.withheld, 0u);
  ASSERT_EQ(m.scripts.size(), kFour);
  const struct {
    std::uint64_t name;
    std::uint64_t source;
  } want[] = {{kOvercharge, kHeal}, {kDotField, kDetonator}, {kUmbralVeil, kBarrier}, {kNeutron, kBarrier}};
  constexpr std::size_t kHexSha256Length = 64;  // a SHA-256 in lowercase hex
  for (std::size_t i = 0; i < kFour; ++i) {
    EXPECT_EQ(m.scripts[i].name, want[i].name);
    EXPECT_EQ(m.scripts[i].stock_source, want[i].source);
    EXPECT_EQ(m.scripts[i].platform, std::string(kWindowsX64.name));
    EXPECT_EQ(m.scripts[i].label, std::string(kBundleLabel));
    EXPECT_EQ(m.scripts[i].stock_sha256.size(), kHexSha256Length);
  }
}

TEST(CombatScriptBundle, AnotherPlatformHasNoRow) {
  Manifest m = V1Manifest(kAndroidArm64.name);
  const BundleOutcome o = ApplyBundledScripts(m, kAndroidArm64, kBundleLabel, kCombatScripts, kCombatScriptCount);
  EXPECT_EQ(o.added, 0u);
  EXPECT_EQ(o.withheld, 0u);
  EXPECT_TRUE(m.scripts.empty());
}

// R2: with no v2 manifest (the v1 shape) the rows are in the label's scripts list.
TEST(CombatScriptBundle, V1ManifestGetsTheLabelsScriptsList) {
  Manifest m = V1Manifest();
  ApplyBundledScripts(m, kWindowsX64, kBundleLabel, kCombatScripts, kCombatScriptCount);
  EXPECT_EQ(ScriptLabels(m, kWindowsX64), std::vector<std::string>{kBundleLabel});
  for (const std::uint64_t name : {kOvercharge, kDotField, kUmbralVeil, kNeutron}) {
    EXPECT_TRUE(ListsScript(m, kWindowsX64, kBundleLabel, name));
  }
}

// A manifest that lists scripts for the label (v2) wins: the table is not read.
TEST(CombatScriptBundle, ManifestThatListsScriptsWins) {
  Manifest m = V1Manifest();
  m.scripts.push_back(ScriptEntry{kBundleLabel, kWindowsX64.name, kOvercharge, kHeal, kFixtureSha});
  const BundleOutcome o = ApplyBundledScripts(m, kWindowsX64, kBundleLabel, kCombatScripts, kCombatScriptCount);
  EXPECT_EQ(o.added, 0u);
  EXPECT_STREQ(o.skipped, kBundleManifestLists);
  EXPECT_EQ(m.scripts.size(), 1u);
}

TEST(CombatScriptBundle, NoLabelNoRows) {
  Manifest m = V1Manifest();
  m.labels = {"lobby_posters"};
  const BundleOutcome o = ApplyBundledScripts(m, kWindowsX64, kBundleLabel, kCombatScripts, kCombatScriptCount);
  EXPECT_EQ(o.added, 0u);
  EXPECT_STREQ(o.skipped, kBundleNoLabel);
  EXPECT_TRUE(m.scripts.empty());
}

// A row is read only for a script the label's own records name.
TEST(CombatScriptBundle, OnlyScriptsTheLabelNamesGetRows) {
  Manifest m = V1Manifest();
  m.entries.erase(m.entries.begin());  // Overcharge's record is gone
  const BundleOutcome o = ApplyBundledScripts(m, kWindowsX64, kBundleLabel, kCombatScripts, kCombatScriptCount);
  constexpr std::size_t kRowsWithOverchargeGone = 3;  // four rows less the one whose record was removed
  EXPECT_EQ(o.added, kRowsWithOverchargeGone);
  EXPECT_FALSE(ListsScript(m, kWindowsX64, kBundleLabel, kOvercharge));
}

// R3: with a fixture stock_sha256 (test data only), the gate passes for the four names with no v2 manifest.
TEST(CombatScriptBundle, GatePassesWithFixtureHashAndNoV2Manifest) {
  Manifest m = V1Manifest();
  const std::vector<BundledScript> rows = FixtureRows(kFixtureSha);
  ASSERT_EQ(ApplyBundledScripts(m, kWindowsX64, kBundleLabel, rows.data(), rows.size()).added, kFour);
  EXPECT_TRUE(GateWithRegistrar(m, kFixtureSha).empty());
}

// The same manifest with no bundle is refused: the gate's answer today.
TEST(CombatScriptBundle, GateRefusesTheV1ManifestWithNoBundle) {
  const Manifest m = V1Manifest();
  const std::vector<GatedLabel> gated = GateWithRegistrar(m, kFixtureSha);
  ASSERT_EQ(gated.size(), 1u);
  EXPECT_EQ(gated[0].label, std::string(kBundleLabel));
  EXPECT_EQ(gated[0].reason, std::string(kGateUndelivered));
  EXPECT_EQ(gated[0].scripts.size(), kFour);
}

// R4: an empty or malformed stock_sha256 makes no row, so the label is refused exactly as it is without the bundle.
TEST(CombatScriptBundle, EmptyHashMakesNoRowAndTheLabelIsRefused) {
  for (const char* bad : {"", "ABCDEF", "0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF"}) {
    Manifest m = V1Manifest();
    const std::vector<BundledScript> rows = FixtureRows(bad);
    const BundleOutcome o = ApplyBundledScripts(m, kWindowsX64, kBundleLabel, rows.data(), rows.size());
    EXPECT_EQ(o.added, 0u) << bad;
    EXPECT_EQ(o.withheld, kFour) << bad;
    EXPECT_TRUE(m.scripts.empty()) << bad;
    const std::vector<GatedLabel> gated = GateWithRegistrar(m, kFixtureSha);
    ASSERT_EQ(gated.size(), 1u) << bad;
    EXPECT_EQ(gated[0].reason, std::string(kGateUndelivered)) << bad;
  }
}

// The shipped table holds four valid 64-hex values, none empty.
TEST(CombatScriptBundle, ShippedTableHasFourValidHashes) {
  ASSERT_EQ(kCombatScriptCount, kFour);
  for (std::size_t i = 0; i < kCombatScriptCount; ++i) {
    EXPECT_TRUE(IsSha256Hex(kCombatScripts[i].stock_sha256)) << i;
  }
}

// R5: a row's name is never a stock hash: the copies are new ids, and no two rows share a name.
TEST(CombatScriptBundle, NoRowNamesAStockHashAsItsOwn) {
  for (std::size_t i = 0; i < kCombatScriptCount; ++i) {
    EXPECT_NE(kCombatScripts[i].name, kCombatScripts[i].stock_source) << i;
    for (std::size_t j = 0; j < kCombatScriptCount; ++j) {
      EXPECT_NE(kCombatScripts[i].name, kCombatScripts[j].stock_source) << i << "," << j;
      if (i != j) {
        EXPECT_NE(kCombatScripts[i].name, kCombatScripts[j].name) << i << "," << j;
      }
    }
  }
}

}  // namespace
