#include "runtime/lifecycle/config.h"
#include "modules/platform_compat/src/game_folder_redirect.h"  // #575: ResolvedForLog
#include "runtime/compat/status_redirect_check.h"
#include "runtime/lifecycle/config_redirect_result.h"
#include "runtime/lifecycle/login_redirect_override.h"
#include "runtime/compat/ws_bridge.h"
#include "runtime/log/url_diagnostics.h"
#include "runtime/lifecycle/cli.h"
#include "runtime/lifecycle/service_config.h"  // N133 S3: NEVR keys now come from config.yaml
#include "runtime/ext/module_loader.h"
#include "core/globals.h"
#include "core/logging.h"
#include "abi/echovr_functions.h"
#include "runtime/hook/patching.h"
#include "runtime/hook/addresses.h"
#include "runtime/lifecycle/server_timestep.h"
#include "runtime/server/broadcaster_config.h"
#include "runtime/lifecycle/readable_memory.h"

#include <atomic>
#include <cstdio>
#include <exception>
#include <new>
#include <string>

/// <summary>
/// The game instance pointer -- stored globally for social message injection.
/// Set during PreprocessCommandLineHook, used to navigate to the broadcaster.
/// Path: pGame + 0x8518 -> CR15NetGame -> lobby -> +0x008 -> Broadcaster*
/// </summary>
PVOID g_pGame = NULL;

/// <summary>
/// The local config stored in ./_local/config.json.
/// </summary>
EchoVR::Json* g_localConfig = NULL;

/// <summary>
/// Early-loaded config for URI redirect hooks that fire before the game loads its config.
/// Loaded during Initialize() from _local/config.json using the game's JSON parser.
/// </summary>
static EchoVR::Json g_earlyConfig = {NULL, NULL};
EchoVR::Json* g_earlyConfigPtr = NULL;

/// <summary>
/// Early-load _local/config.json, if one exists, with the game's own JSON loader
/// (a static function in the EXE, usable this early).
///
/// Issue #21: this file is OPTIONAL. N133 moved every NEVR-owned key to
/// config.yaml; what is left in a config.json is only what the stock engine reads
/// natively, and the engine loads its own copy regardless (LoadLocalConfigHook).
/// A server must not ServerFatal when this finds nothing: that would kill a
/// correctly configured config.yaml-only deployment. Absent is
/// normal (Info); present but unparseable is a Warning naming the file, because
/// the operator wrote something the engine is going to ignore.
/// </summary>
VOID LoadEarlyConfig() {
  CHAR configPath[MAX_PATH] = {0};
  CHAR moduleDir[MAX_PATH] = {0};
  GetModuleFileNameA(reinterpret_cast<HMODULE>(EchoVR::g_GameBaseAddress), moduleDir, MAX_PATH);
  // Strip the filename to get the directory
  CHAR* lastSlash = strrchr(moduleDir, '\\');
  if (lastSlash) *(lastSlash + 1) = '\0';

  // Try _local/config.json next to the exe first, then walk up parent directories.
  // Supports both flat layouts (bin/win10/_local/) and nested layouts (echovr/_local/).
  const CHAR* searchPaths[] = {
    "%s_local\\config.json",
    "%s..\\_local\\config.json",
    "%s..\\..\\_local\\config.json",
  };

  BOOL anyPresent = FALSE;
  for (const CHAR* searchPath : searchPaths) {
    snprintf(configPath, MAX_PATH, searchPath, moduleDir);
    // Only hand EXISTING files to the game's loader: a missing path is the
    // supported case now, and the loader reports every miss as an error.
    if (GetFileAttributesA(configPath) == INVALID_FILE_ATTRIBUTES) continue;
    anyPresent = TRUE;
    const UINT32 loadResult = EchoVR::LoadJsonFromFile(&g_earlyConfig, configPath, 1);
    if (loadResult == 0 && g_earlyConfig.root != NULL) {
      g_earlyConfigPtr = &g_earlyConfig;
      // #575: the file actually read, which the game folder redirect may have moved to the nEVR root.
      Log(EchoVR::LogLevel::Info, "[NEVR.PATCH] Early config loaded from: %s",
          nevr_platform_compat::game_folder_redirect::ResolvedForLog(configPath).c_str());
      return;
    }
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.PATCH] %s exists but did not parse (error %u) — ignored; NEVR settings come "
        "from config.yaml",
        nevr_platform_compat::game_folder_redirect::ResolvedForLog(configPath).c_str(), loadResult);  // #575: the file read
  }

  if (!anyPresent) {
    Log(EchoVR::LogLevel::Info,
        "[NEVR.PATCH] no _local/config.json under %s or the two folders above it (the _local beside the exe and the "
        "install's are read from %%LOCALAPPDATA%%\\nevr\\echovr\\game\\_local; optional — NEVR settings come from "
        "config.yaml)",
        moduleDir);
  }
}

// #511, #595: a server's fixed time step, 1,000,000 / network.tick_rate_hz microseconds (flat key
// nevr_tick_rate_hz, default 120; 0 keeps the game's own 30 a second). The step's state (echovr.exe +
// FIXED_TIMESTEP_PTR, the global at RVA 0x20A00E8) is there once the local config loads; the flag that makes
// the game use it is set before PreprocessCommandLine (boot.cpp). The rate is range-checked and the slot's
// current value bounds-checked before the write (N31), and the write is read back (ApplyStep, #605). The step
// is a 64-bit field at state+0x90 (ConfigureClocks, echovr.exe 0x140127a04: MOV qword ptr [RBX + 0x90], RAX).
// The second clock ConfigureClocks writes the same way, at [pGame+0x7B00] (0x140127a0f-0x140127a34), is left
// alone, as the legacy patch did. The outcome is recorded for boot.cpp's log line (ServerStepWrite).
static nevr_server_timestep::StepRecord g_stepRecord;

