#pragma once

// The closed vocabulary of the self-update (docs/adr/0024-pc-self-update.md, section 4.2, "Paths are confined"), in the
// narrow spelling every platform shares. The runtime composes every path under update\ and the nevr root from these
// names only; a name read from a file that is outside this vocabulary makes that file unusable. Pure: no I/O, no
// allocation beyond the caller's string, no Windows header.
//
// The names are narrow. The PC edge (src/runtime/host/update_names.h) re-exports them and holds the wide spellings the
// Win32 calls take, pinned to these by static_assert; this file does not know about wchar_t.
//
// The vocabulary is ADR 0024's, made strict where Windows path rules would otherwise reach outside the folder:
//   * a version is [0-9A-Za-z.+-]{1,64};
//   * a plugin name is [A-Za-z0-9._-]{1,64}, the file is plugins\<name>.dll;
//   * neither starts or ends with '.', so "." and ".." are never a name, and Windows cannot strip a trailing dot to
//     make two names one;
//   * neither is a Windows device name (CON, PRN, AUX, NUL, COM0-9, LPT0-9, CONIN$, CONOUT$) before its first dot,
//     in any case, because Windows opens the device for "plugins\CON.dll".
// The files a release carries are written in update\staged.json, update\swap.json and update\state.json as member
// paths, the spelling of the core's stage result (installer/src/stage.rs, staged_member): on PC "nevr-runtime.dll" or
// "plugins/<name>.dll"; on Quest "libnevr-runtime.so" alone.
//
// The Quest member, "libnevr-runtime.so", is a member of the vocabulary and is not a ParseMember member: ParseMember is
// the PC rule and refuses it, so a PC staged.json or swap.json naming the .so is refused. The member set is the
// platform's: ParseMemberOf takes the platform's runtime file (RuntimeMemberFor), and the check of a stage result
// (policy.h, ParseStageResult) and the start (engine_start.cpp) both read members through it.

#include <cstddef>
#include <string>
#include <string_view>

namespace nevr_update_names {

inline constexpr char kUpdateDir[] = "update";
inline constexpr char kLockFile[] = "lock";
inline constexpr char kStagedJson[] = "staged.json";
inline constexpr char kSwapJson[] = "swap.json";
inline constexpr char kPendingJson[] = "pending.json";
inline constexpr char kStateJson[] = "state.json";
inline constexpr char kCrashedFile[] = "crashed";
inline constexpr char kStagingDir[] = "staging";
inline constexpr char kPreviousDir[] = "previous";
inline constexpr char kFailedDir[] = "failed";
inline constexpr char kPluginsDir[] = "plugins";
inline constexpr char kRuntimeFile[] = "nevr-runtime.dll";
inline constexpr char kRuntimeMember[] = "nevr-runtime.dll";
inline constexpr char kQuestRuntimeMember[] = "libnevr-runtime.so";
/// The core's platform word for Quest (ADR 0024, section 3); the PC's is "pc".
inline constexpr char kQuestPlatform[] = "quest";
inline constexpr char kPluginPrefix[] = "plugins/";
inline constexpr char kPluginSuffix[] = ".dll";
inline constexpr std::size_t kMaxNameLength = 64;
/// Every JSON file the host reads from update\ is capped at this many bytes (ADR 0024, section 4.3).
inline constexpr std::size_t kMaxJsonBytes = 64 * 1024;
/// config.yaml of the nEVR root, read by the channel read and the -set-release-channel writer (fetch_start.cpp). It is not
/// a file of update\, so kMaxJsonBytes does not govern it: a real config can be larger than 64 KiB.
inline constexpr std::size_t kMaxConfigBytes = 1024 * 1024;
/// ... and at this many levels of nested arrays and objects. The files of update\ are at most 3 deep; a deeper one is
/// damage, and is never parsed into a tree (copying or writing one recurses once per level).
inline constexpr std::size_t kMaxJsonDepth = 16;

/// True for a Windows device name, in any case, compared on the part before the first '.'.
bool IsDeviceName(std::string_view name) noexcept;

/// [0-9A-Za-z.+-]{1,64}, no leading or trailing '.', not a device name.
bool IsVersionName(std::string_view version) noexcept;

/// [A-Za-z0-9._-]{1,64}, no leading or trailing '.', not a device name.
bool IsPluginName(std::string_view name) noexcept;

/// One file of a release: the runtime, or one plugin.
struct Member {
  bool runtime = false;
  std::string plugin;  ///< the plugin's name (no "plugins/", no ".dll"); empty for the runtime
};

/// "nevr-runtime.dll" or "plugins/<name>.dll" with a name IsPluginName accepts. False for anything else: another
/// separator, a backslash, a drive, "..", an absolute path, another extension, and the Quest member.
bool ParseMember(std::string_view path, Member* out) noexcept;

/// True only for "libnevr-runtime.so", the Quest runtime's member, compared exactly.
bool IsQuestRuntimeMember(std::string_view path) noexcept;

/// The member's path as the files spell it ("nevr-runtime.dll", "plugins/<name>.dll").
std::string MemberPath(const Member& member);

/// The runtime's file for the core's platform word: kQuestRuntimeMember for kQuestPlatform, kRuntimeMember for any other
/// (the PC, as StartContext::runtime_file defaults to it).
const char* RuntimeMemberFor(std::string_view platform) noexcept;

/// One member of a release whose runtime is `runtime_file` (nevr-runtime.dll or libnevr-runtime.so): the runtime is that name
/// alone; beside nevr-runtime.dll a plugin is a ParseMember plugin; a Quest release is the runtime alone, so beside
/// libnevr-runtime.so every other path is refused. The other platform's runtime name is refused on both.
bool ParseMemberOf(std::string_view runtime_file, std::string_view path, Member* out) noexcept;

/// The member's path relative to the root, with the runtime spelled `runtime_file`.
std::string MemberPathOf(std::string_view runtime_file, const Member& member);

}  // namespace nevr_update_names
