#include <gtest/gtest.h>

#include <cstdint>
#include <string>

#include "core/log_level.h"
#include "runtime/log/console_color_rules.h"

using nevr_console_color::Decide;
using nevr_console_color::Decision;
using nevr_console_color::FormatConsoleLine;
using nevr_console_color::Reason;
using nevr_console_color::StderrProbe;

namespace {

constexpr char kEsc = '\033';
constexpr uint32_t kFileTypeRemote = 0x8000;  /* not one of the four named types */
constexpr uint32_t kUnnamedLevel = 3;         /* no level has this number */
constexpr const char* kTs = "2026-11-23T02:16:23.326Z";
constexpr const char* kMsg = "[NEVR.PATCH] boot hooks installed ok=true";

/* GetFileType's documented results (winbase.h), written here independently of the rule header. */
constexpr uint32_t kWindowsFileTypeUnknown = 0x0000;
constexpr uint32_t kWindowsFileTypeDisk = 0x0001;
constexpr uint32_t kWindowsFileTypeChar = 0x0002;
constexpr uint32_t kWindowsFileTypePipe = 0x0003;

std::string Line(bool color, bool timestamps, uint32_t level) {
  const std::string msg = kMsg;
  return FormatConsoleLine(color, timestamps, kTs, "info", level, msg.c_str(), static_cast<int>(msg.size()));
}

}  // namespace

TEST(ConsoleColorDecide, ConfigOnAndConsoleIsColour) {
  const Decision d = Decide(true, {nevr_console_color::kFileTypeChar, true});
  EXPECT_TRUE(d.allowed);
  EXPECT_EQ(d.reason, Reason::Terminal);
}

TEST(ConsoleColorDecide, ConfigOnAndDiskFileIsPlain) {
  const Decision d = Decide(true, {nevr_console_color::kFileTypeDisk, false});
  EXPECT_FALSE(d.allowed);
  EXPECT_EQ(d.reason, Reason::NotCharacterDevice);
}

TEST(ConsoleColorDecide, ConfigOnAndPipeIsPlain) {
  const Decision d = Decide(true, {nevr_console_color::kFileTypePipe, false});
  EXPECT_FALSE(d.allowed);
  EXPECT_EQ(d.reason, Reason::NotCharacterDevice);
}

TEST(ConsoleColorDecide, ConfigOnAndUnknownTypeIsPlain) {
  const Decision d = Decide(true, {nevr_console_color::kFileTypeUnknown, false});
  EXPECT_FALSE(d.allowed);
  EXPECT_EQ(d.reason, Reason::NotCharacterDevice);
}

TEST(ConsoleColorDecide, ConfigOnAndOtherTypeIsPlain) {
  const Decision d = Decide(true, {kFileTypeRemote, true});
  EXPECT_FALSE(d.allowed);
  EXPECT_EQ(d.reason, Reason::NotCharacterDevice);
}

TEST(ConsoleColorDecide, ConfigOnAndCharDeviceThatIsNoConsoleIsPlain) {
  const Decision d = Decide(true, {nevr_console_color::kFileTypeChar, false});
  EXPECT_FALSE(d.allowed);
  EXPECT_EQ(d.reason, Reason::ConsoleModeFailed);
}

TEST(ConsoleColorDecide, ConfigOffOnAConsoleIsPlain) {
  const Decision d = Decide(false, {nevr_console_color::kFileTypeChar, true});
  EXPECT_FALSE(d.allowed);
  EXPECT_EQ(d.reason, Reason::ConfigOff);
}

TEST(ConsoleColorDecide, ConfigOffOnAFileIsConfigOff) {
  const Decision d = Decide(false, {nevr_console_color::kFileTypeDisk, false});
  EXPECT_FALSE(d.allowed);
  EXPECT_EQ(d.reason, Reason::ConfigOff);
}

TEST(ConsoleColorNames, EachReasonAndFileTypeHasItsOwnName) {
  EXPECT_STREQ(nevr_console_color::ReasonName(Reason::Terminal), "terminal");
  EXPECT_STREQ(nevr_console_color::ReasonName(Reason::ConfigOff), "config_off");
  EXPECT_STREQ(nevr_console_color::ReasonName(Reason::NotCharacterDevice), "not_character_device");
  EXPECT_STREQ(nevr_console_color::ReasonName(Reason::ConsoleModeFailed), "console_mode_failed");
  EXPECT_STREQ(nevr_console_color::FileTypeName(nevr_console_color::kFileTypeUnknown), "unknown");
  EXPECT_STREQ(nevr_console_color::FileTypeName(nevr_console_color::kFileTypeDisk), "disk");
  EXPECT_STREQ(nevr_console_color::FileTypeName(nevr_console_color::kFileTypeChar), "char");
  EXPECT_STREQ(nevr_console_color::FileTypeName(nevr_console_color::kFileTypePipe), "pipe");
  EXPECT_STREQ(nevr_console_color::FileTypeName(kFileTypeRemote), "other");
}

