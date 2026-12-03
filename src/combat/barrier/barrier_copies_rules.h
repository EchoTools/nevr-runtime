#pragma once

// The barrier copies' priming ShowModel node, written as C++ from the stock barrier script, and the one decision this tree makes
// in it (docs/adr/0050-combat-message-schema.md section 10). The addresses, offsets and stock bytes are barrier_copies_targets.h.
//
// Reconstruction: revault, project echovr, binary b87ba2039b049d5e.dll, FUN_1800065F0 (execute_node_b8a054bc) and FUN_180007480
// (execute_node_367b0674), the reconstructed rows (confidence H), checked against the 240 stock bytes of each
// (barrier_copies_targets.h kNodeBodyA, kNodeBodyB): the two are one body with a different model symbol. Stock order:
//   1. read the graph's config (thread+0x00 -> +0x68) and the pending count (thread+0x18) before the branch;
//   2. D1, `jg` at 0x18000666D: a pending count > 0 goes to the send path;
//   3. otherwise Pull(thread, 0) at 0x180006674; D2, `js` at 0x18000667D: a negative result goes to the send path, any other
//      returns 0 (`xor eax,eax` at 0x18000667F, not Pull's value);
//   4. the send path: three calls on the thread's sink (thread+0xB0), each with a param id read from the image and the address of
//      a local: the 24-byte block copied from config+0x30, the model symbol, the show byte; then Pull(thread, 0) at 0x1800066D4,
//      whose result is returned.
// The stock code stores show = 0 (0x180006631; 0x1800074C1 in B), then show = 1 (`mov byte [rsp+48h],1` at 0x180006668 and
// 0x1800074F8) before the branch; that is the last write to the local before the call that takes its address. The decision: the
// copies send show = 0, so no priming hologram shows while UMBRAL VEIL or NEUTRON is primed (the copies are the barrier's model under another tac mod; the stock barrier, which is not
// a copy, keeps its hologram). Every other value and call is the stock one.
//
// Pure: std only, no windows.h and no game memory. The PC binding is src/runtime/combat/bindings/barrier_copies.cpp.

#include <cstddef>
#include <cstdint>
#include <cstring>

#include "combat/barrier/barrier_copies_targets.h"

namespace nevr_combat::barrier_copies_rules {

namespace targets = nevr_combat::barrier_copies_targets;

/// The show byte the copies' two priming nodes send (the stock node sends 1).
inline constexpr std::uint8_t kPrimingShow = 0;

/// The node's execution thread, laid out as the body reads it (barrier_copies_targets.h names each instruction).
struct NodeThread {
  std::uint8_t* graph;  // +0x00
  std::uint8_t reserved0[targets::kThreadPendingOffset - sizeof(std::uint8_t*)];
  std::int64_t pending;  // +0x18
  std::uint8_t reserved1[targets::kThreadSinkOffset - targets::kThreadPendingOffset - sizeof(std::int64_t)];
  void* sink;  // +0xB0
};
static_assert(offsetof(NodeThread, pending) == targets::kThreadPendingOffset, "the pending count is at +0x18");
static_assert(offsetof(NodeThread, sink) == targets::kThreadSinkOffset, "the param sink is at +0xB0");

/// The node's own signature (rcx = thread, rax = the result), and the engine calls it makes through the image's slots.
using NodeFn = std::int64_t (*)(NodeThread* thread);
using PullFn = std::int64_t (*)(NodeThread* thread, std::int32_t edx);
using SetParamFn = void (*)(void* sink, std::uint32_t paramId, const void* value);

struct NodeSlots {
  PullFn pull;
  SetParamFn setBlock;
  SetParamFn setModel;
  SetParamFn setShow;
  std::uint32_t idBlock;
  std::uint32_t idModel;
  std::uint32_t idShow;
};

/// The node's locals, as the stock frame holds them: the block at rsp+0x28, the model at rsp+0x40, the show byte at rsp+0x48.
inline constexpr std::size_t kBlockWords = 3;
struct NodeParams {
  std::uint64_t block[kBlockWords];
  std::uint64_t model;
  std::uint8_t show;
};

/// The slots and param ids, read out of the loaded image (setup_bindings fills them; the table calls a row only after it).
inline NodeSlots SlotsFromImage(const std::uint8_t* image) {
  NodeSlots s{};
  std::memcpy(&s.pull, image + targets::kPullSlotRva, sizeof s.pull);
  std::memcpy(&s.setBlock, image + targets::kBlockSlotRva, sizeof s.setBlock);
  std::memcpy(&s.setModel, image + targets::kModelSlotRva, sizeof s.setModel);
  std::memcpy(&s.setShow, image + targets::kShowSlotRva, sizeof s.setShow);
  std::memcpy(&s.idBlock, image + targets::kBlockIdRva, sizeof s.idBlock);
  std::memcpy(&s.idModel, image + targets::kModelIdRva, sizeof s.idModel);
  std::memcpy(&s.idShow, image + targets::kShowIdRva, sizeof s.idShow);
  return s;
}

/// The priming ShowModel node (FUN_1800065F0 with kModelA, FUN_180007480 with kModelB), with the copies' show byte.
inline std::int64_t PrimingShowNodeEvaluate(NodeThread* thread, const NodeSlots& slots, std::uint64_t model) {
  NodeParams p{};
  const std::uint8_t* config = nullptr;
  std::memcpy(&config, thread->graph + targets::kGraphConfigOffset, sizeof config);
  std::memcpy(p.block, config + targets::kConfigBlockOffset, sizeof p.block);
  p.model = model;
  p.show = kPrimingShow;

  if (thread->pending <= 0) {          // D1
    if (slots.pull(thread, 0) >= 0) {  // D2
      return 0;
    }
  }
  slots.setBlock(thread->sink, slots.idBlock, p.block);
  slots.setModel(thread->sink, slots.idModel, &p.model);
  slots.setShow(thread->sink, slots.idShow, &p.show);
  return slots.pull(thread, 0);
}

}  // namespace nevr_combat::barrier_copies_rules
