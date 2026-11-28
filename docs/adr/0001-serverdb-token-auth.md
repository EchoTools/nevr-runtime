---
# atwd read contract
read: whole
read_via: cat docs/adr/0001-serverdb-token-auth.md
audience: all
areas: [pc-game-server]
summary: A game server registers on the route ChooseServerDbRoute picks, with a token re-acquired for every registration.
---

# ADR 0001: Game-server ServerDB registration authenticates with a JWT

Status: accepted, live. [UNVERIFIED: "live" is the production state; the tree does not show it.]

## Facts the decision rests on

- The client login bridge dials the socket URI, `services.socket_uri` (`nevr_socket_uri`). The tracked example names the token-auth route as the `/nevr` ingress, and `/ws` as the front that replaces the client's Bearer token with the server key (`config/public-defaults.env.example`).
- `/ws` is the only bearer-replacing path: `IsBearerReplacingPath` is true for `/ws` and false for `/nevr` (`src/runtime/compat/evr_codec.cpp`; pinned by `src/runtime/tests/test_evr_codec.cpp`). The bridge warns when a JWT is sent to `/ws` and names `/nevr` as the route to use (`src/runtime/compat/ws_bridge.cpp`).
- The remote Bearer is the server key when the URL carries URL credentials, and the token-auth JWT otherwise (`SelectRemoteBearer`, `src/runtime/compat/evr_codec.cpp`). The JWT also reaches the login profile as `access_token` (`src/runtime/compat/login_profile.cpp`).
- Registration chooses its route in `ChooseServerDbRoute` (`src/runtime/server/serverdb_uri.cpp`), in this order: (1) `services.serverdb` (`serverdb_host`) when set, dialed as given; (2) the token route when a token is held: `services.serverdb_uri` (`nevr_serverdb_uri`) when set, else the socket URI for a server with no `auth.password` (`TokenRouteUriOrDefault`, `src/runtime/server/serverdb_uri.h`, #1532); (3) the URL-parameter route (`BuildLegacyUri`, `src/runtime/server/serverdb_uri.h`) when `services.socket_uri` and `identity.discord_id` are both set. Otherwise the server stops with `kNoServerDbUriCause`.
- A server with no token stops before any route is dialed (`ServerFatal` in `src/runtime/server/gameserver_serverdb.cpp`, N102). The token is sent as the Bearer on every route.
- The server mints its token in this order (`AcquireServerDbTokenUnserialized`, `src/runtime/server/gameserver_serverdb.cpp`): a cached token, then a refresh-token exchange (N106), then the password RPC (`AuthenticateServer`), `POST {nevr_http_uri}/v2/rpc/account/authenticate/password?http_key=<key>&unwrap` with body `{"discord_id","password"}`. The RPC is the fallback when no earlier step gives a token.
- The token's lifetime, about an hour, is stated in comments in `src/runtime/server/gameserver_serverdb.cpp` only. No run for this record confirms it [UNVERIFIED].

## What follows

- The socket URI and the registration URI are separate keys. The socket URI carries the login bridge; the registration URI carries the server's registration.
- The tracked example and the bridge's warning name `/ws` as the front that replaces the token-auth JWT with the server key, and `/nevr` as the route that does not (`IsBearerReplacingPath` is true for `/ws` only). Whether the production front does this is [UNVERIFIED]; see the proxy comments below.
- The tree describes the production proxy in two comments, and they disagree. `src/runtime/compat/ws_bridge.cpp` says the production nginx strips the Bearer JWT and forces `format=evr`. `src/runtime/tests/test_behavioral.cpp` says the `/nevr` ingress forwards `Authorization` unchanged. The production proxy's configuration is not in this tree, so which comment holds is [UNVERIFIED].
- Unless `services.serverdb` is set, a server with a password and no `nevr_serverdb_uri` registers on the URL-parameter route, not on the token route, and only when `services.socket_uri` and `identity.discord_id` are both set. Otherwise it stops with `kNoServerDbUriCause`.

## Decision

A game server registers on the route `ChooseServerDbRoute` picks, with a token from the mint order above, and it acquires that token again on every registration. For token auth the route is the token route: `nevr_serverdb_uri` when it is set (the `/nevr` route; the example in `docs/reference/example-config.yaml` is `ws://g.echovrce.com:80/nevr`). A server with no password and no `nevr_serverdb_uri` uses the socket URI as its token route (#1532). The client's socket URI for token auth is the `/nevr` ingress; `/ws` is not used for it. The token route is opt-in for a server with a password: it takes the token route only when `nevr_serverdb_uri` is set (`src/runtime/server/gameserver_serverdb.cpp`, the comment at the route choice).

## Mistakes this prevents

- Pointing the socket URI at `/ws` sends the token-auth JWT to the front the bridge's warning names as replacing it (`src/runtime/compat/ws_bridge.cpp`; #52).

## Acceptance

- In the tree: `SelectRemoteBearer` and `IsBearerReplacingPath` are pinned by `src/runtime/tests/test_evr_codec.cpp`, and the `WsBridgeRemoteBearer` cases by `src/runtime/tests/test_behavioral.cpp`.
- On production [UNVERIFIED: not run for this record]: `/nevr?format=evr` with a valid JWT returns 101 and with a garbage token returns 401; a registration acquires a JWT and stays connected; a login through the configured socket URI succeeds.

## Consequences

- A server with a password must set `nevr_serverdb_uri` to register on the token route. Without it, and without `services.serverdb`, the server registers on the URL-parameter route when `services.socket_uri` and `identity.discord_id` are both set, and otherwise stops (`ChooseServerDbRoute`). A server with no password needs no key (`TokenRouteUriOrDefault`).
- `services.serverdb` overrides the route whatever the other keys say (`ChooseServerDbRoute`, its first branch).
- The production proxy's configuration is not in this tree; the two comments named under What follows are the only tree references to it.
