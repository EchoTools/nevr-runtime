// The plugin SDK's YAML subset parser (sdk/include/nevr/yaml_config.h): header-only, shared by every PC and Quest plugin
// and by the built-in log filter. Each test names the input shape it pins. The cases that pin a limit of the subset
// (nested mappings, tab indentation, an unterminated quote) say so in their name: they are what the parser does with
// input outside the subset, so a change to them is a change to every plugin's config reading.
//
// NOT shown by these tests: a plugin's config in a run.

#include <gtest/gtest.h>

#include <cstdint>
#include <limits>
#include <string>

#include "nevr/yaml_config.h"

namespace {

constexpr int kFallbackInt = 7;
constexpr int kNegativeValue = -42;
constexpr int kPositiveValue = 80;
constexpr uint32_t kFallbackUint = 9;
constexpr size_t kTwoItems = 2;
constexpr size_t kThreeItems = 3;
constexpr size_t kOneItem = 1;
constexpr int kTruncatedFraction = 3;
constexpr int kThreeSpaces = 3;
constexpr int kNine = 9;
constexpr int kZero = 0;
// 2^32 + 1: the parent's (int) cast of a 64-bit strtol read it as 1.
constexpr char kWrapsToOneText[] = "4294967297";
// Far past both int and uint32_t, in either sign.
constexpr char kHugeText[] = "99999999999999999999999999";
// Above INT_MAX and below uint32_t's end: the uint32 reader must keep it.
constexpr char kAboveIntMaxText[] = "3000000000";
constexpr uint32_t kAboveIntMaxValue = 3000000000;
// One past uint32_t's end.
constexpr char kUint32OverText[] = "4294967296";

const YamlValue* Find(const YamlConfig& cfg, const std::string& key) {
  const auto it = cfg.find(key);
  return it == cfg.end() ? nullptr : &it->second;
}

}  // namespace

TEST(YamlConfigScalars, EmptyTextGivesEmptyConfig) { EXPECT_TRUE(ParseYamlConfig("").empty()); }

TEST(YamlConfigScalars, OnlyCommentsAndBlankLinesGiveEmptyConfig) {
  EXPECT_TRUE(ParseYamlConfig("# a\n\n   \n  # b\n\t\n").empty());
}

TEST(YamlConfigScalars, PlainScalarIsTrimmed) {
  const YamlConfig cfg = ParseYamlConfig("name:   hello world  \n");
  ASSERT_NE(Find(cfg, "name"), nullptr);
  EXPECT_EQ(Find(cfg, "name")->str, "hello world");
  EXPECT_FALSE(Find(cfg, "name")->is_list);
}

TEST(YamlConfigScalars, LastLineWithoutNewlineIsRead) {
  const YamlConfig cfg = ParseYamlConfig("a: 1\nb: 2");
  ASSERT_NE(Find(cfg, "b"), nullptr);
  EXPECT_EQ(Find(cfg, "b")->str, "2");
}

TEST(YamlConfigScalars, CarriageReturnLineEndingsAreTrimmed) {
  const YamlConfig cfg = ParseYamlConfig("a: 1\r\nb: two\r\n");
  ASSERT_NE(Find(cfg, "a"), nullptr);
  ASSERT_NE(Find(cfg, "b"), nullptr);
  EXPECT_EQ(Find(cfg, "a")->str, "1");
  EXPECT_EQ(Find(cfg, "b")->str, "two");
}

TEST(YamlConfigScalars, DoubleAndSingleQuotesAreRemoved) {
  const YamlConfig cfg = ParseYamlConfig("d: \"x y\"\ns: 'p q'\n");
  EXPECT_EQ(Find(cfg, "d")->str, "x y");
  EXPECT_EQ(Find(cfg, "s")->str, "p q");
}

TEST(YamlConfigScalars, MismatchedQuotesAreKept) {
  const YamlConfig cfg = ParseYamlConfig("m: \"abc'\n");
  EXPECT_EQ(Find(cfg, "m")->str, "\"abc'");
}

TEST(YamlConfigScalars, LoneQuoteCharacterIsKept) {
  const YamlConfig cfg = ParseYamlConfig("q: \"\n");
  EXPECT_EQ(Find(cfg, "q")->str, "\"");
}

TEST(YamlConfigScalars, EmptyQuotesGiveEmptyString) {
  const YamlConfig cfg = ParseYamlConfig("e: \"\"\n");
  ASSERT_NE(Find(cfg, "e"), nullptr);
  EXPECT_TRUE(Find(cfg, "e")->str.empty());
}

