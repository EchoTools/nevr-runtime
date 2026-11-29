#pragma once
// The drone's death explosion: the queue's outcome when a death or an
// expiry asks for an explosion, the released-context check and the replay's order. Pure: the edge reads the game (the token cells,
// the node context's data block, the spawn stub slots) and hands each result in as a value.
//
// Ported from he_is_the_cat's dronefix.cpp QueueDeathFx, CtxUsable and SpawnDeathFx (read as text at 82ad7ba); the PC edge that
// calls it is runtime/combat/bindings/drone_observers.cpp. The released-block test is `nevr_dronekill::CtxDataBlockUsable` in
// runtime/patch/dronekill_rules.h; this header calls it and copies none of it. The expiry rule (`OnDamageableOff`) and the queue
// storage (`FxQueue`) are in that header too; this header does not use them.
#include <stdint.h>

#include "runtime/patch/dronekill_rules.h"

namespace nevr_drone_death_fx {

// QueueDeathFx: the queue took the explosion, or it refused (every slot is taken) and the explosion's sound components are switched
// off at once, since no explosion will run to switch them off.
enum class QueueOutcome { kQueued, kSoundsOffNow };
inline QueueOutcome QueueOutcomeOf(bool queued) {
  return queued ? QueueOutcome::kQueued : QueueOutcome::kSoundsOffNow;
}

// CtxUsable: no context is never usable. A context whose data block (at nevr_dronekill::kCtxDataBlockOffset) reads 0 was released
// first. The edge reads the block under its try block and passes 0 when the read faults: a context that is not mapped reads as released.
inline bool CtxUsableOf(bool haveCtx, uint64_t dataBlock) {
  return haveCtx && nevr_dronekill::CtxDataBlockUsable(dataBlock);
}

// SpawnDeathFx's order: the spawn stub slot is looked at before the context, so a drone script that never installed the stub is
// reported as such even when its context is gone too. Only a usable context with a stub is replayed.
enum class ReplayAction { kSkipNoSpawnStub, kSkipReleasedContext, kReplay };
inline ReplayAction ReplayOf(bool hasSpawnStub, bool ctxUsable) {
  if (!hasSpawnStub) return ReplayAction::kSkipNoSpawnStub;
  if (!ctxUsable) return ReplayAction::kSkipReleasedContext;
  return ReplayAction::kReplay;
}

}  // namespace nevr_drone_death_fx
