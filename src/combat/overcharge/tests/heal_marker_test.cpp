// Tests for the heal marker route: heal_marker.h (the route of a heal amount, this client's own use, the declined count), and the
// detour in front of the heal body (runtime/combat/bindings/heal_server.cpp). The binding is included whole, so the detour is compiled
// from the same source the PC build compiles. Native: no Windows header and no Wine.
//
// A marker never reaches the body, so the marker cases pass the detour no object or a stand-in one (g_selfObject, whose address a use
// records); the route reads no other field of `self`. The pass-through of a
// non-marker to the body needs a full object and is covered by heal_server_binding_test (Wine). Every fake writes its arguments and its
// calls into the one record below, and each case reads its own fields.

#include "runtime/combat/bindings/heal_server.cpp"

#include <gtest/gtest.h>

#include <array>
#include <cstring>

#include <cstdint>
#include <limits>
#include <optional>

#include "runtime/patch/powerboost_rules.h"

namespace {

namespace bh = nevr_combat::binding_heal_server;
namespace oc = nevr_combat::overcharge;
namespace pbr = ::nevr_powerboost;

// The amounts. A use is 1,000,000 + dr_permille * 1000 + seconds; the rez flag adds 2,000,000 (powerboost_rules.h).
constexpr float kHealAmount = 20.0f;
constexpr float kLargestHeal = 999999.0f;               // just below the first marker band
constexpr float kHealBandAmount = 5000000.0f;           // [5e6, 6e6): a heal
constexpr float kAboveUnlinkBand = 7000000.0f;          // [7e6, ...): a heal
constexpr float kUseAmount = 1020010.0f;                // use: dr 20, 10 s
constexpr float kUseBandBottom = 1000000.0f;            // use: dr 0, 0 s
constexpr float kUseBandTop = 1999999.0f;               // use: dr 999, 999 s (the largest v)
constexpr float kRezUseAmount = 3020010.0f;             // use with rez: dr 20, 10 s
constexpr float kRezUseBottom = 3000000.0f;             // use with rez: dr 0, 0 s
constexpr float kLinkAmount = 2020010.0f;               // link: dr 20, 10 s
constexpr float kRezLinkAmount = 4020010.0f;            // link with rez
constexpr float kUnlinkAmount = 6000000.0f;             // unlink
constexpr float kUnlinkWithValue = 6000005.0f;          // unlink with a value past its base (ignored)
constexpr float kDeclinedUse = 1999999.75f;             // v rounds to 1,000,000: malformed, declined
constexpr float kDeclinedRezUse = 3999999.75f;          // declined, with rez
// A link whose v rounds to 1,000,000: malformed, declined. Both are exact in float: 2,999,999.5 lies where floats step by 0.25,
// and 4,999,999.5 where they step by 0.5 (4,999,999.75 would round to 5,000,000).
constexpr float kDeclinedLink = 2999999.5f;
constexpr float kDeclinedRezLink = 4999999.5f;          // the same link with rez

constexpr std::uint32_t kDamageable = 7;
constexpr std::uintptr_t kSelfDcs = 0x2000;      // the damageable system the test's client uses
constexpr std::uint64_t kQuietPeriods = 2;       // a wait of two quiet periods, in the flush test
constexpr std::uint32_t kIndexWithHighBits = 0x00010007u;  // the index is 16 bits: the damageable is 7
constexpr std::uint32_t kUseDr = 20;
constexpr std::uint32_t kUseSeconds = 10;
constexpr std::uint32_t kTopDr = 999;
constexpr std::uint32_t kTopSeconds = 999;
constexpr float kUnitMultiplier = 1.0f;

constexpr std::uint64_t kUseAtMs = 1000;
constexpr std::uint64_t kLinkAtMs = 2000;
constexpr std::uint64_t kBoostedUntilMs = kUseAtMs + kUseSeconds * oc::kMsPerSecond;
// LinkMarker at kLinkAtMs for the use above: 2,000,000 + dr 20 * 1000 + the 9 seconds left (10 s less 1 s).
constexpr float kLinkMarkerAfterUse = 2020009.0f;
constexpr std::uint64_t kLeftSecondsAfterUse = 9;

// The declined count's timeline. Each decline is at its own time, so the quiet periods are exact.
constexpr std::uint64_t kFirstRestAtMs = 100;
constexpr std::uint64_t kSilentAtMs = 200;
constexpr std::uint64_t kSummaryAtMs = kFirstRestAtMs + oc::kDeclinedQuietMs;
constexpr std::uint64_t kGapAfterSummaryMs = 100;
constexpr std::uint64_t kLaterAtMs = kSummaryAtMs + kGapAfterSummaryMs;
constexpr std::uint64_t kOneMsEarlier = 1;
constexpr std::uint32_t kSilentCount = oc::kDeclinedFirstRest + 1;   // the decline after kFirstRest: 34
constexpr std::uint32_t kSummaryCount = kSilentCount + 1;            // 35, covered by the summary
constexpr std::uint32_t kLaterCount = kSummaryCount + 1;             // 36, counted and not yet written
constexpr std::uint32_t kFirstDeclineCount = 1;

// The object the detour is given as `self`: a use records its address (the damageable system); the marker path reads nothing else of it.
char g_selfObject = 0;

// The fakes' record. Each fake writes into this one object, so no case reads a value another fake wrote.
struct Record {
  int sendUseCalls = 0;
  oc::OverchargeUse lastUse{};
  int declinedCalls = 0;
  oc::DeclinedReport lastDeclined{};
  float lastDeclinedAmount = 0.0f;
  std::uint32_t lastDeclinedDamageable = 0;
  int flushedCalls = 0;
  std::uint32_t lastFlushed = 0;
  std::uint64_t clockMs = 0;
  int weaponCalls = 0;
};
Record g_rec;

void SendUseFake(const oc::OverchargeUse& use) {
  ++g_rec.sendUseCalls;
  g_rec.lastUse = use;
}
void DeclinedFake(const oc::DeclinedReport& report, float amount, std::uint32_t damageable) {
  ++g_rec.declinedCalls;
  g_rec.lastDeclined = report;
  g_rec.lastDeclinedAmount = amount;
  g_rec.lastDeclinedDamageable = damageable;
}
void FlushedFake(std::uint32_t count) {
  ++g_rec.flushedCalls;
  g_rec.lastFlushed = count;
}
std::uint64_t ClockFake() { return g_rec.clockMs; }
// The heal body's first call; a marker must never make it.
float WeaponFake(void*, std::uint32_t) {
  ++g_rec.weaponCalls;
  return kUnitMultiplier;
}

// The stock HealServer's fake: it records each argument in its own record (the pass-through cases read it).
struct StockRecord {
  int calls = 0;
  void* self = nullptr;
  std::uint32_t index = 0;
  float amount = 0.0f;
  std::uint64_t a4 = 0;
  std::uint64_t a5 = 0;
};
StockRecord g_stockRec;
void StockFake(void* self, std::uint32_t index, float amount, std::uint64_t a4, std::uint64_t a5) {
  ++g_stockRec.calls;
  g_stockRec.self = self;
  g_stockRec.index = index;
  g_stockRec.amount = amount;
  g_stockRec.a4 = a4;
  g_stockRec.a5 = a5;
}

void Reset() {
  g_rec = Record{};
  g_stockRec = StockRecord{};
  bh::g_stock_heal = &StockFake;
  bh::g_markers = bh::MarkerSink{&SendUseFake, &DeclinedFake, &FlushedFake, &ClockFake};
  bh::g_server = false;
  bh::g_client_use = oc::ClientUse{};
  bh::g_declined = oc::DeclinedCount{};
  bh::g_pc = bh::PcFunctions{};
  bh::g_pc.update_weapon_system = &WeaponFake;
}

// The values EchoCombat's Hooked_Heal and FlushDeclined use, pinned as literals: the tests below read the constants by name, so a
// changed constant would move their expectations with it. A changed value fails here.
constexpr std::uint32_t kEcDeclinedEachLines = 32;
constexpr std::uint64_t kEcDeclinedQuietSeconds = 10;
constexpr std::uint32_t kIndexMask = 0xffffu;  // the index is 16 bits

TEST(HealMarkerConstants, TheDeclinedBoundsAndTheIndexWidthAreEcs) {
  EXPECT_EQ(oc::kDeclinedEachLines, kEcDeclinedEachLines);
  EXPECT_EQ(oc::kDeclinedQuietSeconds, kEcDeclinedQuietSeconds);
  EXPECT_EQ(oc::kDamageableMask, kIndexMask);
}

// ---- the route of a heal amount

TEST(HealMarkerRoute, PlainHealAmountsAreHeals) {
  for (const float amount : {0.0f, kHealAmount, kLargestHeal, kHealBandAmount, kAboveUnlinkBand,
                             std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity()}) {
    EXPECT_EQ(oc::DecideHeal(amount, kDamageable, false).route, oc::HealRoute::kHeal) << "amount " << amount;
    EXPECT_EQ(oc::DecideHeal(amount, kDamageable, true).route, oc::HealRoute::kHeal) << "server, amount " << amount;
  }
}

TEST(HealMarkerRoute, ClientUseDecodesToItsFieldsAndNamesTheDamageable) {
  const oc::HealDecision d = oc::DecideHeal(kUseAmount, kDamageable, false);
  EXPECT_EQ(d.route, oc::HealRoute::kClientUse);
  EXPECT_EQ(d.use.damageable, kDamageable);
  EXPECT_EQ(d.use.drPermille, kUseDr);
  EXPECT_EQ(d.use.seconds, kUseSeconds);
  EXPECT_FALSE(d.use.rez);
}

TEST(HealMarkerRoute, UseBandEndsDecodeToTheirExtremes) {
  const oc::HealDecision bottom = oc::DecideHeal(kUseBandBottom, kDamageable, false);
  EXPECT_EQ(bottom.route, oc::HealRoute::kClientUse);
  EXPECT_EQ(bottom.use.drPermille, 0u);
  EXPECT_EQ(bottom.use.seconds, 0u);
  const oc::HealDecision top = oc::DecideHeal(kUseBandTop, kDamageable, false);
  EXPECT_EQ(top.route, oc::HealRoute::kClientUse);
  EXPECT_EQ(top.use.drPermille, kTopDr);
  EXPECT_EQ(top.use.seconds, kTopSeconds);
}

TEST(HealMarkerRoute, RezUseCarriesRez) {
  const oc::HealDecision d = oc::DecideHeal(kRezUseAmount, kDamageable, false);
  EXPECT_EQ(d.route, oc::HealRoute::kClientUse);
  EXPECT_TRUE(d.use.rez);
  EXPECT_EQ(d.use.drPermille, kUseDr);
  EXPECT_EQ(d.use.seconds, kUseSeconds);
  const oc::HealDecision bottom = oc::DecideHeal(kRezUseBottom, kDamageable, false);
  EXPECT_EQ(bottom.route, oc::HealRoute::kClientUse);
  EXPECT_TRUE(bottom.use.rez);
}

TEST(HealMarkerRoute, AUseIsNeverSentFromTheServer) {
  EXPECT_EQ(oc::DecideHeal(kUseAmount, kDamageable, true).route, oc::HealRoute::kSwallow);
  EXPECT_EQ(oc::DecideHeal(kRezUseAmount, kDamageable, true).route, oc::HealRoute::kSwallow);
}

TEST(HealMarkerRoute, AMalformedLinkIsDeclinedOnEitherRole) {
  for (const bool server : {false, true}) {
    const oc::HealDecision d = oc::DecideHeal(kDeclinedLink, kDamageable, server);
    EXPECT_EQ(d.route, oc::HealRoute::kDeclined) << "server " << server;
    EXPECT_FALSE(d.rez) << "server " << server;
    const oc::HealDecision rez = oc::DecideHeal(kDeclinedRezLink, kDamageable, server);
    EXPECT_EQ(rez.route, oc::HealRoute::kDeclined) << "server " << server;
    EXPECT_TRUE(rez.rez) << "server " << server;
  }
}

TEST(HealMarkerRoute, LinkAndUnlinkDoNothingOnEitherRole) {
  for (const bool server : {false, true}) {
    EXPECT_EQ(oc::DecideHeal(kLinkAmount, kDamageable, server).route, oc::HealRoute::kSwallow) << "server " << server;
    EXPECT_EQ(oc::DecideHeal(kRezLinkAmount, kDamageable, server).route, oc::HealRoute::kSwallow) << "server " << server;
    EXPECT_EQ(oc::DecideHeal(kUnlinkAmount, kDamageable, server).route, oc::HealRoute::kSwallow) << "server " << server;
    EXPECT_EQ(oc::DecideHeal(kUnlinkWithValue, kDamageable, server).route, oc::HealRoute::kSwallow) << "server " << server;
  }
}

TEST(HealMarkerRoute, AMalformedUseIsDeclinedOnEitherRole) {
  for (const bool server : {false, true}) {
    const oc::HealDecision d = oc::DecideHeal(kDeclinedUse, kDamageable, server);
    EXPECT_EQ(d.route, oc::HealRoute::kDeclined) << "server " << server;
    EXPECT_FALSE(d.rez) << "server " << server;
    const oc::HealDecision rez = oc::DecideHeal(kDeclinedRezUse, kDamageable, server);
    EXPECT_EQ(rez.route, oc::HealRoute::kDeclined) << "server " << server;
    EXPECT_TRUE(rez.rez) << "server " << server;
  }
}

// ---- this client's own use

TEST(HealMarkerClientUse, RecordsTheUseTheLinkMarkerReadsAndItsBoostEnd) {
  oc::ClientUse state;
  oc::RecordClientUse(state, oc::OverchargeUse{kDamageable, kUseDr, kUseSeconds, false}, kUseAtMs, kSelfDcs);
  EXPECT_EQ(state.dcs, kSelfDcs);
  EXPECT_EQ(state.use.usedAt, kUseAtMs);
  EXPECT_EQ(state.use.drPermille, kUseDr);
  EXPECT_EQ(state.use.seconds, kUseSeconds);
  EXPECT_FALSE(state.use.rez);
  EXPECT_EQ(state.damageable, kDamageable);
  EXPECT_EQ(state.boostedUntilMs, kBoostedUntilMs);
  // The link marker the cone sends for a link made at kLinkAtMs (powerboost_rules.h LinkMarker): the seconds left, rounded up.
  EXPECT_EQ(pbr::LinkMarker(state.use, true, kLinkAtMs), kLinkMarkerAfterUse);
  EXPECT_EQ(pbr::LeftSeconds(state.use, kLinkAtMs), kLeftSecondsAfterUse);
}

// ---- the declined count

TEST(HealMarkerDeclined, EachOfTheFirstWritesItsLineThenTheRestAreCountedUntilAQuietSummary) {
  oc::DeclinedCount c;
  for (std::uint32_t i = 1; i <= oc::kDeclinedEachLines; ++i) {
    const oc::DeclinedReport r = c.Decline(i);
    EXPECT_EQ(r.line, oc::DeclinedLine::kEach) << "decline " << i;
    EXPECT_EQ(r.count, i) << "decline " << i;
    EXPECT_EQ(r.first, i == 1) << "decline " << i;
  }
  const oc::DeclinedReport first_rest = c.Decline(kFirstRestAtMs);
  EXPECT_EQ(first_rest.line, oc::DeclinedLine::kFirstRest);
  EXPECT_EQ(first_rest.count, oc::kDeclinedFirstRest);
  EXPECT_FALSE(first_rest.first);

  const oc::DeclinedReport silent = c.Decline(kSilentAtMs);
  EXPECT_EQ(silent.line, oc::DeclinedLine::kNone);
  EXPECT_EQ(silent.count, kSilentCount);

  const oc::DeclinedReport summary = c.Decline(kSummaryAtMs);
  EXPECT_EQ(summary.line, oc::DeclinedLine::kSummary);
  EXPECT_EQ(summary.count, kSummaryCount);

  const oc::DeclinedReport later = c.Decline(kLaterAtMs);
  EXPECT_EQ(later.line, oc::DeclinedLine::kNone);
  EXPECT_EQ(later.count, kLaterCount);
}

TEST(HealMarkerDeclined, FlushWritesTheUncoveredCountOnlyAfterAQuietPeriodAndOnce) {
  oc::DeclinedCount c;
  for (std::uint32_t i = 1; i <= oc::kDeclinedEachLines; ++i) c.Decline(i);
  c.Decline(kFirstRestAtMs);                    // kFirstRest: covers 33
  c.Decline(kSilentAtMs);                       // 34, not written
  c.Decline(kSummaryAtMs);                      // the summary: covers 35
  c.Decline(kLaterAtMs);                        // 36, not written
  EXPECT_EQ(c.Count(), kLaterCount);
  const std::uint64_t lastDeclineMs = kLaterAtMs;
  EXPECT_FALSE(c.Flush(lastDeclineMs + oc::kDeclinedQuietMs - kOneMsEarlier).has_value());
  const std::optional<std::uint32_t> flushed = c.Flush(lastDeclineMs + oc::kDeclinedQuietMs);
  ASSERT_TRUE(flushed.has_value());
  EXPECT_EQ(*flushed, kLaterCount);
  const std::uint64_t flushAgainMs = lastDeclineMs + oc::kDeclinedQuietMs + oc::kDeclinedQuietMs;
  EXPECT_FALSE(c.Flush(flushAgainMs).has_value());
}

TEST(HealMarkerDeclined, NothingIsFlushedBeforeAnyDecline) {
  oc::DeclinedCount c;
  EXPECT_FALSE(c.Flush(oc::kDeclinedQuietMs * kQuietPeriods).has_value());
}

// ---- the binding's detour: the marker never reaches the body, and each route calls its sink

// The cutover's seam (heal_server.cpp SetMarkerRoute): the sink, the clock and the server flag it sets are the ones the route then uses.
TEST(HealMarkerSeam, SetMarkerRouteSetsTheSinkAndTheClockTheRouteReads) {
  Reset();
  bh::g_markers = bh::MarkerSink{};  // nothing set: the seam is the only thing that can send the use
  bh::SetMarkerRoute(&SendUseFake, &ClockFake, false);
  g_rec.clockMs = kUseAtMs;
  bh::HealServerDetour(&g_selfObject, kIndexWithHighBits, kUseAmount, 0);
  EXPECT_EQ(g_rec.sendUseCalls, 1) << "the sink the seam set did not receive the client's use";
  EXPECT_EQ(bh::g_client_use.use.usedAt, kUseAtMs) << "the clock the seam set is not the one the route reads";
}

TEST(HealMarkerSeam, ASeamSetOnTheServerTakesNoUseAndSendsNothing) {
  Reset();
  bh::SetMarkerRoute(&SendUseFake, &ClockFake, true);
  bh::HealServerDetour(nullptr, kDamageable, kUseAmount, 0);
  EXPECT_EQ(g_rec.sendUseCalls, 0) << "a server sent a use: the seam's server flag did not reach the route";
  EXPECT_EQ(g_rec.weaponCalls, 0);
}

TEST(HealMarkerDetour, AClientUseIsRecordedAndSentAndNeverHealed) {
  Reset();
  g_rec.clockMs = kUseAtMs;
  bh::HealServerDetour(&g_selfObject, kIndexWithHighBits, kUseAmount, 0);
  EXPECT_EQ(bh::g_client_use.dcs, reinterpret_cast<std::uintptr_t>(&g_selfObject));
  EXPECT_EQ(g_rec.sendUseCalls, 1);
  EXPECT_EQ(g_rec.lastUse.damageable, kDamageable);
  EXPECT_EQ(g_rec.lastUse.drPermille, kUseDr);
  EXPECT_EQ(g_rec.lastUse.seconds, kUseSeconds);
  EXPECT_FALSE(g_rec.lastUse.rez);
  EXPECT_EQ(g_rec.weaponCalls, 0);
  EXPECT_EQ(bh::g_client_use.use.usedAt, kUseAtMs);
  EXPECT_EQ(bh::g_client_use.boostedUntilMs, kBoostedUntilMs);
  EXPECT_EQ(bh::g_client_use.damageable, kDamageable);
}

TEST(HealMarkerDetour, ARezUseIsSentWithItsRez) {
  Reset();
  bh::HealServerDetour(nullptr, kDamageable, kRezUseAmount, 0);
  EXPECT_EQ(g_rec.sendUseCalls, 1);
  EXPECT_TRUE(g_rec.lastUse.rez);
  EXPECT_EQ(g_rec.weaponCalls, 0);
}

TEST(HealMarkerDetour, TheServerSendsNoUseAndHealsNothing) {
  Reset();
  bh::g_server = true;
  bh::HealServerDetour(nullptr, kDamageable, kUseAmount, 0);
  bh::HealServerDetour(nullptr, kDamageable, kLinkAmount, 0);
  bh::HealServerDetour(nullptr, kDamageable, kUnlinkAmount, 0);
  EXPECT_EQ(g_rec.sendUseCalls, 0);
  EXPECT_EQ(g_rec.weaponCalls, 0);
  EXPECT_EQ(g_rec.declinedCalls, 0);
}

TEST(HealMarkerDetour, ALinkOrUnlinkOnTheClientDoesNothing) {
  Reset();
  bh::HealServerDetour(nullptr, kDamageable, kLinkAmount, 0);
  bh::HealServerDetour(nullptr, kDamageable, kUnlinkAmount, 0);
  EXPECT_EQ(g_rec.sendUseCalls, 0);
  EXPECT_EQ(g_rec.declinedCalls, 0);
  EXPECT_EQ(g_rec.weaponCalls, 0);
  EXPECT_EQ(bh::g_client_use.use.usedAt, 0u);
}

TEST(HealMarkerDetour, ADeclinedLinkIsCountedAndNeverHealed) {
  Reset();
  bh::HealServerDetour(&g_selfObject, kDamageable, kDeclinedLink, 0);
  EXPECT_EQ(g_rec.declinedCalls, 1);
  EXPECT_EQ(g_rec.lastDeclinedAmount, kDeclinedLink);
  EXPECT_EQ(g_rec.weaponCalls, 0);
  EXPECT_EQ(g_rec.sendUseCalls, 0);
}

TEST(HealMarkerDetour, ADeclinedMarkerIsCountedWithItsAmountAndDamageable) {
  Reset();
  bh::HealServerDetour(nullptr, kIndexWithHighBits, kDeclinedUse, 0);
  EXPECT_EQ(g_rec.declinedCalls, 1);
  EXPECT_EQ(g_rec.lastDeclined.line, oc::DeclinedLine::kEach);
  EXPECT_EQ(g_rec.lastDeclined.count, kFirstDeclineCount);
  EXPECT_TRUE(g_rec.lastDeclined.first);
  EXPECT_EQ(g_rec.lastDeclinedAmount, kDeclinedUse);
  EXPECT_EQ(g_rec.lastDeclinedDamageable, kDamageable);
  EXPECT_EQ(g_rec.sendUseCalls, 0);
  EXPECT_EQ(g_rec.weaponCalls, 0);
}

TEST(HealMarkerDetour, FlushReportsTheUncoveredCountThroughTheSink) {
  Reset();
  for (std::uint32_t i = 1; i <= oc::kDeclinedEachLines; ++i) {
    g_rec.clockMs = i;
    bh::HealServerDetour(nullptr, kDamageable, kDeclinedUse, 0);
  }
  g_rec.clockMs = kFirstRestAtMs;
  bh::HealServerDetour(nullptr, kDamageable, kDeclinedUse, 0);  // kFirstRest: covers 33
  g_rec.clockMs = kSilentAtMs;
  bh::HealServerDetour(nullptr, kDamageable, kDeclinedUse, 0);  // 34: counted, not written
  EXPECT_EQ(g_rec.declinedCalls, static_cast<int>(kSilentCount));
  bh::FlushDeclinedMarkers();
  EXPECT_EQ(g_rec.flushedCalls, 0);  // no quiet period yet
  g_rec.clockMs = kSilentAtMs + oc::kDeclinedQuietMs;
  bh::FlushDeclinedMarkers();
  EXPECT_EQ(g_rec.flushedCalls, 1);
  EXPECT_EQ(g_rec.lastFlushed, kSilentCount);
  bh::FlushDeclinedMarkers();  // nothing new since the last write
  EXPECT_EQ(g_rec.flushedCalls, 1);
}


// The cutover sets both sinks through SetDeclinedSinks (heal_server_entry.h) and nothing else: a decline reaches the report sink, and the
// flush the flush sink, with no other seam touched. Before the setter runs, both are null and a decline writes nothing.
TEST(HealMarkerDetour, TheDeclinedSinksTheCutoverSetsAreTheOnesTheRouteAndTheFlushCall) {
  Reset();
  bh::g_markers.report_declined = nullptr;
  bh::g_markers.report_flushed = nullptr;
  g_rec.clockMs = kFirstRestAtMs;
  bh::HealServerDetour(nullptr, kDamageable, kDeclinedUse, 0);
  EXPECT_EQ(g_rec.declinedCalls, 0);
  bh::SetDeclinedSinks(&DeclinedFake, &FlushedFake);
  g_rec.clockMs = kSilentAtMs;
  bh::HealServerDetour(nullptr, kDamageable, kDeclinedUse, 0);
  EXPECT_EQ(g_rec.declinedCalls, 1);
  EXPECT_EQ(g_rec.lastDeclined.count, kFirstDeclineCount + 1);
  g_rec.clockMs = kSilentAtMs + oc::kDeclinedQuietMs;
  bh::FlushDeclinedMarkers();
  EXPECT_EQ(g_rec.flushedCalls, 0);  // both declines were written (each of the first 32): nothing is left to flush
  EXPECT_EQ(bh::g_markers.report_flushed, &FlushedFake);
}

// ---- the install's prologue check, and the pass-through (option B: the stock HealServer runs for everything that is not a marker)

constexpr std::uint64_t kHealerArg = 0x1234u;   // the healer handle the stock function gets (a4)
constexpr std::uint64_t kStackArg = 0x5678u;    // the stack argument the stock function gets (a5)
constexpr std::uint8_t kFlipMask = 0xffu;       // XOR with this changes every bit of the byte it touches

TEST(HealPassThroughInstall, ThePinnedPrologueMatchesAndAnyChangedByteRefusesTheInstall) {
  std::array<std::uint8_t, nevr_combat_overcharge::kHealServerPrologueBytes> live{};
  std::memcpy(live.data(), nevr_combat_overcharge::kHealServerPrologue.data(), live.size());
  EXPECT_TRUE(bh::PrologueMatches(live.data()));
  for (std::size_t i = 0; i < live.size(); ++i) {
    SCOPED_TRACE(i);
    live[i] = static_cast<std::uint8_t>(live[i] ^ kFlipMask);
    EXPECT_FALSE(bh::PrologueMatches(live.data()));
    live[i] = static_cast<std::uint8_t>(live[i] ^ kFlipMask);
  }
}

TEST(HealPassThroughInstall, TheFirstDifferenceIsTheFirstChangedByteAndTheWholeLengthWhenNoneChanged) {
  std::array<std::uint8_t, nevr_combat_overcharge::kHealServerPrologueBytes> live{};
  std::memcpy(live.data(), nevr_combat_overcharge::kHealServerPrologue.data(), live.size());
  EXPECT_EQ(bh::FirstPrologueDifference(live.data()), live.size());
  for (std::size_t i = 0; i < live.size(); ++i) {
    SCOPED_TRACE(i);
    live[i] = static_cast<std::uint8_t>(live[i] ^ kFlipMask);
    EXPECT_EQ(bh::FirstPrologueDifference(live.data()), i);
    live[i] = static_cast<std::uint8_t>(live[i] ^ kFlipMask);
  }
}

TEST(HealPassThroughInstall, TheFirstDifferenceIsTheEarliestOfSeveralChangedBytes) {
  std::array<std::uint8_t, nevr_combat_overcharge::kHealServerPrologueBytes> live{};
  std::memcpy(live.data(), nevr_combat_overcharge::kHealServerPrologue.data(), live.size());
  const std::size_t last = live.size() - 1;
  live[last] = static_cast<std::uint8_t>(live[last] ^ kFlipMask);
  live[0] = static_cast<std::uint8_t>(live[0] ^ kFlipMask);
  EXPECT_EQ(bh::FirstPrologueDifference(live.data()), 0u);
}

// The install's order (InstallPassThrough, heal_server_entry.h): the pinned bytes are checked before any attach, the target is published into
// the stock slot before the attach, and a refused attach clears it. The edges are fakes, and each fake keeps its own record.
namespace install_fake {

void FakeStock(void* /*self*/, std::uint32_t /*index*/, float /*amount*/, std::uint64_t /*a4*/, std::uint64_t /*a5*/) {}

struct Edges {
  std::array<std::uint8_t, nevr_combat_overcharge::kHealServerPrologueBytes> image{};
  bool attachResult = true;
  int attachCalls = 0;
  int refuseCalls = 0;
  std::uintptr_t slotValueAtAttach = 0;
  std::uintptr_t refusedTarget = 0;
};

Edges Pinned() {
  Edges e;
  std::memcpy(e.image.data(), nevr_combat_overcharge::kHealServerPrologue.data(), e.image.size());
  return e;
}

}  // namespace install_fake

bool InstallWith(install_fake::Edges& e, void* resolved) {
  return bh::InstallPassThrough(
      [resolved]() -> void* { return resolved; },
      [](void* at) -> bool { return bh::PrologueMatches(static_cast<const std::uint8_t*>(at)); },
      [&e](bh::StockHealFn* slot, const char* /*name*/) -> bool {
        ++e.attachCalls;
        e.slotValueAtAttach = reinterpret_cast<std::uintptr_t>(*slot);
        if (!e.attachResult) return false;
        *slot = &install_fake::FakeStock;
        return true;
      },
      [&e](void* at) {
        ++e.refuseCalls;
        e.refusedTarget = reinterpret_cast<std::uintptr_t>(at);
      });
}

TEST(HealPassThroughInstall, AMismatchedPrologueRefusesBeforeAnyAttachAndLeavesTheTargetAlone) {
  for (std::size_t i = 0; i < nevr_combat_overcharge::kHealServerPrologueBytes; ++i) {
    SCOPED_TRACE(i);
    install_fake::Edges e = install_fake::Pinned();
    e.image[i] = static_cast<std::uint8_t>(e.image[i] ^ kFlipMask);
    bh::g_stock_heal = nullptr;
    EXPECT_FALSE(InstallWith(e, e.image.data()));
    EXPECT_EQ(e.attachCalls, 0);
    EXPECT_EQ(e.refuseCalls, 1);
    EXPECT_EQ(e.refusedTarget, reinterpret_cast<std::uintptr_t>(e.image.data()));
    EXPECT_TRUE(bh::g_stock_heal == nullptr);
  }
}

TEST(HealPassThroughInstall, ThePinnedPrologueIsPublishedBeforeTheAttachAndTheTrampolineIsKept) {
  bh::g_stock_heal = nullptr;
  install_fake::Edges e = install_fake::Pinned();
  EXPECT_TRUE(InstallWith(e, e.image.data()));
  EXPECT_EQ(e.attachCalls, 1);
  EXPECT_EQ(e.refuseCalls, 0);
  EXPECT_EQ(e.slotValueAtAttach, reinterpret_cast<std::uintptr_t>(e.image.data()));
  EXPECT_TRUE(bh::g_stock_heal == &install_fake::FakeStock);
}

TEST(HealPassThroughInstall, ARefusedAttachClearsTheSlotAndInstallsNothing) {
  bh::g_stock_heal = nullptr;
  install_fake::Edges e = install_fake::Pinned();
  e.attachResult = false;
  EXPECT_FALSE(InstallWith(e, e.image.data()));
  EXPECT_EQ(e.attachCalls, 1);
  EXPECT_EQ(e.refuseCalls, 0);
  EXPECT_TRUE(bh::g_stock_heal == nullptr);
}

TEST(HealPassThroughInstall, AnUnresolvedTargetRefusesWithNothingAttached) {
  bh::g_stock_heal = nullptr;
  install_fake::Edges e = install_fake::Pinned();
  EXPECT_FALSE(InstallWith(e, nullptr));
  EXPECT_EQ(e.attachCalls, 0);
  EXPECT_EQ(e.refuseCalls, 1);
  EXPECT_EQ(e.refusedTarget, 0u);
  EXPECT_TRUE(bh::g_stock_heal == nullptr);
}

TEST(HealPassThrough, APlainAmountGoesToTheStockFunctionWithItsArgumentsUnchanged) {
  Reset();
  bh::HealServerEntry(&g_selfObject, kIndexWithHighBits, kHealAmount, kHealerArg, kStackArg);
  EXPECT_EQ(g_stockRec.calls, 1);
  EXPECT_EQ(g_stockRec.self, static_cast<void*>(&g_selfObject));
  EXPECT_EQ(g_stockRec.index, kIndexWithHighBits);
  EXPECT_EQ(g_stockRec.amount, kHealAmount);
  EXPECT_EQ(g_stockRec.a4, kHealerArg);
  EXPECT_EQ(g_stockRec.a5, kStackArg);
  EXPECT_EQ(g_rec.sendUseCalls, 0);
  EXPECT_EQ(g_rec.declinedCalls, 0);
}

TEST(HealPassThrough, AMarkerNeverReachesTheStockFunction) {
  Reset();
  bh::HealServerEntry(&g_selfObject, kDamageable, kUseAmount, kHealerArg, kStackArg);
  EXPECT_EQ(g_stockRec.calls, 0);
  EXPECT_EQ(g_rec.sendUseCalls, 1);
  bh::HealServerEntry(&g_selfObject, kDamageable, kLinkAmount, kHealerArg, kStackArg);
  bh::HealServerEntry(&g_selfObject, kDamageable, kUnlinkAmount, kHealerArg, kStackArg);
  EXPECT_EQ(g_stockRec.calls, 0);
  bh::HealServerEntry(&g_selfObject, kDamageable, kDeclinedUse, kHealerArg, kStackArg);
  EXPECT_EQ(g_stockRec.calls, 0);
  EXPECT_EQ(g_rec.declinedCalls, 1);
}

}  // namespace