TEST(YamlConfigScalars, ValueKeepsLaterColons) {
  const YamlConfig cfg = ParseYamlConfig("uri: http://host:8080/path\n");
  EXPECT_EQ(Find(cfg, "uri")->str, "http://host:8080/path");
}

TEST(YamlConfigScalars, LineWithoutColonIsIgnored) {
  const YamlConfig cfg = ParseYamlConfig("junk\na: 1\n");
  EXPECT_EQ(cfg.size(), kOneItem);
  EXPECT_NE(Find(cfg, "a"), nullptr);
}

TEST(YamlConfigScalars, DuplicateKeyLastWins) {
  const YamlConfig cfg = ParseYamlConfig("a: 1\na: 2\n");
  EXPECT_EQ(cfg.size(), kOneItem);
  EXPECT_EQ(Find(cfg, "a")->str, "2");
}

TEST(YamlConfigScalars, KeyWithNoValueIsPresentAndEmpty) {
  const YamlConfig cfg = ParseYamlConfig("k:\n");
  ASSERT_NE(Find(cfg, "k"), nullptr);
  EXPECT_TRUE(Find(cfg, "k")->str.empty());
  EXPECT_FALSE(Find(cfg, "k")->is_list);
  EXPECT_FALSE(Find(cfg, "k")->is_object_list);
}

TEST(YamlConfigComments, FullLineAndInlineCommentsAreStripped) {
  const YamlConfig cfg = ParseYamlConfig("# top\na: 1  # trailing\n   # indented comment\nb: 2\n");
  EXPECT_EQ(Find(cfg, "a")->str, "1");
  EXPECT_EQ(Find(cfg, "b")->str, "2");
  EXPECT_EQ(cfg.size(), kTwoItems);
}

TEST(YamlConfigComments, HashInsideDoubleQuotesIsKept) {
  const YamlConfig cfg = ParseYamlConfig("a: \"x # y\"  # real comment\n");
  EXPECT_EQ(Find(cfg, "a")->str, "x # y");
}

TEST(YamlConfigComments, HashInsideSingleQuotesIsKept) {
  const YamlConfig cfg = ParseYamlConfig("a: 'x # y'\n");
  EXPECT_EQ(Find(cfg, "a")->str, "x # y");
}

TEST(YamlConfigComments, SingleQuotesEndOnASingleQuoteAndALaterCommentIsStripped) {
  const YamlConfig cfg = ParseYamlConfig("a: 'x' # c\n");
  EXPECT_EQ(Find(cfg, "a")->str, "x");
}

TEST(YamlConfigComments, DoubleQuoteInsideSingleQuotesDoesNotEndThem) {
  const YamlConfig cfg = ParseYamlConfig("a: 'say \"# hi\"' # c\n");
  EXPECT_EQ(Find(cfg, "a")->str, "say \"# hi\"");
}

TEST(YamlConfigComments, OtherQuoteCharacterInsideQuotesDoesNotEndThem) {
  const YamlConfig cfg = ParseYamlConfig("a: \"it's # kept\"\n");
  EXPECT_EQ(Find(cfg, "a")->str, "it's # kept");
}

TEST(YamlConfigComments, UnterminatedApostropheSwallowsTheComment_LimitOfTheSubset) {
  const YamlConfig cfg = ParseYamlConfig("a: it's # c\n");
  EXPECT_EQ(Find(cfg, "a")->str, "it's # c");
}

TEST(YamlConfigComments, HashWithNoSpaceBeforeItStillStartsAComment) {
  const YamlConfig cfg = ParseYamlConfig("a: v#c\n");
  EXPECT_EQ(Find(cfg, "a")->str, "v");
}

TEST(YamlConfigLists, BlockListCollectsItemsInOrder) {
  const YamlConfig cfg = ParseYamlConfig("items:\n  - one\n  - \"two\"\n  - 'three'\n");
  const YamlValue* v = Find(cfg, "items");
  ASSERT_NE(v, nullptr);
  EXPECT_TRUE(v->is_list);
  EXPECT_FALSE(v->is_object_list);
  ASSERT_EQ(v->list.size(), kThreeItems);
  EXPECT_EQ(v->list[0], "one");
  EXPECT_EQ(v->list[1], "two");
  EXPECT_EQ(v->list[kThreeItems - 1], "three");
}

