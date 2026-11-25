// Tests for the PC binding of TEAM READY's rows (src/runtime/combat/bindings/team_ready.cpp). The binding includes its own source
// here, so the rows it builds and the detours it names are in this translation unit. Two things are proven:
//   1. The rows are the rows the module that registers them today builds, byte for byte: the script hash, each RVA, each prologue
//      byte, the length and the name. The old module's constants come from its header; its names are the string literals of its
//      Register() (src/runtime/combat/team_ready.cpp), copied here, because Register() installs them and a test cannot read them back.
//   2. The rows call what they name: each row's detour is the function the rule answers through, each original is the variable
//      the table fills, and the field accessor masks a demo read only inside a shouldexecute, for the demo field's id only.
// Nothing is installed: the table is read, not handed to the script hook table.

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

#include "runtime/combat/bindings/team_ready.cpp"
#include "runtime/combat/team_ready.h"

namespace {

namespace b = binding_team_ready;
namespace old = nevr_combat::team_ready;

// ---- named values ----------------------------------------------------------------------------------------------------------------
constexpr std::size_t kHookRows = 4;
constexpr std::size_t kSlotRows = 1;
constexpr std::uint32_t kDemoField = 0x1234abcdU;  // the demo account's field id, as the image holds it
constexpr std::uint32_t kOtherField = kDemoField + 1U;
constexpr std::uint64_t kHighDword = std::uint64_t{0x77} << 32;
constexpr std::size_t kImagePadding = 16;
constexpr std::uint8_t kEngineWrote = 1;   // what the fake engine writes to the output
constexpr std::uint64_t kEngineResult = 0x5e;
constexpr std::uint64_t kShouldResult = 0x1;

// The names of the four rows and the slot as the old module's Register() logs and tags them (its string literals).
constexpr const char kOldBlueValueName[] = "team ready: blue value (always true)";
constexpr const char kOldRedValueName[] = "team ready: red value (always true)";
constexpr const char kOldBlueShouldName[] = "team ready: blue shouldexecute (demo senders count)";
constexpr const char kOldRedShouldName[] = "team ready: red shouldexecute (demo senders count)";
constexpr const char kOldSlotName[] =
    "team ready: field accessor (a demo sender reads as not a demo inside the shouldexecutes)";

// What the fake engine accessor records, each in its own variable.
struct EngineRecord {
  int calls = 0;
  void* ctx = nullptr;
  std::uint64_t field = 0;
  void* out = nullptr;
};
EngineRecord g_engine;

std::uint64_t FakeEngine(void* ctx, std::uint64_t field, void* out) {
  ++g_engine.calls;
  g_engine.ctx = ctx;
  g_engine.field = field;
  g_engine.out = out;
  if (out != nullptr) *static_cast<std::uint8_t*>(out) = kEngineWrote;
  return kEngineResult;
}

// What a fake shouldexecute records: the nesting depth the scope had while it ran.
int g_depth_inside_should = -1;
std::uint64_t FakeShouldExecute(void*) {
  g_depth_inside_should = b::t_should_execute;
  return kShouldResult;
}

// A request a fake shouldexecute carries to the accessor, so the test controls the field and the output.
struct Request {
  std::uint64_t field = 0;
  void* out = nullptr;
};
std::uint64_t ShouldReadField(void* ctx) {
  const auto* request = static_cast<const Request*>(ctx);
  return b::Accessor(ctx, request->field, request->out);
}

class TeamReadyBinding : public ::testing::Test {
 protected:
  void SetUp() override {
    g_engine = EngineRecord{};
    g_depth_inside_should = -1;
    b::g_accessor = reinterpret_cast<void*>(&FakeEngine);
    b::g_blue_should = &FakeShouldExecute;
    b::g_red_should = &FakeShouldExecute;
    image_.assign(old::kDemoFieldIdRva + sizeof(std::uint32_t) + kImagePadding, 0);
    std::memcpy(image_.data() + old::kDemoFieldIdRva, &kDemoField, sizeof kDemoField);
    b::g_module.store(image_.data());
  }
  void TearDown() override {
    b::g_module.store(nullptr);
    b::g_accessor = nullptr;
    b::g_blue_should = nullptr;
    b::g_red_should = nullptr;
  }
  std::vector<std::uint8_t> image_;  // the script's image: the demo field's id sits at its RVA, the rest is zero
};

// ---- the rows against the old module -----------------------------------------------------------------------------------------------

TEST_F(TeamReadyBinding, RowCountsAreTheOldModulesFourHooksAndOneSlot) {
  const b::Table table = b::Rows();
  EXPECT_EQ(table.hook_count, kHookRows);
  EXPECT_EQ(table.slot_count, kSlotRows);
}

struct OldHookRow {
  std::uint32_t rva;
  const std::uint8_t* prologue;
  std::size_t prologue_bytes;
  const char* name;
  void* detour;
  void** original;
};

TEST_F(TeamReadyBinding, EveryHookRowIsTheOldRowByteForByte) {
  const b::Table table = b::Rows();
  ASSERT_EQ(table.hook_count, kHookRows);
  const OldHookRow old_rows[kHookRows] = {
      {old::kBlueValueRva, old::kValuePrologue, sizeof old::kValuePrologue, kOldBlueValueName,
       reinterpret_cast<void*>(&b::ValueTrue), reinterpret_cast<void**>(&b::g_blue_value)},
      {old::kRedValueRva, old::kValuePrologue, sizeof old::kValuePrologue, kOldRedValueName,
       reinterpret_cast<void*>(&b::ValueTrue), reinterpret_cast<void**>(&b::g_red_value)},
      {old::kBlueShouldExecuteRva, old::kShouldExecutePrologue, sizeof old::kShouldExecutePrologue, kOldBlueShouldName,
       reinterpret_cast<void*>(&b::BlueShouldExecute), reinterpret_cast<void**>(&b::g_blue_should)},
      {old::kRedShouldExecuteRva, old::kShouldExecutePrologue, sizeof old::kShouldExecutePrologue, kOldRedShouldName,
       reinterpret_cast<void*>(&b::RedShouldExecute), reinterpret_cast<void**>(&b::g_red_should)},
  };
  for (std::size_t i = 0; i < kHookRows; ++i) {
    SCOPED_TRACE(i);
    const nevr_script_hooks::Hook& row = table.hooks[i];
    EXPECT_EQ(row.script, old::kScript);
    EXPECT_EQ(row.rva, old_rows[i].rva);
    ASSERT_EQ(row.expected_len, old_rows[i].prologue_bytes);
    EXPECT_EQ(0, std::memcmp(row.expected, old_rows[i].prologue, old_rows[i].prologue_bytes));
    EXPECT_STREQ(row.name, old_rows[i].name);
    EXPECT_EQ(row.detour, old_rows[i].detour) << "the detour is the function the row names";
    EXPECT_EQ(row.original, old_rows[i].original) << "the original is the variable the table fills";
  }
}

TEST_F(TeamReadyBinding, TheSlotRowIsTheOldSlotByteForByte) {
  const b::Table table = b::Rows();
  ASSERT_EQ(table.slot_count, kSlotRows);
  const nevr_script_hooks::Slot& slot = table.slots[0];
  EXPECT_EQ(slot.script, old::kScript);
  EXPECT_EQ(slot.rva, old::kAccessorSlotRva);
  EXPECT_EQ(slot.replacement, reinterpret_cast<void*>(&b::Accessor));
  EXPECT_EQ(slot.original, reinterpret_cast<void**>(&b::g_accessor));
  EXPECT_EQ(slot.module, &b::g_module);
  EXPECT_STREQ(slot.name, kOldSlotName);
}

// ---- the rows' behaviour ----------------------------------------------------------------------------------------------------------

TEST_F(TeamReadyBinding, TheValueRowsAnswerTrue) {
  EXPECT_TRUE(b::ValueTrue(nullptr));
}

TEST_F(TeamReadyBinding, AShouldExecuteRunsItsOriginalInsideTheScopeAndUnwindsIt) {
  EXPECT_EQ(b::t_should_execute, 0);
  const std::uint64_t result = b::BlueShouldExecute(nullptr);
  EXPECT_EQ(result, kShouldResult) << "the detour answers what the original answered";
  EXPECT_EQ(g_depth_inside_should, 1) << "the original ran inside the scope";
  EXPECT_EQ(b::t_should_execute, 0) << "the scope unwound when the detour returned";
}

TEST_F(TeamReadyBinding, TheRedShouldExecuteOpensTheSameScope) {
  EXPECT_EQ(b::RedShouldExecute(nullptr), kShouldResult);
  EXPECT_EQ(g_depth_inside_should, 1);
  EXPECT_EQ(b::t_should_execute, 0);
}

TEST_F(TeamReadyBinding, OutsideAShouldExecuteTheAccessorPassesTheDemoFieldThrough) {
  std::uint8_t out = 0;
  const std::uint64_t result = b::Accessor(&out, kDemoField, &out);
  EXPECT_EQ(result, kEngineResult);
  EXPECT_EQ(g_engine.calls, 1);
  EXPECT_EQ(out, kEngineWrote) << "the engine's value stands outside a shouldexecute";
}

TEST_F(TeamReadyBinding, InsideAShouldExecuteTheDemoFieldReadsAsNotADemo) {
  std::uint8_t out = 0;
  Request request{kDemoField, &out};
  b::g_blue_should = &ShouldReadField;
  EXPECT_EQ(b::BlueShouldExecute(&request), kEngineResult) << "the shouldexecute answers the accessor's value";
  EXPECT_EQ(g_engine.calls, 1);
  EXPECT_EQ(g_engine.field, kDemoField);
  EXPECT_EQ(out, 0) << "the demo read is answered 'not a demo' inside the shouldexecute";
}

TEST_F(TeamReadyBinding, InsideAShouldExecuteOnlyTheDemoFieldIsMasked) {
  std::uint8_t out = 0;
  Request other{kOtherField, &out};
  b::g_blue_should = &ShouldReadField;
  b::BlueShouldExecute(&other);
  EXPECT_EQ(g_engine.calls, 1);
  EXPECT_EQ(out, kEngineWrote) << "a field other than the demo field keeps the engine's value";
}

TEST_F(TeamReadyBinding, TheDemoFieldIsComparedByItsLowDword) {
  std::uint8_t out = 0;
  Request request{kHighDword | kDemoField, &out};
  b::g_blue_should = &ShouldReadField;
  b::BlueShouldExecute(&request);
  EXPECT_EQ(out, 0) << "the high dword does not change which field it is";
}

TEST_F(TeamReadyBinding, AMissingOutputIsNotWritten) {
  b::g_blue_should = &ShouldReadField;
  Request request{kDemoField, nullptr};
  b::BlueShouldExecute(&request);
  EXPECT_EQ(g_engine.calls, 1);
  EXPECT_EQ(g_engine.out, nullptr);
}

TEST_F(TeamReadyBinding, TheDemoIdIsReadFromTheImageAtItsRva) {
  // A different id in the image, at the RVA, changes which field is the demo field: the read is from the image, not a constant.
  constexpr std::uint32_t kOtherDemo = 0x0badf00dU;
  std::memcpy(image_.data() + old::kDemoFieldIdRva, &kOtherDemo, sizeof kOtherDemo);
  std::uint8_t out = 0;
  Request demo{kOtherDemo, &out};
  b::g_blue_should = &ShouldReadField;
  b::BlueShouldExecute(&demo);
  EXPECT_EQ(out, 0);
  std::uint8_t kept = 0;
  Request old_demo{kDemoField, &kept};
  b::BlueShouldExecute(&old_demo);
  EXPECT_EQ(kept, kEngineWrote) << "the id the image held before is no longer the demo field";
}

}  // namespace
