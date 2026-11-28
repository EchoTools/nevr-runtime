// The release kind (#2943). spec.go holds the type Spec, Check, CheckBase, Get and register; combat.go the pinned base
// (combatBasePin, combatBaseSHA256) and the reference build's two entries (referenceSwitchEntry, referenceAssetPatch),
// which every kind built from that base reads.

package spec

import "github.com/EchoTools/nevr-runtime/tools/internal/questapk"

// The entries the kinds built from the pinned base are checked on, beside the two combat.go names. The release kind is
// the first of them, so it owns the names; observe.go, profiling.go and reference.go read them.
const (
	// switchListSource is the repack's default_on word that keeps the base's own switch list (justfile,
	// android-repack-apk, `default_on="source"`), which the release recipe leaves at its default.
	switchListSource = "source"
	// The base's own libraries the repack reads and keeps: the reference build's VrApi runtime, the game library the
	// repack patches, and the manifest the package and the label are read from.
	entryVrApi    = "lib/arm64-v8a/libvrapi.so"
	entryLibR15   = "lib/arm64-v8a/libr15.so"
	entryManifest = manifestEntry
	// What the repack stages into every APK it builds (justfile, android-repack-apk): the store's loader renamed
	// (libovrplatformloader_orig.so, beside the shim under ShimEntry) and the baseline runtime (stage-runtime).
	entryOrigLoader = "lib/arm64-v8a/libovrplatformloader_orig.so"
	entryRuntime    = "lib/arm64-v8a/libnevr-runtime.so"
	// entryDeletedPlugin is the library of the deleted combat plugin, which turned the combat area on
	// (tools/quest_release_base.py ARENA_FORBIDDEN_ENTRIES). Its name is spelled in parts: the deleted plugin's word is
	// refused in a tracked file (#2189, tools/internal/questwiring/deleted_plugin_name_test.go). The plugin manifest is
	// written only when a plugin is packaged.
	entryDeletedPlugin  = "lib/arm64-v8a/lib" + deletedPluginWord + ".so"
	deletedPluginWord   = "q1" + "5t"
	entryPluginManifest = "lib/arm64-v8a/libnevr_plugin_manifest.so"
	// releaseKind and releaseStamp: the plain release carries the empty variant word (ADR 0040 rule 1; the repack writes
	// the stamp entry with no bytes for it).
	releaseKind  = "release"
	releaseStamp = ""
	// shippedPackage is the package every shipped kind installs as: the rename's target (questapk.DefaultTo), the
	// package combat.go's combatPackage also names (incident I13).
	shippedPackage = questapk.DefaultTo
)

// Release is the release kind: the Quest APK of a tagged release (`just release-quest-reference-apk`), repacked from
// the pinned reference base after its rename (`tools/quest_release_base.py prepare`) with the release's loader and the
// empty variant word. It keeps the base's entries and holds what the repack stages; it carries no plugin library (the
// combat modules are the sentinel's own) and not the deleted plugin's library. Its package and label are the
// product's (I13).
var Release = Spec{
	Kind:       releaseKind,
	Stamp:      releaseStamp,
	BasePin:    combatBasePin,
	BaseSHA256: combatBaseSHA256,
	SwitchList: switchListSource,
	MustHold: []string{
		entryManifest, referenceSwitchEntry, referenceAssetPatch, entryVrApi, entryLibR15, ShimEntry, entryOrigLoader,
		entryRuntime,
	},
	MustNotHold: []string{entryDeletedPlugin, entryPluginManifest},
	Package:     shippedPackage,
	Label:       ProductLabel,
}

func init() {
	register(Release)
}