TEST(YamlConfigLists, ItemCommentsAreStripped) {
  const YamlConfig cfg = ParseYamlConfig("l:\n  - a # first\n  # between\n  - b\n");
  ASSERT_EQ(Find(cfg, "l")->list.size(), kTwoItems);
  EXPECT_EQ(Find(cfg, "l")->list[0], "a");
  EXPECT_EQ(Find(cfg, "l")->list[1], "b");
}

TEST(YamlConfigLists, ItemsBelongToTheMostRecentKey) {
  const YamlConfig cfg = ParseYamlConfig("a:\n  - 1\nb:\n  - 2\n  - 3\n");
  EXPECT_EQ(Find(cfg, "a")->list.size(), kOneItem);
  EXPECT_EQ(Find(cfg, "b")->list.size(), kTwoItems);
}

TEST(YamlConfigLists, ItemAfterAScalarKeyIsDropped) {
  const YamlConfig cfg = ParseYamlConfig("a: 1\n  - stray\n");
  EXPECT_TRUE(Find(cfg, "a")->list.empty());
  EXPECT_FALSE(Find(cfg, "a")->is_list);
}

TEST(YamlConfigLists, ItemBeforeAnyKeyIsDropped) {
  EXPECT_TRUE(ParseYamlConfig("  - stray\n").empty());
}

TEST(YamlConfigLists, BareDashIsNotAnItem) {
  const YamlConfig cfg = ParseYamlConfig("l:\n  -\n  - x\n");
  ASSERT_EQ(Find(cfg, "l")->list.size(), kOneItem);
  EXPECT_EQ(Find(cfg, "l")->list[0], "x");
}

TEST(YamlConfigLists, DashWithOnlySpacesIsNotAnItem) {
  const YamlConfig cfg = ParseYamlConfig("l:\n  -   \n");
  EXPECT_TRUE(Find(cfg, "l")->list.empty());
  EXPECT_FALSE(Find(cfg, "l")->is_list);
}

// YAML allows a block sequence at its key's own indent. Each case below names one decision of the reader's rule: an item at
// indent 0 whose dash is followed by a space or a tab, right after a key that has no value, belongs to that key.
TEST(YamlConfigUnindentedLists, ItemsRightUnderTheKeyAreAList) {
  const YamlConfig cfg = ParseYamlConfig("l:\n- x\n- \"y\"\n");
  const YamlValue* v = Find(cfg, "l");
  ASSERT_NE(v, nullptr);
  EXPECT_TRUE(v->is_list);
  EXPECT_FALSE(v->is_object_list);
  ASSERT_EQ(v->list.size(), kTwoItems);
  EXPECT_EQ(v->list[0], "x");
  EXPECT_EQ(v->list[1], "y");
  EXPECT_EQ(cfg.size(), kOneItem);
}

TEST(YamlConfigUnindentedLists, TheListEndsAtTheNextKey) {
  const YamlConfig cfg = ParseYamlConfig("a:\n- 1\n- 2\nb: v\n- stray\n");
  ASSERT_NE(Find(cfg, "a"), nullptr);
  ASSERT_NE(Find(cfg, "b"), nullptr);
  EXPECT_EQ(Find(cfg, "a")->list.size(), kTwoItems);
  EXPECT_EQ(Find(cfg, "b")->str, "v");
  EXPECT_FALSE(Find(cfg, "b")->is_list);
  EXPECT_TRUE(Find(cfg, "b")->list.empty());
  EXPECT_EQ(cfg.size(), kTwoItems);
}

TEST(YamlConfigUnindentedLists, ItemsBelongToTheMostRecentKey) {
  const YamlConfig cfg = ParseYamlConfig("a:\n- 1\nb:\n- 2\n- 3\n");
  EXPECT_EQ(Find(cfg, "a")->list.size(), kOneItem);
  EXPECT_EQ(Find(cfg, "b")->list.size(), kTwoItems);
  EXPECT_EQ(Find(cfg, "b")->list[0], "2");
  EXPECT_EQ(cfg.size(), kTwoItems);
}

TEST(YamlConfigUnindentedLists, TheSameTextIndentedReadsTheSameList) {
  const YamlConfig flush = ParseYamlConfig("l:\n- a\n- b\n");
  const YamlConfig indented = ParseYamlConfig("l:\n  - a\n  - b\n");
  EXPECT_EQ(Find(flush, "l")->list, Find(indented, "l")->list);
  EXPECT_EQ(Find(flush, "l")->is_list, Find(indented, "l")->is_list);
}