// #1785: whether network.tick_rate_hz held a valid value in config.yaml. An explicit rate applies to every game type;
// without one the rate follows the session's game type (ApplySessionTimestep). Written once at config load, read from
// the session-create callback.
static std::atomic<bool> g_tickRateConfigured{false};

nevr_server_timestep::StepWrite ServerStepWrite() { return g_stepRecord.Load(); }

// network.server_port (flat key nevr_server_port): the dedicated server's broadcaster port when -server-port is not given. Read at
// each config load. A value that is not a port is logged and ignored, so the game's own port binds.
static void ReadServerPortConfig() {
  if (!g_isServer) return;
  const CHAR* text = NevrCfgGetFlat("nevr_server_port");
  bool invalid = false;
  g_serverPortCfg = nevr_broadcaster_config::ParseServerPort(text, &invalid);
  if (invalid) {
    Log(EchoVR::LogLevel::Warning, "[NEVR.CONFIG] network.server_port=%s is not a port (allowed 1..65535); ignored", text);
  }
}

static void ApplyServerTimestep() {
  using nevr_server_timestep::StepOutcome;
  const CHAR* rateText = nullptr;
  if (g_isServer) {
    rateText = NevrCfgGetFlat("nevr_tick_rate_hz");
    std::string rateProblem;
    g_headlessTickRateHz = nevr_server_timestep::ParseTickRateHz(rateText, &rateProblem);
    g_tickRateConfigured.store(rateText != nullptr && rateText[0] != '\0' && rateProblem.empty(),
                               std::memory_order_relaxed);
    if (!rateProblem.empty()) {
      Log(EchoVR::LogLevel::Warning,
          "[NEVR.PATCH] network.tick_rate_hz=%s is %s (allowed 0 or %u..%u); using %u Hz", rateText,
          rateProblem.c_str(), static_cast<unsigned>(nevr_server_timestep::kMinTickRateHz),
          static_cast<unsigned>(nevr_server_timestep::kMaxTickRateHz), static_cast<unsigned>(g_headlessTickRateHz));
    }
  }
  // The global is module data and always readable; ApplyStep decides on isServer, so a client writes nothing.
  // #2109: a server boots with no session, so the boot write is the idle step. The session's rate (the parsed
  // network.tick_rate_hz, or the game type's default) is written when a session opens (ApplySessionTimestep).
  const uint32_t bootRate = nevr_server_timestep::kIdleTickRateHz;
  CHAR* state = *reinterpret_cast<CHAR**>(EchoVR::g_GameBaseAddress + nevr_patch_addresses::FIXED_TIMESTEP_PTR);
  uint64_t* stepField = nevr_server_timestep::FieldAt(state, nevr_patch_addresses::FIXED_TIMESTEP_OFFSET);
  const nevr_server_timestep::StepWrite w = nevr_server_timestep::ApplyStep(g_isServer != FALSE, bootRate, stepField);
  g_stepRecord.Store(w);
  const char* source = rateText != nullptr && rateText[0] != '\0' ? "config.yaml" : "default";
  switch (w.outcome) {
    case StepOutcome::kSet:
      Log(EchoVR::LogLevel::Info,
          "[NEVR.PATCH] server tick rate: %u a second until a session opens (idle step %u us; the game had %llu us); "
          "a session runs at network.tick_rate_hz=%u (source=%s; 0 is the game's own %u a second, and Combat gets %u "
          "unless the key is set)",
          static_cast<unsigned>(bootRate), static_cast<unsigned>(w.stepUs), static_cast<unsigned long long>(w.was),
          static_cast<unsigned>(g_headlessTickRateHz), source,
          static_cast<unsigned>(nevr_server_timestep::kGameTickRateHz),
          static_cast<unsigned>(nevr_server_timestep::kCombatTickRateHz));
      break;
    case StepOutcome::kKeepGameStep:  // not reached: the boot rate is the idle rate, never 0
      Log(EchoVR::LogLevel::Info, "[NEVR.PATCH] server tick rate: the game's own step is kept (%llu us); source=%s",
          static_cast<unsigned long long>(w.was), source);
      break;
    case StepOutcome::kStateMissing:
      Log(EchoVR::LogLevel::Warning,
          "[NEVR.PATCH] server idle tick rate not set rate=%u Hz: the game's time step state is not there when the "
          "local config loads (the server idles at the game's own step)",
          static_cast<unsigned>(bootRate));
      break;
    case StepOutcome::kRateRefused:
      Log(EchoVR::LogLevel::Warning, "[NEVR.PATCH] server idle tick rate not set rate=%u Hz: outside the allowed range",
          static_cast<unsigned>(bootRate));
      break;
    case StepOutcome::kUnexpectedOldValue:
      Log(EchoVR::LogLevel::Warning,
          "[NEVR.PATCH] server idle tick rate not set rate=%u Hz: the step slot holds %llu us, which is no step "
          "(version drift; allowed %u..%u us)",
          static_cast<unsigned>(bootRate), static_cast<unsigned long long>(w.was),
          static_cast<unsigned>(nevr_server_timestep::kMinPlausibleStepUs),
          static_cast<unsigned>(nevr_server_timestep::kMaxPlausibleStepUs));
      break;
    case StepOutcome::kWriteDidNotHold:
      Log(EchoVR::LogLevel::Warning,
          "[NEVR.PATCH] server idle tick rate write did not hold rate=%u Hz wrote=%u us read_back=%llu us",
          static_cast<unsigned>(bootRate), static_cast<unsigned>(w.stepUs), static_cast<unsigned long long>(w.after));
      break;
    case StepOutcome::kNotServer:
    case StepOutcome::kNotApplied:
      break;  // a client: nothing was written, nothing to say
  }
}

