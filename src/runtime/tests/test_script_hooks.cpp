// #600: the per-script hook table (runtime/hook/script_hooks.h) and the CScriptResource load/free wraps
// (runtime/hook/script_resource_hook.h), through MinHook and PatchDetour, against fake images.
//
// A fake script is one RWX allocation: at its function's RVA a prologue (`mov [rsp+8],rbx`) then `mov eax,1; ret`, so
// a call returns 1 stock and the detour's value once hooked. The fake game image carries the two CScriptResource
// functions at their real RVAs with their real first bytes and a short body, so the production wraps run around them.
//
// NOT shown by these tests: that the shipped echovr.exe loads and frees scripts through these two functions in a run
// (the PR's live run shows the load and free lines), and any real script's bytes.

#include <gtest/gtest.h>

#include <winsock2.h>
#include <windows.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <sstream>
#include <string>
#include <vector>

#include <MinHook.h>

#include "core/hooking.h"
#include "core/logging.h"
#include "runtime/combat/capture_scores.h"
#include "runtime/combat/capture_time.h"
#include "runtime/combat/bindings/drone_script_surface.h"
#include "runtime/combat/podium_pages.h"
#include "runtime/combat/point_rate.h"
#include "runtime/combat/script_guard.h"
#include "runtime/combat/bindings/station_cells_entry.h"
#include "runtime/combat/unlock_time.h"
#include "runtime/hook/hook_guard.h"
#include "runtime/hook/script_hook_calls.h"
#include "runtime/hook/script_hooks.h"
#include "runtime/hook/script_resource_hook.h"

// The announcer callouts' binding (src/runtime/combat/bindings/announcer_callouts.cpp, linked into this test) has no header
// (cmake/NevrRuntimeBindings.cmake): its one entry this test calls is declared here.
namespace nevr_combat::binding_announcer_callouts {
void Register();
}  // namespace nevr_combat::binding_announcer_callouts

// The shared magazine's binding (src/runtime/combat/bindings/shared_magazine.cpp, linked into this test) has no header either.
namespace nevr_combat::binding_shared_magazine {
void Register();
void ResetForTest();
}  // namespace nevr_combat::binding_shared_magazine
// The DOT FIELD binding (src/runtime/combat/bindings/dot_script.cpp, linked into this test) has no header either.
namespace nevr_combat::binding_dot_script {
void Register();
void ResetForTest();
}  // namespace nevr_combat::binding_dot_script