TEST(YamlConfigUnindentedLists, FlushAndIndentedItemsOfOneKeyJoinInOrder) {
  const YamlConfig cfg = ParseYamlConfig("l:\n- a\n  - b\n- c\n");
  ASSERT_EQ(Find(cfg, "l")->list.size(), kThreeItems);
  EXPECT_EQ(Find(cfg, "l")->list[0], "a");
  EXPECT_EQ(Find(cfg, "l")->list[1], "b");
  EXPECT_EQ(Find(cfg, "l")->list[kTwoItems], "c");
}

TEST(YamlConfigUnindentedLists, AnItemWithAColonIsAnItemNotAKey) {
  const YamlConfig cfg = ParseYamlConfig("l:\n- http://host:80\n- a: b\n");
  ASSERT_EQ(Find(cfg, "l")->list.size(), kTwoItems);
  EXPECT_EQ(Find(cfg, "l")->list[0], "http://host:80");
  EXPECT_EQ(Find(cfg, "l")->list[1], "a: b");
  EXPECT_EQ(cfg.size(), kOneItem);
}

TEST(YamlConfigUnindentedLists, InlineObjectItemsBecomeAnObjectList) {
  const YamlConfig cfg = ParseYamlConfig("r:\n- {prefix: \"a\", max_length: 80}\n- plain\n");
  const YamlValue* v = Find(cfg, "r");
  ASSERT_NE(v, nullptr);
  EXPECT_TRUE(v->is_list);
  EXPECT_TRUE(v->is_object_list);
  ASSERT_EQ(v->object_list.size(), kOneItem);
  EXPECT_EQ(v->object_list[0].at("prefix"), "a");
  EXPECT_EQ(v->object_list[0].at("max_length"), "80");
  ASSERT_EQ(v->list.size(), kOneItem);
  EXPECT_EQ(v->list[0], "plain");
}

TEST(YamlConfigUnindentedLists, CommentsAndBlankLinesBetweenItemsAreSkipped) {
  const YamlConfig cfg = ParseYamlConfig("l:\n- a # first\n# between\n\n- b\n");
  ASSERT_EQ(Find(cfg, "l")->list.size(), kTwoItems);
  EXPECT_EQ(Find(cfg, "l")->list[0], "a");
  EXPECT_EQ(Find(cfg, "l")->list[1], "b");
}

TEST(YamlConfigUnindentedLists, ATabAfterTheDashStillMakesAnItem) {
  const YamlConfig cfg = ParseYamlConfig("l:\n-\tx\n");
  ASSERT_EQ(Find(cfg, "l")->list.size(), kOneItem);
  EXPECT_EQ(Find(cfg, "l")->list[0], "x");
}

// A scalar key, and a key with a flow list, have a value already: a later `- ` line is no item of theirs (YAML refuses it).
TEST(YamlConfigUnindentedLists, ItemAfterAScalarKeyIsNotAList) {
  const YamlConfig cfg = ParseYamlConfig("a: 1\n- stray\n");
  EXPECT_FALSE(Find(cfg, "a")->is_list);
  EXPECT_TRUE(Find(cfg, "a")->list.empty());
  EXPECT_EQ(cfg.size(), kOneItem);
}

TEST(YamlConfigUnindentedLists, ItemAfterAFlowListKeyIsNotAdded) {
  const YamlConfig cfg = ParseYamlConfig("a: [x]\n- stray\n");
  ASSERT_EQ(Find(cfg, "a")->list.size(), kOneItem);
  EXPECT_EQ(Find(cfg, "a")->list[0], "x");
}

TEST(YamlConfigUnindentedLists, ItemBeforeAnyKeyIsDropped) {
  EXPECT_TRUE(ParseYamlConfig("- stray\n- other\n").empty());
}

// Pins behaviour that still exists: a `- b: c` line with no value-less key above it takes the top-level path, so its text
// before the colon becomes the bogus key `- b`. Only a key that opened a list takes an item at its own indent.
TEST(YamlConfigUnindentedLists, ItemWithAColonAndNoListKeyAboveIsStillABogusKey) {
  const YamlConfig cfg = ParseYamlConfig("a: 1\n- b: c\n");
  EXPECT_EQ(cfg.size(), kTwoItems);
  ASSERT_NE(Find(cfg, "a"), nullptr);
  EXPECT_EQ(Find(cfg, "a")->str, "1");
  EXPECT_FALSE(Find(cfg, "a")->is_list);
  ASSERT_NE(Find(cfg, "- b"), nullptr);
  EXPECT_EQ(Find(cfg, "- b")->str, "c");
}

