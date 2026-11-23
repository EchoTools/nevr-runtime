// #2634: a config file names only the keys it changes. Before the fix a file parsed from a LogFilterConfig with
// member defaults (file_enabled = false, no lists), so a file with only `min_level: 1` turned the run's main log off.
// These tests pin that every key the file does not name keeps MakeDefaultConfig()'s value, in both formats.

#include <gtest/gtest.h>

#include <cstddef>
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