// #1785: a session's step by its game type. The step slot is a plain field of the clock the game runs on, so it is
// written again when a session opens: Combat gets the 30 a second its physics was tuned for (the game's damping is
// per step, not per second), Arena and every other type the configured/default rate, and an explicit
// network.tick_rate_hz wins for all. The same plan, bounds checks and read-back as the boot write (ApplyStep, N31).
// Called from the session-create callbacks (server/gameserver_callbacks.cpp) with the type they stored; an empty
// type is a start frame that named none (ApplyUntypedSessionTimestep).
// #2109: the slot holds the idle step until now. A rate of 0 writes the game's own step back (RateToWrite), and a
// write that failed and left the idle step in the slot is followed by the game's own step (ApplySessionStep,
// SessionFallbackRateHz), so a session never runs at 6 a second when a write could change it.
void ApplySessionTimestep(const std::string& gameType, const std::string& sessionId) {
  using nevr_server_timestep::StepOutcome;
  const char* typeName = gameType.empty() ? "unknown" : gameType.c_str();
  try {
    const nevr_server_timestep::SessionRate rate = nevr_server_timestep::TickRateForGameType(
        gameType, g_headlessTickRateHz, g_tickRateConfigured.load(std::memory_order_relaxed));
    CHAR* state = *reinterpret_cast<CHAR**>(EchoVR::g_GameBaseAddress + nevr_patch_addresses::FIXED_TIMESTEP_PTR);
    const bool readable = nevr_crash_recovery::IsReadableMemory(state, nevr_server_timestep::kClockReadSpan);
    uint64_t* stepField =
        nevr_server_timestep::FieldAt(readable ? state : nullptr, nevr_patch_addresses::FIXED_TIMESTEP_OFFSET);
    const nevr_server_timestep::SessionStepWrite s =
        nevr_server_timestep::ApplySessionStep(g_isServer != FALSE, rate.hz, stepField);
    const nevr_server_timestep::StepWrite& w = s.first;
    if (w.outcome == StepOutcome::kNotServer) return;
    if (w.outcome == StepOutcome::kSet) g_stepRecord.Store(w);  // the read-back compares with the latest write
    if (s.fallbackHz != 0 && s.fallback.outcome == StepOutcome::kSet) g_stepRecord.Store(s.fallback);
    const bool failed = nevr_server_timestep::StepFailed(w.outcome);

    // What the session runs at when its own write failed, as far as the writes saw the slot.
    char runsAt[200] = "";
    if (failed) {
      uint64_t holds = 0;
      if (s.fallbackHz != 0 && s.fallback.outcome == StepOutcome::kSet) {
        std::snprintf(runsAt, sizeof(runsAt), " (the session runs at the game's own %u a second: the slot held the idle "
                      "step, and the fallback write held, step_us=%u)",
                      static_cast<unsigned>(s.fallbackHz), static_cast<unsigned>(s.fallback.stepUs));
      } else if (s.fallbackHz != 0) {
        std::snprintf(runsAt, sizeof(runsAt), " (the slot holds the idle step and the fallback write to %u a second "
                      "failed too, outcome=%s: the session may run at %u a second)",
                      static_cast<unsigned>(s.fallbackHz), nevr_server_timestep::OutcomeName(s.fallback.outcome),
                      static_cast<unsigned>(nevr_server_timestep::kIdleTickRateHz));
      } else if (nevr_server_timestep::SlotAfterFailure(w, &holds)) {
        std::snprintf(runsAt, sizeof(runsAt), " (the session runs at the step the slot holds, %llu us, which is not the "
                      "idle step)", static_cast<unsigned long long>(holds));
      } else {
        std::snprintf(runsAt, sizeof(runsAt), " (the clock is not readable, so nothing was written; the session "
                      "runs at whatever step that clock holds)");
      }
    }
    // N122: a mode decision logs its outcome at Info even when the step was already that value.
    Log(failed ? EchoVR::LogLevel::Warning : EchoVR::LogLevel::Info,
        "[NEVR.PATCH] session tick rate game_type=%s session=%s rate_hz=%u source=%s step_us=%u was_us=%llu "
        "outcome=%s%s",
        typeName, sessionId.c_str(), static_cast<unsigned>(rate.hz),
        nevr_server_timestep::RateSourceName(rate.source), static_cast<unsigned>(w.stepUs),
        static_cast<unsigned long long>(w.was), nevr_server_timestep::OutcomeName(w.outcome), runsAt);
  } catch (const std::bad_alloc&) {
    Log(EchoVR::LogLevel::Warning, "[NEVR.PATCH] session tick rate not set game_type=%s (out of memory)", typeName);
  } catch (const std::exception&) {
    Log(EchoVR::LogLevel::Warning, "[NEVR.PATCH] session tick rate not set game_type=%s (std::exception)", typeName);
  }
}

// #2109: a legacy start frame that names no game type still opens a session. When the slot holds the idle step (no
// session create wrote a rate first), the session gets the rate for an unknown type, the configured or default rate
// a server ran every session at before the step followed the type (UntypedSessionStartWrites). When a session create
// already wrote the session's own rate, it stays.
void ApplyUntypedSessionTimestep(const std::string& sessionId) {
  if (!g_isServer) return;
  const nevr_server_timestep::StepWrite last = ServerStepWrite();
  if (nevr_server_timestep::UntypedSessionStartWrites(last)) {
    ApplySessionTimestep(std::string(), sessionId);
    return;
  }
  // N122: the decision is logged when nothing is written too.
  Log(EchoVR::LogLevel::Info,
      "[NEVR.PATCH] session tick rate game_type=unknown session=%s outcome=kept step_us=%u last_write=%s (the start frame "
      "named no game type; the step already set for this session stays)",
      sessionId.c_str(), static_cast<unsigned>(last.stepUs), nevr_server_timestep::OutcomeName(last.outcome));
}

