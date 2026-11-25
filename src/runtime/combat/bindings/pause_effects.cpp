// The PC binding of PAUSE's game-thread effects (docs/adr/0050-combat-message-schema.md section 10; the core is
// src/combat/match_control/pause_effects.h, the decisions pause_effects_rules.h, the addresses pause_effects_targets.h, the records
// docs/quest/combat/pause_effects.md).
//
// The core decides and logs; this file is the PC half of its one seam, the PauseSurface: the RULES mailbox's bytes it reads and the one it
// writes (+0x35), and the four game functions it calls. Each call is a CALL of the game's own function, never a hook: the owners of the
// detours on three of them (DispatchEventToSession, SetText and DispatchComponentEvent) are other pieces.
//
// Inert: nothing in the tree calls Install until the cutover seam that removes VeilNet's PAUSE path does (brief 19 step B2), so no game
// function is resolved, no byte of the mailbox is written and nothing is called by this file today.
//
// Each cell this file writes, with its writers (docs/adr/0039: one owner per game behaviour). Today VeilNet's ApplyPause is the writer and
// this file writes none, since nothing calls it; B2 makes this file the writer in the same change that removes VeilNet's:
//   +0x35 PAUSE allowed (a client), one byte, as VeilNet's ApplyPause writes it.
// The cells it reads: +0x2E PAUSE shown, +0x2F match live, +0x34 PAUSE queued, and the five the RULES page's rows are made from (+0x11,
// +0x2C, +0x2D, +0x30, +0x31).
//
// How a call reaches the game. The addresses are checked once, in Install: each function's first 16 bytes must be the stock prologue
// (pause_effects_targets.h) or a 5-byte jump (E9) followed by the stock bytes from the first instruction boundary after it, which is what
// an installed detour of the one hook manager, or of Detours, leaves. A call goes through the entry in both cases. So when the runtime's
// detour is in place the call passes through it: VeilNet called the function behind its detour (veilnet.cpp g_real_dispatch, g_real_dce,
// g_real_settext) and skipped it; whether B2 wants the same is its question. A mismatch is one Warning with Rule 6's fields
// (docs/standards/logging.md) and that effect is unavailable. A fault inside a call is not caught here (VeilNet's EC_TRY caught it and dropped its
// session pointer), and a call the game faults in ends the process through the runtime's own crash path. Guarded (nevr/pc/safe_memory.h):
// the reads of an entry's 16 bytes in Install, and every read of the capture system (its vtable, its fields, the tables they point to and the
// link and param the component reference returns). Not guarded: the plain reads of the RULES mailbox bytes, the one-byte write of +0x35, and the
// game functions themselves; the mailbox pointer is the caller's and is the game's own memory.
//
// Threads: every call is made on the game thread, as the port requires; the shared inputs the hooks of other pieces note (the session, the
// capture tick, the labels) are written on that thread too.
#include <winsock2.h>

#include <windows.h>

#include <array>
#include <atomic>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

#include "combat/combat_host_windows.h"
#include "combat/match_control/pause_effects.h"
#include "combat/match_control/pause_effects_targets.h"
#include "nevr/pc/safe_memory.h"
#include "runtime/combat/rules_state.h"

