// #2634: a config file names only the keys it changes. Before the fix a file parsed from a LogFilterConfig with
// member defaults (file_enabled = false, no lists), so a file with only `min_level: 1` turned the run's main log off.
// These tests pin that every key the file does not name keeps MakeDefaultConfig()'s value, in both formats.

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <iterator>
#include <limits>
#include <string>
#include <vector>

#include "runtime/log/log_filter_config.h"

using nevr_log_filter_config::LogFilterConfig;
using nevr_log_filter_config::MakeDefaultConfig;
using nevr_log_filter_config::ParseJsonConfig;
using nevr_log_filter_config::ParseYamlLogFilterConfig;
using nevr_log_filter_config::TruncateRule;

namespace {

// The max_length of the truncate rule the named-list tests write and read back.
constexpr int kReplacementTruncateMax = 10;

// The min_level a key after an unindented list names, to show the list ended before it.
constexpr std::uint32_t kKeyAfterListMinLevel = nevr_log_level::kWarning;

// Every field except min_level, compared with the built-in defaults. A field added later that a parser forgets to
// start from the defaults fails here by name in the EXPECT that reads it.
void ExpectDefaultsExceptMinLevel(const LogFilterConfig& got) {
  const LogFilterConfig want = MakeDefaultConfig();
  EXPECT_EQ(got.max_line_length, want.max_line_length);
  EXPECT_EQ(got.timestamps, want.timestamps);
  EXPECT_EQ(got.passthrough_to_engine, want.passthrough_to_engine);
  EXPECT_EQ(got.console_enabled, want.console_enabled);
  EXPECT_EQ(got.console_color, want.console_color);
  EXPECT_EQ(got.file_enabled, want.file_enabled);
  EXPECT_EQ(got.file_dir, want.file_dir);
  EXPECT_EQ(got.file_jsonl, want.file_jsonl);
  EXPECT_EQ(got.rotate_enabled, want.rotate_enabled);
  EXPECT_EQ(got.rotate_max_size_mb, want.rotate_max_size_mb);
  EXPECT_EQ(got.rotate_interval_min, want.rotate_interval_min);
  EXPECT_EQ(got.client_log_cap_mb, want.client_log_cap_mb);
  EXPECT_EQ(got.server_log_cap_mb, want.server_log_cap_mb);
  EXPECT_EQ(got.suppress_channels, want.suppress_channels);
  EXPECT_EQ(got.suppress_patterns, want.suppress_patterns);
  ASSERT_EQ(got.truncate_rules.size(), want.truncate_rules.size());
  for (std::size_t i = 0; i < want.truncate_rules.size(); ++i) {
    EXPECT_EQ(got.truncate_rules[i].prefix, want.truncate_rules[i].prefix);
    EXPECT_EQ(got.truncate_rules[i].max_length, want.truncate_rules[i].max_length);
  }
  EXPECT_EQ(got.valid, want.valid);
}

}  // namespace

TEST(LogFilterConfig, YamlMinLevelOnlyKeepsEveryOtherDefault) {
  const LogFilterConfig cfg = ParseYamlLogFilterConfig("min_level: 1\n");
  EXPECT_EQ(cfg.min_level, 1u);
  EXPECT_TRUE(cfg.file_enabled) << "the main log stays on: the file names no file_enabled";
  ExpectDefaultsExceptMinLevel(cfg);
}

TEST(LogFilterConfig, JsonMinLevelOnlyKeepsEveryOtherDefault) {
  const LogFilterConfig cfg = ParseJsonConfig("{\"min_level\": 1}");
  EXPECT_EQ(cfg.min_level, 1u);
  EXPECT_TRUE(cfg.file_enabled) << "the main log stays on: the file names no file_enabled";
  ExpectDefaultsExceptMinLevel(cfg);
}

TEST(LogFilterConfig, YamlNamedListsReplaceTheDefaultLists) {
  const LogFilterConfig cfg = ParseYamlLogFilterConfig(
      "suppress_channels:\n"
      "  - \"[ONLY]\"\n"
      "suppress_patterns:\n"
      "  - only pattern\n"
      "truncate_patterns:\n"
      "  - {prefix: \"[X]\", max_length: " + std::to_string(kReplacementTruncateMax) + "}\n");
  EXPECT_EQ(cfg.suppress_channels, (std::vector<std::string>{"[ONLY]"}));
  EXPECT_EQ(cfg.suppress_patterns, (std::vector<std::string>{"only pattern"}));
  ASSERT_EQ(cfg.truncate_rules.size(), 1u);
  EXPECT_EQ(cfg.truncate_rules[0].prefix, "[X]");
  EXPECT_EQ(cfg.truncate_rules[0].max_length, kReplacementTruncateMax);
}