TEST(YamlConfigUnindentedLists, DashWithNoSpaceAfterItIsNotAnItem) {
  const YamlConfig cfg = ParseYamlConfig("l:\n-x\n- y\n-5: v\n");
  ASSERT_EQ(Find(cfg, "l")->list.size(), kOneItem);
  EXPECT_EQ(Find(cfg, "l")->list[0], "y");
  ASSERT_NE(Find(cfg, "-5"), nullptr);
  EXPECT_EQ(Find(cfg, "-5")->str, "v");
}

TEST(YamlConfigUnindentedLists, BareDashIsNotAnItem) {
  const YamlConfig cfg = ParseYamlConfig("l:\n-\n-   \n- x\n");
  ASSERT_EQ(Find(cfg, "l")->list.size(), kOneItem);
  EXPECT_EQ(Find(cfg, "l")->list[0], "x");
}

TEST(YamlConfigUnindentedLists, IndentedItemsOfANestedMappingStillBelongToTheTopKey) {
  const YamlConfig cfg = ParseYamlConfig("p:\n  q:\n    - x\nr: 1\n");
  ASSERT_NE(Find(cfg, "p"), nullptr);
  ASSERT_EQ(Find(cfg, "p")->list.size(), kOneItem);
  EXPECT_EQ(Find(cfg, "p")->list[0], "x");
  EXPECT_EQ(Find(cfg, "q"), nullptr);
  EXPECT_EQ(Find(cfg, "r")->str, "1");
}

TEST(YamlConfigLists, TabIndentedItemIsNotAListItem_LimitOfTheSubset) {
  const YamlConfig cfg = ParseYamlConfig("l:\n\t- x\n");
  EXPECT_TRUE(Find(cfg, "l")->list.empty());
}

TEST(YamlConfigLists, NestedMappingLineUnderAKeyIsIgnored_LimitOfTheSubset) {
  const YamlConfig cfg = ParseYamlConfig("parent:\n  child: 1\nother: 2\n");
  EXPECT_EQ(cfg.size(), kTwoItems);
  EXPECT_EQ(Find(cfg, "child"), nullptr);
  EXPECT_TRUE(Find(cfg, "parent")->str.empty());
}

TEST(YamlConfigLists, RedefiningAKeyReplacesItsList) {
  const YamlConfig cfg = ParseYamlConfig("l:\n  - a\n  - b\nl:\n  - c\n");
  ASSERT_EQ(Find(cfg, "l")->list.size(), kOneItem);
  EXPECT_EQ(Find(cfg, "l")->list[0], "c");
}

TEST(YamlConfigObjectLists, InlineObjectsBecomeAnObjectList) {
  const YamlConfig cfg = ParseYamlConfig(
      "rules:\n  - {prefix: \"a\", max_length: 80}\n  - {prefix: b, max_length: 5}\n");
  const YamlValue* v = Find(cfg, "rules");
  ASSERT_NE(v, nullptr);
  EXPECT_TRUE(v->is_list);
  EXPECT_TRUE(v->is_object_list);
  EXPECT_TRUE(v->list.empty());
  ASSERT_EQ(v->object_list.size(), kTwoItems);
  EXPECT_EQ(v->object_list[0].at("prefix"), "a");
  EXPECT_EQ(v->object_list[0].at("max_length"), "80");
  EXPECT_EQ(v->object_list[1].at("prefix"), "b");
}

TEST(YamlConfigObjectLists, CommaInsideQuotesDoesNotSplitThePair) {
  const YamlConfig cfg = ParseYamlConfig("r:\n  - {k: \"a, b\", n: 1}\n");
  const auto& obj = Find(cfg, "r")->object_list.at(0);
  EXPECT_EQ(obj.at("k"), "a, b");
  EXPECT_EQ(obj.at("n"), "1");
}

TEST(YamlConfigObjectLists, QuotedKeysAreUnquoted) {
  const YamlConfig cfg = ParseYamlConfig("r:\n  - {\"k\": 'v'}\n");
  EXPECT_EQ(Find(cfg, "r")->object_list.at(0).at("k"), "v");
}

TEST(YamlConfigObjectLists, EmptyObjectIsDropped) {
  const YamlConfig cfg = ParseYamlConfig("r:\n  - {}\n");
  EXPECT_TRUE(Find(cfg, "r")->object_list.empty());
  EXPECT_FALSE(Find(cfg, "r")->is_object_list);
}

TEST(YamlConfigObjectLists, ObjectWithoutAColonIsDropped) {
  const YamlConfig cfg = ParseYamlConfig("r:\n  - {nokey}\n");
  EXPECT_TRUE(Find(cfg, "r")->object_list.empty());
}

