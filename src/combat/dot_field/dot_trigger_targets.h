// Ported from he_is_the_cat's fix_dot_trigger.py (read as text at 82ad7ba).
#pragma once

// The game's addresses and bytes that the DOT trigger script's hooks read or pin: the script mp_combat_grenade_dot_trigger,
// 4e8af51fe7d6af8c (a rekeyed copy of the stock detonator, 190ed14fe3da5ed1), the dispatcher FUN_18000B870 and resolve_next_node,
// and the eight stock-byte sites that the copy's own rewrites use. Each RVA is in that script DLL, from its base. A row with a null
// detour is a pin: its bytes are checked with the script's other rows and nothing is written there
// (nevr_script_hooks::Hook, src/runtime/hook/script_hooks.h).
//
// The values are copied from src/runtime/combat/dot_trigger.h, the stock file, which keeps its own copy until its cutover removes
// it. Its header comments carry the sources and the claims that are not confirmed (the three event handlers' threads, the node
// mapping and the release transition are Cat's, marked unconfirmed there); this header adds no fact. The binding test ties the two
// copies (src/combat/dot_field/tests/dot_trigger_binding_test.cpp).

#include <cstddef>
#include <cstdint>

namespace nevr_combat::dot_field::dot_trigger_targets {

inline constexpr std::uint64_t kScript = 0x4e8af51fe7d6af8cULL;  // mp_combat_grenade_dot_trigger
inline constexpr std::uint32_t kDispatchRva = 0xB870;            // FUN_18000B870 (..0xBD00)
inline constexpr std::uint32_t kNextNodeRva = 0xBD00;            // resolve_next_node (..0xCDD0)
// resolve_next_node ends here (it runs from kNextNodeRva).
inline constexpr std::uint32_t kNextNodeEndRva = 0xCDD0;

// The stock bytes at the two entries: the dispatcher's first 16 (`push rbx; push rdi; sub rsp,0x28; movabs rax, imm64`) and
// resolve_next_node's first 10 (`mov eax, 0x80c21f22; cmp rcx, rax; jg rel32`).
inline constexpr std::uint8_t kDispatchPrologue[] = {0x40, 0x53, 0x57, 0x48, 0x83, 0xec, 0x28, 0x48,
                                                     0xb8, 0xf2, 0xc4, 0xe6, 0xb7, 0x89, 0x48, 0x0c};
inline constexpr std::uint8_t kNextNodePrologue[] = {0xb8, 0x22, 0x1f, 0xc2, 0x80, 0x48, 0x3b, 0xc8, 0x0f, 0x8f};

// Cat's eight sites in the stock detonator, read with objdump -d. Each is a pin of the copy's bytes.
inline constexpr std::size_t kEventSiteCount = 3;
inline constexpr std::size_t kNodeSiteCount = 5;
inline constexpr std::size_t kSitePinCount = kEventSiteCount + kNodeSiteCount;
// The event site is a `movabs rax, imm64`: the event is the immediate, two bytes after the instruction's start.
inline constexpr std::uint32_t kMovabsImmOffset = 2;

// The event sites: the movabs at each RVA, whose imm64 is one of the three trigger events.
inline constexpr std::uint32_t kEventSiteRva[kEventSiteCount] = {0xBA9A, 0xBB22, 0xBBAA};
inline constexpr std::uint8_t kEventSiteBytes[kEventSiteCount][8] = {
    {0x43, 0xdd, 0x51, 0xfc, 0x7d, 0xce, 0x60, 0x03},  // delegate_onspawnedremote, 0x0360ce7dfc51dd43
    {0x52, 0xf2, 0x99, 0x32, 0xa8, 0x25, 0x87, 0x08},  // delegate_ondeposited, 0x088725a83299f252
    {0x3e, 0x73, 0x37, 0x0a, 0x19, 0x28, 0xb4, 0x71},  // delegate_ontypechanged, 0x71b428190a37733e
};

// The node sites: each is `mov eax, <stock next node>; ret` at its RVA (six bytes, ret-terminated).
inline constexpr std::uint32_t kNodeSiteRva[kNodeSiteCount] = {0xC3C1, 0xCD59, 0xC658, 0xC8F1, 0xC927};
inline constexpr std::uint8_t kNodeSiteBytes[kNodeSiteCount][6] = {
    {0xb8, 0xf5, 0x5a, 0x41, 0x70, 0xc3},  // onspawnedlocal: stock next 0x70415af5
    {0xb8, 0x9c, 0xb2, 0xd4, 0x7f, 0xc3},  // autorun: stock next 0x7fd4b29c
    {0xb8, 0xa6, 0xd5, 0x21, 0x65, 0xc3},  // server onstatechanged: stock next 0x6521d5a6
    {0xb8, 0xec, 0xf5, 0x4d, 0xac, 0xc3},  // client onstatechanged, activated: stock next 0xac4df5ec
    {0xb8, 0x85, 0x6a, 0xbf, 0xca, 0xc3},  // client onstatechanged, Exploded: stock next 0xcabf6a85
};

}  // namespace nevr_combat::dot_field::dot_trigger_targets