// #2109: puts the server back on the idle step when the game ends its session, or the service ends the one the server
// runs (nevr_server_timestep::IdlesAfterSessionEnd decides; server/gameserver.cpp EndServerSession and the CODE_ENDED
// case in server/gameserver_callbacks.cpp call this). A ServerDB reconnect does not: the game's match goes on. The same
// plan, bounds checks and read-back as the other writes (ApplyStep, N31).
void ApplyServerIdleTimestep(const char* reason, const std::string& sessionId) {
  using nevr_server_timestep::StepOutcome;
  try {
    CHAR* state = *reinterpret_cast<CHAR**>(EchoVR::g_GameBaseAddress + nevr_patch_addresses::FIXED_TIMESTEP_PTR);
    const bool readable = nevr_crash_recovery::IsReadableMemory(state, nevr_server_timestep::kClockReadSpan);
    uint64_t* stepField =
        nevr_server_timestep::FieldAt(readable ? state : nullptr, nevr_patch_addresses::FIXED_TIMESTEP_OFFSET);
    const nevr_server_timestep::StepWrite w =
        nevr_server_timestep::ApplyStep(g_isServer != FALSE, nevr_server_timestep::kIdleTickRateHz, stepField);
    if (w.outcome == StepOutcome::kNotServer) return;
    if (w.outcome == StepOutcome::kSet) g_stepRecord.Store(w);
    const bool failed = nevr_server_timestep::StepFailed(w.outcome);
    // N122: a mode decision logs its outcome at Info even when the step was already that value.
    Log(failed ? EchoVR::LogLevel::Warning : EchoVR::LogLevel::Info,
        "[NEVR.PATCH] idle tick rate reason=%s session=%s rate_hz=%u step_us=%u was_us=%llu outcome=%s%s",
        reason != nullptr ? reason : "unknown", sessionId.empty() ? "none" : sessionId.c_str(),
        static_cast<unsigned>(nevr_server_timestep::kIdleTickRateHz), static_cast<unsigned>(w.stepUs),
        static_cast<unsigned long long>(w.was), nevr_server_timestep::OutcomeName(w.outcome),
        failed ? " (the server keeps the step it had)" : "");
  } catch (const std::bad_alloc&) {
    Log(EchoVR::LogLevel::Warning, "[NEVR.PATCH] idle tick rate not set reason=%s (out of memory)",
        reason != nullptr ? reason : "unknown");
  } catch (const std::exception&) {
    Log(EchoVR::LogLevel::Warning, "[NEVR.PATCH] idle tick rate not set reason=%s (std::exception)",
        reason != nullptr ? reason : "unknown");
  }
}

// #515: the one-time read-back on a server, from the per-frame tick (frame/tick.cpp), at ONE moment (tick 125,
// about 1.2 s in: it says the step was live then, not that it stays live): is the step NEVR wrote
// in the clock the server runs on? Two writers of the clock global (echovr.exe 0x1420a00e8) exist, and the
// later one resets the step to 33333 (addresses.h, FIXED_TIMESTEP_PTR), so the write is not proof. The pointer and
// the bytes read are checked readable first (N31); an unreadable or null clock is logged as absent.
void LogServerStepReadBack(long tick) {
  try {
    const void* state =
        *reinterpret_cast<void* const*>(EchoVR::g_GameBaseAddress + nevr_patch_addresses::FIXED_TIMESTEP_PTR);
    const bool readable = nevr_crash_recovery::IsReadableMemory(state, nevr_server_timestep::kClockReadSpan);
    const nevr_server_timestep::ClockReadBack rb = nevr_server_timestep::ReadClockIf(readable, state);
    const nevr_server_timestep::ReadBackDecision d =
        nevr_server_timestep::DecideReadBack(ServerStepWrite(), g_headlessTickRateHz, rb, tick);
    Log(d.live ? EchoVR::LogLevel::Info : EchoVR::LogLevel::Warning, "[NEVR.PATCH] %s", d.line.c_str());
  } catch (const std::bad_alloc&) {
    Log(EchoVR::LogLevel::Warning, "[NEVR.PATCH] server clock read-back failed (out of memory)");
  } catch (const std::exception&) {
    Log(EchoVR::LogLevel::Warning, "[NEVR.PATCH] server clock read-back failed (std::exception)");
  }
}