TEST(LogFilterConfig, JsonNamedListsReplaceTheDefaultLists) {
  const LogFilterConfig cfg = ParseJsonConfig(
      "{\"suppress_channels\": [\"[ONLY]\"],"
      " \"suppress_patterns\": [\"only pattern\"],"
      " \"truncate_patterns\": [{\"prefix\": \"[X]\", \"max_length\": " + std::to_string(kReplacementTruncateMax) + "}]}");
  EXPECT_EQ(cfg.suppress_channels, (std::vector<std::string>{"[ONLY]"}));
  EXPECT_EQ(cfg.suppress_patterns, (std::vector<std::string>{"only pattern"}));
  ASSERT_EQ(cfg.truncate_rules.size(), 1u);
  EXPECT_EQ(cfg.truncate_rules[0].prefix, "[X]");
  EXPECT_EQ(cfg.truncate_rules[0].max_length, kReplacementTruncateMax);
}

TEST(LogFilterConfig, JsonUnparsableTextIsNotValid) {
  // Init uses the built-in defaults, and says so, only when the config is not valid. The defaults start must not
  // make a text that does not parse look valid.
  const LogFilterConfig cfg = ParseJsonConfig("{\"min_level\": ");
  EXPECT_FALSE(cfg.valid);
}

TEST(LogFilterConfig, JsonWrongTypeIsNotValid) {
  // A parsed value of the wrong type throws nlohmann's type_error inside the parser, which must come back as an
  // invalid config (not as an exception out of the parser, and not as a config with a half-read list).
  EXPECT_FALSE(ParseJsonConfig("{\"suppress_channels\": [1]}").valid);
  EXPECT_FALSE(ParseJsonConfig("{\"min_level\": \"x\"}").valid);
}

TEST(LogFilterConfig, YamlExplicitFileEnabledFalseTurnsTheFileOff) {
  const LogFilterConfig cfg = ParseYamlLogFilterConfig("file_enabled: false\n");
  EXPECT_FALSE(cfg.file_enabled);
  EXPECT_TRUE(cfg.rotate_enabled) << "a key the file does not name keeps its default";
  EXPECT_EQ(cfg.suppress_patterns, MakeDefaultConfig().suppress_patterns);
}

TEST(LogFilterConfig, JsonExplicitFileEnabledFalseTurnsTheFileOff) {
  const LogFilterConfig cfg = ParseJsonConfig("{\"file_enabled\": false}");
  EXPECT_FALSE(cfg.file_enabled);
  EXPECT_TRUE(cfg.rotate_enabled) << "a key the file does not name keeps its default";
  EXPECT_EQ(cfg.suppress_patterns, MakeDefaultConfig().suppress_patterns);
}

namespace {

// A readable size, written beside unreadable keys in the readable-values test.
constexpr int kReadableRotateSizeMb = 7;

}  // namespace

// A named key whose value cannot be read keeps the built-in default of its field (the parser starts from it), and the
// config names the key so the filter can say so. Before this, the fallback was a literal or the member default, so
// `file_enabled:` with no value turned the main log off.
TEST(LogFilterConfig, YamlEmptyFileEnabledKeepsItsDefaultAndIsNamed) {
  const LogFilterConfig cfg = ParseYamlLogFilterConfig("file_enabled:\n");
  EXPECT_EQ(cfg.file_enabled, MakeDefaultConfig().file_enabled) << "an empty value is not a readable bool";
  EXPECT_EQ(cfg.unreadable_keys, (std::vector<std::string>{"file_enabled"}));
}

TEST(LogFilterConfig, YamlUnreadableRotateEnabledKeepsItsDefaultAndIsNamed) {
  const LogFilterConfig cfg = ParseYamlLogFilterConfig("rotate_enabled: maybe\n");
  EXPECT_EQ(cfg.rotate_enabled, MakeDefaultConfig().rotate_enabled);
  EXPECT_EQ(cfg.unreadable_keys, (std::vector<std::string>{"rotate_enabled"}));
}

TEST(LogFilterConfig, YamlUnreadableNumbersKeepTheirDefaultsAndAreNamed) {
  const LogFilterConfig cfg = ParseYamlLogFilterConfig(
      "min_level: x\n"
      "max_line_length: abc\n"
      "rotate_max_size_mb: =1\n");
  const LogFilterConfig want = MakeDefaultConfig();
  EXPECT_EQ(cfg.min_level, want.min_level);
  EXPECT_EQ(cfg.max_line_length, want.max_line_length);
  EXPECT_EQ(cfg.rotate_max_size_mb, want.rotate_max_size_mb);
  EXPECT_EQ(cfg.unreadable_keys,
            (std::vector<std::string>{"min_level", "max_line_length", "rotate_max_size_mb"}));
}

