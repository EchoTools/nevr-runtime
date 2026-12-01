/*
 * platform_compat module — Schannel TLS modernization, CreateDirectory fixes,
 * and MSXML6 CoCreateInstance pass-through hook.
 *
 * Each module DLL has its own MinHook statics — calls nevr_hooking::Initialize()
 * before any hook installation.
 *
 * Hooks:
 *   - AcquireCredentialsHandleW (Schannel): enables TLS 1.2/1.3 with modern cipher suites
 *   - CreateDirectoryW / CreateDirectoryA: fixes _temp directory creation failures under Wine, and sends the game's
 *     _local and _temp to the nEVR root (game_folder_redirect, #575), installed early by InstallEarlyFileHooks
 *   - CoCreateInstance (ole32): logs the MSXML6 XMLHTTP CLSID and passes it through to the system object
 */

// The project's precompiled header comes first, as the module always had it: the file uses windows.h and winsock2.h
// through it. It is named here so that the file no longer depends on being force-included (#2903).
#include "core/pch.h"

#include <windows.h>

#define SECURITY_WIN32
#include <objbase.h>
#include <schannel.h>
#include <security.h>
#include <sspi.h>
#include <new>
#include <optional>
#include <string>

#include "extension/module_interface.h"
#include "core/hooking.h"
#include "abi/echovr_functions.h"
#include "core/logging.h"
#include "core/schannel_cred_guard.h"
#include "runtime/hook/patching.h"  // PatchDetour records each hook in HookGuard under its name
#include "modules/platform-compat/src/nt_path_log.h"  // #1845: the level of the relative \\?\ path line
#include "modules/platform-compat/src/game_folder_redirect.h"  // #575: _local and _temp live in the nEVR root
#include "modules/platform-compat/src/platform_compat.h"

// ---------------------------------------------------------------------------
// Schannel TLS hook
// ---------------------------------------------------------------------------

typedef SECURITY_STATUS(SEC_ENTRY* AcquireCredentialsHandleWFunc)(
    _In_opt_ LPWSTR pszPrincipal, _In_ LPWSTR pszPackage, _In_ unsigned long fCredentialUse,
    _In_opt_ void* pvLogonId, _In_opt_ void* pAuthData, _In_opt_ SEC_GET_KEY_FN pGetKeyFn,
    _In_opt_ void* pvGetKeyArgument, _Out_ PCredHandle phCredential, _Out_opt_ PTimeStamp ptsExpiry);

static AcquireCredentialsHandleWFunc OriginalAcquireCredentialsHandleW = NULL;

SECURITY_STATUS SEC_ENTRY AcquireCredentialsHandleWHook(
    _In_opt_ LPWSTR pszPrincipal, _In_ LPWSTR pszPackage,
    _In_ unsigned long fCredentialUse, _In_opt_ void* pvLogonId,
    _In_opt_ void* pAuthData, _In_opt_ SEC_GET_KEY_FN pGetKeyFn,
    _In_opt_ void* pvGetKeyArgument, _Out_ PCredHandle phCredential,
    _Out_opt_ PTimeStamp ptsExpiry) {

  SCHANNEL_CRED modernizedCred = {};
  void* forwardedAuthData = pAuthData;
  if (pszPackage != NULL && lstrcmpW(pszPackage, UNISP_NAME_W) == 0 &&
      (fCredentialUse & SECPKG_CRED_OUTBOUND) != 0) {
    if (nevr::IsLegacySchannelCred(pAuthData)) {
      modernizedCred = *static_cast<const SCHANNEL_CRED*>(pAuthData);
      modernizedCred.grbitEnabledProtocols = SP_PROT_TLS1_2_CLIENT | 0x00002000;
      modernizedCred.dwFlags |= SCH_CRED_NO_DEFAULT_CREDS;
      modernizedCred.dwFlags &= ~SCH_CRED_MANUAL_CRED_VALIDATION;
      modernizedCred.dwFlags |= SCH_USE_STRONG_CRYPTO;
      forwardedAuthData = &modernizedCred;
      Log(EchoVR::LogLevel::Debug,
          "[NEVR.PATCH] SSL/TLS modernized: Enabled TLS 1.2/1.3 with ECDSA/EdDSA/RSA support");
    } else if (pAuthData != NULL) {
      // A SCH_CREDENTIALS (dwVersion 5) is what libcurl's Schannel backend passes; it has a different
      // layout after dwVersion, so editing it as a SCHANNEL_CRED corrupts the credentials and the
      // handshake fails (curl_code=35 on native Windows). It already carries its own TLS settings.
      Log(EchoVR::LogLevel::Debug,
          "[NEVR.PATCH] Schannel credentials left as given: auth struct dwVersion=%lu is not a SCHANNEL_CRED",
          static_cast<unsigned long>(nevr::SchannelAuthVersion(pAuthData)));
    }
  }

  if (OriginalAcquireCredentialsHandleW != NULL) {
    return OriginalAcquireCredentialsHandleW(
        pszPrincipal, pszPackage, fCredentialUse, pvLogonId, forwardedAuthData,
        pGetKeyFn, pvGetKeyArgument, phCredential, ptsExpiry);
  }
  return SEC_E_UNSUPPORTED_FUNCTION;
}

