#include "runtime/scenario/damage_op.h"

#include <winsock2.h>
#include <windows.h>

#include <atomic>
#include <cstdint>
#include <string>

#include "abi/echovr_functions.h"
#include "core/logging.h"
#include "nevr/pc/nevr_common.h"
#include "runtime/combat/bindings/apply_damage_pass_entry.h"
#include "runtime/combat/bindings/damageable_enable_pass_entry.h"
#include "runtime/combat/bindings/process_damage_pass_entry.h"
#include "runtime/lifecycle/cli.h"
#include "runtime/lifecycle/crash_recovery.h"

namespace nevr_scenario_damage {
namespace {

namespace apply_pass = nevr_combat::binding_apply_damage_pass;

// One damage, run under the shooter lookup's fault guard (g_guard_run): every read of the system and the call are inside it.
struct Job {
  void* system;
  const std::uint64_t* playerSymbolWord;
  Request request;
  pass::StockProcessDamageFn call;
  Outcome outcome;
};

void RunJob(void* ctx) {
  auto* job = static_cast<Job*>(ctx);
  Run(job->system, job->playerSymbolWord, job->request, pass::g_slot_actor, pass::g_find_handle, job->call, &job->outcome);
}

}  // namespace

std::string DamageForTest(const Request& request, nlohmann::json* reply, Refusal* refusal) {
  // The pass-through holds 0x140d29770 when its stock slot is set (InstallPassThroughInto publishes it before the attach): the first bytes
  // are then the hook's jump, so the pinned prologue is checked only when no pass-through holds the address. Either way the call goes to
  // the address, so an installed pass-through runs it as it runs a real hit.
  const bool passThrough = pass::g_stock != nullptr;
  void* const target =
      nevr::ResolveVA_Checked(reinterpret_cast<std::uintptr_t>(EchoVR::g_GameBaseAddress), targets::kProcessDamageServer);
  Environment env;
  env.server = g_isServer != FALSE;
  env.gameThread = OnLoopThread(GameLoopThreadId(), GetCurrentThreadId());
  void* const system = ChooseSystem(nevr_combat::binding_damageable_enable::g_enabled_system.load(std::memory_order_acquire),
                                    apply_pass::g_last_system.load(std::memory_order_acquire));
  env.haveSystem = system != nullptr;
  env.lookupReady = pass::g_guard_run != nullptr && pass::g_slot_actor != nullptr && pass::g_find_handle != nullptr &&
                    pass::g_player_symbol != nullptr;
  env.callable = target != nullptr &&
                 (passThrough || nevr::ValidatePrologue(target, targets::kProcessDamageServerPrologue.data(), targets::kPrologueBytes));
  Outcome outcome;
  outcome.refusal = Precheck(env);
  if (outcome.refusal == Refusal::kNone) {
    Job job{system, pass::g_player_symbol, request, reinterpret_cast<pass::StockProcessDamageFn>(target), Outcome{}};
    const bool ran = pass::g_guard_run(&RunJob, &job);
    outcome = job.outcome;
    if (!ran) outcome.refusal = Refusal::kFaulted;
  }
  *refusal = outcome.refusal;
  // Off the game-loop thread nothing was read: the endpoint asks again, and only its final answer is a record (scenario_control.cpp).
  if (outcome.refusal == Refusal::kNotGameThread) return RefusalError(request, outcome);
  if (outcome.refusal != Refusal::kNone) {
    Log(EchoVR::LogLevel::Warning, "%s", RefusedRecord(request, outcome).c_str());
    return RefusalError(request, outcome);
  }
  Log(EchoVR::LogLevel::Info, "%s", AppliedRecord(request, outcome, passThrough).c_str());
  *reply = AppliedReply(request, outcome, passThrough);
  return "";
}

}  // namespace nevr_scenario_damage
