// build_kind_rules.h — which of this build's two words each development-build decision reads (#2942).
//
// A PC build carries two words. The build kind is `nevr_build::kIsDev` (generated/nevr_build_info.h, the rule in
// cmake/nevr_build_info.cmake): dev for every build but a CI build of a release tag, the same word the Quest reads
// (src/quest/runtime/runtime_entry.cpp). The plugin-trust word is `NEVR-PLUGIN-TRUST dev|release`
// (nevr_plugin_pins::IsDevBuild, NEVR_ALLOW_UNSIGNED_PLUGINS): it names the build that may load unsigned code, and it is
// not the build kind (docs/adr/0040-every-build-names-its-variant.md, decision 1). The two differ in a plugin
// developer's build of a release version (trust dev, kind release) and in a local release-preset build (trust release,
// kind dev), so each decision names the word it reads here, once.
//
// Pure: no Win32, no I/O, no state. The wiring passes the real constants (runtime_load.cpp, update_process.cpp); the
// cases are in src/runtime/tests/test_host_runtime_load.cpp.

#pragma once

namespace nevr_build_kind {

/// This build's two words, each true for dev.
struct BuildWords {
  bool kind_dev = false;   ///< nevr_build::kIsDev: not a CI build of a release tag
  bool trust_dev = false;  ///< nevr_plugin_pins::IsDevBuild: `NEVR-PLUGIN-TRUST dev`, the build that loads unsigned code
};

/// The self-update policy's dev switch (nevr_update::Switches::dev_build): a developer's runtime is never replaced. The
/// build kind, as the Quest policy reads it.
constexpr bool UpdateDevSwitch(BuildWords words) noexcept { return words.kind_dev; }

/// Whether the host honours NEVR_ROOT in place of the nevr root (ResolveRuntimePathFrom's `dev_build`): a development
/// build's switch, so the build kind.
constexpr bool NevrRootOverrideAllowed(BuildWords words) noexcept { return words.kind_dev; }

/// Whether the host loads a nevr-runtime.dll the verifier did not accept (DecideVerify's `dev_build`): a trust decision,
/// so the plugin-trust word.
constexpr bool LoadsUnverifiedRuntime(BuildWords words) noexcept { return words.trust_dev; }

}  // namespace nevr_build_kind
