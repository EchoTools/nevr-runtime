// NEVR-NATIVE-UNIT-EXCLUDED: includes the PC binding (pause_effects.cpp) that needs <winsock2.h>, <windows.h> and the SDK guarded reads and calls the Windows edge (nevr_combat), so the host compile stops at the missing winsock2.h
// Tests for the PC binding of PAUSE's game-thread effects (src/runtime/combat/bindings/pause_effects.cpp): the entry check of the four game
// functions on a fake image (stock, detoured, and every changed byte), the mailbox bytes the surface reads and the one it writes, each call
// the surface makes with its arguments and the order of its effects, and one installation on the fake edge. The binding is included whole.
#include "runtime/combat/bindings/pause_effects.cpp"

#include <gtest/gtest.h>

#include <array>
#include <limits>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "combat/combat_host_windows.h"
#include "combat/tests/combat_host_fake.h"
#include "core/logging.h"

namespace nc = nevr_combat;
namespace b = binding_pause_effects;
namespace mc = nevr_combat::match_control;
namespace pe = nevr_combat::match_control::pause_effects;
namespace rules = nevr_combat::rules;

static_assert(nc::CombatHost<nc::WindowsHost>);

// The runtime's tests define Log() the same way; the edge's lines land nowhere here.
VOID Log(EchoVR::LogLevel, const CHAR*, ...) {}

namespace {

constexpr std::uint8_t kSentinel = 0xA5;
constexpr unsigned kNibbleBits = 4;
constexpr std::uint8_t kNibbleMask = 0x0f;
constexpr std::size_t kU16sPerSparseEntry = 2;  // {dense index, generation}
constexpr std::size_t kMailboxBytes = rules::kMailboxSize;
constexpr std::size_t kImageBytes = 0xd40000;  // past the highest target (CaptureReset, rva 0xd3f520) and its 16 bytes
constexpr std::uint8_t kJump = pe::kJmpRel32Opcode;
constexpr std::uint8_t kPad = 0xCC;
constexpr std::uint8_t kChange = 0x5A;  // XORed into a byte to change it
constexpr std::uint64_t kT0 = 100000;
constexpr std::uintptr_t kTinyEntry = 0x10;  // an address no process maps
constexpr std::size_t kPointCount = 3;
constexpr std::size_t kTooManyPoints = 20;
constexpr std::size_t kVtableSlots = 0x40;
constexpr std::size_t kSystemBytes = 0x200;
constexpr std::uint64_t kLinkBase = 0x1000;
constexpr std::uint64_t kParamBase = 0x2000;
constexpr std::uint64_t kSpaceValue = 0x7770;
constexpr std::uint16_t kGenerationBase = 0x40;
constexpr std::uint32_t kLabelsHandle = 0x9;
constexpr std::size_t kLabelBytes = 16;
constexpr std::size_t kLabelCount = 2;
constexpr std::uint64_t kNetGame = 0x5150;
constexpr std::size_t kTwoRaises = 2;
constexpr std::uint64_t kElementA = 0xA;
constexpr std::uint64_t kElementB = 0xB;
constexpr std::uint64_t kCanvasA = 1;
constexpr std::uint64_t kCanvasB = 2;
constexpr std::uint32_t kPossessionFlags = 1;

// ---- the fake image

struct Image {
  std::vector<std::uint8_t> bytes = std::vector<std::uint8_t>(kImageBytes, 0);
  std::uintptr_t Base() { return reinterpret_cast<std::uintptr_t>(bytes.data()); }
  std::uint8_t* Entry(const pe::Target& target) { return bytes.data() + (target.va - pe::kImageBase); }
  void LayStock() {
    for (const pe::Target& target : pe::kTargets) std::memcpy(Entry(target), target.prologue.data(), pe::kPrologueBytes);
  }
  void LayDetoured(const pe::Target& target) {
    std::uint8_t* entry = Entry(target);
    std::memcpy(entry, target.prologue.data(), pe::kPrologueBytes);
    entry[0] = kJump;  // the displacement bytes are whatever the hook's relay is
    for (std::size_t i = 1; i < target.afterJump; ++i) entry[i] = kPad;
  }
};

std::string HexOf(const std::array<std::uint8_t, pe::kPrologueBytes>& bytes) {
  static constexpr char kDigits[] = "0123456789abcdef";
  std::string text;
  for (const std::uint8_t byte : bytes) {
    text += kDigits[byte >> kNibbleBits];
    text += kDigits[byte & kNibbleMask];
  }
  return text;
}

std::string Field(const nc::LoggedRecord& record, const std::string& key) {
  for (const auto& [name, value] : record.fields) {
    if (name == key) return value;
  }
  return "<absent>";
}

std::vector<const nc::LoggedRecord*> Records(const nc::FakeHost& host, const std::string& event) {
  std::vector<const nc::LoggedRecord*> found;
  for (const nc::LoggedRecord& record : host.logged) {
    if (record.event == event) found.push_back(&record);
  }
  return found;
}

// ---- the fake game

struct Recorder {
  struct Raise {
    void* session;
    std::uint64_t event;
    bool ownCease;
  };
  struct Reset {
    std::uint64_t system;
    std::uint32_t handle;
  };
  struct Component {
    std::uint64_t space, event, link, param;
    std::uint32_t flags;
  };
  struct Text {
    std::uint64_t canvas;
    std::uint32_t handle;
    std::uint64_t element;
    std::string text;
    bool own;
  };
  std::vector<Raise> raises;
  std::vector<Reset> resets;
  std::vector<Component> components;
  std::vector<Text> texts;
  std::size_t redraws = 0;
  void Clear() { *this = Recorder{}; }
};
Recorder g_game;

void FakeDispatchEvent(void* session, std::uint64_t event) { g_game.raises.push_back({session, event, b::RaisingOwnCeaseFire()}); }
void FakeCaptureReset(std::uint64_t system, std::uint32_t handle) { g_game.resets.push_back({system, handle}); }
void FakeDispatchComponent(std::uint64_t space, std::uint64_t event, std::uint64_t link, std::uint64_t param, std::uint32_t flags) {
  g_game.components.push_back({space, event, link, param, flags});
}
std::uint64_t FakeSetText(std::uint64_t canvas, std::uint32_t handle, std::uint64_t element, const char* text) {
  g_game.texts.push_back({canvas, handle, element, std::string(text), b::DrawingOwnLabel()});
  return 1;
}
void FakeRedraw() { ++g_game.redraws; }
std::uint64_t* FakeComponentRef(std::uint64_t, std::uint64_t* out, std::uint32_t handle) {
  out[0] = kLinkBase + handle;
  out[1] = kParamBase + handle;
  return out;
}

b::Game FakeGame() {
  b::Game game;
  game.dispatchEvent = &FakeDispatchEvent;
  game.captureReset = &FakeCaptureReset;
  game.dispatchComponent = &FakeDispatchComponent;
  game.setText = &FakeSetText;
  return game;
}

// A capture system of `count` volumes laid out as the reset function's bytes read it, with the vtable slot and fields VeilNet reads.
struct FakeCapture {
  alignas(8) std::array<std::uint8_t, kSystemBytes> system{};
  std::array<std::uint64_t, kVtableSlots> vtable{};
  std::array<std::uint16_t, kTooManyPoints> dense{};
  std::array<std::uint16_t, kU16sPerSparseEntry * kTooManyPoints> sparse{};  // {dense index, generation} per sparse index

