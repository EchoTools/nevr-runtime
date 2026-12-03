// ability_activate_targets.h: what echovr.exe's SR15NetAbilityActivate message carries, who sends it and what its receiver does
// with it (the item-use area's S57: an establish piece, pins only, no listener, no logic). Pinned by
// tests/ability_activate_targets_test.cpp.
//
// Grades: FACT = read in this pass, the VA and the bytes named (x86_64-w64-mingw32-objdump -d -M intel on a read-only copy of
// echovr.exe, sha256 b6d08277e5846900c81004b64b298df6acba834b69700a640b758bda94a52043, 35397120 bytes; the Quest twins from the
// dynamic symbol table of the store libr15.so, sha256 936aa6a3e289484742bcf23900ffa6a185e277628a1690529140cd34a26c8d67);
// INFERRED = reasoned from reads, the basis is named; NOT ESTABLISHED = not read, so not in the table. PC VAs are image VAs (base
// 0x140000000). Quest VAs are ReVault's (ELF vaddr + 0x100000), as in runtime/compat/peer_message_targets.h.
//
// Values that runtime/compat/peer_message_targets.h already records (the three function VAs, the offsets 0x2da0, 0x10 and 0x138, the
// Quest twins, CBroadcaster::Send) are its facts: this header cannot include a runtime header (src/combat/CMakeLists.txt), so it
// spells them again, and the test compares each one with the peer header's field, one case per value.
//
// THE NEGATIVE: the message names no tac mod, and S12 keeps the client counters.
//   FACT: SR15NetAbilityActivate is eight bytes, {u32 handle, u32 active} (section 2). Eight minus four minus four is zero: no
//     field is left for an item or an ability id (static_assert below).
//   FACT: the only sender builds those eight bytes from the cooldown node's handle and its activated byte, and nothing else
//     (section 2, the Enter reads).
//   FACT: the receiver reads only those two words and the message pointer (section 3).
//   The message tells the server that the player behind a handle switched an ability on or off, never which item. The tac mod
//   stays a separate fact that this table does not place. S12 keeps the client counters.
//
// 1. Functions and whole-instruction prologues.
//    kReceiverVa 0x140150f50, 160 bytes: CR15NetGame::AbilityActivateCB(game, const SMsg*). FACT: the RET at 0x140150fef is the
//      last byte; the disassembly is 40 instructions. Referenced once, by LEA RAX,[RIP-0x81fb] at 0x140159144 (the listener block
//      that pairs it with ListenProxy 0x14013cd50); no CALL decodes to it.
//    kSenderVa 0x14012a010: CR15NetGame::Broadcast<SR15NetAbilityActivate>(game, msg, buf, bufLen, peer, dest). FACT: the first 16
//      bytes; the next instruction starts at 0x14012a020 with 41 56 (PUSH R14); the last RET is at 0x14012a309 (kSenderRetVa), int3
//      padding after it. MOV R15,RDX at 0x14012a035 keeps the message pointer. Its two callers (every CALL that decodes to it in
//      objdump's linear disassembly of echovr.exe): the receiver at 0x140150f96 and the node's Enter at 0x140dd906c.
//    kEnterVa 0x140dd8f40: CR15NetAbilityCooldownNode::Enter, the node that sends the message. FACT: the first 15 bytes; the next
//      instruction starts at 0x140dd8f4f with 48 (MOV RAX,[RCX+0x18]).
//    kSizeHelperVa 0x140129f00: the send helper that names the message and passes its size. FACT, every byte of it read: kSenderVa
//      calls it three times (kSizeHelperCallVas: 0x14012a0e3 e8 18 fe ff ff, 0x14012a1f3 e8 08 fd ff ff, 0x14012a2d7 e8 24 fc ff ff;
//      the only CALLs that decode to it in the same disassembly), each after MOV RDX,R15, so its second argument is the message. The helper
//      passes that pointer as CBroadcaster::Send's item (MOV R9,RSI at 0x140129f8e) and the item size 8 (kActivateSizeImmVa
//      0x140129f85, 48 c7 44 24 20 08 00 00 00), then calls CBroadcaster::Send at kSizeHelperSendCallVa 0x140129f9e
//      (e8 4d fb e5 00 -> 0x140f89af0). Its first RET is at 0x140129fba (kSizeHelperRetVa); the lazy path after it names the type:
//      LEA RCX,[RIP+0x15abce6] at kSymbolNameLeaVa 0x140129fd4 (48 8d 0d e6 bc 5a 01) points at 0x1416d5cc1, one byte into the
//      .rdata string "SR15NetAbilityActivate" at kSymbolNameVa 0x1416d5cc0 (read: 53 52 31 35 4e 65 74 41 62 69 6c 69 74 79 41 63 74
//      69 76 61 74 65 00), so the name hashed is "R15NetAbilityActivate". Then MOVABS RCX,0x6d451003fb4b172e at 0x140129fe3 is the
//      SNS message seed (the same constant appears 458 times in echovr.exe, so it is not this message's id). INFERRED: the type
//      symbol is 0x06604436ae89aae0, src/abi/symbols.h AbilityActivate (tools/gen_symbol_corpus.py compute_sns_message_hash of the
//      name gives that value; the helper's hash calls 0x140107f80 and 0x140107fd0 are not read here).
//
// 2. The message, FACT: struct SR15NetAbilityActivate { u32 handle; u32 active; } (8 bytes).
//    Built by Enter on its stack at RSP+0x50 (kEnterMessageStackOffset) from the node's data, RBX = [RCX+0xb0] (0x140dd8f56,
//    kNodeDataPointer):
//      0x140dd901e  MOV EAX,[RBX]            8b 03         the handle, node data + 0 (kNodeDataHandleOffset); it is split into
//                                                          its two u16 halves at RSP+0x40 and joined again
//      0x140dd9039  MOV [RSP+0x50],EAX       89 44 24 50   the message's handle word
//      0x140dd903d  MOVZX EAX,byte [RBX+6]   0f b6 43 06   the activated byte, node data + 6 (kNodeDataActivatedOffset),
//                                                          zero-extended
//      0x140dd9048  MOV [RSP+0x54],EAX       89 44 24 54   the message's active word
//      0x140dd9056  LEA RDX,[RSP+0x50]       48 8d 54 24 50 the message passed as the sender's second argument
//      0x140dd906c  CALL 0x14012a010         e8 9f 0f 35 ff
//    handle = {u16 slot (bits 0..15), u16 generation (bits 16..31)} (the compares of section 3).
//    The node's other branch (byte [RBX+5] != 0, 0x140dd8fb2) sends SR15NetAbilityCooldown through 0x14012a420 instead, eight bytes
//    as well (MOV qword [RSP+0x20],8 at 0x14012a395, string at 0x1416d5c88), built from the handle and byte [RBX+4]: FACT read,
//    not pinned here. Neither message carries an item.
//
// 3. The receiver's reads, FACT, each read in the listing of kReceiverVa:
//    0x140150f5a  MOV RAX,[RCX+0x2da0]     the role flag word's pointer (kNetGameRoleFlagsPtr).
//    0x140150f6a  SHR R8B,2 and 0x140150f6e TEST R8B,1: the role word's bit 2 (kForwardRoleShift, kForwardRoleTestBit). When set,
//                                          the receiver first re-sends the message through kSenderVa at 0x140150f96 (CALL
//                                          0x14012a010, e8 75 90 fd ff). INFERRED that a set bit 2 is the server role (not read:
//                                          the server patch that sets it).
//    0x140150f85  MOV RDX,[RDX+0x10]      the forwarded message's payload pointer (SMsg+0x10).
//    0x140150f9b  MOV R9,[RDI+0x10]       the payload pointer (kReceiverPayloadPointer). No other read of SMsg.
//    0x140150fa4  MOV ECX,[R9]            the handle (kActivateHandleOffset = 0).
//    0x140150fa7  CMP CX,0x10             slot limit (kReceiverSlotLimit).
//    0x140150faf  SHR EDX,0x10            generation shift (kReceiverGenerationShift).
//    0x140150fbb  CMP [RBX+R8*4+0x13a],DX generation table (kNetGameGenerationTable).
//    0x140150fc6  MOVZX EAX,[RBX+R8*4+0x138] index table (kNetGameIndexTable).
//    0x140150fcf  CMP dword [R9+4],0      the active word (kActivateActiveOffset = 4).
//    0x140150fda  IMUL RCX,RAX,0x74       per-player stride (kPlayerStateStride).
//    0x140150fde  MOV [RCX+RBX+0x63feb],DL the flag byte (kActiveByteDisp).
//
// 4. Owners (ADR 0039): kReceiverVa is hooked in this tree only by the scenario probe (src/runtime/scenario/ability_probe.cpp, test
//    builds). kSenderVa and kSizeHelperVa are not hooked; kEnterVa is hooked on a client by the cooldown-node observer (cooldown_node_use_targets.h), which owns it. A shipped listener on kReceiverVa would be a second owner in
//    scenario builds, so none is built by this piece.
//
// 5. Frequency, INFERRED (ADR 0038): the receiver runs once per received message per peer, the node once per node entry. Neither
//    is per frame by reading the call sites. NOT ESTABLISHED by measurement.
//
// 6. Quest twins, FACT (the store libr15.so's dynamic symbols, this pass): CR15NetGame::AbilityActivateCB 0x1362f54 (st_size 184),
//    CR15NetGame::Broadcast<SR15NetAbilityActivate> 0x13df000, CR15NetAbilityCooldownNode::Enter 0x241a13c. Their bodies are not
//    read here, and nothing on the Quest is built by this piece.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace nevr_combat_item_use::ability_activate {