TEST(YamlConfigObjectLists, UnclosedBraceIsDropped) {
  const YamlConfig cfg = ParseYamlConfig("r:\n  - {a: 1\n");
  EXPECT_TRUE(Find(cfg, "r")->object_list.empty());
  EXPECT_FALSE(Find(cfg, "r")->is_object_list);
}

TEST(YamlConfigObjectLists, PairWithoutColonIsSkippedOthersKept) {
  const YamlConfig cfg = ParseYamlConfig("r:\n  - {junk, a: 1}\n");
  const auto& obj = Find(cfg, "r")->object_list.at(0);
  EXPECT_EQ(obj.size(), kOneItem);
  EXPECT_EQ(obj.at("a"), "1");
}

TEST(YamlConfigObjectLists, MixedPlainAndObjectItemsKeepBothLists) {
  const YamlConfig cfg = ParseYamlConfig("r:\n  - plain\n  - {a: 1}\n");
  const YamlValue* v = Find(cfg, "r");
  EXPECT_TRUE(v->is_list);
  EXPECT_TRUE(v->is_object_list);
  EXPECT_EQ(v->list.size(), kOneItem);
  EXPECT_EQ(v->object_list.size(), kOneItem);
}

TEST(YamlConfigAsBool, AcceptsTheSixWords) {
  for (const char* word : {"true", "yes", "on"}) {
    YamlValue v;
    v.str = word;
    EXPECT_TRUE(v.as_bool(false)) << word;
  }
  for (const char* word : {"false", "no", "off"}) {
    YamlValue v;
    v.str = word;
    EXPECT_FALSE(v.as_bool(true)) << word;
  }
}

TEST(YamlConfigAsBool, OtherTextGivesTheFallback) {
  for (const char* word : {"", "True", "YES", "1", "0", "maybe"}) {
    YamlValue v;
    v.str = word;
    EXPECT_TRUE(v.as_bool(true)) << word;
    EXPECT_FALSE(v.as_bool(false)) << word;
  }
}

TEST(YamlConfigAsInt, ParsesDecimalIncludingNegative) {
  YamlValue v;
  v.str = "-42";
  EXPECT_EQ(v.as_int(kFallbackInt), kNegativeValue);
  v.str = "80";
  EXPECT_EQ(v.as_int(kFallbackInt), kPositiveValue);
}

TEST(YamlConfigAsInt, EmptyAndNonNumericGiveTheFallback) {
  YamlValue v;
  EXPECT_EQ(v.as_int(kFallbackInt), kFallbackInt);
  v.str = "abc";
  EXPECT_EQ(v.as_int(kFallbackInt), kFallbackInt);
  v.str = "true";
  EXPECT_EQ(v.as_int(kFallbackInt), kFallbackInt);
}

TEST(YamlConfigAsInt, LeadingDigitsWinOverTrailingText) {
  YamlValue v;
  v.str = "80px";
  EXPECT_EQ(v.as_int(kFallbackInt), kPositiveValue);
}

TEST(YamlConfigAsInt, AFractionReadsItsIntegerPart) {
  YamlValue v;
  v.str = "3.9";
  EXPECT_EQ(v.as_int(kFallbackInt), kTruncatedFraction);
}

TEST(YamlConfigAsUint32, ParsesAndFallsBack) {
  YamlValue v;
  v.str = "80";
  EXPECT_EQ(v.as_uint32(kFallbackUint), static_cast<uint32_t>(kPositiveValue));
  v.str = "x";
  EXPECT_EQ(v.as_uint32(kFallbackUint), kFallbackUint);
  v.str.clear();
  EXPECT_EQ(v.as_uint32(kFallbackUint), kFallbackUint);
}

TEST(YamlConfigAsInt, IntMaxAndIntMinAreAccepted) {
  YamlValue v;
  v.str = std::to_string(std::numeric_limits<int>::max());
  EXPECT_EQ(v.as_int(kFallbackInt), std::numeric_limits<int>::max());
  v.str = std::to_string(std::numeric_limits<int>::min());
  EXPECT_EQ(v.as_int(kFallbackInt), std::numeric_limits<int>::min());
}

TEST(YamlConfigAsInt, OneBeyondIntMaxGivesTheFallback) {
  YamlValue v;
  v.str = std::to_string(static_cast<long long>(std::numeric_limits<int>::max()) + 1);
  EXPECT_EQ(v.as_int(kFallbackInt), kFallbackInt);
}