  static std::uint16_t SparseOf(std::size_t i) { return static_cast<std::uint16_t>(kTooManyPoints - 1 - i); }  // not in order
  static std::uint16_t GenerationOf(std::size_t i) { return static_cast<std::uint16_t>(kGenerationBase + i); }
  std::uint64_t Address() { return reinterpret_cast<std::uintptr_t>(system.data()); }
  static std::uint32_t HandleOf(std::size_t i) { return static_cast<std::uint32_t>(SparseOf(i)) | (static_cast<std::uint32_t>(GenerationOf(i)) << pe::kHandleGenerationShift); }

  void Build(std::size_t count) {
    for (std::size_t i = 0; i < kTooManyPoints; ++i) {
      dense[i] = SparseOf(i);
      sparse[static_cast<std::size_t>(SparseOf(i)) * kU16sPerSparseEntry] = static_cast<std::uint16_t>(i);
      sparse[static_cast<std::size_t>(SparseOf(i)) * kU16sPerSparseEntry + 1] = GenerationOf(i);
    }
    vtable[pe::kCaptureComponentRefSlot / sizeof(std::uint64_t)] = reinterpret_cast<std::uintptr_t>(&FakeComponentRef);
    Put64(0, reinterpret_cast<std::uintptr_t>(vtable.data()));
    Put64(pe::kCaptureGameSpace, kSpaceValue);
    Put64(pe::kCaptureSparseTable, reinterpret_cast<std::uintptr_t>(sparse.data()));
    Put64(pe::kCaptureDenseToSparse, reinterpret_cast<std::uintptr_t>(dense.data()));
    const std::uint16_t n = static_cast<std::uint16_t>(count);
    std::memcpy(system.data() + pe::kCaptureCount, &n, sizeof n);
  }
  void Put64(std::size_t at, std::uint64_t value) { std::memcpy(system.data() + at, &value, sizeof value); }
};

struct Mailbox {
  alignas(4) std::array<std::uint8_t, kMailboxBytes> bytes;
  Mailbox() { bytes.fill(kSentinel); }
  volatile std::uint8_t* Data() { return bytes.data(); }
};

class PauseEffectsBinding : public testing::Test {
 protected:
  void SetUp() override {
    g_game.Clear();
    b::ForgetForTest<nc::FakeHost>();
    host.nowMs = kT0;
  }
  void TearDown() override { b::ForgetForTest<nc::FakeHost>(); }