namespace {

namespace sh = nevr_script_hooks;
namespace srh = nevr_script_resource_hook;

std::vector<std::string> g_logged;
std::vector<EchoVR::LogLevel> g_levels;
void CaptureLog(EchoVR::LogLevel level, const CHAR* message) {
  g_levels.push_back(level);
  g_logged.push_back(message);
}
int Count(const char* needle, EchoVR::LogLevel level) {
  int n = 0;
  for (std::size_t i = 0; i < g_logged.size(); ++i) {
    if (g_levels[i] == level && g_logged[i].find(needle) != std::string::npos) ++n;
  }
  return n;
}

using Fn = int (*)();

constexpr std::uint8_t kPrologue[] = {0x48, 0x89, 0x5c, 0x24, 0x08};  // mov [rsp+8], rbx
constexpr std::uint8_t kBody[] = {0xb8, 0x01, 0x00, 0x00, 0x00, 0xc3};   // mov eax, 1; ret
constexpr std::uint8_t kOther[] = {0x48, 0x89, 0x6c, 0x24, 0x08};     // mov [rsp+8], rbp: not what a row expects
constexpr std::uint32_t kRvaA = 0x100;
constexpr std::uint32_t kRvaB = 0x200;
constexpr std::uint64_t kScript = 0x97d0806e6ea89130ULL;

Fn g_origA = nullptr;
Fn g_origB = nullptr;
int DetourA() { return 10 + g_origA(); }
int DetourB() { return 20 + g_origB(); }

// A fake script image: one committed page with two functions, and a reserved page after it that is not committed.
struct FakeScript {
  std::uint8_t* base = nullptr;
  FakeScript() {
    base = static_cast<std::uint8_t*>(VirtualAlloc(nullptr, 0x2000, MEM_RESERVE, PAGE_NOACCESS));
    VirtualAlloc(base, 0x1000, MEM_COMMIT, PAGE_EXECUTE_READWRITE);
    for (std::uint32_t rva : {kRvaA, kRvaB}) {
      std::memcpy(base + rva, kPrologue, sizeof kPrologue);
      std::memcpy(base + rva + sizeof kPrologue, kBody, sizeof kBody);
    }
  }
  ~FakeScript() {
    MH_RemoveHook(base + kRvaA);
    MH_RemoveHook(base + kRvaB);
    VirtualFree(base, 0, MEM_RELEASE);
  }
  int Call(std::uint32_t rva) const { return reinterpret_cast<Fn>(base + rva)(); }
};

sh::Hook Row(std::uint32_t rva, const std::uint8_t* expected, void* detour, Fn* original, const char* name) {
  return sh::Hook{kScript, rva, expected, sizeof kPrologue, detour, reinterpret_cast<void**>(original), name};
}

class ScriptHooks : public ::testing::Test {
 protected:
  void SetUp() override {
    ASSERT_TRUE(nevr_hooking::Initialize());
    nevr_hook_guard::ResetForTest();
    sh::ResetForTest();
    g_logged.clear();
    g_levels.clear();
    SetBootLogSink(&CaptureLog);
  }
  void TearDown() override {
    sh::ResetForTest();
    SetBootLogSink(nullptr);
  }
  FakeScript s_;
};

TEST_F(ScriptHooks, AScriptIsHookedWhenItLoadsAndUnhookedBeforeItIsFreed) {
  const sh::Hook rows[] = {Row(kRvaA, kPrologue, reinterpret_cast<void*>(&DetourA), &g_origA, "test A"),
                           Row(kRvaB, kPrologue, reinterpret_cast<void*>(&DetourB), &g_origB, "test B")};
  sh::Register(rows, 2);
  EXPECT_EQ(s_.Call(kRvaA), 1);
  sh::OnLoaded(kScript, s_.base);
  EXPECT_EQ(s_.Call(kRvaA), 11) << "the detour runs and reaches the original through the trampoline";
  EXPECT_EQ(s_.Call(kRvaB), 21);
  EXPECT_EQ(sh::HookedModules(), 1u);
  EXPECT_EQ(Count("script hooks installed script=97d0806e6ea89130", EchoVR::LogLevel::Info), 1);
  EXPECT_EQ(Count("hooks=2", EchoVR::LogLevel::Info), 1);

  sh::OnUnloading(kScript, s_.base);
  EXPECT_EQ(s_.Call(kRvaA), 1) << "the game's bytes are back before the free";
  EXPECT_EQ(s_.Call(kRvaB), 1);
  EXPECT_EQ(sh::LoadedModules(), 0u);
  EXPECT_EQ(Count("script hooks removed script=97d0806e6ea89130", EchoVR::LogLevel::Info), 1);

  // Loaded again (a level change): hooked again.
  sh::OnLoaded(kScript, s_.base);
  EXPECT_EQ(s_.Call(kRvaA), 11);
  sh::OnUnloading(kScript, s_.base);
  EXPECT_EQ(s_.Call(kRvaA), 1);
}

TEST_F(ScriptHooks, OneRowWhoseBytesDifferRefusesTheWholeScript) {
  const sh::Hook rows[] = {Row(kRvaA, kPrologue, reinterpret_cast<void*>(&DetourA), &g_origA, "test A"),
                           Row(kRvaB, kOther, reinterpret_cast<void*>(&DetourB), &g_origB, "test B")};
  sh::Register(rows, 2);
  sh::OnLoaded(kScript, s_.base);
  EXPECT_EQ(s_.Call(kRvaA), 1) << "the row whose bytes match is not installed either";
  EXPECT_EQ(s_.Call(kRvaB), 1);
  EXPECT_EQ(sh::HookedModules(), 0u);
  EXPECT_EQ(Count("hook not installed script=97d0806e6ea89130 name=\"test B\" rva=0x200", EchoVR::LogLevel::Warning), 1);
  EXPECT_EQ(Count("expected=48896c2408 actual=48895c2408", EchoVR::LogLevel::Warning), 1);
  EXPECT_EQ(Count("script hooks refused script=97d0806e6ea89130", EchoVR::LogLevel::Warning), 1);
  EXPECT_EQ(Count("mismatched=1", EchoVR::LogLevel::Warning), 1);
  sh::OnUnloading(kScript, s_.base);
  EXPECT_EQ(sh::LoadedModules(), 0u);
}

TEST_F(ScriptHooks, APinIsCheckedWithTheRowsAndNeverInstalled) {
  const sh::Hook rows[] = {Row(kRvaA, kPrologue, reinterpret_cast<void*>(&DetourA), &g_origA, "test A"),
                           Row(kRvaB, kPrologue, nullptr, nullptr, "pin B")};
  sh::Register(rows, 2);
  sh::OnLoaded(kScript, s_.base);
  EXPECT_EQ(s_.Call(kRvaA), 11);
  EXPECT_EQ(s_.Call(kRvaB), 1) << "nothing is installed at a pin";
  EXPECT_EQ(Count("hooks=1 slots=0 pins=1", EchoVR::LogLevel::Info), 1);
  sh::OnUnloading(kScript, s_.base);
  EXPECT_EQ(s_.Call(kRvaA), 1);
  EXPECT_EQ(Count("script hooks removed script=97d0806e6ea89130 base=", EchoVR::LogLevel::Info), 1);
}

TEST_F(ScriptHooks, APinWhoseBytesDifferRefusesTheWholeScript) {
  const sh::Hook rows[] = {Row(kRvaA, kPrologue, reinterpret_cast<void*>(&DetourA), &g_origA, "test A"),
                           Row(kRvaB, kOther, nullptr, nullptr, "pin B")};
  sh::Register(rows, 2);
  sh::OnLoaded(kScript, s_.base);
  EXPECT_EQ(s_.Call(kRvaA), 1) << "the hook is not installed: the code it depends on is not the one it was written for";
  EXPECT_EQ(Count("hook not installed script=97d0806e6ea89130 name=\"pin B\"", EchoVR::LogLevel::Warning), 1);
  EXPECT_EQ(Count("script hooks refused script=97d0806e6ea89130", EchoVR::LogLevel::Warning), 1);
  sh::OnUnloading(kScript, s_.base);
}

// ADR 0039: one owner per hooked function. MinHook refuses a second detour at one address, which takes the whole script
// back to stock (V12: no chain exists on PC), so Register refuses the second row at registration and the first stays.
TEST_F(ScriptHooks, ASecondTableAtOneScriptAndRvaIsRefusedAndTheFirstOwnerKeepsTheFunction) {
  const sh::Hook first[] = {Row(kRvaA, kPrologue, reinterpret_cast<void*>(&DetourA), &g_origA, "owner one")};
  const sh::Hook second[] = {Row(kRvaA, kPrologue, reinterpret_cast<void*>(&DetourB), &g_origB, "owner two"),
                             Row(kRvaB, kPrologue, reinterpret_cast<void*>(&DetourB), &g_origB, "owner two other")};
  g_origB = nullptr;
  sh::Register(first, 1);
  sh::Register(second, 2);
  EXPECT_EQ(Count("hook row refused script=97d0806e6ea89130 rva=0x100 name=\"owner two\" owner=\"owner one\" (one owner "
                  "per hooked function, ADR 0039",
                  EchoVR::LogLevel::Warning),
            1);
  sh::OnLoaded(kScript, s_.base);
  EXPECT_EQ(Count("script hooks refused", EchoVR::LogLevel::Warning), 0) << "the script is not taken back to stock";
  EXPECT_EQ(Count("script hooks installed script=97d0806e6ea89130", EchoVR::LogLevel::Info), 1);
  EXPECT_EQ(Count("hooks=2", EchoVR::LogLevel::Info), 1) << "the first owner's row and the second table's other row";
  EXPECT_EQ(s_.Call(kRvaA), 11) << "the first owner's detour runs";
  EXPECT_EQ(s_.Call(kRvaB), 21) << "the second table's row at another function is kept";
  sh::OnUnloading(kScript, s_.base);
  EXPECT_EQ(s_.Call(kRvaA), 1);
}

TEST_F(ScriptHooks, ADuplicateInsideOneTableIsRefusedToo) {
  const sh::Hook rows[] = {Row(kRvaA, kPrologue, reinterpret_cast<void*>(&DetourA), &g_origA, "first"),
                           Row(kRvaA, kPrologue, reinterpret_cast<void*>(&DetourB), &g_origB, "again")};
  sh::Register(rows, 2);
  EXPECT_EQ(Count("name=\"again\" owner=\"first\"", EchoVR::LogLevel::Warning), 1);
  sh::OnLoaded(kScript, s_.base);
  EXPECT_EQ(s_.Call(kRvaA), 11);
  sh::OnUnloading(kScript, s_.base);
}

TEST_F(ScriptHooks, TheSameRvaInAnotherScriptIsAnotherFunction) {
  sh::Hook other = Row(kRvaA, kPrologue, reinterpret_cast<void*>(&DetourB), &g_origB, "other script");
  other.script = kScript + 1;
  const sh::Hook first[] = {Row(kRvaA, kPrologue, reinterpret_cast<void*>(&DetourA), &g_origA, "owner one")};
  sh::Register(first, 1);
  sh::Register(&other, 1);
  EXPECT_EQ(Count("hook row refused", EchoVR::LogLevel::Warning), 0);
}

TEST_F(ScriptHooks, ASecondSlotAtOneScriptAndRvaIsRefused) {
  static void* r1 = nullptr;
  static void* r2 = nullptr;
  static std::atomic<void*> m1{nullptr};
  static std::atomic<void*> m2{nullptr};
  const sh::Slot slots[] = {sh::Slot{kScript, 0x300, reinterpret_cast<void*>(&DetourA), &r1, &m1, "slot owner one"},
                            sh::Slot{kScript, 0x300, reinterpret_cast<void*>(&DetourB), &r2, &m2, "slot owner two"}};
  sh::Register(slots, 2);
  EXPECT_EQ(Count("hook row refused script=97d0806e6ea89130 rva=0x300 name=\"slot owner two\" owner=\"slot owner one\"",
                  EchoVR::LogLevel::Warning),
            1);
}

// Every table the runtime registers, registered together as combat.cpp does: none is refused for sharing a function.
TEST_F(ScriptHooks, EveryProductionTableTogetherRefusesNothing) {
  namespace c = nevr_combat;
  static volatile std::uint8_t mailbox[0x40] = {};
  static volatile std::uint64_t equip_cell = 0;
  ::nevr_combat::binding_drone_script::RegisterHooks();
  c::script_guard::ResetForTest();
  c::script_guard::Register(&equip_cell, false);
  ::nevr_combat::binding_dot_script::ResetForTest();
  ::nevr_combat::binding_dot_script::Register();
  ::nevr_combat::binding_shared_magazine::ResetForTest();
  ::nevr_combat::binding_shared_magazine::Register();
  nevr_combat::binding_announcer_callouts::Register();
  c::point_rate::ResetForTest();
  c::point_rate::Register(mailbox);
  c::capture_scores::ResetForTest();
  c::capture_scores::Register(mailbox);
  c::capture_time::ResetForTest();
  c::capture_time::Register(mailbox);
  c::unlock_time::ResetForTest();
  c::unlock_time::Register(mailbox);
  nevr_combat::binding_station_cells::ResetForTest();
  nevr_combat::binding_station_cells::Register();
  c::podium_pages::ResetForTest();
  c::podium_pages::Register();
  EXPECT_EQ(Count("hook row refused", EchoVR::LogLevel::Warning), 0)
      << "two production tables hook one (script, rva): one of them must give the function up";
  EXPECT_EQ(Count("registered", EchoVR::LogLevel::Info), 10) << "all ten modules that log a registration ran";
}

TEST_F(ScriptHooks, TheLoadedBaseIsKnownFromTheLoadToTheLastFree) {
  EXPECT_EQ(sh::LoadedBase(kScript), nullptr);
  sh::OnLoaded(kScript, s_.base);
  EXPECT_EQ(sh::LoadedBase(kScript), s_.base) << "a script with no rows is known too";
  EXPECT_EQ(sh::LoadedBase(kScript + 1), nullptr);
  sh::OnLoaded(kScript, s_.base);
  sh::OnUnloading(kScript, s_.base);
  EXPECT_EQ(sh::LoadedBase(kScript), s_.base) << "one reference is left";
  sh::OnUnloading(kScript, s_.base);
  EXPECT_EQ(sh::LoadedBase(kScript), nullptr);
}

TEST_F(ScriptHooks, ARowPastTheImageIsRefusedNotRead) {
  const sh::Hook rows[] = {Row(0x1800, kPrologue, reinterpret_cast<void*>(&DetourA), &g_origA, "past the image")};
  sh::Register(rows, 1);
  sh::OnLoaded(kScript, s_.base);
  EXPECT_EQ(sh::HookedModules(), 0u);
  EXPECT_EQ(Count("actual=unreadable", EchoVR::LogLevel::Warning), 1);
}

TEST_F(ScriptHooks, AModuleLoadedTwiceIsUnhookedWhenTheLastReferenceGoes) {
  const sh::Hook rows[] = {Row(kRvaA, kPrologue, reinterpret_cast<void*>(&DetourA), &g_origA, "test A")};
  sh::Register(rows, 1);
  sh::OnLoaded(kScript, s_.base);
  sh::OnLoaded(kScript, s_.base);
  EXPECT_EQ(Count("script hooks installed", EchoVR::LogLevel::Info), 1) << "hooked once";
  sh::OnUnloading(kScript, s_.base);
  EXPECT_EQ(s_.Call(kRvaA), 11) << "one reference is still loaded";
  sh::OnUnloading(kScript, s_.base);
  EXPECT_EQ(s_.Call(kRvaA), 1);
}

TEST_F(ScriptHooks, AHookThatFailsToInstallTakesBackTheOnesBeforeIt) {
  // Another module already detours B (MinHook refuses a second hook at one address): A goes in, B fails, A comes out.
  static Fn s_taken = nullptr;
  ASSERT_EQ(MH_CreateHook(s_.base + kRvaB, reinterpret_cast<void*>(&DetourB), reinterpret_cast<void**>(&s_taken)), MH_OK);
  const sh::Hook rows[] = {Row(kRvaA, kPrologue, reinterpret_cast<void*>(&DetourA), &g_origA, "test A"),
                           Row(kRvaB, kPrologue, reinterpret_cast<void*>(&DetourB), &g_origB, "test B")};
  sh::Register(rows, 2);
  sh::OnLoaded(kScript, s_.base);
  EXPECT_EQ(s_.Call(kRvaA), 1) << "A was taken back";
  EXPECT_EQ(sh::HookedModules(), 0u);
  EXPECT_EQ(Count("script hooks refused script=97d0806e6ea89130", EchoVR::LogLevel::Warning), 1);
  EXPECT_EQ(Count("failed=\"test B\"", EchoVR::LogLevel::Warning), 1);
}

// ADR 0034 rule 1 (#2820): a Slot row is written and put back through PatchSlot and PatchSlotRetire, so HookGuard holds
// its word. The slots are words in the fake script's page; the engine's functions are functions of this test executable,
// which is the game image the table's check accepts. Nothing here calls a slot.
constexpr std::uint32_t kSlotRvaA = 0x300;
constexpr std::uint32_t kSlotRvaB = 0x308;
constexpr int kEngineAResult = 1;
constexpr int kEngineBResult = 2;
constexpr int kReplacementAResult = 3;
constexpr int kReplacementBResult = 4;
int EngineA() { return kEngineAResult; }
int EngineB() { return kEngineBResult; }
int ReplacementA() { return kReplacementAResult; }
int ReplacementB() { return kReplacementBResult; }
void* Word(Fn f) { return reinterpret_cast<void*>(f); }

std::string Hex0x(const void* p) {
  std::ostringstream out;
  out << "0x" << std::hex << std::uppercase << reinterpret_cast<std::uintptr_t>(p);
  return out.str();
}

std::string PointerText(const void* p) {
  char buf[32];
  std::snprintf(buf, sizeof buf, "%p", p);
  return buf;
}

// The whole line of the one record at `level` that contains `needle`: "" when there is none or more than one.
std::string OnlyLine(const char* needle, EchoVR::LogLevel level) {
  std::string found;
  int n = 0;
  for (std::size_t i = 0; i < g_logged.size(); ++i) {
    if (g_levels[i] == level && g_logged[i].find(needle) != std::string::npos) {
      found = g_logged[i];
      ++n;
    }
  }
  return n == 1 ? found : std::string();
}

class ScriptSlots : public ScriptHooks {
 protected:
  void SetUp() override {
    ScriptHooks::SetUp();
    original_a_ = nullptr;
    module_a_.store(nullptr);
    original_b_ = nullptr;
    module_b_.store(nullptr);
    PutWord(kSlotRvaA, Word(&EngineA));
    PutWord(kSlotRvaB, Word(&EngineB));
  }
  void PutWord(std::uint32_t rva, void* value) { *reinterpret_cast<void**>(s_.base + rva) = value; }
  void* SlotWord(std::uint32_t rva) const { return *reinterpret_cast<void**>(s_.base + rva); }
  void** SlotAddress(std::uint32_t rva) const { return reinterpret_cast<void**>(s_.base + rva); }
  sh::Slot RowA() { return sh::Slot{kScript, kSlotRvaA, Word(&ReplacementA), &original_a_, &module_a_, "slot A"}; }
  sh::Slot RowB() { return sh::Slot{kScript, kSlotRvaB, Word(&ReplacementB), &original_b_, &module_b_, "slot B"}; }

