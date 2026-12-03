#include "runtime/scenario/scenario_control.h"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <deque>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include <nlohmann/json.hpp>

#include "abi/echovr_functions.h"
#include "core/logging.h"
#include "nevr/pc/nevr_common.h"
#include "runtime/compat/social_party.h"
#include "runtime/compat/social_roster.h"
#include "runtime/compat/ws_bridge.h"
#include "runtime/hook/hook_guard.h"
#include "runtime/hook/patching.h"
#include "runtime/lifecycle/config.h"
#include "runtime/combat/pass_edge.h"
#include "runtime/patch/input_filter_hook.h"
#include "runtime/scenario/ability_probe.h"
#include "runtime/scenario/button_press_rules.h"
#include "runtime/scenario/damage_op.h"
#include "runtime/scenario/mc_device.h"
#include "runtime/scenario/tac_mod_select.h"
#include "runtime/patch/invite_answer_apply.h"
#include "runtime/patch/invite_service.h"
#include "runtime/patch/invite_wizard.h"
#include "runtime/patch/invite_wizard_hook.h"
#include "runtime/patch/party_invite_gate.h"
#include "runtime/patch/social_facade.h"
#include "runtime/patch/ui_text_writer.h"
#include "runtime/scenario/scenario_protocol.h"

namespace nevr_scenario_control {
namespace {

// The friend row's invite button, measured in the disassembly (echovr.exe):
//   script node 0x140dddf60 turns the row's user id string into a 16-byte xpid with SNSUserID
//   (0x1400f6c10) and posts FUN_14018aa90(netGame, &xpid) on the NetGame's deferred method queue
//   (0x140f4b690 with queue = netGame + 0x2b20). 0x14018aa90 runs the invite pre-checks and calls
//   the social object's SendInvite slot. "fire friend_invite" does exactly what the node does.
constexpr std::uint64_t kSnsUserIdVA = 0x1400F6C10;
constexpr std::uint64_t kInviteHandlerVA = 0x14018AA90;
constexpr std::uint64_t kDeferredCallVA = 0x140F4B690;
// R15NetAddFriendNode (run 0x140dd90f0) is the same node shape and posts 0x1401870f0 instead (provider
// checks, then social slot 37 OpenFriendRequestUI(0, account)).
constexpr std::uint64_t kAddFriendHandlerVA = 0x1401870F0;
// R15NetPartyRespondToInviteNode (run 0x140dddd30) posts, through the int-argument deferred call
// 0x140198650(queue, netGame, handler, invite index), 0x140188bf0 to accept (bounds-checks the
// index with social slot 70 InviteCount, then slot 73 AcceptInvite) or 0x140188f40 to dismiss
// (slot 74 DismissInvite). Measured from raw disassembly.
constexpr std::uint64_t kDeferredCallU32VA = 0x140198650;
constexpr std::uint64_t kAcceptInviteHandlerVA = 0x140188BF0;
constexpr std::uint64_t kDismissInviteHandlerVA = 0x140188F40;
constexpr std::uintptr_t kDeferredQueueOffset = 0x2B20;
constexpr std::uintptr_t kNetGameOffset = 0x8518;  // g_pGame -> CR15NetGame* (social_facade.cpp)

// First 16 bytes of each, read from echovr.exe .text (b6d08277e5846900).
constexpr std::array<std::uint8_t, 16> kSnsUserIdPrologue = {0x48, 0x89, 0x5C, 0x24, 0x18, 0x48, 0x89, 0x74,
                                                             0x24, 0x20, 0x57, 0x48, 0x83, 0xEC, 0x70, 0x48};
constexpr std::array<std::uint8_t, 16> kInviteHandlerPrologue = {0x48, 0x89, 0x5C, 0x24, 0x10, 0x57, 0x48, 0x83,
                                                                 0xEC, 0x20, 0x48, 0x8B, 0xD9, 0x48, 0x8B, 0xFA};
constexpr std::array<std::uint8_t, 16> kDeferredCallPrologue = {0x48, 0x89, 0x6C, 0x24, 0x20, 0x57, 0x41, 0x56,
                                                                0x41, 0x57, 0x48, 0x83, 0xEC, 0x30, 0x83, 0xB9};

constexpr std::array<std::uint8_t, 16> kAddFriendHandlerPrologue = {0x48, 0x89, 0x5C, 0x24, 0x10, 0x57, 0x48, 0x83,
                                                                    0xEC, 0x20, 0x48, 0x83, 0xB9, 0xC8, 0x47, 0x06};

constexpr std::array<std::uint8_t, 16> kDeferredCallU32Prologue = {0x48, 0x89, 0x6C, 0x24, 0x20, 0x56, 0x57, 0x41,
                                                                   0x56, 0x48, 0x83, 0xEC, 0x20, 0x83, 0xB9, 0xF8};
constexpr std::array<std::uint8_t, 16> kRespondInviteHandlerPrologue = {0x48, 0x89, 0x5C, 0x24, 0x08, 0x57, 0x48, 0x83,
                                                                        0xEC, 0x20, 0x48, 0x8B, 0xD9, 0x8B, 0xFA, 0x48};
using DeferredCallU32Fn = void (*)(void* queue, void* target, void* method, std::uint32_t arg);

using SnsUserIdFn = std::uint64_t* (*)(std::uint64_t* out, const char* user);
using DeferredCallFn = void (*)(void* queue, void* target, void* method, std::uint64_t* args);

// A fire runs on the game thread (OnFrame), where the script nodes run.
struct FireRequest {
  std::function<std::string()> job;  // returns "" when done, else why not
  std::promise<std::string> result;
};

std::atomic<bool> g_stop{false};
std::atomic<SOCKET> g_listen{INVALID_SOCKET};
std::atomic<SOCKET> g_client{INVALID_SOCKET};
// Never destroyed: a joinable std::thread destructor at process exit calls std::terminate, and a
// join at DLL detach runs under the loader lock. Stop() is the real teardown.
std::thread* g_thread = nullptr;
std::mutex g_fireMutex;
std::string g_lastFireUser;  // the user id a fire resolved ("self", "other"), under g_fireMutex
std::deque<std::shared_ptr<FireRequest>> g_fireQueue;

void* NetGame() {
  if (g_pGame == nullptr) return nullptr;
  void* netGame = nullptr;
  std::memcpy(&netGame, static_cast<const std::uint8_t*>(g_pGame) + kNetGameOffset, sizeof(netGame));
  return netGame;
}

template <std::size_t N>
void* Checked(std::uint64_t va, const std::array<std::uint8_t, N>& prologue, const char* name, std::string* error) {
  void* target = nevr::ResolveVA_Checked(reinterpret_cast<uintptr_t>(EchoVR::g_GameBaseAddress), va);
  if (target == nullptr || !nevr::ValidatePrologue(target, prologue.data(), prologue.size())) {
    *error = std::string(name) + " prologue mismatch: echovr.exe is not the build these addresses were read from";
    return nullptr;
  }
  return target;
}

// Game thread. Does what the node's run function does: SNSUserID on the user string, then post the
// node's handler on the NetGame deferred queue. Returns "" when posted, else why not.
std::string FireNode(bool addFriend, const std::string& user) {
  std::string error;
  void* netGame = NetGame();
  if (netGame == nullptr) return "no NetGame yet";
  auto* snsUserId = reinterpret_cast<SnsUserIdFn>(Checked(kSnsUserIdVA, kSnsUserIdPrologue, "SNSUserID", &error));
  // PartyInviteGate detours this handler for tracing after validating these same bytes; then the
  // first bytes are its jump, and calling the address goes through the trace, as the script node's
  // call does.
  void* handler = addFriend ? Checked(kAddFriendHandlerVA, kAddFriendHandlerPrologue, "add friend handler", &error)
                  : nevr_party_invite_gate::InviteHandlerTraced()
                      ? nevr::ResolveVA_Checked(reinterpret_cast<uintptr_t>(EchoVR::g_GameBaseAddress), kInviteHandlerVA)
                      : Checked(kInviteHandlerVA, kInviteHandlerPrologue, "friend invite handler", &error);
  auto* defer = reinterpret_cast<DeferredCallFn>(Checked(kDeferredCallVA, kDeferredCallPrologue, "deferred call", &error));
  if (snsUserId == nullptr || handler == nullptr || defer == nullptr) return error;
  std::array<std::uint64_t, 2> xpid{};
  snsUserId(xpid.data(), user.c_str());
  if ((xpid[0] & 0xF) == 0 || xpid[1] == 0) return "SNSUserID did not parse \"" + user + "\" into a provider and account";
  Log(EchoVR::LogLevel::Info,
      "[NEVR.SCENARIO] fire %s user=%s provider=%llu account=%llu: posting handler 0x%llx on the NetGame "
      "deferred queue, as script node %s does",
      addFriend ? "add_friend" : "friend_invite", user.c_str(), static_cast<unsigned long long>(xpid[0] & 0xF), static_cast<unsigned long long>(xpid[1]),
      static_cast<unsigned long long>(addFriend ? kAddFriendHandlerVA : kInviteHandlerVA),
      addFriend ? "R15NetAddFriendNode (0x140dd90f0)" : "R15NetPartySendInviteNode (0x140dddf60)");
  defer(static_cast<std::uint8_t*>(netGame) + kDeferredQueueOffset, netGame, handler, xpid.data());
  return std::string();
}

// Game thread. Does what R15NetPartyRespondToInviteNode's run function does for a resolved index.
std::string FireRespondInvite(std::uint32_t index, bool accept) {
  std::string error;
  void* netGame = NetGame();
  if (netGame == nullptr) return "no NetGame yet";
  auto* defer = reinterpret_cast<DeferredCallU32Fn>(
      Checked(kDeferredCallU32VA, kDeferredCallU32Prologue, "int deferred call", &error));
  void* handler = Checked(accept ? kAcceptInviteHandlerVA : kDismissInviteHandlerVA, kRespondInviteHandlerPrologue,
                          accept ? "accept invite handler" : "dismiss invite handler", &error);
  if (defer == nullptr || handler == nullptr) return error;
  Log(EchoVR::LogLevel::Info,
      "[NEVR.SCENARIO] fire respond_to_invite index=%u accept=%d: posting handler 0x%llx on the NetGame deferred "
      "queue, as R15NetPartyRespondToInviteNode (0x140dddd30) does",
      index, accept ? 1 : 0,
      static_cast<unsigned long long>(accept ? kAcceptInviteHandlerVA : kDismissInviteHandlerVA));
  defer(static_cast<std::uint8_t*>(netGame) + kDeferredQueueOffset, netGame, handler, index);
  return std::string();
}

// ---------------------------------------------------------------------------------------------
// Script-node entry points beyond the three above, each measured in the disassembly (echovr.exe) and done the
// way the node's run function does it: post its handler on the NetGame deferred queue, or call it
// where the node calls it directly (those nodes call directly whenever they run on the game thread
// with the queue's direct flag set, so a call here from the game thread is the same path).
// docs/design/2026-10-01-social-features-test-plan.md has the node catalog.
// ---------------------------------------------------------------------------------------------
constexpr std::uint64_t kDeferredCallNoArgVA = 0x140198460;
constexpr std::array<std::uint8_t, 16> kDeferredCallNoArgPrologue = {0x40, 0x55, 0x56, 0x57, 0x48, 0x83, 0xEC, 0x20,
                                                                     0x83, 0xB9, 0xF8, 0x01, 0x00, 0x00, 0x00, 0x49};
using DeferredCallNoArgFn = void (*)(void* queue, void* target, void* method);

// R15NetInviteUsersNode (0x140ddc700): mode 0 -> 0x140187170 (slot 38); mode 1 -> 0x140187330 (slot 40) or,
// with a user, 0x140187230 (slot 39); mode 2 -> 0x1401874f0 (slot 43) or, with a user, 0x1401873f0 (slot 42).
constexpr std::array<std::uint8_t, 16> kInviteUsersNoArgPrologue = {0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B,
                                                                    0xD9, 0x48, 0x8B, 0x89, 0xD0, 0x28, 0x00, 0x00};
constexpr std::array<std::uint8_t, 16> kInviteUsersUserPrologue = {0x48, 0x89, 0x5C, 0x24, 0x10, 0x57, 0x48, 0x83,
                                                                   0xEC, 0x20, 0x48, 0x8B, 0xD9, 0x48, 0x8B, 0xFA};
// R15NetRequestProfileNode (0x140de01f0) posts 0x1401a1930 with the 16-byte user id.
constexpr std::uint64_t kRequestProfileHandlerVA = 0x1401A1930;
constexpr std::array<std::uint8_t, 16> kRequestProfilePrologue = {0x48, 0x89, 0x5C, 0x24, 0x10, 0x48, 0x89, 0x74,
                                                                  0x24, 0x18, 0x48, 0x89, 0x7C, 0x24, 0x20, 0x55};
// R15NetPartyJoinNode (0x140ddd3a0) calls 0x140189570(netGame, party id) -> slot 2 JoinInternal.
constexpr std::uint64_t kPartyJoinHandlerVA = 0x140189570;
constexpr std::array<std::uint8_t, 16> kPartyJoinPrologue = {0x48, 0x8B, 0x89, 0xC8, 0x47, 0x06, 0x00, 0x48,
                                                             0x85, 0xC9, 0x0F, 0x85, 0x90, 0x0D, 0x48, 0x00};
using PartyJoinFn = void (*)(void* netGame, std::uint64_t partyId);
// R15NetPartyLockNode (0x140ddd870) calls 0x140189f20(netGame, lock, mask): it sets or clears the mask
// in the byte at netGame+0x647ea and, when that byte turns zero/nonzero, sets/clears bit 1 of the
// social object's flags word (the host's joinable bit).
constexpr std::uint64_t kPartyLockHandlerVA = 0x140189F20;
constexpr std::array<std::uint8_t, 16> kPartyLockPrologue = {0x45, 0x33, 0xC9, 0x41, 0x0F, 0xB6, 0xC0, 0x44,
                                                             0x38, 0x89, 0xEA, 0x47, 0x06, 0x00, 0x45, 0x8B};
using PartyLockFn = void (*)(void* netGame, std::uint32_t lock, std::uint8_t mask);
// R15NetPartySetJoinPolicyNode (0x140dde110) calls 0x14018ab90(netGame, policy) -> slot 16.
constexpr std::uint64_t kSetJoinPolicyHandlerVA = 0x14018AB90;
constexpr std::array<std::uint8_t, 16> kSetJoinPolicyPrologue = {0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B,
                                                                 0xD9, 0x48, 0x8B, 0x89, 0xC8, 0x47, 0x06, 0x00};
using SetJoinPolicyFn = void (*)(void* netGame, std::uint32_t policy);
// R15NetVoipMuteSelfNode (0x140de5fc0) posts 0x1401b24a0 with the mute flag (u32 deferred call).
constexpr std::uint64_t kMuteSelfHandlerVA = 0x1401B24A0;
constexpr std::array<std::uint8_t, 16> kMuteSelfPrologue = {0x48, 0x89, 0x5C, 0x24, 0x10, 0x56, 0x48, 0x83,
                                                            0xEC, 0x20, 0x48, 0x83, 0x3D, 0x56, 0x97, 0x51};
// R15NetSocialGroupsSetActiveNode (0x140d8eba0): groups = [netGame+0x2a00] (0x1401b64f0), range-checks
// the index against groups+0x40, then posts 0x1401adf90(groups, index) on the groups' queue.
constexpr std::uint64_t kSocialGroupsVA = 0x1401B64F0;
constexpr std::array<std::uint8_t, 8> kSocialGroupsPrologue = {0x48, 0x8B, 0x81, 0x00, 0x2A, 0x00, 0x00, 0xC3};
constexpr std::uint64_t kSetActiveGroupHandlerVA = 0x1401ADF90;
constexpr std::array<std::uint8_t, 16> kSetActiveGroupPrologue = {0x48, 0x89, 0x5C, 0x24, 0x18, 0x57, 0x48, 0x83,
                                                                  0xEC, 0x30, 0x8B, 0x41, 0x0C, 0x48, 0x8B, 0xD9};
using GroupsFn = void* (*)(void* netGame);
using SetActiveGroupFn = void (*)(void* groups, std::uint64_t index);
// R15NetEnableSocialFeatureNode (0x140ddb650) maps feature 0..4 to mask 1,2,4,8,0xff and calls
// 0x140cd3850(mask, enable), which sets or clears the mask in the u16 at 0x142025bf4.
constexpr std::uint64_t kEnableFeatureVA = 0x140CD3850;
constexpr std::array<std::uint8_t, 16> kEnableFeaturePrologue = {0x44, 0x0F, 0xB7, 0xC1, 0x85, 0xD2, 0x74, 0x09,
                                                                 0x66, 0x44, 0x09, 0x05, 0x94, 0x23, 0x35, 0x01};
constexpr std::uint64_t kSocialFeaturesVA = 0x142025BF4;
using EnableFeatureFn = void (*)(std::uint32_t mask, std::uint32_t enable);
// R15NetSetPartyMemberStringNode / R15NetSetPartyStringNode post 0x1401b07e0 / 0x1401b0940 with
// (netGame, key, value): the member one writes into the JSON slot 30 MemberDataWritable returns, the
// party one into the party JSON (host only).
constexpr std::uint64_t kSetMemberStringHandlerVA = 0x1401B07E0;
constexpr std::array<std::uint8_t, 16> kSetMemberStringPrologue = {0x48, 0x89, 0x6C, 0x24, 0x18, 0x48, 0x89, 0x74,
                                                                   0x24, 0x20, 0x57, 0x48, 0x83, 0xEC, 0x20, 0x48};
constexpr std::uint64_t kSetPartyStringHandlerVA = 0x1401B0940;
constexpr std::array<std::uint8_t, 16> kSetPartyStringPrologue = {0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x74,
                                                                  0x24, 0x10, 0x57, 0x48, 0x83, 0xEC, 0x20, 0x48};
using SetStringFn = void (*)(void* netGame, const char* key, const char* value);
// R15NetRefreshFriendsNode (0x140ddf9a0) posts 0x14019ae10 (no argument) -> slot 45 RefreshFriends.
constexpr std::uint64_t kRefreshFriendsHandlerVA = 0x14019AE10;
constexpr std::array<std::uint8_t, 16> kRefreshFriendsPrologue = {0x48, 0x8B, 0x89, 0xC8, 0x47, 0x06, 0x00, 0x48,
                                                                  0x85, 0xC9, 0x74, 0x0A, 0x48, 0x8B, 0x01, 0x48};
// R15NetRefreshRecentlyMetUsersNode (0x140ddfcc0) posts 0x14019b870 (no argument) -> slot 57.
// CR15NetGame::FindIfPartyHost (echovr.exe 0x14016afc0): what R15NetFindMatchNode (0x140ddb740) posts
// for Find Arena. It runs Find (0x140168500) only when there is no social object or IsHost (slot 24)
// is nonzero; a non-host party member's find is dropped. Takes a 0x48-byte request (disassembly decode,
// 2026-10-02): +0x00 u8 type (0 public), +0x04 u32 (the node's default 3), +0x08 gametype symbol,
// +0x10 level symbol (-1: the node's default), +0x18 group (-1), +0x20 u16[16] slots, +0x40 count.
constexpr std::uint64_t kFindIfPartyHostVA = 0x14016AFC0;
constexpr std::array<std::uint8_t, 16> kFindIfPartyHostPrologue = {0x48, 0x89, 0x5C, 0x24, 0x08, 0x57, 0x48, 0x83,
                                                                   0xEC, 0x40, 0x48, 0x8B, 0xF9, 0x48, 0x8B, 0xDA};
constexpr std::uint64_t kSymbolEchoArena = 0xCB60A4DE7E1CAF73ULL;  // "echo_arena" (symbol_corpus.cpp)

// The game's "clear all new unlocks" (echovr.exe FUN_1401a06c0, size 131): returns at once when the count at
// netGame+0x51c50 is 0; else zeroes it, sets the profile's "newunlocks" key, queues it into the CNSUser's pending
// changes (0x140615030, which ORs the dirty bit 0x1 into CNSUser+0x9c) and dispatches delegate_onnewunlockschanged.
// The CNSUser is the pointer at netGame+0x28d0 (revault disassembly, 0x1401a06c6-0x1401a0738).
constexpr std::uint64_t kClearNewUnlocksVA = 0x1401A06C0;
constexpr std::array<std::uint8_t, 16> kClearNewUnlocksPrologue = {0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x83,
                                                                   0xB9, 0x50, 0x1C, 0x05, 0x00, 0x00, 0x48, 0x8B};
constexpr std::uintptr_t kNewUnlocksCountOffset = 0x51C50;
constexpr std::uintptr_t kNetGameUserOffset = 0x28D0;
constexpr std::uintptr_t kUserDirtyFlagsOffset = 0x9C;
using ClearNewUnlocksFn = void (*)(void* netGame);

// CR15NetGame::AddNewUnlocks (echovr.exe 0x140152c30, size 331; revault auto-names it MergeSortedArrays<...>): appends each
// symbol of the view to the sorted array at netGame+0x51c20 (count at +0x51c50), sorts it, sets the profile's "newunlocks"
// key to null, re-appends every array entry, queues the key (0x140615030) and raises delegate_onnewunlockschanged. The
// second argument is a view {data, count}. First 16 bytes read from revault's disassembly of 0x140152c30.
constexpr std::uint64_t kAddNewUnlocksVA = 0x140152C30;
constexpr std::array<std::uint8_t, 16> kAddNewUnlocksPrologue = {0x40, 0x55, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x89,
                                                                 0x5C, 0x24, 0x40, 0x48, 0x8B, 0xE9, 0x48, 0x89};
struct SymbolView {
  const std::uint64_t* data;
  std::uint64_t count;
};
using AddNewUnlocksFn = void (*)(void* netGame, const SymbolView* items);
using FindIfPartyHostFn = void (*)(void* netGame, void* request);

constexpr std::uint64_t kRefreshRecentlyMetHandlerVA = 0x14019B870;
constexpr std::array<std::uint8_t, 16> kRefreshRecentlyMetPrologue = {0x48, 0x8B, 0x89, 0xC8, 0x47, 0x06, 0x00, 0x48,
                                                                      0x85, 0xC9, 0x74, 0x0A, 0x48, 0x8B, 0x01, 0x48};
// R15NetVoipMuteUserNode (0x140de6110 -> 0x140f47cd0): for a user not in a lobby slot it posts
// 0x1401cc930(netGame, &id16, mute) through 0x140d2ca10, which adds or removes the id in the mute list
// (ids at [netGame+0x64780], count at netGame+0x64788) and stores it in the profile ("mute|users").
// The node's binder only supplies the NetGame; this calls the handler with it directly.
constexpr std::uint64_t kMuteUserHandlerVA = 0x1401CC930;
constexpr std::array<std::uint8_t, 15> kMuteUserPrologue = {0x4C, 0x8B, 0xDC, 0x55, 0x41, 0x54, 0x41, 0x55,
                                                            0x48, 0x83, 0xEC, 0x70, 0x0F, 0xB6, 0x02};
using MuteUserFn = void (*)(void* netGame, const std::uint64_t* id, std::uint32_t mute);
constexpr std::uintptr_t kMuteListOffset = 0x64780;
constexpr std::uintptr_t kMuteCountOffset = 0x64788;
constexpr std::uintptr_t kVoipFlagsOffset = 0x2DA0;  // netGame: pointer to the u64 whose bit 38 is "self muted"
constexpr std::uint64_t kSelfMutedBit = 1ULL << 38;

void* Base() { return EchoVR::g_GameBaseAddress; }

// Early quit lockout (echovr-reconstruction docs/earlyquit_field_analysis.md, 67008866, from the disassembly: Quest
// libr15.so and echovr.exe). CR15NetEarlyQuitPenaltyExpression (0x140d96190) gives the scripts
// lockoutexpiretimestamp = netGame+0x64828 and lockoutcountdownsec = that minus now; every setter writes -1
// there, so no message from the game service starts a countdown. Its lockoutcountdownactive output is the
// constant store `MOV byte ptr [RBX], 0x0` at 0x140d96319. Bit 45 of the flags qword at *(netGame+0x2da0) is the
// countdown flag CR15NetGame::Update (0x1401bbdb0) clears at expiry; bit 46 is showearlyquitwarning.
constexpr std::uintptr_t kEarlyQuitPenaltyTsOffset = 0x64820;
constexpr std::uintptr_t kEarlyQuitExpiryOffset = 0x64828;
constexpr std::uintptr_t kEarlyQuitPenaltyLevelOffset = 0x64844;
// The feature-flag byte CR15NetEarlyQuitFeatureFlagExpression reads (bit N). The stock SNSEarlyQuitFeatureFlags
// callback (Quest CR15NetGame::EarlyQuitFeatureFlagsCB 0x126ac24, PC 0x1401618b0) stores message byte & 0xdd
// and fires delegate_onearlyquitfeatureflagsupdate. The runtime's production hook replaces that callback
// (early_quit_lockout.cpp) and stores the byte as sent, so the mask below is the stock game's, not the runtime's.
// The LOCKOUT bar's script (17d77f27d465760b
// expression_c76e59d9_shouldexecute) needs bit 0 before the penalty event shows anything.
constexpr std::uintptr_t kEarlyQuitFeatureFlagsOffset = 0x64847;
constexpr std::uint8_t kEarlyQuitFeatureFlagsMask = 0xDD;
constexpr std::uint64_t kFeatureFlagsUpdateEvent = 0xC690A8FF1CF8AF99ULL;  // delegate_onearlyquitfeatureflagsupdate
constexpr std::uint64_t kLockoutCountdownBit = 1ULL << 45;
constexpr std::uint64_t kEarlyQuitWarningBit = 1ULL << 46;
constexpr std::uint64_t kPenaltyUpdateEvent = 0xA2E48B35C7CD078FULL;  // delegate_onearlyquitpenaltyupdate
// fcn 0x1400de820: XOR ECX,ECX; JMP 0x141315468 -- time(NULL), the clock Update and the expression compare to.
constexpr std::uint64_t kGameTimeVA = 0x1400DE820;
constexpr std::array<std::uint8_t, 7> kGameTimePrologue = {0x33, 0xC9, 0xE9, 0x41, 0x6C, 0x23, 0x01};
using GameTimeFn = std::int64_t (*)();
// CR15NetGame::DispatchEventToSession (0x1401a9fe0): (netGame, event hash).
constexpr std::uint64_t kDispatchEventVA = 0x1401A9FE0;
constexpr std::array<std::uint8_t, 16> kDispatchEventPrologue = {0x48, 0x89, 0x5C, 0x24, 0x10, 0x48, 0x89, 0x74,
                                                                 0x24, 0x18, 0x57, 0x48, 0x83, 0xEC, 0x30, 0x48};
using DispatchEventFn = void (*)(void* netGame, std::uint64_t event);
constexpr std::uint64_t kCountdownActiveStoreVA = 0x140D96319;
constexpr std::array<std::uint8_t, 3> kCountdownActiveOff = {0xC6, 0x03, 0x00};  // MOV byte ptr [RBX], 0x0
constexpr std::array<std::uint8_t, 3> kCountdownActiveOn = {0xC6, 0x03, 0x01};   // MOV byte ptr [RBX], 0x1

std::uint64_t* NetGameFlags(void* netGame) {
  std::uint64_t* flags = nullptr;
  std::memcpy(&flags, static_cast<const std::uint8_t*>(netGame) + kVoipFlagsOffset, sizeof(flags));
  return flags;
}

// Game thread.
std::string FireEarlyQuit(void* netGame, const nevr_scenario_protocol::Command& cmd) {
  std::string error;
  auto* bytes = static_cast<std::uint8_t*>(netGame);
  std::uint64_t* flags = NetGameFlags(netGame);
  if (flags == nullptr) return "no NetGame flags yet";
  // The runtime detours DispatchEventToSession for its session-event trace (party_invite_gate.cpp), so its
  // prologue is our jump: call through our detour, which runs the original. Anything else is refused.
  void* dispatchTarget = nevr::ResolveVA_Checked(reinterpret_cast<uintptr_t>(Base()), kDispatchEventVA);
  auto* dispatch = reinterpret_cast<DispatchEventFn>(
      nevr_hook_guard::IsOurDetour(dispatchTarget) ? dispatchTarget
                                              : Checked(kDispatchEventVA, kDispatchEventPrologue, "dispatch event", &error));
  if (dispatch == nullptr) return error;
  if (cmd.action == "early_quit_countdown_active") {
    void* store = nevr::ResolveVA_Checked(reinterpret_cast<uintptr_t>(Base()), kCountdownActiveStoreVA);
    if (store == nullptr) return "the countdown-active store address is not in this process";
    const bool isOff = nevr::ValidatePrologue(store, kCountdownActiveOff.data(), kCountdownActiveOff.size());
    const bool isOn = nevr::ValidatePrologue(store, kCountdownActiveOn.data(), kCountdownActiveOn.size());
    if (!isOff && !isOn) return "the countdown-active store at 0x140d96319 is not MOV byte ptr [RBX], 0/1";
    auto want = cmd.flag ? kCountdownActiveOn : kCountdownActiveOff;
    // The store is rewritten on every command by the same owner, so PatchBytesRewrite retires the earlier record of this
    // name first. The expected bytes are the state the check above accepted; a refusal is logged by PatchBytes (#1774).
    const auto& held = isOff ? kCountdownActiveOff : kCountdownActiveOn;
    if (PatchBytesRewrite(store, held.data(), want.data(), want.size(), "early_quit_countdown_active") == FALSE) {
      return "the countdown-active store patch was refused at 0x140d96319 (the run log's Warning names why)";
    }
    Log(EchoVR::LogLevel::Info, "[NEVR.SCENARIO] early quit: lockoutcountdownactive store 0x140d96319 was %d, now %d",
        isOn ? 1 : 0, cmd.flag ? 1 : 0);
  } else if (cmd.action == "dispatch_event") {
    // Raise any session event the way the game does (DispatchEventToSession), to see what a script does with
    // it on its own -- e.g. the PARTY LOCKOUT chain in 17d77f27d465760b starts on 0xd8a114aa7515d439.
    Log(EchoVR::LogLevel::Info, "[NEVR.SCENARIO] dispatch event 0x%016llx to the session",
        static_cast<unsigned long long>(cmd.number));
    dispatch(netGame, cmd.number);
    return std::string();
  } else if (cmd.action == "early_quit_feature_flags") {
    const std::uint8_t before = bytes[kEarlyQuitFeatureFlagsOffset];
    // As the stock callback stores it (& 0xdd), unless raw: the scripts' lockout paths from Find test bit 1, which
    // the stock mask always clears, so only a raw store can show whether that bit is what hides the bar.
    const std::uint8_t sent = static_cast<std::uint8_t>(cmd.number);
    const std::uint8_t stored = cmd.flag ? sent : static_cast<std::uint8_t>(sent & kEarlyQuitFeatureFlagsMask);
    bytes[kEarlyQuitFeatureFlagsOffset] = stored;
    Log(EchoVR::LogLevel::Info,
        "[NEVR.SCENARIO] early quit: feature flags (netGame+0x64847) 0x%02x -> 0x%02x (sent 0x%02x, %s)", before, stored,
        sent, cmd.flag ? "raw, mask skipped" : "& 0xdd, the stock callback's mask");
    dispatch(netGame, kFeatureFlagsUpdateEvent);
    return std::string();
  } else if (cmd.action == "early_quit_warning") {
    *flags = cmd.flag ? (*flags | kEarlyQuitWarningBit) : (*flags & ~kEarlyQuitWarningBit);
    Log(EchoVR::LogLevel::Info, "[NEVR.SCENARIO] early quit: showearlyquitwarning (flags bit 46) = %d", cmd.flag ? 1 : 0);
  } else {  // early_quit_lockout
    auto* gameTime = reinterpret_cast<GameTimeFn>(Checked(kGameTimeVA, kGameTimePrologue, "game time", &error));
    if (gameTime == nullptr) return error;
    const std::int64_t now = gameTime();
    const std::int64_t expiry = cmd.number == 0 ? -1 : now + static_cast<std::int64_t>(cmd.number);
    std::memcpy(bytes + kEarlyQuitExpiryOffset, &expiry, sizeof(expiry));
    *flags = cmd.number == 0 ? (*flags & ~kLockoutCountdownBit) : (*flags | kLockoutCountdownBit);
    Log(EchoVR::LogLevel::Info,
        "[NEVR.SCENARIO] early quit: lockout expiry (netGame+0x64828) = %lld (now %lld, %llu s), countdown flag "
        "(bit 45) = %d",
        static_cast<long long>(expiry), static_cast<long long>(now), static_cast<unsigned long long>(cmd.number),
        cmd.number == 0 ? 0 : 1);
  }
  dispatch(netGame, kPenaltyUpdateEvent);
  return std::string();
}

std::string PostNoArg(void* netGame, void* handler, std::string* error) {
  auto* defer = reinterpret_cast<DeferredCallNoArgFn>(
      Checked(kDeferredCallNoArgVA, kDeferredCallNoArgPrologue, "no-argument deferred call", error));
  if (defer == nullptr || handler == nullptr) return *error;
  defer(static_cast<std::uint8_t*>(netGame) + kDeferredQueueOffset, netGame, handler);
  return std::string();
}

std::string PostUserId(void* netGame, void* handler, const std::string& user, std::string* error) {
  auto* snsUserId = reinterpret_cast<SnsUserIdFn>(Checked(kSnsUserIdVA, kSnsUserIdPrologue, "SNSUserID", error));
  auto* defer = reinterpret_cast<DeferredCallFn>(Checked(kDeferredCallVA, kDeferredCallPrologue, "deferred call", error));
  if (snsUserId == nullptr || defer == nullptr || handler == nullptr) return *error;
  std::array<std::uint64_t, 2> xpid{};
  snsUserId(xpid.data(), user.c_str());
  if ((xpid[0] & 0xF) == 0 || xpid[1] == 0) return "SNSUserID did not parse \"" + user + "\" into a provider and account";
  defer(static_cast<std::uint8_t*>(netGame) + kDeferredQueueOffset, netGame, handler, xpid.data());
  return std::string();
}

// Game thread.
std::string FireAction(const nevr_scenario_protocol::Command& cmd) {
  std::string error;
  if (cmd.action == "ui_text") {
    if (!nevr_ui_text::Ready()) return "the UI text writer is off in this process (see the [NEVR.UI] text writer line)";
    // Posted, not written here: the writer applies it on the frame pacer's thread, retrying until the page exists.
    const nevr_ui_text::Check check =
        nevr_ui_text::Post(nevr_ui_text::Request{{cmd.uiActor, cmd.uiElement}, cmd.value});
    return check == nevr_ui_text::Check::Ok ? std::string() : std::string("ui_text refused: ") + nevr_ui_text::CheckName(check);
  }
  if (cmd.action == "invite_resolve" || cmd.action == "invite_create") {
    // The invite service, driven without the wizard (#1156): the plan is built the way the wizard hook builds it, from the
    // same metric and choices, and submitted to the service the runtime started (network.invite_codes must be on).
    // The code, the token and the body stay out of the log; the answers are read with {"op":"invite_answers"}.
    nevr_invite::Metric metric;
    nevr_invite::Choices choices;
    if (cmd.action == "invite_resolve") {
      metric.kind = nevr_invite::Kind::Join;
      metric.join_code = cmd.value;
    } else {
      metric.kind = nevr_invite::Kind::Create;
      metric.expires_text = cmd.key;
      choices.experience = cmd.inviteExperience;
      choices.mode = cmd.inviteMode;
      choices.map = static_cast<int>(cmd.number);
    }
    const nevr_invite::Plan plan = nevr_invite::PlanRequest(metric, choices, nevr_invite_hook::LevelName);
    if (plan.skip != nevr_invite::Skip::None) {
      return std::string("the invite plan was not made: ") + nevr_invite::NotSentLine(plan.skip, plan.code_len);
    }
    const nevr_invite::Submit submitted = nevr_invite_service::Submit(plan);
    return submitted == nevr_invite::Submit::Queued ? std::string() : std::string("the invite service refused the request (see the [NEVR.INVITE] lines)");
  }
  void* netGame = NetGame();
  if (netGame == nullptr) return "no NetGame yet";
  std::string user = cmd.user;
  if (user == "self") {
    const std::uint64_t self = nevr_social_party::Global().Snapshot().selfId;
    if (self == 0) return "no local user yet";
    user = "OVR-ORG-" + std::to_string(self);
  } else if (user == "other") {
    // Another player the game can show a profile for: the first friend in the roster, else the first
    // person in the recently-met list. The roster is empty on an account with no confirmed friends
    // (the friend list response it was built from carried none), and the recently-met list is still
    // the game's own list of real players, each with the profile action the scenario exercises.
    std::uint64_t otherId = 0;
    if (!nevr_social_roster::Global().IdAt(0, &otherId) || otherId == 0) {
      const std::uint64_t selfId = nevr_social_party::Global().Snapshot().selfId;
      for (const nevr_social_facade::RecentlyMetForTest& person : nevr_social_facade::RecentlyMetUsersForTest()) {
        if (person.id != 0 && person.id != selfId) {
          otherId = person.id;
          break;
        }
      }
    }
    if (otherId == 0) return "no other player known yet: no friend in the roster and no one recently met";
    user = "OVR-ORG-" + std::to_string(otherId);
  }
  {
    std::lock_guard<std::mutex> lock(g_fireMutex);
    g_lastFireUser = user;
  }
  Log(EchoVR::LogLevel::Info, "[NEVR.SCENARIO] fire %s user=%s number=%llu flag=%d party=%llu key=%s",
      cmd.action.c_str(), user.c_str(), static_cast<unsigned long long>(cmd.number), cmd.flag ? 1 : 0,
      static_cast<unsigned long long>(cmd.partyId), cmd.key.c_str());
  if (cmd.action == "invite_users") {
    static constexpr std::uint64_t kNoArg[3] = {0x140187170, 0x140187330, 0x1401874F0};
    if (cmd.number == 0 || user.empty())
      return PostNoArg(netGame, Checked(kNoArg[cmd.number], kInviteUsersNoArgPrologue, "invite users handler", &error), &error);
    const std::uint64_t va = cmd.number == 1 ? 0x140187230 : 0x1401873F0;
    return PostUserId(netGame, Checked(va, kInviteUsersUserPrologue, "invite users handler", &error), user, &error);
  }
  if (cmd.action == "request_profile")
    return PostUserId(netGame, Checked(kRequestProfileHandlerVA, kRequestProfilePrologue, "request profile handler", &error),
                      user, &error);
  if (cmd.action == "party_join_failed_callback") {
    // The game's own handling of a join-failure code (PartyJoinFailedCB 0x140189590: 1 not found,
    // 2 timeout, 3 no permission, 4 locked, 5 full, 6 version, else unknown), without the bridge's
    // mapping of the game service's codes in between.
    nevr_social_facade::FireJoinFailedForTest(static_cast<std::uint32_t>(cmd.number));
    return std::string();
  }
  if (cmd.action == "find_arena") {
    auto* find = reinterpret_cast<FindIfPartyHostFn>(
        Checked(kFindIfPartyHostVA, kFindIfPartyHostPrologue, "find if party host", &error));
    if (find == nullptr) return error;
    // FindIfPartyHost writes the request into the NetClientLobby at *(netGame+0x40), which the game only
    // has once it has entered a lobby (measured: at "logged in" it is null, and the call faulted writing
    // +0x698, run 20261002T093432).
    void* lobby = nullptr;
    std::memcpy(&lobby, static_cast<std::uint8_t*>(netGame) + 0x40, sizeof(lobby));
    if (lobby == nullptr) return "no lobby object yet (the game creates it when it enters a lobby)";
    alignas(8) std::array<std::uint8_t, 0x48> request{};
    const std::uint32_t nodeDefault = 3;
    const std::uint64_t gametype = kSymbolEchoArena;
    const std::uint64_t unset = UINT64_MAX;
    std::memcpy(request.data() + 0x04, &nodeDefault, sizeof(nodeDefault));
    std::memcpy(request.data() + 0x08, &gametype, sizeof(gametype));
    std::memcpy(request.data() + 0x10, &unset, sizeof(unset));
    std::memcpy(request.data() + 0x18, &unset, sizeof(unset));
    find(netGame, request.data());
    return std::string();
  }
  if (cmd.action == "add_new_unlocks") {
    auto* add = reinterpret_cast<AddNewUnlocksFn>(
        Checked(kAddNewUnlocksVA, kAddNewUnlocksPrologue, "add new unlocks", &error));
    if (add == nullptr) return error;
    auto* bytes = static_cast<std::uint8_t*>(netGame);
    std::uint64_t countBefore = 0;
    std::memcpy(&countBefore, bytes + kNewUnlocksCountOffset, sizeof(countBefore));
    const std::uint64_t item = cmd.number;
    const SymbolView view{&item, 1};
    add(netGame, &view);
    std::uint64_t countAfter = 0;
    std::memcpy(&countAfter, bytes + kNewUnlocksCountOffset, sizeof(countAfter));
    Log(EchoVR::LogLevel::Info, "[NEVR.SCENARIO] add_new_unlocks item=0x%016llx count_before=%llu count_after=%llu",
        static_cast<unsigned long long>(item), static_cast<unsigned long long>(countBefore),
        static_cast<unsigned long long>(countAfter));
    return std::string();
  }
  if (cmd.action == "clear_new_unlocks") {
    // The runtime hooks the clear (patch/new_unlocks_clear.cpp), so its prologue is our jump: call through our detour, which runs the
    // original. Anything else is checked against the game's bytes.
    void* clearTarget = nevr::ResolveVA_Checked(reinterpret_cast<uintptr_t>(Base()), kClearNewUnlocksVA);
    auto* clear = reinterpret_cast<ClearNewUnlocksFn>(
        nevr_hook_guard::IsOurDetour(clearTarget) ? clearTarget
                                                  : Checked(kClearNewUnlocksVA, kClearNewUnlocksPrologue, "clear new unlocks", &error));
    if (clear == nullptr) return error;
    auto* bytes = static_cast<std::uint8_t*>(netGame);
    std::uint64_t countBefore = 0;
    std::memcpy(&countBefore, bytes + kNewUnlocksCountOffset, sizeof(countBefore));
    if (countBefore == 0 && cmd.number != 0) {
      const std::uint64_t seeded = cmd.number;
      std::memcpy(bytes + kNewUnlocksCountOffset, &seeded, sizeof(seeded));
      Log(EchoVR::LogLevel::Info, "[NEVR.SCENARIO] clear_new_unlocks seeded the count: 0 -> %llu (the game held none)",
          static_cast<unsigned long long>(seeded));
    }
    void* user = nullptr;
    std::memcpy(&user, bytes + kNetGameUserOffset, sizeof(user));
    std::uint32_t dirtyBefore = 0;
    std::uint32_t dirtyAfter = 0;
    if (user != nullptr) std::memcpy(&dirtyBefore, static_cast<std::uint8_t*>(user) + kUserDirtyFlagsOffset, sizeof(dirtyBefore));
    clear(netGame);
    std::uint64_t countAfter = 0;
    std::memcpy(&countAfter, bytes + kNewUnlocksCountOffset, sizeof(countAfter));
    if (user != nullptr) std::memcpy(&dirtyAfter, static_cast<std::uint8_t*>(user) + kUserDirtyFlagsOffset, sizeof(dirtyAfter));
    Log(EchoVR::LogLevel::Info,
        "[NEVR.SCENARIO] clear_new_unlocks count_before=%llu count_after=%llu user=%s dirty_flags_before=0x%x "
        "dirty_flags_after=0x%x",
        static_cast<unsigned long long>(countBefore), static_cast<unsigned long long>(countAfter),
        user != nullptr ? "present" : "null", dirtyBefore, dirtyAfter);
    return std::string();
  }
  if (cmd.action == "party_join") {
    auto* join = reinterpret_cast<PartyJoinFn>(Checked(kPartyJoinHandlerVA, kPartyJoinPrologue, "party join handler", &error));
    if (join == nullptr) return error;
    join(netGame, cmd.partyId);
    return std::string();
  }
  if (cmd.action == "party_lock") {
    auto* lock = reinterpret_cast<PartyLockFn>(Checked(kPartyLockHandlerVA, kPartyLockPrologue, "party lock handler", &error));
    if (lock == nullptr) return error;
    lock(netGame, cmd.flag ? 1U : 0U, static_cast<std::uint8_t>(cmd.number));
    return std::string();
  }
  if (cmd.action == "set_join_policy") {
    auto* policy = reinterpret_cast<SetJoinPolicyFn>(
        Checked(kSetJoinPolicyHandlerVA, kSetJoinPolicyPrologue, "set join policy handler", &error));
    if (policy == nullptr) return error;
    policy(netGame, static_cast<std::uint32_t>(cmd.number));
    return std::string();
  }
  if (cmd.action == "voip_mute_self") {
    auto* defer = reinterpret_cast<DeferredCallU32Fn>(
        Checked(kDeferredCallU32VA, kDeferredCallU32Prologue, "int deferred call", &error));
    void* handler = Checked(kMuteSelfHandlerVA, kMuteSelfPrologue, "mute self handler", &error);
    if (defer == nullptr || handler == nullptr) return error;
    defer(static_cast<std::uint8_t*>(netGame) + kDeferredQueueOffset, netGame, handler, cmd.flag ? 1U : 0U);
    return std::string();
  }
  if (cmd.action == "voip_mute_user") {
    auto* snsUserId = reinterpret_cast<SnsUserIdFn>(Checked(kSnsUserIdVA, kSnsUserIdPrologue, "SNSUserID", &error));
    auto* mute = reinterpret_cast<MuteUserFn>(Checked(kMuteUserHandlerVA, kMuteUserPrologue, "mute user handler", &error));
    if (snsUserId == nullptr || mute == nullptr) return error;
    std::array<std::uint64_t, 2> xpid{};
    snsUserId(xpid.data(), user.c_str());
    if ((xpid[0] & 0xF) == 0 || xpid[1] == 0) return "SNSUserID did not parse \"" + user + "\"";
    mute(netGame, xpid.data(), cmd.flag ? 1U : 0U);
    return std::string();
  }
  if (cmd.action == "social_groups_set_active") {
    auto* groupsOf = reinterpret_cast<GroupsFn>(Checked(kSocialGroupsVA, kSocialGroupsPrologue, "social groups getter", &error));
    auto* setActive = reinterpret_cast<SetActiveGroupFn>(
        Checked(kSetActiveGroupHandlerVA, kSetActiveGroupPrologue, "set active group handler", &error));
    if (groupsOf == nullptr || setActive == nullptr) return error;
    void* groups = groupsOf(netGame);
    if (groups == nullptr) return "no social groups object";
    std::uint64_t count = 0;
    std::memcpy(&count, static_cast<const std::uint8_t*>(groups) + 0x40, sizeof(count));
    std::uint64_t index = cmd.number;
    if (index == nevr_scenario_protocol::kCurrentGroup) {
      std::uint32_t active = 0;
      std::memcpy(&active, static_cast<const std::uint8_t*>(groups) + 0xC, sizeof(active));
      index = active;
    }
    if (index >= count) return "group index " + std::to_string(index) + " >= " + std::to_string(count) + " groups";
    Log(EchoVR::LogLevel::Info, "[NEVR.SCENARIO] social group set active index=%llu of %llu",
        static_cast<unsigned long long>(index), static_cast<unsigned long long>(count));
    setActive(groups, index);
    return std::string();
  }
  if (cmd.action == "enable_social_feature") {
    static constexpr std::uint32_t kMasks[5] = {1, 2, 4, 8, 0xFF};
    auto* enable = reinterpret_cast<EnableFeatureFn>(
        Checked(kEnableFeatureVA, kEnableFeaturePrologue, "enable social feature", &error));
    if (enable == nullptr) return error;
    enable(kMasks[cmd.number], cmd.flag ? 1U : 0U);
    return std::string();
  }
  if (cmd.action == "set_party_member_string" || cmd.action == "set_party_string") {
    const bool member = cmd.action == "set_party_member_string";
    auto* set = reinterpret_cast<SetStringFn>(
        member ? Checked(kSetMemberStringHandlerVA, kSetMemberStringPrologue, "set member string handler", &error)
               : Checked(kSetPartyStringHandlerVA, kSetPartyStringPrologue, "set party string handler", &error));
    if (set == nullptr) return error;
    std::array<char, 0x40> key{};
    std::array<char, 0x40> value{};
    std::memcpy(key.data(), cmd.key.data(), cmd.key.size());
    std::memcpy(value.data(), cmd.value.data(), cmd.value.size());
    set(netGame, key.data(), value.data());
    return std::string();
  }
  if (cmd.action == "early_quit_lockout" || cmd.action == "early_quit_countdown_active" ||
      cmd.action == "early_quit_warning" || cmd.action == "early_quit_feature_flags" || cmd.action == "dispatch_event")
    return FireEarlyQuit(netGame, cmd);
  if (cmd.action == "refresh_friends")
    return PostNoArg(netGame, Checked(kRefreshFriendsHandlerVA, kRefreshFriendsPrologue, "refresh friends handler", &error),
                     &error);
  if (cmd.action == "refresh_recently_met")
    return PostNoArg(netGame, Checked(kRefreshRecentlyMetHandlerVA, kRefreshRecentlyMetPrologue, "refresh recently met handler",
                                      &error), &error);
  return "unknown action " + cmd.action;
}

// What the game itself holds for the actions above, for the runner to check against.
nlohmann::json GameStateJson() {
  nlohmann::json out = nlohmann::json::object();
  void* netGame = NetGame();
  std::uint16_t features = 0;
  std::memcpy(&features, static_cast<const std::uint8_t*>(Base()) + (kSocialFeaturesVA - 0x140000000ULL), sizeof(features));
  out["social_features"] = features;
  if (netGame == nullptr) return out;
  const auto* bytes = static_cast<const std::uint8_t*>(netGame);
  const std::uint64_t* voipFlags = nullptr;
  std::memcpy(&voipFlags, bytes + kVoipFlagsOffset, sizeof(voipFlags));
  if (voipFlags != nullptr) out["self_muted"] = (*voipFlags & kSelfMutedBit) != 0;
  std::uint64_t muteCount = 0;
  const std::uint64_t* muteList = nullptr;
  std::memcpy(&muteCount, bytes + kMuteCountOffset, sizeof(muteCount));
  std::memcpy(&muteList, bytes + kMuteListOffset, sizeof(muteList));
  nlohmann::json muted = nlohmann::json::array();
  for (std::uint64_t i = 0; muteList != nullptr && i < muteCount && i < 256; ++i) muted.push_back(muteList[i * 2 + 1]);
  out["muted_users"] = muted;
  const void* groups = nullptr;
  std::memcpy(&groups, bytes + 0x2A00, sizeof(groups));
  if (groups != nullptr) {
    std::uint32_t active = 0;
    std::uint64_t count = 0;
    std::memcpy(&active, static_cast<const std::uint8_t*>(groups) + 0xC, sizeof(active));
    std::memcpy(&count, static_cast<const std::uint8_t*>(groups) + 0x40, sizeof(count));
    out["social_group_active"] = active;
    out["social_group_count"] = count;
  }
  // Early quit state (FireEarlyQuit above): what the penalty expression reads, and the countdown store.
  std::int64_t penaltyTs = 0;
  std::int64_t expiry = 0;
  std::memcpy(&penaltyTs, bytes + kEarlyQuitPenaltyTsOffset, sizeof(penaltyTs));
  std::memcpy(&expiry, bytes + kEarlyQuitExpiryOffset, sizeof(expiry));
  nlohmann::json earlyQuit = {{"penalty_ts", penaltyTs},
                              {"lockout_expiry", expiry},
                              {"penalty_level", bytes[kEarlyQuitPenaltyLevelOffset]},
                              {"feature_flags", bytes[kEarlyQuitFeatureFlagsOffset]}};
  if (voipFlags != nullptr) {
    earlyQuit["countdown_flag"] = (*voipFlags & kLockoutCountdownBit) != 0;
    earlyQuit["warning_flag"] = (*voipFlags & kEarlyQuitWarningBit) != 0;
  }
  if (const void* store = nevr::ResolveVA_Checked(reinterpret_cast<uintptr_t>(Base()), kCountdownActiveStoreVA))
    earlyQuit["countdown_active_store"] = static_cast<const std::uint8_t*>(store)[2];
  out["early_quit"] = earlyQuit;
  return out;
}

nlohmann::json StateJson() {
  nlohmann::json out;
  out["ok"] = true;
  out["netgame"] = NetGame() != nullptr;
  const nevr_social_facade::PartyStateForTest party = nevr_social_facade::PartyForTest();
  out["party"] = {{"id", party.partyId},           {"room", party.roomId},
                  {"joining", party.joining},      {"joinable", party.joinable},
                  {"locked", party.locked},        {"join_policy", party.joinPolicy},
                  {"share_dirty", party.shareDirty},
                  {"members", party.memberIds},
                  {"member_data", party.memberData},
                  {"data", party.partyData},
                  {"party_data_shared", party.partyDataShared},
                  {"member_data_shared", party.memberDataShared},
                  {"last_shared", party.lastShared}};
  nlohmann::json friends = nlohmann::json::array();
  std::uint64_t id = 0;
  for (std::uint32_t index = 0; nevr_social_roster::Global().IdAt(index, &id); ++index) {
    friends.push_back({{"id", id},
                       {"online", nevr_social_roster::Global().OnlineAt(index)},
                       {"invitable", nevr_social_facade::FriendInvitableForTest(id)},
                       {"text", nevr_social_roster::Global().StatusTextAt(index)},
                       {"party", nevr_social_roster::Global().PartyIdAt(index)}});
  }
  out["friends"] = friends;
  nlohmann::json recent = nlohmann::json::array();
  for (const nevr_social_facade::RecentlyMetForTest& user : nevr_social_facade::RecentlyMetUsersForTest()) {
    recent.push_back({{"id", user.id}, {"name", user.name}, {"status", user.status}, {"text", user.text},
                      {"invitable", user.invitable}, {"joinable", user.joinable}, {"party", user.partyId}});
  }
  out["recently_met"] = {{"refreshing", nevr_social_facade::RecentlyMetRefreshingForTest()},
                         {"count", recent.size()},
                         {"users", recent}};
  nlohmann::json invites = nlohmann::json::array();
  for (const nevr_social_facade::InviteForTest& invite : nevr_social_facade::InvitesForTest()) {
    invites.push_back({{"party", invite.partyId}, {"sender", invite.senderId}});
  }
  out["invites"] = invites;
  out["game"] = GameStateJson();
  return out;
}

nlohmann::json Fail(const std::string& why) { return {{"ok", false}, {"error", why}}; }

// The invite answers the menu applier has taken, each handed over once; an answer is here from the frame after it arrived. This
// is the test endpoint's own channel, never the log: a created code is the product of the call, so it is in the reply (the log
// carries only its length and fingerprint). The applier is the service's one reader, so the endpoint reads its record.
nlohmann::json InviteAnswersJson() {
  nlohmann::json answers = nlohmann::json::array();
  for (const nevr_invite::Answer& answer : nevr_invite_apply::TakeKeptForTest()) {
    nlohmann::json row = {{"op", answer.op == nevr_invite::Op::Create ? "create" : "resolve"},
                          {"sent", answer.sent},
                          {"status", answer.status},
                          {"result", nevr_invite::ResultName(answer.result)},
                          {"via_status", answer.via_status}};
    if (!answer.refusal_message.empty()) row["message"] = answer.refusal_message;
    if (answer.result == nevr_invite::Result::Ok) {
      if (const auto created = nevr_invite::ParseCreated(answer.body)) {
        row["code"] = created->code;
        row["match_id"] = created->match_id;
        row["expires"] = created->expires_text;
      } else if (const auto resolved = nevr_invite::ParseResolved(answer.body)) {
        row["match_id"] = resolved->match_id;
      } else {
        row["unparsed_body_bytes"] = answer.body.size();
      }
    }
    answers.push_back(std::move(row));
  }
  return {{"ok", true}, {"answers", answers}};
}

nlohmann::json Handle(const std::string& line) {
  nevr_scenario_protocol::Command cmd;
  std::string error;
  if (!nevr_scenario_protocol::ParseCommand(line, &cmd, &error)) return Fail(error);
  switch (cmd.op) {
    case nevr_scenario_protocol::Op::kPassMark: {
      // #2875 (brief 20, B1 harness): one Info line per pass boundary, written from the control thread; nothing per frame.
      const std::string text = nevr_scenario_protocol::PassMarkerText(cmd.passEdge, cmd.passIndex);
      // #2876 (B1 items 2 and 7): the pass edge first, so at the end its "selected:" line and counts line fall inside the pass's
      // window, before the "pass end" marker. pass_edge: whether the edge was taken (PassEdge's return).
      const bool edgeTaken = nevr_combat::pass_edge::PassEdge(cmd.passEdge == "start");
      Log(EchoVR::LogLevel::Info, "[NEVR.SCENARIO] %s", text.c_str());
      return {{"ok", true}, {"marked", text}, {"pass_edge", edgeTaken}};
    }
    case nevr_scenario_protocol::Op::kState:
      return StateJson();
    case nevr_scenario_protocol::Op::kInviteAnswers:
      return InviteAnswersJson();
    case nevr_scenario_protocol::Op::kAbilityActivate: {
      // #2365: runs on the game thread (OnFrame), where the game's own send runs.
      auto request = std::make_shared<FireRequest>();
      const bool active = cmd.active;
      request->job = [active] { return nevr_ability_probe::SendActivateForTest(active); };
      std::future<std::string> done = request->result.get_future();
      {
        std::lock_guard<std::mutex> lock(g_fireMutex);
        g_fireQueue.push_back(request);
      }
      if (done.wait_for(std::chrono::seconds(120)) != std::future_status::ready) {
        return Fail("no game frame tick ran ability_activate within 120 s");
      }
      const std::string why = done.get();
      if (!why.empty()) return Fail(why);
      return {{"ok", true}, {"sent", true}};
    }
    case nevr_scenario_protocol::Op::kSelectTacMod: {
      // #2875 (brief 20): the tac mod slot is set by the game's own setter, on the game thread (OnFrame).
      constexpr int kSelectWaitSeconds = 120;
      auto request = std::make_shared<FireRequest>();
      const std::uint64_t symbol = cmd.tacSymbol;
      request->job = [symbol] { return nevr_scenario_tac_mod_select::SelectForTest(symbol); };
      std::future<std::string> done = request->result.get_future();
      {
        std::lock_guard<std::mutex> lock(g_fireMutex);
        g_fireQueue.push_back(request);
      }
      if (done.wait_for(std::chrono::seconds(kSelectWaitSeconds)) != std::future_status::ready) {
        return Fail("no game frame tick ran select_tac_mod within " + std::to_string(kSelectWaitSeconds) + " s");
      }
      const std::string why = done.get();
      if (!why.empty()) return Fail(why);
      return {{"ok", true}, {"sent", true}};
    }
    case nevr_scenario_protocol::Op::kReadLocalEquip: {
      // #2875 (U5): the client's own tac-mod record, read on the game thread; the reply carries the tac mod's text.
      constexpr int kReadWaitSeconds = 120;
      auto request = std::make_shared<FireRequest>();
      auto tacText = std::make_shared<std::string>();
      const std::string phase = cmd.localPhase;
      request->job = [phase, tacText] {
        std::string why;
        if (!nevr_ability_probe::ReadLocalEquipForTest(phase, tacText.get(), &why)) return why;
        return std::string();
      };
      std::future<std::string> done = request->result.get_future();
      {
        std::lock_guard<std::mutex> lock(g_fireMutex);
        g_fireQueue.push_back(request);
      }
      if (done.wait_for(std::chrono::seconds(kReadWaitSeconds)) != std::future_status::ready) {
        return Fail("no game frame tick ran read_local_equip within " + std::to_string(kReadWaitSeconds) + " s");
      }
      const std::string why = done.get();
      if (!why.empty()) return Fail(why);
      return {{"ok", true}, {"phase", phase}, {"tac_mod", *tacText}};
    }
    case nevr_scenario_protocol::Op::kDamage: {
      // One player on the dedicated server takes the damage through the game's ProcessDamageServer, on the game thread (OnFrame), where
      // the damage path runs (scenario/damage_op.h).
      // The queue is drained by whichever thread reaches the per-frame dispatcher (OnFrame is not guarded by the loop thread), so a drain
      // on another thread answers not_game_thread with nothing read, and the request is queued again until the loop thread runs it or
      // the wait ends. Only this op asks again; the other ops are unchanged.
      constexpr int kDamageWaitSeconds = 120;
      const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(kDamageWaitSeconds);
      const nevr_scenario_damage::Request damage = cmd.damage;
      std::string why;
      // A request still queued when the wait ends is dropped by its job, so no damage lands after the endpoint has answered.
      auto expired = std::make_shared<std::atomic<bool>>(false);
      for (;;) {
        auto request = std::make_shared<FireRequest>();
        auto applied = std::make_shared<nlohmann::json>();
        auto refusal = std::make_shared<nevr_scenario_damage::Refusal>(nevr_scenario_damage::Refusal::kFaulted);
        request->job = [damage, applied, refusal, expired] {
          if (expired->load()) return std::string("expired");
          return nevr_scenario_damage::DamageForTest(damage, applied.get(), refusal.get());
        };
        std::future<std::string> done = request->result.get_future();
        {
          std::lock_guard<std::mutex> lock(g_fireMutex);
          g_fireQueue.push_back(request);
        }
        if (done.wait_until(deadline) != std::future_status::ready) {
          expired->store(true);
          return Fail(why.empty() ? "no game frame tick ran damage within " + std::to_string(kDamageWaitSeconds) + " s" : why);
        }
        why = done.get();
        if (*refusal == nevr_scenario_damage::Refusal::kNotGameThread) continue;
        if (!why.empty()) return Fail(why);
        return *applied;
      }
    }
    case nevr_scenario_protocol::Op::kPressButtons: {
      // Order 3 (nr-five): the held bits go into the input state the game reads, through the input filter hook (the owner of the
      // game's input). The hook and the one filter are put in place on the first press; a press after that only re-arms.
      static nevr_scenario_button_press::ButtonPress press;
      static std::once_flag filterOnce;
      static bool filterReady = false;
      std::call_once(filterOnce, [] {
        const bool hooked = nevr_input::hook::Install(reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr)));
        filterReady = hooked && nevr_input::hook::RegisterFilter(+[](nevr_input::OvrInputState& state) { press.Apply(state); }) !=
                                    nevr_input::kNoFilterId;
      });
      if (!filterReady) return Fail("press_buttons: the input filter hook is not installed (see the [NEVR.PATCH] input filter line)");
      const auto armed = press.Arm(static_cast<std::uint32_t>(cmd.number), cmd.polls);
      if (armed != nevr_scenario_button_press::ArmResult::kArmed) return Fail("press_buttons: the press was refused");
      Log(EchoVR::LogLevel::Info,
          "[NEVR.SCENARIO] press_buttons armed buttons=0x%08x polls=%u (the bits are set in the game's input state for that many polls)",
          static_cast<unsigned>(cmd.number), static_cast<unsigned>(cmd.polls));
      return {{"ok", true}, {"armed", true}};
    }
    case nevr_scenario_protocol::Op::kMcValues: {
      // The scripted motion controller: the handlers go into the mc class's vtable on the first op; the device's answers are read by the
      // game on its own threads, so a change is applied at once (atomic stores), without a frame hop.
      if (const std::string why = nevr_mc_device::Install(); !why.empty()) return Fail(why);
      nevr_mc_device::ControlArgs args;
      args.enable = cmd.mcEnable;
      for (std::size_t i = 0; i < nevr_scenario_mc::kInputCount; ++i) {
        args.hasValue[i] = cmd.mcHasValue[i];
        args.value[i] = cmd.mcValue[i];
      }
      if (const std::string why = nevr_mc_device::Control(args); !why.empty()) return Fail(why);
      return {{"ok", true}, {"enable", args.enable}};
    }
    case nevr_scenario_protocol::Op::kInjectFriendStatus: {
      Log(EchoVR::LogLevel::Info, "[NEVR.SCENARIO] inject FriendStatusNotify id=%llu status=%u",
          static_cast<unsigned long long>(cmd.friendId), static_cast<unsigned>(cmd.status));
      const std::string frame = nevr_scenario_protocol::BuildFriendStatusNotify(cmd.friendId, cmd.status);
      if (!InjectServerFrameForTest(frame, &error)) return Fail(error);
      return {{"ok", true}};
    }
    case nevr_scenario_protocol::Op::kInjectFriendNotify: {
      Log(EchoVR::LogLevel::Info, "[NEVR.SCENARIO] inject %s id=%llu", cmd.notifyName.c_str(),
          static_cast<unsigned long long>(cmd.friendId));
      const nevr_scenario_protocol::FriendNotify* notify = nevr_scenario_protocol::FindFriendNotify(cmd.notifyName);
      if (notify == nullptr) return Fail("unknown notify " + cmd.notifyName);
      if (!InjectServerFrameForTest(nevr_scenario_protocol::BuildFriendNotify(*notify, cmd.friendId), &error)) return Fail(error);
      return {{"ok", true}};
    }
    case nevr_scenario_protocol::Op::kInjectPartyInvite: {
      Log(EchoVR::LogLevel::Info, "[NEVR.SCENARIO] inject PartyInviteNotify party=%llu inviter=%llu",
          static_cast<unsigned long long>(cmd.partyId), static_cast<unsigned long long>(cmd.inviterId));
      if (!InjectServerFrameForTest(nevr_scenario_protocol::BuildPartyInviteNotify(cmd.partyId, cmd.inviterId), &error)) {
        return Fail(error);
      }
      return {{"ok", true}};
    }
    case nevr_scenario_protocol::Op::kInjectPartyJoinFailure: {
      Log(EchoVR::LogLevel::Info, "[NEVR.SCENARIO] inject PartyJoinFailure party=%llu code=%u",
          static_cast<unsigned long long>(cmd.partyId), static_cast<unsigned>(cmd.failureCode));
      if (!InjectServerFrameForTest(nevr_scenario_protocol::BuildPartyJoinFailure(cmd.partyId, cmd.failureCode), &error)) {
        return Fail(error);
      }
      return {{"ok", true}};
    }
    case nevr_scenario_protocol::Op::kInjectFriendPresence: {
      Log(EchoVR::LogLevel::Info, "[NEVR.SCENARIO] inject FriendPresenceNotify id=%llu party=%llu joinable=%d text=%s",
          static_cast<unsigned long long>(cmd.friendId), static_cast<unsigned long long>(cmd.partyId), cmd.flag ? 1 : 0,
          cmd.value.c_str());
      if (!InjectServerFrameForTest(nevr_scenario_protocol::BuildFriendPresenceNotify(cmd.friendId, cmd.partyId, cmd.flag, cmd.value),
                                    &error)) {
        return Fail(error);
      }
      return {{"ok", true}};
    }
    case nevr_scenario_protocol::Op::kInjectPartyMember: {
      const std::uint64_t party = cmd.partyId != 0 ? cmd.partyId : nevr_social_facade::PartyForTest().partyId;
      if (party == 0) return Fail("inject " + cmd.notifyName + ": no current party and no \"party\" given");
      Log(EchoVR::LogLevel::Info, "[NEVR.SCENARIO] inject %s party=%llu member=%llu", cmd.notifyName.c_str(),
          static_cast<unsigned long long>(party), static_cast<unsigned long long>(cmd.memberId));
      if (!InjectServerFrameForTest(nevr_scenario_protocol::BuildPartyMemberNotify(cmd.notifyName.c_str(), party, cmd.memberId),
                                    &error)) {
        return Fail(error);
      }
      return {{"ok", true}};
    }
    case nevr_scenario_protocol::Op::kInjectRecentlyMet: {
      Log(EchoVR::LogLevel::Info, "[NEVR.SCENARIO] inject RecentlyMetListResponse users=%zu", cmd.people.size());
      if (!InjectServerFrameForTest(nevr_scenario_protocol::BuildRecentlyMetListResponse(cmd.people), &error)) return Fail(error);
      return {{"ok", true}};
    }
    case nevr_scenario_protocol::Op::kInjectPartyData: {
      const std::uint64_t party = cmd.partyId != 0 ? cmd.partyId : nevr_social_facade::PartyForTest().partyId;
      if (party == 0) return Fail("inject PartyDataNotify: no current party and no \"party\" given");
      Log(EchoVR::LogLevel::Info, "[NEVR.SCENARIO] inject PartyDataNotify party=%llu member=%llu bytes=%zu",
          static_cast<unsigned long long>(party), static_cast<unsigned long long>(cmd.memberId), cmd.value.size());
      if (!InjectServerFrameForTest(nevr_scenario_protocol::BuildPartyDataNotify(party, cmd.memberId, 1, cmd.value), &error))
        return Fail(error);
      return {{"ok", true}};
    }
    case nevr_scenario_protocol::Op::kFireFriendInvite:
    case nevr_scenario_protocol::Op::kFireAddFriend:
    case nevr_scenario_protocol::Op::kFireRespondInvite:
    case nevr_scenario_protocol::Op::kFireAction: {
      auto request = std::make_shared<FireRequest>();
      if (cmd.op == nevr_scenario_protocol::Op::kFireAction)
        request->job = [cmd] { return FireAction(cmd); };
      else if (cmd.op == nevr_scenario_protocol::Op::kFireRespondInvite)
        request->job = [cmd] { return FireRespondInvite(cmd.inviteIndex, cmd.accept); };
      else
        request->job = [cmd] { return FireNode(cmd.op == nevr_scenario_protocol::Op::kFireAddFriend, cmd.user); };
      std::future<std::string> done = request->result.get_future();
      {
        std::lock_guard<std::mutex> lock(g_fireMutex);
        g_fireQueue.push_back(request);
      }
      // A client entering the social lobby spends a long time in one frame loading a level (a 98 s
      // level load was measured on 2026-10-18); a fire posted in that window waits for the next tick,
      // not a hung game. 120 s covers the load and still fails a game that never ticks again (#674).
      if (done.wait_for(std::chrono::seconds(120)) != std::future_status::ready) {
        return Fail("no game frame tick ran the fire within 120 s");
      }
      const std::string why = done.get();
      if (!why.empty()) return Fail(why);
      nlohmann::json reply = {{"ok", true}, {"posted", true}};
      if (cmd.op == nevr_scenario_protocol::Op::kFireAction) {
        std::lock_guard<std::mutex> lock(g_fireMutex);
        reply["user"] = g_lastFireUser;
      }
      return reply;
    }
  }
  return Fail("unhandled op");
}