  b::Setup SetupFor(mc::Role role) {
    b::Setup setup;
    setup.role = role;
    setup.mailbox = mailbox.Data();
    setup.redrawPageTexts = &FakeRedraw;
    setup.game = FakeGame();
    return setup;
  }
  b::PcSurface<nc::FakeHost> Surface(mc::Role role) { return b::PcSurface<nc::FakeHost>(host, SetupFor(role), FakeGame()); }

  nc::FakeHost host;
  Mailbox mailbox;
};

}  // namespace

// ---- the entry check

TEST_F(PauseEffectsBinding, EachStockEntryResolvesToItsAddressInTheImage) {
  Image image;
  image.LayStock();
  const b::Game game = b::Resolve(host, image.Base());
  EXPECT_EQ(reinterpret_cast<std::uintptr_t>(game.dispatchEvent), image.Base() + (pe::kDispatchEvent.va - pe::kImageBase));
  EXPECT_EQ(reinterpret_cast<std::uintptr_t>(game.captureReset), image.Base() + (pe::kCaptureReset.va - pe::kImageBase));
  EXPECT_EQ(reinterpret_cast<std::uintptr_t>(game.dispatchComponent), image.Base() + (pe::kDispatchComponent.va - pe::kImageBase));
  EXPECT_EQ(reinterpret_cast<std::uintptr_t>(game.setText), image.Base() + (pe::kSetText.va - pe::kImageBase));
  EXPECT_TRUE(host.logged.empty());
}

TEST_F(PauseEffectsBinding, AJumpFollowedByTheStockTailIsAHookAndResolves) {
  for (const pe::Target& target : pe::kTargets) {
    SCOPED_TRACE(target.name);
    Image image;
    image.LayStock();
    image.LayDetoured(target);
    EXPECT_NE(b::ResolveOne(host, image.Base(), target), nullptr);
  }
  EXPECT_TRUE(host.logged.empty());
}

TEST_F(PauseEffectsBinding, EveryChangedByteOfAStockEntryIsRefusedWithTheRule6Fields) {
  for (const pe::Target& target : pe::kTargets) {
    for (std::size_t i = 0; i < pe::kPrologueBytes; ++i) {
      SCOPED_TRACE(std::string(target.name) + " byte " + std::to_string(i));
      host.logged.clear();
      Image image;
      image.LayStock();
      image.Entry(target)[i] ^= kChange;
      std::array<std::uint8_t, pe::kPrologueBytes> actual = target.prologue;
      actual[i] ^= kChange;
      EXPECT_EQ(b::ResolveOne(host, image.Base(), target), nullptr);
      ASSERT_EQ(host.logged.size(), 1u);
      const nc::LoggedRecord& record = host.logged[0];
      EXPECT_EQ(record.level, nc::LogLevel::kWarning);
      EXPECT_EQ(record.event, "pause target refused");
      EXPECT_EQ(Field(record, "name"), target.name);
      EXPECT_EQ(Field(record, "expected"), HexOf(target.prologue));
      EXPECT_EQ(Field(record, "actual"), HexOf(actual));
      EXPECT_EQ(Field(record, "first_difference"), std::to_string(i));
      EXPECT_NE(Field(record, "consequence"), "<absent>");
    }
  }
}

TEST_F(PauseEffectsBinding, TheFirstDifferenceNamedIsTheFirstOfSeveral) {
  constexpr std::size_t kFirstChanged = 3;
  constexpr std::size_t kSecondChanged = 7;
  Image image;
  image.LayStock();
  image.Entry(pe::kSetText)[kFirstChanged] ^= kChange;
  image.Entry(pe::kSetText)[kSecondChanged] ^= kChange;
  EXPECT_EQ(b::ResolveOne(host, image.Base(), pe::kSetText), nullptr);
  ASSERT_EQ(host.logged.size(), 1u);
  EXPECT_EQ(Field(host.logged[0], "first_difference"), std::to_string(kFirstChanged));
}

