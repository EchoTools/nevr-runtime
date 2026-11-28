// The combat kind (#2943). spec.go holds the type Spec, Check, CheckBase, Get and register.

package spec

import (
	"github.com/EchoTools/nevr-runtime/tools/internal/questapk"
	"github.com/EchoTools/nevr-runtime/tools/internal/questrepack"
)

// The combat kind's facts, each read from the source that already records it.
const (
	// combatKind and combatStamp: the kind's name and the variant word its libnevr_build_variant.so holds (ADR 0040, ADR 0047
	// decision 2; questrepack's variantWords).
	combatKind  = "combat"
	combatStamp = "combat"
	// combatBasePin is the name the pinned combat base goes by; its sha256 is combatBaseSHA256.
	combatBasePin = "REFERENCE_APK"
	// combatBaseSHA256 is the final-1116 combat base, tools/quest_release_base.py REFERENCE_APK_SHA256 (the base
	// release-quest-reference-apk refuses any other for). TestCombatBaseIsThePythonPin holds the two equal.
	combatBaseSHA256 = "6e37968da6c170231a05f19714fe19606715c375d7cce4a28680011187e4516c"
	// combatSwitchList is the repository's switch list. By default the repack keeps the base's own
	// assets/afk_default_on.txt (justfile, android-repack-apk: `default_on="source"`, quest-default-on stage
	// --keep-source); it writes this list over the base's only when the list is passed (`default_on=repository`,
	// quest-default-on stage --list tools/quest-afk-default-on.txt).
	combatSwitchList = "tools/quest-afk-default-on.txt"
	// combatPackage is the package the headset installs the combat build under, com.readyatdawn.r15: the reference
	// base's package after the reference-base rename (questapk.DefaultTo, the rename's target). Incident I13: a combat APK
	// built from the pinned base without the rename carried com.readyatdawn.afk (questapk.DefaultFrom) and the headset
	// refused it with INSTALL_FAILED_UPDATE_INCOMPATIBLE.
	combatPackage = questapk.DefaultTo
	// The entries the reference build carries and the store APK lacks: tools/quest_release_base.py REFERENCE_ENTRIES.
	// TestCombatMustHoldIsThePythonReferenceEntries holds them equal.
	referenceSwitchEntry = "assets/afk_default_on.txt"
	referenceAssetPatch  = "lib/arm64-v8a/libassetpatch.so"
	// The store APK's own signature: the two names r15_goldmaster_store-4987566.apk holds that the reference build does not
	// (the only store-only names besides META-INF/MANIFEST.MF, measured against two reference-family builds). An APK that
	// still holds them is the store APK, not re-signed.
	storeSignatureRSA = "META-INF/ALIAS_NA.RSA"
	storeSignatureSF  = "META-INF/ALIAS_NA.SF"
)

// Combat is the combat kind: the pinned reference base, stamped `combat`, with the reference build's combat entries and the
// nine redirect libraries the combat area registers (all nine or none, RegisterIn in src/quest/plugin/script_redirect.cpp; a
// combat stamp with none of them is incidents I3 and I11), and none of the store APK's signature (a store base is incident I1).
var Combat = Spec{
	Kind:        combatKind,
	Stamp:       combatStamp,
	BasePin:     combatBasePin,
	BaseSHA256:  combatBaseSHA256,
	Libs:        questrepack.CombatRedirectLibraries(),
	SwitchList:  combatSwitchList,
	MustHold:    []string{referenceSwitchEntry, referenceAssetPatch},
	MustNotHold: []string{storeSignatureRSA, storeSignatureSF},
	Package:     combatPackage,
	Label:       ProductLabel,
}

func init() {
	register(Combat)
}
