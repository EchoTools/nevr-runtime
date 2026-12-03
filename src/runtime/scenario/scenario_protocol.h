#pragma once

// The scenario control protocol: one JSON object per line from the runner, one per line back. Pure
// (no game, no sockets) so every build's unit tests cover it, including builds where the control
// endpoint itself is compiled out. See docs/design/2026-10-01-social-scenario-harness.md.

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <string>

#include <nlohmann/json.hpp>

#include "runtime/compat/social_party.h"
#include "runtime/scenario/button_press_rules.h"
#include "runtime/scenario/damage_op_rules.h"
#include "runtime/scenario/mc_device_rules.h"
#include "runtime/compat/social_roster.h"

namespace nevr_scenario_protocol {

// select_tac_mod's symbol: "0x" and up to 16 hex digits (a CSymbol64).
inline constexpr std::size_t kHexPrefixChars = 2;
inline constexpr std::size_t kMaxHexSymbolChars = 18;
inline constexpr int kHexBase = 16;

/// A CSymbol64 written as "0x" and 1 to 16 hex digits, nonzero (select_tac_mod's symbol, damage's source). False for anything else.
inline bool ParseHexSymbol(const std::string& text, std::uint64_t* value) {
  if (text.size() <= kHexPrefixChars || text.size() > kMaxHexSymbolChars || text.compare(0, kHexPrefixChars, "0x") != 0 ||
      text.find_first_not_of("0123456789abcdefABCDEF", kHexPrefixChars) != std::string::npos) {
    return false;
  }
  const unsigned long long parsed = std::strtoull(text.c_str() + kHexPrefixChars, nullptr, kHexBase);
  if (parsed == 0) return false;
  *value = static_cast<std::uint64_t>(parsed);
  return true;
}

enum class Op { kState, kInjectFriendStatus, kInjectFriendNotify, kInjectPartyInvite, kInjectPartyJoinFailure,
                kInjectPartyMember, kInjectFriendPresence, kInjectPartyData, kInjectRecentlyMet, kFireFriendInvite, kFireAddFriend, kFireRespondInvite,
                kFireAction, kInviteAnswers, kAbilityActivate, kSelectTacMod, kPassMark, kReadLocalEquip, kPressButtons, kMcValues, kDamage };
// pass_mark (#2875, brief 20, B1 harness): a pass boundary, written as one line the harness reads. The index is bounded so a
// bad request cannot write an absurd pass number.
inline constexpr std::uint64_t kMaxPassIndex = 100000;

// The line a pass_mark writes, after the tag: "pass start n=<k>" or "pass end n=<k>".
inline std::string PassMarkerText(const std::string& edge, std::uint32_t n) {
  return "pass " + edge + " n=" + std::to_string(n);
}

// read_local_equip's phase label (#2875, U5): 1 to 32 letters, digits or underscores, so the logged line has one shape.
inline constexpr std::size_t kMaxPhaseChars = 32;
inline bool IsPhaseLabel(const std::string& label) {
  if (label.empty() || label.size() > kMaxPhaseChars) return false;
  for (const char c : label) {
    const bool plain = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
    if (!plain) return false;
  }
  return true;
}

struct Command {
  Op op = Op::kState;
  std::uint64_t friendId = 0;   // inject FriendStatusNotify
  std::uint8_t status = 0;      // inject FriendStatusNotify: 0 online, 1 busy, 2 offline
  std::string user;             // fire friend_invite / add_friend: the user id string the node passes
  std::uint64_t notifySymbol = 0;  // inject a friend change notify
  std::string notifyName;
  std::uint64_t partyId = 0;       // inject PartyInviteNotify
  std::uint64_t inviterId = 0;
  std::uint8_t failureCode = 0;
  std::uint64_t memberId = 0;      // inject PartyJoinNotify / PartyLeaveNotify (partyId 0 = the current party)
  std::string action;              // fire <action> (kFireAction): which node's entry point
  std::uint64_t number = 0;        // fire: mode, mask, policy, index or feature, per action
  bool flag = false;               // fire: lock, mute or enable, per action
  std::string key;                 // fire set_party_*_string: the data key
  std::uint64_t uiActor = 0;       // fire ui_text: the actor's CSymbol64
  std::uint64_t uiElement = 0;     // fire ui_text: the canvas text element's CSymbol64
  std::string inviteExperience;    // fire invite_create: the card choices (patch/invite_wizard.h Choices)
  std::string inviteMode;
  std::string value;               // fire set_party_*_string: the value; inject FriendPresenceNotify: the text    // inject PartyJoinFailure: Nakama's code (1 unknown party, 2 refused)
  std::uint32_t inviteIndex = 0;   // fire respond_to_invite: the game's invite index (newest first)
  bool accept = false;
  bool active = true;  // ability_activate: the use's active flag
  std::uint64_t tacSymbol = 0;  // select_tac_mod: the tac mod's CSymbol64 (scenario/tac_mod_select_rules.h)
  std::string passEdge;            // pass_mark: "start" or "end"
  std::uint32_t passIndex = 0;     // pass_mark: the pass's index, at most kMaxPassIndex
  std::uint32_t polls = 0;         // press_buttons: how many input polls the bits are held (the mask is `number`)
  bool mcEnable = false;           // mc_values: true = the scripted motion controller, false = the game's own
  bool mcHasValue[nevr_scenario_mc::kInputCount] = {false, false};  // mc_values: which of left_trigger, right_trigger were given
  float mcValue[nevr_scenario_mc::kInputCount] = {0.0f, 0.0f};      // mc_values: the given values, 0 to 1
  std::string localPhase;          // read_local_equip: the read's label (IsPhaseLabel), e.g. before or after
  nevr_scenario_damage::Request damage;  // damage: the target's slot, the amount, the source and the body part (scenario/damage_op_rules.h)
  std::vector<nevr_social_roster::Entry> people;  // inject RecentlyMetListResponse
};

/// SNSPartyInviteNotify: PartyID(8) InviterID(8) (nakama server/evr_pipeline_party.go sends it to
/// the invitee).
constexpr std::uint64_t kPartyInviteNotifySymbol = 0x218f721f09026dabULL;

/// SNSPartyJoinFailure: PartyID(8) ErrorCode(1) (nakama server/evr/sns_party.go).
constexpr std::uint64_t kPartyJoinFailureSymbol = 0xb56f26d44a42e11dULL;

/// SNSFriendStatusNotify, as the game's symbol table names it ("FriendStatusNotify").
constexpr std::uint64_t kFriendStatusNotifySymbol = 0x26a19dc4d2d5579dULL;

/// Friend-change notifies (nakama server/evr/sns_friends.go): Header(8) FriendID(8), plus
/// StatusCode(1) Reserved(7) for the accept ones. Symbols from the game's symbol table.
struct FriendNotify {
  const char* name;
  std::uint64_t symbol;
  bool hasStatus;
};
constexpr FriendNotify kFriendNotifies[] = {
    {"FriendAcceptNotify", 0xc237c84c31d3ae05ULL, true},
    {"FriendAcceptSuccess", 0x1bbda7fa06af4627ULL, true},
    {"FriendInviteNotify", 0xca09b0b36bd981b7ULL, false},
    {"FriendInviteSuccess", 0x7f0c6a3ac83c6f77ULL, false},
    {"FriendRemoveNotify", 0xe06972f49cd72265ULL, false},
    {"FriendWithdrawnNotify", 0x191aa30801ec6d03ULL, false},
    {"FriendRejectNotify", 0xb9b86c0ce8e8d0c1ULL, false},
};

inline const FriendNotify* FindFriendNotify(const std::string& name) {
  for (const FriendNotify& n : kFriendNotifies)
    if (name == n.name) return &n;
  return nullptr;
}

/// social_groups_set_active's "current": the group that is already active.
constexpr std::uint64_t kCurrentGroup = UINT64_MAX;

/// The fire actions beyond the three above: each names a script node whose entry point the control
/// endpoint drives the way the node does (scenario_control.cpp has the addresses).
inline bool ParseFireAction(const nlohmann::json& j, const std::string& action, Command* out, std::string* error) {
  Command cmd;
  cmd.op = Op::kFireAction;
  cmd.action = action;
  const auto u64 = [&](const char* field, std::uint64_t max, std::uint64_t* value) {
    if (!j.contains(field) || !j[field].is_number_unsigned() || j[field].get<std::uint64_t>() > max) {
      *error = "fire " + action + " needs an unsigned \"" + field + "\" up to " + std::to_string(max);
      return false;
    }
    *value = j[field].get<std::uint64_t>();
    return true;
  };
  const auto boolean = [&](const char* field, bool* value) {
    if (!j.contains(field) || !j[field].is_boolean()) {
      *error = "fire " + action + " needs a boolean \"" + field + "\"";
      return false;
    }
    *value = j[field].get<bool>();
    return true;
  };
  const auto text = [&](const char* field, bool required, std::string* value) {
    if (!j.contains(field)) {
      if (required) *error = "fire " + action + " needs a string \"" + field + "\"";
      return !required;
    }
    if (!j[field].is_string() || j[field].get<std::string>().size() >= 0x40) {
      *error = "fire " + action + ": \"" + field + "\" must be a string shorter than 64 characters";
      return false;
    }
    *value = j[field].get<std::string>();
    return true;
  };
  bool ok = false;
  if (action == "invite_users") {
    ok = u64("mode", 2, &cmd.number) && text("user", false, &cmd.user);
  } else if (action == "request_profile") {
    ok = text("user", true, &cmd.user) && !cmd.user.empty();
    if (!ok && error->empty())
      *error = "fire request_profile needs a non-empty \"user\" (an id string, \"self\" or \"other\")";
  } else if (action == "party_join") {
    ok = u64("party", UINT64_MAX, &cmd.partyId) && cmd.partyId != 0;
    if (!ok && error->empty()) *error = "fire party_join needs a nonzero \"party\"";
  } else if (action == "party_lock") {
    cmd.number = 1;
    ok = boolean("lock", &cmd.flag) && (!j.contains("mask") || u64("mask", 0xFF, &cmd.number));
  } else if (action == "set_join_policy") {
    ok = u64("policy", 3, &cmd.number);
  } else if (action == "voip_mute_self") {
    ok = boolean("mute", &cmd.flag);
  } else if (action == "voip_mute_user") {
    ok = text("user", true, &cmd.user) && !cmd.user.empty() && boolean("mute", &cmd.flag);
    if (!ok && error->empty()) *error = "fire voip_mute_user needs a non-empty \"user\" and a boolean \"mute\"";
  } else if (action == "social_groups_set_active") {
    if (j.contains("index") && j["index"].is_string() && j["index"].get<std::string>() == "current") {
      cmd.number = kCurrentGroup;  // re-select the active group: the path runs, the account's setting stays
      ok = true;
    } else {
      ok = u64("index", 0xFFFF, &cmd.number);
    }
  } else if (action == "enable_social_feature") {
    ok = u64("feature", 4, &cmd.number) && boolean("enable", &cmd.flag);
  } else if (action == "set_party_member_string" || action == "set_party_string") {
    ok = text("key", true, &cmd.key) && text("value", true, &cmd.value) && !cmd.key.empty();
    if (!ok && error->empty()) *error = "fire " + action + " needs a non-empty \"key\"";
  } else if (action == "refresh_friends" || action == "find_arena") {
    ok = true;
  } else if (action == "add_new_unlocks") {
    // The game's AddNewUnlocks (CR15NetGame, echovr.exe 0x140152c30) with one item: a 64-bit symbol as a "0x..." hex string.
    std::string hex;
    ok = text("item", true, &hex) && hex.size() > 2 && hex.size() <= 18 && hex.rfind("0x", 0) == 0 &&
         hex.find_first_not_of("0123456789abcdefABCDEF", 2) == std::string::npos;
    if (ok) cmd.number = std::stoull(hex.substr(2), nullptr, 16);
    if (!ok && error->empty()) *error = "fire add_new_unlocks needs \"item\": a \"0x...\" hex symbol of up to 16 digits";
  } else if (action == "clear_new_unlocks") {
    // The game's "clear all new unlocks" (CR15NetGame, echovr.exe 0x1401a06c0). Optional "seed": when the game holds no
    // new unlocks the call returns at once, so a seed count is written first so the clear path runs.
    ok = !j.contains("seed") || u64("seed", 1000, &cmd.number);
  } else if (action == "party_join_failed_callback") {
    ok = u64("code", 0xFFFF, &cmd.number);
  } else if (action == "refresh_recently_met") {
    ok = true;
  } else if (action == "early_quit_lockout") {
    ok = u64("seconds", 7ULL * 24 * 3600, &cmd.number);  // 0 clears the lockout
  } else if (action == "early_quit_countdown_active") {
    ok = boolean("active", &cmd.flag);
  } else if (action == "early_quit_warning") {
    ok = boolean("show", &cmd.flag);
  } else if (action == "dispatch_event") {
    // A 64-bit event symbol as a "0x..." hex string (JSON numbers lose precision past 2^53 in many clients).
    std::string hex;
    ok = text("event", true, &hex) && hex.size() > 2 && hex.size() <= 18 && hex.rfind("0x", 0) == 0 &&
         hex.find_first_not_of("0123456789abcdefABCDEF", 2) == std::string::npos;
    if (ok) cmd.number = std::stoull(hex.substr(2), nullptr, 16);
    if (!ok && error->empty()) *error = "fire dispatch_event needs \"event\": a \"0x...\" hex symbol of up to 16 digits";
  } else if (action == "ui_text") {
    // Write a text into the menu through the runtime's UI text writer (patch/ui_text.h): the actor and the element as
    // "0x..." hex symbols, the text as it is to read (it stays out of the log).
    const auto hex64 = [&](const char* field, std::uint64_t* value) {
      std::string hex;
      if (!text(field, true, &hex)) return false;
      if (hex.size() <= 2 || hex.size() > 18 || hex.rfind("0x", 0) != 0 ||
          hex.find_first_not_of("0123456789abcdefABCDEF", 2) != std::string::npos) {
        *error = "fire ui_text needs \"" + std::string(field) + "\": a \"0x...\" hex symbol of up to 16 digits";
        return false;
      }
      *value = std::stoull(hex.substr(2), nullptr, 16);
      return true;
    };
    ok = hex64("actor", &cmd.uiActor) && hex64("element", &cmd.uiElement) && text("text", true, &cmd.value);
  } else if (action == "invite_resolve") {
    // Drive the invite service without the wizard (#1156): the typed code, as the wizard would pass it.
    ok = text("code", true, &cmd.value) && !cmd.value.empty();
    if (!ok && error->empty()) *error = "fire invite_resolve needs a non-empty \"code\"";
  } else if (action == "invite_create") {
    // The create metric's expiry (Expires_after) and the card choices (experience, mode, map). No region: the request sends
    // none (invite_wizard.h RegionCode), so the service picks a server by the player's stored pings.
    ok = text("expires", true, &cmd.key) && text("experience", true, &cmd.inviteExperience) &&
         text("mode", true, &cmd.inviteMode) && (!j.contains("map") || u64("map", 255, &cmd.number));
  } else if (action == "early_quit_feature_flags") {
    cmd.flag = false;  // raw: store the byte as sent, without the callback's & 0xdd
    ok = u64("flags", 0xFF, &cmd.number) && (!j.contains("raw") || boolean("raw", &cmd.flag));
  } else {
    *error = "fire supports friend_invite, add_friend, respond_to_invite, invite_users, request_profile, party_join, "
             "party_lock, set_join_policy, voip_mute_self, voip_mute_user, social_groups_set_active, enable_social_feature, "
             "set_party_member_string, set_party_string, refresh_friends, refresh_recently_met, find_arena, clear_new_unlocks, add_new_unlocks, "
             "party_join_failed_callback, early_quit_lockout, early_quit_countdown_active, early_quit_warning, early_quit_feature_flags, dispatch_event, ui_text, "
             "invite_resolve and invite_create";
    return false;
  }
  if (!ok) return false;
  *out = cmd;
  return true;
}

/// Parses one command line. On failure returns false and sets `error` to a message that names
/// what was wrong, so a runner failure points at the line it sent.
inline bool ParseCommand(const std::string& line, Command* out, std::string* error) {
  if (out == nullptr || error == nullptr) return false;
  const nlohmann::json j = nlohmann::json::parse(line, nullptr, false);
  if (j.is_discarded() || !j.is_object()) {
    *error = "command is not a JSON object";
    return false;
  }
  if (!j.contains("op") || !j["op"].is_string()) {
    *error = "command has no string \"op\"";
    return false;
  }
  const std::string op = j["op"].get<std::string>();
  Command cmd;
  if (op == "state") {
    cmd.op = Op::kState;
  } else if (op == "invite_answers") {
    cmd.op = Op::kInviteAnswers;
  } else if (op == "ability_activate") {
    // #2365: the client sends one stock SR15NetAbilityActivate to the authority peer (runtime/scenario/ability_probe.h).
    cmd.op = Op::kAbilityActivate;
    if (j.contains("active") && !j["active"].is_boolean()) {
      *error = "ability_activate takes an optional boolean \"active\" (default true)";
      return false;
    }
    cmd.active = !j.contains("active") || j["active"].get<bool>();
  } else if (op == "select_tac_mod") {
    // #2875 (brief 20, B1 harness): the local player's tac mod slot is set through the game's own setter (scenario/tac_mod_select.h).
    cmd.op = Op::kSelectTacMod;
    if (!j.contains("symbol") || !j["symbol"].is_string()) {
      *error = "select_tac_mod needs a \"symbol\" string: a hex value such as \"0xe32dc7c9d4804fb5\"";
      return false;
    }
    if (!ParseHexSymbol(j["symbol"].get<std::string>(), &cmd.tacSymbol)) {
      *error = "select_tac_mod's \"symbol\" must be a nonzero hex value of up to 16 digits, such as \"0xe32dc7c9d4804fb5\"";
      return false;
    }
  } else if (op == "damage") {
    // One player on the dedicated server takes `amount` from `source` through the game's ProcessDamageServer (scenario/damage_op_rules.h).
    cmd.op = Op::kDamage;
    const bool slotOk = j.contains("slot") && j["slot"].is_number_unsigned() &&
                        j["slot"].get<std::uint64_t>() < nevr_scenario_damage::kSlotCount;
    if (!slotOk) {
      *error = "damage needs \"slot\": the target's player slot, an integer from 0 to " +
               std::to_string(nevr_scenario_damage::kSlotCount - 1);
      return false;
    }
    cmd.damage.slot = static_cast<std::uint32_t>(j["slot"].get<std::uint64_t>());
    // The range is checked on the double before the cast: a double beyond the float's range has no float value to cast to. The two
    // comparisons are false for an infinity's wrong side and for NaN as well. A positive double that is 0 as a float is refused below.
    const double requested = j.contains("amount") && j["amount"].is_number() ? j["amount"].get<double>() : 0.0;
    const bool inRange = requested > 0.0 && requested <= static_cast<double>(std::numeric_limits<float>::max());
    const float amount = inRange ? static_cast<float>(requested) : 0.0f;
    if (!(amount > 0.0f)) {
      *error = "damage needs \"amount\": a finite number above 0 (the damage ProcessDamageServer receives)";
      return false;
    }
    cmd.damage.amount = amount;
    if (!j.contains("source") || !j["source"].is_string() || !ParseHexSymbol(j["source"].get<std::string>(), &cmd.damage.source)) {
      *error = "damage needs \"source\": the damage source's symbol, a nonzero hex value of up to 16 digits such as \"0x41d2d7311b3a020c\"";
      return false;
    }
    if (j.contains("part") && (!j["part"].is_string() || !nevr_scenario_damage::ParseBodyPart(j["part"].get<std::string>(), &cmd.damage.part))) {
      *error = "damage's optional \"part\" is one of \"torso\" (the default), \"head\", \"arm\" or \"leg\"";
      return false;
    }
  } else if (op == "pass_mark") {
    // #2875 (brief 20, B1 harness): the pass boundary the harness reads; the line is written by the control endpoint.
    cmd.op = Op::kPassMark;
    const bool edgeKnown = j.contains("edge") && j["edge"].is_string() &&
                           (j["edge"].get<std::string>() == "start" || j["edge"].get<std::string>() == "end");
    if (!edgeKnown) {
      *error = "pass_mark needs an \"edge\" of \"start\" or \"end\"";
      return false;
    }
    if (!j.contains("n") || !j["n"].is_number_unsigned() || j["n"].get<std::uint64_t>() > kMaxPassIndex) {
      *error = "pass_mark needs an \"n\": an unsigned integer up to " + std::to_string(kMaxPassIndex);
      return false;
    }
    cmd.passEdge = j["edge"].get<std::string>();
    cmd.passIndex = static_cast<std::uint32_t>(j["n"].get<std::uint64_t>());
  } else if (op == "read_local_equip") {
    // #2875 (U5): the client's own tac-mod record, read on the game thread and logged under its phase label.
    cmd.op = Op::kReadLocalEquip;
    const bool labelled = j.contains("phase") && j["phase"].is_string() && IsPhaseLabel(j["phase"].get<std::string>());
    if (!labelled) {
      *error = "read_local_equip needs a \"phase\" label of 1 to 32 letters, digits or underscores";
      return false;
    }
    cmd.localPhase = j["phase"].get<std::string>();
  } else if (op == "press_buttons") {
    // Order 3 (nr-five): ovrButton bits held in the input state the game reads, for `polls` polls (scenario/button_press_rules.h).
    cmd.op = Op::kPressButtons;
    constexpr std::uint64_t kMaxButtonPolls = nevr_scenario_button_press::kMaxPressPolls;
    constexpr std::uint64_t kMaxButtonMask = UINT32_MAX;  // ovrButton is 32 bits
    const bool maskOk = j.contains("buttons") && j["buttons"].is_number_unsigned() && j["buttons"].get<std::uint64_t>() != 0 &&
                        j["buttons"].get<std::uint64_t>() <= kMaxButtonMask;
    if (!maskOk) {
      *error = "press_buttons needs \"buttons\": a nonzero unsigned 32-bit ovrButton mask";
      return false;
    }
    const bool pollsOk = j.contains("polls") && j["polls"].is_number_unsigned() && j["polls"].get<std::uint64_t>() >= 1 &&
                         j["polls"].get<std::uint64_t>() <= kMaxButtonPolls;
    if (!pollsOk) {
      *error = "press_buttons needs \"polls\": an integer from 1 to " + std::to_string(kMaxButtonPolls);
      return false;
    }
    cmd.number = j["buttons"].get<std::uint64_t>();
    cmd.polls = static_cast<std::uint32_t>(j["polls"].get<std::uint64_t>());
  } else if (op == "mc_values") {
    // The scripted motion controller 'mc' (scenario/mc_device_rules.h): "enable" is required; "values" is optional, with any of
    // "left_trigger" and "right_trigger" as numbers from 0 to 1 (the analog trigger the tac mod's script compares).
    cmd.op = Op::kMcValues;
    if (!j.contains("enable") || !j["enable"].is_boolean()) {
      *error = "mc_values needs \"enable\": true or false";
      return false;
    }
    cmd.mcEnable = j["enable"].get<bool>();
    if (j.contains("values")) {
      const auto& v = j["values"];
      if (!v.is_object()) {
        *error = "mc_values \"values\" must be an object";
        return false;
      }
      constexpr const char* kValueNames[nevr_scenario_mc::kInputCount] = {"left_trigger", "right_trigger"};
      for (std::size_t i = 0; i < nevr_scenario_mc::kInputCount; ++i) {
        if (!v.contains(kValueNames[i])) continue;
        const bool numeric = v[kValueNames[i]].is_number();
        const double value = numeric ? v[kValueNames[i]].get<double>() : 0.0;
        if (!numeric || !(value >= 0.0 && value <= 1.0)) {
          *error = std::string("mc_values \"") + kValueNames[i] + "\" must be a number from 0 to 1";
          return false;
        }
        cmd.mcHasValue[i] = true;
        cmd.mcValue[i] = static_cast<float>(value);
      }
    }
  } else if (op == "inject") {
    const std::string msg = j.contains("msg") && j["msg"].is_string() ? j["msg"].get<std::string>() : "";
    if (msg == "PartyInviteNotify") {
      if (!j.contains("party") || !j["party"].is_number_unsigned() || j["party"].get<std::uint64_t>() == 0 ||
          !j.contains("inviter") || !j["inviter"].is_number_unsigned() || j["inviter"].get<std::uint64_t>() == 0) {
        *error = "inject PartyInviteNotify needs nonzero unsigned \"party\" and \"inviter\"";
        return false;
      }
      cmd.op = Op::kInjectPartyInvite;
      cmd.partyId = j["party"].get<std::uint64_t>();
      cmd.inviterId = j["inviter"].get<std::uint64_t>();
      *out = cmd;
      return true;
    }
    if (msg == "PartyJoinNotify" || msg == "PartyLeaveNotify") {
      if (!j.contains("member") || !j["member"].is_number_unsigned() || j["member"].get<std::uint64_t>() == 0 ||
          (j.contains("party") && !j["party"].is_number_unsigned())) {
        *error = "inject " + msg + " needs a nonzero unsigned \"member\" (and \"party\", default the current party)";
        return false;
      }
      cmd.op = Op::kInjectPartyMember;
      cmd.notifyName = msg;
      cmd.memberId = j["member"].get<std::uint64_t>();
      cmd.partyId = j.contains("party") ? j["party"].get<std::uint64_t>() : 0;
      *out = cmd;
      return true;
    }
    if (msg == "FriendPresenceNotify") {
      if (!j.contains("id") || !j["id"].is_number_unsigned() || j["id"].get<std::uint64_t>() == 0 ||
          (j.contains("party") && !j["party"].is_number_unsigned()) ||
          (j.contains("text") && (!j["text"].is_string() || j["text"].get<std::string>().size() > 200))) {
        *error = "inject FriendPresenceNotify needs a nonzero \"id\", optional unsigned \"party\" and \"text\" (<= 200)";
        return false;
      }
      cmd.op = Op::kInjectFriendPresence;
      cmd.friendId = j["id"].get<std::uint64_t>();
      cmd.partyId = j.value("party", std::uint64_t{0});
      cmd.flag = j.contains("joinable") && j["joinable"].is_boolean() ? j["joinable"].get<bool>() : cmd.partyId != 0;
      cmd.value = j.value("text", std::string());
      *out = cmd;
      return true;
    }
    if (msg == "RecentlyMetListResponse") {
      // "users": [{"id", "name", "online", "party", "text"}], in the server's order.
      if (!j.contains("users") || !j["users"].is_array()) {
        *error = "inject RecentlyMetListResponse needs \"users\": [{\"id\", \"name\", \"online\", \"party\", \"text\"}]";
        return false;
      }
      cmd.op = Op::kInjectRecentlyMet;
      for (const auto& u : j["users"]) {
        if (!u.is_object() || !u.contains("id") || !u["id"].is_number_unsigned()) {
          *error = "inject RecentlyMetListResponse: each user needs an unsigned \"id\"";
          return false;
        }
        nevr_social_roster::Entry e;
        e.id = u["id"].get<std::uint64_t>();
        e.name = u.contains("name") && u["name"].is_string() ? u["name"].get<std::string>() : std::string();
        e.online = u.contains("online") && u["online"].is_boolean() && u["online"].get<bool>();
        e.presence.partyId = u.contains("party") && u["party"].is_number_unsigned() ? u["party"].get<std::uint64_t>() : 0;
        e.presence.joinable = e.presence.partyId != 0;
        e.presence.text = u.contains("text") && u["text"].is_string() ? u["text"].get<std::string>() : std::string();
        cmd.people.push_back(std::move(e));
      }
      *out = cmd;
      return true;
    }
    if (msg == "PartyDataNotify") {
      // The server's party data (proposal §3): "member" 0 or absent is the party's, "json" an object
      // (or its text), "party" defaults to the current party.
      if ((j.contains("member") && !j["member"].is_number_unsigned()) ||
          (j.contains("party") && !j["party"].is_number_unsigned()) || !j.contains("json") ||
          !(j["json"].is_object() || j["json"].is_string())) {
        *error = "inject PartyDataNotify needs \"json\" (an object or its text), optional unsigned \"member\" and \"party\"";
        return false;
      }
      cmd.op = Op::kInjectPartyData;
      cmd.memberId = j.value("member", std::uint64_t{0});
      cmd.partyId = j.value("party", std::uint64_t{0});
      cmd.value = j["json"].is_string() ? j["json"].get<std::string>() : j["json"].dump();
      *out = cmd;
      return true;
    }
    if (msg == "PartyJoinSuccess") {
      if (!j.contains("party") || !j["party"].is_number_unsigned() || j["party"].get<std::uint64_t>() == 0 ||
          !j.contains("owner") || !j["owner"].is_number_unsigned() || j["owner"].get<std::uint64_t>() == 0) {
        *error = "inject PartyJoinSuccess needs nonzero unsigned \"party\" and \"owner\"";
        return false;
      }
      cmd.op = Op::kInjectPartyMember;  // PartyID(8) OwnerID(8): the same two-id shape
      cmd.notifyName = msg;
      cmd.partyId = j["party"].get<std::uint64_t>();
      cmd.memberId = j["owner"].get<std::uint64_t>();
      *out = cmd;
      return true;
    }
    if (msg == "PartyJoinFailure") {
      if (!j.contains("party") || !j["party"].is_number_unsigned() || !j.contains("code") ||
          !j["code"].is_number_unsigned() || j["code"].get<std::uint64_t>() > 0xFF) {
        *error = "inject PartyJoinFailure needs an unsigned \"party\" and a \"code\" byte";
        return false;
      }
      cmd.op = Op::kInjectPartyJoinFailure;
      cmd.partyId = j["party"].get<std::uint64_t>();
      cmd.failureCode = static_cast<std::uint8_t>(j["code"].get<std::uint64_t>());
      *out = cmd;
      return true;
    }
    const FriendNotify* notify = FindFriendNotify(msg);
    if (msg != "FriendStatusNotify" && notify == nullptr) {
      *error = "inject supports msg \"FriendStatusNotify\", \"PartyDataNotify\", \"RecentlyMetListResponse\", \"PartyInviteNotify\", \"PartyJoinSuccess\", \"PartyJoinFailure\", \"PartyJoinNotify\", \"PartyLeaveNotify\" and the friend notifies (FriendAcceptNotify, "
               "FriendAcceptSuccess, FriendInviteNotify, FriendInviteSuccess, FriendRemoveNotify, "
               "FriendWithdrawnNotify, FriendRejectNotify)";
      return false;
    }
    if (!j.contains("id") || !j["id"].is_number_unsigned() || j["id"].get<std::uint64_t>() == 0) {
      *error = "inject " + msg + " needs a nonzero unsigned \"id\"";
      return false;
    }
    if (notify != nullptr) {
      cmd.op = Op::kInjectFriendNotify;
      cmd.friendId = j["id"].get<std::uint64_t>();
      cmd.notifySymbol = notify->symbol;
      cmd.notifyName = notify->name;
      *out = cmd;
      return true;
    }
    if (!j.contains("status") || !j["status"].is_number_unsigned() || j["status"].get<std::uint64_t>() > 2) {
      *error = "inject FriendStatusNotify needs \"status\" 0 (online), 1 (busy) or 2 (offline)";
      return false;
    }
    cmd.op = Op::kInjectFriendStatus;
    cmd.friendId = j["id"].get<std::uint64_t>();
    cmd.status = static_cast<std::uint8_t>(j["status"].get<std::uint64_t>());
  } else if (op == "fire") {
    const std::string action = j.contains("action") && j["action"].is_string() ? j["action"].get<std::string>() : "";
    if (action == "respond_to_invite") {
      if (!j.contains("index") || !j["index"].is_number_unsigned() || j["index"].get<std::uint64_t>() > 0xFFFF ||
          !j.contains("accept") || !j["accept"].is_boolean()) {
        *error = "fire respond_to_invite needs an unsigned \"index\" and a boolean \"accept\"";
        return false;
      }
      cmd.op = Op::kFireRespondInvite;
      cmd.inviteIndex = static_cast<std::uint32_t>(j["index"].get<std::uint64_t>());
      cmd.accept = j["accept"].get<bool>();
      *out = cmd;
      return true;
    }
    if (action != "friend_invite" && action != "add_friend") return ParseFireAction(j, action, out, error);
    if (!j.contains("user") || !j["user"].is_string() || j["user"].get<std::string>().empty() ||
        j["user"].get<std::string>().size() >= 40) {
      *error = "fire " + action + " needs a \"user\" id string shorter than 40 characters";
      return false;
    }
    cmd.op = action == "add_friend" ? Op::kFireAddFriend : Op::kFireFriendInvite;
    cmd.user = j["user"].get<std::string>();
  } else {
    *error = "unknown op \"" + op + "\" (state, inject, fire)";
    return false;
  }
  *out = cmd;
  return true;
}

/// The SNSFriendStatusNotify frame Nakama sends when a friend's presence changes: Header(8)
/// FriendID(8) StatusCode(1) Reserved(7) (nakama server/evr/sns_friends.go).
inline std::string BuildFriendStatusNotify(std::uint64_t friendId, std::uint8_t status) {
  nevr_social_party::Message m;
  m.symbol = kFriendStatusNotifySymbol;
  nevr_social_party::AppendLe(m.payload, 0, 8);
  nevr_social_party::AppendLe(m.payload, friendId, 8);
  nevr_social_party::AppendLe(m.payload, status, 1);
  nevr_social_party::AppendLe(m.payload, 0, 7);
  return nevr_social_party::Frame(m);
}

/// A friend-change notify frame: Header(8) FriendID(8), and StatusCode(1) Reserved(7) when the
/// message has a status (accept notify / success; 0 = success).
inline std::string BuildFriendNotify(const FriendNotify& notify, std::uint64_t friendId) {
  nevr_social_party::Message m;
  m.symbol = notify.symbol;
  nevr_social_party::AppendLe(m.payload, 0, 8);
  nevr_social_party::AppendLe(m.payload, friendId, 8);
  if (notify.hasStatus) nevr_social_party::AppendLe(m.payload, 0, 8);
  return nevr_social_party::Frame(m);
}

/// SNSPartyJoinNotify / SNSPartyLeaveNotify: PartyID(8) MemberID(8); SNSPartyJoinSuccess: PartyID(8)
/// OwnerID(8) (nakama server/evr/sns_party.go).
inline std::string BuildPartyMemberNotify(const char* name, std::uint64_t partyId, std::uint64_t memberId) {
  nevr_social_party::Message m;
  m.symbol = nevr_social_party::ReplySymbol(name);
  nevr_social_party::AppendLe(m.payload, partyId, 8);
  nevr_social_party::AppendLe(m.payload, memberId, 8);
  return nevr_social_party::Frame(m);
}

/// SNSFriendPresenceNotify (social_roster.h kFriendPresenceNotify): Header(8) FriendID(8) PartyID(8)
/// Joinable(1) StatusCode(1, online) Reserved(6) TextLen(2) Text.
inline std::string BuildFriendPresenceNotify(std::uint64_t friendId, std::uint64_t partyId, bool joinable,
                                             const std::string& text) {
  nevr_social_party::Message m;
  m.symbol = 0xbdd8dd00c5e97a63ULL;
  nevr_social_party::AppendLe(m.payload, 0, 8);
  nevr_social_party::AppendLe(m.payload, friendId, 8);
  nevr_social_party::AppendLe(m.payload, partyId, 8);
  nevr_social_party::AppendLe(m.payload, joinable ? 1 : 0, 1);
  nevr_social_party::AppendLe(m.payload, 0, 1);
  nevr_social_party::AppendLe(m.payload, 0, 6);
  nevr_social_party::AppendLe(m.payload, text.size(), 2);
  m.payload += text;
  return nevr_social_party::Frame(m);
}

/// SNSRecentlyMetListResponse (social_roster.h kRecentlyMetListResponse).
inline std::string BuildRecentlyMetListResponse(const std::vector<nevr_social_roster::Entry>& people) {
  nevr_social_party::Message m;
  m.symbol = nevr_social_roster::kRecentlyMetListResponse;
  nevr_social_party::AppendLe(m.payload, people.size(), 4);
  for (const nevr_social_roster::Entry& e : people) {
    nevr_social_party::AppendLe(m.payload, e.id, 8);
    nevr_social_party::AppendLe(m.payload, e.presence.partyId, 8);
    nevr_social_party::AppendLe(m.payload, e.presence.joinable ? 1 : 0, 1);
    nevr_social_party::AppendLe(m.payload, e.online ? nevr_social_roster::kStatusOnline : nevr_social_roster::kStatusOffline, 1);
    nevr_social_party::AppendLe(m.payload, 0, 6);
    nevr_social_party::AppendLe(m.payload, e.name.size(), 2);
    m.payload += e.name;
    nevr_social_party::AppendLe(m.payload, e.presence.text.size(), 2);
    m.payload += e.presence.text;
  }
  return nevr_social_party::Frame(m);
}

/// SNSPartyDataNotify (social_party.h kPartyDataNotify): PartyID(8) MemberID(8) Seq(4) JsonLen(4) Json.
inline std::string BuildPartyDataNotify(std::uint64_t partyId, std::uint64_t memberId, std::uint32_t seq,
                                        const std::string& json) {
  nevr_social_party::Message m;
  m.symbol = nevr_social_party::kPartyDataNotify;
  nevr_social_party::AppendLe(m.payload, partyId, 8);
  nevr_social_party::AppendLe(m.payload, memberId, 8);
  nevr_social_party::AppendLe(m.payload, seq, 4);
  nevr_social_party::AppendLe(m.payload, json.size(), 4);
  m.payload += json;
  return nevr_social_party::Frame(m);
}

inline std::string BuildPartyJoinFailure(std::uint64_t partyId, std::uint8_t code) {
  nevr_social_party::Message m;
  m.symbol = kPartyJoinFailureSymbol;
  nevr_social_party::AppendLe(m.payload, partyId, 8);
  nevr_social_party::AppendLe(m.payload, code, 1);
  return nevr_social_party::Frame(m);
}

inline std::string BuildPartyInviteNotify(std::uint64_t partyId, std::uint64_t inviterId) {
  nevr_social_party::Message m;
  m.symbol = kPartyInviteNotifySymbol;
  nevr_social_party::AppendLe(m.payload, partyId, 8);
  nevr_social_party::AppendLe(m.payload, inviterId, 8);
  return nevr_social_party::Frame(m);
}

}  // namespace nevr_scenario_protocol
