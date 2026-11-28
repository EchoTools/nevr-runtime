#pragma once

#include "abi/echovr_functions.h"

#ifndef NEVR_PROJECT_VERSION          // Set by CMake during the build process
#define NEVR_PROJECT_VERSION "1.0.0"  // Fallback default version
#endif

#ifndef NEVR_PROJECT_VERSION_MAJOR    // Set by CMake during the build process
#define NEVR_PROJECT_VERSION_MAJOR 1  // Fallback default major version
#endif
#ifndef NEVR_PROJECT_VERSION_MINOR    // Set by CMake during the build process
#define NEVR_PROJECT_VERSION_MINOR 0  // Fallback default minor version
#endif
#ifndef NEVR_PROJECT_VERSION_PATCH    // Set by CMake during the build process
#define NEVR_PROJECT_VERSION_PATCH 0  // Fallback default patch version
#endif

#ifndef NEVR_GIT_COMMIT_HASH            // Set by CMake during the build process
#define NEVR_GIT_COMMIT_HASH "unknown"  // Fallback default commit hash
#endif

extern BOOL g_noConsole;
extern BOOL g_isHeadless;
extern BOOL g_exitOnError;
extern UINT32 g_headlessTickRateHz;
extern BOOL g_telemetryEnabled;
extern UINT32 g_telemetryRateHz;
extern BOOL g_telemetryDiag;
extern BOOL g_timestampLogs;
extern BOOL g_noOvr;
extern BOOL g_upnpEnabled;
extern BOOL g_noUpdate;  // -no-update: no update check in this run (ADR 0024)
extern UINT16 g_upnpPort;
/// -server-port <n>: the dedicated server's broadcaster port from the command line (0 = not given or refused). boot.cpp sets it.
extern UINT16 g_serverPortArg;
/// network.server_port from config.yaml: the same port from the config (0 = not set or refused). config.cpp sets it on a server.
extern UINT16 g_serverPortCfg;
extern CHAR g_internalIpOverride[46];
extern CHAR g_externalIpOverride[46];
// The login session GUID lives in core/login_session.h (nevr_login_session::Get / Set).

/// Arena rule overrides (0.0 = use game default). Set by config.json keys.
extern FLOAT g_arenaRoundTime;
extern FLOAT g_arenaCelebrationTime;
extern FLOAT g_arenaMercyScore;
