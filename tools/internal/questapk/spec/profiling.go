// The profiling kind (#2943). spec.go holds the type Spec, Check, CheckBase, Get and register; release.go the pin and
// the entry names the kinds share.

package spec

import "github.com/EchoTools/nevr-runtime/tools/internal/questrepack"

const (
	profilingKind = "profiling"
	// profilingWord is the variant word that runs the folded combat modules (docs/adr/0046 rule 5; the word
	// release-quest-combat-apk stamps), so the profile measures the combat area it is taken of.
	profilingWord = "combat"
)

// Profiling is the profiling kind: the APK the combat area is profiled with, repacked from the pinned reference base
// after its rename and stamped `combat` (incident I10: a profiling build with the empty word installed no combat
// module). A combat stamp runs the combat area, so it holds the redirect libraries the combat area registers, the
// combat kind's list (incidents I3 and I11: a combat stamp without them). It holds what every repacked kind holds, and
// not the deleted plugin's library or a plugin manifest (the combat modules are the sentinel's own, src/quest/combat/).
// Its package and label are the product's (I13).
var Profiling = Spec{
	Kind:       profilingKind,
	Stamp:      profilingWord,
	BasePin:    combatBasePin,
	BaseSHA256: combatBaseSHA256,
	Libs:       questrepack.CombatRedirectLibraries(),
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
	register(Profiling)
}