TEST_F(PauseEffectsBinding, EveryChangedByteBehindAJumpIsRefused) {
  for (const pe::Target& target : pe::kTargets) {
    for (std::size_t i = target.afterJump; i < pe::kPrologueBytes; ++i) {
      SCOPED_TRACE(std::string(target.name) + " byte " + std::to_string(i));
      Image image;
      image.LayStock();
      image.LayDetoured(target);
      image.Entry(target)[i] ^= kChange;
      EXPECT_EQ(b::ResolveOne(host, image.Base(), target), nullptr);
    }
  }
}

TEST_F(PauseEffectsBinding, TheVaIsLoggedInHex) {
  Image image;
  image.LayStock();
  image.Entry(pe::kSetText)[0] ^= kChange;
  EXPECT_EQ(b::ResolveOne(host, image.Base(), pe::kSetText), nullptr);
  ASSERT_EQ(host.logged.size(), 1u);
  EXPECT_EQ(Field(host.logged[0], "va"), "14037d470");
}

TEST_F(PauseEffectsBinding, AnEntryThatCannotBeReadIsRefusedAsUnreadable) {
  const std::uintptr_t base = kTinyEntry - static_cast<std::uintptr_t>(pe::kDispatchEvent.va - pe::kImageBase);
  EXPECT_EQ(b::ResolveOne(host, base, pe::kDispatchEvent), nullptr);
  ASSERT_EQ(host.logged.size(), 1u);
  EXPECT_EQ(Field(host.logged[0], "actual"), "unreadable");
}

TEST_F(PauseEffectsBinding, OneRefusedEntryLeavesTheOthersResolved) {
  Image image;
  image.LayStock();
  image.Entry(pe::kCaptureReset)[0] ^= kChange;
  const b::Game game = b::Resolve(host, image.Base());
  EXPECT_NE(game.dispatchEvent, nullptr);
  EXPECT_EQ(game.captureReset, nullptr);
  EXPECT_NE(game.dispatchComponent, nullptr);
  EXPECT_NE(game.setText, nullptr);
  EXPECT_EQ(host.logged.size(), 1u);
}

// ---- what the surface reads

TEST_F(PauseEffectsBinding, EachMailboxByteIsReadFromItsOwnOffset) {
  constexpr std::uint8_t kLoadout = 11, kSeries = 12, kRate = 13, kPayloadMap = 14, kPayloadSpeed = 15;
  mailbox.bytes[rules::kClassicShown] = kLoadout;
  mailbox.bytes[rules::kChassisShown] = kSeries;
  mailbox.bytes[rules::kPointRate] = kRate;
  mailbox.bytes[rules::kPayloadMap] = kPayloadMap;
  mailbox.bytes[rules::kPspeedShown] = kPayloadSpeed;
  mailbox.bytes[rules::kPausedShown] = 0;
  mailbox.bytes[rules::kMatchLive] = 0;
  mailbox.bytes[rules::kPauseAllowed] = 0;
  mailbox.bytes[rules::kPauseQueuedShown] = 0;
  b::NoteSession(&mailbox);
  pe::FrameFacts facts = Surface(mc::Role::kClient).Read();
  EXPECT_EQ(facts.pageCells.loadout, kLoadout);
  EXPECT_EQ(facts.pageCells.series10, kSeries);
  EXPECT_EQ(facts.pageCells.pointRate, kRate);
  EXPECT_EQ(facts.pageCells.payloadMap, kPayloadMap);
  EXPECT_EQ(facts.pageCells.payloadSpeed, kPayloadSpeed);
  EXPECT_FALSE(facts.matchLive);
  EXPECT_FALSE(facts.pauseAllowed);
  EXPECT_FALSE(facts.pauseQueued);
  EXPECT_TRUE(facts.sessionReady);
  EXPECT_TRUE(facts.labelsWritable);

  mailbox.bytes[rules::kMatchLive] = 1;
  EXPECT_TRUE(Surface(mc::Role::kClient).Read().matchLive);
  EXPECT_FALSE(Surface(mc::Role::kClient).Read().pauseAllowed);
  mailbox.bytes[rules::kMatchLive] = 0;
  mailbox.bytes[rules::kPauseAllowed] = 1;
  EXPECT_TRUE(Surface(mc::Role::kClient).Read().pauseAllowed);
  EXPECT_FALSE(Surface(mc::Role::kClient).Read().pauseQueued);
  mailbox.bytes[rules::kPauseAllowed] = 0;
  mailbox.bytes[rules::kPauseQueuedShown] = 1;
  EXPECT_TRUE(Surface(mc::Role::kClient).Read().pauseQueued);
  EXPECT_FALSE(Surface(mc::Role::kClient).Read().matchLive);
}