TEST(LogFilterConfig, YamlReadableValuesTakeEffectAndAreNotNamed) {
  const LogFilterConfig cfg = ParseYamlLogFilterConfig(
      "file_enabled: false\n"
      "rotate_max_size_mb: " + std::to_string(kReadableRotateSizeMb) + "\n"
      "min_level: 1\n");
  EXPECT_FALSE(cfg.file_enabled);
  EXPECT_EQ(cfg.rotate_max_size_mb, kReadableRotateSizeMb);
  EXPECT_EQ(cfg.min_level, 1u);
  EXPECT_TRUE(cfg.unreadable_keys.empty());
}

namespace {

// The 13 scalar keys the YAML parser reads, one row each, with the field the row sets. A key added to the parser needs a
// row here, and the count below fails until one is added.
constexpr std::size_t kScalarKeyCount = 13;

// The step from a field's built-in default to the readable value written beside it. Any step other than 0 works.
constexpr int kReadableDelta = 1;

// Values no bool or number reader can read.
constexpr const char* kUnreadableBool = "maybe";
constexpr const char* kUnreadableNumber = "abc";

template <typename T>
struct ScalarKey {
  const char* key;
  T LogFilterConfig::* field;
};

const ScalarKey<bool> kBoolKeys[] = {
    {"timestamps", &LogFilterConfig::timestamps},
    {"passthrough_to_engine", &LogFilterConfig::passthrough_to_engine},
    {"console_enabled", &LogFilterConfig::console_enabled},
    {"console_color", &LogFilterConfig::console_color},
    {"file_enabled", &LogFilterConfig::file_enabled},
    {"file_jsonl", &LogFilterConfig::file_jsonl},
    {"rotate_enabled", &LogFilterConfig::rotate_enabled},
};

const ScalarKey<int> kIntKeys[] = {
    {"max_line_length", &LogFilterConfig::max_line_length},
    {"rotate_max_size_mb", &LogFilterConfig::rotate_max_size_mb},
    {"rotate_interval_min", &LogFilterConfig::rotate_interval_min},
    {"client_log_cap_mb", &LogFilterConfig::client_log_cap_mb},
    {"server_log_cap_mb", &LogFilterConfig::server_log_cap_mb},
};

const ScalarKey<uint32_t> kUint32Keys[] = {
    {"min_level", &LogFilterConfig::min_level},
};

// The text a key reads as, and the value that text means: the opposite of the default for a bool, the default plus
// kReadableDelta for a number. Either way the readable value differs from the default.
std::string ReadableText(bool default_value) { return default_value ? "false" : "true"; }
bool ReadableValue(bool default_value) { return !default_value; }
std::string ReadableText(int default_value) { return std::to_string(default_value + kReadableDelta); }
int ReadableValue(int default_value) { return default_value + kReadableDelta; }
std::string ReadableText(uint32_t default_value) { return std::to_string(default_value + kReadableDelta); }
uint32_t ReadableValue(uint32_t default_value) { return default_value + kReadableDelta; }

template <typename T>
void ExpectUnreadableKeepsDefault(const ScalarKey<T>& k, const char* unreadable) {
  const LogFilterConfig want = MakeDefaultConfig();
  const LogFilterConfig cfg = ParseYamlLogFilterConfig(std::string(k.key) + ": " + unreadable + "\n");
  EXPECT_EQ(cfg.*(k.field), want.*(k.field)) << k.key << " with an unreadable value keeps its default";
  EXPECT_EQ(cfg.unreadable_keys, (std::vector<std::string>{k.key})) << k.key << " is named as unreadable";
}

template <typename T>
void ExpectReadableTakesEffect(const ScalarKey<T>& k) {
  const LogFilterConfig want = MakeDefaultConfig();
  const T value = ReadableValue(want.*(k.field));
  const LogFilterConfig cfg = ParseYamlLogFilterConfig(std::string(k.key) + ": " + ReadableText(want.*(k.field)) + "\n");
  EXPECT_EQ(cfg.*(k.field), value) << k.key << " with a readable value takes effect";
  EXPECT_TRUE(cfg.unreadable_keys.empty()) << k.key << " with a readable value is not named";
}

}  // namespace

TEST(LogFilterConfig, ScalarTableNamesEveryScalarKey) {
  EXPECT_EQ(std::size(kBoolKeys) + std::size(kIntKeys) + std::size(kUint32Keys), kScalarKeyCount);
}

