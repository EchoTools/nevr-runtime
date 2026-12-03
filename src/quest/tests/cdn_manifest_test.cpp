// Host test for the CDN manifest parser and the plan (src/cdn/cdn_manifest.*, cdn_plan.*; docs/adr/0045-cdn-texture-delivery.md):
// any on-disk type, no fixed caps, the validator's refusals listed by rule, the `empty` list, and the plan's budgets from the device.
//
// Built and run by `just test-quest-data`.

#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "cdn/cdn_manifest.h"
#include "cdn/cdn_plan.h"
#include "cdn/cdn_run.h"
#include "core/resource_shadow.h"
#include "quest/tests/cdn_fake_env.h"
#include "quest/tests/cdn_zstd_support.h"
#include "quest/tests/test_check.h"

namespace {

namespace nc = nevr_cdn;
using json = nlohmann::ordered_json;

constexpr const char* kArchiveType = "0x2a41cf1c1d9e5d32";  // CArchiveResource: not a texture
constexpr const char* kDescType = "0xe2efe7289d5985b8";
constexpr const char* kPixType = "0x489bb35d53ca50e9";
// The names and alignment of the records the parser tests build (a record's name as the manifest writes it, in hex).
constexpr std::uint64_t kEmptyName = 0x10;
constexpr std::uint64_t kOtherEmptyName = 0x11;
constexpr std::uint64_t kEmptyAlign = 4;
constexpr const char* kOneEntryName = "0x1";
constexpr std::size_t kDuplicatePair = 2;  // the two records a duplicated key refuses

nc::Limits Roomy() {
  nc::Limits l;
  l.ok = true;
  l.manifest_text_bytes = std::uint64_t{64} << 20;
  l.max_entries = 1000000;
  l.max_object_bytes = std::uint64_t{1} << 30;
  l.store_file_bytes = nc::kFormatMaxStoreBytes;
  l.max_store_files = 8;
  l.storage_budget = std::uint64_t{50} << 30;
  l.index_bytes = nc::kIndexBytesFor(1000000);
  return l;
}

std::string Sha(char c) { return std::string(64, c); }

json Entry(const char* type, const char* name, char sha, std::uint64_t size = 100, std::uint64_t bytes = 200, std::uint64_t align = 16) {
  return json{{"platform", "android-arm64"}, {"type", type}, {"name", name}, {"format", "zstd-frame"},
              {"sha256", Sha(sha)},          {"size", size}, {"bytes", bytes}, {"align", align}};
}

std::string Doc(const json& entries, const json& empty = json::array(), const char* label = "game") {
  json labels = json::object();
  labels[label] = json{{"entries", entries}};
  return json{{"schema", "nevr-cargo-manifest"}, {"schema_version", 1}, {"labels", labels}, {"empty", empty}}.dump();
}

nc::ParseResult Parse(const std::string& text, nc::Manifest* m, const nc::Limits& limits = Roomy()) {
  return nc::ParseManifest(text, limits, m);
}

void ANonTextureEntryNeedsNoStockSize() {
  nc::Manifest m;
  const nc::ParseResult r = Parse(Doc(json::array({Entry(kArchiveType, "0x1", 'a'), Entry(kDescType, "0x2", 'b')})), &m);
  QCHECK(r.status == nc::ParseStatus::kOk);
  QCHECK(m.entries.size() == 2);
  QCHECK(!m.entries[0].has_stock_size && !m.entries[1].has_stock_size);
  QCHECK(m.entries[0].type == 0x2a41cf1c1d9e5d32ULL);
  json e = Entry(kPixType, "0x3", 'c');
  e["stock_size"] = 8388608;
  QCHECK(Parse(Doc(json::array({e})), &m).status == nc::ParseStatus::kOk);
  QCHECK(m.entries.size() == 1 && m.entries[0].has_stock_size && m.entries[0].stock_size == 8388608);
}

void ThereIsNoEntryCapOfTwoThousandAndFortyEight() {
  json entries = json::array();
  for (int i = 0; i < 5000; ++i) entries.push_back(Entry(kArchiveType, ("0x" + std::to_string(i + 1)).c_str(), 'a' + (i % 6)));
  nc::Manifest m;
  QCHECK(Parse(Doc(entries), &m).status == nc::ParseStatus::kOk);
  QCHECK(m.entries.size() == 5000);
}

void TheEntryCountAndTheTextAreHeldToTheComputedLimits() {
  json entries = json::array();
  for (int i = 0; i < 10; ++i) entries.push_back(Entry(kArchiveType, ("0x" + std::to_string(i + 1)).c_str(), 'a'));
  const std::string text = Doc(entries);
  nc::Limits l = Roomy();
  nc::Manifest m;
  l.max_entries = 10;
  QCHECK(Parse(text, &m, l).status == nc::ParseStatus::kOk);
  l.max_entries = 9;
  nc::ParseResult r = Parse(text, &m, l);
  QCHECK(r.status == nc::ParseStatus::kTooMany && r.label == "game" && r.index == 9);
  l = Roomy();
  l.manifest_text_bytes = text.size();
  QCHECK(Parse(text, &m, l).status == nc::ParseStatus::kOk);
  l.manifest_text_bytes = text.size() - 1;
  QCHECK(Parse(text, &m, l).status == nc::ParseStatus::kTooLarge);
  l = Roomy();
  l.ok = false;
  QCHECK(Parse(text, &m, l).status == nc::ParseStatus::kNoLimits);
  QCHECK(m.entries.empty());
}

void ARecordTheValidatorRefusesIsLeftOutAndListedByRule() {
  json entries = json::array();
  entries.push_back(Entry(kArchiveType, "0x1", 'a'));                  // 0 good
  entries.push_back(Entry(kArchiveType, "0x2", 'b', 100, 200, 3));      // 1 alignment
  entries.push_back(Entry(kArchiveType, "0x3", 'c', 100, 0));           // 2 zero bytes
  entries.push_back(Entry(kArchiveType, "0x4", 'd', 0, 200));           // 3 zero size
  entries.push_back(Entry(kArchiveType, "0x5", 'e', 100, std::uint64_t{5} << 30));  // 4 over the engine's word
  entries.push_back(Entry(kArchiveType, "0x6", 'f'));                  // 5 good
  nc::Manifest m;
  const nc::ParseResult r = Parse(Doc(entries), &m);
  QCHECK(r.status == nc::ParseStatus::kOk);  // one bad record does not refuse the manifest
  QCHECK(m.entries.size() == 2);
  QCHECK(m.refused.size() == 4);
  QCHECK(m.refused[0].index == 1 && m.refused[0].rule == nc::Rule::kAlignment && m.refused[0].label == "game" && m.refused[0].name == 2);
  QCHECK(m.refused[1].index == 2 && m.refused[1].rule == nc::Rule::kZeroBytes);
  QCHECK(m.refused[2].index == 3 && m.refused[2].rule == nc::Rule::kZeroBytes);
  QCHECK(m.refused[3].index == 4 && m.refused[3].rule == nc::Rule::kSizeRange);
  nc::Limits small = Roomy();
  small.max_object_bytes = 250;
  nc::Manifest m2;
  QCHECK(Parse(Doc(json::array({Entry(kArchiveType, "0x1", 'a'), Entry(kArchiveType, "0x2", 'b', 100, 251)})), &m2, small).status ==
         nc::ParseStatus::kOk);
  QCHECK(m2.entries.size() == 1 && m2.refused.size() == 1 && m2.refused[0].rule == nc::Rule::kObjectTooLarge);
}

void BothEntriesOfADuplicateKeyAreRefused() {
  json entries = json::array();
  entries.push_back(Entry(kArchiveType, "0x1", 'a'));
  entries.push_back(Entry(kArchiveType, "0x2", 'b'));
  entries.push_back(Entry(kArchiveType, "0x1", 'c'));  // the same (platform, type, name) as entry 0, other content
  nc::Manifest m;
  QCHECK(Parse(Doc(entries), &m).status == nc::ParseStatus::kOk);
  QCHECK(m.entries.size() == 1 && m.entries[0].name == 2);
  QCHECK(m.refused.size() == 2);
  QCHECK(m.refused[0].rule == nc::Rule::kDuplicateKey && m.refused[0].index == 0);
  QCHECK(m.refused[1].rule == nc::Rule::kDuplicateKey && m.refused[1].index == 2);
}

void AKeySharedByTwoLabelsIsADuplicateToo() {
  json labels = json::object();
  labels["a"] = json{{"entries", json::array({Entry(kArchiveType, "0x1", 'a')})}};
  labels["b"] = json{{"entries", json::array({Entry(kArchiveType, "0x1", 'b')})}};
  const std::string text = json{{"schema", "nevr-cargo-manifest"}, {"schema_version", 1}, {"labels", labels}}.dump();
  nc::Manifest m;
  QCHECK(Parse(text, &m).status == nc::ParseStatus::kOk);
  QCHECK(m.entries.empty() && m.refused.size() == 2);
  QCHECK(m.refused[0].label == "a" && m.refused[1].label == "b");
}

void TheEmptyListIsReadAndItsRecordsAreChecked() {
  json empty = json::array();
  empty.push_back(json{{"type", kArchiveType}, {"name", "0x10"}, {"align", kEmptyAlign}});
  empty.push_back(json{{"type", kArchiveType}, {"name", "0x11"}, {"align", 3}});    // alignment
  empty.push_back(json{{"type", kArchiveType}, {"name", "0x1"}, {"align", kEmptyAlign}});     // the key of an entry
  nc::Manifest m;
  QCHECK(Parse(Doc(json::array({Entry(kArchiveType, "0x1", 'a')}), empty), &m).status == nc::ParseStatus::kOk);
  QCHECK(m.empties.size() == 1 && m.empties[0].name == 0x10 && m.empties[0].align == 4 && m.empties[0].type == 0x2a41cf1c1d9e5d32ULL);
  QCHECK(m.refused.size() == 3);  // the bad alignment, and both holders of the duplicated key
  QCHECK(m.entries.empty());
}

// An in-label record of the `empty` list (the label is the key the list sits under), with its platform.
json ScopedEmpty(const char* platform, std::uint64_t name) {
  return json{{"platform", platform}, {"type", kArchiveType}, {"name", nc::FormatHex64(name)}, {"align", kEmptyAlign}};
}

std::string LabelDoc(const json& body) {
  json labels = json::object();
  labels["game"] = body;
  return json{{"schema", "nevr-cargo-manifest"}, {"schema_version", 1}, {"labels", labels}}.dump();
}

void AnEmptyRecordInALabelNeedsAPlatform() {
  json body{{"entries", json::array()}, {"empty", json::array({json{{"type", kArchiveType}, {"name", nc::FormatHex64(kEmptyName)}, {"align", kEmptyAlign}}})}};
  nc::Manifest m;
  QCHECK(Parse(LabelDoc(body), &m).status == nc::ParseStatus::kMissingField);
}

void AnEmptyRecordInALabelBelongsToItsLabelAndPlatform() {
  json rec = ScopedEmpty("windows-x86_64", kEmptyName);
  rec["note"] = "x";  // an unknown key: counted, never named, as in every other record
  json body{{"entries", json::array({Entry(kArchiveType, kOneEntryName, 'a')})}, {"empty", json::array({rec})}};
  nc::Manifest m;
  QCHECK(Parse(LabelDoc(body), &m).status == nc::ParseStatus::kOk);
  QCHECK(m.empties.size() == 1 && m.empties[0].label == "game" && m.empties[0].platform == "windows-x86_64");
  QCHECK(m.empties[0].name == kEmptyName && m.unknown_fields == 1 && m.refused.empty());
}

void ATopLevelEmptyBelongsToTheOnlyLabel() {
  json empty = json::array({json{{"type", kArchiveType}, {"name", nc::FormatHex64(kEmptyName)}, {"align", kEmptyAlign}}});
  nc::Manifest m;
  QCHECK(Parse(Doc(json::array({Entry(kArchiveType, kOneEntryName, 'a')}), empty), &m).status == nc::ParseStatus::kOk);
  QCHECK(m.empties.size() == 1 && m.empties[0].label == "game" && m.empties[0].platform.empty() && m.refused.empty());
}

void ATopLevelEmptyWithTwoLabelsIsRefusedAsUnscoped() {
  json labels = json::object();
  labels["a"] = json{{"entries", json::array({Entry(kArchiveType, kOneEntryName, 'a')})}};
  labels["b"] = json{{"entries", json::array()}};
  json empty = json::array({json{{"type", kArchiveType}, {"name", nc::FormatHex64(kEmptyName)}, {"align", kEmptyAlign}}});
  const std::string text = json{{"schema", "nevr-cargo-manifest"}, {"schema_version", 1}, {"labels", labels}, {"empty", empty}}.dump();
  nc::Manifest m;
  QCHECK(Parse(text, &m).status == nc::ParseStatus::kOk);
  QCHECK(m.empties.empty() && m.entries.size() == 1);
  QCHECK(m.refused.size() == 1 && m.refused[0].rule == nc::Rule::kUnscopedEmpty && m.refused[0].label == "empty");
  QCHECK(m.refused[0].name == kEmptyName);
  QCHECK(std::string(nc::RuleName(nc::Rule::kUnscopedEmpty)) == "unscoped_empty");
}

void AnEmptyRecordAndAnEntryOfOnePlatformAreDuplicatesOnlyOnThatPlatform() {
  json body{{"entries", json::array({Entry(kArchiveType, kOneEntryName, 'a')})},  // android-arm64
            {"empty", json::array({ScopedEmpty("android-arm64", 1), ScopedEmpty("windows-x86_64", 1)})}};
  nc::Manifest m;
  QCHECK(Parse(LabelDoc(body), &m).status == nc::ParseStatus::kOk);
  QCHECK(m.entries.empty());
  QCHECK(m.empties.size() == 1 && m.empties[0].platform == "windows-x86_64");
  QCHECK(m.refused.size() == kDuplicatePair && m.refused[0].rule == nc::Rule::kDuplicateKey && m.refused[1].rule == nc::Rule::kDuplicateKey);
}

void ThePlanCountsEachLabelsEmptyRecordsForItsPlatform() {
  json body{{"entries", json::array({Entry(kArchiveType, kOneEntryName, 'a')})},
            {"empty", json::array({ScopedEmpty("android-arm64", kEmptyName), ScopedEmpty("windows-x86_64", kOtherEmptyName)})}};
  nc::Manifest m;
  QCHECK(Parse(LabelDoc(body), &m).status == nc::ParseStatus::kOk);
  const nc::Plan android = nc::MakePlan(m, nc::kAndroidArm64, nc::Policy(), Roomy(), 0, [](const nc::Entry&) { return false; });
  QCHECK(android.labels.size() == 1 && android.labels[0].empty_records == 1);
  const nc::Plan windows = nc::MakePlan(m, nc::kWindowsX64, nc::Policy(), Roomy(), 0, [](const nc::Entry&) { return false; });
  QCHECK(windows.labels.size() == 1 && windows.labels[0].empty_records == 1);
}

void ADocumentWithNoEmptyListParses() {
  json labels = json::object();
  labels["game"] = json{{"entries", json::array({Entry(kArchiveType, "0x1", 'a')})}};
  nc::Manifest m;
  QCHECK(Parse(json{{"schema", "nevr-cargo-manifest"}, {"schema_version", 1}, {"labels", labels}}.dump(), &m).status == nc::ParseStatus::kOk);
  QCHECK(m.empties.empty());
}

void AShapeThatIsNotTheSchemaIsRefusedWhole() {
  nc::Manifest m;
  QCHECK(Parse("not json", &m).status == nc::ParseStatus::kNotJson);
  QCHECK(Parse("[]", &m).status == nc::ParseStatus::kNotJson);
  QCHECK(Parse(R"({"schema":"other","schema_version":1,"labels":{}})", &m).status == nc::ParseStatus::kSchema);
  QCHECK(Parse(R"({"schema":"nevr-cargo-manifest","schema_version":2,"labels":{}})", &m).status == nc::ParseStatus::kVersion);
  QCHECK(Parse(R"({"schema":"nevr-cargo-manifest","schema_version":1})", &m).status == nc::ParseStatus::kMissingField);
  json e = Entry(kArchiveType, "0x1", 'a');
  e["sha256"] = "XYZ";
  nc::ParseResult r = Parse(Doc(json::array({Entry(kArchiveType, "0x2", 'a'), e})), &m);
  QCHECK(r.status == nc::ParseStatus::kBadHash && r.label == "game" && r.index == 1);
  e = Entry(kArchiveType, "0x1", 'a');
  e["format"] = "raw";
  QCHECK(Parse(Doc(json::array({e})), &m).status == nc::ParseStatus::kBadFormat);
  e = Entry(kArchiveType, "0x1", 'a');
  e["size"] = "100";
  QCHECK(Parse(Doc(json::array({e})), &m).status == nc::ParseStatus::kBadField);
  e = Entry(kArchiveType, "0x1", 'a');
  e.erase("align");
  QCHECK(Parse(Doc(json::array({e})), &m).status == nc::ParseStatus::kMissingField);
  e = Entry("12345", "0x1", 'a');  // a type that is not a 0x string
  QCHECK(Parse(Doc(json::array({e})), &m).status == nc::ParseStatus::kBadField);
  QCHECK(m.entries.empty());  // a refused manifest leaves nothing behind
}

void AnUnknownKeyIsCountedNeverNamed() {
  json e = Entry(kArchiveType, "0x1", 'a');
  e["note"] = "hello";
  json labels = json::object();
  labels["game"] = json{{"entries", json::array({e})}, {"state", "on"}};
  const std::string text = json{{"schema", "nevr-cargo-manifest"}, {"schema_version", 1}, {"labels", labels}, {"sets", json::array()}}.dump();
  nc::Manifest m;
  QCHECK(Parse(text, &m).status == nc::ParseStatus::kOk);
  QCHECK(m.unknown_fields == 3);  // the entry's note, the label's state, the document's sets
}

// Derived, not typed: the entry's own struct, the heap its SHA-256 text takes (the hex characters and the terminator), and the shadow's
// record and chunk for it.
void TheEntryMemoryCostIsDerivedFromWhatItEstimates() {
  QCHECK(nc::kSha256DigestBytes == 32 && nc::kSha256HexChars == 2 * nc::kSha256DigestBytes);  // FIPS 180-4: 256 bits, two hex characters a byte
  QCHECK(nc::ManifestEntryMemoryBytes() ==
         sizeof(nc::Entry) + (nc::kSha256HexChars + 1) + nevr_shadow::kRecordBytes + nevr_shadow::kChunkBytes);
}

// A label or platform name has no length the format fixes (the game names resources by 64-bit symbols; a label is ours): its
// characters are checked, its length is bounded by the manifest text limit, which comes from the device.
void ANameIsCheckedByItsCharactersNotCappedByItsLength() {
  const std::string longName(300, 'a');
  json e = Entry(kArchiveType, "0x1", 'a');
  e["platform"] = longName;
  nc::Manifest m;
  QCHECK(Parse(Doc(json::array({e}), json::array(), longName.c_str()), &m).status == nc::ParseStatus::kOk);
  QCHECK(m.labels.size() == 1 && m.labels[0] == longName && m.entries.size() == 1 && m.entries[0].platform == longName);
  QCHECK(Parse(Doc(json::array({Entry(kArchiveType, "0x1", 'a')}), json::array(), ""), &m).status == nc::ParseStatus::kBadField);  // empty
  QCHECK(Parse(Doc(json::array({Entry(kArchiveType, "0x1", 'a')}), json::array(), "Bad-Label"), &m).status == nc::ParseStatus::kBadField);
  json p = Entry(kArchiveType, "0x1", 'a');
  p["platform"] = "Has Space";
  QCHECK(Parse(Doc(json::array({p})), &m).status == nc::ParseStatus::kBadField);
  p["platform"] = "";
  QCHECK(Parse(Doc(json::array({p})), &m).status == nc::ParseStatus::kBadField);
}

// ── the manifest as published: one zstd frame ────────────────────────────────────────────────────────────────────────────
nc::ParseResult ParseFrame(const std::string& frame, nc::Manifest* m, const nc::Limits& limits = Roomy()) {
  return nc::ParseManifestFrame(frame, limits, m);
}

void AManifestFrameDecodesAndParsesLikeItsText() {
  json entries = json::array();
  for (int i = 0; i < 300; ++i) entries.push_back(Entry(kArchiveType, ("0x" + std::to_string(i + 1)).c_str(), 'a' + (i % 6), 100 + i));
  const std::string text = Doc(entries);
  const std::string frame = cdn_test::ZstdFrameOf(text);
  QCHECK(frame.size() < text.size() / 3);  // it is the compressed form that is published
  nc::Manifest a, b;
  QCHECK(Parse(text, &a).status == nc::ParseStatus::kOk);
  QCHECK(ParseFrame(frame, &b).status == nc::ParseStatus::kOk);
  QCHECK(a.entries.size() == 300 && b.entries.size() == 300 && a.entries[299].name == b.entries[299].name && a.entries[299].size == b.entries[299].size);
}

// ParseManifestFrame alone takes only a zstd frame; a manifest of plain JSON is read through ParseManifestBody (below).
void TheFrameParserAloneTakesOnlyAFrame() {
  nc::Manifest m;
  const std::string text = Doc(json::array({Entry(kArchiveType, "0x1", 'a')}));
  QCHECK(ParseFrame(text, &m).status == nc::ParseStatus::kNotZstd);
  QCHECK(ParseFrame("", &m).status == nc::ParseStatus::kNotZstd);
  QCHECK(ParseFrame("abc", &m).status == nc::ParseStatus::kNotZstd);
  QCHECK(std::string(nc::ParseStatusName(nc::ParseStatus::kNotZstd)) == "not_zstd");
  QCHECK(m.entries.empty());
}

// The body decides, never a name: ParseManifestBody reads a zstd frame as a frame and anything else as the JSON text, under the same
// limits; the frame parser alone still takes only a frame (above).
void TheBodyIsReadAsAFrameOrAsTextByItsBytes() {
  const std::string text = Doc(json::array({Entry(kArchiveType, "0x1", 'a')}));
  nc::Manifest plain, frame;
  QCHECK(!nc::StartsWithZstdMagic(text) && nc::StartsWithZstdMagic(cdn_test::ZstdFrameOf(text)));
  QCHECK(nc::ParseManifestBody(text, Roomy(), &plain).status == nc::ParseStatus::kOk);
  QCHECK(nc::ParseManifestBody(cdn_test::ZstdFrameOf(text), Roomy(), &frame).status == nc::ParseStatus::kOk);
  QCHECK(plain.entries.size() == 1 && frame.entries.size() == 1 && plain.entries[0].sha256 == frame.entries[0].sha256);
  nc::Limits small = Roomy();
  small.manifest_text_bytes = text.size() - 1;
  QCHECK(nc::ParseManifestBody(text, small, &plain).status == nc::ParseStatus::kTooLarge);
  QCHECK(nc::ParseManifestBody("<html>", Roomy(), &plain).status == nc::ParseStatus::kNotJson);
}

void AFrameThatStatesNoContentSizeIsRefused() {
  nc::Manifest m;
  const std::string text = Doc(json::array({Entry(kArchiveType, "0x1", 'a')}));
  QCHECK(ParseFrame(cdn_test::ZstdStreamFrameOf(text), &m).status == nc::ParseStatus::kNoContentSize);
  QCHECK(std::string(nc::ParseStatusName(nc::ParseStatus::kNoContentSize)) == "no_content_size");
}

void TheDeclaredSizeIsHeldToTheLimitBeforeAnythingIsDecoded() {
  nc::Manifest m;
  const std::string text = Doc(json::array({Entry(kArchiveType, "0x1", 'a')}));
  const std::string frame = cdn_test::ZstdFrameOf(text);
  nc::Limits l = Roomy();
  l.manifest_text_bytes = text.size();
  QCHECK(ParseFrame(frame, &m, l).status == nc::ParseStatus::kOk);
  l.manifest_text_bytes = text.size() - 1;
  QCHECK(ParseFrame(frame, &m, l).status == nc::ParseStatus::kTooLarge);
  // A header that declares three gigabytes over a body that is not a frame at all: refused for its size, never decoded.
  const std::string lying = cdn_test::MakeFrame(3000000000ull, 64);
  l = Roomy();
  QCHECK(ParseFrame(lying, &m, l).status == nc::ParseStatus::kTooLarge);
  l.ok = false;
  QCHECK(ParseFrame(frame, &m, l).status == nc::ParseStatus::kNoLimits);
}

void AFrameTheDecoderRefusesOrThatDecodesToAnotherSizeIsRefused() {
  nc::Manifest m;
  json entries = json::array();
  for (int i = 0; i < 100; ++i) entries.push_back(Entry(kArchiveType, ("0x" + std::to_string(i + 1)).c_str(), 'a'));
  const std::string frame = cdn_test::ZstdFrameOf(Doc(entries));
  std::string flipped = frame;
  flipped[flipped.size() / 2] ^= 0x55;
  nc::ParseResult r = ParseFrame(flipped, &m);
  QCHECK(r.status == nc::ParseStatus::kDecompress || r.status == nc::ParseStatus::kNotJson);  // a flipped bit decodes to nothing or to text that is not the document
  QCHECK(ParseFrame(frame.substr(0, frame.size() - 7), &m).status == nc::ParseStatus::kDecompress);  // cut short
  QCHECK(std::string(nc::ParseStatusName(nc::ParseStatus::kDecompress)) == "decompress");
}

// ── the plan ─────────────────────────────────────────────────────────────────────────────────────────────────────────────
nc::Manifest ParseOk(const json& entries, const char* label = "game") {
  nc::Manifest m;
  QCHECK(Parse(Doc(entries, json::array(), label), &m).status == nc::ParseStatus::kOk);
  return m;
}

const auto kNothingHeld = [](const nc::Entry&) { return false; };

void TheGameLabelIsRequiredByCodeAndAnUnlistedLabelIsOff() {
  nc::Policy policy;
  QCHECK(nc::StateOf("game", policy) == nc::LabelState::kRequired);
  QCHECK(nc::StateOf("lobby_posters", policy) == nc::LabelState::kOn);
  QCHECK(nc::StateOf("whatever", policy) == nc::LabelState::kOff);
  policy.overrides["game"] = nc::LabelState::kOff;
  QCHECK(nc::StateOf("game", policy) == nc::LabelState::kOff);
}

void AWholeGameOfNonTexturesPlansWithoutAnyPairing() {
  json entries = json::array();
  for (int i = 0; i < 100; ++i) entries.push_back(Entry(kArchiveType, ("0x" + std::to_string(i + 1)).c_str(), 'a' + (i % 5), 1000 + i));
  const nc::Plan plan = nc::MakePlan(ParseOk(entries), nc::kAndroidArm64, nc::Policy(), Roomy(), 0, kNothingHeld);
  QCHECK(plan.labels.size() == 1);
  QCHECK(plan.labels[0].skipped == nc::SkipReason::kNone);
  QCHECK(plan.labels[0].entries == 100 && plan.labels[0].refused.empty());
  QCHECK(plan.labels[0].to_fetch == 5);  // five distinct blobs: a blob is requested once however many entries name it
  QCHECK(plan.to_fetch == 5 && plan.fetch_bytes == plan.labels[0].fetch_bytes);
}

void ATexturePayloadThatDiffersFromStockStillNeedsItsDescriptor() {
  json px = Entry(kPixType, "0x7", 'f', 100, 5000);
  px["stock_size"] = 4000;
  json entries = json::array({px, Entry(kArchiveType, "0x8", 'a')});
  nc::Plan plan = nc::MakePlan(ParseOk(entries), nc::kAndroidArm64, nc::Policy(), Roomy(), 0, kNothingHeld);
  QCHECK(plan.labels[0].refused.size() == 1 && plan.labels[0].refused[0].name == 7);
  QCHECK(plan.labels[0].entries == 1);
  entries = json::array({px, Entry(kDescType, "0x7", 'd')});
  plan = nc::MakePlan(ParseOk(entries), nc::kAndroidArm64, nc::Policy(), Roomy(), 0, kNothingHeld);
  QCHECK(plan.labels[0].refused.empty() && plan.labels[0].entries == 2);
  // A payload with no stock size states nothing to compare against: it is not held to the rule.
  entries = json::array({Entry(kPixType, "0x7", 'f', 100, 5000)});
  plan = nc::MakePlan(ParseOk(entries), nc::kAndroidArm64, nc::Policy(), Roomy(), 0, kNothingHeld);
  QCHECK(plan.labels[0].refused.empty() && plan.labels[0].entries == 1);
}

void AHeldBlobIsNotFetchedAndIsNeverHashedByThePlan() {
  json entries = json::array({Entry(kArchiveType, "0x1", 'a', 100), Entry(kArchiveType, "0x2", 'b', 300)});
  int asked = 0;
  const nc::Plan plan = nc::MakePlan(ParseOk(entries), nc::kAndroidArm64, nc::Policy(), Roomy(), 0, [&](const nc::Entry& e) {
    ++asked;
    return e.sha256 == Sha('a');
  });
  QCHECK(plan.labels[0].cached == 1 && plan.labels[0].to_fetch == 1 && plan.labels[0].fetch_bytes == 300);
  QCHECK(asked >= 2);  // the plan asks the store about each blob (a lookup), and reads nothing
}

void ALabelThatDoesNotFitTheStorageBudgetIsSkippedWholeAndSaysWhy() {
  json entries = json::array({Entry(kArchiveType, "0x1", 'a', 600), Entry(kArchiveType, "0x2", 'b', 600)});
  nc::Limits l = Roomy();
  l.storage_budget = 1199;
  nc::Plan plan = nc::MakePlan(ParseOk(entries), nc::kAndroidArm64, nc::Policy(), l, 0, kNothingHeld);
  QCHECK(plan.labels[0].skipped == nc::SkipReason::kOverStorage);
  QCHECK(std::string(nc::SkipReasonName(plan.labels[0].skipped)) == "over_storage");
  QCHECK(plan.to_fetch == 0 && plan.fetch_bytes == 0);
  l.storage_budget = 1200;
  plan = nc::MakePlan(ParseOk(entries), nc::kAndroidArm64, nc::Policy(), l, 0, kNothingHeld);
  QCHECK(plan.labels[0].skipped == nc::SkipReason::kNone && plan.fetch_bytes == 1200);
  // What the store already holds costs the budget nothing.
  l.storage_budget = 600;
  plan = nc::MakePlan(ParseOk(entries), nc::kAndroidArm64, nc::Policy(), l, 0, [](const nc::Entry& e) { return e.sha256 == Sha('a'); });
  QCHECK(plan.labels[0].skipped == nc::SkipReason::kNone && plan.fetch_bytes == 600);
}

void ALabelThatNeedsMoreStoreFilesThanTheDescriptorsAllowIsSkipped() {
  json entries = json::array({Entry(kArchiveType, "0x1", 'a', 600), Entry(kArchiveType, "0x2", 'b', 600), Entry(kArchiveType, "0x3", 'c', 600)});
  nc::Limits l = Roomy();
  l.store_file_bytes = 1000;  // one 600-byte object per file: three files
  l.max_store_files = 2;
  nc::Plan plan = nc::MakePlan(ParseOk(entries), nc::kAndroidArm64, nc::Policy(), l, 0, kNothingHeld);
  QCHECK(plan.labels[0].skipped == nc::SkipReason::kOverFiles);
  QCHECK(std::string(nc::SkipReasonName(plan.labels[0].skipped)) == "over_files");
  l.max_store_files = 3;
  plan = nc::MakePlan(ParseOk(entries), nc::kAndroidArm64, nc::Policy(), l, 0, kNothingHeld);
  QCHECK(plan.labels[0].skipped == nc::SkipReason::kNone);
  // What is held already fills files, and an object is not split across two: 1500 held bytes fill two 1000-byte files with 500 free in
  // the second, which holds a 400-byte object; 1700 held leave 300 free, so the object opens a third file.
  l.store_file_bytes = 1000;
  l.max_store_files = 2;
  plan = nc::MakePlan(ParseOk(json::array({Entry(kArchiveType, "0x1", 'a', 400)})), nc::kAndroidArm64, nc::Policy(), l, 1500, kNothingHeld);
  QCHECK(plan.labels[0].skipped == nc::SkipReason::kNone);
  plan = nc::MakePlan(ParseOk(json::array({Entry(kArchiveType, "0x1", 'a', 400)})), nc::kAndroidArm64, nc::Policy(), l, 1700, kNothingHeld);
  QCHECK(plan.labels[0].skipped == nc::SkipReason::kOverFiles);
}

void RequiredLabelsComeFirstAndRequiredOnlyDropsTheRest() {
  json labels = json::object();
  labels["extra"] = json{{"entries", json::array({Entry(kArchiveType, "0x1", 'a')})}};
  labels["game"] = json{{"entries", json::array({Entry(kArchiveType, "0x2", 'b')})}};
  const std::string text = json{{"schema", "nevr-cargo-manifest"}, {"schema_version", 1}, {"labels", labels}}.dump();
  nc::Manifest m;
  QCHECK(Parse(text, &m).status == nc::ParseStatus::kOk);
  nc::Policy policy;
  policy.overrides["extra"] = nc::LabelState::kOn;
  nc::Plan plan = nc::MakePlan(m, nc::kAndroidArm64, policy, Roomy(), 0, kNothingHeld);
  QCHECK(plan.labels.size() == 2 && plan.labels[0].label == "game" && plan.labels[1].label == "extra");
  policy.required_only = true;
  plan = nc::MakePlan(m, nc::kAndroidArm64, policy, Roomy(), 0, kNothingHeld);
  QCHECK(plan.labels[1].skipped == nc::SkipReason::kRequiredOnly);
}

void AnotherPlatformsEntriesAreNotPlanned() {
  json e = Entry(kArchiveType, "0x1", 'a');
  e["platform"] = "windows-x86_64";
  const nc::Plan plan = nc::MakePlan(ParseOk(json::array({e})), nc::kAndroidArm64, nc::Policy(), Roomy(), 0, kNothingHeld);
  QCHECK(plan.platform_entries == 0 && plan.labels[0].skipped == nc::SkipReason::kNoEntries);
}

// The `scripts` list of a label (docs/adr/0045 decision 4): parsed, and each rule refuses its label whole.
constexpr const char* kScriptName = "0x94ba7ca39fc97e1a";
constexpr const char* kOtherScriptName = "0x4b65d1b0088d2682";
constexpr const char* kStockScript = "0xb87ba2039b049d5e";
constexpr const char* kWindows = "windows-x86_64";
constexpr int kNotAString = 7;  // a JSON number where a string belongs

json Script(const char* name = kScriptName, const char* source = kStockScript, char sha = 'd', const char* platform = kWindows) {
  return json{{"name", name}, {"platform", platform}, {"stock_source", source}, {"stock_sha256", Sha(sha)}};
}

// A document whose one label `combat` holds one entry (so refusing the label drops something), one record of 0 bytes and `scripts`.
std::string ScriptDoc(const json& scripts) {
  json body = json{{"entries", json::array({Entry(kArchiveType, "0x1", 'a')})},
                   {"empty", json::array({json{{"platform", "android-arm64"}, {"type", kArchiveType}, {"name", "0x10"}, {"align", kEmptyAlign}}})},
                   {"scripts", scripts}};
  json labels = json::object();
  labels["combat"] = body;
  labels["other"] = json{{"entries", json::array({Entry(kArchiveType, "0x2", 'b')})}};
  return json{{"schema", "nevr-cargo-manifest"}, {"schema_version", 1}, {"labels", labels}}.dump();
}

void ARefusedScriptLabel(const json& scripts, nc::Rule rule, std::size_t index, std::uint64_t name) {
  nc::Manifest m;
  QCHECK(Parse(ScriptDoc(scripts), &m).status == nc::ParseStatus::kOk);
  QCHECK(m.refused.size() == 1);
  if (m.refused.size() == 1) {
    QCHECK(m.refused[0].rule == rule && m.refused[0].label == "combat" && m.refused[0].index == index && m.refused[0].name == name &&
           m.refused[0].type == 0);
  }
  // The label is left out whole: its entry, its record of 0 bytes and its scripts; the other label is untouched.
  QCHECK(m.scripts.empty() && m.empties.empty());
  QCHECK(m.labels.size() == 1 && m.labels[0] == "other");
  QCHECK(m.entries.size() == 1 && m.entries[0].label == "other");
}

void AScriptsListIsParsed() {
  nc::Manifest m;
  const json list = json::array({Script(), Script(kOtherScriptName, kStockScript, 'e', "android-arm64")});
  QCHECK(Parse(ScriptDoc(list), &m).status == nc::ParseStatus::kOk);
  QCHECK(m.refused.empty() && m.unknown_fields == 0);
  QCHECK(m.scripts.size() == 2);
  if (m.scripts.size() == 2) {
    QCHECK(m.scripts[0].label == "combat" && m.scripts[0].platform == kWindows && m.scripts[0].name == 0x94ba7ca39fc97e1aULL);
    QCHECK(m.scripts[0].stock_source == 0xb87ba2039b049d5eULL && m.scripts[0].stock_sha256 == Sha('d'));
    QCHECK(m.scripts[1].name == 0x4b65d1b0088d2682ULL && m.scripts[1].platform == "android-arm64");
  }
  QCHECK(m.labels.size() == 2 && m.entries.size() == 2 && m.empties.size() == 1);
  // The same name on two platforms is two scripts, not a duplicate.
  QCHECK(Parse(ScriptDoc(json::array({Script(), Script(kScriptName, kStockScript, 'd', "android-arm64")})), &m).status == nc::ParseStatus::kOk);
  QCHECK(m.refused.empty() && m.scripts.size() == 2);
  // A manifest with no `scripts` (every v1 manifest) has none, and the key is not an unknown field.
  QCHECK(Parse(Doc(json::array({Entry(kArchiveType, "0x1", 'a')})), &m).status == nc::ParseStatus::kOk);
  QCHECK(m.scripts.empty() && m.unknown_fields == 0);
  QCHECK(Parse(ScriptDoc(json::array()), &m).status == nc::ParseStatus::kOk && m.scripts.empty() && m.refused.empty() && m.labels.size() == 2);
}

void AScriptWithEditsRefusesItsLabelAsRekeyEdits() {
  json s = Script();
  s["edits"] = json::array();
  ARefusedScriptLabel(json::array({s}), nc::Rule::kRekeyEdits, 0, 0);
  QCHECK(std::string(nc::RuleName(nc::Rule::kRekeyEdits)) == "rekey_edits");
}

void AScriptThatCarriesAFrameRefusesItsLabelAsImageEntry() {
  for (const char* key : {"type", "format", "sha256", "size", "bytes", "align"}) {
    json s = Script();
    s[key] = std::string(key) == "size" || std::string(key) == "bytes" || std::string(key) == "align" ? json(kEmptyAlign) : json("x");
    ARefusedScriptLabel(json::array({Script(kOtherScriptName), s}), nc::Rule::kImageEntry, 1, 0);
  }
  QCHECK(std::string(nc::RuleName(nc::Rule::kImageEntry)) == "image_entry");
}

void AScriptNamedAsItsOwnStockSourceRefusesItsLabelAsStockHash() {
  ARefusedScriptLabel(json::array({Script(kStockScript, kStockScript)}), nc::Rule::kStockHash, 0, 0xb87ba2039b049d5eULL);
  QCHECK(std::string(nc::RuleName(nc::Rule::kStockHash)) == "stock_hash");
}

void AScriptThatIsNotTheFourFieldsRefusesItsLabelAsBadScript() {
  QCHECK(std::string(nc::RuleName(nc::Rule::kBadScript)) == "bad_script");
  ARefusedScriptLabel(json::array({"not an object"}), nc::Rule::kBadScript, 0, 0);
  for (const char* key : {"name", "platform", "stock_source", "stock_sha256"}) {
    json s = Script();
    s.erase(key);
    ARefusedScriptLabel(json::array({s}), nc::Rule::kBadScript, 0, std::string(key) == "name" ? 0 : 0x94ba7ca39fc97e1aULL);
    s = Script();
    s[key] = kNotAString;  // the wrong JSON type
    ARefusedScriptLabel(json::array({s}), nc::Rule::kBadScript, 0, std::string(key) == "name" ? 0 : 0x94ba7ca39fc97e1aULL);
  }
  json s = Script();
  s["name"] = "94ba7ca39fc97e1a";  // no "0x"
  ARefusedScriptLabel(json::array({s}), nc::Rule::kBadScript, 0, 0);
  s = Script();
  s["stock_sha256"] = std::string(64, 'D');  // not lowercase
  ARefusedScriptLabel(json::array({s}), nc::Rule::kBadScript, 0, 0x94ba7ca39fc97e1aULL);
  s = Script();
  s["platform"] = "Windows X";
  ARefusedScriptLabel(json::array({s}), nc::Rule::kBadScript, 0, 0x94ba7ca39fc97e1aULL);
}

void TwoScriptsOfOnePlatformAndNameRefuseTheirLabelAsDuplicate() {
  ARefusedScriptLabel(json::array({Script(), Script(kScriptName, kStockScript, 'e')}), nc::Rule::kScriptDuplicate, 1, 0x94ba7ca39fc97e1aULL);
  QCHECK(std::string(nc::RuleName(nc::Rule::kScriptDuplicate)) == "duplicate");
}

void EveryBadScriptIsListedAndTheListMustBeAnArray() {
  nc::Manifest m;
  json bad = Script();
  bad.erase("name");
  QCHECK(Parse(ScriptDoc(json::array({bad, Script(kStockScript, kStockScript)})), &m).status == nc::ParseStatus::kOk);
  QCHECK(m.refused.size() == 2 && m.refused[0].rule == nc::Rule::kBadScript && m.refused[1].rule == nc::Rule::kStockHash);
  QCHECK(nc::IsScriptRule(nc::Rule::kScriptDuplicate) && !nc::IsScriptRule(nc::Rule::kDuplicateKey));
  QCHECK(Parse(ScriptDoc(json::object()), &m).status == nc::ParseStatus::kBadField);
}

// The server's own table (PLAN-v7 R6-a-1 section 1.6): `game` and `combat_content` are on, an unlisted label is off, an override
// wins in both roles, and the two-argument form reads the role the policy names.
void StateOfReadsTheServerTable() {
  nc::Policy server;
  server.role = nc::Role::kServer;
  QCHECK(nc::StateOf("combat_content", server, nc::Role::kServer) == nc::LabelState::kOn);
  QCHECK(nc::StateOf("game", server, nc::Role::kServer) == nc::LabelState::kOn);
  QCHECK(nc::StateOf("lobby_posters", server, nc::Role::kServer) == nc::LabelState::kOff);
  QCHECK(nc::StateOf("unlisted_label", server, nc::Role::kServer) == nc::LabelState::kOff);
  nc::Policy overridden = server;
  overridden.overrides["game"] = nc::LabelState::kOff;
  QCHECK(nc::StateOf("game", overridden, nc::Role::kServer) == nc::LabelState::kOff);
  QCHECK(nc::StateOf("game", server) == nc::LabelState::kOn);  // the two-argument form reads policy.role
  QCHECK(nc::StateOf("lobby_posters", server) == nc::LabelState::kOff);
  nc::Policy client;
  QCHECK(nc::StateOf("game", client, nc::Role::kClient) == nc::LabelState::kRequired);
  QCHECK(nc::StateOf("lobby_posters", client, nc::Role::kClient) == nc::LabelState::kOn);
  QCHECK(nc::StateOf("game", client) == nc::LabelState::kRequired);
}

// ── pallets (docs/adr/0055-pallets.md decision 4, docs/design/pallets.md section 1) ─────────────────────────────────────────

constexpr std::uint64_t kPalletSize = 1000;
constexpr std::uint64_t kEntrySize = 100;  // Entry()'s default size
constexpr std::uint64_t kSecondOffset = 100;
constexpr std::uint64_t kOverlapOffset = 50;    // inside the first object's [0, 100)
constexpr std::uint64_t kPastEndOffset = 950;   // 950 + 100 > 1000
constexpr std::uint64_t kOtherVersion = 2;
constexpr std::uint64_t kThirdOffset = 200;
constexpr std::uint32_t kTwoEntries = 2;
constexpr std::uint32_t kThreeEntries = 3;

// A pallet's name: 64 of one lowercase hex digit (a `files` key that is not hex is a bad pallet file).
std::string PalletSha(char c) { return std::string(nc::kSha256HexChars, c); }

json Placed(json e, char pallet, std::uint64_t offset) {
  e["pallet"] = PalletSha(pallet);
  e["pallet_offset"] = offset;
  return e;
}

json PalletsObject(const json& files) { return json{{"format", nc::kPalletFormat}, {"version", nc::kPalletVersion}, {"files", files}}; }

json OneFile(char pallet, std::uint64_t size = kPalletSize) {
  json files = json::object();
  files[PalletSha(pallet)] = json{{"size", size}};
  return files;
}

std::string PalletDoc(const json& entries, const json& pallets) {
  json labels = json::object();
  labels["game"] = json{{"entries", entries}};
  return json{{"schema", "nevr-cargo-manifest"}, {"schema_version", 1}, {"pallets", pallets}, {"labels", labels}}.dump();
}

void APalletedManifestParsesWithEachEntrysIndexAndOffset() {
  json files = OneFile('e');
  files[PalletSha('f')] = json{{"size", kPalletSize}};
  const json entries = json::array({Placed(Entry(kArchiveType, "0x1", 'a'), 'f', 0), Placed(Entry(kArchiveType, "0x2", 'b'), 'e', kSecondOffset),
                                    Entry(kArchiveType, "0x3", 'c')});
  nc::Manifest m;
  QCHECK(Parse(PalletDoc(entries, PalletsObject(files)), &m).status == nc::ParseStatus::kOk);
  QCHECK(m.pallets.size() == kTwoEntries && m.pallets[0].sha256 == PalletSha('e') && m.pallets[1].sha256 == PalletSha('f') &&
         m.pallets[0].size == kPalletSize);
  QCHECK(m.entries.size() == kThreeEntries && m.entries[0].pallet == 1 && m.entries[0].pallet_offset == 0);
  QCHECK(m.entries[1].pallet == 0 && m.entries[1].pallet_offset == kSecondOffset);
  QCHECK(m.entries[2].pallet == nc::kNoPallet && m.ignored_pallet.Total() == 0 && m.unknown_fields == 0);
}

// Parses `text`, which must parse whole, and returns the manifest.
nc::Manifest ParsedOk(const std::string& text) {
  nc::Manifest m;
  QCHECK(Parse(text, &m).status == nc::ParseStatus::kOk);
  return m;
}

bool AllOff(const nc::Manifest& m) {
  for (const nc::Entry& e : m.entries) {
    if (e.pallet != nc::kNoPallet) return false;
  }
  return true;
}

void APalletsKeyOfAnotherFormatIsIgnoredWhole() {
  const json entries = json::array({Placed(Entry(kArchiveType, "0x1", 'a'), 'e', 0)});
  json other = PalletsObject(OneFile('e'));
  other["format"] = "nevr-crate";
  const json shapes[] = {other, json::array(), json{{"format", nc::kPalletFormat}, {"version", nc::kPalletVersion}}};
  for (const json& pallets : shapes) {
    const nc::Manifest m = ParsedOk(PalletDoc(entries, pallets));
    QCHECK(m.entries.size() == 1 && AllOff(m) && m.pallets.empty());
    QCHECK(m.ignored_pallet.pallets_format == 1 && m.ignored_pallet.Total() == 1);
  }
}

void APalletsKeyOfAnotherVersionIsIgnoredWhole() {
  json pallets = PalletsObject(OneFile('e'));
  pallets["version"] = kOtherVersion;
  const nc::Manifest m = ParsedOk(PalletDoc(json::array({Placed(Entry(kArchiveType, "0x1", 'a'), 'e', 0)}), pallets));
  QCHECK(m.entries.size() == 1 && AllOff(m) && m.ignored_pallet.pallets_version == 1 && m.ignored_pallet.Total() == 1);
}

void ABadPalletFileTakesOnlyThatPalletOff() {
  json files = OneFile('e');
  files[std::string(nc::kSha256HexChars, 'A')] = json{{"size", kPalletSize}};  // not lowercase
  files[PalletSha('f')] = json{{"size", 0}};
  const json entries = json::array({Placed(Entry(kArchiveType, "0x1", 'a'), 'e', 0), Placed(Entry(kArchiveType, "0x2", 'b'), 'f', 0)});
  const nc::Manifest m = ParsedOk(PalletDoc(entries, PalletsObject(files)));
  QCHECK(m.pallets.size() == 1 && m.ignored_pallet.bad_pallet_file == kTwoEntries);
  QCHECK(m.entries.size() == kTwoEntries && m.entries[0].pallet == 0 && m.entries[1].pallet == nc::kNoPallet);
  QCHECK(m.ignored_pallet.unknown_pallet == 1);  // the entry on the bad pallet names a pallet the files do not hold
}

void AHalfPlacementIsOffPallets() {
  json onlyPallet = Entry(kArchiveType, "0x1", 'a');
  onlyPallet["pallet"] = PalletSha('e');
  json stringOffset = Placed(Entry(kArchiveType, "0x2", 'b'), 'e', 0);
  stringOffset["pallet_offset"] = "0";
  const nc::Manifest m = ParsedOk(PalletDoc(json::array({onlyPallet, stringOffset}), PalletsObject(OneFile('e'))));
  QCHECK(m.entries.size() == kTwoEntries && AllOff(m) && m.ignored_pallet.half_placement == kTwoEntries && m.ignored_pallet.Total() == kTwoEntries);
}

void AnUnknownPalletIsOffPallets() {
  const nc::Manifest m = ParsedOk(PalletDoc(json::array({Placed(Entry(kArchiveType, "0x1", 'a'), 'd', 0)}), PalletsObject(OneFile('e'))));
  QCHECK(m.entries.size() == 1 && AllOff(m) && m.ignored_pallet.unknown_pallet == 1 && m.ignored_pallet.Total() == 1);
}

void AnObjectPastItsPalletsEndIsOffPallets() {
  const json entries = json::array({Placed(Entry(kArchiveType, "0x1", 'a'), 'e', kPastEndOffset),
                                    Placed(Entry(kArchiveType, "0x2", 'b'), 'e', UINT64_MAX), Placed(Entry(kArchiveType, "0x3", 'c'), 'e', 0)});
  const nc::Manifest m = ParsedOk(PalletDoc(entries, PalletsObject(OneFile('e'))));
  QCHECK(m.entries.size() == kThreeEntries && m.entries[0].pallet == nc::kNoPallet && m.entries[1].pallet == nc::kNoPallet && m.entries[2].pallet == 0);
  QCHECK(m.ignored_pallet.past_end == kTwoEntries && m.ignored_pallet.Total() == kTwoEntries);
}

void TwoObjectsThatOverlapTakeTheirWholePalletOff() {
  json files = OneFile('e');
  files[PalletSha('f')] = json{{"size", kPalletSize}};
  const json entries = json::array({Placed(Entry(kArchiveType, "0x1", 'a'), 'e', 0), Placed(Entry(kArchiveType, "0x2", 'b'), 'e', kOverlapOffset),
                                    Placed(Entry(kArchiveType, "0x3", 'c'), 'e', kPalletSize - kEntrySize),
                                    Placed(Entry(kArchiveType, "0x4", 'd'), 'f', 0)});
  const nc::Manifest m = ParsedOk(PalletDoc(entries, PalletsObject(files)));
  QCHECK(m.entries.size() == kThreeEntries + 1 && m.entries[0].pallet == nc::kNoPallet && m.entries[1].pallet == nc::kNoPallet &&
         m.entries[2].pallet == nc::kNoPallet && m.entries[3].pallet == 1);
  QCHECK(m.ignored_pallet.overlap == kThreeEntries && m.ignored_pallet.Total() == kThreeEntries);
}

void OneObjectPlacedTwiceIsOffPalletsAndOnePlacedOnceIsShared() {
  json files = OneFile('e');
  // 'a' at two offsets: split. 'b' placed once and named by a second entry with no placement: that entry takes it.
  const json entries = json::array({Placed(Entry(kArchiveType, "0x1", 'a'), 'e', 0), Placed(Entry(kDescType, "0x2", 'a'), 'e', kThirdOffset),
                                    Placed(Entry(kArchiveType, "0x3", 'b'), 'e', kSecondOffset), Entry(kDescType, "0x4", 'b')});
  const nc::Manifest m = ParsedOk(PalletDoc(entries, PalletsObject(files)));
  QCHECK(m.entries.size() == kThreeEntries + 1 && m.entries[0].pallet == nc::kNoPallet && m.entries[1].pallet == nc::kNoPallet);
  QCHECK(m.entries[2].pallet == 0 && m.entries[3].pallet == 0 && m.entries[3].pallet_offset == kSecondOffset);
  QCHECK(m.ignored_pallet.split_object == kTwoEntries && m.ignored_pallet.Total() == kTwoEntries);
}

void AManifestOfTodayParsesToTheSameEntriesAllOffPallets() {
  const nc::Manifest m = ParsedOk(Doc(json::array({Entry(kArchiveType, "0x1", 'a'), Entry(kDescType, "0x2", 'b')})));
  QCHECK(m.entries.size() == kTwoEntries && m.entries[0].sha256 == Sha('a') && m.entries[0].size == kEntrySize && m.entries[1].sha256 == Sha('b'));
  QCHECK(AllOff(m) && m.pallets.empty() && m.ignored_pallet.Total() == 0 && m.unknown_fields == 0);
}

void ThePalletKeysAreNotUnknownFieldsAndAnotherNewKeyStillIs() {
  json e = Placed(Entry(kArchiveType, "0x1", 'a'), 'e', 0);
  e["crate"] = 1;
  const nc::Manifest m = ParsedOk(PalletDoc(json::array({e}), PalletsObject(OneFile('e'))));
  QCHECK(m.unknown_fields == 1 && m.entries.size() == 1 && m.entries[0].pallet == 0);
}

void PalletPlacementDoesNotChangeWhatMountReads() {
  json entry = Entry(kArchiveType, "0x1", 'a');
  entry["platform"] = nc::kWindowsX64.name;
  const nc::Manifest plain = ParsedOk(Doc(json::array({entry})));
  const nc::Manifest placed = ParsedOk(PalletDoc(json::array({Placed(entry, 'e', 0)}), PalletsObject(OneFile('e'))));
  QCHECK(placed.entries.size() == 1 && placed.entries[0].pallet == 0);
  QCHECK(nc::SameMountRecords(plain, placed, nc::kWindowsX64));
}

}  // namespace

