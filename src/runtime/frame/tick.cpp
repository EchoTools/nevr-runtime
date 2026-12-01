/*
 * tick.cpp — the runtime's per-frame work dispatcher.
 *
 * It lives apart from patch/binary_bug_fixes.cpp, whose hook drives it: it shares
 * no state with any of the engine bug-fix hooks there.
 *
 * WHICH SITE DRIVES THIS, AND WHY IT MATTERS (N86)
 *
 * The obvious frame site — CPrecisionSleep::Wait, the engine's own frame pacer —
 * was entered ZERO times on a dedicated server, measured across a full run with
 * the hook installed, before #511 paced the server's clock. Since then it runs on
 * every server frame that ends inside its step, and never on one that overruns,
 * so it is still no per-frame site (#2109 serves UDP pings from it). Wiring
 * per-frame work there and watching
 * `just verify` go green proved the call site existed in source; it proved
 * nothing about whether it runs. Plugins got no OnFrame, modules got no tick,
 * and nothing said so.
 *
 * GetTimeMicroseconds IS live in server mode, and far hotter than once a frame,
 * so dispatch is rate-limited by elapsed time using that hook's own return
 * value — no extra clock, and it tracks real time rather than a call count that
 * varies with engine load.
 *
 * Both sites call this one function. Separate copies could disagree about
 * something as basic as whether the host was a server (N110). One dispatcher,
 * always.
 */

#include "runtime/frame/tick.h"
#include "runtime/frame/frame_stats.h"
#include "runtime/frame/window_watch.h"
#ifdef NEVR_SCENARIO_CONTROL
#include "runtime/scenario/scenario_control.h"
#endif

#include "abi/echovr_functions.h"
#include "core/globals.h"
#include "core/logging.h"
#include "runtime/combat/combat_edge.h"  // S58: the combat core's PC edge (OnFrame below)
#include "runtime/combat/combat_wiring.h"  // the rules effects the frame applies for VeilNet (ApplyRulesEffects, B4 stage 1)
#include "runtime/combat/combat.h"  // the OVERCHARGE and item-use cutovers' frames (overcharge_cutover::OnFrame, item_use_cutover::OnFrame below)
#include "runtime/compat/peer_message.h"  // Poll
#include "runtime/compat/self_check.h"  // Flush
#include "modules/platform_compat/src/game_folder_redirect.h"  // #575: LogFirstUses
#include "runtime/ext/module_loader.h"    // TickModules
#include "runtime/content/map_session_pin_game.h"  // nevr_map_session_pin::Tick (ADR 0048 decision 9)
#include "runtime/ext/plugin_loader.h"    // TickPlugins
#include "runtime/hook/hook_guard.h"
#include "runtime/hook/hook_liveness.h"
#include "runtime/lifecycle/cli.h"             // g_isServer
#include "runtime/lifecycle/config.h"          // LogServerStepReadBack
#include "runtime/lifecycle/crash_recovery.h"  // EnsureStackReserve
#include "runtime/lifecycle/server_timestep.h"
#include "runtime/lifecycle/update_worker.h"
#include "runtime/log/builtin_filter.h"
#include "runtime/patch/equipment_refire.h"
#include "runtime/patch/new_unlocks_clear.h"
#include "runtime/patch/peer_timeout_log.h"
#include "runtime/patch/invite_answer_apply.h"
#include "runtime/patch/pnsrad_enabler.h"
#include "runtime/patch/render_config_hook.h"
#include "runtime/patch/resource_sets.h"
#include "runtime/patch/ui_text_writer.h"