// ---------------------------------------------------------------------------
// CreateDirectory hooks (Wine _temp fix)
// ---------------------------------------------------------------------------

typedef BOOL(WINAPI* CreateDirectoryWFunc)(LPCWSTR, LPSECURITY_ATTRIBUTES);
static CreateDirectoryWFunc OriginalCreateDirectoryW = nullptr;

static BOOL CreateTempDirectoryW(LPCWSTR lpPathName, LPSECURITY_ATTRIBUTES lpSecurityAttributes);

BOOL WINAPI CreateDirectoryWHook(LPCWSTR lpPathName, LPSECURITY_ATTRIBUTES lpSecurityAttributes) {
  const std::optional<std::wstring> redirected =
      nevr_platform_compat::game_folder_redirect::RedirectW("CreateDirectoryW", lpPathName);
  if (redirected) {
    return nevr_platform_compat::game_folder_redirect::CreateRedirectedDirectoryW(OriginalCreateDirectoryW, *redirected,
                                                                               lpSecurityAttributes);
  }
  if (lpPathName && wcsstr(lpPathName, L"_temp")) {
    // The Wine _temp fix builds strings; out of memory, the call goes to the system as the game made it, and the
    // exception never leaves this hook (the system's and the game's frames are above it).
    try {
      return CreateTempDirectoryW(lpPathName, lpSecurityAttributes);
    } catch (const std::bad_alloc&) {
      nevr_platform_compat::game_folder_redirect::NoteAllocMiss();
    }
  }
  return OriginalCreateDirectoryW(lpPathName, lpSecurityAttributes);
}