TEST(LogFilterConfig, EveryScalarKeyKeepsItsDefaultWhenUnreadable) {
  for (const auto& k : kBoolKeys) ExpectUnreadableKeepsDefault(k, kUnreadableBool);
  for (const auto& k : kIntKeys) ExpectUnreadableKeepsDefault(k, kUnreadableNumber);
  for (const auto& k : kUint32Keys) ExpectUnreadableKeepsDefault(k, kUnreadableNumber);
}

TEST(LogFilterConfig, EveryScalarKeyTakesAReadableValueAndIsNotNamed) {
  for (const auto& k : kBoolKeys) ExpectReadableTakesEffect(k);
  for (const auto& k : kIntKeys) ExpectReadableTakesEffect(k);
  for (const auto& k : kUint32Keys) ExpectReadableTakesEffect(k);
}

TEST(LogFilterConfig, EverySixBoolWordIsReadableAndANonWordIsNot) {
  struct Word {
    const char* text;
    bool value;
  };
  // The default file_enabled is true: false, no and off change it; true, yes and on read as true without changing it.
  const Word words[] = {{"true", true}, {"yes", true}, {"on", true}, {"false", false}, {"no", false}, {"off", false}};
  for (const Word& w : words) {
    const LogFilterConfig cfg = ParseYamlLogFilterConfig(std::string("file_enabled: ") + w.text + "\n");
    EXPECT_EQ(cfg.file_enabled, w.value) << w.text;
    EXPECT_TRUE(cfg.unreadable_keys.empty()) << w.text << " is a readable bool";
  }
  const LogFilterConfig cfg = ParseYamlLogFilterConfig("file_enabled: maybe\n");
  EXPECT_EQ(cfg.file_enabled, MakeDefaultConfig().file_enabled);
  EXPECT_EQ(cfg.unreadable_keys, (std::vector<std::string>{"file_enabled"})) << "maybe is not a bool word";
}

// A flow list is not a bool or a number: the scalar readers see its text as empty, so the key is named and keeps its
// default. Read-only pin of the existing readers (the flow reader leaves str empty for a list).
TEST(LogFilterConfig, ScalarKeyGivenAFlowListKeepsItsDefaultAndIsNamed) {
  for (const auto& k : kBoolKeys) ExpectUnreadableKeepsDefault(k, "[1]");
  for (const auto& k : kIntKeys) ExpectUnreadableKeepsDefault(k, "[1]");
  for (const auto& k : kUint32Keys) ExpectUnreadableKeepsDefault(k, "[1]");
}

// file_dir is a path, not a bool or a number: a flow list or a null value has no path to read, so it keeps the default
// and is named; a text value is still the folder.
TEST(LogFilterConfig, FileDirAsAFlowListOrNullKeepsTheDefaultAndIsNamed) {
  const LogFilterConfig want = MakeDefaultConfig();
  for (const char* text : {"file_dir: [x]\n", "file_dir:\n"}) {
    const LogFilterConfig cfg = ParseYamlLogFilterConfig(text);
    EXPECT_EQ(cfg.file_dir, want.file_dir) << text << " keeps the default folder";
    EXPECT_EQ(cfg.unreadable_keys, (std::vector<std::string>{"file_dir"})) << text << " is named as unreadable";
  }
  const LogFilterConfig readable = ParseYamlLogFilterConfig("file_dir: logs\n");
  EXPECT_EQ(readable.file_dir, "logs");
  EXPECT_TRUE(readable.unreadable_keys.empty());
}

// #2634 follow-up: a list key is read only as a list. A flow sequence (`[a, b]`, `[]`) is one; text that is not a list
// keeps the built-in default and is named, so the run never clears a default list by mistake.
TEST(LogFilterConfig, YamlFlowListReplacesTheDefaultList) {
  const LogFilterConfig cfg = ParseYamlLogFilterConfig(
      "suppress_channels: [\"[ONLY]\"]\n"
      "suppress_patterns: [only pattern, \"a, b\"]\n");
  EXPECT_EQ(cfg.suppress_channels, (std::vector<std::string>{"[ONLY]"}));
  EXPECT_EQ(cfg.suppress_patterns, (std::vector<std::string>{"only pattern", "a, b"}));
  EXPECT_TRUE(cfg.unreadable_keys.empty());
}

TEST(LogFilterConfig, YamlEmptyFlowListReplacesWithEmpty) {
  const LogFilterConfig cfg = ParseYamlLogFilterConfig("suppress_patterns: []\ntruncate_patterns: []\n");
  EXPECT_TRUE(cfg.suppress_patterns.empty());
  EXPECT_TRUE(cfg.truncate_rules.empty());
  EXPECT_TRUE(cfg.unreadable_keys.empty());
  EXPECT_TRUE(cfg.dropped_rules.empty());
}