  void* original_a_ = nullptr;
  void* original_b_ = nullptr;
  std::atomic<void*> module_a_{nullptr};
  std::atomic<void*> module_b_{nullptr};
};

TEST_F(ScriptSlots, ASlotRowIsWrittenThroughTheManagerAndPutBackThroughIt) {
  const sh::Slot rows[] = {RowA()};
  sh::Register(rows, 1);
  sh::OnLoaded(kScript, s_.base);
  EXPECT_EQ(SlotWord(kSlotRvaA), Word(&ReplacementA)) << "the replacement is in the slot";
  EXPECT_EQ(original_a_, Word(&EngineA)) << "the engine's function is kept for the replacement to call";
  EXPECT_EQ(module_a_.load(), s_.base);
  EXPECT_EQ(nevr_hook_guard::RecordedCount(), 1) << "the manager holds the slot's word";
  EXPECT_STREQ(nevr_hook_guard::OwnerOf(SlotAddress(kSlotRvaA)), "slot A");
  EXPECT_EQ(nevr_hook_guard::VerifyAll("test:slot-row"), 0);
  EXPECT_EQ(Count("script hooks installed script=97d0806e6ea89130", EchoVR::LogLevel::Info), 1);
  EXPECT_EQ(Count("hooks=0 slots=1 pins=0", EchoVR::LogLevel::Info), 1);

  sh::OnUnloading(kScript, s_.base);
  EXPECT_EQ(SlotWord(kSlotRvaA), Word(&EngineA)) << "the engine's function is back before the free";
  EXPECT_EQ(module_a_.load(), nullptr);
  EXPECT_EQ(nevr_hook_guard::RecordedCount(), 0) << "the record went with the put-back";
  EXPECT_EQ(nevr_hook_guard::VerifyAll("test:slot-row-put-back"), 0) << "the put-back was reported as an overwrite";
  EXPECT_EQ(Count("slot not put back", EchoVR::LogLevel::Warning), 0);
}

// The slot changes after the table read it and before the write: the injection is the row's `module` word, which the
// table stores into between its read and its write, aimed at the slot's own word.
TEST_F(ScriptSlots, ASlotThatChangedBeforeTheWriteRefusesTheLoadAndTakesBackEverything) {
  sh::Slot rowB = RowB();
  rowB.module = reinterpret_cast<std::atomic<void*>*>(SlotAddress(kSlotRvaB));
  const sh::Hook detours[] = {Row(kRvaA, kPrologue, reinterpret_cast<void*>(&DetourA), &g_origA, "test A")};
  const sh::Slot slots[] = {RowA(), rowB};
  sh::Register(detours, 1);
  sh::Register(slots, 2);
  sh::OnLoaded(kScript, s_.base);

  const std::string refusal = "[NEVR.PATCH] slot hook refused name=slot B slot=" + Hex0x(SlotAddress(kSlotRvaB)) +
                              " expected=" + Hex0x(Word(&EngineB)) + " actual=" + Hex0x(s_.base) +
                              " owner=none reason=slot_changed; the slot does not hold the value the hook was written "
                              "against (owner=none: no hook of this runtime has recorded the slot, so it was rewritten "
                              "by something else or by a hook that has stored it and not yet recorded it), so nothing "
                              "was written and the hook is not installed";
  EXPECT_EQ(OnlyLine("slot hook refused", EchoVR::LogLevel::Warning), refusal);
  const std::string refused = "[NEVR.SCRIPT] script hooks refused script=97d0806e6ea89130 base=" +
                              PointerText(s_.base) +
                              " rows=3 failed=\"slot B\" (the hooks and slots this load had installed are removed; "
                              "the script runs stock)";
  EXPECT_EQ(OnlyLine("script hooks refused", EchoVR::LogLevel::Warning), refused);
  EXPECT_EQ(s_.Call(kRvaA), 1) << "the detour installed before the slots was taken back";
  EXPECT_EQ(SlotWord(kSlotRvaA), Word(&EngineA)) << "the slot written before the refused one was put back";
  EXPECT_EQ(module_a_.load(), nullptr);
  EXPECT_NE(SlotWord(kSlotRvaB), Word(&ReplacementB)) << "the refused slot was written";
  EXPECT_EQ(SlotWord(kSlotRvaB), nullptr) << "the refused row's module word was reset (here that word is the slot)";
  EXPECT_EQ(sh::LoadedBase(kScript), s_.base) << "the module is kept as loaded, with no hooks, until the game frees it";
  EXPECT_EQ(nevr_hook_guard::RecordedCount(), 0) << "no record is left for a slot that is not hooked";
  EXPECT_EQ(sh::HookedModules(), 0u);
  EXPECT_EQ(Count("script hooks installed", EchoVR::LogLevel::Info), 0);
  EXPECT_EQ(Count("slot not put back", EchoVR::LogLevel::Warning), 0) << "the put-back of the first slot was ours";
  sh::OnUnloading(kScript, s_.base);
  EXPECT_EQ(SlotWord(kSlotRvaA), Word(&EngineA));
}

TEST_F(ScriptSlots, ASlotRewrittenSinceTheLoadKeepsWhatItHoldsAndSaysSoOnce) {
  const sh::Slot rows[] = {RowA()};
  sh::Register(rows, 1);
  sh::OnLoaded(kScript, s_.base);
  void* const other = Word(&EngineB);
  PutWord(kSlotRvaA, other);
  sh::OnUnloading(kScript, s_.base);
  EXPECT_EQ(SlotWord(kSlotRvaA), other) << "only the replacement this table wrote is put back";
  EXPECT_EQ(module_a_.load(), nullptr);
  EXPECT_EQ(nevr_hook_guard::RecordedCount(), 0);
  const std::string kept = "[NEVR.PATCH] slot not put back name=slot A slot=" + Hex0x(SlotAddress(kSlotRvaA)) +
                           " found=" + Hex0x(other) + " ours=" + Hex0x(Word(&ReplacementA)) +
                           "; something else rewrote the slot, so it keeps what it holds";
  EXPECT_EQ(OnlyLine("slot not put back", EchoVR::LogLevel::Warning), kept) << "one line, the manager's, whole";
}

TEST_F(ScriptHooks, AnotherScriptIsNotHooked) {
  const sh::Hook rows[] = {Row(kRvaA, kPrologue, reinterpret_cast<void*>(&DetourA), &g_origA, "test A")};
  sh::Register(rows, 1);
  sh::OnLoaded(0x1234, s_.base);
  EXPECT_EQ(s_.Call(kRvaA), 1);
  EXPECT_EQ(sh::LoadedModules(), 1u);
  EXPECT_EQ(sh::HookedModules(), 0u);
  EXPECT_EQ(Count("script loaded script=0000000000001234", EchoVR::LogLevel::Debug), 1);
  sh::OnUnloading(0x1234, s_.base);
  EXPECT_EQ(Count("script freed script=0000000000001234", EchoVR::LogLevel::Debug), 1);
  EXPECT_EQ(sh::LoadedModules(), 0u);
}

// The CScriptResource wraps, around fake Load and free functions at their real RVAs in a fake game image.
class ScriptResourceHook : public ScriptHooks {
 protected:
  void SetUp() override {
    ScriptHooks::SetUp();
    srh::ResetForTest();
    image_ = static_cast<std::uint8_t*>(VirtualAlloc(nullptr, kImageBytes, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
    ASSERT_NE(image_, nullptr);
  }
  void TearDown() override {
    MH_RemoveHook(At(srh::kLoadVa));
    MH_RemoveHook(At(srh::kUnloadVa));
    srh::ResetForTest();
    VirtualFree(image_, 0, MEM_RELEASE);
    ScriptHooks::TearDown();
  }
  static constexpr std::size_t kImageBytes = 0x1300000;  // past the free function at 0x1412ece90
  std::uint8_t* At(std::uint64_t va) { return image_ + (va - 0x140000000ULL); }
  void PutStockFunctions() {
    // Load: its first 15 bytes (saves rbx, rsi, rdi), then `xor eax, eax; ret`: a load that succeeds.
    std::memcpy(At(srh::kLoadVa), srh::kLoadPrologue, sizeof srh::kLoadPrologue);
    const std::uint8_t load_tail[] = {0x31, 0xc0, 0xc3};
    std::memcpy(At(srh::kLoadVa) + sizeof srh::kLoadPrologue, load_tail, sizeof load_tail);
    // free: its first 13 bytes, then `mov qword [rbx+0x70], 0; add rsp, 0x20; pop rbx; ret`, as the game's clears it.
    std::memcpy(At(srh::kUnloadVa), srh::kUnloadPrologue, sizeof srh::kUnloadPrologue);
    const std::uint8_t free_tail[] = {0x48, 0xc7, 0x43, 0x70, 0, 0, 0, 0, 0x48, 0x83, 0xc4, 0x20, 0x5b, 0xc3};
    std::memcpy(At(srh::kUnloadVa) + sizeof srh::kUnloadPrologue, free_tail, sizeof free_tail);
  }
  std::uint8_t* image_ = nullptr;
};

struct FakeResource {
  std::uint8_t bytes[0x100] = {};
  FakeResource(std::uint64_t name, void* module) {
    std::memcpy(bytes + srh::kNameOffset, &name, sizeof name);
    std::memcpy(bytes + srh::kModuleOffset, &module, sizeof module);
  }
};

TEST_F(ScriptResourceHook, TheGamesLoadAndFreeHookAndUnhookTheScript) {
  PutStockFunctions();
  const sh::Hook rows[] = {Row(kRvaA, kPrologue, reinterpret_cast<void*>(&DetourA), &g_origA, "test A")};
  sh::Register(rows, 1);
  srh::Install(reinterpret_cast<std::uintptr_t>(image_));
  EXPECT_EQ(Count("script load hooks installed load_va=0x1412ebb50 free_va=0x1412ece90", EchoVR::LogLevel::Info), 1);

  FakeResource res(kScript, s_.base);
  using LoadFn = std::uint64_t (*)(void*);
  using FreeFn = void (*)(void*);
  EXPECT_EQ(reinterpret_cast<LoadFn>(At(srh::kLoadVa))(res.bytes), 0u) << "the game's Load runs and its result passes through";
  EXPECT_EQ(s_.Call(kRvaA), 11) << "hooked after the game's Load";
  reinterpret_cast<FreeFn>(At(srh::kUnloadVa))(res.bytes);
  EXPECT_EQ(s_.Call(kRvaA), 1) << "unhooked before the game's free";
  void* module = nullptr;
  std::memcpy(&module, res.bytes + srh::kModuleOffset, sizeof module);
  EXPECT_EQ(module, nullptr) << "the game's free ran after the wrap";
}

TEST_F(ScriptResourceHook, AGameWhoseBytesDifferGetsNeitherHook) {
  PutStockFunctions();
  At(srh::kUnloadVa)[0] = 0x90;
  srh::Install(reinterpret_cast<std::uintptr_t>(image_));
  EXPECT_EQ(Count("hook not installed name=\"CScriptResource free\" va=0x1412ece90 expected=4053", EchoVR::LogLevel::Warning), 1);
  EXPECT_EQ(Count("script load hooks not installed load_bytes=match free_bytes=differ", EchoVR::LogLevel::Warning), 1);
  EXPECT_EQ(std::memcmp(At(srh::kLoadVa), srh::kLoadPrologue, sizeof srh::kLoadPrologue), 0)
      << "the Load whose bytes match is not hooked either";
}

TEST_F(ScriptResourceHook, AFreeHookThatFailsTakesBackTheLoadHook) {
  PutStockFunctions();
  static void* s_taken = nullptr;
  ASSERT_EQ(MH_CreateHook(At(srh::kUnloadVa), reinterpret_cast<void*>(&DetourB), &s_taken), MH_OK);
  srh::Install(reinterpret_cast<std::uintptr_t>(image_));
  EXPECT_EQ(Count("script load hooks not installed load_bytes=match free_bytes=match", EchoVR::LogLevel::Warning), 1);
  EXPECT_EQ(std::memcmp(At(srh::kLoadVa), srh::kLoadPrologue, sizeof srh::kLoadPrologue), 0) << "the Load hook was removed";
}

TEST_F(ScriptResourceHook, AFailedLoadAndAnEmptyFreeTouchNoScript) {
  const sh::Hook rows[] = {Row(kRvaA, kPrologue, reinterpret_cast<void*>(&DetourA), &g_origA, "test A")};
  sh::Register(rows, 1);
  FakeResource res(kScript, s_.base);
  srh::AfterLoad(res.bytes, 1);
  EXPECT_EQ(s_.Call(kRvaA), 1);
  EXPECT_EQ(sh::LoadedModules(), 0u);
  FakeResource empty(kScript, nullptr);
  srh::AfterLoad(empty.bytes, 0);
  EXPECT_EQ(sh::LoadedModules(), 0u) << "a resource with no module holds nothing to hook";
  srh::BeforeUnload(empty.bytes);
  EXPECT_EQ(sh::LoadedModules(), 0u);
  EXPECT_EQ(Count("script", EchoVR::LogLevel::Debug), 0) << "an empty resource is not a script load or free";
  srh::AfterLoad(res.bytes, 0);
  EXPECT_EQ(s_.Call(kRvaA), 11);
  srh::BeforeUnload(res.bytes);
  EXPECT_EQ(s_.Call(kRvaA), 1);
}

#ifdef NEVR_MEASURE_SCRIPT_HOOKS
// The mingw-measure build (ADR 0037): a counted row reports its calls with the window's frames, and the first line names the word.
// There is no default-build case: a release build compiles the counter and the line away (script_hook_calls.h).
constexpr const char* kCountedRow = "test counted row";
int CountedDetour() {
  NEVR_SCRIPT_HOOK_CALL(kCountedRow);
  return 10 + g_origA();
}

TEST_F(ScriptHooks, ThreeCallsOfACountedRowReportCallsThreeWithTheWindowsFrames) {
  const sh::Hook rows[] = {Row(kRvaA, kPrologue, reinterpret_cast<void*>(&CountedDetour), &g_origA, kCountedRow)};
  sh::Register(rows, 1);
  sh::OnLoaded(kScript, s_.base);
  for (int i = 0; i < 3; ++i) EXPECT_EQ(s_.Call(kRvaA), 11) << "counting returns the original's result, changed only by the detour";
  std::vector<std::string> lines;
  nevr_script_hook_calls::ReportWindow(nevr_script_hook_calls::Global(), 600,
                                       [&lines](const char* line) { lines.emplace_back(line); });
  ASSERT_EQ(lines.size(), 1u);
  EXPECT_EQ(lines[0], "[NEVR.PERF] script_hook calls=3 frames=600 row=test counted row");
  lines.clear();
  nevr_script_hook_calls::ReportWindow(nevr_script_hook_calls::Global(), 600,
                                       [&lines](const char* line) { lines.emplace_back(line); });
  ASSERT_EQ(lines.size(), 1u);
  EXPECT_EQ(lines[0], "[NEVR.PERF] script_hook calls=0 frames=600 row=test counted row") << "the next window starts at 0";
  sh::OnUnloading(kScript, s_.base);
}

TEST(ScriptHookVariant, TheFirstLineNamesTheMeasurementWord) {
  const std::string line = nevr_build_variant::VariantLine();
  EXPECT_EQ(line, "[NEVR.PATCH] info; variant=script-hook-calls (a measurement build: never a release)");
  EXPECT_NE(line.find(nevr_build_variant::kScriptHookCallsWord), std::string::npos);
}
#endif

}  // namespace