/// <summary>
/// A detour hook for the game's function to load the local config.json for the game instance.
/// If a custom config path was provided via -config, it loads that file directly using
/// the game's internal JSON loading function, bypassing the default _local/config.json.
/// </summary>
/// <param name="pGame">A pointer to the game struct to load the config for.</param>
UINT64 LoadLocalConfigHook(PVOID pGame) {
  UINT64 result;

  // If a custom config.json path was provided, load it directly using the game's JSON loader
  if (g_customConfigPath[0] != '\0') {
    // Resolve to full path so the game's loader can find it regardless of CWD
    CHAR resolvedPath[MAX_PATH] = {0};
    DWORD len = GetFullPathNameA(g_customConfigPath, MAX_PATH, resolvedPath, NULL);
    const CHAR* configPath = (len > 0 && len < MAX_PATH) ? resolvedPath : g_customConfigPath;

    Log(EchoVR::LogLevel::Info, "[NEVR.PATCH] loading custom config from: %s", configPath);

    // Get the config destination pointer (pGame + 0x63240)
    using namespace nevr_patch_addresses;
    EchoVR::Json* configDest = reinterpret_cast<EchoVR::Json*>(static_cast<CHAR*>(pGame) + GAME_LOCAL_CONFIG_OFFSET);

    // Call the game's internal JSON loader directly with our custom path
    // The third parameter (1) indicates the validation level: 1 = standard validation
    UINT32 loadResult = EchoVR::LoadJsonFromFile(configDest, configPath, 1);

    if (loadResult != 0) {
      Log(EchoVR::LogLevel::Warning,
          "[NEVR.PATCH] custom config load failed path=%s error=%u — falling back to default config.json search",
          configPath, loadResult);
      // Fall back to loading the default config
      result = EchoVR::LoadLocalConfig(pGame);
    } else {
      Log(EchoVR::LogLevel::Info, "[NEVR.PATCH] Successfully loaded custom config from: %s", configPath);
      result = 0;  // Success
    }
  } else {
    // No custom config specified — try the default loader first.
    // If it fails (config not next to exe), search parent directories.
    result = EchoVR::LoadLocalConfig(pGame);

    using namespace nevr_patch_addresses;
    EchoVR::Json* configDest = reinterpret_cast<EchoVR::Json*>(static_cast<CHAR*>(pGame) + GAME_LOCAL_CONFIG_OFFSET);
    if (configDest->root == NULL) {
      // Default loader failed — search parent directories for _local/config.json
      CHAR moduleDir[MAX_PATH] = {0};
      GetModuleFileNameA((HMODULE)EchoVR::g_GameBaseAddress, moduleDir, MAX_PATH);
      CHAR* lastSlash = strrchr(moduleDir, '\\');
      if (lastSlash) *(lastSlash + 1) = '\0';

      const CHAR* parentPrefixes[] = {"..\\", "..\\..\\"};
      for (int i = 0; i < 2; i++) {
        CHAR tryPath[MAX_PATH] = {0};
        snprintf(tryPath, MAX_PATH, "%s%s_local\\config.json", moduleDir, parentPrefixes[i]);
        UINT32 loadResult = EchoVR::LoadJsonFromFile(configDest, tryPath, 1);
        if (loadResult == 0 && configDest->root != NULL) {
          Log(EchoVR::LogLevel::Info, "[NEVR.PATCH] Game config loaded from: %s",
              nevr_platform_compat::game_folder_redirect::ResolvedForLog(tryPath).c_str());  // #575: the file read
          result = 0;
          break;
        }
      }

      if (configDest->root == NULL) {
        // No config.json anywhere. The game reads its social layer settings (friends, parties,
        // presence) from that file, so without it those features are off. Hand the game the same
        // settings in memory through its own buffer parser (the path its file loader ends in),
        // built from config.yaml / the build's embedded defaults. The content holds the server
        // key and is never logged.
        const CHAR* builtIn = NevrCfgGameNativeConfigJson();
        if (builtIn != NULL) {
          const UINT32 loadResult = EchoVR::LoadJsonFromBuffer(
              configDest, builtIn, static_cast<INT64>(strlen(builtIn)));
          if (loadResult == 0 && configDest->root != NULL) {
            Log(EchoVR::LogLevel::Info,
                "[NEVR.PATCH] no game config.json: supplied the built-in game config "
                "(social_plugin: friends, parties, presence, matchmaking)");
            result = 0;
          } else {
            Log(EchoVR::LogLevel::Warning,
                "[NEVR.PATCH] no game config.json and the built-in game config failed to load "
                "(parser returned %u): friends and parties stay off", static_cast<unsigned>(loadResult));
          }
        } else {
          Log(EchoVR::LogLevel::Warning,
              "[NEVR.PATCH] game config.json not found in %s_local\\, ..\\_local\\, or ..\\..\\_local\\ (the first "
              "and the last are read from %%LOCALAPPDATA%%\\nevr\\echovr\\game\\_local) and no built-in game config "
              "is available (friends and parties stay off)",
              moduleDir);
        }
      }
    } else {
      Log(EchoVR::LogLevel::Info, "[NEVR.PATCH] game config.json loaded from default location");
    }
  }

  // Store a reference to the local config from the game structure
  using namespace nevr_patch_addresses;
  g_localConfig = reinterpret_cast<EchoVR::Json*>(static_cast<CHAR*>(pGame) + GAME_LOCAL_CONFIG_OFFSET);

  // NEVR config keys now come from config.yaml (N133 S3), not the game JSON. The
  // game's OWN config load above (into g_localConfig) is untouched, and the
  // JsonValueAsStringHook wildcard below still forwards any game key to the early
  // JSON — only OUR keys moved. g_localConfig stays the "game config struct
  // present" gate it always was (a pGame-offset pointer, ~always non-null here).
  if (g_localConfig != NULL) {
    // exitonerror
    const CHAR* exitOnErrorVal = NevrCfgGetFlat("exitonerror");
    if (exitOnErrorVal != NULL && (strcmp(exitOnErrorVal, "true") == 0 || strcmp(exitOnErrorVal, "1") == 0)) {
      g_exitOnError = TRUE;
    }

    // upnp
    const CHAR* upnpVal = NevrCfgGetFlat("upnp");
    if (upnpVal != NULL && (strcmp(upnpVal, "true") == 0 || strcmp(upnpVal, "1") == 0)) {
      g_upnpEnabled = TRUE;
    }
    // N122. Whether this key was found was UNOBSERVABLE: a missing key, a key
    // holding an unexpected value, and a key read correctly all produced exactly
    // the same output — none. Four captured runs had `"upnp":"true"` in the
    // config file and emitted no UPnP line of any kind, success or failure, so
    // there was no way to tell "disabled" from "never asked".
    Log(EchoVR::LogLevel::Info, "[NEVR.UPNP] config key upnp=%s -> enabled=%s",
        upnpVal ? upnpVal : "<absent>", g_upnpEnabled ? "true" : "false");

    // upnp_port (external port override): a port from 1 to 65535 (NevrCfgParseUpnpPort, #2801). Any other value leaves
    // g_upnpPort at its default.
    const CHAR* upnpPortVal = NevrCfgGetFlat("upnp_port");
    if (upnpPortVal != NULL && upnpPortVal[0] != '\0') {
      NevrCfgParseUpnpPort(upnpPortVal, &g_upnpPort);
    }

    // internal_ip override
    const CHAR* internalIpVal = NevrCfgGetFlat("internal_ip");
    if (internalIpVal != NULL && internalIpVal[0] != '\0') {
      strncpy(g_internalIpOverride, internalIpVal, sizeof(g_internalIpOverride) - 1);
    }

    // external_ip override
    const CHAR* externalIpVal = NevrCfgGetFlat("external_ip");
    if (externalIpVal != NULL && externalIpVal[0] != '\0') {
      strncpy(g_externalIpOverride, externalIpVal, sizeof(g_externalIpOverride) - 1);
    }

    // Arena rule overrides (float values, 0 = use game default)
    const CHAR* arenaRoundTimeVal = NevrCfgGetFlat("arena_round_time");
    if (arenaRoundTimeVal != NULL && arenaRoundTimeVal[0] != '\0') {
      g_arenaRoundTime = (FLOAT)atof(arenaRoundTimeVal);
      Log(EchoVR::LogLevel::Info, "[NEVR.PATCH] arena_round_time override=%.0fs source=config.yaml",
          g_arenaRoundTime);
    }
    const CHAR* arenaCelebrationVal = NevrCfgGetFlat("arena_celebration_time");
    if (arenaCelebrationVal != NULL && arenaCelebrationVal[0] != '\0') {
      g_arenaCelebrationTime = (FLOAT)atof(arenaCelebrationVal);
      Log(EchoVR::LogLevel::Info,
          "[NEVR.PATCH] arena_celebration_time override=%.1fs source=config.yaml", g_arenaCelebrationTime);
    }
    const CHAR* arenaMercyVal = NevrCfgGetFlat("arena_mercy_score");
    if (arenaMercyVal != NULL && arenaMercyVal[0] != '\0') {
      g_arenaMercyScore = (FLOAT)atof(arenaMercyVal);
      Log(EchoVR::LogLevel::Info, "[NEVR.PATCH] arena_mercy_score override=%.0f source=config.yaml",
          g_arenaMercyScore);
    }
  }

  ApplyServerTimestep();
  ReadServerPortConfig();
  return result;
}