TEST(LogFilterConfig, YamlListKeyWithoutAListKeepsItsDefaultAndIsNamed) {
  const LogFilterConfig cfg = ParseYamlLogFilterConfig("suppress_patterns: only pattern\nsuppress_channels:\n");
  EXPECT_EQ(cfg.suppress_patterns, MakeDefaultConfig().suppress_patterns);
  EXPECT_EQ(cfg.suppress_channels, MakeDefaultConfig().suppress_channels);
  // The parser reads suppress_channels before suppress_patterns, so the names come in that order.
  EXPECT_EQ(cfg.unreadable_keys, (std::vector<std::string>{"suppress_channels", "suppress_patterns"}));
}

TEST(LogFilterConfig, YamlUnindentedListItemsReplaceTheDefaultList) {
  // A block sequence at its key's own indent is a list (YAML allows it): it replaces the default and names nothing.
  const LogFilterConfig cfg = ParseYamlLogFilterConfig(
      "suppress_channels:\n- \"[ONLY]\"\n"
      "suppress_patterns:\n- only pattern\n- a, b\n"
      "truncate_patterns:\n- {prefix: \"[X]\", max_length: " + std::to_string(kReplacementTruncateMax) + "}\n");
  EXPECT_EQ(cfg.suppress_channels, (std::vector<std::string>{"[ONLY]"}));
  EXPECT_EQ(cfg.suppress_patterns, (std::vector<std::string>{"only pattern", "a, b"}));
  ASSERT_EQ(cfg.truncate_rules.size(), 1u);
  EXPECT_EQ(cfg.truncate_rules[0].prefix, "[X]");
  EXPECT_EQ(cfg.truncate_rules[0].max_length, kReplacementTruncateMax);
  EXPECT_TRUE(cfg.unreadable_keys.empty());
  EXPECT_TRUE(cfg.dropped_rules.empty());
}

TEST(LogFilterConfig, YamlUnindentedListEndsAtTheNextKey) {
  const LogFilterConfig cfg = ParseYamlLogFilterConfig(
      "suppress_patterns:\n- only pattern\nmin_level: " + std::to_string(kKeyAfterListMinLevel) + "\n");
  EXPECT_EQ(cfg.suppress_patterns, (std::vector<std::string>{"only pattern"}));
  EXPECT_EQ(cfg.min_level, kKeyAfterListMinLevel);
  EXPECT_TRUE(cfg.unreadable_keys.empty());
}

// A truncate rule whose max_length is not a positive integer is left out and named by its index among the rule objects.
TEST(LogFilterConfig, YamlTruncateRuleWithoutAPositiveMaxLengthIsDroppedAndNamed) {
  const char* const unreadable[] = {"abc", "0", "-5", "12abc", "", "99999999999999999999"};
  for (const char* text : unreadable) {
    const LogFilterConfig cfg = ParseYamlLogFilterConfig(
        std::string("truncate_patterns:\n  - {prefix: \"[X]\", max_length: ") + text + "}\n");
    EXPECT_TRUE(cfg.truncate_rules.empty()) << "max_length: " << text;
    EXPECT_EQ(cfg.dropped_rules, (std::vector<std::string>{"truncate_patterns[0].max_length"}))
        << "max_length: " << text;
  }
}

TEST(LogFilterConfig, YamlTruncateRuleWithoutMaxLengthIsDroppedAndNamed) {
  const LogFilterConfig cfg = ParseYamlLogFilterConfig("truncate_patterns:\n  - {prefix: \"[X]\"}\n");
  EXPECT_TRUE(cfg.truncate_rules.empty());
  EXPECT_EQ(cfg.dropped_rules, (std::vector<std::string>{"truncate_patterns[0].max_length"}));
}

TEST(LogFilterConfig, YamlTruncateRulesKeepTheReadableOneAndNameTheOther) {
  const LogFilterConfig cfg = ParseYamlLogFilterConfig(
      "truncate_patterns:\n"
      "  - {prefix: \"[A]\", max_length: " + std::to_string(kReplacementTruncateMax) + "}\n"
      "  - {prefix: \"[B]\", max_length: abc}\n");
  ASSERT_EQ(cfg.truncate_rules.size(), 1u);
  EXPECT_EQ(cfg.truncate_rules[0].prefix, "[A]");
  EXPECT_EQ(cfg.truncate_rules[0].max_length, kReplacementTruncateMax);
  EXPECT_EQ(cfg.dropped_rules, (std::vector<std::string>{"truncate_patterns[1].max_length"}));
  EXPECT_TRUE(cfg.unreadable_keys.empty()) << "a dropped rule is not a key that keeps its default";
}