namespace binding_pause_effects {

namespace mc = nevr_combat::match_control;
namespace pe = nevr_combat::match_control::pause_effects;
namespace rules = nevr_combat::rules;

// The game's functions, as the prologues read in pause_effects_targets.h give them (x64: the one calling convention).
using DispatchEventFn = void (*)(void* netGame, std::uint64_t event);
using CaptureResetFn = void (*)(std::uint64_t captureSystem, std::uint32_t handle);
using DispatchComponentFn = void (*)(std::uint64_t gameSpace, std::uint64_t event, std::uint64_t link, std::uint64_t param, std::uint32_t flags);
using SetTextFn = std::uint64_t (*)(std::uint64_t canvas, std::uint32_t handle, std::uint64_t element, const char* text);
using ComponentRefFn = std::uint64_t* (*)(std::uint64_t captureSystem, std::uint64_t* out, std::uint32_t handle);

struct Game {
  DispatchEventFn dispatchEvent = nullptr;
  CaptureResetFn captureReset = nullptr;
  DispatchComponentFn dispatchComponent = nullptr;
  SetTextFn setText = nullptr;
};

struct Setup {
  mc::Role role = mc::Role::kClient;
  /// The RULES mailbox: the game's base plus rules::kMailboxRva. Null reads as zero and drops the write.
  volatile std::uint8_t* mailbox = nullptr;
  /// The game's base address (the image base the VAs of pause_effects_targets.h are relative to).
  std::uintptr_t base = 0;
  /// Makes the RULES page's rows again from the mailbox (VeilNet's PageTexts, which the cutover supplies). Null draws nothing.
  void (*redrawPageTexts)() = nullptr;
  /// The four game functions. Empty: Install resolves and checks them from `base`. A test passes its own.
  std::optional<Game> game;
};

// ---- the entry check (Rule 6)

enum class Entry : std::uint8_t { kStock, kDetoured, kMismatch };

inline Entry Classify(const std::array<std::uint8_t, pe::kPrologueBytes>& actual, const pe::Target& target) {
  bool stock = true;
  for (std::size_t i = 0; i < pe::kPrologueBytes; ++i) stock = stock && actual[i] == target.prologue[i];
  if (stock) return Entry::kStock;
  if (actual[0] != pe::kJmpRel32Opcode) return Entry::kMismatch;
  for (std::size_t i = target.afterJump; i < pe::kPrologueBytes; ++i) {
    if (actual[i] != target.prologue[i]) return Entry::kMismatch;
  }
  return Entry::kDetoured;
}

namespace detail {

inline constexpr std::size_t kHexDigitsPerByte = 2;
inline constexpr std::size_t kHexChars = kHexDigitsPerByte * pe::kPrologueBytes + 1;
inline constexpr unsigned kNibbleBits = 4;
inline constexpr std::uint8_t kNibbleMask = 0x0f;
inline constexpr std::size_t kNumberChars = 32;
inline constexpr int kHexBase = 16;
inline constexpr std::size_t kNoDifference = pe::kPrologueBytes;

inline std::string_view Hex(std::array<char, kHexChars>& out, const std::array<std::uint8_t, pe::kPrologueBytes>& bytes) {
  static constexpr char kDigits[] = "0123456789abcdef";
  std::size_t n = 0;
  for (const std::uint8_t byte : bytes) {
    out[n++] = kDigits[byte >> kNibbleBits];
    out[n++] = kDigits[byte & kNibbleMask];
  }
  return std::string_view(out.data(), n);
}

}  // namespace detail

/// Resolves one target's entry: its address when the entry is stock or detoured, null (and one Warning) when it is not or cannot be read.
template <nevr_combat::CombatHost H>
void* ResolveOne(H& host, std::uintptr_t base, const pe::Target& target) {
  void* entry = reinterpret_cast<void*>(base + static_cast<std::uintptr_t>(target.va - pe::kImageBase));
  std::array<std::uint8_t, pe::kPrologueBytes> actual{};
  const bool readable = nevr::SafeMemcpy(actual.data(), entry, actual.size());
  if (readable && Classify(actual, target) != Entry::kMismatch) return entry;
  std::size_t first = detail::kNoDifference;
  for (std::size_t i = 0; i < pe::kPrologueBytes && first == detail::kNoDifference; ++i) {
    if (actual[i] != target.prologue[i]) first = i;
  }
  std::array<char, detail::kHexChars> expectedHex{};
  std::array<char, detail::kHexChars> actualHex{};
  std::array<char, detail::kNumberChars> vaText{};
  std::array<char, detail::kNumberChars> firstText{};
  const auto va = std::to_chars(vaText.data(), vaText.data() + vaText.size(), target.va, detail::kHexBase);
  const auto diff = std::to_chars(firstText.data(), firstText.data() + firstText.size(), static_cast<std::uint64_t>(first));
  const nevr_combat::LogField fields[] = {
      {"name", target.name},
      {"va", std::string_view(vaText.data(), static_cast<std::size_t>(va.ptr - vaText.data()))},
      {"expected", detail::Hex(expectedHex, target.prologue)},
      {"actual", readable ? detail::Hex(actualHex, actual) : std::string_view("unreadable")},
      {"first_difference", std::string_view(firstText.data(), static_cast<std::size_t>(diff.ptr - firstText.data()))},
      {"consequence", "the effect of PAUSE that calls this game function does nothing on this build"}};
  host.Log(nevr_combat::LogRecord{nevr_combat::LogLevel::kWarning, "pause target refused", fields});
  return nullptr;
}

/// Resolves the four functions from `base`, checking each entry first.
template <nevr_combat::CombatHost H>
Game Resolve(H& host, std::uintptr_t base) {
  Game game;
  game.dispatchEvent = reinterpret_cast<DispatchEventFn>(ResolveOne(host, base, pe::kDispatchEvent));
  game.captureReset = reinterpret_cast<CaptureResetFn>(ResolveOne(host, base, pe::kCaptureReset));
  game.dispatchComponent = reinterpret_cast<DispatchComponentFn>(ResolveOne(host, base, pe::kDispatchComponent));
  game.setText = reinterpret_cast<SetTextFn>(ResolveOne(host, base, pe::kSetText));
  return game;
}

// ---- the inputs other pieces note, on the game thread

struct Shared {
  std::atomic<void*> session{nullptr};  // CR15NetGame, from the observer of DispatchEventToSession (VeilNet's g_netgame)
  std::atomic<std::uint64_t> captureSystem{0};  // the capture tick's system (VeilNet's g_capture_tick.cs)
  std::atomic<std::uint64_t> captureCount{0};   // ... and its running count
  std::atomic_bool ownCeaseFire{false};         // set while this file raises a cease-fire event
  pe::LabelBook labels;
  std::atomic_bool writingLabel{false};         // set while this file draws a label
};

inline Shared& SharedInputs() {
  static Shared shared;
  return shared;
}

/// The game's net game, as the observer of DispatchEventToSession sees it; null forgets it.
inline void NoteSession(void* netGame) { SharedInputs().session.store(netGame, std::memory_order_relaxed); }

/// The capture tick's system and running count (veilnet.cpp InstallCaptureTime's stub).
inline void NoteCaptureTick(std::uint64_t captureSystem, std::uint64_t count) {
  SharedInputs().captureSystem.store(captureSystem, std::memory_order_relaxed);
  SharedInputs().captureCount.store(count, std::memory_order_relaxed);
}

/// A place the game wrote "TEAM READY" (the filter on SetText calls this, once per write).
inline pe::LabelNote NoteReadyLabel(std::uint64_t canvas, std::uint32_t handle, std::uint64_t element) {
  return SharedInputs().labels.Note(pe::LabelKey{canvas, element, handle});
}

/// True while this file raises its own cease-fire event, which a cease-fire filter lets through (VeilNet's g_own_cease).
inline bool RaisingOwnCeaseFire() { return SharedInputs().ownCeaseFire.load(std::memory_order_relaxed); }

/// True while this file draws a label itself, so the filter on SetText does not take it for the podium's (VeilNet's g_settext_own).
inline bool DrawingOwnLabel() { return SharedInputs().writingLabel.load(std::memory_order_relaxed); }

// ---- the surface

/// The label the filter on SetText is to draw for a write of `written`: what was shown, instead of the podium's TEAM READY.
inline std::string_view FilterText(std::string_view written, std::string_view shown) {
  return pe::TextToDraw(written, shown, DrawingOwnLabel());
}

template <nevr_combat::CombatHost H>
class PcSurface final : public pe::PauseSurface {
 public:
  PcSurface(H& host, const Setup& setup, const Game& game)
      : host_(host), mailbox_(setup.mailbox), game_(game), redraw_(setup.redrawPageTexts), shared_(SharedInputs()) {}

