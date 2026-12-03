#include "runtime/patch/xpid_patch.h"

#include "runtime/hook/patching.h"
#include "core/logging.h"
#include "core/globals.h"
#include "runtime/hook/addresses.h"
#include "runtime/compat/evr_codec.h"
// N120. This runs from initialize.cpp BEFORE the built-in log filter is up, and
// its Log() output reached neither the console log nor the main log — so
// across every captured run the patch reported NOTHING, success or failure, and
// whether the game's provider strings were actually rewritten was unknowable.
// (`login injected xpid=DSC-...` does not prove it: ws_bridge builds that prefix
// itself, so it is green even when this patch never ran.) Tee the outcome.
#include "runtime/log/boot_log_tee.h"
#include "runtime/lifecycle/initialize.h"  // g_bootHookFailed

// Expected original bytes at each patch site (for validation).
static const BYTE kPsnShort[] = {0x50, 0x53, 0x4E, 0x00};  // "PSN\0"
static const BYTE kPsnDash[]  = {0x50, 0x53, 0x4E, 0x2D};  // "PSN-"
static const BYTE kQmarkDash[] = {0x3F, 0x3F, 0x3F, 0x2D};  // "???-"
static const BYTE kQmarkNull[] = {0x3F, 0x3F, 0x3F, 0x00};  // "???\0"

// Replacement bytes.
static const BYTE kDscShort[] = {0x44, 0x53, 0x43, 0x00};  // "DSC\0"
static const BYTE kDscDash[]  = {0x44, 0x53, 0x43, 0x2D};  // "DSC-"

static bool ValidateBytes(const CHAR* base, uintptr_t offset, const BYTE* expected, size_t len) {
  const BYTE* site = reinterpret_cast<const BYTE*>(base + offset);
  return memcmp(site, expected, len) == 0;
}

/// Report a mismatch with both expected and actual bytes — `ValidateBytes`
/// only returns a bool, so this re-derives `site` to show what was actually
/// found, not just what was expected. These are diagnostic detail feeding into
/// the single g_bootHookFailed decision below, which boot.cpp turns into the
/// terminal severity once the CLI says whether this is a server.
///
/// This runs from Initialize() under the DllMain loader lock, in the boot phase,
/// so it reports through the boot tee (stderr and the main log). The first
/// mismatch is also the cause boot.cpp names when a server refuses to start.
static void ReportByteMismatch(const CHAR* base, uintptr_t offset, const BYTE* expected, const char* what) {
  const BYTE* site = reinterpret_cast<const BYTE*>(base + offset);
  nevr_boot_log_tee::TeeFprintf(
      "[NEVR.XPID] warn; %s mismatch rva=0x%X expected=%02x%02x%02x%02x actual=%02x%02x%02x%02x\n",
      what, static_cast<unsigned>(offset),
      expected[0], expected[1], expected[2], expected[3],
      site[0], site[1], site[2], site[3]);
  char cause[sizeof(g_bootHookFailedCause)];
  snprintf(cause, sizeof(cause), "XPID %s mismatch rva=0x%X", what, static_cast<unsigned>(offset));
  NoteBootHookFailureCause(cause);
}