TEST(LogFilterConfig, YamlTruncatePatternsTextKeepsTheDefaultRulesAndIsNamed) {
  const LogFilterConfig cfg = ParseYamlLogFilterConfig("truncate_patterns: [oops\n");
  EXPECT_EQ(cfg.truncate_rules.size(), MakeDefaultConfig().truncate_rules.size());
  EXPECT_EQ(cfg.unreadable_keys, (std::vector<std::string>{"truncate_patterns"}));
  EXPECT_TRUE(cfg.dropped_rules.empty());
}

// Q4b: a malformed item of a YAML list is skipped and named in dropped_rules, and a valid item beside it is kept. The key
// itself is a list, so it is not named in unreadable_keys.
// A truncate rule with no prefix key is left out and named by its index among the rule objects.
TEST(LogFilterConfig, YamlTruncateRuleWithoutPrefixIsDroppedAndNamed) {
  const LogFilterConfig cfg = ParseYamlLogFilterConfig("truncate_patterns:\n  - {max_length: 80}\n");
  EXPECT_TRUE(cfg.truncate_rules.empty());
  EXPECT_EQ(cfg.dropped_rules, (std::vector<std::string>{"truncate_patterns[0].prefix"}));
  EXPECT_TRUE(cfg.unreadable_keys.empty());
}

TEST(LogFilterConfig, YamlTruncateRuleWithEmptyPrefixIsDroppedAndNamed) {
  const LogFilterConfig cfg = ParseYamlLogFilterConfig("truncate_patterns:\n  - {prefix: \"\", max_length: 80}\n");
  EXPECT_TRUE(cfg.truncate_rules.empty());
  EXPECT_EQ(cfg.dropped_rules, (std::vector<std::string>{"truncate_patterns[0].prefix"}));
}

TEST(LogFilterConfig, YamlTruncateRuleWithNeitherPrefixNorLengthNamesBothInOrder) {
  const LogFilterConfig cfg = ParseYamlLogFilterConfig("truncate_patterns:\n  - {max_length: abc}\n");
  EXPECT_TRUE(cfg.truncate_rules.empty());
  EXPECT_EQ(cfg.dropped_rules,
            (std::vector<std::string>{"truncate_patterns[0].max_length", "truncate_patterns[0].prefix"}));
}

TEST(LogFilterConfig, YamlTruncateRuleBesideOneWithoutPrefixIsKept) {
  const LogFilterConfig cfg = ParseYamlLogFilterConfig(
      "truncate_patterns:\n"
      "  - {max_length: 80}\n"
      "  - {prefix: \"[B]\", max_length: " + std::to_string(kReplacementTruncateMax) + "}\n");
  ASSERT_EQ(cfg.truncate_rules.size(), 1u);
  EXPECT_EQ(cfg.truncate_rules[0].prefix, "[B]");
  EXPECT_EQ(cfg.truncate_rules[0].max_length, kReplacementTruncateMax);
  EXPECT_EQ(cfg.dropped_rules, (std::vector<std::string>{"truncate_patterns[0].prefix"}));
}

// A truncate item that is not an object (a block `- text`) is left out and named by its index among the text items.
TEST(LogFilterConfig, YamlTruncateNonObjectItemIsSkippedAndNamed) {
  const LogFilterConfig cfg = ParseYamlLogFilterConfig("truncate_patterns:\n  - oops\n");
  EXPECT_TRUE(cfg.truncate_rules.empty());
  EXPECT_EQ(cfg.dropped_rules, (std::vector<std::string>{"truncate_patterns.text[0]"}));
  EXPECT_TRUE(cfg.unreadable_keys.empty());
}

TEST(LogFilterConfig, YamlTruncateNonObjectItemsAreNamedByTheirOwnIndex) {
  const LogFilterConfig cfg = ParseYamlLogFilterConfig("truncate_patterns:\n  - one\n  - two\n");
  EXPECT_EQ(cfg.dropped_rules,
            (std::vector<std::string>{"truncate_patterns.text[0]", "truncate_patterns.text[1]"}));
}

// A flow list of objects is read by the SDK as text items split at the commas, so each piece is named.
TEST(LogFilterConfig, YamlTruncateFlowListOfObjectsIsSkippedAndNamed) {
  const LogFilterConfig cfg = ParseYamlLogFilterConfig("truncate_patterns: [{prefix: X, max_length: 80}]\n");
  EXPECT_TRUE(cfg.truncate_rules.empty());
  EXPECT_EQ(cfg.dropped_rules,
            (std::vector<std::string>{"truncate_patterns.text[0]", "truncate_patterns.text[1]"}));
  EXPECT_TRUE(cfg.unreadable_keys.empty());
}

