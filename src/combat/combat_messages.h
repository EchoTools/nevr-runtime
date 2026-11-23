#pragma once

// The combat core's fifteen message types (docs/adr/0050-combat-message-schema.md section 4). Each is the CSymbol64 hash of the
// message's name: the type a typed message carries, the key the host's dispatch routes by and the word a log line's `kind`
// shows without its `nevr_combat_` prefix. A type is a wire value: once released it never changes meaning, and a message whose
// body changes gets a new name and so a new id (the ADR, section 3).
//
// The hash is the SDK's (sdk/include/nevr/symbol_hash.h), the one the plugin ABI and the Quest build share; this header names no
// platform and no runtime header, so the core builds for PC and Quest from the same file. combat/tests/combat_messages_test.cpp
// holds each constant to the literal hex the ADR records, recomputed with the repository's Go hash.

#include <cstdint>

#include "nevr/symbol_hash.h"

namespace nevr_combat {

// Client to server: a request. The server decides from its own state.
inline constexpr std::uint64_t kItemUseType = EchoVR::CSymbol64Hash("nevr_combat_item_use");
inline constexpr std::uint64_t kMedigunBeamType = EchoVR::CSymbol64Hash("nevr_combat_medigun_beam");
inline constexpr std::uint64_t kRulesAskType = EchoVR::CSymbol64Hash("nevr_combat_rules_ask");
inline constexpr std::uint64_t kMapAskType = EchoVR::CSymbol64Hash("nevr_combat_map_ask");
inline constexpr std::uint64_t kOverchargeUseType = EchoVR::CSymbol64Hash("nevr_combat_overcharge_use");
inline constexpr std::uint64_t kOverchargeLinkType = EchoVR::CSymbol64Hash("nevr_combat_overcharge_link");
inline constexpr std::uint64_t kOverchargeUnlinkType = EchoVR::CSymbol64Hash("nevr_combat_overcharge_unlink");

// Server to clients: an outcome or the server's state.
inline constexpr std::uint64_t kVeilType = EchoVR::CSymbol64Hash("nevr_combat_veil");
inline constexpr std::uint64_t kPointType = EchoVR::CSymbol64Hash("nevr_combat_point");
inline constexpr std::uint64_t kTeleportType = EchoVR::CSymbol64Hash("nevr_combat_teleport");
inline constexpr std::uint64_t kOverchargeType = EchoVR::CSymbol64Hash("nevr_combat_overcharge");
inline constexpr std::uint64_t kDroneKilledType = EchoVR::CSymbol64Hash("nevr_combat_drone_killed");
inline constexpr std::uint64_t kMedigunStateType = EchoVR::CSymbol64Hash("nevr_combat_medigun_state");
inline constexpr std::uint64_t kRulesType = EchoVR::CSymbol64Hash("nevr_combat_rules");
inline constexpr std::uint64_t kMapSwitchType = EchoVR::CSymbol64Hash("nevr_combat_map_switch");

}  // namespace nevr_combat