int main() {
  APalletedManifestParsesWithEachEntrysIndexAndOffset();
  APalletsKeyOfAnotherFormatIsIgnoredWhole();
  APalletsKeyOfAnotherVersionIsIgnoredWhole();
  ABadPalletFileTakesOnlyThatPalletOff();
  AHalfPlacementIsOffPallets();
  AnUnknownPalletIsOffPallets();
  AnObjectPastItsPalletsEndIsOffPallets();
  TwoObjectsThatOverlapTakeTheirWholePalletOff();
  OneObjectPlacedTwiceIsOffPalletsAndOnePlacedOnceIsShared();
  AManifestOfTodayParsesToTheSameEntriesAllOffPallets();
  ThePalletKeysAreNotUnknownFieldsAndAnotherNewKeyStillIs();
  PalletPlacementDoesNotChangeWhatMountReads();
  StateOfReadsTheServerTable();
  AManifestFrameDecodesAndParsesLikeItsText();
  TheFrameParserAloneTakesOnlyAFrame();
  TheBodyIsReadAsAFrameOrAsTextByItsBytes();
  AFrameThatStatesNoContentSizeIsRefused();
  TheDeclaredSizeIsHeldToTheLimitBeforeAnythingIsDecoded();
  AFrameTheDecoderRefusesOrThatDecodesToAnotherSizeIsRefused();
  ANonTextureEntryNeedsNoStockSize();
  ThereIsNoEntryCapOfTwoThousandAndFortyEight();
  TheEntryCountAndTheTextAreHeldToTheComputedLimits();
  ARecordTheValidatorRefusesIsLeftOutAndListedByRule();
  BothEntriesOfADuplicateKeyAreRefused();
  AKeySharedByTwoLabelsIsADuplicateToo();
  TheEmptyListIsReadAndItsRecordsAreChecked();
  AnEmptyRecordInALabelNeedsAPlatform();
  AnEmptyRecordInALabelBelongsToItsLabelAndPlatform();
  ATopLevelEmptyBelongsToTheOnlyLabel();
  ATopLevelEmptyWithTwoLabelsIsRefusedAsUnscoped();
  AnEmptyRecordAndAnEntryOfOnePlatformAreDuplicatesOnlyOnThatPlatform();
  ADocumentWithNoEmptyListParses();
  AShapeThatIsNotTheSchemaIsRefusedWhole();
  AnUnknownKeyIsCountedNeverNamed();
  TheEntryMemoryCostIsDerivedFromWhatItEstimates();
  ANameIsCheckedByItsCharactersNotCappedByItsLength();
  TheGameLabelIsRequiredByCodeAndAnUnlistedLabelIsOff();
  AWholeGameOfNonTexturesPlansWithoutAnyPairing();
  ATexturePayloadThatDiffersFromStockStillNeedsItsDescriptor();
  AHeldBlobIsNotFetchedAndIsNeverHashedByThePlan();
  ALabelThatDoesNotFitTheStorageBudgetIsSkippedWholeAndSaysWhy();
  ALabelThatNeedsMoreStoreFilesThanTheDescriptorsAllowIsSkipped();
  RequiredLabelsComeFirstAndRequiredOnlyDropsTheRest();
  AnotherPlatformsEntriesAreNotPlanned();
  ThePlanCountsEachLabelsEmptyRecordsForItsPlatform();
  AScriptsListIsParsed();
  AScriptWithEditsRefusesItsLabelAsRekeyEdits();
  AScriptThatCarriesAFrameRefusesItsLabelAsImageEntry();
  AScriptNamedAsItsOwnStockSourceRefusesItsLabelAsStockHash();
  AScriptThatIsNotTheFourFieldsRefusesItsLabelAsBadScript();
  TwoScriptsOfOnePlatformAndNameRefuseTheirLabelAsDuplicate();
  EveryBadScriptIsListedAndTheListMustBeAnArray();
  if (quest_test::Failures() != 0) {
    std::fprintf(stderr, "cdn_manifest_test: %d check(s) failed\n", quest_test::Failures());
    return 1;
  }
  std::printf("cdn_manifest_test: all checks passed\n");
  return 0;
}