void SendLine(SOCKET client, const std::string& text) {
  const std::string line = text + "\n";
  std::size_t sent = 0;
  while (sent < line.size()) {
    const int n = send(client, line.data() + sent, static_cast<int>(line.size() - sent), 0);
    if (n <= 0) return;
    sent += static_cast<std::size_t>(n);
  }
}

void Serve(SOCKET client) {
  std::string buffer;
  std::array<char, 4096> chunk{};
  while (!g_stop.load()) {
    const int n = recv(client, chunk.data(), static_cast<int>(chunk.size()), 0);
    if (n <= 0) return;
    buffer.append(chunk.data(), static_cast<std::size_t>(n));
    std::size_t newline = 0;
    while ((newline = buffer.find('\n')) != std::string::npos) {
      const std::string line = buffer.substr(0, newline);
      buffer.erase(0, newline + 1);
      if (line.empty()) continue;
      const nlohmann::json reply = Handle(line);
      if (!reply.value("ok", false)) {
        Log(EchoVR::LogLevel::Warning, "[NEVR.SCENARIO] command failed: %s", reply.value("error", "").c_str());
      }
      SendLine(client, reply.dump());
    }
  }
}

void AcceptLoop() {
  while (!g_stop.load()) {
    const SOCKET client = accept(g_listen.load(), nullptr, nullptr);
    if (client == INVALID_SOCKET) return;  // Stop() closed the listener
    g_client.store(client);
    Serve(client);
    // Whoever takes it out of g_client closes it: this loop, or Stop() racing it.
    const SOCKET owned = g_client.exchange(INVALID_SOCKET);
    if (owned != INVALID_SOCKET) closesocket(owned);
  }
}

}  // namespace

