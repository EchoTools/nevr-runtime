#include "combat/item_use/cooldown_node_use.h"

#include <winsock2.h>
#include <windows.h>

#include <atomic>
#include <cstring>
#include <string>

#include "combat/item_use/cooldown_node_enter.h"
#include "core/logging.h"
#include "nevr/pc/nevr_common.h"
#include "runtime/combat/fault_contain.h"
#include "runtime/combat/write_gate.h"
#include "runtime/hook/patching.h"

namespace nevr_combat_item_use::cooldown_node {
namespace {

// The trampoline's type: PatchDetour writes the original's entry here. The detour does not call it; the body (Enter) replaces the game's
// function, and this pointer is kept only for PatchDetour's contract and PatchRetire.
using EnterFn = std::int64_t(__fastcall*)(std::uint64_t);

// The game's calls the body makes, in Win64 (RCX, RDX, R8, R9, then the stack). Each signature is the one the listing's register set and
// stack writes name (cooldown_node_enter.h, cooldown_node_use_targets.h).
using ScriptResourceInitFn = void(__fastcall*)(std::uint8_t* at);
using NodeRefBindFn = void(__fastcall*)(std::uint8_t* at, std::uint8_t* owner);
using GetNetGameFn = std::uint8_t*(__fastcall*)(std::uint64_t context);
using GetAuthorityPeerFn = std::uint64_t*(__fastcall*)(std::uint8_t* net, std::uint64_t* out);
using WriteLogFn = void(__fastcall*)(std::int32_t level, std::int32_t category, const char* text);
// SR15NetAbilityActivate and SR15NetAbilityCooldown: RCX net, RDX payload, R8 and R9 zero (0x140dd8ff5, 0x140dd8ff8, 0x140dd905b,
// 0x140dd905e), then the peer and the global on the stack at [RSP+0x20] and [RSP+0x28].
using SendFn = void(__fastcall*)(std::uint8_t* net, const std::uint32_t* payload, std::uint64_t r8, std::uint64_t r9, std::uint64_t peer,
                                 std::uint64_t global);

constexpr std::uint64_t kSendR8 = 0;
constexpr std::uint64_t kSendR9 = 0;

// The game's functions and data the body reads, each at its VA in this image (ResolveVA_Checked). Install fills it under g_lock before
// PatchDetour enables the detour; the detour only reads it.
struct GameCalls {
  void* scriptResourceInit = nullptr;
  void* nodeRefBind = nullptr;
  void* getNetGame = nullptr;
  void* getAuthorityPeer = nullptr;
  void* writeLog = nullptr;
  void* sendActivate = nullptr;
  void* sendCooldown = nullptr;
  void* sendGlobal = nullptr;  // the qword at kSendGlobalVa
  void* logText = nullptr;     // the string at kLogTextVa
};

// The body's EnterOps, bound to the addresses Install resolved. Each method is one call of the listing, in its order.
class GameEnterOps final : public EnterOps {
 public:
  explicit GameEnterOps(const GameCalls& calls) : calls_(calls) {}
  void ScriptResourceInit(std::uint8_t* at) override { reinterpret_cast<ScriptResourceInitFn>(calls_.scriptResourceInit)(at); }
  void NodeRefBind(std::uint8_t* at, std::uint8_t* owner) override { reinterpret_cast<NodeRefBindFn>(calls_.nodeRefBind)(at, owner); }
  std::uint8_t* GetNetGameFromContext(std::uint64_t context) override {
    return reinterpret_cast<GetNetGameFn>(calls_.getNetGame)(context);
  }
  std::uint64_t* GetAuthorityPeer(std::uint8_t* net, std::uint64_t* out) override {
    return reinterpret_cast<GetAuthorityPeerFn>(calls_.getAuthorityPeer)(net, out);
  }
  void WriteLog(std::int32_t level, std::int32_t category, const char* text) override {
    reinterpret_cast<WriteLogFn>(calls_.writeLog)(level, category, text);
  }
  const char* ActivateText() override { return static_cast<const char*>(calls_.logText); }
  std::uint64_t SendGlobal() override { return *static_cast<const std::uint64_t*>(calls_.sendGlobal); }
  void SendActivate(std::uint8_t* net, const std::uint32_t* payload, std::uint64_t peer, std::uint64_t global) override {
    reinterpret_cast<SendFn>(calls_.sendActivate)(net, payload, kSendR8, kSendR9, peer, global);
  }
  void SendCooldown(std::uint8_t* net, const std::uint32_t* payload, std::uint64_t peer, std::uint64_t global) override {
    reinterpret_cast<SendFn>(calls_.sendCooldown)(net, payload, kSendR8, kSendR9, peer, global);
  }

