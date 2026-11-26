// The observe build's mark (#2875, docs/adr/0037; the variant word and its gate are docs/adr/0040 rule 1 and docs/adr/0046 rule 5).
//
// This file holds the bytes the repack looks for, the one thing a build with NEVR_QUEST_OBSERVE=ON adds here. The
// sentinel's read-only data then holds `\0nevr_observe_build\0`; a build without the option holds none. The repack's check
// (tools/internal/questrepack/checks.go, observeMarkerProblems) refuses an `observe` APK whose sentinel lacks the mark, and any
// other word, the empty one included, on a sentinel that holds it, so an observe build never reaches a plain, release or
// other-variant APK. The mark is NUL-bounded, so the search matches this text and nothing it is a part of.
//
// Compiled in only by src/quest/sentinel/CMakeLists.txt, under NEVR_QUEST_OBSERVE (src/quest/CMakeLists.txt; OFF by default).
// Nothing in the sentinel names the array, so it carries `used` and `retain` the way sentinel/callback_thunk.h's hook records do
// (NEVR_HOOK_RECORD_ATTRS): `retain` keeps it through the linker's --gc-sections, `used` through the compiler's own dead-data pass.
// A mark the linker dropped makes the repack refuse every observe build (it finds no mark), never ship one without it.
#if defined(__clang__)
#define NEVR_OBSERVE_MARK_ATTRS __attribute__((used, retain))
#else
#define NEVR_OBSERVE_MARK_ATTRS __attribute__((used))
#endif
namespace nevr_quest::observe_marker {

NEVR_OBSERVE_MARK_ATTRS extern const char kMark[] = "\x00nevr_observe_build\x00";

}  // namespace nevr_quest::observe_marker
