#pragma once

// The process's one PC edge of the combat core's port (combat/combat_host_windows.h, docs/quest/combat/combat_host.md, "The PC
// edge"). The runtime owns it here: the first frame creates it, every later frame ticks it, and Shutdown releases it. The binding
// seams (S12, S27, S36, S42) register their listeners through Host().
//
// Threads. OnFrame, Host and Shutdown are called on the game-loop thread only: the frame dispatcher calls OnFrame only there
// (tick.cpp). A call to Shutdown from another thread while the loop runs is not supported.
//
// Process exit. Shutdown's only caller is UnloadPlugins, which has no production caller, so a production process never releases
// the edge: the runtime's owner is leaked (combat_edge.cpp, Owner) and has no static destructor. A destructor at DLL detach
// would run under the loader lock after ExitProcess ended every other thread, and Release takes the peer dispatch table's mutex
// and writes a log line through the log's locks; a thread ended while it held one of them leaves it held, and the detach would
// wait forever. Nothing is lost by not releasing: no listener is registered in this tree, and none can fire once the process
// has ended. The seam that registers the first listener decides its production removal.

#include <memory>

#include "combat/combat_host_windows.h"
#include "combat/overcharge/overcharge.h"

namespace nevr_combat_edge {

/// Once per frame on the game-loop thread. The first call creates the edge, from the host's own flags, and writes the one
/// `combat edge started` record; every call then ticks it (the edge's Tick does four comparisons while nothing is registered,
/// three once it has announced). Does nothing after Shutdown.
void OnFrame(bool isServer, bool isHeadless);

/// Drops the combat listeners (the owner kCombatPluginId) and releases the edge, in that order: the listeners go before the host
/// they point at. Once Shutdown has run, OnFrame creates nothing and does nothing, so a frame after the loader's teardown cannot
/// register the listeners again. Idempotent.
void Shutdown();

/// The edge, or null before the first OnFrame and after Shutdown.
nevr_combat::WindowsHost* Host();

/// What InstallOvercharge did.
enum class OverchargeInstall {
  kNoEdge,            // no edge yet (before the first OnFrame) or none after Shutdown: nothing was registered
  kSwitchOff,         // combat.overcharge is off: nothing was registered, so the three types stay free for a plugin
  kAlreadyInstalled,  // the listeners are registered: nothing was asked of the host again
  kRegistered,        // each type is bound or waiting for the broadcaster (the edge's Tick asks again each frame)
  kRefused,           // the host refused at least one type for good (the edge wrote the Warning that names it)
};

/// Registers the listeners of the three OVERCHARGE messages (combat/overcharge/overcharge.h) on the edge, when `overchargeOn` (the
/// `combat.overcharge` switch) is true. With the switch off it does nothing. Nothing in the runtime calls it yet: the OVERCHARGE cutover
/// does, so until then the three types are unregistered and the game is unchanged. Game-loop thread only, like OnFrame.
OverchargeInstall InstallOvercharge(bool overchargeOn);

/// The OVERCHARGE sender and listener the edge holds, or null before InstallOvercharge registered them (or after Shutdown). The cutover
/// seam sends through it, and calls its Tick once per frame on a server.
nevr_combat::overcharge::Messages<nevr_combat::WindowsHost>* Overcharge();

namespace detail {

/// The owner of the edge. The runtime holds one, leaked, behind OnFrame, Host and Shutdown, so it is never destroyed. Its
/// destructor only drops the host: it removes no listener, takes no lock and writes nothing (see "Process exit" above).
/// Declared here so a test can build one of its own and see that.
class EdgeOwner {
 public:
  EdgeOwner() = default;
  ~EdgeOwner() = default;
  EdgeOwner(const EdgeOwner&) = delete;
  EdgeOwner& operator=(const EdgeOwner&) = delete;

  /// Creates the host from ctx (the host copies it). Call once, while Host() is null.
  void Create(const NevrGameContext* ctx, const char* role);
  /// The host, or null when none was created or it was released.
  nevr_combat::WindowsHost* Host() const;
  /// Removes the combat listeners, then destroys the OVERCHARGE messages and the host, in that order. Does nothing when there is no
  /// host, so it is idempotent.
  void Release();
  /// Creates the OVERCHARGE messages on the host and registers their three listeners. Call once, with a host.
  OverchargeInstall InstallOvercharge();
  /// The OVERCHARGE messages, or null before InstallOvercharge and after Release.
  nevr_combat::overcharge::Messages<nevr_combat::WindowsHost>* Overcharge() const;
  /// Tests only: drops the host without the broadcast call.
  void Forget();

 private:
  // Declared after host_, so it is destroyed before it: its listeners point at the host.
  std::unique_ptr<nevr_combat::WindowsHost> host_;
  bool server_ = false;
  std::unique_ptr<nevr_combat::overcharge::Messages<nevr_combat::WindowsHost>> overcharge_;
};

/// Tests only: forgets the edge and the shutdown without the broadcast calls, so one test binary can run each case from a clean
/// state. Nothing in the runtime calls it.
void ForgetForTest();

}  // namespace detail

}  // namespace nevr_combat_edge