void Start() {
  nevr_invite_apply::KeepForTest(true);  // the applier keeps the answers this endpoint reports (a release build never does)
  WSADATA wsa{};
  if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
    Log(EchoVR::LogLevel::Error, "[NEVR.SCENARIO] control endpoint not started: WSAStartup failed");
    return;
  }
  const SOCKET listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  addr.sin_port = 0;
  int len = static_cast<int>(sizeof(addr));
  if (listener == INVALID_SOCKET || bind(listener, reinterpret_cast<sockaddr*>(&addr), len) != 0 ||
      listen(listener, 1) != 0 || getsockname(listener, reinterpret_cast<sockaddr*>(&addr), &len) != 0) {
    Log(EchoVR::LogLevel::Error, "[NEVR.SCENARIO] control endpoint not started: socket setup failed (wsa=%d)",
        WSAGetLastError());
    if (listener != INVALID_SOCKET) closesocket(listener);
    return;
  }
  g_listen.store(listener);
  g_thread = new std::thread(AcceptLoop);
  Log(EchoVR::LogLevel::Info, "[NEVR.SCENARIO] control listening on 127.0.0.1:%u (test build only)",
      static_cast<unsigned>(ntohs(addr.sin_port)));
}

void OnFrame() {
  std::deque<std::shared_ptr<FireRequest>> pending;
  {
    std::lock_guard<std::mutex> lock(g_fireMutex);
    pending.swap(g_fireQueue);
  }
  for (const auto& request : pending) request->result.set_value(request->job());
}

void Stop() {
  g_stop.store(true);
  const SOCKET listener = g_listen.exchange(INVALID_SOCKET);
  if (listener != INVALID_SOCKET) closesocket(listener);
  const SOCKET client = g_client.exchange(INVALID_SOCKET);
  if (client != INVALID_SOCKET) closesocket(client);
  if (g_thread != nullptr && g_thread->joinable()) g_thread->join();
  Log(EchoVR::LogLevel::Info, "[NEVR.SCENARIO] control endpoint stopped");
}

}  // namespace nevr_scenario_control