/// <summary>
/// Helper function to get a service host from config.json with fallback logic.
/// Fallback chain: service_key -> loginservice_host -> default_url
/// </summary>
/// <param name="serviceKey">The primary config key to check (e.g., "configservice_host")</param>
/// <param name="defaultUrl">The default URL if no config override is found</param>
/// <returns>The resolved service URL</returns>
static CHAR* GetServiceHostWithFallback(const CHAR* serviceKey, const CHAR* defaultUrl) {
  // N133 S3: the service host + loginservice_host fallback now resolve from
  // config.yaml (nevr_cfg::ResolveServiceHost). Behaviour is unchanged — the same
  // primary -> loginservice_host -> default chain and the same three log lines —
  // and, load-bearing for HttpConnectHook's `uri == originalUri` identity check,
  // the EXACT defaultUrl pointer is returned when neither key is configured.
  int source = 2;  // 0 primary, 1 loginservice_host fallback, 2 none (use default)
  const char* host = NevrCfgServiceHost(serviceKey, &source);
  if (source == 0) {
    const std::string diagnostic = nevr_log_diagnostics::FormatUrlDiagnostic(
        "[NEVR.PATCH] Service override [" + std::string(serviceKey) + "]: ", host ? host : "");
    Log(EchoVR::LogLevel::Debug, "%s", diagnostic.c_str());
    return const_cast<CHAR*>(host);
  }
  if (source == 1) {
    const std::string diagnostic = nevr_log_diagnostics::FormatUrlDiagnostic(
        "[NEVR.PATCH] Service fallback [" + std::string(serviceKey) + " → loginservice_host]: ", host ? host : "");
    Log(EchoVR::LogLevel::Debug, "%s", diagnostic.c_str());
    return const_cast<CHAR*>(host);
  }
  const std::string diagnostic = nevr_log_diagnostics::FormatUrlDiagnostic(
      "[NEVR.PATCH] Service default [" + std::string(serviceKey) + "]: ", defaultUrl ? defaultUrl : "");
  Log(EchoVR::LogLevel::Debug, "%s", diagnostic.c_str());
  return const_cast<CHAR*>(defaultUrl);
}

/// <summary>
/// When the WebSocket bridge is active and nevr_socket_uri is configured, build a
/// relay URL for HTTP(S) service connections that weren't overridden by config.json.
/// The matching service (pnsradmatchmaking) uses protobuf over WebSocket, so it goes
/// through the bridge's local proxy just like loginservice and configservice.
/// Returns the original URL unchanged if the bridge isn't active or no target is set.
/// </summary>
static CHAR* AutoRelayThroughBridge(const CHAR* serviceKey, CHAR* url) {
  extern bool IsWebSocketBridgeActive();
  extern uint16_t GetWebSocketBridgePort();

  if (!IsWebSocketBridgeActive()) return url;

  // N133 S3: nevr_socket_uri now comes from config.yaml. NevrCfgAutoRelay returns
  // the interned ws://127.0.0.1:<port> relay when socket_uri is configured, else
  // null.
  const char* relayUrl = NevrCfgAutoRelay(GetWebSocketBridgePort());
  if (relayUrl == NULL) return url;

  const std::string diagnostic = nevr_log_diagnostics::FormatUrlPairDiagnostic(
      "[NEVR.PATCH] auto-relay [" + std::string(serviceKey) + "] through bridge: ",
      url ? url : "", " -> ", relayUrl);
  Log(EchoVR::LogLevel::Info, "%s", diagnostic.c_str());
  return const_cast<CHAR*>(relayUrl);
}

// Set by ArmServiceRedirects() at the start of the runtime bootstrap (see RedirectServiceUrl).
static std::atomic<bool> s_serviceRedirectsArmed{false};

