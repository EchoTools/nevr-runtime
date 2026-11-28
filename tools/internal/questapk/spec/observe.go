// The observe kind (#2943). spec.go holds the type Spec, Check, CheckBase, Get and register; release.go the pin and the
// entry names the kinds share.

package spec

const (
	observeKind = "observe"
	// observeWord is the variant word of the observe build (questrepack variantWords): the logging-and-observability
	// build, which runs no combat (the folded combat modules run only for the combat words, docs/adr/0046 rule 5). The
	// shim of an observe build carries the observe mark; Check holds the word and the mark together (observeStamp).
	observeWord = observeStamp
)

// Observe is the observe kind: the APK the observer runs in, repacked from the pinned reference base after its rename,
// stamped `observe`, with a sentinel built with the observe mark (`just build-android-observe`). It holds what every
// repacked kind holds, and not the deleted plugin's library or a plugin manifest (the observe command in AGENTS.md
// passes no plugin). Its package and label are the product's (I13).
var Observe = Spec{
	Kind:       observeKind,
	Stamp:      observeWord,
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
	register(Observe)
}
