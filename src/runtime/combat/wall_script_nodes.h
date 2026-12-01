#pragma once

// The UMBRAL VEIL wall's two stock node bodies (#2242, H-WALL-a and H-WALL-b), written as C++ from nevr-giveyouup's bodies of
// the barrier wall script ac4e9374a146d3a4 (symcache name mp_combat_ability_barrier_actor): ShowModelNode_Evaluate
// (FUN_180006D30, the show node) and EnableComponentNode_Evaluate (FUN_180007190, the physics node).
//
// INSTALLED: both node entries are detour rows of the script hook table (bindings/wall_script_nodes.cpp: ShowEntry at 0x6D30,
// EnableEntry at 0x7190), registered from combat.cpp's veil group before the game loads the script. Each row replaces the
// stock entry with the body below; the body reads its call slots and pin ids out of the loaded image after setup_bindings
// (ShowSlotsFromImage, EnableSlotsFromImage). The bodies are the stock functions written in C++: the show node's defaults,
// D1/D2 and its three pin reads; the physics node's actor chain, D1/D2 and its five pin reads.
//
// DEBT (ADR 0051 rule 5): debt — no checker has compared these bodies with FUN_180006D30 and FUN_180007190 on the same
// inputs (B008 7ab, J608/J610); rule departed — ADR 0050 section 10's proven-body rule; why — the stock listing is
// mnemonic-only for 0x6D30's leading REX byte, and the slots and pin ids are read from the file's .data, not from a run;
// owner — nr-one (F-BARRIER-WALL); ends — a body-vs-stock comparison on the same inputs, or a live run in which a wall shows
// and collides as a barrier. The bodies are host-tested on fakes (test_wall_script, the WallScriptNodes cases).
//
// How each claim below is marked. CONFIRMED: the stock code shows it. The read is the script image's full llvm-objdump
// listing at the virtual address named, or the PE file's bytes (section table and section contents), read in this session.
// Cat claims X (unconfirmed): the body's author, or Cat's tool, says it, and no stock byte shows it; each is B008 7ab.
//
// Stock facts, CONFIRMED unless marked otherwise. The script image is ac4e9374a146d3a4.dll with sha256
// 8b979664138be815a0c0b28ce8d2f9474745fb9d212b194f58c592109bc2dd2b (read with sha256sum in this session).
//   Show node, VA 0x180006D30 to 0x180006DEC. Entry `pushq %rbx; subq $0x50,%rsp`. The local struct at rsp+0x20 is stored
//   in this order: header=0 (0x180006D48), actor.id=-1 (0x180006D51), actor.index=0xFFFFFFFF (0x180006D5A), model=
//   0x38EE951A26FB816A (0x180006D3B and 0x180006D62), actor.generation=0xFFFF (0x180006D67), actor.extra=-1 (0x180006D6F),
//   show=1 (0x180006D78). `cmpq $0,0x18(%rcx)` at 0x180006D36 sets the flags that the `jg` at 0x180006D7D reads, and no
//   instruction between them writes the flags.
//   D1: `jg` (signed) to the read path at 0x180006D94 when pendingCount > 0. Otherwise it calls Pull(ctx, 0) at 0x180006D81
//   (rcx = ctx, edx = 0).
//   D2: `js` at 0x180006D8A goes to the read path when Pull's result is negative. Otherwise `xorl %eax,%eax` at 0x180006D8C
//   and return: the result is 0, not Pull's value.
//   Read path: three pin reads, each with rcx = ctx->pinBlock (+0xB0), edx = the pin id loaded from a global, r8 = the
//   address of a field of the local: actor (out = local+0x08), model (out = local+0x20), show (out = local+0x28). Then Pull(ctx,
//   0) at 0x180006DE1, whose result is returned (0x180006DE7 to 0x180006DEC).
//   No jump leaves 0x180006D30 to 0x180006DEC: the only exits are the two `retq`s, at 0x180006D93 and 0x180006DEC.
//   Physics node, VA 0x180007190 to 0x180007290. Entry `movq %rsp,%r11; pushq %rbx; subq $0x50,%rsp`. The local struct is
//   stored in this order: actor=-1 (0x180007198), component=-1 (0x1800071A0), header=0 (0x1800071B3), gamespace=-1
//   (0x1800071BB), type=0x5B8CC538E22AD937 (0x1800071C3 and 0x1800071CD), enable=0 (0x1800071D1).
//   Actor chain, CONFIRMED: the three loads in 0x1800071B0, 0x1800071D6 and 0x1800071DA read ctx->owner (+0x00), owner->actorCtx
//   (+0x68) and actorCtx->actorId (+0x150). They run after `cmpq $0,0x18(%rbx)` at 0x1800071AB and before the `jg` at
//   0x1800071EE, so a null owner or actorCtx faults on the early-return path too.
//   Then component = the type value (0x1800071E1), actor = the chain value (0x1800071E5), enable = 1 (0x1800071E9).
//   D1 is the `jg` at 0x1800071EE (pendingCount > 0 goes to the reads at 0x180007208). Otherwise Pull(ctx, 0) at 0x1800071F5.
//   D2 is the `js` at 0x1800071FE. Otherwise the result is 0 (0x180007200). The reads are five: actor (0x180007208),
//   gamespace (0x180007220), type (0x180007238), component (0x180007250) and enable (0x180007268), then Pull(ctx, 0) at
//   0x180007285 with its result returned.
//   Binder, CONFIRMED: the two bodies' calls go through .data slots that the file does not fill. The binders
//   FUN_1800019E0 (show) and FUN_1800017F0 (physics) fill them at load time with a resolver and the script's pin
//   registration. The pin names are read from the file's .rdata: "actor" at 0x180010F30, "model" at 0x180010F64,
//   "show" at 0x180010F6C, "gamespace" at 0x180010F40, "type" at 0x180010F4C, "component" at 0x180010F58 and "enable" at
//   0x180010F38. The pin types are the r8 immediates: show uses type 7 for "actor", 2 for "model" and 4 for "show"; physics
//   uses type 2 for "actor", "gamespace", "type" and "component", and 4 for "enable".
//   Slots, CONFIRMED: no call slot holds a value in the file. The raw .data bytes end at VA 0x1800121FF and the slots at and
//   above 0x180012120 are zero in them, while the slots at 0x1800122B4 and above have no file bytes at all. A host test
//   therefore fills every slot itself and assumes no call target from the file.
//   Reader bodies, CONFIRMED: the stock readers FUN_180001AC0 (show) and FUN_180001920 (physics) make the same reads in the
//   same order at the same offsets as the inlined bodies here. The stock constructors (show: VA 0x180001A80, physics:
//   0x1800018E0) store the same defaults, except that show's constructor stores show=0 where the node stores 1; the bodies
//   do not call the constructors.
//   Read values, CONFIRMED: nothing inside either body reads the local after the reads. The locals are passed to the readers
//   and never read again, and the body returns only Pull's result.
//
// Cat claims, unconfirmed (B008 7ab):
//   - the pin value's layout: the 0x18-byte type-7 actor value has the fields id, index, generation and extra. The width
//     comes from the binder's type code; the split and the names are inferred from the defaults.
//   - what Pull and the readers do, and what the resolver's hashes name (0xE2D1CDAD1460B155 for show's Pull and
//     0x16081D6FE0472DAF for physics's Pull). The bodies only call them.
//   - the width of Pull's second argument. The stock code zeroes edx (xorl %edx,%edx), so the body passes an int32 zero, and
//     the callee's width is not visible.
//   - what the actor chain's value is (the node's own actor, by name) and why the physics component defaults to the type
//     value (it is stored twice in the stock code; the reason is not shown).
//   - whether the body is equal to the stock code in every case. This is the claim B008 7ab has to settle: the decisions and
//     the stores match the listing, but no checker has run the stock code and the body on the same inputs.

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace nevr_combat::wall_script_nodes {

// Offsets of the fields the bodies read or write (CONFIRMED, the VAs above).
inline constexpr std::size_t kPendingCountOffset = 0x18;      // ctx+0x18, the signed compare of D1
inline constexpr std::size_t kPinBlockOffset = 0xB0;          // ctx+0xB0, the first argument of every pin read
inline constexpr std::size_t kOwnerActorCtxOffset = 0x68;     // physics only: owner+0x68
inline constexpr std::size_t kActorIdOffset = 0x150;          // physics only: actorCtx+0x150

// The local struct of the show node: offsets from the struct's start (CONFIRMED: rsp+0x20 in the stock code).
inline constexpr std::size_t kShowActorOffset = 0x08;
inline constexpr std::size_t kShowModelOffset = 0x20;
inline constexpr std::size_t kShowShowOffset = 0x28;
// The local struct of the physics node.
inline constexpr std::size_t kEnableActorOffset = 0x08;
inline constexpr std::size_t kEnableGamespaceOffset = 0x10;
inline constexpr std::size_t kEnableTypeOffset = 0x18;
inline constexpr std::size_t kEnableComponentOffset = 0x20;
inline constexpr std::size_t kEnableEnableOffset = 0x28;

// Stock stores (CONFIRMED values; the defaults are the listing's immediates).
inline constexpr std::int64_t kUnsetQword = -1;
inline constexpr std::uint32_t kUnsetDword = 0xFFFFFFFFu;
inline constexpr std::uint32_t kActorGenerationDefault = 0xFFFFu;
inline constexpr std::uint64_t kShowModelDefault = 0x38EE951A26FB816AULL;
inline constexpr std::uint8_t kShowOn = 1;
inline constexpr std::uint8_t kEnableOff = 0;
inline constexpr std::uint8_t kEnableOn = 1;
inline constexpr std::uint64_t kEnableTypeDefault = 0x5B8CC538E22AD937ULL;

// The actor value of a type-7 pin: 0x18 bytes (the binder's type code; its split is a Cat claim, see above).
struct ActorPin {
  std::int64_t id;
  std::uint32_t index;
  std::uint32_t generation;
  std::int64_t extra;
};
inline constexpr std::size_t kActorPinBytes = 0x18;
static_assert(sizeof(ActorPin) == kActorPinBytes, "the actor pin value is 0x18 bytes");

// The show node's local struct (CONFIRMED layout: the stock stores above).
struct ShowModelInputs {
  std::uint64_t header;  // +0x00, stored 0 and never read (a dead store, kept as the stock code has it)
  ActorPin actor;        // +0x08
  std::uint64_t model;   // +0x20
  std::uint8_t show;     // +0x28
};
static_assert(offsetof(ShowModelInputs, actor) == kShowActorOffset, "show's actor is at +0x08");
static_assert(offsetof(ShowModelInputs, model) == kShowModelOffset, "show's model is at +0x20");
static_assert(offsetof(ShowModelInputs, show) == kShowShowOffset, "show's show byte is at +0x28");

// The physics node's local struct (CONFIRMED layout).
struct EnableComponentInputs {
  std::uint64_t header;     // +0x00, stored 0 and never read (a dead store, kept)
  std::uint64_t actor;      // +0x08
  std::uint64_t gamespace;  // +0x10
  std::uint64_t type;       // +0x18
  std::uint64_t component;  // +0x20
  std::uint8_t enable;      // +0x28
};
static_assert(offsetof(EnableComponentInputs, actor) == kEnableActorOffset, "physics actor is at +0x08");
static_assert(offsetof(EnableComponentInputs, gamespace) == kEnableGamespaceOffset, "gamespace is at +0x10");
static_assert(offsetof(EnableComponentInputs, type) == kEnableTypeOffset, "type is at +0x18");
static_assert(offsetof(EnableComponentInputs, component) == kEnableComponentOffset, "component is at +0x20");
static_assert(offsetof(EnableComponentInputs, enable) == kEnableEnableOffset, "enable is at +0x28");

// The objects the bodies read through the context (layout as the stock code reads it).
struct ActorContext {
  std::uint8_t reserved[kActorIdOffset];
  std::uint64_t actorId;  // +0x150
};
struct NodeOwner {
  std::uint8_t reserved[kOwnerActorCtxOffset];
  ActorContext* actorCtx;  // +0x68
};
struct ShowNodeContext {
  std::uint8_t reserved0[kPendingCountOffset];
  std::int64_t pendingCount;  // +0x18
  std::uint8_t reserved1[kPinBlockOffset - kPendingCountOffset - sizeof(std::int64_t)];
  void* pinBlock;  // +0xB0
};
struct EnableNodeContext {
  NodeOwner* owner;  // +0x00
  std::uint8_t reserved0[kPendingCountOffset - sizeof(NodeOwner*)];
  std::int64_t pendingCount;  // +0x18
  std::uint8_t reserved1[kPinBlockOffset - kPendingCountOffset - sizeof(std::int64_t)];
  void* pinBlock;  // +0xB0
};
static_assert(offsetof(ShowNodeContext, pendingCount) == kPendingCountOffset, "pendingCount is at +0x18");
static_assert(offsetof(ShowNodeContext, pinBlock) == kPinBlockOffset, "pinBlock is at +0xB0");
static_assert(offsetof(EnableNodeContext, pendingCount) == kPendingCountOffset, "pendingCount is at +0x18");
static_assert(offsetof(EnableNodeContext, pinBlock) == kPinBlockOffset, "pinBlock is at +0xB0");
static_assert(offsetof(NodeOwner, actorCtx) == kOwnerActorCtxOffset, "owner->actorCtx is at +0x68");
static_assert(offsetof(ActorContext, actorId) == kActorIdOffset, "actorCtx->actorId is at +0x150");

// The calls the bodies make. Each is a slot of the stock script, filled by its binder at load time: the entry thunk reads the
// pointer and the pin id out of the loaded image at the RVA named on each field (ShowSlotsFromImage and
// EnableSlotsFromImage below), and nothing is read from the file. The addresses are debt row 4 of wall_script.h: taken from
// the file's .data as Cat's tool names them, not confirmed against the stock listing.
using ShowPullFn = std::int64_t (*)(ShowNodeContext* ctx, std::int32_t edx);
using EnablePullFn = std::int64_t (*)(EnableNodeContext* ctx, std::int32_t edx);
using PinReadFn = void (*)(void* pinBlock, std::uint32_t pinId, void* out);

struct ShowNodeSlots {
  ShowPullFn pull;        // the show node's Pull (slot 0x180012138)
  PinReadFn readActor;    // pin "actor" (slot 0x180012120)
  PinReadFn readModel;    // pin "model" (slot 0x1800123A0)
  PinReadFn readShow;     // pin "show" (slot 0x180012330)
  std::uint32_t pinActor;  // the pin id of "actor" (0x1800122B4)
  std::uint32_t pinModel;  // the pin id of "model" (0x180012328)
  std::uint32_t pinShow;   // the pin id of "show" (0x1800124B4)
};

struct EnableNodeSlots {
  EnablePullFn pull;          // the physics node's Pull (slot 0x1800124E8)
  PinReadFn readActor;        // pin "actor" (slot 0x180012128)
  PinReadFn readGamespace;    // pin "gamespace" (slot 0x1800121D8)
  PinReadFn readType;         // pin "type" (slot 0x180012158)
  PinReadFn readComponent;    // pin "component" (slot 0x180012380)
  PinReadFn readEnable;       // pin "enable" (slot 0x180012440)
  std::uint32_t pinActor;     // 0x1800123E0
  std::uint32_t pinGamespace; // 0x180012374
  std::uint32_t pinType;      // 0x180012268
  std::uint32_t pinComponent; // 0x180012360
  std::uint32_t pinEnable;    // 0x18001224C
};

// The RVAs of the call slots and pin ids above in the loaded image (the address minus the image base 0x180000000). Debt row 4
// of wall_script.h: read from the file's .data, not confirmed against the stock listing.
inline constexpr std::uint32_t kShowPullSlotRva = 0x12138;     // ShowNodeSlots::pull
inline constexpr std::uint32_t kShowReadActorSlotRva = 0x12120;  // ShowNodeSlots::readActor
inline constexpr std::uint32_t kShowReadModelSlotRva = 0x123A0;  // ShowNodeSlots::readModel
inline constexpr std::uint32_t kShowReadShowSlotRva = 0x12330;   // ShowNodeSlots::readShow
inline constexpr std::uint32_t kShowPinActorRva = 0x122B4;       // ShowNodeSlots::pinActor
inline constexpr std::uint32_t kShowPinModelRva = 0x12328;       // ShowNodeSlots::pinModel
inline constexpr std::uint32_t kShowPinShowRva = 0x124B4;        // ShowNodeSlots::pinShow
inline constexpr std::uint32_t kEnablePullSlotRva = 0x124E8;     // EnableNodeSlots::pull
inline constexpr std::uint32_t kEnableReadActorSlotRva = 0x12128;
inline constexpr std::uint32_t kEnableReadGamespaceSlotRva = 0x121D8;
inline constexpr std::uint32_t kEnableReadTypeSlotRva = 0x12158;
inline constexpr std::uint32_t kEnableReadComponentSlotRva = 0x12380;
inline constexpr std::uint32_t kEnableReadEnableSlotRva = 0x12440;
inline constexpr std::uint32_t kEnablePinActorRva = 0x123E0;
inline constexpr std::uint32_t kEnablePinGamespaceRva = 0x12374;
inline constexpr std::uint32_t kEnablePinTypeRva = 0x12268;
inline constexpr std::uint32_t kEnablePinComponentRva = 0x12360;
inline constexpr std::uint32_t kEnablePinEnableRva = 0x1224C;

/// A call slot's pointer, read out of the loaded image (the game's binder fills these during setup_bindings).
template <typename Fn>
inline Fn SlotAt(const std::uint8_t* image, std::uint32_t rva) {
  Fn fn{};
  std::memcpy(&fn, image + rva, sizeof fn);
  return fn;
}

/// A pin id, read out of the loaded image.
inline std::uint32_t PinIdAt(const std::uint8_t* image, std::uint32_t rva) {
  std::uint32_t id = 0;
  std::memcpy(&id, image + rva, sizeof id);
  return id;
}

/// The show node's call slots and pin ids, read from the loaded script image (the table calls a row only after
/// setup_bindings, so the binders have run).
inline ShowNodeSlots ShowSlotsFromImage(const std::uint8_t* image) {
  ShowNodeSlots slots{};
  slots.pull = SlotAt<ShowPullFn>(image, kShowPullSlotRva);
  slots.readActor = SlotAt<PinReadFn>(image, kShowReadActorSlotRva);
  slots.readModel = SlotAt<PinReadFn>(image, kShowReadModelSlotRva);
  slots.readShow = SlotAt<PinReadFn>(image, kShowReadShowSlotRva);
  slots.pinActor = PinIdAt(image, kShowPinActorRva);
  slots.pinModel = PinIdAt(image, kShowPinModelRva);
  slots.pinShow = PinIdAt(image, kShowPinShowRva);
  return slots;
}

/// The physics node's call slots and pin ids, read the same way.
inline EnableNodeSlots EnableSlotsFromImage(const std::uint8_t* image) {
  EnableNodeSlots slots{};
  slots.pull = SlotAt<EnablePullFn>(image, kEnablePullSlotRva);
  slots.readActor = SlotAt<PinReadFn>(image, kEnableReadActorSlotRva);
  slots.readGamespace = SlotAt<PinReadFn>(image, kEnableReadGamespaceSlotRva);
  slots.readType = SlotAt<PinReadFn>(image, kEnableReadTypeSlotRva);
  slots.readComponent = SlotAt<PinReadFn>(image, kEnableReadComponentSlotRva);
  slots.readEnable = SlotAt<PinReadFn>(image, kEnableReadEnableSlotRva);
  slots.pinActor = PinIdAt(image, kEnablePinActorRva);
  slots.pinGamespace = PinIdAt(image, kEnablePinGamespaceRva);
  slots.pinType = PinIdAt(image, kEnablePinTypeRva);
  slots.pinComponent = PinIdAt(image, kEnablePinComponentRva);
  slots.pinEnable = PinIdAt(image, kEnablePinEnableRva);
  return slots;
}

// The show node (FUN_180006D30). Stock order: the defaults, then D1 (pendingCount <= 0 takes the Pull path), then D2
// (Pull >= 0 returns 0), then the three reads, then Pull, whose result is returned.
inline std::int64_t ShowModelNodeEvaluate(ShowNodeContext* ctx, const ShowNodeSlots& slots) {
  ShowModelInputs in{};
  in.header = 0;
  in.actor.id = kUnsetQword;
  in.actor.index = kUnsetDword;
  in.model = kShowModelDefault;
  in.actor.generation = kActorGenerationDefault;
  in.actor.extra = kUnsetQword;
  in.show = kShowOn;

  if (ctx->pendingCount <= 0) {  // D1
    if (slots.pull(ctx, 0) >= 0) {  // D2
      return 0;
    }
  }

  slots.readActor(ctx->pinBlock, slots.pinActor, &in.actor);
  slots.readModel(ctx->pinBlock, slots.pinModel, &in.model);
  slots.readShow(ctx->pinBlock, slots.pinShow, &in.show);
  return slots.pull(ctx, 0);
}

// The physics node (FUN_180007190). Stock order: the defaults, the actor chain (loaded before the branch, so a null link
// faults on every path), then D1 and D2 as for the show node, then the five reads, then Pull. The volatile read keeps the
// chain's load in place: without it an optimiser may move the load into the path that uses it, and the fault the stock code
// has on the early-return path would go.
inline std::int64_t EnableComponentNodeEvaluate(EnableNodeContext* ctx, const EnableNodeSlots& slots) {
  EnableComponentInputs in{};
  in.actor = static_cast<std::uint64_t>(kUnsetQword);
  in.component = static_cast<std::uint64_t>(kUnsetQword);
  in.header = 0;
  in.gamespace = static_cast<std::uint64_t>(kUnsetQword);
  in.type = kEnableTypeDefault;
  in.enable = kEnableOff;

  // The stock chain: owner, owner->actorCtx, then actorCtx->actorId. The volatile access keeps the last load.
  const std::uint64_t selfActor = *static_cast<volatile std::uint64_t*>(&ctx->owner->actorCtx->actorId);
  in.component = kEnableTypeDefault;
  in.actor = selfActor;
  in.enable = kEnableOn;

  if (ctx->pendingCount <= 0) {  // D1
    if (slots.pull(ctx, 0) >= 0) {  // D2
      return 0;
    }
  }

  slots.readActor(ctx->pinBlock, slots.pinActor, &in.actor);
  slots.readGamespace(ctx->pinBlock, slots.pinGamespace, &in.gamespace);
  slots.readType(ctx->pinBlock, slots.pinType, &in.type);
  slots.readComponent(ctx->pinBlock, slots.pinComponent, &in.component);
  slots.readEnable(ctx->pinBlock, slots.pinEnable, &in.enable);
  return slots.pull(ctx, 0);
}

}  // namespace nevr_combat::wall_script_nodes
