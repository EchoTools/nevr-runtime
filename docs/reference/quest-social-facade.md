<!-- moved from ADR 0003, lines 1504-1612 (Q3): facade hook point, object layout, member window, callbacks, ids, frames, exceptions, lifetime, refused/unanswered requests, sender contract, events: reference -->
- **Hook point.** libr15's `R_AARCH64_JUMP_SLOT` for `_ZN10NRadEngine11CNSProvider6SocialEm` at
  0x36ef528 (BIND_NOW, one relocation for the symbol, defined in libr15 itself at 0x192fe20), the same
  kind of seam as the config-string hook. It has one call site, so it runs once per run. The handler calls
  the original and replaces the result only when its first word equals libpnsovr's load bias plus
  0x6a1478 (the address point of `CNSOVRSocial`'s vtable, stored by its constructor at 0x203238) and
  libpnsovr's build id is the pinned one. A null result, a missing pnsovr, another build or another
  class passes through unchanged and a counter records which.
- **Object.** 0xbb0 bytes (what pnsovr allocates), vtable of 76 free functions in Quest slot order
  (`social_abi.h`). Quest slots equal the PCVR facade's plus one from slot 12, where the Itanium ABI has
  two destructor slots. The fields the game and the engine's non-virtual `CNSISocial` code read
  directly keep their offsets: counts at +0x200/+0x204, member JSON array +0x248, max members +0x250
  (`CNSIRichPresence::Set`, 0x1919000), lobby uuid/match type/team/type/flags at +0x260/+0x270/+0x278/
  +0x27a/+0x27c, room id +0x2a8, owner index +0x2b0, join policy +0x2b4. Two more are written by the
  game: +0x1e8 (`CR15NetGame::Initialize` stores 2, libr15 0x12866bc) and the party CJson at +0x1f0.
  That CJson belongs to the social object (pnsovr's constructor builds it, 0x203254, its destructor
  destroys it, `CJson::~CJson` at 0x20845c), and `CR15NetGame::Update` fills it whenever `IsHost` answers
  true (`SetInt` 0x12951d4/0x1295628, `SetSymbol` 0x1295240, `Clear` 0x1295254) and then sets bit 0 of
  +0x27c (0x1295044, 0x1295204). `Reset` clears it, as the native `CNSISocial::Reset` does with
  `CJson::Reset` (libpnsovr 0x36a92c, libr15 0x19197cc): the facade calls the game's own `CJson::Reset`
  (libr15 export, 36 bytes at 0xfa227c) on it from `SlotResetEntry` in `social_game_calls.cpp`, the
  `-fno-exceptions` unit, because the call frees a tree the game allocated. The installer resolves the
  function as libr15's load address plus the pinned export address, after checking libr15's build id;
  `social_pinned_test` checks that address against the library's dynamic symbol table and the function's
  first instruction. Where it cannot be resolved, `Reset` leaves the CJson alone and counts
  (`social_json_failed`). The facade keeps a pointer to its owner in the last word.
- **Member count.** The game indexes the member JSON array at +0x248 by the member count the object
  reports and by the index each member callback carries, and checks the index only against slot 27
  (`PartyMemberData` 0x129b3fc, `PartyMemberHeadsetType` 0x129b168; `PartyMemberJoinedCB` 0x126f8ac loads the
  array pointer at +0x248, adds `index << 4` and calls `CJson::Int` with no check at all). The array holds
  `kMemberJsonSlots` = 10 entries, so the game is shown the first 10 members of the model and no more,
  whatever the server sends: slot 27, +0x200/+0x204, `MemberId` and `MemberName` stay within 10, and no
  `MemberJoined`, `MemberUpdated` or `MemberLeft` is delivered for a member past it. Such a member exists in
  the model and is invisible to the game (counted, `social_members_hidden`, logged once per party). When a
  visible member leaves, the first hidden one moves into the window and is announced then, at its new
  position, after the `MemberLeft`. A callback's index is the member's position when the frame is published,
  not the one it had when the model queued the event. `Host` and `IsHost` answer from the model's owner id,
  so a hidden host is still the host. Before the first `Update` the count is
  at least the local-user count `AddMember` wrote, so the engine's `MemberCount - [+0x200]`
  (`PlatformPurchaseSucceededCB`) is never negative. The PCVR facade has the same 10-entry array and no
  such handling (#234).
- **Callbacks.** `Initialize` copies the 15 delegates (0x20 bytes each, context, 16 inline bytes, proxy)
  that `CR15NetGame::Initialize` builds (0x12866ac..0x1286a60). Their order is the PCVR order:
  created, joined, join failed, updated, host changed, left, kicked, invitation accepted (the gate),
  deep link, member joined, member updated, member left, friends refreshed, invite failed, invite
  received. They run on the game thread from `Update`.
- **Ids.** IDs are returned by value in x0 (AAPCS64); there is no hidden result pointer.
  Everything the facade reports is a NEVR account id from `SocialParty`/`SocialRoster`, which the
  service's messages fill; the local member is the account passed to `SetLocalAccount`.
- **Frames.** `ObserveFrames` walks the EVR frames the loopback bridge relays and applies the
  server-to-game ones by CSymbol64 hash, as `ObserveSocialFrames` does by name. Requests the models ask
  for go out through `nevr_social_party::SetSender`.
- **Exceptions.** None crosses between game frames and sentinel frames in either direction
  (`callback_thunk.h`). The slots that call the game (`Update` delivering the party callbacks,
  `JoinInternal` and `AcceptInvite` asking the accept gate) are in `social_game_calls.cpp`, built
  `-fno-exceptions`: no landing pad, no LSDA. They call `social_internal.h` functions in
  `social_facade.cpp` that catch `std::exception`, count and log it, and have returned before the game
  is called; events are copied into a fixed batch (32 per frame, the rest counted and logged) so no heap
  object is alive across a game call. The `Social()` hook is a `NEVR_HOOK_RECORD` in `social_install.cpp`
  (`-fno-exceptions`) installed with `InstallThunk<SocialThunk>`; its `noexcept` handler reads the
  facade object published at install, constructs nothing and never logs: it increments counters
  (selected, null result, pnsovr unavailable, foreign object) that the sentinel's reporter thread logs.
  The frame sensor walks the direct edges from the record's entry and handler. Every other
  slot is `noexcept`, catches `std::exception` and answers its zero value; none of them calls the game.
  `tools/check_quest_social_frames.sh` pins the built objects (no `__gxx_personality_v0`, no
  `.gcc_except_table`, a negative control on the object that has both); the facade test throws from a
  callback and from the accept gate and checks the exception reaches the game's caller uncaught and
  uncounted. Measured on the host with one C++ runtime; the two-runtime crossing is the thunk contract's
  inferred consequence and was not run on a device.
- **Lifetime.** `Facade::Instance()` is constructed on first use and never destroyed (a leaked
  object): the game and network threads use it until the process ends, and a function-local static
  would be destroyed during exit while they run. A test registers an exit check before first use.
- **Before login.** With no signed-in account the facade sends no party create, defers joins, and
  reports no local member.
- **Refused requests.** A create, join or lock request the sender refuses (no `SetSender` yet, a closed
  connection) is logged `NOT_sent`, counted (`social_send_failed`) and rolled back in the model
  (`nevr_social_party::State::AbandonCreate`, `AbandonJoining`, `ForgetLockRequest`), so the state does not stay
  "creating" or "joining" and defer every later join. What happens next differs by request. A create is asked
  again by `Update` once the game still wants a party and five seconds have passed since the last attempt
  (pnsovr's own interval, libpnsovr 0x2045f4, `cmp w8, #5`). A lock is asked again by `Update` on the same
  interval, one log line per attempt. A join is not sent again by the facade: the model restores the invites
  the join consumed (so a retry by party id is the invite's accept again, not a plain join) and the game is told
  `JoinFailed` with code 0, which `CR15NetGame::PartyJoinFailedCB` (libr15 0x126f630) takes down its
  "unknown" branch (any code outside 1..6: the `b.hi` at 0x126f648 and 0x126f674, to 0x126f69c and 0x126f6c4) to the
  generic failure event; the player
  retries. A deferred join is counted every frame (`social_join_deferred`) and logged once per party. An
  invite queued behind a create is queued once per target.
- **Unanswered requests.** A create, join or lock the sender took and the server never answers is treated
  as refused after 10 seconds (`social_request_timeout`, one warning line each): the same rollback, the same
  retry for the create and the lock, and for a join the same `JoinFailed` to the game. The 10 seconds is twice
  the longest wait the game's own code applies (the 5 s create retry). Nakama answers a create at once and
  answers a join at once, except that a join to a locked party waits for the leader with no reply at all
  (`snsPartyJoinRequest`), so silence is a normal outcome there. A reply that arrives after the deadline is
  applied as usual. A create asked twice is not two parties: Nakama leaves the caller's current party before it
  creates the new one (`snsPartyCreateRequest`), so the later `PartyCreateSuccess` is the party the model ends
  in. Reply times of a live server were not measured.
- **Sender contract.** `nevr_social_party::Send` returns false when any frame of the batch was refused, and still
  hands the remaining frames of the batch to the sender; a false return means that frame was not written. The
  PCVR sender returns false only with no login connection or when the websocket refused the frame, and true
  for a frame queued while the connection opens, which is the unanswered case above. The Quest network
  adapter's sender must follow the same rule (false: nothing of that frame left; true: taken, possibly queued).
  Create, join and lock requests are single frames.
- **Events.** One `Update` delivers at most 32 callbacks; the rest are carried to the next frame in order,
  so a `Left`, `Kicked` or `MemberJoined` is delayed, not lost. A repeat of an `Updated` or `MemberUpdated` of
  the same index directly after its twin, and any `InviteReceived` while one is due (its argument is always 0
  and the invite list is read when it runs), are merged. The carry queue holds 256; past that the oldest
  `Updated`, `MemberUpdated` or `InviteReceived` is dropped to make room. Events that say something no later
  event repeats (`Created`, `Joined`, `JoinFailed`, `HostChanged`, `Left`, `Kicked`, `MemberJoined`,
  `MemberLeft`) are never dropped for room; the queue may grow to 4096 with them, and only past that is the
  newest dropped. Every drop is counted (`social_events_dropped`).

<!-- moved from ADR 0003, lines 1613-1617 (Q3): observability counters (lines 1613-1617): reference | CONFLICT row 0003-a: split; the counter names stay MOVE. The moved text ends mid-sentence at '...the `FriendListResponse` and'; its tail is in cut line 1618. -->
- **Observability.** Nothing on the game's call path logs. Deliveries are counted by class and the reporter thread logs
  the counters (`hook_counter`): `social_cb_created`, `social_cb_member_joined`,
  `social_cb_join_failed` and `social_cb_other` (every other callback, `PartyJoinedCB` and the accept gate included); the server frames
  the observer applied or ignored are logged on the network adapter's thread (`social_frame`, `social_frame_ignored`,
  `social_party_data_received`). Friend rows have no callback: their deliveries are the `FriendListResponse` and

<!-- moved from ADR 0003, lines 1622-1629 (Q3): logging fields. RULING (6) nevr-pm 2026-11-27: 1885 stays; 1626-1628 is to read 'the lines go to logcat and, through SetLogSink(&WriteLineToDiskLog) that Arm() installs (sentinel.cpp:181), to the on-disk run log'. The text moves verbatim (assemble.py copies a MOVE unit's lines as they are), so this edit is to be made in the target file, not here. -->
- **Logging.** Every request logs its name, symbol and whether it was sent, with the ids it carries: the
  account it is aimed at (`target`: the invite target, the kicked, passed or answered member, the profile
  asked about), the party, and the Standard message's subject (`arg`) or a Targeted message's parameter
  (`param`); a Targeted message carries only a UUID derived from the account id, so its builder records the
  account id for the log. No secret is in any of them. The lines go to logcat and, through `SetLogSink(&WriteLineToDiskLog)` that `Arm()` installs (sentinel.cpp:181), to the on-disk run log.


<!-- moved from ADR 0003, lines 1630-1660 (Q3): party and member data receive/share and the game functions used: reference -->
Party and member data (headset type per member, the lobby id a non-host member follows) is carried as on the PC:

- **Receive.** `ObserveFrames` takes `SNSPartyDataNotify` (`social_frames.cpp`), checks it is a JSON object and hands
  it to `nevr_social_party::State::ReceiveData`. The first `Update` after it loads it into the game's CJson before the
  callbacks fire (a `MemberJoined` callback already finds the member's `headsettype`, `PartyMemberJoinedCB`
  0x126f8ac): each remote member's data into its slot of the member array at +0x248 (16 bytes per slot, slot 0 is the
  local member's own and is never loaded), the party's into +0x1f0 for a member (the leader's party data is its own).
  A slot whose member changed is reloaded or cleared. Then `MemberUpdated` for a member whose data loaded, `Updated`
  for the party's. A frame that changes nothing (unreadable, not an object, for another party, the leader's own) is
  counted (`social_frames_ignored`) and logged with its reason (`social_frame_ignored`).
- **Share.** `MemberDataWritable` (slot 31) hands out the local member's CJson (the first slot of the array) and notes
  it; after the callbacks `Update` reads out what the game wrote (the leader's party data when the game set bit 0 of
  +0x27c, which is cleared; the local member's after `MemberDataWritable`; both once on entering a party) and sends it
  as `PartyDataUpdateRequest`. Only a JSON object is sent; the game's empty document is `{}`.
- **The game's functions.** All three are libr15 exports called through their pinned addresses (build id checked, as
  for `CJson::Reset`): `CJson::DecodeFrom(char const*, unsigned long long)` at 0xfa7e8c replaces a CJson's document
  with the text and returns 0, or an engine error id when the text does not parse; `CJson::EncodeToCompact(char*,
  unsigned long long&, unsigned, char const*) const`, a thunk at 0xfa7e64 to `EncodeTo` at 0xfa7a38, writes the compact
  text of the node at a path (`""`: the document, `{}` when empty) into a caller buffer of the capacity in the size
  argument and returns 0, or an error id when the text is longer. A caller buffer avoids `EncodeToCompactTStr`, which
  returns an engine `CMemBlock` that would have to be released with engine code. `social_pinned_test` checks the three
  exports, their sizes and first instructions.
- **Where the calls are.** Every call into the game is in `social_game_calls.cpp` (`-fno-exceptions`). The facade
  builds a plan of plain operations (`JsonPlan`: load or clear a slot, with a pointer and length into strings it keeps
  alive until the next plan) and a share job (`ShareJob`: which CJson to read, into buffers the facade owns); the
  game-call side runs them and records each outcome; the facade reads the outcomes back. No object with a destructor and
  no landing pad is live across a call.
- **Without the functions** (libr15 absent or not the pinned build) server data is held, not lost: it is counted once
  (`social_json_failed`) and loads when the functions are known; nothing is shared. A load the game refuses, or a CJson it
  cannot read out, is counted and logged and does not stop the other data.


<!-- moved from ADR 0003, lines 1661-1663 (Q3): RefreshInvites/FriendsRefreshed not driven; level-1 dependency: reference -->
`RefreshInvites` and `FriendsRefreshed` are not driven, as on PCVR. The login must declare `nevr_social` level 1 for the
server to send `SNSPartyDataNotify` at all (the login package's input; this package cannot set it).


<!-- moved from ADR 0003, lines 1664-1676 (Q3): invite-gate hook on CJson::Boolean: reference -->
Invite gate: the game refuses a party invite before it reaches the social object unless the profile JSON reads
`npe|firstmatch|completed` true. Nine sites in libr15 read it with `CJson::Boolean(profile, "npe|firstmatch|completed",
0, 0)` (`PartySendInvite` 0x129c7d8, `OpenInviteUI` 0x129c9c8, `OpenNewInviteUI` 0x129ca6c and 0x129cb20, `OpenPartyUI`
0x129cd1c and 0x129cdd0, `PartyLobbyUnjoinable` 0x1259488, `DeepLinkCB` 0x126efb4, `CreateMatch` 0x126f1b8); the flag is written
true by `LogInSuccess` (0x126cc38..0x126cc94) only for an account whose two profile stats do not sum to zero or when a
configuration bit is set, so a community account would never invite. libr15 reaches `CJson::Boolean` (export,
0xfa4370) only through its PLT stub at 0xf3e540 (84 calls, no direct call), whose GOT slot is the BIND_NOW JUMP_SLOT at
0x36f6988, the only relocation for the symbol. `social_invite_gate.cpp` hooks that slot (`NEVR_HOOK_RECORD` +
`InstallThunk`, `-fno-exceptions`, `noexcept` handler): it calls the original and returns true for that one path, as the
PC does (`party_invite_gate.cpp`). It counts (`social_boolean_calls`, `social_invite_gate_forced`) and never logs.
`CJson::Boolean` is a general reader, so the handler is one path comparison per call. `InstallSocialHook` installs it
after the facade hook succeeds.


<!-- moved from ADR 0003, lines 1677-1687 (Q3): display names via the shared zstd decoder: reference -->
Display names: the server sends friends and party members as account ids; their names come from the game's own
profile request, whose reply is a zstd frame. `nevr_quest_social` compiles the PC's decoder
(`runtime/compat/social_names.cpp`) with the `zstd` port in `src/quest/vcpkg.json` (static, linked into the
sentinel, which links `-Wl,--exclude-libs,ALL` and exports only `JNI_OnLoad` and `nevr_sentinel_marker`; the
game's `libr15.so` and `libpnsovr.so` each export their own 138 `ZSTD_*` symbols, which a hidden static copy does
not meet). The PC registers the decoder from a namespace-scope initializer, which the sentinel may not carry
(`tools/check_quest_static_init.sh`), so the Quest compile defines `NEVR_SOCIAL_NAMES_NO_STATIC_REGISTRATION` and
`InstallSocialHook` calls `nevr_social_names::RegisterDefaultDecoder()`. Without that call no profile is requested and
rows show account ids. `social_names_test` decodes the real zstd frame the PC tests use and shows the name on a
friend row.


<!-- moved from ADR 0003, lines 1688-1713 (Q3): the player's path table and game-native features: reference -->
### The player's path on Quest

Each step, the game function that drives it (libr15) and the facade answer. Slot numbers are Quest's vtable slots and
callback numbers are the indices of `Callback` (`social_abi.h`).

| Step | The game | The facade |
| --- | --- | --- |
| Friends tab opens | `R15NetRefreshFriendsNode` | `RefreshFriends` (46) sends `FriendListRefreshRequest` |
| Rows | `CR15NetGame::FriendId` (0x129b6f8) reads `FriendCount` (47) and `FriendId` (50), then `FriendName` (51), `FriendStatus` (52), `FriendStatusString` (53), `FriendIsInvitable` (54), `FriendPartyId` (56) | the roster fed by `FriendListResponse`, `FriendStatusNotify`, `FriendPresenceNotify`; names from the zstd profile reply |
| "+" on a friend | `R15NetPartySendInviteNode` -> `CR15NetGame::PartySendInvite` (0x129c7d8): the profile gate (hooked true), then a provider comparison (silent exit on mismatch), then `SendInvite` | `SendInviteInternal` (8) sends `PartyInviteRequest`, or a create first |
| The tablet shows a party | `CR15NetGame::Update` passes the "wants a party" flag | `Update` (14) sends `PartyCreateRequest`; `Ready` (21), `Id` (26), `MemberCount` (27), `MemberName` (29), `Host` (24), `IsHost` (25) |
| Friend gets the invite | `PartyInviteReceivedCB` (14); `InviteCount` (71), `InviteSender` (72); accept = `AcceptInvite` (74) -> `JoinInternal` (2), gate `PartyInvitationCB` (7) | `PartyInviteNotify` -> `InviteReceived`; the accept sends `PartyInviteResponse` |
| Member list, headset type | `PartyMemberJoinedCB` (9), `PartyMemberLeftCB` (11), `PartyMemberUpdatedCB` (10); `PartyMemberHeadsetType` (0x129b168) reads the member array at +0x248 | members shown up to the game's 10-entry array; the server's member data loaded into the array before the callbacks; the local member's data (`MemberDataWritable`, 31) shared |
| Party joins a match together | the leader's `CR15NetGame::Update` writes the lobby settings into the party CJson (+0x1f0); a member reads it (`PartyTeam` 0x129a9ac, `PartyData` 0x129aa08) and `PartyUpdatedCB` (3) | the leader's CJson is read out and shared (`PartyDataUpdateRequest`); a member's is loaded from `PartyDataNotify`; `EnterLobby` (32..34) / `ExitLobby` (35) set the lobby fields |
| Join errors | `PartyJoinFailedCB` (0x126f630), codes 1..6 | `JoinFailed` with the server's code; code 0 for a join that could not be sent or timed out |

Game-native, needing nothing from the facade. Voice mute (`SetVoipMuted` 0x1290ed8 sets a lobby-entrant boolean through
`CNSLobby::SetEntrantBoolean`; the voice stream is pnsovr's `Voip*`, which stays) and MUTE ALL / Personal Bubble / Ghost All
(`CR15NetEnableSocialFeatureNode::Enter` 0x23222d4 calls `CR15NetSocialInteractCS::EnableFeature` on game state) never reach
the social object. `RequestProfile` (0x1257fa4) builds its JSON and calls the provider's `CNSIUsers::RequestProfile`, which is
pnsovr's `CNSOVRUsers` (kept), so it works as natively when the reply (`OtherUserProfileSuccess`) reaches the game over its
own login connection; LOBBY INFO (`CR15NetSocialGroups`) listens for `SNSChannelInfoResponse` on the game's TCP broadcaster
the same way. What they need is the router carrying the server's frames to the game and the rewritten login carrying the profile
fields; the facade neither sees nor changes those frames (the observer logs only the social symbols it knows). The
`social_plugin` config block the PC builds is not in any library of the store APK (searched in every `.so`).


<!-- moved from ADR 0003, lines 1726-1729 (Q3): integration contract heading and intro: reference | CONFLICT row 0003-a: split -->
### Integration contract

What the integration commit calls, and when:


<!-- moved from ADR 0003, lines 1734-1738 (Q3): integration item 1, the slot and its timing (lines 1734-1738): reference | CONFLICT row 0003-a: split, not stale -->
   The target is libr15's own BIND_NOW slot, so libr15 only has to be mapped, which it is when its
   `DT_NEEDED` dependencies' constructors run (the `clock_gettime` hook installs there today); libpnsovr
   does not have to be loaded, because the handler looks it up when `Social()` is called. The hook must
   be live before `CR15NetGame::Initialize` reaches 0x12866a4 (inside `CR15Game::Initialize`, after the
   providers are created); a constructor install is always earlier.

<!-- moved from ADR 0003, lines 1745-1756 (Q3): integration items 3-5 (SetLocalAccount, SetSender/ObserveFrames, link): reference -->
3. **Login adapter:** `quest_social::SetLocalAccount(accountId, displayName)` once the service accepts the
   login (the NEVR account id, the id space of everything the facade reports).
4. **Network adapter:** `nevr_social_party::SetSender(fn)` before the first request can be sent (until then a
   request logs `NOT_sent`, is counted and is rolled back; the create and the lock are asked again by `Update`,
   a join is reported to the game as failed), and `quest_social::ObserveFrames(ProductionPorts(), direction, bytes, length,
   nowSeconds)` for every frame the bridge relays on the login connection, both directions, after the
   remote EVR login session is open.
   `InstallSocialHook` also installs the invite-gate override (a second GOT hook, on libr15's `CJson::Boolean` slot).
5. **Link:** `nevr_quest_social` (with its `zstd` and `nlohmann-json` dependencies) into `ovrplatformloader`. `social_install.cpp` and
   `social_game_calls.cpp` are `-fno-exceptions` (CMake source properties); the sentinel's link must not
   change that.


<!-- moved from ADR 0003, lines 1763-1772 (Q3): risk: hand-built vtable over a read layout; unchecked base functions: reference -->
### Risks

- The object is a hand-built vtable over a layout read from two binaries; nothing ran on a headset.
  A wrong field offset shows as a wrong value, not a crash, except where the game or base code
  dereferences a pointer inside the object (+0x208, +0x2c8, +0x2e0, +0x2f8, +0x310, +0x328 are
  pointers `CNSOVRSocial::Initialize` (0x203604) and the base class set up; the facade leaves them
  null). The non-virtual wrappers checked (`LobbyId`, `CNSIRichPresence::Set`, `UpdateLobbyData`,
  `Join`, `Leave`, `Kick`, `PassOwnership`, `SendInvite`) read only the fields and slots listed above;
  `AddLocalMember`, `RemoveLocalMember`, `SwapMembers`, `RemoveRemoteMember` and the base `Initialize`,
  `Reset`, `Update` and `Shutdown` were not checked and are not called by the facade's slots.

<!-- moved from ADR 0003, lines 1786-1795 (Q3): rich presence to Meta (presence_local, #396): reference -->
- Rich presence to Meta (`presence_local`, #396). `CNSOVRRichPresence` stays on pnsovr but its three slots that talk
  to Meta's platform service are wrapped on the same pinned object as the trace: `ShareData` (slot 0, `0x1f044c`,
  `group_presence set`), `RefreshDestinations` (slot 11, `0x1f1c2c`, `get_destinations`) and `Clear` (slot 16,
  `0x1f1cf0`, `group_presence clear`). With the feature on they are answered locally and the object's state word
  (`this+0x30`: bit 0 dirty, bit 1 share in flight, bit 2 clear in flight) is left as the game's own versions leave
  it once the answer has come back (`Clear` sets bit 2 and `ClearUserPresenceCB` takes it down again, so locally it
  stays down), so the game sees a completed share and no request leaves. The status text
  the player sees is the game's member JSON (destination names from the `presence_names` table); a friend's
  status is derived by the game service from the match they are in (nakama `server/evr_friend_presence.go`), so
  nothing is published from the client. Off by default; needs the social facade.

<!-- moved from ADR 0003, lines 1796-1815 (Q3): remaining facade risks (name pointers, LocalId, kInvalid, UserProviderID, packaged APK): reference -->
- Name pointers: the facade returns `const char*` from the roster and party views. The three callers
  checked copy them into a 64-byte buffer before returning (`CR15NetFriendExpression` 0x2322db0,
  `CR15NetRecentlyMetUserExpression` 0x2332768, `CR15NetPartyMemberExpression` 0x232c098), so no pointer is
  kept across calls. The party view keeps a name valid for 128 `Update`s, the friend and recently-met
  rosters for 8 publishes (`social_roster.h`, shared with PCVR); only a burst of eight roster publishes on
  the network thread between the slot call and the copy, a few instructions, could free one. Not changed.
- `LocalId` (slot 30) returns pnsovr's invalid value for a non-local member, 0xFFFFFFFF (32-bit -1
  zero-extended, libpnsovr 0x205280). No direct call of that slot was found in libr15 (the review's
  slot-call scan and `PartyMemberIsLocal`, which compares `[+0x200]` itself).
- `ExitLobby` and `Reset` store sixteen zero bytes where the native code copies `NRadEngine::SUuid::kInvalid`.
  libr15 defines that object in .bss (0x376c3b8, 16 bytes) and the only write through its GOT entry
  (0x372adc8) is its initialiser, `CMemory::Fill(&kInvalid, 0, 16)` at 0xf54c4c..0xf54c58; the other 136
  loads of the entry read it. libpnsovr defines its own copy (0x71ab68), which the facade never reads.
- `UserProviderID` still comes from pnsovr (no pnsrad-enabler equivalent is installed). If its word is not the "OVR"
  hash, friend rows are dropped silently, as they were on PCVR before its provider patch; `social_provider` at
  `Initialize` shows which case a headset run is in. The fix for a mismatch (storing the "OVR" hash in that word) is not
  made without that evidence, because pnsovr uses the word for its own user and presence code.
- The packaged APK differs from the pinned one only if its `libr15.so`/`libpnsovr.so` hashes differ;
  the hook refuses on a build id mismatch.


<!-- moved from ADR 0003, lines 1864-1870 (Q3): social wiring (socialLevel, SessionBridge tap, SetLocalAccount at payload offset 24, SendToLogin): reference -->
**Social.** `FeatureEnabled(kSocial)` gates the facade (it requires login). The login declares
`nevr_social` only after `InstallSocialHook` succeeded (`Runtime::socialLevel`). The bridge is `quest_net::SessionBridge` (`net/session_bridge.cpp`); its
`Config::tap` (`net/frame_tap.cpp`) sees every relayed frame, which feeds `quest_social::ObserveFrames` and, on the
service's `LoginSuccess` (account id at payload offset 24), `quest_social::SetLocalAccount`. The facade's
requests go out through `nevr_social_party::SetSender` and `SessionBridge::SendToLogin`, a side channel that refuses
until the login is accepted.



> Edited for nevr-pm Ruling 6: the lines reach the on-disk run log through the sink Arm() installs (sentinel.cpp:181).
