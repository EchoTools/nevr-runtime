<!-- moved from ADR 0026, lines 111-120 (Q3): PC-change to Quest-answer mapping table with addresses -->
| PC change (`pnsrad_enabler.cpp`) | Why | Quest |
| --- | --- | --- |
| `pnsovr`/`pnsdemo` strings in `echovr.exe` become `pnsrad` | load pnsrad as the platform provider | the `Create` slot (section 1) |
| NOP the OVR branch in `PlatformModuleDecisionAndInitialize` (`echovr.exe` 0x1401580e5) | the OVR init path needs the Oculus runtime | none in libr15: `CR15Game::Initialize` has two `Create` calls (0x11f9f80, reached with `pnsovr` from 0x11f9cb0 or `pnsdemo`; 0x11f9fdc, `pnsrad`) and, after them, picks the microphone handle by its symbol (OVR the platform handle, DMO the demo handle, else RAD, 0x11fa00c-0x11fa090); nothing else in it depends on the provider |
| NOP `jne` at `pnsrad.dll` 0x180085b53 | the login check | `CNSUser::LogIn` slot, below |
| NOP the identity guard in `LogInSuccessCB` (0x18008ef25) and the state check in `LoginIdResponseCB` (0x18008f1b6) | the bridge injects a login pnsrad's state machine never made | not needed if our login goes out through `CNSUser::SendLogInRequest` with the identity set (below); the prediction checks it |
| `UserProviderID` body returns `OVR` (`provider_identity.h`) | the game compares a friend's provider with it; every id is `OVR-ORG-<id>` | the `UserProviderID` and `ProviderID` slots return `OVR` (on PC both exports share the patched body, 0x180088d70) |
| the social facade answers a null `Social()` | pnsrad has no `Social` | the Quest facade, selected when the original returns null instead of by pnsovr's vtable |
| `pnsradmatchmaking.dll` host rewritten | the matchmaker's host | unchanged (the Quest config-string seam, ADR 0003) |