TEST(LogFilterConfig, YamlTruncateRuleBesideANonObjectItemIsKept) {
  const LogFilterConfig cfg = ParseYamlLogFilterConfig(
      "truncate_patterns:\n"
      "  - oops\n"
      "  - {prefix: \"[A]\", max_length: " + std::to_string(kReplacementTruncateMax) + "}\n");
  ASSERT_EQ(cfg.truncate_rules.size(), 1u);
  EXPECT_EQ(cfg.truncate_rules[0].prefix, "[A]");
  EXPECT_EQ(cfg.dropped_rules, (std::vector<std::string>{"truncate_patterns.text[0]"}));
}

// An object item in a suppress list is not a pattern: it is left out and named by its index among the object items.
TEST(LogFilterConfig, YamlSuppressPatternsObjectItemIsSkippedAndNamed) {
  const LogFilterConfig cfg = ParseYamlLogFilterConfig("suppress_patterns:\n  - {a: b}\n");
  EXPECT_TRUE(cfg.suppress_patterns.empty());
  EXPECT_EQ(cfg.dropped_rules, (std::vector<std::string>{"suppress_patterns.object[0]"}));
  EXPECT_TRUE(cfg.unreadable_keys.empty());
  EXPECT_EQ(cfg.suppress_channels, MakeDefaultConfig().suppress_channels) << "a list the file does not name is untouched";
}

TEST(LogFilterConfig, YamlSuppressChannelsObjectItemIsSkippedAndNamed) {
  const LogFilterConfig cfg = ParseYamlLogFilterConfig("suppress_channels:\n  - {a: b}\n  - {c: d}\n");
  EXPECT_TRUE(cfg.suppress_channels.empty());
  EXPECT_EQ(cfg.dropped_rules,
            (std::vector<std::string>{"suppress_channels.object[0]", "suppress_channels.object[1]"}));
  EXPECT_EQ(cfg.suppress_patterns, MakeDefaultConfig().suppress_patterns);
}

TEST(LogFilterConfig, YamlSuppressItemBesideAnObjectItemIsKept) {
  const LogFilterConfig cfg = ParseYamlLogFilterConfig("suppress_patterns:\n  - keep me\n  - {a: b}\n");
  EXPECT_EQ(cfg.suppress_patterns, (std::vector<std::string>{"keep me"}));
  EXPECT_EQ(cfg.dropped_rules, (std::vector<std::string>{"suppress_patterns.object[0]"}));
}

// JSON is unchanged by Q4b: an item with no prefix is dropped without a name, and an item of the wrong type makes the
// whole file invalid, as before.
TEST(LogFilterConfig, JsonMalformedItemsBehaveAsBefore) {
  const LogFilterConfig no_prefix = ParseJsonConfig("{\"truncate_patterns\": [{\"max_length\": 80}]}");
  EXPECT_TRUE(no_prefix.valid);
  EXPECT_TRUE(no_prefix.truncate_rules.empty());
  EXPECT_TRUE(no_prefix.dropped_rules.empty());
  EXPECT_TRUE(no_prefix.unreadable_keys.empty());
  EXPECT_FALSE(ParseJsonConfig("{\"truncate_patterns\": [\"oops\"]}").valid);
  EXPECT_FALSE(ParseJsonConfig("{\"suppress_patterns\": [{\"a\": \"b\"}]}").valid);
}

TEST(LogFilterConfig, IsListKeyNamesExactlyTheThreeListKeys) {
  for (const char* key : {"suppress_channels", "suppress_patterns", "truncate_patterns"}) {
    EXPECT_TRUE(nevr_log_filter_config::IsListKey(key)) << key;
  }
  for (const char* key : {"file_enabled", "min_level", "file_dir", "suppress_channel", "Suppress_Patterns", ""}) {
    EXPECT_FALSE(nevr_log_filter_config::IsListKey(key)) << key;
  }
}

// The parser names a list key as unreadable when its value is not a list, and a scalar key the same way; IsListKey must
// agree with the parser about which of the two a name is.
TEST(LogFilterConfig, IsListKeyAgreesWithTheKeysTheParserNames) {
  for (const char* key : {"suppress_channels", "suppress_patterns", "truncate_patterns"}) {
    const LogFilterConfig cfg = ParseYamlLogFilterConfig(std::string(key) + ": text\n");
    EXPECT_EQ(cfg.unreadable_keys, (std::vector<std::string>{key})) << key;
    EXPECT_TRUE(nevr_log_filter_config::IsListKey(key)) << key;
  }
  const LogFilterConfig scalar = ParseYamlLogFilterConfig("file_enabled: maybe\n");
  EXPECT_EQ(scalar.unreadable_keys, (std::vector<std::string>{"file_enabled"}));
  EXPECT_FALSE(nevr_log_filter_config::IsListKey("file_enabled"));
}