// The Wine _temp fix: a relative path behind \\?\ is made under the current directory, an existing folder is a
// success, and missing parents are made.
static BOOL CreateTempDirectoryW(LPCWSTR lpPathName, LPSECURITY_ATTRIBUTES lpSecurityAttributes) {
  {
    std::wstring fixedPath;
    const wchar_t* pathToUse = lpPathName;

    if (wcsncmp(lpPathName, L"\\\\?\\", 4) == 0 && lpPathName[4] != L'\\' && lpPathName[5] != L':') {
      WCHAR currentDir[MAX_PATH] = {};
      const DWORD length = GetCurrentDirectoryW(MAX_PATH, currentDir);
      if (length > 0 && length < MAX_PATH) {
        fixedPath = std::wstring(currentDir) + L"\\" + (lpPathName + 4);
        pathToUse = fixedPath.c_str();
        // The game passes a relative path behind the \\?\ prefix on native Windows too (#1845), so the
        // hook creates it under the current directory and says so at Debug on every platform.
        const EchoVR::LogLevel relativeLevel =
            nevr_platform_compat::RelativeNtPathLogLevel() == nevr_platform_compat::NtPathFixLevel::Debug
                ? EchoVR::LogLevel::Debug
                : EchoVR::LogLevel::Warning;
        Log(relativeLevel,
            "[NEVR.PATCH] game passed a relative path behind the \\\\?\\ prefix, created under the current directory: "
            "'%ls' -> '%ls'",
            lpPathName, pathToUse);
      } else {
        // The old fixed buffer truncated silently; falling through unfixed must not be silent either.
        Log(EchoVR::LogLevel::Warning,
            "[NEVR.PATCH] malformed NT path NOT fixed: current directory unavailable or longer than MAX_PATH "
            "(GetCurrentDirectoryW returned %lu, error %lu); passing '%ls' through unchanged",
            static_cast<unsigned long>(length),
            // length 0 is a failure with a real error; >= MAX_PATH is not an error, and GetLastError() would be
            // whatever an earlier call left behind.
            static_cast<unsigned long>(length == 0 ? GetLastError() : ERROR_INSUFFICIENT_BUFFER), lpPathName);
      }
    }

    BOOL result = OriginalCreateDirectoryW(pathToUse, lpSecurityAttributes);
    DWORD lastError = GetLastError();

    if (!result) {
      if (lastError == ERROR_ALREADY_EXISTS) {
        Log(EchoVR::LogLevel::Debug, "[NEVR.PATCH] Directory .%ls. already exists - returning success", pathToUse);
        SetLastError(ERROR_SUCCESS);
        return TRUE;
      } else if (lastError == ERROR_FILE_NOT_FOUND || lastError == ERROR_PATH_NOT_FOUND) {
        Log(EchoVR::LogLevel::Debug, "[NEVR.PATCH] Parent path missing for '%ls', creating recursively", pathToUse);
        std::wstring parentPath(pathToUse);
        const size_t lastSlash = parentPath.find_last_of(L'\\');
        if (lastSlash != std::wstring::npos && lastSlash != 0) {
          parentPath.resize(lastSlash);
          CreateDirectoryWHook(parentPath.c_str(), lpSecurityAttributes);
        }
        result = OriginalCreateDirectoryW(pathToUse, lpSecurityAttributes);
        if (result || GetLastError() == ERROR_ALREADY_EXISTS) {
          Log(EchoVR::LogLevel::Debug, "[NEVR.PATCH] Successfully created .%ls. after parent creation", pathToUse);
          SetLastError(ERROR_SUCCESS);
          return TRUE;
        }
      }
    } else {
      Log(EchoVR::LogLevel::Info, "[NEVR.PATCH] Successfully created directory '%ls'", pathToUse);
    }

    SetLastError(lastError);
    return result;
  }
}

typedef BOOL(WINAPI* CreateDirectoryAFunc)(LPCSTR, LPSECURITY_ATTRIBUTES);
static CreateDirectoryAFunc OriginalCreateDirectoryA = nullptr;

BOOL WINAPI CreateDirectoryAHook(LPCSTR lpPathName, LPSECURITY_ATTRIBUTES lpSecurityAttributes) {
  // #575: a folder under the game's _local or _temp goes to the nEVR root, quietly (CreateRedirectedDirectoryW).
  const std::optional<std::wstring> redirected =
      nevr_platform_compat::game_folder_redirect::RedirectA("CreateDirectoryA", lpPathName);
  if (redirected) {
    return nevr_platform_compat::game_folder_redirect::CreateRedirectedDirectoryW(OriginalCreateDirectoryW, *redirected,
                                                                               lpSecurityAttributes);
  }
  // Match CreateDirectoryWHook's scope (only _temp paths) instead of logging
  // every CreateDirectoryA call in the process for what's the same workaround.
  if (!lpPathName || !strstr(lpPathName, "_temp")) {
    return OriginalCreateDirectoryA(lpPathName, lpSecurityAttributes);
  }

  Log(EchoVR::LogLevel::Debug, "[NEVR.PATCH] CreateDirectoryA(_temp) called path=%s", lpPathName);

  BOOL result = OriginalCreateDirectoryA(lpPathName, lpSecurityAttributes);
  DWORD lastError = GetLastError();
  Log(EchoVR::LogLevel::Debug, "[NEVR.PATCH] CreateDirectoryA result=%s lastError=%lu",
      result ? "true" : "false", lastError);

  if (!result && lastError == ERROR_ALREADY_EXISTS) {
    Log(EchoVR::LogLevel::Info,
        "[NEVR.PATCH] CreateDirectoryA('%s') failed with ERROR_ALREADY_EXISTS - returning success", lpPathName);
    SetLastError(ERROR_SUCCESS);
    return TRUE;
  }

  SetLastError(lastError);
  return result;
}

// ---------------------------------------------------------------------------
// MSXML6 XMLHTTP CoCreateInstance hook (observation only; the request is never redirected)
// ---------------------------------------------------------------------------