TEST_F(PauseEffectsBinding, ThePauseByteReadsOnAndResumingAndEverythingElseOff) {
  for (std::size_t value = 0; value <= std::numeric_limits<std::uint8_t>::max(); ++value) {
    mailbox.bytes[rules::kPausedShown] = static_cast<std::uint8_t>(value);
    const mc::PauseState want = value == static_cast<std::size_t>(mc::PauseState::kOn)         ? mc::PauseState::kOn
                                : value == static_cast<std::size_t>(mc::PauseState::kResuming) ? mc::PauseState::kResuming
                                                                                               : mc::PauseState::kOff;
    EXPECT_EQ(Surface(mc::Role::kClient).Read().paused, want) << value;
  }
}

TEST_F(PauseEffectsBinding, ASurfaceWithNoSessionNoSetTextAndNoMailboxReadsAllClear) {
  b::Setup setup = SetupFor(mc::Role::kClient);
  setup.mailbox = nullptr;
  b::Game game = FakeGame();
  game.setText = nullptr;
  b::PcSurface<nc::FakeHost> surface(host, setup, game);
  const pe::FrameFacts facts = surface.Read();
  EXPECT_FALSE(facts.sessionReady);
  EXPECT_FALSE(facts.labelsWritable);
  EXPECT_EQ(facts.paused, mc::PauseState::kOff);
  EXPECT_FALSE(facts.matchLive);
  EXPECT_EQ(facts.pageCells, pe::PageCells{});
}

// ---- what the surface writes

TEST_F(PauseEffectsBinding, ThePauseAllowedWriteChangesTheOneByteAndNoOther) {
  b::PcSurface<nc::FakeHost> surface = Surface(mc::Role::kClient);
  surface.WritePauseAllowed(true);
  for (std::size_t i = 0; i < kMailboxBytes; ++i) EXPECT_EQ(mailbox.bytes[i], i == rules::kPauseAllowed ? 1 : kSentinel) << i;
  surface.WritePauseAllowed(false);
  for (std::size_t i = 0; i < kMailboxBytes; ++i) EXPECT_EQ(mailbox.bytes[i], i == rules::kPauseAllowed ? 0 : kSentinel) << i;
}

TEST_F(PauseEffectsBinding, AWriteWithNoMailboxIsDropped) {
  b::Setup setup = SetupFor(mc::Role::kClient);
  setup.mailbox = nullptr;
  b::PcSurface<nc::FakeHost> surface(host, setup, FakeGame());
  surface.WritePauseAllowed(true);
  for (std::size_t i = 0; i < kMailboxBytes; ++i) EXPECT_EQ(mailbox.bytes[i], kSentinel) << i;
}

// ---- the calls

TEST_F(PauseEffectsBinding, ARaiseCallsTheGameWithTheSessionAndTheEventAndMarksOnlyTheCeaseFireOnesAsOurOwn) {
  b::NoteSession(reinterpret_cast<void*>(kNetGame));
  b::PcSurface<nc::FakeHost> surface = Surface(mc::Role::kServer);
  EXPECT_EQ(surface.RaiseEvent(pe::kEventCeaseFireOn, true).status, pe::EffectStatus::kDone);
  EXPECT_EQ(surface.RaiseEvent(pe::kEventForceRespawn, false).status, pe::EffectStatus::kDone);
  ASSERT_EQ(g_game.raises.size(), kTwoRaises);
  EXPECT_EQ(g_game.raises[0].session, reinterpret_cast<void*>(kNetGame));
  EXPECT_EQ(g_game.raises[0].event, pe::kEventCeaseFireOn);
  EXPECT_TRUE(g_game.raises[0].ownCease);  // the game saw the mark during the call
  EXPECT_EQ(g_game.raises[1].event, pe::kEventForceRespawn);
  EXPECT_FALSE(g_game.raises[1].ownCease);
  EXPECT_FALSE(b::RaisingOwnCeaseFire());  // and it is cleared after
}