VOID PatchDscProvider() {
  using namespace nevr_patch_addresses;
  const CHAR* base = EchoVR::g_GameBaseAddress;

  // Validate all four sites before patching any.
  bool ok = true;
  if (!ValidateBytes(base, XPID_PLATFORM_SHORT_NAME, kPsnShort, sizeof(kPsnShort))) {
    ReportByteMismatch(base, XPID_PLATFORM_SHORT_NAME, kPsnShort, "short name");
    ok = false;
  }
  if (!ValidateBytes(base, XPID_PLATFORM_DASH_PREFIX, kPsnDash, sizeof(kPsnDash))) {
    ReportByteMismatch(base, XPID_PLATFORM_DASH_PREFIX, kPsnDash, "dash prefix");
    ok = false;
  }
  if (!ValidateBytes(base, XPID_PLATFORM_COMPACT_NAME, kPsnShort, sizeof(kPsnShort))) {
    ReportByteMismatch(base, XPID_PLATFORM_COMPACT_NAME, kPsnShort, "compact name");
    ok = false;
  }
  if (!ValidateBytes(base, XPID_PLATFORM_FALLBACK_PREFIX, kQmarkDash, sizeof(kQmarkDash))) {
    ReportByteMismatch(base, XPID_PLATFORM_FALLBACK_PREFIX, kQmarkDash, "fallback prefix");
    ok = false;
  }
  if (!ValidateBytes(base, XPID_PLATFORM_COMPACT_FALLBACK_NAME, kQmarkNull, sizeof(kQmarkNull))) {
    ReportByteMismatch(base, XPID_PLATFORM_COMPACT_FALLBACK_NAME, kQmarkNull, "compact fallback name");
    ok = false;
  }

  if (!ok) {
    // The failure is reported once, through the boot tee below, and g_bootHookFailed
    // carries the decision.
    nevr_boot_log_tee::TeeFprintf("[NEVR.XPID] warn; validation FAILED — provider strings stay PSN-/?\?\?-\n");
    // N120. These five sites are validated against literal bytes in the loaded
    // image, so a mismatch means the binary is not the build this runtime targets.
    // Every other address in addresses.h is then suspect too — continuing would
    // apply patches derived from a different build, and the first visible symptom
    // would be somewhere unrelated. Verified safe to make fatal: a real server run
    // reports "DSC provider patch applied at 5 sites", so this fires only on an
    // actual binary mismatch, never on a healthy boot.
    //
    // ServerFatal is not callable here: this runs from Initialize() before the CLI
    // is parsed, so g_isServer is still false and ServerFatal would only warn.
    // g_bootHookFailed is checked by boot.cpp once g_isServer is known, and a
    // server refuses to start with it set (a client reports ok=false and goes on).
    g_bootHookFailed = true;
    NoteBootHookFailureCause("XPID provider-string validation failed");
    nevr_boot_log_tee::TeeFprintf(
        "[NEVR.XPID] error; XPID provider-string validation failed — echovr.exe is not the build this runtime "
        "targets; every patched address is suspect; a server will refuse to start\n");
    return;
  }

  // Apply all five patches.
  static_assert(sizeof(kDscShort) == XPID_PLATFORM_SHORT_NAME_SIZE);
  static_assert(sizeof(kDscDash)  == XPID_PLATFORM_DASH_PREFIX_SIZE);
  static_assert(sizeof(kDscShort) == XPID_PLATFORM_COMPACT_NAME_SIZE);
  static_assert(sizeof(kDscDash)  == XPID_PLATFORM_FALLBACK_PREFIX_SIZE);
  static_assert(sizeof(kDscShort) == XPID_PLATFORM_COMPACT_FALLBACK_NAME_SIZE);

  // Each site is written only while it still holds the byte the validation above checked it against (#1774, ADR 0034).
  using nevr_patch_bytes::GameAddress;
  bool allPatched = true;
  allPatched &= PatchBytes(GameAddress(XPID_PLATFORM_SHORT_NAME), kPsnShort, kDscShort, "xpid short name") != FALSE;
  allPatched &= PatchBytes(GameAddress(XPID_PLATFORM_DASH_PREFIX), kPsnDash, kDscDash, "xpid dash prefix") != FALSE;
  allPatched &= PatchBytes(GameAddress(XPID_PLATFORM_COMPACT_NAME), kPsnShort, kDscShort, "xpid compact name") != FALSE;
  allPatched &= PatchBytes(GameAddress(XPID_PLATFORM_FALLBACK_PREFIX), kQmarkDash, kDscDash, "xpid fallback prefix") != FALSE;
  allPatched &= PatchBytes(GameAddress(XPID_PLATFORM_COMPACT_FALLBACK_NAME), kQmarkNull, kDscShort, "xpid compact fallback name") != FALSE;

  if (!allPatched) {
    // Same rule as the validation failure above: no ServerFatal before the CLI is
    // parsed. The identity strings are now a mix of PSN-/DSC-, so a server must not run.
    g_bootHookFailed = true;
    NoteBootHookFailureCause("XPID provider-string patch write failed");
    nevr_boot_log_tee::TeeFprintf(
        "[NEVR.XPID] error; provider-string patch FAILED — identity strings are inconsistent; "
        "a server will refuse to start\n");
    return;
  }

  nevr_boot_log_tee::TeeFprintf("[NEVR.XPID] info; DSC provider patch applied at 5 sites\n");
}

