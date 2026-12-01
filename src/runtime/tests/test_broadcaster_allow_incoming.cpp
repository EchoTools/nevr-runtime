// P13 (#1774): the allow_incoming detour on CBroadcaster::Initialize.
//
// The pure rule (ForceAllowIncoming) is tested on its own. The detour itself is tested under MinHook on a stand-in
// with the game function's 15-parameter signature: the production BroadcasterInitializeHook is attached to the
// stand-in, and a call through the stand-in's address must reach the stand-in with bit 0 set, every stack argument
// unchanged, and the return value passed back. The install's prologue check and the server escalation are in
// mode_patches.cpp and are covered by tools/tests/test_broadcaster_allow_incoming_wiring.py.
//
// Mutants (one line each, run against this file):
//   M1 ForceAllowIncoming: drop `*mask |= kAllowIncomingBit`        -> PureRule and the detour test fail on bit 0.
//   M2 detour: forward `p15` as `0` in the call to the original     -> the detour test fails on the last stack argument.
//   M3 detour: `return OriginalBroadcasterInitialize(...)` -> `return 0` -> the detour test fails on the return value.
//   M4 detour: drop the `ForceAllowIncoming(mask)` call              -> the detour test fails on bit 0.
//   M5 ParseServerPort: drop the `value > kMaxServerPort` refusal    -> the 65536 and 99999999999 cases fail.
//   M6 ParseServerPort: drop the `value == 0` refusal                -> the "0" case fails.
//   M7 ResolveServerPort: the config value wins over the argument     -> the argument-wins case and the detour's argument case fail.
//   M8 detour: pass the game's port, ignoring the chosen server port -> the bind-port case and the detour's argument case fail.
//   M9 AttachStandInOnce: drop the static guard, so each case attaches again -> the second hook case fails on MH_ERROR_ALREADY_CREATED.

#include <gtest/gtest.h>

#include <winsock2.h>
#include <windows.h>

#include <cstdint>

#include "core/globals.h"
#include "core/hooking.h"
#include "runtime/patch/broadcaster_allow_incoming.h"
#include "runtime/server/broadcaster_config.h"