static const CLSID CLSID_FreeThreadedXMLHTTP60 = {
    0x88d96a09, 0xf192, 0x11d4, {0xa6, 0x5f, 0x00, 0x40, 0x96, 0x32, 0x51, 0xe5}};

typedef HRESULT(WINAPI* CoCreateInstanceFunc)(REFCLSID, LPUNKNOWN, DWORD, REFIID, LPVOID*);
static CoCreateInstanceFunc OriginalCoCreateInstance = nullptr;

HRESULT WINAPI CoCreateInstanceHook(REFCLSID rclsid, LPUNKNOWN pUnkOuter, DWORD dwClsContext,
                                    REFIID riid, LPVOID* ppv) {
  HRESULT hr = OriginalCoCreateInstance(rclsid, pUnkOuter, dwClsContext, riid, ppv);
  if (IsEqualCLSID(rclsid, CLSID_FreeThreadedXMLHTTP60)) {
    // The game drives this object through IXMLHTTPRequest2/3 (slot 3 Open, slot 4 Send); the
    // IWinHttpRequest-shaped stub wrote through arguments the game never passed (#133). The
    // system's object has the right layout, so the request goes to it.
    // A failed creation is not a pass-through that worked: Warning, not Info.
    Log(SUCCEEDED(hr) ? EchoVR::LogLevel::Info : EchoVR::LogLevel::Warning,
        "[NEVR.PATCH] MSXML6 XMLHTTP CLSID passed through to the system object hr=0x%08lX",
        static_cast<unsigned long>(hr));
  }
  return hr;
}

// ---------------------------------------------------------------------------
// Hook installation helpers
// ---------------------------------------------------------------------------

// The address of each export a hook replaces: AcquireCredentialsHandleW in Secur32.dll, CreateDirectoryW and
// CreateDirectoryA in kernelbase.dll (kernel32.dll without it, game_folder_redirect::FileApiModule), CoCreateInstance in ole32.dll. PatchDetour leaves the trampoline in the pointer, so
// the address is kept here for platform_compat_Shutdown, which forgets each HookGuard record before MH_Uninitialize
// restores the bytes; a restored hook would otherwise read as an overwrite.
static void* g_tlsHookTarget = nullptr;
static void* g_createDirWHookTarget = nullptr;
static void* g_createDirAHookTarget = nullptr;
static void* g_coCreateHookTarget = nullptr;

// Forgets one hook's HookGuard record and clears its address. A hook that never installed has no address: skipped.
static void RetireHookRecord(void*& target) {
  if (target == nullptr) return;
  nevr_hook_guard::Retire(target);
  target = nullptr;
}

static bool InstallTLSHook() {
  HMODULE hSecur32 = GetModuleHandleA("Secur32.dll");
  if (hSecur32 == NULL) {
    hSecur32 = LoadLibraryA("Secur32.dll");
  }
  if (hSecur32 != NULL) {
    OriginalAcquireCredentialsHandleW =
        (AcquireCredentialsHandleWFunc)GetProcAddress(hSecur32, "AcquireCredentialsHandleW");
    if (OriginalAcquireCredentialsHandleW != NULL) {
      void* const target = reinterpret_cast<void*>(OriginalAcquireCredentialsHandleW);
      if (!PatchDetour(&OriginalAcquireCredentialsHandleW, reinterpret_cast<PVOID>(AcquireCredentialsHandleWHook),
                       "AcquireCredentialsHandleW")) {
        Log(EchoVR::LogLevel::Error, "[NEVR.PATCH] failed to install AcquireCredentialsHandleW hook: %s",
            nevr_hooking::LastAttachError());
        return false;
      }
      g_tlsHookTarget = target;
      Log(EchoVR::LogLevel::Debug, "[NEVR.PATCH] SSL/TLS modernization hook installed (Schannel)");
      return true;
    }
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.PATCH] failed to find AcquireCredentialsHandleW export in Secur32.dll (error=%lu)", GetLastError());
  } else {
    Log(EchoVR::LogLevel::Warning, "[NEVR.PATCH] failed to load Secur32.dll for SSL/TLS hook (error=%lu)",
        GetLastError());
  }
  return false;
}