  pe::FrameFacts Read() noexcept override {
    pe::FrameFacts facts;
    facts.paused = PauseOf(Byte(rules::kPausedShown));
    facts.sessionReady = shared_.session.load(std::memory_order_relaxed) != nullptr;
    facts.matchLive = Byte(rules::kMatchLive) != 0;
    facts.pauseAllowed = Byte(rules::kPauseAllowed) != 0;
    facts.pauseQueued = Byte(rules::kPauseQueuedShown) != 0;
    facts.labelsWritable = game_.setText != nullptr;
    // Once a frame on both roles, as VeilNet keeps "when the count last moved" current (veilnet.cpp:1565, :1599): a tick that stopped long ago
    // is not found running when a pause begins.
    capturing_ = watch_.Look(shared_.captureCount.load(std::memory_order_relaxed), host_.NowMs());
    facts.pageCells = pe::PageCells{Byte(rules::kClassicShown), Byte(rules::kChassisShown), Byte(rules::kPointRate),
                                    Byte(rules::kPayloadMap), Byte(rules::kPspeedShown)};
    return facts;
  }

  pe::EffectResult RaiseEvent(std::uint64_t event, bool ownCeaseFire) noexcept override {
    void* session = shared_.session.load(std::memory_order_relaxed);
    if (game_.dispatchEvent == nullptr || session == nullptr) return {pe::EffectStatus::kUnavailable, 0};
    if (ownCeaseFire) shared_.ownCeaseFire.store(true, std::memory_order_relaxed);
    game_.dispatchEvent(session, event);
    if (ownCeaseFire) shared_.ownCeaseFire.store(false, std::memory_order_relaxed);
    return {};
  }

