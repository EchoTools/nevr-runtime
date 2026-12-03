// #2242 (H-WALL-a, H-WALL-b): the UMBRAL VEIL wall's decisions, POINT's state, the mute rule, the FX queue writer and the renew
// rule, and the sites this module installs (wall_script.h).

#include <winsock2.h>

#include "runtime/combat/wall_script.h"

#include "runtime/patch/ecfx_rules.h"

namespace nevr_combat::wall_script {
namespace {

// The FX queue (ecfx_rules.h): a slot is { node, word }, a free slot has node 0, the word is entry | kind, and the kind is the
// word's low two bits, so an entry is 16-aligned.
constexpr std::uint64_t kFreeNode = 0;
constexpr std::uint64_t kEntryAlignMask = 0xF;
constexpr std::size_t kQueueWordsPerSlot = 2;

}  // namespace

bool TakeToken(std::uint8_t* token, std::uint64_t now) {
  auto* count = reinterpret_cast<std::int32_t*>(token + kTokenCount);
  const auto* expiry = reinterpret_cast<const std::uint64_t*>(token + kTokenExpiry);
  std::int32_t seen = __atomic_load_n(count, __ATOMIC_SEQ_CST);
  for (;;) {
    if (seen <= 0 || now >= __atomic_load_n(expiry, __ATOMIC_SEQ_CST)) return false;
    if (__atomic_compare_exchange_n(count, &seen, seen - 1, /*weak=*/false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) break;
  }
  __atomic_fetch_add(reinterpret_cast<std::int32_t*>(token + kTokenShown), 1, __ATOMIC_SEQ_CST);
  return true;
}

Decision CellDecision(std::uint32_t cell) {
  const std::uint32_t byte = cell & kDecisionMask;
  if (byte == static_cast<std::uint32_t>(Decision::kVeil)) return Decision::kVeil;
  if (byte == static_cast<std::uint32_t>(Decision::kBarrier)) return Decision::kBarrier;
  if (byte == static_cast<std::uint32_t>(Decision::kPoint)) return Decision::kPoint;
  return Decision::kUndecided;
}

std::uint32_t WithDecision(std::uint32_t cell, Decision decision) {
  return (cell & ~kDecisionMask) | static_cast<std::uint32_t>(decision);
}

std::uint32_t CellClock(std::uint32_t cell) { return (cell >> kCellClockShift) & kClockMask; }

Verdict Decide(std::uint8_t* token, std::uint32_t& cell, std::uint64_t now, bool decideForGood) {
  const Decision kept = CellDecision(cell);
  if (kept == Decision::kVeil) return Verdict::kVeil;
  if (kept == Decision::kBarrier) return Verdict::kBarrier;
  if (kept == Decision::kPoint) return Verdict::kPoint;
  if (TakeToken(token, now)) {
    cell = WithDecision(cell, Decision::kVeil);
    return Verdict::kVeil;
  }
  if (!decideForGood) return Verdict::kUndecided;
  cell = WithDecision(cell, Decision::kBarrier);
  __atomic_fetch_add(reinterpret_cast<std::int32_t*>(token + kTokenBarriers), 1, __ATOMIC_SEQ_CST);
  return Verdict::kBarrier;
}

Verdict DecideWithPoint(std::uint8_t* pointToken, std::uint8_t* veilToken, std::uint32_t& cell, std::uint64_t now,
                        bool decideForGood) {
  // An undecided wall tries the point token first; a decided one keeps its decision and takes nothing (Decide returns it).
  if (CellDecision(cell) == Decision::kUndecided && TakeToken(pointToken, now)) {
    cell = WithDecision(cell, Decision::kPoint);
    return Verdict::kPoint;
  }
  return Decide(veilToken, cell, now, decideForGood);
}

bool MutesSound(Decision decision) { return decision == Decision::kVeil || decision == Decision::kPoint; }

std::uint32_t PointStartStamp(std::uint64_t now) { return static_cast<std::uint32_t>(now) | kPointStampBit; }

bool PointIsCharging(std::uint32_t state) { return state != kPointNotStarted && state != kPointGoneOff; }

std::uint32_t PointElapsed(std::uint32_t state, std::uint64_t now) {
  return (static_cast<std::uint32_t>(now) | kPointStampBit) - state;
}

bool PointChargeDone(std::uint32_t state, std::uint64_t now, std::uint32_t delay) {
  return PointIsCharging(state) && PointElapsed(state, now) >= delay;
}

EnqueueResult EnqueueWallFx(std::uint64_t* queue, std::uint64_t ctx, std::uint64_t entry, int kind) {
  if (ctx == kFreeNode) return EnqueueResult::kNoNode;
  if (kind < nevr_ecfx::kCharge || kind > nevr_ecfx::kSound) return EnqueueResult::kBadKind;
  if (entry == 0) return EnqueueResult::kNoEntry;
  if ((entry & kEntryAlignMask) != 0) return EnqueueResult::kMisaligned;
  for (int i = 0; i < nevr_ecfx::kSlots; ++i) {
    std::uint64_t* node = queue + kQueueWordsPerSlot * static_cast<std::size_t>(i);
    std::uint64_t expected = kFreeNode;
    if (!__atomic_compare_exchange_n(node, &expected, ctx, /*weak=*/false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) continue;
    __atomic_store_n(node + 1, entry | static_cast<std::uint64_t>(kind), __ATOMIC_RELEASE);
    return EnqueueResult::kQueued;
  }
  return EnqueueResult::kFull;
}

bool NewLife(std::uint32_t& cell, std::uint64_t now, std::uint32_t afterUnits) {
  const std::uint32_t units = static_cast<std::uint32_t>(now >> kTimeShift) & kClockMask;
  const std::uint32_t elapsed = (units - CellClock(cell)) & kClockMask;
  cell = (units << kCellClockShift) | (cell & kDecisionMask);
  return elapsed >= afterUnits;
}

bool RenewOnEntry(std::uint32_t& cell, bool aborting, std::uint64_t now, std::uint32_t afterUnits) {
  if (aborting) return false;
  if (!NewLife(cell, now, afterUnits)) return false;
  cell = WithDecision(cell, Decision::kUndecided);
  return true;
}

}  // namespace nevr_combat::wall_script
