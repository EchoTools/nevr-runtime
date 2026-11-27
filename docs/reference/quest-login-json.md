<!-- moved from ADR 0026, lines 143-150 (Q3): member-by-member table: pnsovr login json source versus Quest source -->
| Member | Today (pnsovr) | After |
| --- | --- | --- |
| `accountid`, `access_token`, `nonce`, `displayname`, `bypassauth`, `desiredclientprofileversion`, `nevr_identity`, `nevr_social` | rewritten by the login rewrite from the shared `LoginProfile` | the same builder, writing a fresh json instead of rewriting the Oculus one |
| `buildversion` | 630783, written by pnsovr (libpnsovr 0x1ed938-0x1ed944) | the same value, the game's own, cited at that address; the server reads it to classify the client as Quest |
| `appid` | from the platform `Create` json | captured by the `Create` hook before it drops that json |
| `lobbyversion`, `publisher_lock`, `hmdserialnumber` | set again by pnsovr (0x1ed930, 0x1ed95c, 0x1ed970) over the game's own | the game's own, set by `CR15NetGame::LogIn` |
| `system_info\|*` | `system_info\|headset_type` (0x1ed984), then `CNSUser::SystemInfo(json)` (0x1ed98c) and `system_info\|build_version` from `CSysInfo::OSBuildVersion` (0x1ed994-0x1ed9ac), libpnsovr's copies | libr15's own copies of the same two functions, `CNSUser::SystemInfo` (0x1932770) and `CSysInfo::OSBuildVersion` (0xf875c4); `headset_type`'s value in pnsovr is not traced |