/// <summary>
/// A detour hook for the game's HTTP(S) connect function. Redirects hardcoded endpoints
/// using config.json overrides with fallback chain: service_key -> loginservice_host -> default.
///
/// The game has NO centralized service endpoint registry. Each service manages its own
/// endpoint independently (CLoginService: loginservice_host, CNSRadMatchmaking:
/// matchingservice_host, CHTTPApi: hardcoded api.readyatdawn.com etc.). URL substring
/// matching is the correct approach given this per-service architecture.
///
/// When the WebSocket bridge is active and no explicit config override exists, services
/// are automatically relayed through the bridge (matchingservice, serverdb, etc.).
/// </summary>
UINT64 HttpConnectHook(PVOID unk, CHAR* uri) {
  const CHAR* const gameUri = uri;
  // If we have a local config, check for service overrides with fallback logic
  if (g_localConfig != NULL) {
    CHAR* originalUri = uri;

    // API Service (https://api.*)
    if (!strncmp(uri, "https://api.", 12)) {
      uri = GetServiceHostWithFallback("apiservice_host", uri);
      // Legacy compatibility: also try "api_host" (N133 S3: from config.yaml).
      // Present -> use it (JsonValueAsString returned the value); absent -> uri
      // stays the game default.
      if (uri == originalUri) {
        const char* apiHost = NevrCfgGetFlat("api_host");
        if (apiHost != NULL) uri = const_cast<CHAR*>(apiHost);
      }
    }
    // Config Service - detect config-related URLs
    else if (strstr(uri, "config") != NULL && strstr(uri, "https://") == uri) {
      uri = GetServiceHostWithFallback("configservice_host", uri);
    }
    // Transaction Service - detect transaction/IAP URLs
    else if ((strstr(uri, "transaction") != NULL || strstr(uri, "iap") != NULL) && strstr(uri, "https://") == uri) {
      uri = GetServiceHostWithFallback("transactionservice_host", uri);
    }
    // Matching Service - detect matchmaking URLs
    else if (strstr(uri, "match") != NULL && strstr(uri, "https://") == uri) {
      uri = GetServiceHostWithFallback("matchingservice_host", uri);
      if (uri == originalUri) {
        uri = AutoRelayThroughBridge("matchingservice_host", uri);
      }
    }
    // ServerDB Service - detect serverdb/registry URLs
    else if ((strstr(uri, "serverdb") != NULL || strstr(uri, "registry") != NULL) && strstr(uri, "https://") == uri) {
      uri = GetServiceHostWithFallback("serverdb_host", uri);
      if (uri == originalUri) {
        uri = AutoRelayThroughBridge("serverdb_host", uri);
      }
    }
    // Oculus Graph API (N133 S3: graph_host / graphservice_host from config.yaml).
    // Present -> use the value; absent -> uri stays the game default (old default=uri).
    else if (!strncmp(uri, "https://graph.oculus.com", 24)) {
      const char* graphHost = NevrCfgGetFlat("graph_host");
      if (graphHost != NULL) uri = const_cast<CHAR*>(graphHost);
      if (uri == originalUri) {
        const char* graphSvc = NevrCfgGetFlat("graphservice_host");
        if (graphSvc != NULL) uri = const_cast<CHAR*>(graphSvc);
      }
    }

    if (uri != originalUri) {
      const std::string diagnostic = nevr_log_diagnostics::FormatUrlPairDiagnostic(
          "[NEVR.PATCH] HTTP(S) connection redirected: ", originalUri ? originalUri : "", " → ", uri ? uri : "");
      Log(EchoVR::LogLevel::Info, "%s", diagnostic.c_str());
    }
  }

  // #408: with no apiservice_host / loginservice_host / api_host configured the game's own API host
  // (https://api.readyatdawn.com, a dead service) was left alone, so every REST call (the service status
  // request among them) went there. It goes to nevr_http_uri instead.
  {
    const char* const configured = uri;
    uri = const_cast<CHAR*>(nevr::lifecycle::DecideHttpConnectUri(
        s_serviceRedirectsArmed.load(std::memory_order_acquire), gameUri, configured,
        [] { return NevrCfgGetFlat("nevr_http_uri"); },
        [](const char* url, const char* httpTarget) { return NevrCfgRedirect(url, httpTarget, 0, 0); }));
    if (uri != configured) {
      const std::string diagnostic = nevr_log_diagnostics::FormatUrlPairDiagnostic(
          "[NEVR.PATCH] HTTP(S) connection redirected: ", gameUri, " → ", uri);
      Log(EchoVR::LogLevel::Info, "%s", diagnostic.c_str());
    }
  }

  // Self-check "status_redirect" (#408): count this connect by class. Atomics and a bounded host copy only: this
  // runs inside the game's connect function (no logging, no allocation, no lock).
  nevr_status_redirect_check::NoteConnect(gameUri, uri);

  // Call the original function
  return EchoVR::HttpConnect(unk, uri);
}

// ============================================================================
// JsonValueAsString Hook (intercepts config lookups to provide early overrides)
// ============================================================================

/// <summary>
/// Hook for JsonValueAsString. When the game's config doesn't have a key (returns the
/// hardcoded default), check our early-loaded _local/config.json for an override.
/// This is necessary because the game reads config values before LoadLocalConfig runs,
/// so hardcoded defaults (readyatdawn.com URLs, "rad15_live", etc.) always win.
/// </summary>
// Redirect readyatdawn.com service URLs to echovrce.com.
// The game has hardcoded defaults like "wss://login.readyatdawn.com/rad/rad15_live"
// for configservice_host, loginservice_host, etc. These servers are dead.
// We pick the redirect target based on the URL scheme:
//   wss:// URLs → nevr_socket_uri (WebSocket endpoint)
//   https:// URLs → nevr_http_uri (HTTP API endpoint)

// `serviceKey` is the key the override was read for (config.json's loginservice_host, ...): the bridge
// address it is rerouted to carries that service's request target, as the service redirect's does (#520).
static const char* ResolveLoginOverrideBridgeUrl(void* serviceKey, uint16_t bridgePort) {
  return NevrCfgAutoRelay(bridgePort, static_cast<const char*>(serviceKey));
}

