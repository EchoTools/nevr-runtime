// The reference kind (#2943). spec.go holds the type Spec, Check, CheckBase, Get and register; combat.go and release.go
// the pin and the entry names the kinds share.

package spec

const referenceKind = "reference"

// Reference is the reference kind: the base every kind above is repacked from. CheckBase holds the file to the pin
// (REFERENCE_APK, the final-1116 base). It is an input (Input): Check skips the stamp, shim, package and label rules
// for it, because the base carries no stamp, its shim is the store's loader, and it is not the APK the headset
// installs; the package and label are checked on the signed APK of each shipped kind (spec.go, Spec.Input). Its
// Package is set because register refuses a kind without one; Check does not read it. It must hold the manifest, the
// reference build's two entries (a store APK lacks them: incident I1), libvrapi.so, libr15.so and the loader the repack
// extracts; it must not hold what the repack stages (libnevr-runtime.so, which stage-runtime refuses in a base; the
// stamp; the renamed loader), nor the deleted plugin's library or a plugin manifest: a base holding any of them was
// repacked before.
var Reference = Spec{
	Kind:        referenceKind,
	BasePin:     combatBasePin,
	BaseSHA256:  combatBaseSHA256,
	SwitchList:  switchListSource,
	MustHold:    []string{entryManifest, referenceSwitchEntry, referenceAssetPatch, entryVrApi, entryLibR15, ShimEntry},
	MustNotHold: []string{entryRuntime, StampEntry, entryOrigLoader, entryDeletedPlugin, entryPluginManifest},
	Package:     shippedPackage,
	Input:       true,
}

func init() {
	register(Reference)
}