static bool InstallCreateDirectoryHooks() {
  // #575: the same module as the game folder redirect's hooks (kernelbase.dll, where kernel32's exports forward), so a
  // caller that imports the API sets is fixed and redirected too.
  const char* moduleName = "";
  HMODULE hKernel32 = nevr_platform_compat::game_folder_redirect::FileApiModule(&moduleName);
  if (hKernel32 == NULL) return false;
  Log(EchoVR::LogLevel::Debug, "[NEVR.PATCH] CreateDirectory hooks target module=%s", moduleName);

  bool ok = true;
  OriginalCreateDirectoryW = (CreateDirectoryWFunc)GetProcAddress(hKernel32, "CreateDirectoryW");
  if (OriginalCreateDirectoryW != NULL) {
    void* const target = reinterpret_cast<void*>(OriginalCreateDirectoryW);
    if (!PatchDetour(&OriginalCreateDirectoryW, reinterpret_cast<PVOID>(CreateDirectoryWHook), "CreateDirectoryW")) {
      Log(EchoVR::LogLevel::Error, "[NEVR.PATCH] failed to install CreateDirectoryW hook: %s",
          nevr_hooking::LastAttachError());
      ok = false;
    } else {
      g_createDirWHookTarget = target;
      Log(EchoVR::LogLevel::Debug, "[NEVR.PATCH] CreateDirectoryW hook installed");
    }
  }

  OriginalCreateDirectoryA = (CreateDirectoryAFunc)GetProcAddress(hKernel32, "CreateDirectoryA");
  if (OriginalCreateDirectoryA != NULL) {
    void* const target = reinterpret_cast<void*>(OriginalCreateDirectoryA);
    if (!PatchDetour(&OriginalCreateDirectoryA, reinterpret_cast<PVOID>(CreateDirectoryAHook), "CreateDirectoryA")) {
      Log(EchoVR::LogLevel::Error, "[NEVR.PATCH] failed to install CreateDirectoryA hook: %s",
          nevr_hooking::LastAttachError());
      ok = false;
    } else {
      g_createDirAHookTarget = target;
      Log(EchoVR::LogLevel::Debug, "[NEVR.PATCH] CreateDirectoryA hook installed");
    }
  }
  return ok;
}

// The CreateDirectory hooks and the game folder redirect, once per process. boot.cpp calls this before the game's
// original PreprocessCommandLine, ahead of the game's first _local or _temp access (#575); platform_compat_Init reads the
// result.
static bool g_createDirOk = false;

bool nevr_platform_compat::InstallEarlyFileHooks() {
  static bool s_done = false;
  if (s_done) return g_createDirOk;
  s_done = true;
  g_createDirOk = InstallCreateDirectoryHooks();
  nevr_platform_compat::game_folder_redirect::Install();
  return g_createDirOk;
}

static bool InstallMsxml6PassThroughHook() {
  HMODULE hOle32 = GetModuleHandleA("ole32.dll");
  if (hOle32 == NULL) {
    hOle32 = LoadLibraryA("ole32.dll");
  }
  if (hOle32 != NULL) {
    OriginalCoCreateInstance = (CoCreateInstanceFunc)GetProcAddress(hOle32, "CoCreateInstance");
    if (OriginalCoCreateInstance != NULL) {
      void* const target = reinterpret_cast<void*>(OriginalCoCreateInstance);
      if (!PatchDetour(&OriginalCoCreateInstance, reinterpret_cast<PVOID>(CoCreateInstanceHook), "CoCreateInstance")) {
        Log(EchoVR::LogLevel::Warning,
            "[NEVR.PATCH] failed to install CoCreateInstance hook: %s — the MSXML6 pass-through line will not be "
            "logged; the game still uses the system's XMLHTTP object",
            nevr_hooking::LastAttachError());
        return false;
      }
      g_coCreateHookTarget = target;
      Log(EchoVR::LogLevel::Debug, "[NEVR.PATCH] MSXML6 pass-through hook installed (CoCreateInstance)");
      return true;
    }
    Log(EchoVR::LogLevel::Warning, "[NEVR.PATCH] failed to find CoCreateInstance export in ole32.dll (error=%lu)",
        GetLastError());
  } else {
    Log(EchoVR::LogLevel::Warning, "[NEVR.PATCH] failed to load ole32.dll for the MSXML6 hook (error=%lu)",
        GetLastError());
  }
  return false;
}