TEST_F(PauseEffectsBinding, ARaiseWithoutASessionOrWithoutTheFunctionCallsNothing) {
  b::PcSurface<nc::FakeHost> noSession = Surface(mc::Role::kServer);
  EXPECT_EQ(noSession.RaiseEvent(pe::kEventCeaseFireOn, true).status, pe::EffectStatus::kUnavailable);
  b::NoteSession(reinterpret_cast<void*>(kNetGame));
  b::Game game = FakeGame();
  game.dispatchEvent = nullptr;
  b::PcSurface<nc::FakeHost> noFunction(host, SetupFor(mc::Role::kServer), game);
  EXPECT_EQ(noFunction.RaiseEvent(pe::kEventCeaseFireOn, true).status, pe::EffectStatus::kUnavailable);
  EXPECT_TRUE(g_game.raises.empty());
  EXPECT_FALSE(b::RaisingOwnCeaseFire());
}

TEST_F(PauseEffectsBinding, SessionLostForgetsTheSession) {
  b::NoteSession(reinterpret_cast<void*>(kNetGame));
  b::PcSurface<nc::FakeHost> surface = Surface(mc::Role::kClient);
  EXPECT_TRUE(surface.Read().sessionReady);
  surface.SessionLost();
  EXPECT_FALSE(surface.Read().sessionReady);
}

TEST_F(PauseEffectsBinding, TheLabelIsWrittenToEachKnownPlaceAsOurOwnTextAndTerminated) {
  b::NoteReadyLabel(kCanvasA, kLabelsHandle, kElementA);
  b::NoteReadyLabel(kCanvasB, kLabelsHandle + 1, kElementB);
  b::NoteReadyLabel(kCanvasB, kLabelsHandle + 1, kElementB);  // known: not a third
  b::PcSurface<nc::FakeHost> surface = Surface(mc::Role::kClient);
  const pe::EffectResult result = surface.SetLabel("UNPAUSE");
  EXPECT_EQ(result.status, pe::EffectStatus::kDone);
  EXPECT_EQ(result.count, kLabelCount);
  ASSERT_EQ(g_game.texts.size(), kLabelCount);
  EXPECT_EQ(g_game.texts[0].canvas, kCanvasA);
  EXPECT_EQ(g_game.texts[0].handle, kLabelsHandle);
  EXPECT_EQ(g_game.texts[0].element, kElementA);
  EXPECT_EQ(g_game.texts[0].text, "UNPAUSE");
  EXPECT_TRUE(g_game.texts[0].own);
  EXPECT_EQ(g_game.texts[1].canvas, kCanvasB);
  EXPECT_EQ(g_game.texts[1].handle, kLabelsHandle + 1);
  EXPECT_EQ(g_game.texts[1].element, kElementB);
  EXPECT_FALSE(b::DrawingOwnLabel());
}

TEST_F(PauseEffectsBinding, ALabelWithoutTheFunctionIsUnavailableAndATooLongOneFails) {
  b::Game game = FakeGame();
  game.setText = nullptr;
  b::PcSurface<nc::FakeHost> none(host, SetupFor(mc::Role::kClient), game);
  EXPECT_EQ(none.SetLabel("PAUSE").status, pe::EffectStatus::kUnavailable);
  b::PcSurface<nc::FakeHost> surface = Surface(mc::Role::kClient);
  EXPECT_EQ(surface.SetLabel(std::string(kLabelBytes, 'X')).status, pe::EffectStatus::kFailed);
  const pe::EffectResult longest = surface.SetLabel(std::string(kLabelBytes - 1, 'X'));  // the longest that fits
  EXPECT_EQ(longest.status, pe::EffectStatus::kDone);
  EXPECT_EQ(longest.count, 0u);  // no label is known yet, so none is written
  EXPECT_TRUE(g_game.texts.empty());
}

TEST_F(PauseEffectsBinding, TheFilterShowsTheLabelInPlaceOfThePodiumsTeamReadyButNotOverOurOwnWrite) {
  EXPECT_EQ(b::FilterText("TEAM READY", "PAUSE"), "PAUSE");
  EXPECT_EQ(b::FilterText("OTHER", "PAUSE"), "OTHER");
  EXPECT_EQ(b::FilterText("TEAM READY", "TEAM READY"), "TEAM READY");
  b::SharedInputs().writingLabel.store(true);  // as SetLabel leaves it while it draws
  EXPECT_EQ(b::FilterText("TEAM READY", "PAUSE"), "TEAM READY");
  b::SharedInputs().writingLabel.store(false);
}

