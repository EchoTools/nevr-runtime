// heal_bubble_activate_targets.h: what the heal-bubble activation observer needs from echovr.exe, pinned before anything is hooked.
// The model is equip_init_targets.h: the pins hold addresses, bytes and offsets, never logic. Grades: FACT is read in the ReVault
// disassembly or decompilation of echovr.exe (project echovr), INFERRED names its basis, NOT ESTABLISHED is not read.
//
// THE CHAIN THAT RUNS WHEN A PLAYER USES A BUBBLE ABILITY (POWER BOOST, Repair Matrix). All FACT, read in ReVault (echovr.exe):
//   * The ability script's node `R15NetHealBubbleActivateNode` (name string 0x141cc1320, the script-class prefix form 0x141cc6540) has
//     its Execute at 0x140dada30 (FUN_140dada30, 2744 bytes). The node is registered through a table of image-relative function
//     addresses, not through an object vtable with RTTI: the slot holding 0xdada30 is at 0x1421805b8, and the neighbouring words
//     are its other entry points. Execute is a three-state machine (the node's state word, param_1[3]: 0 first run, 1 resolve the
//     component, 2 run). State 1 and 2 resolve the node's bubble component through a sorted actor-component table (CActorSpace::
//     FindActor 0x1404f3570, binary search on the key at +0x450) and call vtable slot 0x1c8 of the component system (the validity
//     test) with the component handle held in the node's record (record +0x60, a 4-byte handle). A failed test calls
//     ScriptComponentError 0x1412898b0 with the node's class name.
//   * On the valid path Execute calls fcn.140f1bb20 (0x140dae3b6) with (the component system, the component handle). That function
//     (240 bytes) is the deferred-method queue's enqueue. The queue sits in the game space (the system's +0x80 pointer): when its
//     flag at gamespace+0x368 is clear the call is stored as a 0x20-byte entry (the thunk at 0x1401769e0, the function 0x140ca5710,
//     the system and the handle) in the lock-free queue at gamespace+0x338; when it is set the function tail-jumps straight to
//     0x140ca5710 (0x140f1bb44). So the activation runs either inside Execute or later, when the queue drains.
//   * 0x140ca5710 (FUN_140ca5710, 539 bytes) is THE ACTIVATION. Its first argument is a CR15NetHealBubbleCS and its second is the
//     bubble's component handle (low 16 bits index the handle map). FACT: it reads the same system fields as the proven
//     CR15NetHealBubbleCS::ActivateHealBubbleLocally (0x140ca5930, src/combat/medigun/cr15_net_heal_bubble_cs_activate_heal_bubble_locally.cpp):
//     the handle map at +0xc8 (4-byte entries, the slot in the low word) and the 0x6c0-byte records at +0xf8, and it calls that
//     function (0x140ca5758). It then finds the player slot of the bubble's actor (0x1401c92d0, the lookup of a slot by actor that
//     equipment_refire_rules.h names) and, INFERRED from its arguments (the net game, the actor key, the symbol at 0x142025f28,
//     all ones), sends the activation message through 0x140c57da0 (0x140ca591a). The other caller of ActivateHealBubbleLocally, FUN_140d11eb0 (0x140d12044), is the receive side, so
//     0x140ca5710 runs only where the ability's script runs: the machine of the player who used it.
//   The name "ActivateHealBubble" is ours (INFERRED from the node's name and the message GameActivateHealBubbleMsg, abi/symbols.h);
//   the game's binary names none of these functions.
//
// WHAT THE ACTIVATION'S RECORD HOLDS. FACT: the record is the CI the proven Update reads (heal_bubble_update_targets.h): hdamageable's
// handle index at +0x28, healduration at +0x34, healradius at +0x38. Content-set data, not code: EchoCombat's fix_buff.py link_tuning
// writes the buff script's bubble with heal_duration = ability_properties.buff.dr_duration and a radius of whole metres plus
// init_angle / 100000 (the cone's angle, powerboost_rules.h ConeAngle). The record has no damage-reduction field: the reduction is not
// the bubble's data. INFERRED (a bubble's own damageable is the user's own, since a POWER BOOST bubble heals its owner too,
// self_heal_mult 1): hdamageable's handle index is the user's damageable index, the same index space as a heal's id
// (heal_bubble_update_targets.h kDamCompact: the compact table at the damageable system +0xd0, 4-byte entries).
//
// CALL RATE. INFERRED: once per ability use. The caller is a script node that runs when the player triggers the ability, which
// has a cooldown; it is not in the per-frame update. NOT ESTABLISHED by a measurement build (ADR 0038 decision 2): no call count
// per frame has been taken, so the hook form is the default for a function that is not hot (ADR 0038 decision 1).
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace nevr_combat_medigun {

// The image base of echovr.exe. FACT (AGENTS.md "Reverse engineering").
inline constexpr std::uint64_t kHealBubbleActivateImageBase = 0x140000000;

// FACT: the function start, RVA 0xca5710 = VA 0x140ca5710 (revault_function, revault_read_memory, revault_disassemble).
inline constexpr std::uint64_t kHealBubbleActivateRva = 0xCA5710;
inline constexpr std::uint64_t kHealBubbleActivateVa = kHealBubbleActivateImageBase + kHealBubbleActivateRva;

// FACT: the bytes a hook overwrites are the first 15, six whole instructions up to the instruction at 0x140ca571f
// (MOV RAX,[RCX+0xc8]): MOV [RSP+0x10],EDX; PUSH RBX; PUSH RBP; PUSH RSI; PUSH R14; PUSH R15; SUB RSP,0x60.
inline constexpr std::size_t kHealBubbleActivatePrologueSize = 15;
inline constexpr std::array<std::uint8_t, kHealBubbleActivatePrologueSize> kHealBubbleActivatePrologue = {
    0x89, 0x54, 0x24, 0x10,  // MOV [RSP+0x10],EDX
    0x53,                    // PUSH RBX
    0x55,                    // PUSH RBP
    0x56,                    // PUSH RSI
    0x41, 0x56,              // PUSH R14
    0x41, 0x57,              // PUSH R15
    0x48, 0x83, 0xEC, 0x60,  // SUB RSP,0x60
};

// The system's fields the activation reads (FACT: MOV RAX,[RCX+0xc8] at 0x140ca571f, ADD RBP,[RCX+0xf8] at 0x140ca5739; the same
// two fields heal_bubble_update_targets.h kSystemHandleMap and kSystemRecords pin for Update).
inline constexpr std::size_t kActivateSystemHandleMap = 0xC8;
inline constexpr std::size_t kActivateSystemRecords = 0xF8;
// FACT: MOVZX EDX,DX; MOVZX EDX,word [RAX+RDX*4]: the handle's low 16 bits index the map, four bytes an entry, the slot in the low word.
inline constexpr std::size_t kActivateHandleEntrySize = 4;
inline constexpr std::uint32_t kActivateHandleIndexMask = 0xFFFF;
// FACT: IMUL RBP,RDX,0x6c0.
inline constexpr std::size_t kActivateRecordStride = 0x6C0;

// The record's fields (FACT, heal_bubble_update_targets.h kCiDamageableHandle, kCiHealDuration, kCiHealRadius).
inline constexpr std::size_t kActivateRecordDamageableHandle = 0x28;
inline constexpr std::size_t kActivateRecordHealDuration = 0x34;
inline constexpr std::size_t kActivateRecordHealRadius = 0x38;

}  // namespace nevr_combat_medigun