VOID ArmServiceRedirects() { s_serviceRedirectsArmed.store(true, std::memory_order_release); }

static CHAR* RedirectServiceUrl(CHAR* keyName, CHAR* result) {
  // Issue #21: redirects do not depend on a config.json existing (both
  // targets come from config.yaml, N133 S3/S5b), so there is no
  // `g_earlyConfigPtr == NULL` guard. The armed flag does the job that guard
  // would otherwise do: g_earlyConfigPtr is only non-null from the start
  // of RunDeferredRuntimeBootstrap, so no redirect — and therefore no
  // NevrCfgGetFlat, which is the first access to the lazily loaded config.yaml
  // singleton — ran on the engine's JsonValueAsString calls before the
  // bootstrap. ArmServiceRedirects() is called at exactly that point, so a
  // config.json-less run arms at the same moment a config.json run always did.
  // N133 S3: the ws/wss redirect target (nevr_socket_uri) resolves from
  // config.yaml inside NevrCfgRedirect. N133 S5b: the https target
  // (nevr_http_uri) resolves from config.yaml too (auth.http_uri, the key
  // gameserver reads). No target configured -> NevrCfgRedirect returns null and
  // the engine's value passes through, so a run with neither file redirects
  // nothing. NevrCfgRedirect runs the scheme detection + bridge rewrite
  // (ws/wss any-host or https readyatdawn.com only; bridge-active ws ->
  // ws://127.0.0.1:<port>; https never hits the bridge).
  const char* chosen = nevr::lifecycle::DecideServiceRedirect(
      s_serviceRedirectsArmed.load(std::memory_order_acquire), keyName, result,
      [] { return NevrCfgGetFlat("nevr_http_uri"); },
      [keyName](const char* url, const char* httpTarget) {
        return NevrCfgRedirect(url, httpTarget, IsWebSocketBridgeActive() ? 1 : 0, GetWebSocketBridgePort(), keyName);
      });
  if (chosen == result) return result;

  const std::string diagnostic = nevr_log_diagnostics::FormatUrlPairDiagnostic(
      "[NEVR.PATCH] service redirect key=" + std::string(keyName) + " from=", result, " to=", chosen);
  Log(EchoVR::LogLevel::Info, "%s", diagnostic.c_str());
  return const_cast<CHAR*>(chosen);
}

CHAR* JsonValueAsStringHook(EchoVR::Json* root, CHAR* keyName, CHAR* defaultValue, BOOL reportFailure) {
  // Call the original first
  CHAR* result = EchoVR::JsonValueAsString(root, keyName, defaultValue, reportFailure);

  // Redirect any readyatdawn.com service URLs to echovrce.com
  result = RedirectServiceUrl(keyName, result);

  // Preserve the original pointer-based config gates: content equality is not
  // equivalent here because the game uses the exact default pointer as its
  // missing-key signal. JSON is read only after all three guards pass.
  CHAR* override = NULL;
  const BOOL mayReadOverride = g_earlyConfigPtr != NULL && keyName != NULL &&
                               root != g_earlyConfigPtr && result == defaultValue;
  if (mayReadOverride) override = EchoVR::JsonValueAsString(g_earlyConfigPtr, keyName, NULL, false);

  nevr::lifecycle::LoginRedirectOverrideInput overrideInput;
  overrideInput.result = result;
  overrideInput.defaultValue = defaultValue;
  overrideInput.overrideValue = override;
  overrideInput.keyName = keyName;
  overrideInput.earlyConfigPresent = g_earlyConfigPtr != NULL;
  overrideInput.rootIsEarlyConfig = root == g_earlyConfigPtr;
  overrideInput.redirectsArmed = s_serviceRedirectsArmed.load(std::memory_order_acquire);
  overrideInput.bridgeActive = IsWebSocketBridgeActive();
  overrideInput.bridgePort = GetWebSocketBridgePort();
  if (nevr::lifecycle::ShouldResolveLoginRedirectOverride(overrideInput)) {
    overrideInput.socketUri = NevrCfgGetFlat("nevr_socket_uri");
  }

  const nevr::lifecycle::LoginRedirectOverrideOutcome overrideOutcome =
      nevr::lifecycle::ApplyLoginRedirectOverride(overrideInput, ResolveLoginOverrideBridgeUrl, keyName);
  if (overrideOutcome.action == nevr::lifecycle::LoginRedirectOverrideAction::UseOverride) {
    if (overrideInput.redirectsArmed) {
      const std::string diagnostic = nevr_log_diagnostics::FormatUrlPairDiagnostic(
          "[NEVR.PATCH] config override key=" + std::string(keyName) + " from=", result ? result : "", " to=",
          overrideOutcome.value ? overrideOutcome.value : "");
      Log(EchoVR::LogLevel::Info, "%s", diagnostic.c_str());
    }
    return const_cast<CHAR*>(overrideOutcome.value);
  }

  // Issue #21: _local/config.json is optional, and publisher_lock may come from
  // NEVR config instead (read by the engine through THIS function: 10 of the 12
  // code references to the "publisher_lock" string at 0x1416D2F08 are followed
  // by a call to 0x1405FE290, incl. CNSLobby::RequestRegistration). When no
  // config supplied the key — same "result is still the default" test as the
  // override above — answer with NEVR's value, exactly as a config.json holding
  // it would have. A config.json that does hold the key keeps winning.
  if (keyName != NULL && result == defaultValue) {
    const CHAR* supplied = NevrGameNativeDefault(keyName);
    if (supplied != NULL) {
      static std::atomic<bool> s_logged{false};
      if (!s_logged.exchange(true)) {
        Log(EchoVR::LogLevel::Info,
            "[NEVR.PATCH] Game key [%s] not configured — supplying NEVR default '%s' (logged once)",
            keyName, supplied);
      }
      return const_cast<CHAR*>(supplied);
    }
  }

  return result;
}