// Receiver: whole instructions at the start, 5 + 1 + 4 + 7 = 17 bytes.
inline constexpr std::uint64_t kReceiverVa = 0x140150f50;
inline constexpr std::uint32_t kReceiverSize = 160;
inline constexpr std::uint64_t kReceiverRet = 0x140150fef;
inline constexpr std::size_t kReceiverBoundary = 17;
inline constexpr std::size_t kReceiverPrologueSize = 17;  // the bytes read, as the array size
inline constexpr std::array<std::uint8_t, kReceiverPrologueSize> kReceiverPrologue = {
    0x48, 0x89, 0x5c, 0x24, 0x08,                    // MOV qword ptr [RSP+8],RBX
    0x57,                                            // PUSH RDI
    0x48, 0x83, 0xec, 0x30,                          // SUB RSP,0x30
    0x48, 0x8b, 0x81, 0xa0, 0x2d, 0x00, 0x00};      // MOV RAX,[RCX+0x2da0]
inline constexpr std::array<std::size_t, 4> kReceiverInstructionLengths = {5, 1, 4, 7};

// Sender: whole instructions, 3 + 4 + 4 + 4 + 1 = 16 bytes; the byte after is the start of PUSH R14.
inline constexpr std::uint64_t kSenderVa = 0x14012a010;
inline constexpr std::uint64_t kSenderRetVa = 0x14012a309;  // the last RET; int3 padding follows
inline constexpr std::size_t kSenderBoundary = 16;
inline constexpr std::size_t kSenderPrologueSize = 16;  // the bytes read, as the array size
inline constexpr std::array<std::uint8_t, kSenderPrologueSize> kSenderPrologue = {
    0x48, 0x8b, 0xc4,                                // MOV RAX,RSP
    0x48, 0x89, 0x58, 0x08,                          // MOV [RAX+8],RBX
    0x48, 0x89, 0x68, 0x10,                          // MOV [RAX+0x10],RBP
    0x48, 0x89, 0x70, 0x18,                          // MOV [RAX+0x18],RSI
    0x57};                                           // PUSH RDI