 private:
  const GameCalls& calls_;
};

SRWLOCK g_lock = SRWLOCK_INIT;  // guards g_target, g_calls and the install / removal
void* g_target = nullptr;       // the hooked address while the detour is in place
// The trampoline while the detour is in place (see EnterFn).
EnterFn g_real = nullptr;
GameCalls g_calls;
std::atomic<UseSink> g_sink{nullptr};
std::atomic<LocalFactsFn> g_localFacts{nullptr};

// A read that cannot fault the game: a stale node is "unreadable", never a crash.
struct ContainedRead {
  bool operator()(std::uint64_t address, void* out, std::size_t size) const {
    return nevr_combat::contain::Contained([&] { std::memcpy(out, reinterpret_cast<const void*>(address), size); });
  }
};

// The detour runs the body in place of the game's function, and the observer reads the node before it and hands one decision on after.
std::int64_t __fastcall Detour(std::uint64_t node) {
  ContainedRead read;
  GameEnterOps ops(g_calls);
  return ObserveCall(
      node, [&] { return Enter(reinterpret_cast<std::uint8_t*>(node), ops); }, read,
      [] {
        const LocalFactsFn fn = g_localFacts.load(std::memory_order_acquire);
        return fn != nullptr ? fn() : LocalFacts{};
      },
      g_sink.load(std::memory_order_acquire));
}

std::uint64_t AsVa(const void* p) { return reinterpret_cast<std::uintptr_t>(p); }

void Warn(const std::string& line) { Log(EchoVR::LogLevel::Warning, "%s", line.c_str()); }

// Resolves each game function and datum the body uses at its VA. Returns false and names the first VA the image does not hold.
bool ResolveGameCalls(std::uintptr_t gameBase, GameCalls& out, std::uint64_t& missing) {
  bool ok = true;
  const auto need = [&](std::uint64_t va) -> void* {
    void* const p = nevr::ResolveVA_Checked(gameBase, va);
    if (p == nullptr && ok) {
      ok = false;
      missing = va;
    }
    return p;
  };
  out.scriptResourceInit = need(kScriptResourceInitVa);
  out.nodeRefBind = need(kNodeRefBindVa);
  out.getNetGame = need(kGetNetGameVa);
  out.getAuthorityPeer = need(kGetAuthorityPeerVa);
  out.writeLog = need(kWriteLogVa);
  out.sendActivate = need(kSendActivateVa);
  out.sendCooldown = need(kSendCooldownVa);
  out.sendGlobal = need(kSendGlobalVa);
  out.logText = need(kLogTextVa);
  return ok;
}

}  // namespace

bool Install(std::uintptr_t gameBase, UseSink sink, LocalFactsFn localFacts) {
  AcquireSRWLockExclusive(&g_lock);
  if (g_target != nullptr) {
    ReleaseSRWLockExclusive(&g_lock);
    return true;
  }
  void* const target = nevr::ResolveVA_Checked(gameBase, kEnterVa);
  if (target == nullptr) {
    Warn(RefusedLine(gameBase + kEnterRva, "unresolved", nullptr));
    ReleaseSRWLockExclusive(&g_lock);
    return false;
  }
  GameCalls calls;
  std::uint64_t missing = 0;
  if (!ResolveGameCalls(gameBase, calls, missing)) {
    Warn(Head("hook refused", gameBase + kEnterRva) + " reason=unresolved callee_va=" + Hex64(missing) + " consequence=\"" +
         kRefusedConsequence + "\"");
    ReleaseSRWLockExclusive(&g_lock);
    return false;
  }
  if (!nevr::ValidatePrologue(target, kPrologue.data(), kPrologueSize)) {
    Prologue actual{};
    std::memcpy(actual.data(), target, kPrologueSize);
    Warn(RefusedLine(AsVa(target), actual, CheckPrologue(actual)));
    ReleaseSRWLockExclusive(&g_lock);
    return false;
  }
  // GateWrite logs the runtime's range it met; the line below says what this component loses.
  if (!nevr_combat::GateWrite(target, kPrologueSize, kHookName)) {
    Warn(RefusedLine(AsVa(target), "overlap", nullptr));
    ReleaseSRWLockExclusive(&g_lock);
    return false;
  }
  g_sink.store(sink, std::memory_order_release);
  g_localFacts.store(localFacts, std::memory_order_release);
  g_calls = calls;
  g_real = reinterpret_cast<EnterFn>(target);
  if (!PatchDetour(&g_real, reinterpret_cast<PVOID>(&Detour), kHookName)) {  // PatchDetour logs the failed stage (N126)
    g_real = nullptr;
    g_sink.store(nullptr, std::memory_order_release);
    g_localFacts.store(nullptr, std::memory_order_release);
    Warn(RefusedLine(AsVa(target), "detour_failed", nevr_hooking::LastAttachError()));
    ReleaseSRWLockExclusive(&g_lock);
    return false;
  }
  g_target = target;
  Log(EchoVR::LogLevel::Info, "%s", AppliedLine(AsVa(target)).c_str());
  ReleaseSRWLockExclusive(&g_lock);
  return true;
}

bool Remove() {
  AcquireSRWLockExclusive(&g_lock);
  if (g_target == nullptr) {
    ReleaseSRWLockExclusive(&g_lock);
    return true;
  }
  const MH_STATUS status = PatchRetire(g_target);
  if (status != MH_OK && status != MH_ERROR_NOT_CREATED) {
    Warn(Head("hook not removed", AsVa(g_target)) + " status=" + MH_StatusToString(status) +
         " consequence=\"the detour stays in place and keeps running the body\"");
    ReleaseSRWLockExclusive(&g_lock);
    return false;
  }
  Log(EchoVR::LogLevel::Info, "%s status=%s", Head("hook removed", AsVa(g_target)).c_str(), MH_StatusToString(status));
  g_sink.store(nullptr, std::memory_order_release);
  g_real = reinterpret_cast<EnterFn>(g_target);
  g_target = nullptr;
  ReleaseSRWLockExclusive(&g_lock);
  return true;
}

bool Installed() {
  AcquireSRWLockShared(&g_lock);
  const bool on = g_target != nullptr;
  ReleaseSRWLockShared(&g_lock);
  return on;
}

}  // namespace nevr_combat_item_use::cooldown_node
