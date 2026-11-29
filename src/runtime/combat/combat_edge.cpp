#include "runtime/combat/combat_edge.h"

#include <memory>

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


nevr_combat::WindowsHost* EdgeOwner::Host() const { return host_.get(); }

void EdgeOwner::Release() {
  if (host_ == nullptr) return;
  // The listeners go first: a listener's registration points at the host, and no message may reach it once the host is gone.
  nevr_plugin_broadcast::RemoveListeners(nevr_combat::kCombatPluginId);
  // The damage path reads the OVERCHARGE rules through this pointer (overcharge_cutover::OnFrame, combat.cpp): it stops reading them before they are freed.
  binding_process_damage_pass::g_rules = nullptr;
  overcharge_.reset();
  host_.reset();
}

void EdgeOwner::Forget() {
  binding_process_damage_pass::g_rules = nullptr;
  overcharge_.reset();
  host_.reset();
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
}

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