TEST(YamlConfigAsInt, OneBeyondIntMinGivesTheFallback) {
  YamlValue v;
  v.str = std::to_string(static_cast<long long>(std::numeric_limits<int>::min()) - 1);
  EXPECT_EQ(v.as_int(kFallbackInt), kFallbackInt);
}

TEST(YamlConfigAsInt, A64BitValueThatWrapsToASmallIntGivesTheFallback) {
  YamlValue v;
  v.str = kWrapsToOneText;
  EXPECT_EQ(v.as_int(kFallbackInt), kFallbackInt);
}

TEST(YamlConfigAsInt, HugeValuesInEitherSignGiveTheFallback) {
  YamlValue v;
  v.str = kHugeText;
  EXPECT_EQ(v.as_int(kFallbackInt), kFallbackInt);
  v.str = std::string("-") + kHugeText;
  EXPECT_EQ(v.as_int(kFallbackInt), kFallbackInt);
}

TEST(YamlConfigAsInt, PlusSignBeforeDigitsIsAccepted) {
  YamlValue v;
  v.str = "+80";
  EXPECT_EQ(v.as_int(kFallbackInt), kPositiveValue);
  v.str = "+0";
  EXPECT_EQ(v.as_int(kFallbackInt), kZero);
  v.str = "+9";
  EXPECT_EQ(v.as_int(kFallbackInt), kNine);
}

TEST(YamlConfigAsInt, SignWithoutDigitsGivesTheFallback) {
  for (const char* text : {"+", "-", "+-5", "-+5", "- 5", "+ 5"}) {
    YamlValue v;
    v.str = text;
    EXPECT_EQ(v.as_int(kFallbackInt), kFallbackInt) << text;
  }
}

TEST(YamlConfigAsInt, LeadingWhitespaceIsSkipped) {
  YamlValue v;
  v.str = "  80";
  EXPECT_EQ(v.as_int(kFallbackInt), kPositiveValue);
  v.str = "\t80";
  EXPECT_EQ(v.as_int(kFallbackInt), kPositiveValue);
}

TEST(YamlConfigAsInt, WhitespaceOnlyGivesTheFallback) {
  YamlValue v;
  v.str = "   ";
  EXPECT_EQ(v.as_int(kFallbackInt), kFallbackInt);
}

// Pins the subset's read of hex-looking text: the decimal digits before the 'x' are the value, as strtol read them.
TEST(YamlConfigAsInt, HexLookingTextReadsItsLeadingDecimalDigits) {
  YamlValue v;
  v.str = "0x1F";
  EXPECT_EQ(v.as_int(kFallbackInt), kZero);
}

TEST(YamlConfigAsUint32, UInt32MaxIsAcceptedAndOneBeyondGivesTheFallback) {
  YamlValue v;
  v.str = std::to_string(std::numeric_limits<uint32_t>::max());
  EXPECT_EQ(v.as_uint32(kFallbackUint), std::numeric_limits<uint32_t>::max());
  v.str = kUint32OverText;
  EXPECT_EQ(v.as_uint32(kFallbackUint), kFallbackUint);
}

TEST(YamlConfigAsUint32, ZeroIsAccepted) {
  YamlValue v;
  v.str = "0";
  EXPECT_EQ(v.as_uint32(kFallbackUint), static_cast<uint32_t>(kZero));
}

TEST(YamlConfigAsUint32, NegativeValueGivesTheFallbackNotAWrap) {
  YamlValue v;
  v.str = "-1";
  EXPECT_EQ(v.as_uint32(kFallbackUint), kFallbackUint);
  v.str = "-42";
  EXPECT_EQ(v.as_uint32(kFallbackUint), kFallbackUint);
}

TEST(YamlConfigAsUint32, ValueAboveIntMaxIsKept) {
  YamlValue v;
  v.str = kAboveIntMaxText;
  EXPECT_EQ(v.as_uint32(kFallbackUint), kAboveIntMaxValue);
}

TEST(YamlConfigAsUint32, WrappingAndHugeValuesGiveTheFallback) {
  YamlValue v;
  v.str = kWrapsToOneText;
  EXPECT_EQ(v.as_uint32(kFallbackUint), kFallbackUint);
  v.str = kHugeText;
  EXPECT_EQ(v.as_uint32(kFallbackUint), kFallbackUint);
}

TEST(YamlConfigAsUint32, PlusSignBeforeDigitsIsAccepted) {
  YamlValue v;
  v.str = "+9";
  EXPECT_EQ(v.as_uint32(kFallbackUint), static_cast<uint32_t>(kNine));
}