  pe::EffectResult CapturePoints(bool reset, bool announce) noexcept override {
    const std::uint64_t system = shared_.captureSystem.load(std::memory_order_relaxed);
    if (!capturing_ || system == 0) return {};  // no capture point is ticking: nothing to do
    const bool missing = (reset && game_.captureReset == nullptr) || (announce && game_.dispatchComponent == nullptr);
    std::uint16_t count = 0;
    std::uint64_t dense = 0;
    std::uint64_t sparse = 0;
    std::uint64_t vtable = 0;
    std::uint64_t refSlot = 0;
    std::uint64_t space = 0;
    if (!nevr::SafeReadU16(system + pe::kCaptureCount, &count) || !nevr::SafeReadU64(system + pe::kCaptureDenseToSparse, &dense) ||
        !nevr::SafeReadU64(system + pe::kCaptureSparseTable, &sparse) || !nevr::SafeReadU64(system, &vtable) ||
        !nevr::SafeReadU64(vtable + pe::kCaptureComponentRefSlot, &refSlot) || !nevr::SafeReadU64(system + pe::kCaptureGameSpace, &space)) {
      return {pe::EffectStatus::kFailed, 0};
    }
    const auto ref = reinterpret_cast<ComponentRefFn>(refSlot);
    std::uint32_t handled = 0;
    for (std::uint16_t i = 0; i < count && i < pe::kMaxCapturePoints; ++i) {
      std::uint16_t sparseIndex = 0;
      std::uint16_t generation = 0;
      if (!nevr::SafeReadU16(dense + static_cast<std::uint64_t>(i) * sizeof(std::uint16_t), &sparseIndex) ||
          !nevr::SafeReadU16(sparse + static_cast<std::uint64_t>(sparseIndex) * pe::kSparseEntryBytes + pe::kSparseGenerationOffset,
                             &generation)) {
        return {pe::EffectStatus::kFailed, handled};
      }
      const std::uint32_t handle = static_cast<std::uint32_t>(sparseIndex) | (static_cast<std::uint32_t>(generation) << pe::kHandleGenerationShift);
      if (reset && game_.captureReset != nullptr) game_.captureReset(system, handle);
      if (announce && game_.dispatchComponent != nullptr) {
        std::array<std::uint64_t, pe::kCaptureComponentRefWords> a{};
        std::array<std::uint64_t, pe::kCaptureComponentRefWords> b{};
        std::uint64_t param = 0;
        std::uint64_t link = 0;
        const std::uint64_t paramAt = reinterpret_cast<std::uintptr_t>(ref(system, a.data(), handle)) + sizeof(std::uint64_t);
        const std::uint64_t linkAt = reinterpret_cast<std::uintptr_t>(ref(system, b.data(), handle));
        if (!nevr::SafeReadU64(paramAt, &param) || !nevr::SafeReadU64(linkAt, &link)) return {pe::EffectStatus::kFailed, handled};
        game_.dispatchComponent(space, pe::kEventPossessionChanged, link, param, kPossessionFlags);
      }
      ++handled;
    }
    return {missing ? pe::EffectStatus::kUnavailable : pe::EffectStatus::kDone, handled};
  }

  void WritePauseAllowed(bool value) noexcept override {
    if (mailbox_ != nullptr) mailbox_[rules::kPauseAllowed] = value ? 1 : 0;
  }

