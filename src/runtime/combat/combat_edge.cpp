#include "runtime/combat/combat_edge.h"

#include <memory>
#include <mutex>
#include <string_view>
#include <utility>
#include <vector>

#include "abi/echovr.h"
#include "core/logging.h"
#include "runtime/combat/bindings/process_damage_pass_entry.h"
#include "runtime/ext/plugin_broadcast.h"

namespace nevr_combat_edge {

static_assert(nevr_combat::CombatHost<nevr_combat::WindowsHost>, "the PC edge is a combat host");

namespace {

constexpr char kRoleServer[] = "server";
constexpr char kRoleClient[] = "client";

// Set by Shutdown: the frames after it create nothing, so the loader's teardown is not undone by a later frame.
bool g_stopped = false;

// drone_killed (EnableDroneKilled, QueueDroneKilled). The death hook that queues a kill may run on any thread; the frame drains the
// queue on the game-loop thread (at most nevr_drone_killed::kMaxPendingKills at once). The lock guards the four values below; the messages themselves are touched on the game-loop thread only.
std::mutex g_droneLock;
bool g_droneWanted = false;
bool g_droneRefused = false;
nevr_combat_edge::DroneKilledMessages::ApplyFn g_droneApply = nullptr;
nevr_drone_killed::KillQueue g_droneQueue;

}  // namespace

namespace detail {

void EdgeOwner::Create(const NevrGameContext* ctx, const char* role) {
  host_ = std::make_unique<nevr_combat::WindowsHost>(ctx, role);
  server_ = ctx != nullptr && (ctx->flags & NEVR_HOST_IS_SERVER) != 0;
}

OverchargeInstall EdgeOwner::InstallOvercharge() {
  if (host_ == nullptr) return OverchargeInstall::kNoEdge;
  if (overcharge_ != nullptr) return OverchargeInstall::kAlreadyInstalled;
  overcharge_ = std::make_unique<nevr_combat::overcharge::Messages<nevr_combat::WindowsHost>>(
      *host_, server_ ? nevr_combat::overcharge::Role::kServer : nevr_combat::overcharge::Role::kClient);
  const nevr_combat::overcharge::Installed installed = overcharge_->Install();
  // A type the broadcaster cannot take yet is kNotReady: the edge keeps the registration and asks again each frame. Any other
  // status but kOk is final, and the host's edge has written the Warning that names the type.
  const auto taken = [](nevr_combat::HostStatus status) {
    return status == nevr_combat::HostStatus::kOk || status == nevr_combat::HostStatus::kNotReady;
  };
  return taken(installed.use) && taken(installed.link) && taken(installed.unlink) ? OverchargeInstall::kRegistered
                                                                                     : OverchargeInstall::kRefused;
}

nevr_combat::overcharge::Messages<nevr_combat::WindowsHost>* EdgeOwner::Overcharge() const { return overcharge_.get(); }

nevr_combat::HostStatus EdgeOwner::InstallDroneKilled(DroneKilledMessages::ApplyFn apply) {
  if (host_ == nullptr) return nevr_combat::HostStatus::kNotReady;
  if (droneKilled_ != nullptr) return nevr_combat::HostStatus::kOk;
  // A server sends one message to every peer of its match: the game's all-peers peer, the one the retail lobby-settings broadcast
  // passes (lobby_settings_relay.h, echovr.exe 0x1401a93e0).
  droneKilled_ = std::make_unique<DroneKilledMessages>(*host_, server_ ? nevr_drone_killed::Role::kServer : nevr_drone_killed::Role::kClient,
                                                       EchoVR::Peer_AllPeers, apply);
  const nevr_combat::HostStatus status = droneKilled_->Install();
  // kNotReady is kept: the host's Tick asks again each frame. Any other status but kOk is final, and the host wrote the Warning.
  if (status != nevr_combat::HostStatus::kOk && status != nevr_combat::HostStatus::kNotReady) droneKilled_.reset();
  return status;
}

DroneKilledMessages* EdgeOwner::DroneKilled() const { return droneKilled_.get(); }

bool EdgeOwner::Server() const { return server_; }


nevr_combat::WindowsHost* EdgeOwner::Host() const { return host_.get(); }

void EdgeOwner::Release() {
  if (host_ == nullptr) return;
  // The listeners go first: a listener's registration points at the host, and no message may reach it once the host is gone.
  nevr_plugin_broadcast::RemoveListeners(nevr_combat::kCombatPluginId);
  // The damage path reads the OVERCHARGE rules through this pointer (overcharge_cutover::OnFrame, combat.cpp): it stops reading them before they are freed.
  nevr_combat::binding_process_damage_pass::g_rules = nullptr;
  droneKilled_.reset();
  overcharge_.reset();
  host_.reset();
}

void EdgeOwner::Forget() {
  nevr_combat::binding_process_damage_pass::g_rules = nullptr;
  droneKilled_.reset();
  overcharge_.reset();
  host_.reset();
}

void TickDroneKilled(EdgeOwner& owner) {
  // Nothing is taken from the queue before the edge has a host: a kill queued before the first frame waits for it (KillQueue bounds it).
  if (owner.Host() == nullptr) return;
  const char* role = owner.Server() ? kRoleServer : kRoleClient;
  DroneKilledMessages::ApplyFn apply = nullptr;
  bool refused = false;
  std::vector<std::uint32_t> kills;
  std::uint64_t full = 0;
  {
    std::lock_guard<std::mutex> guard(g_droneLock);
    if (!g_droneWanted) return;
    apply = g_droneApply;
    refused = g_droneRefused;
    kills = g_droneQueue.Take();
    full = g_droneQueue.TakeDropped();
  }
  if (full != 0) {
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.COMBAT] drone_killed dropped role=%s count=%llu reason=queue_full (more kills waited for the edge than one 16-bit kill "
        "number range: the clients keep showing these drones)",
        role, static_cast<unsigned long long>(full));
  }
  if (!refused && owner.DroneKilled() == nullptr) {
    const std::string_view name = nevr_combat::overcharge::StatusName(owner.InstallDroneKilled(apply));
    if (owner.DroneKilled() == nullptr) {
      std::lock_guard<std::mutex> guard(g_droneLock);
      g_droneRefused = true;
      Log(EchoVR::LogLevel::Warning,
          "[NEVR.COMBAT] drone_killed not wired role=%s status=%.*s (the edge refused the message type: a client keeps showing a drone "
          "the server killed, and a server's kills are not announced)",
          role, static_cast<int>(name.size()), name.data());
    } else {
      Log(EchoVR::LogLevel::Info,
          "[NEVR.COMBAT] drone_killed wired role=%s status=%.*s (a server announces each drone kill to every peer; a client shuts down a "
          "drone its server killed)",
          role, static_cast<int>(name.size()), name.data());
    }
  }
  DroneKilledMessages* messages = owner.DroneKilled();
  if (messages == nullptr) {
    if (!kills.empty()) {
      Log(EchoVR::LogLevel::Warning,
          "[NEVR.COMBAT] drone_killed dropped role=%s count=%zu reason=not_wired (the clients keep showing these drones)", role,
          kills.size());
    }
    return;
  }
  // A client's ledger follows its authority every frame, so a new server's kill numbers are not taken for the last one's.
  messages->Tick();
  for (const std::uint32_t drone : kills) messages->Killed(drone);
}

}  // namespace detail

