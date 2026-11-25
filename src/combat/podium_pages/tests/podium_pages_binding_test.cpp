// The PC binding's seven plan rows (src/runtime/combat/bindings/podium_pages.cpp) against the port's row plan (kRowSpecs in
// src/combat/podium_pages/podium_pages_rules.h) and against the detour and stock slot the old registration
// (src/runtime/combat/podium_pages.cpp, Rows()) pairs with each row, in its order. The old file builds its rows from the same kRowSpecs,
// so a binding row equal to the plan row of its index, with the old pairing's detour and slot, is the old registration's row. The old
// file itself is not compiled here: it includes windows.h for GetModuleHandleW, which this host test does not build.
#include "runtime/combat/bindings/podium_pages.cpp"

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>

// The binding's TEAM READY row logs one line per press taken. A test has no host log, so Log() is a no-op here.
VOID Log(EchoVR::LogLevel /*level*/, const CHAR* /*format*/, ...) {}

namespace {

namespace pp = nevr_combat::podium_pages;
namespace bp = binding_podium_pages;

// The detour and the stock slot the old registration pairs with one plan row.
struct Pairing {
  void* detour;
  void** stock;
};

// The old registration's pairing, in the plan's row order (RESTART, MENU1, RULES, ENABLE, MATCH, ALIGN, TEAM READY).
std::array<Pairing, pp::kRowCount> OldFilePairings() {
  return {{{reinterpret_cast<void*>(&bp::RestartHook), reinterpret_cast<void**>(&bp::g_restart)},
            {reinterpret_cast<void*>(&bp::Menu1Hook), reinterpret_cast<void**>(&bp::g_menu1)},
            {reinterpret_cast<void*>(&bp::RulesHook), reinterpret_cast<void**>(&bp::g_rules)},
            {reinterpret_cast<void*>(&bp::EnableHook), reinterpret_cast<void**>(&bp::g_enable)},
            {reinterpret_cast<void*>(&bp::MatchHook), reinterpret_cast<void**>(&bp::g_match)},
            {reinterpret_cast<void*>(&bp::AlignHook), &bp::g_alignStock},
            {reinterpret_cast<void*>(&bp::TeamReadyHook), reinterpret_cast<void**>(&bp::g_teamReady)}}};
}

TEST(PodiumPagesBinding, EachRowIsThePlanRowOfItsIndex) {
  nevr_script_hooks::Hook out[pp::kRowCount] = {};
  bp::Rows(out);
  for (std::size_t i = 0; i < pp::kRowCount; ++i) {
    SCOPED_TRACE(pp::kRowSpecs[i].name);
    EXPECT_EQ(out[i].script, pp::kScript);
    EXPECT_EQ(out[i].rva, pp::kRowSpecs[i].rva);
    EXPECT_EQ(out[i].expected, pp::kRowSpecs[i].bytes);
    EXPECT_EQ(out[i].expected_len, pp::kRowSpecs[i].size);
    EXPECT_STREQ(out[i].name, pp::kRowSpecs[i].name);
  }
}

TEST(PodiumPagesBinding, EachRowHasTheDetourAndSlotOfTheOldRegistration) {
  nevr_script_hooks::Hook out[pp::kRowCount] = {};
  bp::Rows(out);
  const std::array<Pairing, pp::kRowCount> old = OldFilePairings();
  for (std::size_t i = 0; i < pp::kRowCount; ++i) {
    SCOPED_TRACE(pp::kRowSpecs[i].name);
    EXPECT_EQ(out[i].detour, old[i].detour);
    EXPECT_EQ(out[i].original, old[i].stock);
  }
}

}  // namespace