inline constexpr std::array<std::size_t, 5> kSenderInstructionLengths = {3, 4, 4, 4, 1};
inline constexpr std::uint64_t kSenderNextVa = kSenderVa + kSenderBoundary;
inline constexpr std::array<std::uint8_t, 2> kSenderNextBytes = {0x41, 0x56};  // PUSH R14 (read at 0x14012a020)

// Cooldown node Enter: whole instructions, 5 + 5 + 1 + 4 = 15 bytes; the byte after is the start of MOV RAX,[RCX+0x18].
inline constexpr std::uint64_t kEnterVa = 0x140dd8f40;
inline constexpr std::size_t kEnterBoundary = 15;
inline constexpr std::size_t kEnterPrologueSize = 15;  // the bytes read, as the array size
inline constexpr std::array<std::uint8_t, kEnterPrologueSize> kEnterPrologue = {
    0x48, 0x89, 0x5c, 0x24, 0x10,                    // MOV [RSP+0x10],RBX
    0x48, 0x89, 0x74, 0x24, 0x20,                    // MOV [RSP+0x20],RSI
    0x57,                                            // PUSH RDI
    0x48, 0x83, 0xec, 0x30};                         // SUB RSP,0x30
inline constexpr std::array<std::size_t, 4> kEnterInstructionLengths = {5, 5, 1, 4};
inline constexpr std::uint8_t kEnterNextByte = 0x48;  // the byte at kEnterVa + kEnterBoundary

