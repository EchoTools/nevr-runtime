// The PC binding of the item-use relay (docs/adr/0050-combat-message-schema.md section 4 rows 1 to 5; header runtime/combat/item_use_relay.h).
//
// It binds the relay's core (combat/item_use/item_use.h) to two things the core knows only as a concept: the EC page's cells (PageGame)
// and the process's one PC edge (WindowsHost). The decisions are src/combat/item_use/item_use_rules.h's and the core is item_use.h's;
// this file holds no decision.
//
// The cells (runtime/patch/ec_rules.h: the page at echovr.exe's kPageRva, spare bytes past .data):
//   - the teleport use counter, read: teleport 0xd40 (ec_rules.h kLocUse), written by the translocator script's teleport node
//     (combat/loc/loc_script_rules.h kCounterRva); this binding only reads it. The veil's, the point's and the overcharge's counters are
//     not read: the veil and the point are seen in the game's cooldown node (OnLocalUse, called through NoteLocalUse below), and the
//     overcharge's use is its own typed message from the same node (combat.cpp, NoticeLocalUse).
//   - the token blocks, written by ec_rules.h AddToken (+00 u32 count, +08 u64 expiry in 100 ns): veil 0xcc0, point 0xce0, teleport
//     0xd20, overcharge 0xca8. This binding is their one adder: veilnet.cpp carries none of the four types (its EC state carries no
//     type, so its client branch drops one, and its server relays none). Their takers, which this binding never touches, are the wall
//     script (veil and point: runtime/combat/wall_script.h kVeilTokenRva, kPointTokenRva) and the translocator script
//     (combat/loc/loc_script_rules.h kTokenRva).
//
// The caller is combat.cpp's item_use_cutover (Install on the first frame with the edge's host, then OnFrame each frame).
#include "runtime/combat/item_use_relay.h"

#include <winsock2.h>
#include <windows.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include "combat/combat_host.h"
#include "combat/item_use/item_use.h"
#include "runtime/compat/server_features.h"
#include "runtime/patch/ec_rules.h"

namespace nevr_item_use_relay {

namespace detail {

namespace iu = ::nevr_combat::item_use;

// The carried type each item's cells are named by in ec_rules.h (TokenOf takes the datagram's type byte): "VPTO", in Item order.
inline constexpr std::array<std::uint8_t, iu::kItems.size()> kCarriedTypes{'V', 'P', 'T', 'O'};

// The clock the token blocks' expiry is kept on: the machine's interrupt time in 100 ns, which is what veilnet.cpp's AddToken passes.
// KUSER_SHARED_DATA's InterruptTime, at the fixed address every Windows process (and Wine) maps it (veilnet.cpp InterruptTime).
inline constexpr std::uintptr_t kInterruptTimeAddress = 0x7ffe0008;

inline std::uint64_t SystemInterruptTime() noexcept {
  return *reinterpret_cast<const volatile std::uint64_t*>(kInterruptTimeAddress);
}

/// The game, as the relay's core sees it (iu::ItemGame), over a page of the EC page's layout. A test hands it a buffer.
class PageGame {
 public:
  using Clock100 = std::uint64_t (*)() noexcept;
  using StatesFn = bool (*)() noexcept;
  using PeersFn = std::vector<std::uint64_t> (*)();

  PageGame(std::uint8_t* page, Clock100 clock, StatesFn states, PeersFn peers, std::uint32_t processId) noexcept
      : page_(page), clock_(clock), states_(states), peers_(peers), processId_(processId) {}

  std::uint32_t UseCounter(iu::Item item) const noexcept {
    return nevr_ec::Load32(page_ + nevr_ec::UseOf(static_cast<int>(item)));
  }

  void AddToken(iu::Item item) noexcept {
    nevr_ec::AddToken(page_ + nevr_ec::TokenOf(kCarriedTypes[static_cast<std::size_t>(item)]), clock_());
  }

  bool ServerStatesEchoCombat() const noexcept { return states_(); }

  std::vector<std::uint64_t> MatchPeers() const { return peers_ != nullptr ? peers_() : std::vector<std::uint64_t>(); }

  std::uint32_t ProcessId() const noexcept { return processId_; }

 private:
  std::uint8_t* page_;
  Clock100 clock_;
  StatesFn states_;
  PeersFn peers_;
  std::uint32_t processId_;
};

static_assert(iu::ItemGame<PageGame>);
static_assert(nevr_combat::CombatHost<nevr_combat::WindowsHost>);

inline bool ServerStatesEchoCombat() noexcept { return ::nevr_server_features::Client().Current().echoCombat; }

/// The page in this process: echovr.exe's image base plus the EC page's RVA.
inline std::uint8_t* ProductionPage() noexcept {
  return reinterpret_cast<std::uint8_t*>(GetModuleHandleW(nullptr)) + nevr_ec::kPageRva;
}

/// The relay and the game it runs over, built together because the relay holds a reference to the game.
template <class H>
struct Bound {
  Bound(H& host, PageGame gameIn, iu::Role role) : game(gameIn), relay(host, game, role) {}
  PageGame game;
  iu::ItemUseRelay<H, PageGame> relay;
};

}  // namespace detail

namespace {

// The process's one relay. The game-loop thread is the only caller of every function here, so it holds no lock. Its destructor only
// frees memory: it removes no listener and writes no line (the edge's Shutdown removed the listeners first).
std::unique_ptr<detail::Bound<nevr_combat::WindowsHost>> g_relay;

}  // namespace

namespace detail {

nevr_combat::HostStatus InstallWith(nevr_combat::WindowsHost& host, bool isServer, const PageGame& game) {
  if (g_relay != nullptr) return nevr_combat::HostStatus::kDuplicateType;
  g_relay = std::make_unique<Bound<nevr_combat::WindowsHost>>(
      host, game, isServer ? nevr_combat::item_use::Role::kServer : nevr_combat::item_use::Role::kClient);
  return g_relay->relay.Install();
}

}  // namespace detail

nevr_combat::HostStatus Install(nevr_combat::WindowsHost& host, bool isServer, const Inputs& inputs) {
  const detail::PageGame game(detail::ProductionPage(), &detail::SystemInterruptTime, &detail::ServerStatesEchoCombat,
                              inputs.matchPeers, GetCurrentProcessId());
  return detail::InstallWith(host, isServer, game);
}

void OnFrame() {
  if (g_relay != nullptr) g_relay->relay.OnFrame();
}

bool NoteLocalUse(::nevr_combat::item_use::Item item) { return g_relay != nullptr && g_relay->relay.OnLocalUse(item); }

void Shutdown() { g_relay.reset(); }

}  // namespace nevr_item_use_relay
