<!-- moved from ADR 0003, lines 1377-1385 (Q3): provenance of the social-provider measurements: reference -->
## Social provider

The Quest game has two social providers and uses one of them for friends, parties and rooms.
Everything below was read from the pinned store build (`libr15.so` build id `b243509c...`,
`libpnsovr.so` `ca47bb8d...`, `libpnsrad.so` `c58fb82e...`) with `readelf`, `llvm-objdump` and the disassembly.
Addresses are ELF vaddrs. The disassembly's decompilation prints pointer immediates into `libpnsovr.so` data and
`FUN_` names 0x100000 higher than the ELF (the vtable it shows as `0x7a1240` is the ELF's `0x6a1240`);
the ELF values are used here.


<!-- moved from ADR 0003, lines 1386-1424 (Q3): which provider serves what (handles, exports, call sites): reference -->
### Which provider serves what

`CR15Game::Initialize` (`libr15.so` 0x11f9b40) calls `CNSProvider::Create` (0x192f3e4). That function
loads the module by name, then calls its exported `InitGlobals` with the game's `CTcpBroadcaster`
(`CNSProvider::TcpBroadcaster()` at 0x1915d04 returns the global at 0x379d3e8; the call is at 0x192f530).
The providers it creates:

| Handle | Module | Condition |
| --- | --- | --- |
| `CR15Game` +0x84f8 | `pnsovr` (rodata 0x2ba11f7) | bit 27 of the flags word at `CR15Game`+0x7ad8 is clear. The constructor stores 0x40000000. |
| `CR15Game` +0x8508 | `pnsdemo` (0x2ba1215) | bit 27 set. `PreprocessCommandLine` sets it at 0x11f7348 when the command line has `-noovr`. The APK has no `libpnsdemo.so`. |
| `CR15Game` +0x8500 | `pnsrad` (0x2ba1233) | always |

Nothing else selects between them: the function reads that flags word, the Android permission check and
string literals. There is no configuration key. The microphone provider is chosen separately, by a
symbol at +0x84f0 that defaults to OVR and becomes RAD when a `-moderator*` argument sets bit 20.

`CR15NetGame`'s constructor (0x1283db8) stores the handles at +0x10 (primary: pnsovr), +0x18
(microphone) and +0x20 (pnsrad). The calls into `CNSProvider` in `libr15.so`, by handle:

| Handle | Calls |
| --- | --- |
| +0x10 (pnsovr) | `Social` (1, at 0x12866a4), `Users`, `IAP`, `RichPresence` (1 each, 0x12860a4, 0x1286530, 0x1286670), `ProviderID` (9), `UserProviderID` (19) |
| +0x18 (microphone) | `Mic*` |
| +0x20 (pnsrad) | `Voip*` (encoder, decoder, packet size, sample rate) |

`CNSProvider::Friends`, `Party` and `Activities` have no call site in `libr15.so`: no PLT stub exists for
them and no direct branch targets them. Each provider module exports only the methods it implements,
and `CNSProvider::Social` looks the name up with `dlsym`:

- `libpnsovr.so`: `Users`, `IAP`, `RichPresence`, `Social`, `CheckEntitlement`, `Mic*`, `Voip*`.
- `libpnsrad.so`: `Users`, `Friends`, `Party`, `Activities`, `Mic*`, `Voip*`. It exports no `Social`.

So on Quest the social object (friends, party, rooms, invites, recently met) is pnsovr's `CNSOVRSocial`,
returned by `Social()` (the exported function at 0x2077d8 returns the global at 0x70e420). The game
stores it at `CR15NetGame` +0x647c8 and reaches the friend list, party and invites through its vtable.
pnsrad's `Users`/`Friends`/`Party` objects are constructed (`InitGlobals` at 0x20632c, sizes 0x428,
0x420, 0x430, 0x2c8, on the game's broadcaster) but nothing in the game asks for them.


<!-- moved from ADR 0003, lines 1446-1480 (Q3): id spaces on Quest and the provider-id chain: reference. RULING (5) nevr-pm 2026-11-27: no contradiction (974-979, 1122-1126 answer it); 1453-1455 is to read: after a rewritten NEVR login the global holds the NEVR id; before or after a declined login it holds the Oculus id; the unmeasured-on-headset caveat stays. The text moves verbatim (assemble.py copies a MOVE unit's lines as they are), so this edit is to be made in the target file, not here. -->
### Id spaces on Quest

Traced in the pinned libraries (ELF vaddrs):

- **Local member, native value.** `SCallbacks::GotLoggedInUserOrgIdCb` (libpnsovr 0x1ece60) stores
  `ovr_OrgScopedID_GetID(ovr_Message_GetOrgScopedID(msg))`, the logged-in Oculus user's org-scoped id,
  at libpnsovr 0x70e3e0 (and its decimal text at 0x70e458); on an error reply it stores -1.
  `CNSOVRSocial::AddMember` (0x2049f4) copies the 8 bytes at 0x70e3e0 into `[this+0x2e0][0]`. So the local member is the NEVR id after a rewritten NEVR login (the global holds it), and the Oculus id before or after a declined login (not measured on a headset); the facade does not read the global.
- **Remote members.** `CNSOVRSocial::GotRemoteOrgIdCB` (0x1f8d58) calls `ovr_Message_GetOrgScopedID` and
  `ovr_OrgScopedID_GetID` and stores the result at `[[this+0x2e0] + index*8]` (0x1f91bc): an Oculus
  org-scoped id.
- **Readers.** `Host` (0x2051fc) returns `[this+0x2e0][owner index]` and `MemberId` (0x205260)
  returns `[this+0x2e0][i]`, both in x0, so a party mixes the two sources.
- **pnsrad's identity.** `CNSUser::AccountID()` (libpnsrad 0x3cd4c0) returns `[this+0x88]` when it is
  nonzero and otherwise `CSysUsers::GetAccountID` of the `LocalUserID` at `[this+0x98]`; `[this+0x90]`
  is the provider/flags word. In `0x3c9000..0x3cd600` the only store to `+0x88` is
  `CNSUser::SetGuest(UserAccountID)` (0x3cd530, `stp x1, x9, [x0, #0x88]`); the PCVR bridge writes the
  fields directly. `CNSRADUsers::CreateUserInternal` (0x1fd814) allocates 0xb0 bytes, runs the
  `CNSUser` constructor and `CNSRADUser`'s vtable (0x6f1e00 + 0x10) and sets flags |= 0x30.
  `CNSUser::SendLogInRequest` (0x3ca208) reads `[this+0x90]` (0x3ca344); the message layout beyond
  that is from the #221 review.
- The game compares a friend id's provider with `CNSProvider::UserProviderID(primary)` (`FriendId`,
  libr15 0x129b6f8): the symbol is compared in turn with seven CSymbol64 constants in libr15's rodata and the match
  picks the platform code of the id (the "OVR" hash, 0xc8e8d0b1a89ff4f8 at 0x2ba11c0, gives 4; "PSN" 2; "DMO" 7); no
  match gives 0. pnsovr's `UserProviderID` and `ProviderID` exports both return the word at libpnsovr 0x70e380 (.bss,
  written at run time; no store to it was found by static search). pnsovr's own `SNSUserID` constructor and
  `OpenFriendRequestUI` compare that word with the same "OVR" hash and make code 4, and the login rewrite refuses to run
  unless `CNSOVRUser`'s platform word is 4 (the platform the NEVR login carries and `nevr_social_party::MemberUuid`
  derives ids for: `OVR-ORG-<id>`). So the chain is consistent when the word holds the "OVR" hash, which is what pnsovr's
  native friend flow needs; the value itself was not read from a running process. `Initialize` reads the word once and
  logs `social_provider` (symbol, the platform code the game will derive, the code the login carries, match yes/NO), at
  warn level on a mismatch; a mismatch is the case that drops friend rows silently.



> Edited for nevr-pm Ruling 5: after a rewritten NEVR login the global holds the NEVR id; before or after a declined login it holds the Oculus id.