// Enter builds the message (section 2 of the file comment).
inline constexpr std::size_t kNodeDataPointer = 0xb0;               // MOV RBX,[RCX+0xb0] at 0x140dd8f56
inline constexpr std::size_t kNodeDataHandleOffset = 0;             // MOV EAX,[RBX] at kEnterHandleLoadVa
inline constexpr std::size_t kNodeDataActivatedOffset = 6;          // MOVZX EAX,byte [RBX+6] at kEnterActiveLoadVa
inline constexpr std::size_t kEnterMessageStackOffset = 0x50;       // the message at RSP+0x50
inline constexpr std::uint64_t kEnterNodeDataLoadVa = 0x140dd8f56;
inline constexpr std::uint64_t kEnterHandleLoadVa = 0x140dd901e;
inline constexpr std::uint64_t kEnterHandleStoreVa = 0x140dd9039;
inline constexpr std::uint64_t kEnterActiveLoadVa = 0x140dd903d;
inline constexpr std::uint64_t kEnterActiveStoreVa = 0x140dd9048;
inline constexpr std::uint64_t kEnterMessageArgVa = 0x140dd9056;
inline constexpr std::uint64_t kEnterSendCallVa = 0x140dd906c;

// The send helper that passes the size and names the type (section 1 of the file comment).
inline constexpr std::uint64_t kSizeHelperVa = 0x140129f00;
inline constexpr std::uint64_t kSizeHelperRetVa = 0x140129fba;
inline constexpr std::array<std::uint64_t, 3> kSizeHelperCallVas = {0x14012a0e3, 0x14012a1f3, 0x14012a2d7};
inline constexpr std::uint64_t kSizeHelperSendCallVa = 0x140129f9e;
inline constexpr std::uint64_t kSymbolNameLeaVa = 0x140129fd4;
inline constexpr std::uint64_t kSymbolNameVa = 0x1416d5cc0;
inline constexpr std::string_view kSymbolName = "SR15NetAbilityActivate";
inline constexpr std::size_t kSymbolNameHashSkip = 1;  // the LEA points one byte in: the 'S' is not hashed
inline constexpr std::uint64_t kSymbolNameArgVa = kSymbolNameVa + kSymbolNameHashSkip;

// The sender's item size: MOV qword ptr [RSP+0x20],8 at kActivateSizeImmVa, inside kSizeHelperVa.
inline constexpr std::uint64_t kActivateSizeImmVa = 0x140129f85;
inline constexpr std::uint32_t kActivateSizeImm = 8;

// The message (section 2 of the file comment).
inline constexpr std::size_t kActivateSize = 8;
inline constexpr std::size_t kActivateHandleOffset = 0;
inline constexpr std::size_t kActivateHandleBytes = 4;
inline constexpr std::size_t kActivateActiveOffset = 4;
inline constexpr std::size_t kActivateActiveBytes = 4;
inline constexpr std::size_t kActivateSpareBytes = kActivateSize - kActivateHandleBytes - kActivateActiveBytes;
inline constexpr bool kActivateNamesTacMod = false;  // the negative answer of this piece

