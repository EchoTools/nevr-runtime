<!-- moved from ADR 0019, lines 246-255 (Q3): PC-versus-Quest field meaning table, looked up by plugin authors -->
**Which fields are PC-only, and what Quest carries instead.**

| Field | PC meaning | Quest v1 meaning |
| --- | --- | --- |
| `base_addr` | echovr.exe ImageBase (`plugin_interface.h:79`) | libr15 load base, from the loaded image lookup (`got_hook.h:142`). A Quest plugin reads it only when `NEVR_HOST_PLATFORM_QUEST` is set. |
| `net_game` | `CR15NetGame*` (`:80-81`) | null. Not measured for Quest. |
| `game_state` | `ENetGameState` (`:81`) | 0 until a measured source exists (not established). |
| `flags` `IS_SERVER`, `IS_CLIENT`, `IS_HEADLESS`, `HAS_NETGAME` | server, client, headless, netgame presence (`:100-105`) | `IS_CLIENT` set; the others clear. Not established for the headless bit beyond "this is a client build". |
| `NEVR_RegisterAsset`, `NEVR_DeregisterAssets` (v7) | PC only; the Quest asset path is a follow-up (`docs/reference/plugin-assets.md:93`) | not exported. A plugin that needs assets on Quest is refused the capability and logs it. |