TEST(YamlConfigHelpers, TrimUnquoteIndent) {
  EXPECT_EQ(yaml_trim(" \t\r\n"), "");
  EXPECT_EQ(yaml_trim("  a b \r\n"), "a b");
  EXPECT_EQ(yaml_unquote("\"a\""), "a");
  EXPECT_EQ(yaml_unquote("'a'"), "a");
  EXPECT_EQ(yaml_unquote("\"a'"), "\"a'");
  EXPECT_EQ(yaml_unquote("a"), "a");
  EXPECT_EQ(yaml_indent("   x"), kThreeSpaces);
  EXPECT_EQ(yaml_indent("\tx"), 0);
  EXPECT_EQ(yaml_indent(""), 0);
}

TEST(YamlConfigFlowLists, FlowSequenceBecomesAList) {
  const YamlConfig cfg = ParseYamlConfig("items: [a, b]\n");
  const YamlValue* v = Find(cfg, "items");
  ASSERT_NE(v, nullptr);
  EXPECT_TRUE(v->is_list);
  EXPECT_FALSE(v->is_object_list);
  ASSERT_EQ(v->list.size(), kTwoItems);
  EXPECT_EQ(v->list[0], "a");
  EXPECT_EQ(v->list[1], "b");
}

TEST(YamlConfigFlowLists, QuotedItemsKeepTheirCommasAndLoseTheirQuotes) {
  const YamlConfig cfg = ParseYamlConfig("items: [\"a, b\", 'c']\n");
  const YamlValue* v = Find(cfg, "items");
  ASSERT_NE(v, nullptr);
  EXPECT_TRUE(v->is_list);
  ASSERT_EQ(v->list.size(), kTwoItems);
  EXPECT_EQ(v->list[0], "a, b");
  EXPECT_EQ(v->list[1], "c");
}

TEST(YamlConfigFlowLists, WhitespaceAroundItemsIsTrimmed) {
  const YamlConfig cfg = ParseYamlConfig("items: [  a ,b  ]\n");
  ASSERT_NE(Find(cfg, "items"), nullptr);
  ASSERT_EQ(Find(cfg, "items")->list.size(), kTwoItems);
  EXPECT_EQ(Find(cfg, "items")->list[0], "a");
  EXPECT_EQ(Find(cfg, "items")->list[1], "b");
}

TEST(YamlConfigFlowLists, EmptyFlowSequenceIsAnEmptyList) {
  const YamlConfig cfg = ParseYamlConfig("items: []\n");
  const YamlValue* v = Find(cfg, "items");
  ASSERT_NE(v, nullptr);
  EXPECT_TRUE(v->is_list);
  EXPECT_TRUE(v->list.empty());
  EXPECT_TRUE(v->str.empty());
}

TEST(YamlConfigFlowLists, ItemsUnderAFlowKeyAreDropped) {
  const YamlConfig cfg = ParseYamlConfig("items: [x]\n  - stray\n");
  ASSERT_NE(Find(cfg, "items"), nullptr);
  ASSERT_EQ(Find(cfg, "items")->list.size(), kOneItem);
  EXPECT_EQ(Find(cfg, "items")->list[0], "x");
}

TEST(YamlConfigFlowLists, ScalarWithBracketsInsideStaysAScalar) {
  const YamlConfig cfg = ParseYamlConfig("a: x [b]\n");
  ASSERT_NE(Find(cfg, "a"), nullptr);
  EXPECT_EQ(Find(cfg, "a")->str, "x [b]");
  EXPECT_FALSE(Find(cfg, "a")->is_list);
}

TEST(YamlConfigFlowLists, UnterminatedFlowSequenceStaysAScalar) {
  const YamlConfig cfg = ParseYamlConfig("a: [b, c\n");
  ASSERT_NE(Find(cfg, "a"), nullptr);
  EXPECT_EQ(Find(cfg, "a")->str, "[b, c");
  EXPECT_FALSE(Find(cfg, "a")->is_list);
}

TEST(YamlConfigFlowLists, NestedFlowSequenceStaysAScalar_LimitOfTheSubset) {
  const YamlConfig cfg = ParseYamlConfig("a: [b, [c]]\n");
  ASSERT_NE(Find(cfg, "a"), nullptr);
  EXPECT_FALSE(Find(cfg, "a")->is_list);
  EXPECT_EQ(Find(cfg, "a")->str, "[b, [c]]");
}