// The receiver's reads of the message and of the net game (section 3 of the file comment).
inline constexpr std::size_t kReceiverPayloadPointer = 0x10;  // SMsg + 0x10: the payload pointer, read at 0x140150f9b
inline constexpr std::size_t kSmsgSenderPeerOffset = 0;       // SMsg + 0: the sender peer, which the receiver does not read
inline constexpr std::size_t kNetGameRoleFlagsPtr = 0x2da0;   // MOV RAX,[RCX+0x2da0] at 0x140150f5a
inline constexpr unsigned kForwardRoleShift = 2;              // SHR R8B,2 at 0x140150f6a
inline constexpr unsigned kForwardRoleTestBit = 1;            // TEST R8B,1 at 0x140150f6e, after the shift: the original bit 2
inline constexpr std::uint32_t kReceiverSlotLimit = 0x10;     // CMP CX,0x10 at 0x140150fa7
inline constexpr unsigned kReceiverGenerationShift = 16;      // SHR EDX,0x10 at 0x140150faf
inline constexpr std::size_t kNetGameIndexTable = 0x138;      // MOVZX EAX,[RBX+R8*4+0x138] at 0x140150fc6
inline constexpr std::size_t kNetGameIndexWordBytes = sizeof(std::uint16_t);  // the u16 index word read at 0x140150fc6
inline constexpr std::size_t kNetGameGenerationTable = 0x13a; // CMP [RBX+R8*4+0x13a],DX at 0x140150fbb
inline constexpr std::size_t kNetGameTableStride = 4;         // SIB scale 4 in both accesses (byte 0x83)
inline constexpr std::uint8_t kNetGameTableSib = 0x83;        // the SIB byte of both table accesses
inline constexpr std::size_t kPlayerStateStride = 0x74;       // IMUL RCX,RAX,0x74 at 0x140150fda
inline constexpr std::size_t kActiveByteDisp = 0x63feb;       // MOV [RCX+RBX+0x63feb],DL at 0x140150fde

// The receiver's forward call: CALL 0x14012a010 at 0x140150f96, e8 75 90 fd ff.
inline constexpr std::uint64_t kReceiverForwardCallVa = 0x140150f96;
inline constexpr std::int32_t kReceiverForwardCallRel32 = -159627;

// Quest twins (section 6 of the file comment).
inline constexpr std::uint64_t kQuestReceiverVa = 0x1362f54;
inline constexpr std::uint32_t kQuestReceiverSize = 184;
inline constexpr std::uint64_t kQuestSenderVa = 0x13df000;
inline constexpr std::uint64_t kQuestEnterVa = 0x241a13c;

static_assert(kReceiverBoundary == kReceiverPrologueSize && kReceiverPrologueSize == kReceiverPrologue.size(), "the receiver prologue is whole instructions of 17 bytes");
static_assert(kSenderBoundary == kSenderPrologueSize && kSenderPrologueSize == kSenderPrologue.size(), "the sender prologue is whole instructions of 16 bytes");
static_assert(kEnterBoundary == kEnterPrologueSize && kEnterPrologueSize == kEnterPrologue.size(), "the Enter prologue is whole instructions of 15 bytes");
static_assert(kActivateHandleBytes + kActivateActiveBytes == kActivateSize, "the message is the handle and the active word");
static_assert(kActivateHandleOffset + kActivateHandleBytes == kActivateActiveOffset, "the active word follows the handle");
static_assert(kActivateActiveOffset + kActivateActiveBytes == kActivateSize, "the active word ends the message");
static_assert(kActivateSpareBytes == 0, "a message of eight bytes has no room for an item or ability id");
static_assert(!kActivateNamesTacMod, "S57: the message names no tac mod");
static_assert(kNetGameGenerationTable == kNetGameIndexTable + kNetGameIndexWordBytes, "a slot's generation word follows its index word");
static_assert(kReceiverRet == kReceiverVa + kReceiverSize - 1, "the RET is the last byte of the receiver");

}  // namespace nevr_combat_item_use::ability_activate