TEST_F(PauseEffectsBinding, TheRedrawCallsTheSuppliedFunctionAndNothingWithoutOne) {
  b::PcSurface<nc::FakeHost> surface = Surface(mc::Role::kClient);
  surface.RedrawPageTexts();
  EXPECT_EQ(g_game.redraws, 1u);
  b::Setup setup = SetupFor(mc::Role::kClient);
  setup.redrawPageTexts = nullptr;
  b::PcSurface<nc::FakeHost> none(host, setup, FakeGame());
  none.RedrawPageTexts();
  EXPECT_EQ(g_game.redraws, 1u);
}

// ---- the capture points

TEST_F(PauseEffectsBinding, EachCapturePointIsResetAndAnnouncedWithItsHandleLinkAndParam) {
  FakeCapture capture;
  capture.Build(kPointCount);
  b::NoteCaptureTick(capture.Address(), 1);
  b::PcSurface<nc::FakeHost> surface = Surface(mc::Role::kServer);
  (void)surface.Read();  // the frame's look at the tick
  const pe::EffectResult result = surface.CapturePoints(true, true);
  EXPECT_EQ(result.status, pe::EffectStatus::kDone);
  EXPECT_EQ(result.count, kPointCount);
  ASSERT_EQ(g_game.resets.size(), kPointCount);
  ASSERT_EQ(g_game.components.size(), kPointCount);
  for (std::size_t i = 0; i < kPointCount; ++i) {
    SCOPED_TRACE(i);
    EXPECT_EQ(g_game.resets[i].system, capture.Address());
    EXPECT_EQ(g_game.resets[i].handle, FakeCapture::HandleOf(i));
    EXPECT_EQ(g_game.components[i].space, kSpaceValue);
    EXPECT_EQ(g_game.components[i].event, pe::kEventPossessionChanged);
    EXPECT_EQ(g_game.components[i].link, kLinkBase + FakeCapture::HandleOf(i));    // out[0] of the reference
    EXPECT_EQ(g_game.components[i].param, kParamBase + FakeCapture::HandleOf(i));  // out[1]
    EXPECT_EQ(g_game.components[i].flags, kPossessionFlags);
  }
}

TEST_F(PauseEffectsBinding, AnnounceOnlyDoesNotResetAndResetOnlyDoesNotAnnounce) {
  FakeCapture capture;
  capture.Build(kPointCount);
  b::NoteCaptureTick(capture.Address(), 1);
  b::PcSurface<nc::FakeHost> surface = Surface(mc::Role::kClient);
  (void)surface.Read();
  EXPECT_EQ(surface.CapturePoints(false, true).count, kPointCount);
  EXPECT_TRUE(g_game.resets.empty());
  EXPECT_EQ(g_game.components.size(), kPointCount);
  g_game.Clear();
  EXPECT_EQ(surface.CapturePoints(true, false).count, kPointCount);
  EXPECT_EQ(g_game.resets.size(), kPointCount);
  EXPECT_TRUE(g_game.components.empty());
}

TEST_F(PauseEffectsBinding, NoMoreThanSixteenPointsAreVisited) {
  FakeCapture capture;
  capture.Build(kTooManyPoints);
  b::NoteCaptureTick(capture.Address(), 1);
  b::PcSurface<nc::FakeHost> surface = Surface(mc::Role::kServer);
  (void)surface.Read();
  EXPECT_EQ(surface.CapturePoints(true, false).count, pe::kMaxCapturePoints);
  EXPECT_EQ(g_game.resets.size(), pe::kMaxCapturePoints);
}

TEST_F(PauseEffectsBinding, ATickThatStoppedOrNeverRanTouchesNoCapturePoint) {
  FakeCapture capture;
  capture.Build(kPointCount);
  b::PcSurface<nc::FakeHost> surface = Surface(mc::Role::kServer);
  (void)surface.Read();  // no tick noted
  EXPECT_EQ(surface.CapturePoints(true, true).count, 0u);
  b::NoteCaptureTick(capture.Address(), 1);
  (void)surface.Read();
  host.nowMs = kT0 + pe::kCaptureTickWindowMs;  // the count has not moved for the window
  (void)surface.Read();
  const pe::EffectResult result = surface.CapturePoints(true, true);
  EXPECT_EQ(result.status, pe::EffectStatus::kDone);
  EXPECT_EQ(result.count, 0u);
  EXPECT_TRUE(g_game.resets.empty());
  EXPECT_TRUE(g_game.components.empty());
}