// ---------------------------------------------------------------------------
// Module interface
// ---------------------------------------------------------------------------

// N133 S5: report the module API version so the loader can refuse a module built
// against a newer host ABI. platform_compat reads no config keys, so the config_get
// addition is transparent to it — but it must still recompile against the new
// NevrModuleContext and report the current version.
NEVR_MODULE_API uint32_t platform_compat_ApiVersion(void) {
  return NEVR_MODULE_API_VERSION;
}

NEVR_MODULE_API int platform_compat_Init(const NevrModuleContext* ctx) {
  EchoVR::g_GameBaseAddress = (CHAR*)ctx->base_addr;
  // The host resolved and detoured these pointers before loading static modules.
  // Re-running InitializeFunctionPointers here replaces every MinHook trampoline
  // with its patched target; a hook calling its "original" then re-enters itself.

  const bool isServer = (ctx->flags & NEVR_MODULE_HOST_IS_SERVER) != 0;

  nevr_hooking::Initialize();

  /* All three return bool and the returns were DISCARDED, while success logged
   * nothing and only failure logged. So this function printed "initialized"
   * identically whether three hooks installed or zero did — which is precisely
   * how a silently-failing hook looks like a working one.
   *
   * Report each outcome by name, plus an aggregate, in the shape N17 defined for
   * hook installs. */
  const bool tlsOk = InstallTLSHook();
  const bool dirOk = nevr_platform_compat::InstallEarlyFileHooks();  // already done before PreprocessCommandLine
  const bool httpOk = InstallMsxml6PassThroughHook();
  const int okCount = (tlsOk ? 1 : 0) + (dirOk ? 1 : 0) + (httpOk ? 1 : 0);

  Log(okCount == 3 ? EchoVR::LogLevel::Info : EchoVR::LogLevel::Warning,
      "[NEVR.MODULE] platform_compat initialized: %d/3 hooks installed "
      "(tls=%s createdir=%s msxml6=%s)",
      okCount, tlsOk ? "ok" : "FAILED", dirOk ? "ok" : "FAILED",
      httpOk ? "ok" : "FAILED");

  /* The CoCreateInstance hook only logs the MSXML6 XMLHTTP CLSID and passes it to the system
   * object (#133); the game's HTTP works with or without it, so its absence costs one log line
   * and never NoNetwork. A missing TLS hook is the one that degrades the network stack. */
  if (!httpOk) {
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.MODULE] MSXML6 pass-through hook NOT installed — requests still reach the system "
        "XMLHTTP object, but the pass-through line will not be logged");
  }

  /* N120. This returned 0 — success — no matter how many hooks failed, including
   * the TLS hook. So a server whose TLS hook never installed reported "module loaded" and ran
   * on to fail later somewhere unrelated, which is the worst of both: broken, and misattributed.
   *
   * On a dedicated server there is nobody watching a console, so report the
   * failure and let module_loader's existing FatalError kill the process at the
   * point of the actual defect.
   *
   * Mandatory = tls. NOT createdir: that hook fixes a malformed NT path
   * Wine produces (the `_temp` bug) and has no counterpart on native Windows, so
   * requiring it would refuse to boot on the platform where it is meaningless.
   * NOT the CoCreateInstance hook: it only logs (see above).
   *
   * Server-gated deliberately. module_loader treats a non-zero init as fatal in
   * BOTH modes, so returning non-zero unconditionally would newly hard-fail a
   * client that otherwise limps along with a degraded network stack — the opposite of the
   * rule, which is that a server dies and a client warns. */
  if (isServer && !tlsOk) {
    Log(EchoVR::LogLevel::Error,
        "[NEVR.MODULE] platform_compat FAILED on a server (tls=FAILED) — "
        "reporting init failure; a server must not run with a degraded network "
        "stack");
    return 1;
  }
  return 0;
}

NEVR_MODULE_API void platform_compat_Shutdown(void) {
  // Records first: MH_Uninitialize restores the game's bytes, and a record still in place would report that restore.
  RetireHookRecord(g_tlsHookTarget);
  RetireHookRecord(g_createDirWHookTarget);
  RetireHookRecord(g_createDirAHookTarget);
  RetireHookRecord(g_coCreateHookTarget);
  nevr_platform_compat::game_folder_redirect::RetireHooks();
  nevr_hooking::Shutdown();
}