// Q4b: the filter's warning after a dropped_rules name says what the item is and that it is not applied, one sentence for
// each name form the parser writes, and a generic one for any other name.
TEST(LogFilterConfig, DroppedRuleMessageForAMaxLengthNameSaysItIsNotAPositiveInteger) {
  EXPECT_EQ(nevr_log_filter_config::DroppedRuleMessage("truncate_patterns[0].max_length"),
            "is missing or not a positive integer; that truncate rule is not applied");
}

TEST(LogFilterConfig, DroppedRuleMessageForAPrefixNameSaysTheRuleHasNoPrefix) {
  EXPECT_EQ(nevr_log_filter_config::DroppedRuleMessage("truncate_patterns[0].prefix"),
            "has no prefix; that truncate rule is not applied");
}

TEST(LogFilterConfig, DroppedRuleMessageForATruncateTextItemSaysItIsNotARule) {
  EXPECT_EQ(nevr_log_filter_config::DroppedRuleMessage("truncate_patterns.text[0]"),
            "is not a truncate rule (a rule is {prefix: ..., max_length: ...}); it is not applied");
}

TEST(LogFilterConfig, DroppedRuleMessageForASuppressObjectItemSaysItIsNotAPattern) {
  for (const char* name : {"suppress_channels.object[0]", "suppress_patterns.object[1]"}) {
    EXPECT_EQ(nevr_log_filter_config::DroppedRuleMessage(name), "is not a pattern (a pattern is text); it is not applied")
        << name;
  }
}

TEST(LogFilterConfig, DroppedRuleMessageForAnUnknownNameIsTheGenericSentence) {
  // A name shorter than either suffix, a suppress name that is not an object item, an object item of a list that is not
  // a suppress list, and one that only contains "suppress_" each get the generic sentence.
  for (const char* name : {"x", "suppress_patterns.other[0]", "truncate_patterns.object[0]",
                           "truncate_suppress_patterns.object[0]"}) {
    EXPECT_EQ(nevr_log_filter_config::DroppedRuleMessage(name), "is not an item this filter reads; it is not applied")
        << name;
  }
}

// Every name the parser writes for a malformed item gets its own form's sentence, never the generic one.
TEST(LogFilterConfig, DroppedRuleMessageCoversEveryNameTheParserWrites) {
  const LogFilterConfig cfg = ParseYamlLogFilterConfig(
      "truncate_patterns:\n  - oops\n  - {max_length: abc}\n"
      "suppress_patterns:\n  - {a: b}\n");
  ASSERT_EQ(cfg.dropped_rules.size(), 4u);
  for (const std::string& name : cfg.dropped_rules) {
    EXPECT_NE(nevr_log_filter_config::DroppedRuleMessage(name), "is not an item this filter reads; it is not applied")
        << name;
  }
}

// #2801: an integer past its field's type is refused by the SDK reader (as_int, as_uint32), so the field keeps its default,
// and the key must be named in unreadable_keys. The readability test used strtol, which reads these values, so the key was
// defaulted with nothing named.
TEST(LogFilterConfig, AnIntegerPastItsFieldsTypeKeepsTheDefaultAndIsNamed) {
  const LogFilterConfig want = MakeDefaultConfig();
  const LogFilterConfig int_past = ParseYamlLogFilterConfig("max_line_length: 2147483648\n");
  EXPECT_EQ(int_past.max_line_length, want.max_line_length);
  EXPECT_EQ(int_past.unreadable_keys, (std::vector<std::string>{"max_line_length"}));
  for (const char* text : {"-1", "4294967296"}) {
    SCOPED_TRACE(text);
    const LogFilterConfig cfg = ParseYamlLogFilterConfig(std::string("min_level: ") + text + "\n");
    EXPECT_EQ(cfg.min_level, want.min_level);
    EXPECT_EQ(cfg.unreadable_keys, (std::vector<std::string>{"min_level"}));
  }
}

// Control, green on the parent by design: the limits of each type are read and named nowhere, so the fix does not refuse them.
TEST(LogFilterConfig, AnIntegerAtItsFieldsLimitIsReadAndNotNamed) {
  const LogFilterConfig cfg = ParseYamlLogFilterConfig("max_line_length: 2147483647\nmin_level: 4294967295\n");
  EXPECT_EQ(cfg.max_line_length, std::numeric_limits<int>::max());
  EXPECT_EQ(cfg.min_level, std::numeric_limits<uint32_t>::max());
  EXPECT_TRUE(cfg.unreadable_keys.empty());
}