namespace {

using nevr_broadcaster_allow_incoming::BroadcasterInitializeFn;
using nevr_broadcaster_allow_incoming::BroadcasterInitializeHook;
using nevr_broadcaster_allow_incoming::OriginalBroadcasterInitialize;

// The game's own broadcaster port (netconfig_dedicatedserver.json), and the two ports the server-port tests set.
constexpr std::uint16_t kGamePort = 6792;
constexpr std::uint16_t kArgPort = 7000;
constexpr std::uint16_t kConfigPort = 7100;
constexpr std::uint16_t kMaxPort = 65535;

TEST(BroadcasterConfig, ForceAllowIncomingSetsBitZeroAndKeepsTheRest) {
  std::uint32_t mask = 0x0FFEu;  // bits 1-11 set, bit 0 clear
  EXPECT_TRUE(nevr_broadcaster_config::ForceAllowIncoming(&mask));
  EXPECT_EQ(mask, 0x0FFFu);

  std::uint32_t all = 0xFFFFFFFEu;
  EXPECT_TRUE(nevr_broadcaster_config::ForceAllowIncoming(&all));
  EXPECT_EQ(all, 0xFFFFFFFFu);
}

TEST(BroadcasterConfig, ForceAllowIncomingLeavesAMaskWithTheBitSetAlone) {
  std::uint32_t mask = 0x0807u;
  EXPECT_FALSE(nevr_broadcaster_config::ForceAllowIncoming(&mask));
  EXPECT_EQ(mask, 0x0807u);
}

TEST(BroadcasterConfig, ForceAllowIncomingLeavesANullMaskAlone) {
  EXPECT_FALSE(nevr_broadcaster_config::ForceAllowIncoming(nullptr));
}

// -server-port and network.server_port: the text a port is read from, the rule that picks one, and the value the bind gets.
TEST(BroadcasterConfig, ParseServerPortReadsAPortAndRefusesAnythingElse) {
  bool invalid = true;
  EXPECT_EQ(nevr_broadcaster_config::ParseServerPort("6793", &invalid), 6793u);
  EXPECT_FALSE(invalid);
  EXPECT_EQ(nevr_broadcaster_config::ParseServerPort("1", &invalid), 1u);
  EXPECT_FALSE(invalid);
  EXPECT_EQ(nevr_broadcaster_config::ParseServerPort("65535", &invalid), kMaxPort);
  EXPECT_FALSE(invalid);
  // Unset is not an error: no text, or an empty one, is 0.
  EXPECT_EQ(nevr_broadcaster_config::ParseServerPort(nullptr, &invalid), 0u);
  EXPECT_FALSE(invalid);
  EXPECT_EQ(nevr_broadcaster_config::ParseServerPort("", &invalid), 0u);
  EXPECT_FALSE(invalid);
  // Not a port: zero, past 65535, a sign, a space, a trailing letter, a fraction, a word.
  for (const char* text : {"0", "65536", "99999999999", "-1", "+1", " 6793", "6793x", "6793.0", "abc"}) {
    invalid = false;
    EXPECT_EQ(nevr_broadcaster_config::ParseServerPort(text, &invalid), 0u) << text;
    EXPECT_TRUE(invalid) << text;
  }
}

TEST(BroadcasterConfig, ServerPortArgumentWinsOverConfigAndNeitherIsTheGamesPort) {
  EXPECT_EQ(nevr_broadcaster_config::ResolveServerPort(kArgPort, kConfigPort), kArgPort);  // the argument wins
  EXPECT_EQ(nevr_broadcaster_config::ResolveServerPort(0, kConfigPort), kConfigPort);      // the config line
  EXPECT_EQ(nevr_broadcaster_config::ResolveServerPort(0, 0), 0u);                         // neither: the game's own
  EXPECT_STREQ(nevr_broadcaster_config::ServerPortSource(kArgPort, kConfigPort), "arg");
  EXPECT_STREQ(nevr_broadcaster_config::ServerPortSource(0, kConfigPort), "config");
  EXPECT_STREQ(nevr_broadcaster_config::ServerPortSource(0, 0), "stock");
}

TEST(BroadcasterConfig, TheBindPortIsTheGamesUnlessAnOverrideIsSet) {
  EXPECT_EQ(nevr_broadcaster_config::BindPortFor(static_cast<std::int16_t>(kGamePort), 0),
            static_cast<std::int16_t>(kGamePort));
  EXPECT_EQ(nevr_broadcaster_config::BindPortFor(static_cast<std::int16_t>(kGamePort), kArgPort),
            static_cast<std::int16_t>(kArgPort));
  // The game's field is 16 bits wide: a port above 32767 goes through as its bit pattern.
  EXPECT_EQ(nevr_broadcaster_config::BindPortFor(static_cast<std::int16_t>(kGamePort), kMaxPort), static_cast<std::int16_t>(-1));
}

// What the stand-in saw on its last call.
struct StandInCall {
  std::int64_t* self = nullptr;
  std::uint64_t nameHash = 0;
  std::int16_t port = 0;
  std::uint32_t maskSeen = 0;
  std::uint64_t stack[11] = {};
};
StandInCall g_call;

constexpr std::uint64_t kStandInReturn = 0x0123456789ABCDEFull;

// Stands in for CBroadcaster::Initialize: same 15 parameters, all recorded, a fixed return value.
[[gnu::noinline, gnu::noipa]] std::uint64_t StandInInitialize(std::int64_t* self, std::uint64_t nameHash, std::int16_t port,
                                                  std::uint32_t* mask, std::uint64_t p5, std::uint64_t p6,
                                                  std::uint64_t p7, std::uint64_t p8, std::uint64_t p9,
                                                  std::uint64_t p10, std::uint64_t p11, std::uint64_t p12,
                                                  std::uint64_t p13, std::uint64_t p14, std::uint64_t p15) {
  g_call.self = self;
  g_call.nameHash = nameHash;
  g_call.port = port;
  g_call.maskSeen = mask != nullptr ? *mask : 0u;
  g_call.stack[0] = p5;
  g_call.stack[1] = p6;
  g_call.stack[2] = p7;
  g_call.stack[3] = p8;
  g_call.stack[4] = p9;
  g_call.stack[5] = p10;
  g_call.stack[6] = p11;
  g_call.stack[7] = p12;
  g_call.stack[8] = p13;
  g_call.stack[9] = p14;
  g_call.stack[10] = p15;
  return kStandInReturn;
}

// Hooks the stand-in exactly as PatchEnableServer hooks the game function: the trampoline is published into the pointer the
// detour calls through. The attach happens once per process. MinHook refuses a second attach of the same target
// (MH_ERROR_ALREADY_CREATED), so every test that needs the hook calls this and shares the first attach.
bool AttachStandInOnce() {
  static const bool attached = [] {
    if (!nevr_hooking::Initialize()) return false;
    OriginalBroadcasterInitialize = reinterpret_cast<BroadcasterInitializeFn>(reinterpret_cast<void*>(&StandInInitialize));
    return nevr_hooking::Attach(reinterpret_cast<PVOID*>(&OriginalBroadcasterInitialize),
                           reinterpret_cast<PVOID>(BroadcasterInitializeHook)) == TRUE;
  }();
  return attached;
}

TEST(BroadcasterAllowIncomingHook, TheDetourForcesBitZeroAndForwardsEveryParameter) {
  ASSERT_TRUE(AttachStandInOnce()) << "MinHook refused the stand-in: " << nevr_hooking::LastAttachError();

  // Call through the stand-in's own address, which the hook now redirects to the detour.
  BroadcasterInitializeFn volatile target =
      reinterpret_cast<BroadcasterInitializeFn>(reinterpret_cast<void*>(&StandInInitialize));
  std::int64_t self = 0;
  std::uint32_t mask = 0x0806u;  // bits 1, 2 and 11 set, bit 0 (allow_incoming) clear, as the netconfig gives it
  const std::uint64_t ret = target(&self, 0xABCDu, static_cast<std::int16_t>(6719), &mask, 1001, 1002, 1003, 1004, 1005, 1006, 1007, 1008,
                                   1009, 1010, 1011);

  EXPECT_EQ(g_call.maskSeen, 0x0807u) << "the original did not see allow_incoming forced on";
  EXPECT_EQ(mask, 0x0807u) << "the caller's mask was not updated in place";
  EXPECT_EQ(g_call.self, &self);
  EXPECT_EQ(g_call.nameHash, 0xABCDu);
  EXPECT_EQ(g_call.port, static_cast<std::int16_t>(6719));
  for (std::size_t i = 0; i < 11; ++i) {
    EXPECT_EQ(g_call.stack[i], 1001u + i) << "stack argument p" << (5 + i) << " was not forwarded";
  }
  EXPECT_EQ(ret, kStandInReturn) << "the original's return value did not come back unchanged";

  // A second call with the bit already set: the detour leaves the mask as it is and still forwards everything.
  mask = 0x0807u;
  target(&self, 0xABCDu, static_cast<std::int16_t>(6719), &mask, 1001, 1002, 1003, 1004, 1005, 1006, 1007, 1008, 1009, 1010, 1011);
  EXPECT_EQ(g_call.maskSeen, 0x0807u);
  EXPECT_EQ(mask, 0x0807u);
}

// The bind port: the detour passes the server port the globals choose to the game's Initialize, and the game's own port when
// neither -server-port nor network.server_port is set. boot.cpp fills g_serverPortArg, config.cpp g_serverPortCfg.
TEST(BroadcasterAllowIncomingHook, TheBroadcasterBindsTheServerPortWhenOneIsSet) {
  ASSERT_TRUE(AttachStandInOnce()) << "MinHook refused the stand-in: " << nevr_hooking::LastAttachError();
  BroadcasterInitializeFn volatile target =
      reinterpret_cast<BroadcasterInitializeFn>(reinterpret_cast<void*>(&StandInInitialize));
  std::int64_t self = 0;
  std::uint32_t mask = 0x0807u;
  auto callWithGamePort = [&] {
    target(&self, 0xABCDu, static_cast<std::int16_t>(kGamePort), &mask, 1001, 1002, 1003, 1004, 1005, 1006, 1007, 1008, 1009,
           1010, 1011);
  };

  g_serverPortArg = kArgPort;
  callWithGamePort();
  EXPECT_EQ(g_call.port, static_cast<std::int16_t>(kArgPort)) << "-server-port did not reach the broadcaster's bind";

  g_serverPortArg = 0;
  g_serverPortCfg = kConfigPort;
  callWithGamePort();
  EXPECT_EQ(g_call.port, static_cast<std::int16_t>(kConfigPort)) << "network.server_port did not reach the broadcaster's bind";

  g_serverPortCfg = 0;
  callWithGamePort();
  EXPECT_EQ(g_call.port, static_cast<std::int16_t>(kGamePort)) << "with neither set, the game's own port must bind";
}

}  // namespace
