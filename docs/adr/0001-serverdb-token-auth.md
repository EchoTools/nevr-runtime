---
# atwd read contract
read: whole
read_via: cat docs/adr/0001-serverdb-token-auth.md
audience: all
---

# ADR 0001: Game-server ServerDB registration authenticates with a JWT

Status: accepted, live.

A game server registered with ServerDB over a WebSocket whose URL carried `discord_id` and `password` as query parameters. The same route (`nevr_socket_uri`, `/spr`) is the client login bridge, and nginx injects the server key on it, so a caller's own `Authorization` header never reaches Nakama.

Registration dials its own route, `/nevr`, configured by its own key `nevr_serverdb_uri` (`services.serverdb_uri`). nginx forwards the caller's real `Authorization: Bearer` on `/nevr` (an additive `location ^~ /nevr`); every other route is unchanged.

The server acquires a session JWT through the non-interactive password RPC (`POST {nevr_http_uri}/v2/rpc/account/authenticate/password?http_key=<key>&unwrap`, body `{"discord_id","password"}`) and sends it as the Bearer on the upgrade. The token TTL is about an hour, so it is re-acquired on every registration. Implemented in `src/runtime/server/gameserver_serverdb.cpp`.

`nevr_serverdb_uri` and `nevr_socket_uri` stay separate keys. Pointing `nevr_socket_uri` at `/nevr` breaks client login, which goes through `/spr`: the bridge sends the token-auth JWT (`TokenAuth_GetToken`) as the remote's Bearer and as `access_token` in the LoginRequest, and uses `discordid` and `password` URL credentials, with the server key as Bearer, only when the socket URI carries them (`ReadLoginIdentity` and the `hasUrlCredentials` branch in `src/runtime/compat/ws_bridge.cpp`).

Token auth is opt-in. When `nevr_serverdb_uri` is unset the server falls back to `nevr_socket_uri` with URL-parameter credentials.

Acceptance (all hold on prod): login via `/spr` succeeds; registration acquires a JWT, connects to `/nevr`, and stays connected with no disconnects; `/nevr` with a valid JWT returns 101; `/nevr` with a garbage token returns 401.

Consequence: a deploy must set `nevr_serverdb_uri` (for example `ws://g.echovrce.com:80/nevr`). Token-only registration over `/spr` fails, and the fallback to `nevr_socket_uri` hides that.

Consequence: the nginx change lives on the production host and is not tracked in an ops repo.