namespace nevr_frame {

namespace {

volatile LONG g_tickReentry = 0;

uint64_t g_lastTickUs = 0;

constexpr uint64_t kTickIntervalUs = 8000;  // ~125 Hz, the frame-pacer cadence
constexpr uint64_t kSelfCheckIntervalUs = 250000;  // self-check probes and sends: four times a second

/// Ticks between periodic liveness reports: ~30s at 8ms.
constexpr LONG kLivenessReportEvery = 3750;

}  // namespace

void DispatchPerFrameWork(uint64_t nowUs) {
    // 0 means the caller had no usable clock. Bail rather than let the unsigned
    // subtraction below wrap to a huge value and fire the tick.
    if (nowUs == 0) return;
    if (nowUs - g_lastTickUs < kTickIntervalUs) return;
    if (InterlockedExchange(&g_tickReentry, 1) != 0) return;  // already inside
    g_lastTickUs = nowUs;

    EnsureStackReserve();  // N69: covers whatever thread drives the loop
    nevr_pnsrad_enabler::ApplyLoadsMissedAtLibraryReturn();
    nevr_pnsrad_enabler::InstallPendingDiagnostics();
    nevr_builtin_log_filter::InstallPnsradHook();  // N90: idempotent; installs once pnsrad.dll loads
    nevr_builtin_log_filter::PollHealth();         // N89: health must not depend on the hook it watches
    nevr_window_watch::Poll(nowUs / 1000);         // #341: a client whose X window vanished quits (Wine only; a no-op on a server)
    nevr_frame_stats::Poll(nowUs);                 // #954: drains the frame-time rings; one line per 10 s (a no-op while diagnostics.frame_stats is off)
    // #575: the first rewrite of the game's _local and _temp, recorded by the file-call hooks, which never log themselves.
    // Two atomic loads a frame once both are written. No dispatcher, thread or Tick* site (N86).
    nevr_platform_compat::game_folder_redirect::LogFirstUses();
    // #1139, ADR 0022: the render_config line. A no-op until Install ran on a client; then one evaluation a second.
    // No new dispatcher, thread or Tick* site (N86): it runs inside this function like the calls around it.
    nevr_render_config_hook::Poll(nowUs);
    // #1200, ADR 0024 section 6: the swapped release is confirmed started once this dispatcher has run for 10 s. Here it is one atomic
    // compare; the confirmation itself runs on its own thread. Not new per-frame work of its own: no thread, dispatcher or Tick* site (N86).
    nevr_update::OnFrame(nowUs);
    // #2365: nEVR's control messages on the game's broadcaster: the listener once the net game's broadcaster exists, and on
    // a server the capabilities of each newly accepted peer (its match read every 250 ms). No dispatcher, thread or Tick* site (N86).
    nevr_peer_message::Poll(nowUs);

    // Self-checks: run the probes and send what is queued, a few times a second (a no-op when off).
    {
        static uint64_t s_lastSelfCheckUs = 0;
        if (!g_isServer && nowUs - s_lastSelfCheckUs >= kSelfCheckIntervalUs) {
            s_lastSelfCheckUs = nowUs;
            nevr_self_check::Flush();
        }
    }

    // Liveness + N83/N84 evidence.
    {
        static volatile LONG s_ticks = 0;
        const LONG t = InterlockedIncrement(&s_ticks);
        // #515: one read-back of the server's clock, about a second in. N86/N110: no new dispatcher or
        // Tick* site; this runs inside DispatchPerFrameWork like the rest.
        if (nevr_server_timestep::ShouldReadBack(g_isServer != FALSE, t)) LogServerStepReadBack(t);
        if (t == 1) {
            Log(EchoVR::LogLevel::Info,
                "[NEVR.PATCH] per-frame tick ALIVE — plugin/module OnFrame "
                "now dispatched (host=%s)", g_isServer ? "server" : "client");
        }
        if ((t % kLivenessReportEvery) == 0) {
            // N86-class standing check: name every hook that installed and has
            // never been entered. This is the measurement whose absence let a
            // dead per-frame tick ship for a day.
            nevr_hook_liveness::Report("periodic");

            // N84's only production call site was plugin_loader.cpp, gated on a
            // plugin finishing its init — a server that loads zero plugins (a
            // plain broadcaster host, no plugins/ deployed) never re-verified a
            // single guarded address for its entire run. Any hook clobbered by
            // something other than a plugin double-detour was structurally
            // undetectable. VerifyAll's own ERROR log fires on mismatch; a clean
            // pass gets one quiet heartbeat line instead of nothing.
            const int hookCollisions = nevr_hook_guard::VerifyAll("periodic");
            if (hookCollisions == 0) {
                Log(EchoVR::LogLevel::Debug,
                    "[NEVR.PATCH] hook guard: %d guarded address(es) verified clean (periodic)",
                    nevr_hook_guard::RecordedCount());
            } else {
                // Deliberate severity asymmetry, not an inconsistency: this periodic
                // check reports and keeps the process running (VerifyAll's own ERROR
                // above names the site), while plugin_loader.cpp calls the same
                // VerifyAll() right after a plugin's init and escalates to
                // ServerFatal on the identical nonzero-collisions condition. At
                // plugin-load time the process is still setting up and the collision
                // is almost certainly that plugin's own doing, so failing loud is
                // cheap and precise. Here the server is already live; killing it over
                // a hook that may not even be load-bearing right now would cost more
                // than degrading and reporting does. Logged once per process, not
                // every periodic tick, to match the edge-triggered ERROR above it.
                static bool s_explainedNonFatal = false;
                if (!s_explainedNonFatal) {
                    s_explainedNonFatal = true;
                    Log(EchoVR::LogLevel::Debug,
                        "[NEVR.PATCH] hook guard: periodic collision(s) are reported and "
                        "the server keeps running here — not fatal, unlike "
                        "plugin_loader.cpp's post-plugin-init check on the same "
                        "condition (setup-time collisions fail loud; a live session is "
                        "kept up and degraded instead)");
                }
            }
        }
    }

    NevrGameContext gctx = {};
    gctx.base_addr = reinterpret_cast<uintptr_t>(EchoVR::g_GameBaseAddress);
    gctx.flags = g_isServer ? NEVR_HOST_IS_SERVER : NEVR_HOST_IS_CLIENT;
    if (g_isHeadless) gctx.flags |= NEVR_HOST_IS_HEADLESS;
    gctx.ctx_size = sizeof(NevrGameContext);
    gctx.get_plugin_count = GetLoadedPluginCount;
    gctx.get_plugin_info = GetLoadedPluginInfo;
    TickPlugins(&gctx);

    NevrModuleContext mctx = {};
    mctx.base_addr = reinterpret_cast<uintptr_t>(EchoVR::g_GameBaseAddress);
    mctx.flags = gctx.flags;
    TickModules(&mctx);

    // ADR 0048 decision 9: the session map pin's tick, on the game thread every frame. It makes no game call while no map is listed
    // or mounted (nevr_map_session_pin::TickWith), so a run without maps does nothing here.
    nevr_map_session_pin::Tick();

    // Peer timeout log: a client silent to its host for the threshold logs one Warning (runtime/patch/peer_timeout_log_rules.h).
    nevr_peer_timeout_log::CheckNoSend();

    // #2161: a resource-set mount deferred until the game's manifest exists (run on the game's own thread only), and
    // the sets' read summary.
    {
        const unsigned long loop = GameLoopThreadId();
        nevr_resource_sets::OnFrame(loop != 0 && loop == GetCurrentThreadId());
    }

    // #906, #896: the UI text writer touches the game's UI state, so it runs on the thread that runs the game's main
    // wrapper (crash_recovery.cpp records it) only. This dispatcher is also driven from GetTimeMicroseconds, which any
    // thread may call. The client's CPrecisionSleep::Wait hook is not a usable site: measured entries=0 on a client.
    {
        const unsigned long loop = GameLoopThreadId();
        // #1278: the invite answers become texts first, so the writer below can write them in the same frame.
        if (loop != 0 && loop == GetCurrentThreadId()) nevr_invite_apply::OnFrame();
        if (loop != 0 && loop == GetCurrentThreadId()) nevr_ui_text::OnFrame();
        // #2121: the equipment change handlers send events into the game's scripts, so they run on the loop's thread too.
        if (loop != 0 && loop == GetCurrentThreadId()) nevr_equipment_refire::OnFrame();
        // #2410: a held clear of the new unlocks is re-armed once its update's acknowledgement has arrived; one pointer test while nothing is held.
        if (loop != 0 && loop == GetCurrentThreadId()) nevr_new_unlocks_clear::OnFrame();
        // S58: the combat core's PC edge, created on the first frame and ticked on each frame after it (runtime/combat/combat_edge.h). No new dispatcher, thread or Tick* site (N86).
        if (loop != 0 && loop == GetCurrentThreadId()) nevr_combat_edge::OnFrame(g_isServer != FALSE, g_isHeadless != FALSE);
        // The OVERCHARGE cutover, after the edge's frame: it registers its messages on the first frame that has the edge's host, wires
        // the damage path's rules, and ends the rules' windows each frame (runtime/combat/combat.h, overcharge_cutover).
        if (loop != 0 && loop == GetCurrentThreadId()) nevr_combat::overcharge_cutover::OnFrame();
        // The item-use relay, after the edge's frame: it installs on the first frame that has the edge's host, then a client watches its
        // four use counters and sends one request per use (runtime/combat/combat.h, item_use_cutover).
        if (loop != 0 && loop == GetCurrentThreadId()) nevr_combat::item_use_cutover::OnFrame();
        // B4 stage 1: VeilNet's rules effects run here, on the game-loop thread, instead of from the receive hook, their only other
        // home, which B4 removes (runtime/combat/combat_wiring.h, ApplyRulesEffects).
        if (loop != 0 && loop == GetCurrentThreadId()) nevr_combat::veilnet::ApplyRulesEffects();
    }

#ifdef NEVR_SCENARIO_CONTROL
    nevr_scenario_control::OnFrame();  // test builds only: queued scenario actions run on the loop's thread
#endif

    InterlockedExchange(&g_tickReentry, 0);
}

}  // namespace nevr_frame