/* The probe passes GetFileType's raw result to Decide, so the header's constants must be the Windows values. */
TEST(ConsoleColorNames, FileTypeConstantsAreTheWindowsGetFileTypeValues) {
  EXPECT_EQ(nevr_console_color::kFileTypeUnknown, kWindowsFileTypeUnknown);
  EXPECT_EQ(nevr_console_color::kFileTypeDisk, kWindowsFileTypeDisk);
  EXPECT_EQ(nevr_console_color::kFileTypeChar, kWindowsFileTypeChar);
  EXPECT_EQ(nevr_console_color::kFileTypePipe, kWindowsFileTypePipe);
}

TEST(ConsoleColorNames, EachReasonStatesItsConsequence) {
  EXPECT_STREQ(nevr_console_color::ConsequenceText(Reason::Terminal), "console lines are coloured");
  EXPECT_STREQ(nevr_console_color::ConsequenceText(Reason::ConfigOff), "console lines are plain: console_color is off");
  EXPECT_STREQ(nevr_console_color::ConsequenceText(Reason::NotCharacterDevice),
               "console lines are plain: stderr is not a terminal");
  EXPECT_STREQ(nevr_console_color::ConsequenceText(Reason::ConsoleModeFailed),
               "console lines are plain: stderr is a character device that is not a console");
}

/* EmitLine writes exactly FormatConsoleLine's text to stderr. */
TEST(ConsoleColorLine, ColourNotAllowedHoldsNoEscByteForEveryLevel) {
  for (const uint32_t level : {nevr_log_level::kDebug, nevr_log_level::kInfo, nevr_log_level::kWarning,
                               nevr_log_level::kError, kUnnamedLevel}) {
    for (const bool timestamps : {true, false}) {
      EXPECT_EQ(Line(false, timestamps, level).find(kEsc), std::string::npos) << "level " << level;
    }
  }
}

TEST(ConsoleColorLine, PlainLineWithTimestampIsTimestampLevelMessage) {
  EXPECT_EQ(Line(false, true, nevr_log_level::kInfo),
            std::string(kTs) + " info " + kMsg + "\n");
}

TEST(ConsoleColorLine, PlainLineWithoutTimestampIsLevelMessage) {
  EXPECT_EQ(Line(false, false, nevr_log_level::kInfo), std::string("info ") + kMsg + "\n");
}

TEST(ConsoleColorLine, ColouredLineWithTimestampKeepsTheOriginalEscapes) {
  EXPECT_EQ(Line(true, true, nevr_log_level::kInfo),
            std::string("\033[90m") + kTs + "\033[0m \033[0minfo\033[0m " + kMsg + "\033[0m\n");
}

TEST(ConsoleColorLine, ColouredLineWithoutTimestampHasNoDimEscape) {
  EXPECT_EQ(Line(true, false, nevr_log_level::kInfo),
            std::string("\033[0minfo\033[0m ") + kMsg + "\033[0m\n");
}

TEST(ConsoleColorLine, EachLevelHasItsOwnColour) {
  EXPECT_NE(Line(true, false, nevr_log_level::kDebug).find("\033[36minfo"), std::string::npos);
  EXPECT_NE(Line(true, false, nevr_log_level::kInfo).find("\033[0minfo"), std::string::npos);
  EXPECT_NE(Line(true, false, nevr_log_level::kWarning).find("\033[33minfo"), std::string::npos);
  EXPECT_NE(Line(true, false, nevr_log_level::kError).find("\033[31minfo"), std::string::npos);
  EXPECT_NE(Line(true, false, kUnnamedLevel).find("\033[0minfo"), std::string::npos);
}

TEST(ConsoleColorLine, MessageStopsAtItsLengthAndAtANul) {
  const char buf[] = {'a', 'b', 'c', 'd'};
  EXPECT_EQ(FormatConsoleLine(false, false, "", "info", nevr_log_level::kInfo, buf, 2), "info ab\n");
  const char with_nul[] = {'a', '\0', 'c', 'd'};
  EXPECT_EQ(FormatConsoleLine(false, false, "", "info", nevr_log_level::kInfo, with_nul, 4), "info a\n");
  EXPECT_EQ(FormatConsoleLine(false, false, "", "info", nevr_log_level::kInfo, buf, 0), "info \n");
}

TEST(ConsoleColorLine, OneByteMessageKeepsItsByte) {
  const char buf[] = {'a', 'b', 'c', 'd'};
  EXPECT_EQ(FormatConsoleLine(false, false, "", "info", nevr_log_level::kInfo, buf, 1), "info a\n");
}
