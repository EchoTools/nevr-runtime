#pragma once

#include <cstdint>

/// <summary>
/// Memory patch addresses for EchoVR game modifications.
/// These are relative offsets from the game's base address.
/// Source: Reverse-engineered from echovr.exe
/// Validated against: echovr-reconstruction (struct/function names, offsets)
///                    the disassembly (Windows PE virtual addresses, decompilation)
///
/// CALLER-COUNT CONVENTION (N32): Numeric caller counts in this file are
/// disassembly snapshots stamped with the date and the exact query to
/// refresh them. They are NOT authoritative — a fresh analysis discovers
/// new callers. Before relying on a count for blast-radius analysis, run
/// the Keep-current command listed in the comment. Counts without a
/// Keep-current command are stale and should not be trusted.
/// </summary>
namespace nevr_patch_addresses {

// ============================================================================
// Server Mode Patches (PatchEnableServer)
// ============================================================================

/// Address: fcn.140157fb0, disassembly 0x140157fb0 (BeginMultiplayer and fcn.14015a050..fcn.14015a500 call it).
/// The site is 0x113 bytes in, at disassembly 0x1401580C3 (RVA 0x1580C3), after MOV RAX,[RSI+0x2DA0] at 0x1401580BC.
/// The patch takes effect only when fcn.140157fb0 executes. [RSI+0x2DA0] is a POINTER: the flags are the qword it
/// points to, loaded by MOV RCX,[RAX] at 0x1401580C3.
/// Original (stock bytes, ReVault read of echovr.exe): three TEST R14B / JNZ pairs, with R14D = 1 from 0x14015806F,
/// test bits 1, 2 and 6 of that qword. Bit 1 set jumps to 0x1401581B2; else bit 2 set falls to 0x1401580EB; else bit 6
/// set jumps to 0x1401581B2; else falls to 0x1401580EB. So the jump is taken when bit 1 OR (NOT bit 2 AND bit 6).
/// The bit names are not established here: ReVault's own comments name the same bits differently.
/// The game's CLI registry has NO -server/-dedicated argument — this NOP sled
/// is the correct approach. See: MatchLifecycle.cpp, CR15NetDedicatedLobby.cpp
/// Patched: OR QWORD ptr[rax], 0x6 sets bits 1 and 2 of that qword on every call that reaches the site. The NOPs
/// remove the three tests, so the function always continues at 0x1401580EB. Bits 3 and 14 are not read or written here.
constexpr uintptr_t SERVER_FLAGS_CHECK = 0x1580C3;
constexpr size_t SERVER_FLAGS_CHECK_SIZE = 40;

/// Address: FUN_1400ff4b0 (Logging initialization)
/// Reference: String "r14netserver" at 0x1416d2bb0
/// Prevents enabling "r14netserver" logging which requires missing files
/// Original: Comparison and move operations
/// Patched: MOV RBX, RAX; NOP
constexpr uintptr_t NETSERVER_LOGGING = 0xFFA58;
constexpr size_t NETSERVER_LOGGING_SIZE = 4;

/// Address: FUN_1400ff4b0 (Logging subject update)
/// Updates logging subject to "r14(server)" instead of "r14netserver"
/// Original: Conditional jump
/// Patched: JMP short (unconditional)
constexpr uintptr_t LOGGING_SUBJECT = 0xFFB0E;
constexpr size_t LOGGING_SUBJECT_SIZE = 2;

/// Address: CBroadcaster::Initialize (0x140F7FE50, 900 bytes; disassembly name "Initialize", tag broadcaster)
/// Its one caller is FUN_140F7F8B0 (CBroadcaster::InitializeFromJson, call site 0x140F7FE30), which builds the
/// netconfig mask from the JSON ("|allow_incoming" at 0x141CD0480 is bit 0). The mask is the fourth parameter (R9).
/// _local/config.json does not feed this function.
/// Hooked (N83): the detour sets bit 0 before the original runs (runtime/patch/broadcaster_allow_incoming.h).
/// Prologue: 48 8B C4 48 89 58 10 4C 89 48 20 (MOV RAX,RSP; MOV [RAX+0x10],RBX; MOV [RAX+0x20],R9).
constexpr uintptr_t BROADCASTER_INITIALIZE = 0xF7FE50;

/// Address: the game's error dialog (0x1400EA730, 274 bytes; void(HWND owner, const char* message, const char* title)).
/// Called by the init-error handler 0x140511B00 with the text it looked up for the error (the table at 0x142020100,
/// "Unknown error while loading the game." is its default entry). It logs a rule line, the title and the message at
/// level 2 (LEA ECX,[RDX+2] at 0x1400EA75F, 0x1400EA778, 0x1400EA791, 0x1400EA7A2), then calls MessageBoxW.
/// Hooked (#2245): lines logged while it runs are recorded at error (runtime/log/error_dialog_level.h).
/// Prologue: 48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 57 (saves RBX, RBP, RSI; PUSH RDI).
constexpr uintptr_t GAME_ERROR_DIALOG = 0xEA730;

/// Address: FUN_140116720 + 0x81D (Within PreprocessCommandLine)
/// Reference: String "-spectatorstream" at 0x1416d27b8
/// -spectatorstream IS a registered CLI argument in BuildCmdLineSyntaxDefinitions.
/// The isspectatorstream game expression variable (int32, symbol 0x993e022a8336e85a)
/// exists on R15NETGAMEEXPRESSION. Alternative: inject -spectatorstream into command line
/// or set the expression variable directly. NOP is simplest for fixed binary.
/// Original: JZ (conditional jump if arg not provided)
/// Patched: 6x NOP (fall through)
constexpr uintptr_t SPECTATORSTREAM_CHECK = 0x116F3D;
constexpr size_t SPECTATORSTREAM_CHECK_SIZE = 6;

// ============================================================================
// Offline Mode Patches (PatchEnableOffline)
// ============================================================================

/// Patches multiplayer initialization for offline mode
constexpr uintptr_t OFFLINE_MULTIPLAYER = 0xFDE0E;
constexpr size_t OFFLINE_MULTIPLAYER_SIZE = 5;

/// Patches incident reporting for offline mode
constexpr uintptr_t OFFLINE_INCIDENTS = 0x17F0B1;
constexpr size_t OFFLINE_INCIDENTS_SIZE = 2;

/// Patches title/session checks for offline mode
constexpr uintptr_t OFFLINE_TITLE = 0x17F77B;
constexpr size_t OFFLINE_TITLE_SIZE = 2;

/// Forces transaction service to load in offline mode (first patch)
constexpr uintptr_t OFFLINE_TRANSACTION_1 = 0x17F817;
constexpr size_t OFFLINE_TRANSACTION_SIZE = 2;

/// Forces transaction service to load in offline mode (second patch)
constexpr uintptr_t OFFLINE_TRANSACTION_2 = 0x17F823;

/// Skips failed logon service code in offline mode
constexpr uintptr_t OFFLINE_LOGON = 0x1AC83E;
constexpr size_t OFFLINE_LOGON_SIZE = 6;

/// Redirects tutorial beginning for offline mode
constexpr uintptr_t OFFLINE_TUTORIAL = 0xA7C685;
constexpr size_t OFFLINE_TUTORIAL_SIZE = 5;

// ============================================================================
// Headless Mode Patches (PatchEnableHeadless)
// ============================================================================

/// VA 0x1400ff4b0: Game initialization / logging setup (252+ lines)
/// Quest name: CGRenderer::Initialize @ Quest:0x188e278
/// Patch at +0xD1 skips renderer initialization
constexpr uintptr_t HEADLESS_RENDERER = 0xFF581;
constexpr size_t HEADLESS_RENDERER_SIZE = 2;

/// VA 0x14062c940: CLevel::Load (d:\projects\rad\dev\src\engine\libs\nodes\clevel.cpp, 447 bytes)
/// Patch at +0x151 skips effects resource loading
constexpr uintptr_t HEADLESS_EFFECTS = 0x62CA91;
constexpr size_t HEADLESS_EFFECTS_SIZE = 2;

/// HEADLESS_DELTATIME (0xCF46D) is patched on a server only, by patch/server_frame_wait.cpp (kOverrunDeltaRva, #2109).
/// 0x1400cf46d is the `jae` in CClock::UpdateAndPace taken when a frame took at least its step: `73 67` goes to
/// 0x1400cf4d6, where a fixed-step clock takes dt = step; EchoRelay's `73 7a` goes to 0x1400cf4e9, the variable-step arm
/// of the same choice (`lea rcx,[rdi+8]; call 0x1400ce8d0`, the measured elapsed time). The bytes shipped in this build
/// are `73 67`, and the patch was written for this build (C-Luddy, EchoTools/EchoRelay commit 21e15b28, imported in
/// 324857cc as GamePatches/patches.cpp: "if deltatime is higher than timestep tell engine time is deltatime"). Its premise holds: a server is always fixed-step (boot.cpp
/// sets the flag, config.cpp writes the step). It goes in only where the frame wait cannot return early, because the
/// measured elapsed time is unsigned and the clock's maximum dt is 10 s (server_frame_wait.h, MayPatchOverrunDelta).

/// Address: CBroadcaster::SendRecvDrain (0x140f8e310), the broadcaster port's once-a-frame UDP send and receive pump,
/// called by CBroadcaster::Update (0x140f8ea10, site 0x140f8ea58). Its first argument is the port; the port's socket
/// is the second quadword (`param_1[1]`, closed and set to -1 on a fatal error). #2109 records the port from a hook.
/// Prologue: push rbx; push rbp; push rsi; push r12; push r13 (40 53 55 56 41 54 41 55).
constexpr uintptr_t BROADCASTER_SEND_RECV_DRAIN = 0xF8E310;

/// Address: udp_recvfrom_sockaddr_storage (0x1401f8d90, CSysNet::ReceiveFrom): the only caller of the recvfrom import
/// (0x1416c3b50, xref 0x1401f8e42), called only by SendRecvDrain (site 0x140f8e7e0). Arguments: socket, a 0x80-byte
/// address, the buffer, the size (capacity in, bytes out), the state out; returns 0 except on an unmapped Winsock
/// error. #2109 hands it back what the frame wait read early. Prologue: mov [rsp+8],rbx; mov [rsp+0x18],rsi.
constexpr uintptr_t BROADCASTER_UDP_RECVFROM = 0x1F8D90;

/// Address: CBroadcastPort_SendPacket (0x140f89840): sends one datagram from a broadcaster port to a 0x80-byte address
/// (immediately through CSysNet::SendTo unless the port simulates lag). ReceiveFromPeer answers a raw ping through it
/// (0x140f86033); #2109's frame wait answers through it too. Returns the bytes sent, 0 when nothing was sent.
constexpr uintptr_t BROADCAST_PORT_SEND_PACKET = 0xF89840;

/// VA 0x140109209: CALL to FUN_140c31870 (ApplyGraphicsSettings) inside FUN_1401090c0
/// FUN_140c31870 calls ~66 CGRenderer methods (MSAA, TAA, resolution scale, etc.)
/// that assume a live renderer. Crashes on headless with no GPU.
/// Patch: NOP the 5-byte CALL instruction
constexpr uintptr_t HEADLESS_APPLY_GRAPHICS = 0x109209;
constexpr size_t HEADLESS_APPLY_GRAPHICS_SIZE = 5;

/// Address: DirectInput8Create call in CSceneRenderPipeline input init (0x141055DBB)
/// Source: the disassembly — fcn.141055d90 calls DirectInput8Create via delay-load thunk.
///   CSceneRenderPipeline::Create → fcn.141056090 → fcn.141055d90 → DirectInput8Create
/// The call spawns a DInput Enumeration Thread that polls HID devices indefinitely.
/// Patch: NOP the 5-byte CALL instruction to prevent DirectInput initialization.
constexpr uintptr_t HEADLESS_DINPUT = 0x1055DBB;
constexpr size_t HEADLESS_DINPUT_SIZE = 5;

/// Ground-truth VA 0x14154af7f (RVA 0x154af7f): the ONLY caller of the cgs_dx12
/// D3D12 device-init fcn.14058e7f0 (verified: single direct E8 call @ 0x14154af86).
/// The call block, in CEngine init (FUN_14154a950), is gated by graphics-enable
/// bit 0x100 at CEngine+0x2cfec:
///   14154af74: testl $0x100,0x2cfec(%r14)
///   14154af7f: je    0x14154afde        ; flag clear -> game's own device-free init
///   14154af81: call  0x1405977f0        ; flag set  -> graphics init prelude
///   14154af86: call  0x14058e7f0        ; flag set  -> D3D12 device create (asserts, no GPU)
///   14154afde: call  0x140599000        ; device-free init variant (je target)
///   14154afe3: call  0x140565320        ; both paths converge here
/// In server/headless the bit is re-set by the CEngineConfig copy at function
/// entry (so clearing it at entry is ineffective — measured, N6), and the game
/// runs full D3D12 init and aborts ("Unknown error while loading the game").
/// Force je(0x74) -> jmp(0xEB), same rel8 displacement 0x5d, so the game takes
/// its native graphics-disabled path (fcn.140599000) unconditionally. Skip, not
/// stub — reproduces the game's own device-free branch. Prologue-VALIDATED.
constexpr uintptr_t HEADLESS_DX12_INIT = 0x154AF7F;
constexpr unsigned char HEADLESS_DX12_INIT_EXPECT = 0x74;  // je rel8
constexpr unsigned char HEADLESS_DX12_INIT_PATCH = 0xEB;   // jmp rel8 (same displacement)

/// Ground-truth VA 0x14154b0e4 (RVA 0x154b0e4): the renderer-init gate in the same
/// CEngine init (FUN_14154a950), gated by graphics-enable bit 0x1 at CEngine+0x2cfec:
///   14154b0dc: testb $0x1,0x2cfec(%r14)
///   14154b0e4: je    0x14154b117        ; bit clear -> skip renderer init entirely
///   14154b0e6: lea   "Initializing renderer" ; log
///   14154b0fd: call  0x141549ec0        ; bit set  -> renderer init (asserts, no GPU)
///   14154b117: (success continuation)
/// The renderer init (fcn.141549ec0) sets CEngine+0x2cec0; the success path at
/// 0x14154b11c re-checks that field and BACKFILLS it (call 0x14154a1f0) when the
/// init was skipped — i.e. the game natively supports the renderer-disabled path.
/// Force je(0x74)->jmp(0xEB), same rel8 displacement 0x31, so headless takes it.
constexpr uintptr_t HEADLESS_ENGINE_RENDER_INIT = 0x154B0E4;

/// Ground-truth VA 0x14154b38f (RVA 0x154b38f): the GUI-subsystem-init gate in the
/// same CEngine init (FUN_14154a950). GUI Initialize (0x140f92b70, single caller
/// here) creates GPU resources (fcn.1405933c0 -> the crashing fcn.14053f170) and
/// sets the "GUI ready" flag DAT_1420db9b1. The call is natively gated by r15d,
/// which is set to 1 (0x14154b345) ONLY when the renderer-enable bit 0x1 at
/// CEngine+0x2cfec AND renderer-status bit 16 at CEngine+0x2cff0 are both set:
///   14154b38c: test %r15d,%r15d
///   14154b38f: je   0x14154b3d6        ; r15d==0 -> game's own "no renderer -> skip GUI init" branch
///   14154b3d1: call 0x140f92b70        ; r15d!=0 -> GUI init (GPU resource create, asserts no GPU)
/// Skipping GUI init keeps DAT_1420db9b1=0, so ALL font/GUI resource loads
/// (fcn.140f90990, gui.cpp) early-return instead of creating GPU resources against
/// the null device (N7 crash @ 0x1413581E4). A dedicated server has no UI, so this
/// reproduces the game's own headless GUI-absent path. Force je(0x74)->jmp(0xEB),
/// same rel8 displacement 0x45. Prologue-VALIDATED.
constexpr uintptr_t HEADLESS_GUI_INIT = 0x154B38F;

/// Ground-truth VA 0x14154d7e4 (RVA 0x154d7e4): the render-submit-context init gate,
/// in FUN_14154d6c0 (CEngine vtable slot 8, 0x14154d6c0..0x14154d7f8), tail block:
///   14154d7dd: testb $0x1,0x2cfec(%rbx)   ; renderer-enable bit 0x1 at CEngine+0x2cfec
///   14154d7e4: je    0x14154d7ef          ; bit clear -> game's own "no renderer -> skip" branch
///   14154d7e6: lea   0x8(%rbx),%rcx
///   14154d7ea: call  0x14102f630          ; bit set  -> render-submit-context init cluster
///   14154d7ef: (ret)
/// FUN_14102f630 initializes render-submit contexts; its chain
/// FUN_14054b5e0 -> FUN_14059dcb0 -> CRenderSubmitContext::RequestBuffer @ 0x1405bc4d0
/// computes align_up(size, granularity) via `div r15` @ 0x1405bc52a with granularity
/// (the buffer descriptor's uint16 field +0x5c) = 0 when no GPU device exists ->
/// INT_DIVIDE_BY_ZERO (N8). We force-skip the renderer INIT (0x14154b0e4) but never
/// clear bit 0x1, so it stays SET and this later gate's je is not taken -> the init
/// runs -> div-by-zero. Verified by the N8 crash stack: frame #7 return = 0x14154d7ef
/// (right after this call), frame #6 inside FUN_14102f630, frame #5 inside
/// FUN_14054b5e0, frame #2 inside FUN_14059dcb0. Force je(0x74)->jmp(0xEB), same rel8
/// displacement 0x09, so headless takes the game's native renderer-disabled branch and
/// the render-submit path never runs. Skip, not stub. Prologue-VALIDATED.
constexpr uintptr_t HEADLESS_RENDER_SUBMIT_INIT = 0x154D7E4;

/// Ground-truth VA 0x14154b683 (RVA 0x154b683): the renderer-enable gate in
/// FUN_14154b670, using the inverted-test idiom (opcode `jne` 0x75, not `je`):
///   14154b676: mov  0x2cfec(%rcx),%eax   ; graphics-enable word [CEngine+0x2cfec]
///   14154b67f: not  %eax
///   14154b681: test $0x1,%al             ; renderer-enable bit 0x1
///   14154b683: jne  0x14154b6dd          ; bit CLEAR -> skip renderer work (native branch)
///   14154b6a9: call 0x14154da10          ; bit SET  -> runs -> fcn.14056d560 null deref
/// fcn.14056d560 is a float getter (`movss 0x1258(%rcx),%xmm0`) that dereferences a
/// null render object (RCX from [CEngine+0x2cee0]) when no device exists ->
/// ACCESS_VIOLATION @ 0x14056d560 (N9). Same root cause as N8: bit 0x1 is left SET by
/// the branch-force strategy, so this renderer-gated function runs. Verified by the N9
/// crash stack: frame #2 return = 0x14154b6ae (right after `call 0x14154da10`), #13 in
/// GAME_MAIN. Force jne(0x75)->jmp(0xEB), same rel8 displacement 0x58, so headless takes
/// the game's native renderer-disabled branch. Skip, not stub. Prologue-VALIDATED.
constexpr uintptr_t HEADLESS_RENDER_SETUP = 0x154B683;

/// Per-gate metadata for the headless render-gate install loop in mode_patches.cpp.
/// ADDING OR REMOVING A GATE: add/remove an entry here — the loop in mode_patches.cpp
/// iterates this table, so the call sites CANNOT drift from it. The test reads
/// HEADLESS_GATE_COUNT which changes mechanically.
struct HeadlessGate {
    uintptr_t rva;
    unsigned char expected_opcode;  // 0x74=je, 0x75=jne — all patched to jmp (0xEB)
    const char* description;
};
constexpr HeadlessGate HEADLESS_GATE_TABLE[] = {
    {HEADLESS_DX12_INIT, HEADLESS_DX12_INIT_EXPECT, "D3D12 device init skipped"},
    {HEADLESS_ENGINE_RENDER_INIT, 0x74, "renderer init skipped"},
    {HEADLESS_GUI_INIT, 0x74, "GUI subsystem init skipped"},
    {HEADLESS_RENDER_SUBMIT_INIT, 0x74, "render-submit-context init skipped"},
    {HEADLESS_RENDER_SETUP, 0x75, "renderer setup skipped"},
};
constexpr int HEADLESS_GATE_COUNT = sizeof(HEADLESS_GATE_TABLE) / sizeof(HEADLESS_GATE_TABLE[0]);
static_assert(HEADLESS_GATE_COUNT == 5,
    "Gate count changed — update HEADLESS_GATE_TABLE entries only; "
    "mode_patches.cpp iterates this table mechanically");

/// Address: CEngineConfig::operator= (0x141547360, FUN_141547360)
/// Called from CRenderPipeline::InitStages — single caller (verified in the disassembly)
/// to copy the source engine config struct into CEngine+0x2cf98. Copies ~0x98
/// bytes via MOVUPS/MOV/MOVSD, including the 32-bit graphics-enable word at
/// offset 0x54 into the copy (== CEngine+0x2cfec). Hooked in server mode to
/// clear renderer-enable bit 0x1 AFTER the copy, so ALL downstream bit-0x1
/// tests in the CEngine init take their native je device-free branches
/// uniformly — covering render-worker threads that per-gate branch-force
/// patches cannot reach.
/// Prologue: 48 89 5c 24 08 57 48 83 ec 20 (MinHook-safe: 10 bytes before
/// first branch). RCX at entry = CEngine+0x2cf98 (dest); bit clear is at
/// [RCX+0x54] = [CEngine+0x2cfec].
constexpr uintptr_t CENGINE_CONFIG_COPY = 0x1547360;

/// Address: SYSNET internet-connectivity check (fcn.1401f6fa0, 124 bytes)
/// Called from fcn.140157fb0 (multiplayer init orchestrator) to verify
/// internet connectivity before loading server support and setting service hosts.
/// Uses CoCreateInstance(INetworkListManager) + InternetGetConnectedState.
/// In headless/server mode under Wine, this reports no internet and the net game switches to
/// NoNetwork. The server hooks it to always return TRUE so that switch does not happen. It does
/// not begin multiplayer: on a server nothing did until the state machine queued
/// BeginMultiplayerLobby after the login (lifecycle/server_bringup.h).
/// Return type: int64_t (1 = connected, 0 = not connected)
/// Prologue: 48 89 5c 24 08 57 48 83 ec 20 (MinHook-safe: 10 bytes)
constexpr uintptr_t SYSNET_CHECK = 0x1F6FA0;

// ============================================================================
// Server Global GameSpace Crash Fix
// ============================================================================

/// Address: CR15Game::InitializeGlobalGameSpace (0x140110ab0, 450 bytes)
/// This client-side function searches for a player actor and CDialogueSceneCS
/// in the global (menu) gamespace. In dedicated server mode there is no local
/// player, so the actor lookup fails and the function calls the fatal error
/// handler (ExitProcess(1) + int3). Hook this to return early in server mode,
/// setting only the gamespace pointer (CR15Game+0x7AF0) which downstream code
/// needs.
constexpr uintptr_t INIT_GLOBAL_GAMESPACE = 0x110ab0;

/// Address: Game main wrapper (0x1400cd510, 62 bytes)
/// Called from WinMain. An MSVC SEH frame around the game's main function.
///
/// It does not "call the BugSplat crash handler if it returns", and no return
/// value is tested. The bytes (disassembly):
///
///   SUB  RSP,0x38
///   MOV  qword [RSP+0x20],0
///   CALL 0x1400cd550          ; CR15Game main
///   MOV  qword [RSP+0x20],RAX ; store the result
///   JMP  0x1400cd549          ; -> epilogue
///   ...                       ; __except block, SKIPPED on the normal path
///   ADD  RSP,0x38
///   RET
///
/// The return value is NOT dropped: the wrapper returns GameMain's RAX and WinMain's CRT start-up
/// passes it to ExitProcess, so it is the process exit code. A hook of this function must return
/// the original result. Measured on one build, same close path: a hook declared VOID that ended on a
/// bool-returning call gave `ExitProcess(1)` (nevr-2026-10-10T08-56-09.541.jsonl, launch-client.sh
/// "exited with code 1"); the same hook returning GameMain's result gave `ExitProcess(0)`
/// (nevr-2026-10-10T09-27-19.256.jsonl). Nothing in the wrapper tests the value, and the handler is
/// NOT reached by falling through: it is a `__try/__except` block entered by the OS exception
/// dispatcher during unwinding. So "hook this to restart the game loop on crash" describes a control
/// flow that does not exist: on a normal return this function simply returns.
constexpr uintptr_t GAME_MAIN_WRAPPER = 0x0CD510;

/// Address: Game main function (0x1400cd550, 676 bytes)
/// The actual game execution — creates CR15Game, enters the game loop via vtable
/// calls. Returns when the game encounters a fatal error or shuts down.
constexpr uintptr_t GAME_MAIN = 0x0CD550;

/// ###########################################################################
/// ## THESE TWO NAMES ARE WRONG. DO NOT REASON FROM THEM. (N83)              ##
/// ###########################################################################
///
/// If you are about to conclude "this is entity/rendering code, therefore it is
/// safe to skip on a headless server" — that is the exact inference that severed
/// the ServerDB→game message path. See N83 (self-collision — two code paths detour the same address).
///
/// Verified by disassembly (echovr.exe):
///   0xF80ED0 is CBroadcaster::Listen — message-listener REGISTRATION.
///            Returns a uint16 listener id; 0xFFFF is its failure sentinel
///            (MOV ESI,0xffff @0x140f80f24; MOVZX EAX,SI @0x140f81046).
///   0xF87AA0 is CBroadcaster::ReceiveLocalEvent — the listener DISPATCHER.
///            Invokes each registered delegate at
///            CALL qword ptr [R10+0x28] @0x140f87c90. Nothing else reaches it.
///
/// The names below are retained ONLY because renaming them is a wide,
/// behaviour-adjacent edit that must be made together with the N83 fix, not
/// ahead of it. The size and offset facts in the original comments were right;
/// the identity was invented, and every later reader inherited it.
///
/// Corrections to the original annotations:
///   - "Called from 109+ sites"  -> the disassembly shows 17 callers.
///   - "entity property dispatch" -> it is the broadcaster listener dispatch.
///   - the +0x448 flags check     -> real, but only in the TRACE block, which is
///     skipped when bit 0x800 is clear. It does not describe the dispatch half
///     that our hook actually suppresses.
///
/// STILL TRUE, and why these hooks are not simply deleted: the AV they guard is
/// real. [inner+0x5e0] IS the first thing CBroadcaster::Listen dereferences
/// (0x140f80f17 -> reads [RAX+0x3ff8] @0x140f80f1e), and a garbage pointer of
/// 0x10 lands exactly on the documented 0x4008. Someone hit a genuine crash.
/// Whether it still occurs is the open question in
/// N83 (self-collision) — answerable only by a live run, not by reading.
///
/// Both RVAs are ALSO assigned as live function pointers in
/// src/abi/echovr_functions.cpp (BroadcasterReceiveLocalEvent and BroadcasterListen), so detouring them makes our own calls
/// re-enter our own hooks. tools/verify_hook_invariants.py fails the build if a
/// NEW address joins that intersection.
constexpr uintptr_t BROADCASTER_LISTEN = 0xF80ED0;               // CBroadcaster::Listen
constexpr uintptr_t BROADCASTER_RECEIVE_LOCAL_EVENT = 0xF87AA0;  // CBroadcaster::ReceiveLocalEvent

/// Address: CrashExceptionFilter (0x1401cef00, 49 instructions) — verified in the disassembly.
/// The game's crash entry point. Registered as an unhandled-exception filter (no
/// static callers), and the ONLY path to HandleCrashDump -> WriteCrashSystemInfo,
/// which prints "=== System Info ===". If that banner appears in a server log, the
/// game came through here. Signature (from disassembly): three args, R8 holds a
/// pointer to an EXCEPTION_POINTERS-like struct; the function special-cases
/// *(DWORD*)(*R8) == 0xC00000FD (STACK_OVERFLOW) at 0x1401cef3a.
/// Prologue: 48 89 5C 24 08 (MOV [RSP+8],RBX) — MinHook-safe.
constexpr uintptr_t CRASH_EXCEPTION_FILTER = 0x1CEF00;
constexpr unsigned char CRASH_EXCEPTION_FILTER_PROLOGUE[5] = {0x48, 0x89, 0x5C, 0x24, 0x08};

/// Address: the game's console-ctrl-handler installer (fcn.1400dcbb0, 15 instructions) — verified in the disassembly.
/// Sole caller: CR15Game::InitRenderWindowFromEngineFlags (0x1404f5870). Stores RCX to a global, then
/// calls SetConsoleCtrlHandler(0x1400db960, TRUE). It runs AFTER our boot-time re-arm, so without a
/// second re-arm the game's handler sits in front of ours and a CTRL+C never reaches us (#102).
/// Prologue: 48 83 EC 28 48 85 C9 74 27 (SUB RSP,0x28; TEST RCX,RCX; JZ +0x27) — MinHook-safe.
constexpr uintptr_t GAME_CONSOLE_HANDLER_INSTALL = 0xDCBB0;
constexpr unsigned char GAME_CONSOLE_HANDLER_INSTALL_PROLOGUE[9] = {0x48, 0x83, 0xEC, 0x28, 0x48,
                                                                    0x85, 0xC9, 0x74, 0x27};

/// Address: BugSplat crash handler (0x1400dbbc0, 141 bytes)
/// Fatal error handler called from 5 sites in the game. Builds an error report,
/// calls ExitProcess(1), then executes int3. In server mode we hook this to log
/// the error and return — callers have fallthrough paths so execution continues.
/// Xrefs: 0x1400cd53f, 0x140110b60, 0x1401d3e31, 0x1401d4052, 0x1401d77af
constexpr uintptr_t BUGSPLAT_CRASH_HANDLER = 0x0DBBC0;

// ============================================================================
// Other Patches
// ============================================================================

/// -noovr requires -spectatorstream (cr15game.cpp:0x631 assert). patch/noovr_arglookup.cpp answers the game's
/// "spectatorstream" argument lookup as found at the -noovr call site only; these pins are what it validates first.
/// CMainArgs::FindArgIndexBySymbol(args, symbol) returns the value stored for a symbol in the argument table (zero-extended 32-bit), or -1 when the symbol is absent. Prologue: MOV R8,[RCX+0xa0].
constexpr uintptr_t CMAINARGS_FIND_ARG_INDEX_BY_SYMBOL = 0x1400D56A0;
constexpr unsigned char CMAINARGS_FIND_ARG_INDEX_BY_SYMBOL_PROLOGUE[12] = {0x4C, 0x8B, 0x81, 0xA0, 0x00, 0x00,
                                                                           0x00, 0x4D, 0x85, 0xC0, 0x74, 0x3C};
/// The -noovr call: CALL FindArgIndexBySymbol (5 bytes) at this VA, then CMP RAX,-1; JNE (the assert is skipped when
/// the lookup is not -1). The return address of that CALL is the waiver site (cmdline_waiver.h).
constexpr uintptr_t NOOVR_ARG_LOOKUP_CALL = 0x140116904;
constexpr unsigned char NOOVR_ARG_LOOKUP_CONSUMER[6] = {0x48, 0x83, 0xF8, 0xFF, 0x75, 0x35};

// ============================================================================
// Oculus Platform SDK Optimization (PatchBlockOculusSDK)
// ============================================================================

/// Import table entries for DLL loading functions
/// These are used to hook LoadLibraryW/LoadLibraryExW to block Oculus Platform SDK
/// Original analysis: OPTIMIZATION_FINAL_ADDRESS_MAP.md, Category 2
/// Expected savings: 50-80MB RAM, 8-12% CPU per server instance
/// Reference strings:
///   - "Disable OVR platform features" @ 0x1416d3418
///   - "Failed to initialize the Oculus VR Platform SDK" @ 0x14171dcf8
///   - "OVRPlatformInitFail" @ 0x14171dcd7
/// Import table locations:
constexpr uintptr_t IMPORT_LOADLIBRARYW = 0x1FFA742;    // LoadLibraryW import
constexpr uintptr_t IMPORT_LOADLIBRARYEXW = 0x1FFAFFA;  // LoadLibraryExW import

// ============================================================================
// Wwise Audio System Optimization (PatchDisableWwise)
// ============================================================================

/// Wwise audio system addresses for non-VOIP audio disabling
/// Original analysis: OPTIMIZATION_FINAL_ADDRESS_MAP.md, Category 3
/// Expected savings: 20-30MB RAM, 5-8% CPU per server instance
/// CRITICAL: VOIP components (CR15NetVoipBroadcasterCS @ 0x141208348,
///           CR15NetVoipReceiverCS @ 0x1412084a5) must remain functional
/// Reference strings:
///   - "Wwise Initialization Successful" @ various
///   - Wwise SDK version strings
/// Function locations:
constexpr uintptr_t WWISE_INIT = 0x209920;         // Wwise initialization
constexpr uintptr_t WWISE_RENDERAUDIO = 0xFA5610;  // Audio rendering loop

// ============================================================================
// Loading Tips (src/runtime/patch/loading_tips.cpp, server only)
// ============================================================================
// The `Enter` function of each loading-tip script node. Each is hooked to return at once on a server; the
// evidence for the identities is in loading_tips.cpp.

/// Address: CR15PickLoadingTipNode::Enter (0x140bd9670)
constexpr uintptr_t LOADING_TIP_PICK_ENTER = 0xBD9670;

/// Address: CR15SelectLoadingTipByIndexNode::Enter (0x140be6d10)
constexpr uintptr_t LOADING_TIP_SELECT_BY_INDEX_ENTER = 0xBE6D10;

/// Address: CR15SelectLoadingTipNode::Enter (0x140be7c90)
constexpr uintptr_t LOADING_TIP_SELECT_ENTER = 0xBE7C90;

// ============================================================================
// Frame Pacing / Timing (CPrecisionSleep::BusyWait)
// ============================================================================

/// Address: CPrecisionSleep::BusyWait (0x1401ce4c0, 112 bytes)
/// Tight QPC + Sleep(0) loop for sub-ms frame timing precision.
///
/// NOT SwitchToThread: the disassembly shows the call at 0x1401CE510 as Sleep, and
/// SwitchToThread's IAT slot (0x1416C37F0) has exactly two xrefs in the binary,
/// both CRT/ConcRT and neither in this function.
///
/// The measured effect stands regardless of the primitive: RET-patching this
/// function is what lets a server run under Wine without pinning a core. The
/// ~35% figure was measured, not derived from any property of SwitchToThread.
/// Patch the first byte to RET (0xC3) — function returns immediately.
/// The WaitableTimer phase in the caller still handles the bulk of the sleep;
/// we only lose the final ~250μs of busy-wait precision per frame.
constexpr uintptr_t PRECISION_SLEEP_BUSYWAIT = 0x1CE4C0;
constexpr size_t PRECISION_SLEEP_BUSYWAIT_SIZE = 1;

// ============================================================================
// Game Structure Offsets
// ============================================================================

/// Engine flags word at pGame+0x1D4 (468). Named "audio flags" until N99 —
/// audio is ONE BIT of it. The game's own arg handler (fcn.140503ab0, reached
/// from PreprocessCommandLine @0x140116732) is the only writer of the two masks
/// below, and applies each only when its literal token is on the command line.
///
/// Constructor default is 0x137 (CncaGame::CncaGame @0x1404E04C0 writes
/// `movl $0x137,0x1d4(%rsi)` at 0x1404E0CAD).
constexpr uintptr_t GAME_ENGINE_FLAGS_OFFSET = 0x1D4;

/// `-noaudio`. Verified byte-for-byte in the shipped echovr.exe at 0x140503C15:
///   83 a3 d4 01 00 00 fd   =  and dword ptr [rbx+0x1D4], 0xFFFFFFFD
constexpr uint32_t ENGINE_FLAGS_NOAUDIO_MASK = 0xFFFFFFFDu;

/// `-headless`. Verified byte-for-byte in the shipped echovr.exe at 0x140504566:
///   81 a3 d4 01 00 00 fe fe fe ff   =  and dword ptr [rbx+0x1D4], 0xFFFEFEFE
/// This instruction is UNIQUE in the whole binary — nothing else applies this
/// mask — and it is gated on the literal "-headless" token (string at
/// 0x14171F760) being present in CMainArgs.
///
/// ~0xFFFEFEFE = 0x00010101, so it clears bits 0, 8 and 16. Bit 0 is the one
/// that matters: fcn.1404F5870 reads it (`mov ebp,[rsi+0x1D4]; not ebp;
/// and ebp,1`) and propagates it to pGame[0x105] bit 0x100000 via BTS/BTR,
/// then takes the window-creation branch when it is SET.
constexpr uint32_t ENGINE_FLAGS_HEADLESS_MASK = 0xFFFEFEFEu;

/// Bit 0 of the engine flags word — the render/window master bit. CLEAR means
/// headless.
constexpr uint32_t ENGINE_FLAGS_RENDER_BIT = 0x1u;

/// Offset within game instance structure for fixed timestep flag
constexpr uintptr_t GAME_TIMESTEP_FLAGS_OFFSET = 2088;

/// Offset within game instance structure for windowed mode flag
constexpr uintptr_t GAME_WINDOWED_FLAGS_OFFSET = 31456;

/// Offset within game instance structure for local config JSON
constexpr uintptr_t GAME_LOCAL_CONFIG_OFFSET = 0x63240;

// ============================================================================
// Net game and game object layout (server bring-up, lifecycle/server_bringup.h)
// ============================================================================

/// Offset within the game context (the runtime's g_pGame: the argument of PreprocessCommandLine) of the
/// net game pointer: GetNetGameFromContext (echovr.exe 0x140113a90) is `mov rax,[rcx+0x8518]; ret`. A
/// game function that takes "the net game" (NetGameScheduleReturnToLobby, NetGameSwitchState) is given
/// that pointer, never the context itself.
constexpr uintptr_t CONTEXT_NETGAME_OFFSET = 0x8518;

/// Offset within the net game of its state (an EchoVR::NetGameState, 32 bits): its first field.
constexpr uintptr_t NETGAME_STATE_OFFSET = 0;

/// Offset within the net game of the game object: its second field.
constexpr uintptr_t NETGAME_GAME_OFFSET = 8;

/// Offset within the net game of the client lobby pointer (CR15NetClientLobby *), which the owner-JSON calls go through:
/// CR15NetGame::LoadMap (echovr.exe 0x14017a050) reads `MOV RCX,[RBX+0x40]`, then `ADD RCX,0x18` before CALL 0x14060d3d0;
/// the same read is at 0x140181D86 (`MOV RCX,[RCX+0x40]` in 0x140181D80, followed by a virtual call). Also used by veilnet.cpp
/// NetLobby (`*(netgame + 0x40)`) and by the session key of the alias hook, so a new client lobby means a new session.
constexpr uintptr_t NETGAME_CLIENT_LOBBY_OFFSET = 0x40;

/// Offset within the client lobby of the CNSLobby the owner-JSON calls take (the same LoadMap: `ADD RCX,0x18`).
constexpr uintptr_t CLIENT_LOBBY_LOBBY_OFFSET = 0x18;

/// Offset within the game object of the game thread's call queue, what QueueGameThreadCall takes as
/// its first argument (NetGameScheduleReturnToLobby queues its callback on the same one).
constexpr uintptr_t GAME_CALL_QUEUE_OFFSET = 8;

/// Offset within the game object of a count of entries in the array at +0x1EE0 (the array CActorSpace::FindActor walks by
/// id; what the entries are is not established). The game's queued
/// return-to-lobby callback (echovr.exe 0x1401a4ad0) tests it first: while it is non-zero the callback only sets a pending
/// flag (bit 42 of the lobby flags) and returns, and CR15NetGame::Update (0x1401bbdb0) asks again when it is 0.
constexpr uintptr_t GAME_DEFER_COUNT_OFFSET = 0x1F10;

// ============================================================================
// Arena Rules Override (CJson_GetFloat hook)
// ============================================================================

/// Address: CJson_GetFloat (0x1405fca60, 22 bytes)
/// Thunk that calls CJson::Real and casts to float.
/// Disassembly snapshot (2025-01): 45 direct callers, 623 callers via inspector ReadFloat.
/// Keep-current: callers of 0x1405fca60 in echovr.exe (disassembly)
/// Hooked to override arena rule config values (celebration time, round time).
constexpr uintptr_t CJSON_GET_FLOAT = 0x5FCA60;

// ============================================================================
// XPID Provider String Patches (PSN- → DSC-)
// ============================================================================

/// Platform prefix string table entries for PSN (provider 2 in both the game and Nakama numbering).
/// Patched to "DSC" / "DSC-" so the game paths that read these strings directly (not through the
/// GetProviderPrefix detour, which returns OVR-ORG) format/parse Discord-based XPIDs.
/// All three are in .rdata — PatchBytes lifts the page protection for them.
///
/// Source: a string search and a memory read on echovr.exe
/// Region 0x1416D0ED0: "OlPrEfIx" struct array — short platform names
/// Region 0x1416D0F5C: Dash-suffixed prefix table (SNSUserID StartsWith targets)
/// Region 0x1416D7130: Compact name table feeding "%s-%llu" format string
///
/// Slot capacity.  A replacement prefix must fit the smallest slot among every
/// site it rewrites (slot = distance to the next string; capacity = slot - 1 for
/// the NUL).  Measured from the shipped echovr.exe (35,397,120 bytes; RVA = file
/// offset + 0x1A00):
///   dash block    0x16D0F5C-0x16D0FA4  STM- 7, PSN- 7, XBX- 11, OVR-ORG- 11,
///                                      OVR- 7, DMO- 7, BOT- 7, ???- 11
///   compact block 0x16D7130-0x16D7158  BOT 3, STM 3, PSN 3, XBX 3, OVR-ORG 7,
///                                      OVR 3, DMO 3, ??? 7
///   the five patch sites below: SHORT_NAME 7, DASH_PREFIX 7, COMPACT_NAME 3,
///   FALLBACK_PREFIX 11, COMPACT_FALLBACK_NAME 7
/// PSN's ceiling is 3 characters, bound by the compact name at 0x16D7138; OVR-ORG's
/// is 7.  "DSC-NOVR" (8) fits neither slot, "DSC-NVR" (7) fits OVR-ORG's.  The
/// *_SIZE constants below are the byte counts validated and written at each site
/// (each replacement is static_asserted against them in xpid_patch.cpp), not slot
/// capacity.  The dash sites write "PSN-"-style strings with no NUL, so extending
/// a dash prefix means updating the constant, the bytes and the terminator.
/// The slack between strings is zero fill.  Writing into it is safe only if
/// nothing references an interior address; that is inferred from the layout, not
/// proven by exhaustive xref analysis.  The strings are referenced by direct
/// address, not through a pointer table, so patching in place reaches every call
/// site and relocating a string to gain room is not a small change.
/// The identity format string is "%s-%llu" at 0x1416D7158: the id half has to stay
/// a uint64, which rules out UUIDs without patching the formatter.  A native
/// "BOT-" provider already exists (RVA 0x16D0F94 dash, 0x16D7130 compact) and the
/// game carries "generating bot account id" at RVA 0x16D7160, so a bot or
/// spectator identity namespace need not be invented; it matches the
/// BOT-<snowflake> device-id convention on the Nakama side and bears on the
/// player-plus-own-spectator identity collision.  The `???` fallback (not "UNK")
/// is what the game renders for an unmapped provider.
/// Binary identity: echovr.exe goldmaster 631547, sha256
/// b6d08277e5846900c81004b64b298df6acba834b69700a640b758bda94a52043.

/// VA 0x1416D0EE0: "PSN\0" (4 bytes) — short platform name in OlPrEfIx struct
constexpr uintptr_t XPID_PLATFORM_SHORT_NAME = 0x16D0EE0;
constexpr size_t XPID_PLATFORM_SHORT_NAME_SIZE = 4;

/// VA 0x1416D0F64: "PSN-" (4 bytes) — dash-prefixed string for CSysString::StartsWith
constexpr uintptr_t XPID_PLATFORM_DASH_PREFIX = 0x16D0F64;
constexpr size_t XPID_PLATFORM_DASH_PREFIX_SIZE = 4;

/// VA 0x1416D7138: "PSN\0" (4 bytes) — compact name feeding "%s-%llu" sprintf
constexpr uintptr_t XPID_PLATFORM_COMPACT_NAME = 0x16D7138;
constexpr size_t XPID_PLATFORM_COMPACT_NAME_SIZE = 4;

/// VA 0x1416D7150: "???\0" (4 bytes) — compact-name table fallback.
/// When no known provider matches (login_state=0 during early init), the
/// compact-name lookup falls through to this entry, producing "[NSUSER] Creating user ???-1".
/// Patched to "DSC\0" so the compact-name fallback matches the DSC provider.
constexpr uintptr_t XPID_PLATFORM_COMPACT_FALLBACK_NAME = 0x16D7150;
constexpr size_t XPID_PLATFORM_COMPACT_FALLBACK_NAME_SIZE = 4;

/// VA 0x1416D0F9C: "???-" (4 bytes) — catch-all fallback for unrecognized provider_code.
/// When CNSUser state isn't set yet during early init (login_state=0), the game's
/// platform-name lookup hits this fallback and formats "[NSUSER] Creating user ???-1".
/// Patched to "DSC-" so the early-init fallback matches the EULA-cache directory prefix

/// CNSUser::GetProviderPrefix (fcn.14060d640) — one of two xpid choke-points.
/// Reads user+0x90 & 0xf, returns a pointer to the corresponding string-table
/// entry via a switch.  The disassembly lists 17 distinct callers (31 call edges),
/// including CNSIUsers::CreateUser, SaveLocalData, the three Send() functions
/// (0x14060e380, 0x140613900, 0x140618480) and Inspect<CBindingsOffsetOfInspector
/// <float>>.  Detour this to return the OVR-ORG entry (or the DMO entry, for the
/// nibble 7 a No VR login sets) and the xpids built through it (CreateUser log,
/// profile save, LobbyFindSession, LobbyPlayerSessions) use the same prefix
/// without any string-table patching.
constexpr uintptr_t GET_PROVIDER_PREFIX = 0x60D640;

/// The other xpid choke-point, not hooked: echovr.exe VA 0x1401ba630 (disassembly name
/// GetUserIDString).  22 distinct callers (40 call edges), entirely separate from
/// GetProviderPrefix's: AddBotUser, AddPlayerUser, AddRemoteUser,
/// SendProfileUpdate, RoundOverCB, LogSocialAnalytic, ProcessPostMatchBattlePassXp,
/// FindSocial and more.  It runs its own switch(*param & 0xf) over the same
/// static string addresses and formats "%s-%llu" itself, so it never calls
/// GetProviderPrefix and the detour above does not reach it.  The argument
/// AddPlayerUser formats through it ("Adding player user to slot %llu") is a
/// local player slot index, not an account id.
constexpr uintptr_t GET_USER_ID_STRING = 0x1BA630;

/// RVA of the OVR-ORG compact-name string-table entry (case 4 in the game's
/// internal provider switch).  "OVR-ORG" at VA 0x1416D7140.  Game numbering:
/// 1=STM 2=PSN 3=XBX 4=OVR-ORG 5=OVR 6=BOT 7=DMO.  Nakama's PlatformCode enum
/// uses the same values (its const block starts with XPlatformIdSize, which
/// consumes iota 0, so STM is 1 there too).
constexpr uintptr_t PROVIDER_STRING_OVR_ORG = 0x16D7140;

/// RVA of the DMO compact-name string-table entry (case 7 of the same switch): the jump-table entry
/// for nibble 7 (0x14060d691) is `lea rax,[rip+0x10c9ab4]`, which lands on "DMO" at VA 0x1416D714C.
constexpr uintptr_t PROVIDER_STRING_DMO = 0x16D714C;
/// (N14: EULA acceptance cached per-platform-prefix, so a ???- prefix breaks cache lookup).
constexpr uintptr_t XPID_PLATFORM_FALLBACK_PREFIX = 0x16D0F9C;
constexpr size_t XPID_PLATFORM_FALLBACK_PREFIX_SIZE = 4;

// ============================================================================
// Net service provider loader (patch/provider_name_redirect.cpp)
// ============================================================================

/// CNSProvider::LoadByName (FUN_140606690, 565 bytes): loads the platform module named by its second argument
/// into a provider slot. CR15Game::CreateNetServiceProviders (0x140109810) calls it three times, with "pnsovr",
/// "pnsdemo" and "pnsrad". The runtime's hook hands the original "pnsrad" for the first two. Win64, four pointer
/// arguments, returns 0 on success. Prologue (24 bytes, none position dependent): mov [rsp+10h],rbx;
/// mov [rsp+18h],rbp; mov [rsp+20h],rsi; push r14; sub rsp,430h.
constexpr uintptr_t CNSPROVIDER_LOAD_BY_NAME = 0x606690;
constexpr unsigned char CNSPROVIDER_LOAD_BY_NAME_PROLOGUE[24] = {
    0x48, 0x89, 0x5C, 0x24, 0x10, 0x48, 0x89, 0x6C, 0x24, 0x18, 0x48, 0x89,
    0x74, 0x24, 0x20, 0x41, 0x56, 0x48, 0x81, 0xEC, 0x30, 0x04, 0x00, 0x00};

// ============================================================================
// Global Data Addresses
// ============================================================================

/// The clock global: a pointer to the CClock the game runs on, at echovr.exe 0x1420a00e8.
/// Its step is the 64-bit field at +0x90 (microseconds) and its mode word is at +0x50 (bits 0x8 fixed,
/// 0x10 paced). CClock::CClock stores the default 33333 at 0x1400cd964; SetUseFixedTimeStep (0x1405114d0)
/// stores 33333 again at 0x140511506 when called with 1. TWO writers of the global exist:
/// NRadPhysics::InitGlobals (0x141549074) and CR15Game::InitRenderWindowFromEngineFlags (0x1404f5aef,
/// which replaces it with a new CClock when 0x1400cd8f0 returns one, then calls SetUseFixedTimeStep(1) at
/// 0x1404f5b2b when [pGame+0x828] has 0x2000000). Whether the step ApplyServerTimestep writes survives
/// the later one is what the read-back line answers, at ONE moment (per-frame tick 125, about 1.2 s in):
/// it says the step was live then, not that it stays live.
constexpr uintptr_t FIXED_TIMESTEP_PTR = 0x020A00E8;
constexpr uintptr_t FIXED_TIMESTEP_OFFSET = 0x90;

// ============================================================================
// Wave 0 Instrumentation Addresses
// ============================================================================

/// Address: GetTimeMicroseconds (0x1400d00c0, 68 bytes)
/// QPC-to-microseconds conversion.
/// Disassembly snapshot (2025-01): 12 callers (physics, network, rendering).
/// Keep-current: callers of 0x1400d00c0 in echovr.exe (disassembly)
/// Signature: uint64_t __fastcall() — no parameters, returns microseconds since boot.
constexpr uintptr_t GET_TIME_MICROSECONDS = 0xD00C0;

/// Address: CTimer_GetMilliSeconds (0x1400d0110, 95 bytes)
/// QPC-to-milliseconds conversion.
/// Disassembly snapshot (2025-01): 11 callers including CleanupPeers.
/// Keep-current: callers of 0x1400d0110 in echovr.exe (disassembly)
/// Signature: uint64_t __fastcall() — no parameters, returns milliseconds since boot.
constexpr uintptr_t GET_TIME_MILLISECONDS = 0xD0110;

/// Address: EndMultiplayer (0x140162450, 1196 bytes)
/// Session teardown. Dereferences *(*(arg1+0x2DA0)) without null check.
/// Signature: void __fastcall(int64_t game_object, int64_t arg2)
constexpr uintptr_t END_MULTIPLAYER = 0x162450;

// GetTimeMicroseconds global data addresses (offsets from ImageBase)
// Used by the overflow-safe replacement hook to replicate the original's
// paused/fixed time check without calling the buggy original function.

/// Global flag: non-zero means time is paused/fixed, use cached value
constexpr uintptr_t GET_TIME_OVERRIDE_FLAG = 0x2099038;

/// Cached microsecond value returned when override flag is set
constexpr uintptr_t GET_TIME_OVERRIDE_VALUE = 0x209CB00;

// ============================================================================
// #954 frame-time probe (runtime/frame/frame_stats.h)
// ============================================================================

/// Address: the instruction after CncaGame::RunMainLoop's call to GetTimeMicroseconds (0x14050bd4c).
/// RunMainLoop (0x14050bd00) loops back to its CALL at 0x14050bd47 (JZ 0x14050bd47 at 0x14050bf62), so a
/// GetTimeMicroseconds call whose return address is this one is one iteration of the game's main loop.
/// Not a function: a return address, compared with __builtin_return_address(0) in the GetTimeMicroseconds
/// hook. The bytes before it (E8 74 43 BC FF) are checked at boot (frame_stats.h, LoopHeadCallMatches).
/// Disassembly of echovr.exe at 0x14050bd00.
constexpr uintptr_t FRAME_LOOP_HEAD_RETURN = 0x50BD4C;

/// Address: the game's ovr_GetPerfStats wrapper (0x1413662e0, 21 bytes), the only route to the compositor's
/// per-frame stats. MOV RAX,[0x1420eb788]; TEST RAX,RAX; JNZ +6; MOV EAX,0xfffffc14; RET; JMP RAX.
/// The global holds the LibOVR export (or null: the wrapper then returns 0xfffffc14, -1004).
/// One caller (0x14072b0a7, in the function at 0x14072af60). Signature: int32_t __fastcall(ovrSession session,
/// ovrPerfStats* out); a result below 0 is a failure (OVR_SUCCESS(r) is r >= 0).
/// Keep-current: callers of 0x1413662e0 in echovr.exe (disassembly)
constexpr uintptr_t OVR_GET_PERF_STATS = 0x13662E0;

// ============================================================================
// Server Bots (nevr_server_bots, #1423)
// ============================================================================

/// RequestAddBot (0x1401A0D70): the add-bot request R15NetSpawnBotNode (0x140DE4CC0) makes, called with the net
/// game and a 0xD8-byte request. The sites the driver checks before its first call are in runtime/patch/server_bots.h.
constexpr uintptr_t REQUEST_ADD_BOT = 0x1A0D70;
/// FindPool (0x140502D80): the pool that holds a body, as the game's bot body allocation (0x1404E61E0) finds it.
constexpr uintptr_t FIND_POOL = 0x502D80;
/// The 12 bytes the spawn-bot node copies to the request's +0x20 (.data 0x14201D338 and 0x14201D340): no position.
constexpr uintptr_t NO_SPAWN_POSITION = 0x201D338;
// Server Team Size (nevr_server_team_size, #1422)
// ============================================================================

/// Two checked-patch sites inside ServerAssignTeam (0x1401AB730; `.pdata` chained to 0x1401ABE4B; named by its own
/// "[NETGAME] \tServerAssignTeam:" lines). The bytes and the rule are in runtime/patch/server_team_size.h.
/// The team cap: `mov eax, 5; shr rsi, 1; cmp rsi, 5` (VA 0x1401AB8C2), min(Lobby::maxEntrants / 2, 5).
constexpr uintptr_t SERVER_ASSIGN_TEAM_CAP = 0x1AB8C2;
constexpr size_t SERVER_ASSIGN_TEAM_CAP_SIZE = 12;
/// The team slot: the team's count into the member's 5-bit slot field, and the two copies of the word after it
/// (VA 0x1401ABC8A to 0x1401ABCA3).
constexpr uintptr_t SERVER_ASSIGN_TEAM_SLOT = 0x1ABC8A;
constexpr size_t SERVER_ASSIGN_TEAM_SLOT_SIZE = 26;

// ============================================================================
// Future Wave 1 Hook Targets (validated, not yet hooked)
// ============================================================================

/// Address: CleanupPeers (0x140F76500, 1939 bytes)
/// Disassembly snapshot (2025-01): 1 caller.
/// Keep-current: callers of 0x140F76500 in echovr.exe (disassembly)
/// Network peer timeout check. BUG #2: unsigned subtraction of overflowed
/// timestamp wraps to massive value, disconnecting all peers.
/// Fixed by GetTimeMilliseconds overflow-safe replacement (N22).
constexpr uintptr_t CLEANUP_PEERS = 0xF76500;

/// Address: CBroadcaster::DestroyPeer (0x140F7BC60, 383 bytes; the disassembly's CBroadcaster::DestroyPeer). Signature
/// (this, peer index, reason text): the reason is the game's own string, "communication timeout" on CleanupPeers'
/// removal branch (the only caller, CBroadcaster::CleanupPeers 0x140F76500). The peer timeout log hooks it on a server
/// (runtime/patch/peer_timeout_log.h). Prologue: 48 89 5C 24 18 48 89 74 24 20 57 48 83 EC 50 4D 8B D8.
constexpr uintptr_t DESTROY_PEER = 0xF7BC60;

/// Address: CBroadcaster::Send (0x140F89AF0). The client's sends to its host pass through it; the peer timeout log
/// records each send's time on a client (runtime/patch/peer_timeout_log.h). Prologue: 48 8B C4 48 89 58 08 4C 89
/// 48 20 44 89 40 18 55.
constexpr uintptr_t BROADCASTER_SEND = 0xF89AF0;

/// Address: CSpinWait::WaitForValue (0x141500ED8, 115 bytes)
/// Disassembly snapshot (2025-01): 3 callers.
/// Keep-current: callers of 0x141500ED8 in echovr.exe (disassembly)
/// BUG #14: Inverted backoff — starts Sleep(1), degrades to Sleep(0).
/// Maximum CPU consumption at peak contention.
constexpr uintptr_t SPINWAIT_WAIT_FOR_VALUE = 0x1500ED8;

/// Global spin iteration limit read by CSpinWait::WaitForValue
constexpr uintptr_t SPINWAIT_SPIN_LIMIT = 0x2034500;

// ============================================================================
// Level-load state the join hold reads (docs/reference/join-hold.md). With network.join_hold_ms above 0 on a server,
// server/join_hold.cpp hooks CNCAGAMESPACE_LOAD_LEVEL and CR15NETGAME_ENABLE_GAME_SPACES; CGAMELEVELRESOURCE_ENABLE is
// validated, not hooked. With the key at 0 (the default) the join hold hooks none. CNCAGAMESPACE_LOAD_LEVEL is hooked
// on every PC run whose prologue matches: by hook/load_timing.cpp (the level_load record) whenever the join hold does not hold it, and by the
// join hold's detour, which times the load too, when it does. One detour at a time owns the address.

// validated, not hooked by the join hold. The config-alias hook (runtime/content/config_alias_hook.cpp) hooks it only
// when a mounted map stages an alias. With the join hold's key at 0 (the default) the join hold hooks none.

// server/join_hold.cpp hooks CNCAGAMESPACE_LOAD_LEVEL and CR15NETGAME_ENABLE_GAME_SPACES. The config-alias hook
// (runtime/content/config_alias_hook.cpp) hooks CGAMELEVELRESOURCE_ENABLE only when a mounted map stages an alias.
// With the join hold's key at 0 (the default) the join hold hooks none of them.
// ============================================================================

/// Address: CncaGameSpace::LoadLevel (0x1404FE050, 2322 bytes). The name is ReVault's record for this function (source:
/// imported); the reconstruction row for it is marked stale in ReVault. The binary has no symbol for it.
/// Logs "[LEVELLOAD] Loading level '%s'" (string 0x1417207A0, code reference 0x1404FE0F4) and
/// "[LEVELLOAD] Finished loading level '%s' in %llu ms" (string 0x1417207F8, code reference 0x1404FE8E6), both inside it.
/// Called by the game-space init fiber step at 0x14050B390.
constexpr uintptr_t CNCAGAMESPACE_LOAD_LEVEL = 0x4FE050;

/// Address: NRadEngine::CGameLevelResource::Enable (0x1404ED4B0, 1422 bytes). The name is a reconstruction row at
/// confidence M ("[Quest: confirmed]"); the binary has no symbol for it.
/// Logs "[LEVELLOAD] Enabling level '%s'" (string 0x141720928, code reference 0x1404ED4FD).
/// Its only recorded caller is EnableGameSpace (0x1404EF130).
constexpr uintptr_t CGAMELEVELRESOURCE_ENABLE = 0x4ED4B0;

/// Address: CR15NetGame::EnableGameSpaces (0x140161940, 947 bytes). The binary has no symbol for it: the name is the
/// Quest symbol of the function that matches it structurally (an inference; docs/reference/join-hold.md).
/// The function logs no line of its own. It writes the lobby owner flag "user[%llu]|spawned" (string
/// 0x1416DB338, code reference 0x140161C16 inside it). Its only code reference is the queue thunk 0x14013C660 (a jump
/// to this address), which CR15NetGame::SetGameState pushes when the NetGame enters state 9 ("in game").
/// Its return is the level-set-complete marker the join hold uses (a chosen point; docs/reference/join-hold.md).
/// EnableGameSpace (0x1404EF130) calls Enable only for the entry of the sorted array at Game+0x1F90 whose key matches
/// the gamespace's value at +0x58.
constexpr uintptr_t CR15NETGAME_ENABLE_GAME_SPACES = 0x161940;

/// Address: CNSLobby::JoinRequestCBHost (0x14060A920, 1781 bytes), the host's handler of SNSLobbyJoinRequestv4: `void (CNSLobby*,
/// request)`, the request being {peer, entrants pointer, entrant count} with 0x28-byte entrants. ReVault's name (source: imported,
/// confidence H comments). With the entrant table not yet built by CNSLobby::StartSessionCBHost (0x140616AE0) it rejects the join
/// with reason 5. server/early_join_hold.cpp detours it on a dedicated server (#2965; docs/reference/join-hold.md "Early join hold").
constexpr uintptr_t CNSLOBBY_JOIN_REQUEST_CB_HOST = 0x60A920;

/// Address: RemovePeer (0x140610C50, 276 bytes), `void (CNSLobby*, SPeer peer, u8 reason)` (ReVault raw decompilation; its callers are
/// CNSLobby::LostConnectionCBHost 0x140607A70, CNSLobby::EndSession 0x140607E00, RemoveEntrant and CNSLobby::Update 0x140617890, which
/// calls it at 0x140617983). It erases the peer's pending-connection record, removes its entrants and disconnects it. server/
/// early_join_hold.cpp detours it to drop a join held for a peer the game removed (#2965).
constexpr uintptr_t CNSLOBBY_REMOVE_PEER = 0x610C50;

// ============================================================================
// ConfigAlias (docs/adr/0048 decision 5; runtime/content/config_alias_hook.cpp). Every RVA and offset below was read
// from echovr.exe (sha256 b6d08277e5846900c81004b64b298df6acba834b69700a640b758bda94a52043, image base 0x140000000)
// through ReVault (project echovr, binary echovr.exe), and each function's first bytes are checked at install.
// ============================================================================

/// Address: the balance-config lookup, `void* (u64 key)` (0x140D0B170, 100 bytes). ReVault names it ResolveConfigHash
/// (reconstruction, confidence H): a binary search of 24-byte {key, value} entries whose count is at +0x30 of the table
/// g_config_table points to, falling back to ResolveConfigHashAlt (0x1404B4340) on a miss. The first 16 bytes are the
/// pinned prologue. mp_arena_rules is read through it. ReVault's measured call graph lists 18 distinct callers.
constexpr uintptr_t CONFIG_BALANCE_LOOKUP = 0xD0B170;

/// Offsets within the game object (the net game's +NETGAME_GAME_OFFSET) of its two sorted level tables. Each is a
/// data pointer to 16-byte {level symbol, level resource} entries; its count is 0x30 further on (a CTable).
/// - GAME_SPACE_TABLE (+0x1F90, count +0x1FC0): loaded levels that are not enabled. EnableGameSpace (0x1404EF130) finds
///   the level there, calls Enable on its resource and moves the entry to the enabled table (the insert at 0x1404FA170).
/// - GAME_ENABLED_SPACE_TABLE (+0x1F50, count +0x1F80): the enabled levels.
/// Read from echovr.exe in EnableGameSpace (0x1404EF130: `param_1+0x3f2` data and `param_1[0x3f8]` count, `param_1+0x3ea`
/// for the insert) and from the insert helper 0x1404FA170, whose count is `param_1[6]` on the table at `param_1`. The
/// capacity word is one word before the count (CTable::GrowBy 0x1400D6C50 reads it at +0x28); core/game_space_table.h.
constexpr uintptr_t GAME_SPACE_TABLE_OFFSET = 0x1F90;
constexpr uintptr_t GAME_SPACE_TABLE_COUNT_OFFSET = 0x1FC0;
constexpr uintptr_t GAME_ENABLED_SPACE_TABLE_OFFSET = 0x1F50;
constexpr uintptr_t GAME_ENABLED_SPACE_TABLE_COUNT_OFFSET = 0x1F80;

/// Address: NRadEngine::CGameLevelResource::Disable (0x1404EC900, 1069 bytes; ReVault name: none, the decompilation is
/// raw). `int32 (resource*)`, 0 on success. Returns 0 at once when the flags at +0xC40 already read disabled (the sign
/// bit of the dword's low byte), else sets bit 0x80 and tears the level down. Its pinned prologue is 16 bytes long.
constexpr uintptr_t CGAMELEVELRESOURCE_DISABLE = 0x4EC900;

/// Offsets within a level resource: its level symbol (Enable and Disable name it from +0x58, and EnableGameSpace keys
/// its entries on it) and its state flags dword, whose bit 0x80 reads "disabled".
/// Read from Disable (0x1404EC900): `if ((char)*(uint32*)(this+0xC40) < 0) return 0;` then `|= 0x80`, and the name
/// it logs comes from `CResourceID_GetName(this+0x58)`.
constexpr uintptr_t LEVEL_RESOURCE_LEVEL_OFFSET = 0x58;
constexpr uintptr_t LEVEL_RESOURCE_FLAGS_OFFSET = 0xC40;
constexpr uint32_t LEVEL_RESOURCE_DISABLED_FLAG = 0x80;

/// Address: CR15NetGame's balance-settings update (0x1401B2A90, 906 bytes; ReVault: SettingsUpdateCB, reconstruction
/// confidence H). `int64 (CR15NetGame*)`. Its raw decompilation reads "mp_arena_rules" through the lookup (the
/// CSymbol64 of that name, then HasConfigEntry), and its tuning block writes the zone point values to 0x142023CE8,
/// 0x142023CF0 and 0x142023CF8 (ReVault's g_data_142023ce8, cf0 and cf8). Its callers are SetGameState (0x1401B8650)
/// and the lobby member change (0x14018C720, through fcn.14018c720).
constexpr uintptr_t NETGAME_BALANCE_SETTINGS_UPDATE = 0x1B2A90;
// CNSLobby owner-JSON symbol setter and getter (ADR 0048 decision 9: the session map pin). RVAs; the image base is 0x140000000.
// The setter's name is not confirmed: the disassembly (revault fcn.140615e60) names it only by its address, and its body is
// a setter of the owner JSON at this+0x310 (CJson::Set, then the CSymbol64 placeholder). The getter is CNSLobby::OwnerJson_GetSymbol
// (revault: VA 0x14060D3D0, which wraps CJson::GetSymbol(this+0x310, key, default)). Both prologues are checked before any call (Rule 6).
constexpr uintptr_t CNSLOBBY_OWNER_SYMBOL_SET = 0x615E60;
constexpr unsigned char CNSLOBBY_OWNER_SYMBOL_SET_PROLOGUE[31] = {0x48, 0x89, 0x5c, 0x24, 0x10, 0x48, 0x89, 0x6c,
                                                                  0x24, 0x18, 0x48, 0x89, 0x74, 0x24, 0x20, 0x57,
                                                                  0x48, 0x83, 0xec, 0x30, 0x48, 0x8b, 0xe9, 0x49,
                                                                  0x8b, 0xd8, 0x48, 0x81, 0xc1, 0x10, 0x03};
constexpr uintptr_t CNSLOBBY_OWNER_SYMBOL_GET = 0x60D3D0;
constexpr unsigned char CNSLOBBY_OWNER_SYMBOL_GET_PROLOGUE[13] = {0x40, 0x53, 0x48, 0x83, 0xec, 0x30, 0x48,
                                                                  0x81, 0xc1, 0x10, 0x03, 0x00, 0x00};

// ============================================================================
// The client's join hold (core/map_session_pin.h HoldLoadBegin, runtime/content/map_session_pin_game.cpp).
// ============================================================================

/// Address: CR15NetGame::LoadMap (0x14017A050, 288 bytes; ReVault reconstruction, confidence H). `this` in RCX, nothing else. It
/// reads the lobby's owner JSON "level" (string 0x1416D8344), submits the level load and switches the net game to state 7
/// ("loading level"). Three callers: LobbyJoinAcceptedCB (0x14017CBE9: called straight when the account owns the lobby or its
/// "ingame" flag is set, else the net game parks in state 6), FUN_14017D8A0 (0x14017DB69) and Update (0x1401BC76B: each frame in
/// state 6 once "ingame" is set). A join, not a frame: the detour only decides on the first call of a join.
constexpr uintptr_t CR15NETGAME_LOAD_MAP = 0x17A050;
constexpr unsigned char CR15NETGAME_LOAD_MAP_PROLOGUE[8] = {0x40, 0x53, 0x48, 0x83, 0xec, 0x70, 0x48, 0x8b};

}  // namespace nevr_patch_addresses
