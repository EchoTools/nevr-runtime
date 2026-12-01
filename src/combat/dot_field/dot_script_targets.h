// Ported from he_is_the_cat's fix_dot_script.py and fix_dot_field.py (both named in the item list of dot_script_rules.h; the read of fix_dot_script.py is recorded at 4cb13264c, "He_is_the_cat's fix_dot_script.py, read as text, made the same three changes as byte patches", and tools/cmd/content-pack-build/steps_dot_field.go cites fix_dot_field.py at 82ad7ba).
#pragma once

// The game's addresses and bytes that the DOT FIELD's script hooks read or pin: the script mp_combat_grenade_dot (DOT FIELD),
// 97d0806e6ea89130, the stock bytes at each RVA and the node layout the PlaySound hook reads. Each RVA is in that script DLL,
// from its base. A row with a null detour is a pin: its bytes are checked with the script's other rows and nothing is written
// there (nevr_script_hooks::Hook, src/runtime/hook/script_hooks.h).
//
// The stock bytes are read from the shipped script DLL with objdump -d (the sites in dot_script_rules.h's item list say which
// listing arm each one is). The claims that are not confirmed (the sound names, the scene-set log lines and the pull toward 0,0,0
// are Cat's) are marked unconfirmed in dot_script_rules.h; this header adds no fact. The binding test pins every value here
// (src/combat/dot_field/tests/dot_script_binding_test.cpp).

#include <cstddef>
#include <cstdint>

namespace nevr_combat::dot_field::dot_script_targets {

inline constexpr std::uint64_t kScript = 0x97d0806e6ea89130ULL;

// The PlaySound node's event is a dword at this offset from the node (a builder stores it with `movl $imm32,-0x11(%rbp)`).
inline constexpr std::uintptr_t kEventOffset = 0x28;

// The call target of both PlaySound builders (read with objdump -d; its name is not in the DLL's export table).
inline constexpr std::uint32_t kPlaySoundExecuteRva = 0x3D10;
// `mov [rsp+8],rbx; push rdi; sub rsp,0x20; cmp qword [rdx+0x18],0`
inline constexpr std::uint8_t kPlaySoundPrologue[] = {0x48, 0x89, 0x5c, 0x24, 0x08, 0x57, 0x48, 0x83,
                                                      0xec, 0x20, 0x48, 0x83, 0x7a, 0x18, 0x00};

inline constexpr std::uint32_t kNextNodeRva = 0x10F30;
// `mov eax, 0x8354b4cb; cmp rcx, rax; jg ...`
inline constexpr std::uint8_t kNextNodePrologue[] = {0xb8, 0xcb, 0xb4, 0x54, 0x83, 0x48, 0x3b, 0xc8, 0x0f, 0x8f};

// The two PlaySound builders' store and call (12 bytes each: the store is 7, the call 5 and reaches kPlaySoundExecuteRva).
inline constexpr std::uint32_t kFieldSoundSiteRva = 0xAA54;  // movl $0xf7c92b80,-0x11(%rbp); call 0x180003d10
inline constexpr std::uint8_t kFieldSoundSite[] = {0xc7, 0x45, 0xef, 0x80, 0x2b, 0xc9, 0xf7,
                                                   0xe8, 0xb0, 0x92, 0xff, 0xff};
inline constexpr std::uint32_t kMagazineSoundSiteRva = 0xDDC4;  // movl $0xc9cd3996,-0x11(%rbp); call 0x180003d10
inline constexpr std::uint8_t kMagazineSoundSite[] = {0xc7, 0x45, 0xef, 0x96, 0x39, 0xcd, 0xc9,
                                                      0xe8, 0x40, 0x5f, 0xff, 0xff};

// The setup node's stock next-node immediate (`mov eax, 0x9507dc91`, the value resolve_next_node returns for out).
inline constexpr std::uint32_t kSetupNextImmediateRva = 0x116AF;
inline constexpr std::uint8_t kSetupNextImmediate[] = {0xb8, 0x91, 0xdc, 0x07, 0x95};

// The three scene-set nodes the setup chain and the field's show and hide paths reach, and the helper they call.
inline constexpr std::uint32_t kShowSceneSetRva = 0xCFE0;   // FUN_18000CFE0, node 9507dc91: ARC_SCENE on
inline constexpr std::uint32_t kHideSceneSetRva = 0xDA00;   // FUN_18000DA00, node 69412c20: ARC_SCENE off
inline constexpr std::uint32_t kBubbleSceneSetRva = 0xAC90; // FUN_18000AC90, node e94b7b9c: stores ARC_SCENE with flag 0
inline constexpr std::uint32_t kReadContextVariablesRva = 0x4270;  // the helper the three nodes call (weak pin, see the note on kReadContextPrologue)

// The 16-byte prologues of the three scene-set nodes: `mov rax,rsp; sub rsp,0x68; movdqa xmm0,[rip+disp32]` and the first
// byte of the next store (c7: `mov dword`).
inline constexpr std::uint8_t kShowSceneSetPrologue[] = {0x48, 0x8b, 0xc4, 0x48, 0x83, 0xec, 0x68, 0x66,
                                                         0x0f, 0x6f, 0x05, 0xa1, 0xe9, 0x00, 0x00, 0xc7};
inline constexpr std::uint8_t kHideSceneSetPrologue[] = {0x48, 0x8b, 0xc4, 0x48, 0x83, 0xec, 0x68, 0x66,
                                                         0x0f, 0x6f, 0x05, 0x81, 0xdf, 0x00, 0x00, 0xc7};
inline constexpr std::uint8_t kBubbleSceneSetPrologue[] = {0x48, 0x8b, 0xc4, 0x48, 0x83, 0xec, 0x68, 0x66,
                                                           0x0f, 0x6f, 0x05, 0xf1, 0x0c, 0x01, 0x00, 0xc7};
// The helper's first bytes (kReadContextVariablesRva). These are the same 15 bytes as kPlaySoundPrologue, so the pin does not tell
// the helper from Execute (a WEAK PIN: the bytes past these 15 are not read in this tree, so the pin is not lengthened).
inline constexpr std::uint8_t kReadContextPrologue[] = {0x48, 0x89, 0x5c, 0x24, 0x08, 0x57, 0x48, 0x83,
                                                        0xec, 0x20, 0x48, 0x83, 0x7a, 0x18, 0x00};

// A scene-set node's object holds its context at this offset (the layout the rebuilt nodes read).
inline constexpr std::size_t kContextPointer = 0x68;

}  // namespace nevr_combat::dot_field::dot_script_targets
