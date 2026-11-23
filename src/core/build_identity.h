#pragma once

#include <cstdint>
#include <string>

/// Build identity — compile-time constants, never measured.
///
/// This exists because the login payload carried no NEVR version information.
/// The server registration sends the build's one version ("v" + project_version,
/// FormatRegistrationVersion in runtime/server/registration_envelope.cpp); the client
/// login sent nothing. A version number a peer cannot verify is a
/// courtesy, not an identity — if two different binaries can present the same
/// string, the string is not an identity and must not be treated as one (N112).
///
/// Every field here comes from a CMake compile definition set at build time.
/// Nothing is measured at runtime; nothing is guessed.
namespace nevr_build_identity {

struct Info {
  /// Semver from git tags, e.g. "1.2.3". Set by CMake from
  /// set_project_version_from_git.cmake.
  std::string project_version;

  /// Short commit hash, e.g. "abc1234". Set by CMake from git rev-parse.
  std::string git_commit;

  /// git describe --tags --always --dirty, e.g. "v1.2.3-5-gabc1234-dirty".
  /// This is the single highest-value identity string — a tagged release
  /// reports "v1.2.3", a build from a dirty tree reports "-dirty". Sent in the
  /// client login. The server registration does not send it: its version field is
  /// the build's one semver version (nevr_game_server::FormatRegistrationVersion).
  std::string git_describe;

  /// CMake build type: Debug, Release, RelWithDebInfo, MinSizeRel.
  std::string build_type;

  /// True when git describe reported -dirty (uncommitted changes at build
  /// time). Derived from git_describe, not a separate CMake variable.
  bool is_dirty = false;
};

/// Compile-time constants, cached on first call. These values are baked into
/// the binary and never change during the process lifetime.
const Info& Get();

/// The ONE identity literal embedded in the binary, bound to the version and the full commit:
///   NEVR-BUILD <version> <commit40>
/// e.g. "NEVR-BUILD 5.0.0 3a35e0b945456dba8a9b56e8110df330178e7259". <version> is exactly
/// NEVR_PROJECT_VERSION (the tag's X.Y.Z for a CI build on that tag, <next>-dev.N+sha otherwise),
/// <commit40> the build's full commit. In the file it is bounded by NUL bytes on both sides, so a
/// reader (the release signer, tools/package_release.py) finds it with
///   (?<=\x00)NEVR-BUILD ([0-9A-Za-z.+-]+) ([0-9a-f]{40})(?=\x00)
/// and a binary contains exactly one. Returned without the leading NUL.
const char* IdentityLiteral();

/// The text a player sees for this build, e.g. "nEVR 5.0.0" for a tag build and
/// "nEVR 5.0.1-dev.3+abc1234..." for a dev build: the project version string as CMake set it, unshortened,
/// so a screenshot names the exact build. Derived from Get(); nothing is measured.
std::string MenuVersionLabel();

/// How this runtime's own Authenticode signature checks out (#842): "signed-release", "self-built" or "dev", set once at
/// boot by the runtime's self-check (src/runtime/ext/self_provenance.h). "unchecked" until that has run. This is the one
/// field here that is measured at runtime, not compiled in. It is written once at boot. The server registration does not
/// send it: its version field is the build's one semver version (nevr_game_server::FormatRegistrationVersion).
const char* Provenance();
void SetProvenance(const char* word);

}  // namespace nevr_build_identity