// ============================================================================
// GetProviderPrefix detour — one of two xpid choke-points (GetUserIDString, which
// has its own switch and 22 distinct callers, is not hooked; see addresses.h)
// ============================================================================

typedef void* (*GetProviderPrefixFn)(uint32_t* providerBits);
static GetProviderPrefixFn g_RealGetProviderPrefix = nullptr;

static void* GetProviderPrefixHook(uint32_t* providerBits) {
  // The nibble the bridge wrote at login (PatchCnsUserLoginState) picks the
  // string, as the game's own switch does: 7 (a No VR login) answers the
  // game's DMO entry, every other value answers the OVR-ORG pointer.  The
  // xpids built through this function — CreateUser, SaveLocalData,
  // LobbyFindSession, LobbyPlayerSessions, three Send() paths, and 7 more
  // callers — then carry the identity the login carried, without touching any
  // string table.  GetUserIDString (unhooked) reads the same nibble through
  // its own switch, so it agrees.
  const bool noVr = providerBits != nullptr && (*providerBits & 0xF) == nevr_evr_codec::kNoVrLoginPlatform;
  return EchoVR::g_GameBaseAddress + (noVr ? nevr_patch_addresses::PROVIDER_STRING_DMO
                                           : nevr_patch_addresses::PROVIDER_STRING_OVR_ORG);
}

VOID PatchProviderPrefixOvrOrg() {
  using namespace nevr_patch_addresses;
  void* target = EchoVR::g_GameBaseAddress + GET_PROVIDER_PREFIX;
  g_RealGetProviderPrefix = reinterpret_cast<GetProviderPrefixFn>(target);
  if (PatchDetour(&g_RealGetProviderPrefix, reinterpret_cast<PVOID>(GetProviderPrefixHook),
                  "GetProviderPrefix")) {
    nevr_boot_log_tee::TeeFprintf("[NEVR.XPID] info; GetProviderPrefix detour OK\n");
    return;
  }
  const char* const status = nevr_hooking::LastAttachError();
  // N120. Without this detour the 17 callers of GetProviderPrefix (CreateUser, SaveLocalData,
  // LobbyFindSession, LobbyPlayerSessions, the Send() paths) keep building xpids with the game's own
  // PSN- prefix while the bridge logs in as OVR-ORG, so a server that went on would register and
  // match under two identities. That is the same degraded identity a failed five-site byte patch
  // leaves, so it gets the same answer: g_bootHookFailed, which boot.cpp turns into a refusal to
  // start a server once the CLI says it is one (ServerFatal would only warn here), and a client
  // reports ok=false and goes on.
  g_bootHookFailed = true;
  char cause[sizeof(g_bootHookFailedCause)];
  snprintf(cause, sizeof(cause), "XPID GetProviderPrefix detour failed: %s", status);
  NoteBootHookFailureCause(cause);
  nevr_boot_log_tee::TeeFprintf(
      "[NEVR.XPID] warn; GetProviderPrefix detour FAILED target=%p status=%s — 17 callers still format PSN- xpids; "
      "a server will refuse to start\n",
      target, status);
}