TEST_F(PauseEffectsBinding, AMissingCaptureFunctionIsUnavailableAfterTheOtherCallRan) {
  FakeCapture capture;
  capture.Build(kPointCount);
  b::NoteCaptureTick(capture.Address(), 1);
  b::Game game = FakeGame();
  game.captureReset = nullptr;
  b::PcSurface<nc::FakeHost> surface(host, SetupFor(mc::Role::kServer), game);
  (void)surface.Read();
  EXPECT_EQ(surface.CapturePoints(true, true).status, pe::EffectStatus::kUnavailable);
  EXPECT_EQ(g_game.components.size(), kPointCount);
  g_game.Clear();
  game = FakeGame();
  game.dispatchComponent = nullptr;
  b::PcSurface<nc::FakeHost> other(host, SetupFor(mc::Role::kServer), game);
  (void)other.Read();
  EXPECT_EQ(other.CapturePoints(true, true).status, pe::EffectStatus::kUnavailable);
  EXPECT_EQ(g_game.resets.size(), kPointCount);
}

TEST_F(PauseEffectsBinding, ACapturePointSystemThatCannotBeReadFails) {
  b::NoteCaptureTick(kTinyEntry, 1);
  b::PcSurface<nc::FakeHost> surface = Surface(mc::Role::kServer);
  (void)surface.Read();
  EXPECT_EQ(surface.CapturePoints(true, true).status, pe::EffectStatus::kFailed);
  EXPECT_TRUE(g_game.resets.empty());
}

// ---- one installation on the fake edge

TEST_F(PauseEffectsBinding, AnInstalledServerPausingRaisesCeaseFireAndResetsTheCapturePointsInOrder) {
  FakeCapture capture;
  capture.Build(kPointCount);
  b::NoteCaptureTick(capture.Address(), 1);
  b::NoteSession(reinterpret_cast<void*>(kNetGame));
  mailbox.bytes[rules::kPausedShown] = static_cast<std::uint8_t>(mc::PauseState::kOn);
  EXPECT_TRUE(b::InstallOn(host, SetupFor(mc::Role::kServer)));
  EXPECT_FALSE(b::InstallOn(host, SetupFor(mc::Role::kServer)));  // a second one changes nothing
  b::OnFrameOn<nc::FakeHost>();
  ASSERT_EQ(g_game.raises.size(), 1u);
  EXPECT_EQ(g_game.raises[0].event, pe::kEventCeaseFireOn);
  EXPECT_TRUE(g_game.raises[0].ownCease);
  EXPECT_EQ(g_game.resets.size(), kPointCount);
  EXPECT_EQ(g_game.components.size(), kPointCount);
  EXPECT_EQ(g_game.redraws, 1u);  // the first frame draws the page
  EXPECT_EQ(Records(host, "pause state changed").size(), 1u);
  EXPECT_EQ(Records(host, "pause capture points").size(), 1u);
  b::OnFrameOn<nc::FakeHost>();  // nothing new
  EXPECT_EQ(g_game.raises.size(), 1u);
}

TEST_F(PauseEffectsBinding, AnInstalledClientWritesPauseAllowedAfterTheMatchHasBeenLiveForTheDelay) {
  b::NoteSession(reinterpret_cast<void*>(kNetGame));
  b::NoteReadyLabel(1, 1, 1);
  mailbox.bytes[rules::kPausedShown] = 0;
  mailbox.bytes[rules::kMatchLive] = 1;
  mailbox.bytes[rules::kPauseAllowed] = 0;
  mailbox.bytes[rules::kPauseQueuedShown] = 0;
  EXPECT_TRUE(b::InstallOn(host, SetupFor(mc::Role::kClient)));
  b::OnFrameOn<nc::FakeHost>();
  EXPECT_EQ(mailbox.bytes[rules::kPauseAllowed], 0);
  host.nowMs = kT0 + pe::kPauseAllowedDelayMs;
  b::OnFrameOn<nc::FakeHost>();
  EXPECT_EQ(mailbox.bytes[rules::kPauseAllowed], 1);
  ASSERT_EQ(g_game.raises.size(), kTwoRaises);
  EXPECT_EQ(g_game.raises[0].event, pe::kEventAllUpdateState);
  EXPECT_EQ(g_game.raises[1].event, pe::kEventAlignmentChanged);
  ASSERT_EQ(g_game.texts.size(), 1u);
  EXPECT_EQ(g_game.texts[0].text, "PAUSE");
}

TEST_F(PauseEffectsBinding, NothingHappensBeforeAnInstallation) {
  b::OnFrameOn<nc::FakeHost>();
  b::NoteRulesAppliedOn<nc::FakeHost>();
  EXPECT_TRUE(g_game.raises.empty());
  EXPECT_TRUE(host.logged.empty());
}