namespace {

// The one owner has no static destructor: DLL_PROCESS_DETACH runs under the loader lock after ExitProcess has ended every other
// thread, and Release there would take the peer dispatch table's mutex and the log's locks, which a thread ended inside a log
// or dispatch call holds forever, so the client would hang at exit. The owner is leaked, as ws_bridge.cpp leaks its listener
// holders; the OS reclaims the host when the process ends. Shutdown is the explicit release.
detail::EdgeOwner& Owner() {
  static detail::EdgeOwner& owner = *new detail::EdgeOwner();
  return owner;
}

}  // namespace

namespace detail {

void ForgetForTest() {
  Owner().Forget();
  g_stopped = false;
  std::lock_guard<std::mutex> guard(g_droneLock);
  g_droneWanted = false;
  g_droneRefused = false;
  g_droneApply = nullptr;
  g_droneQueue.Clear();
}

}  // namespace detail

void OnFrame(bool isServer, bool isHeadless) {
  if (g_stopped) return;
  detail::EdgeOwner& owner = Owner();
  if (owner.Host() == nullptr) {
    // The context the loader builds for a plugin (ext/plugin_loader.cpp ContextFor): the host's flags and size, this owner's id,
    // and the broadcast calls. The edge holds its own copy, so this local goes out of scope with the function.
    NevrGameContext ctx = {};
    ctx.flags = isServer ? NEVR_HOST_IS_SERVER : NEVR_HOST_IS_CLIENT;
    if (isHeadless) ctx.flags |= NEVR_HOST_IS_HEADLESS;
    ctx.ctx_size = sizeof(NevrGameContext);
    ctx.plugin_id = nevr_combat::kCombatPluginId;
    nevr_plugin_broadcast::Offer(ctx);
    const char* role = isServer ? kRoleServer : kRoleClient;
    owner.Create(&ctx, role);
    Log(EchoVR::LogLevel::Info,
        "[NEVR.COMBAT] combat edge started role=%s; the combat core ticks each frame, and no combat listener is registered until a "
        "binding seam registers one from a frame",
        role);
  }
  if (nevr_combat::WindowsHost* host = owner.Host(); host != nullptr) host->Tick();
  detail::TickDroneKilled(owner);
}

void EnableDroneKilled(DroneKilledMessages::ApplyFn apply) {
  std::lock_guard<std::mutex> guard(g_droneLock);
  g_droneWanted = true;
  g_droneApply = apply;
}

void QueueDroneKilled(std::uint32_t drone) {
  std::lock_guard<std::mutex> guard(g_droneLock);
  g_droneQueue.Push(drone);
}

DroneKilledMessages* DroneKilled() { return Owner().DroneKilled(); }

OverchargeInstall InstallOvercharge(bool overchargeOn) {
  detail::EdgeOwner& owner = Owner();
  if (owner.Host() == nullptr) return OverchargeInstall::kNoEdge;
  if (!overchargeOn) return OverchargeInstall::kSwitchOff;
  return owner.InstallOvercharge();
}

nevr_combat::overcharge::Messages<nevr_combat::WindowsHost>* Overcharge() { return Owner().Overcharge(); }

void Shutdown() {
  g_stopped = true;
  Owner().Release();
}

nevr_combat::WindowsHost* Host() { return Owner().Host(); }

}  // namespace nevr_combat_edge
