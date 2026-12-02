// ADR 0034 H2: a hook the attach took is recorded in the guard under its name, with its target; a failed attach records nothing.
#include <gtest/gtest.h>

#include <string>

#include "runtime/hook/hook_guard.h"

namespace {

struct Recorded {
  const void* target = nullptr;
  std::string name;
  int calls = 0;
};

}  // namespace

TEST(AttachRecorded, ATakenAttachIsRecordedUnderItsTargetAndName) {
  static int game_function = 0;
  Recorded seen;
  const bool ok = nevr_hook_guard::AttachRecorded(
      &game_function, "BuildCmdLineSyntaxDefinitions", [] { return true; },
      [&seen](const void* target, const char* name) {
        seen.target = target;
        seen.name = name;
        seen.calls++;
      });
  EXPECT_TRUE(ok);
  EXPECT_EQ(seen.calls, 1) << "the guard must record a taken attach";
  EXPECT_EQ(seen.target, &game_function);
  EXPECT_EQ(seen.name, "BuildCmdLineSyntaxDefinitions");
}

TEST(AttachRecorded, AFailedAttachRecordsNothingAndSaysSo) {
  static int game_function = 0;
  Recorded seen;
  const bool ok = nevr_hook_guard::AttachRecorded(
      &game_function, "PreprocessCommandLine", [] { return false; },
      [&seen](const void*, const char*) { seen.calls++; });
  EXPECT_FALSE(ok);
  EXPECT_EQ(seen.calls, 0) << "a failed attach installed nothing to guard";
}
