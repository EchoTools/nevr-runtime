<!-- moved from ADR 0026, lines 80-99 (Q3): slot table: every libr15 call into the provider, handle, caller, result -->
## 2. Every call libr15 makes into the provider, and what it needs back

75 `CNSProvider` methods are defined in libr15 and 31 are called; every call goes through a libr15 JUMP_SLOT, and no
other library in the APK imports one. `CNSProvider::<Method>(handle)` is `CSysModule::FindMethod(handle, "<Method>")`
and a call; a method the module does not export logs "Method '%s' is unimplemented" and returns 0.

| Method | libr15 slot | Handle | Called from | pnsovr today | After (libpnsrad + our answer) |
| --- | --- | --- | --- | --- | --- |
| `Create`, `InitGlobals`, `ShutGlobals`, `Destroy`, `Update` | 0x36f01a8, 0x36f4320, 0x36cc3e0, 0x37012d8, 0x36c3350 | all | `CR15Game::Initialize`, `ShutdownEngine`, `Update`, `UpdateBroadcaster` | the SDK pump and `HardExit` in `Update` | libpnsrad's; its `Update` is a bare `ret` |
| `TcpBroadcaster`, `ConnectLogin`, `LoginConnected`, `DisconnectLogin` | 0x36e1e70, 0x36eda58, 0x36e6b40, 0x36e2130 | none (libr15's own) | `CR15NetGame` ctor, `BeginLogIn`, dtor | not involved | unchanged: libr15 opens the login connection itself |
| `Users` | 0x36efd08 | platform | `CR15NetGame::Initialize` (null-checked) | `CNSOVRUsers` | libpnsrad's `CNSRADUsers`; the login is answered at `CNSUser::LogIn` (section 3) |
| `Social` | 0x36ef528 | platform | `CR15NetGame::Initialize` (null-checked) | `CNSOVRSocial` | our facade (exists, ADR 0003 "The facade"); libpnsrad exports no `Social` |
| `IAP` | 0x36fae50 | platform | `CR15NetGame::Initialize` (null-checked) | pnsovr's IAP object | null, as on PC (`pnsrad.dll` exports no `IAP`) |
| `RichPresence` | 0x36d2710 | platform | `CR15NetGame::Initialize` (null-checked) | `CNSOVRRichPresence`, which our slot hook wraps in a pass-through trace (#393, `SelectRichPresenceObject`) | null, as on PC; the trace has no object to wrap |
| `ProviderID` | 0x36ed158 | platform | lobby `Find`/`Join` (9 calls), `PartyAddDemoMember` | the word at libpnsovr 0x70e380 | the `OVR` symbol `0xc8e8d0b1a89ff4f8`, ours |
| `UserProviderID` | 0x36f1c28 | platform | party, invite, friend-request UI and party member callbacks (19 calls) | same word | the `OVR` symbol, ours |
| `Mic*` (7) | 0x36e8788 and others | microphone | `CR15NetVoipBroadcasterCS` | Meta's microphone, through the SDK | libpnsrad's OpenSL ES microphone (`slCreateEngine` in its `MicCreate`/`MicStart` path) |
| `Voip*` (8) | 0x36fcaa8 and others | RAD | `CR15NetVoipBroadcasterCS`, `CR15NetVoipReceiverCS` | not involved | unchanged |
| `Leaderboards` | 0x36ea790 | — | `CNSLeaderboards` | not exported by either | unchanged (unimplemented) |
