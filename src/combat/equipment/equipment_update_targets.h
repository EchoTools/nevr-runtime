// equipment_update_targets.h: the PC pins of the equipment-update listener that replaces the log scrape (seam S53, area k), read
// from echovr.exe in ReVault (project echovr; the image base is 0x140000000). Pinned by tests/equipment_update_targets_test.cpp.
// Grades as src/runtime/compat/peer_message_targets.h: FACT = read in the disassembly, the raw decompilation or the bytes in this
// seam; INFERRED = reasoned from reads, the basis is named; NOT ESTABLISHED = not read, so not in this header. The Quest twin is not
// in this header (see "Quest" below).
//
// 1. kPcReceiveEquipmentUpdateVa 0x140d37300 = CR15NetPlayerEquipmentCS::ReceivePlayerEquipmentUpdate (ReVault name on the Quest
//    twin; on echovr.exe it is FUN_140d37300, its name by the libr15.so symbol). FACT: the function's first 40 instructions were read
//    (revault_disassemble), and its registration site (item 2) stores the address as the listener. The value is the one the
//    peer message table holds (nevr_peer_message::kPcTargets.receiveEquipmentUpdate), so it is not written twice.
//
// 2. The registration: the twin OnEnabledAfterComponents 0x140d1ae50 (ReVault: its quest twin is at libr15.so 0x227c0dc, the plate
//    comment names both) stores 0x140d37300 in a delegate and calls CBroadcaster::Listen (0x140f80ed0) at 0x140d1af29. The call's
//    five bytes, read from echovr.exe (revault_read_memory): e8 a2 5f 26 00, a rel32 of 0x265fa2, which lands at
//    0x140d1af2e + 0x265fa2 = 0x140f80ed0. FACT.
//
// 3. kPcReceiveEquipmentUpdateSize 470 = ReVault's size field of 0x140d37300. FACT (ReVault function record; the function's end was
//    not read in the disassembly).
//
// 4. Prologue: nevr_peer_message::kPcReceiveEquipmentUpdatePrologue, the 16 bytes this header exposes by reference. They are not
//    copied: the one definition stays there. FACT (bytes read in the disassembly of this seam; the test decodes them by hand).
//
// Callers and frequency. The listener is not called by any measured call edge: its callers are the broadcaster's delegate (ReVault
// xrefs to 0x140d37300 are three data words, 0x140d1aeba, 0x140d1aec1 inside the registration and 0x14217cd24 in the delegate
// table). INFERRED: it runs once per received equipment-update message (the broadcaster's InvokeListeners calls the proxy per
// message, peer_message_targets.h), so its call rate is plainly per event, not per frame; ADR 0038's measurement applies to a
// call rate that is not plainly per event, so no measurement gates the listener.
// NOT ESTABLISHED: a runtime count of messages per second.
//
// Installer (not in this header). The listener is registered the way the game registers 0x140d37300 (item 2): a delegate of
// our own passed to CBroadcaster::Listen (kPcBroadcasterListen) for the same message symbol, as EchoVR::BroadcasterListen does
// in src/runtime/compat/peer_message.cpp. It is no detour, so it is no second installer on 0x140d37300 beside the scenario
// probe's PatchDetour (src/runtime/scenario/ability_probe.cpp; ADR 0034 H3 is about two installers). INFERRED, for the installer
// to prove: the broadcaster delivers one message to every listener of its symbol (it hands each Listen call its own handle).
//
// Quest: the Quest twin ReceivePlayerEquipmentUpdate is at libr15.so 0x227c2a8 (ReVault search_code, binary libr15.so, va 0x227c2a8);
// its mapping to the Quest table's ReVault convention is NOT checked in this seam, so no Quest value is in this header.
#pragma once

#include <array>
#include <cstdint>

#include "runtime/compat/peer_message_targets.h"

namespace nevr_combat_equipment {

inline constexpr std::uint64_t kPcReceiveEquipmentUpdateVa = nevr_peer_message::kPcTargets.receiveEquipmentUpdate;
inline constexpr std::uint32_t kPcReceiveEquipmentUpdateSize = 470;

inline constexpr const auto& kPcReceiveEquipmentUpdatePrologue = nevr_peer_message::kPcReceiveEquipmentUpdatePrologue;

// The registration's Listen call (item 2): its VA and its five bytes, as read.
inline constexpr std::uint64_t kPcRegistrationCallSite = 0x140d1af29;
inline constexpr std::array<std::uint8_t, 5> kPcRegistrationCallBytes = {0xe8, 0xa2, 0x5f, 0x26, 0x00};
inline constexpr std::uint64_t kPcBroadcasterListen = nevr_peer_message::kPcTargets.broadcasterListen;

}  // namespace nevr_combat_equipment
