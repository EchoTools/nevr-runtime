package questwiring

import "testing"

// ADR 0048 decision 9: the mounted pins (SetMountedPins, through NoteMapsMounted) are set by both platforms' mount paths. A grant
// records the pin (NoteMapsGranted), and the mount observer, which is told owners ("map:<id>"), hands the session pin map ids.

func TestThePcGrantAndObserverFeedTheMountedPins(t *testing.T) {
	code := stripComments(read(t, "src/runtime/content/map_channel.cpp"))
	before(t, body(t, code, "void GrantMounted(State* st, const nevr_maps::MountReport& report) {"),
		"st->ledger.Grant(report);", "nevr_map_session_pin::NoteMapsGranted(report);")
	obs := body(t, code, "void OnMount(const nevr_resource_sets::MountReport& report) {")
	before(t, obs, "nevr_resource_sets::MapIdOfOwner(owner)", "nevr_map_session_pin::NoteMapsMounted(mounted_ids);")
}

func TestTheQuestGrantsAndObserverFeedTheMountedPins(t *testing.T) {
	code := stripComments(read(t, "src/quest/cdn/map_service.cpp"))
	obs := body(t, code, "void OnMount(const nevr_resource_sets::MountReport& report) {")
	before(t, obs, "nevr_resource_sets::MapIdOfOwner(owner)", "nevr_map_session_pin::NoteMapsMounted(mounted_ids);")
	granted := body(t, code, "nevr_maps::MountReport MountGranted(State* state,")
	before(t, granted, "NoteMapsGranted(mounted);", "return mounted;")
	start := body(t, code, "bool Start(nevr_cdn::Env* env,")
	before(t, start, "NoteMapsGranted(boot.report);", "map_sets::SetMountObserver(&OnMount);")
}

func TestTheSessionPinSetsTheMountedPinsFromTheMountedIds(t *testing.T) {
	code := stripComments(read(t, "src/core/map_session_pin.cpp"))
	b := body(t, code, "void NoteMapsMounted(const std::vector<std::string>& ids) {")
	before(t, b, "MountedPins()", "SetMountedPins(std::move(now));")
}