  pe::EffectResult SetLabel(std::string_view text) noexcept override {
    if (game_.setText == nullptr) return {pe::EffectStatus::kUnavailable, 0};
    std::array<char, kLabelChars> terminated{};
    if (text.size() >= terminated.size()) return {pe::EffectStatus::kFailed, 0};
    for (std::size_t i = 0; i < text.size(); ++i) terminated[i] = text[i];
    shared_.writingLabel.store(true, std::memory_order_relaxed);
    std::uint32_t written = 0;
    for (std::size_t i = 0; i < shared_.labels.Count(); ++i) {
      const pe::LabelKey& label = shared_.labels.At(i);
      game_.setText(label.canvas, label.handle, label.element, terminated.data());
      ++written;
    }
    shared_.writingLabel.store(false, std::memory_order_relaxed);
    return {pe::EffectStatus::kDone, written};
  }

  void RedrawPageTexts() noexcept override {
    if (redraw_ != nullptr) redraw_();
  }

  void SessionLost() noexcept override { shared_.session.store(nullptr, std::memory_order_relaxed); }

 private:
  static constexpr std::size_t kLabelChars = 16;
  /// DispatchComponentEvent's fifth argument for OnPossessionChanged (veilnet.cpp:1271, `dispatch(..., 1)`; unconfirmed there).
  static constexpr std::uint32_t kPossessionFlags = 1;

  std::uint8_t Byte(std::uint32_t offset) const { return mailbox_ != nullptr ? mailbox_[offset] : std::uint8_t{0}; }

  /// The PAUSE byte as a state: 1 on, 2 resuming, anything else off.
  static mc::PauseState PauseOf(std::uint8_t byte) {
    if (byte == static_cast<std::uint8_t>(mc::PauseState::kOn)) return mc::PauseState::kOn;
    if (byte == static_cast<std::uint8_t>(mc::PauseState::kResuming)) return mc::PauseState::kResuming;
    return mc::PauseState::kOff;
  }

  H& host_;
  volatile std::uint8_t* mailbox_;
  Game game_;
  void (*redraw_)();
  Shared& shared_;
  pe::CaptureWatch watch_;
  bool capturing_ = false;
};

// ---- the installation

template <nevr_combat::CombatHost H>
class Installed {
 public:
  Installed(H& host, const Setup& setup, const Game& game)
      : surface_(host, setup, game), core_(host, setup.role, surface_) {}

  void OnFrame() noexcept { core_.Tick(); }
  void NoteRulesApplied() noexcept { core_.NoteRulesApplied(); }
  pe::PauseEffects<H>& Core() { return core_; }

 private:
  PcSurface<H> surface_;
  pe::PauseEffects<H> core_;
};

/// The process's one installation on edge `H`, empty until Install.
template <nevr_combat::CombatHost H>
std::optional<Installed<H>>& Slot() {
  static std::optional<Installed<H>> installed;
  return installed;
}

/// Checks the four functions (unless the setup holds them), makes the effects and keeps them for OnFrame. A second call changes nothing and
/// answers false. Nothing is registered with the host and nothing is hooked.
template <nevr_combat::CombatHost H>
bool InstallOn(H& host, const Setup& setup) {
  std::optional<Installed<H>>& installed = Slot<H>();
  if (installed) return false;
  const Game game = setup.game ? *setup.game : Resolve(host, setup.base);
  installed.emplace(host, setup, game);
  return true;
}

template <nevr_combat::CombatHost H>
void OnFrameOn() {
  if (Slot<H>()) Slot<H>()->OnFrame();
}

template <nevr_combat::CombatHost H>
void NoteRulesAppliedOn() {
  if (Slot<H>()) Slot<H>()->NoteRulesApplied();
}

/// Tests only: forgets the installation and the shared inputs, so one binary can run each case from a clean state.
template <nevr_combat::CombatHost H>
void ForgetForTest() {
  Slot<H>().reset();
  Shared& shared = SharedInputs();
  shared.session.store(nullptr);
  shared.captureSystem.store(0);
  shared.captureCount.store(0);
  shared.ownCeaseFire.store(false);
  shared.writingLabel.store(false);
  shared.labels = pe::LabelBook{};
}

// The PC edge's entry points, which the cutover seam calls (inert until then).
inline bool Install(nevr_combat::WindowsHost& host, const Setup& setup) { return InstallOn(host, setup); }
inline void OnFrame() { OnFrameOn<nevr_combat::WindowsHost>(); }
inline void NoteRulesApplied() { NoteRulesAppliedOn<nevr_combat::WindowsHost>(); }

}  // namespace binding_pause_effects
