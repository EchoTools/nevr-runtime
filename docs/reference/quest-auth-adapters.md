<!-- moved from ADR 0003, lines 51-60 (Q3): libcurl/OpenSSL/CA-loading spec of the Android HTTP adapter: reference -->
- HTTP is libcurl (>= 7.87, checked at configure time) over OpenSSL from the Quest vcpkg
  manifest (`arm64-android` triplet, no `builtin-baseline`, as in the root manifest), with peer
  and host verification on, https only, no redirects, no proxy environment variables, a capped
  response, and requests that a shutdown interrupts, including during a DNS lookup. Trust anchors
  are read from `/apex/com.android.conscrypt/cacerts` (when it yields a certificate) or
  `/system/etc/security/cacerts` into memory, each file parsed with OpenSSL (PEM or DER) and
  re-encoded, so one corrupt file cannot make libcurl reject the whole blob; the blob is passed
  as `CAINFO_BLOB`. `CAPATH` is not used: OpenSSL looks a CApath file up by the SHA-1 based
  subject hash and Android names its files by the old MD5 based one. With no certificate loaded
  every request fails closed.

<!-- moved from ADR 0003, lines 61-66 (Q3): credential storage path and write protocol: reference -->
- The refresh token is written to `/data/user/<uid / 100000>/<package>/files/.credentials.json`,
  the package taken from `/proc/self/cmdline`, because `/sdcard` does not enforce file modes. The
  write is a fresh exclusive temp file, fsync, rename, directory fsync; a read refuses a symlink.
  If the directory cannot be derived the login runs without persisting and says so. No sign-in link
  is written to external storage (#2927): the page, the expiry and, in a development build only, the
  code go to the run log.

<!-- moved from ADR 0003, lines 67-104 (Q3): Session failure-handling state machine (retry schedule, kMaxUnansweredCodes 6, texts): reference -->
- `Session` does the login on a worker thread named `nevr-auth`, so `Start()` never blocks the
  caller. Failures are handled by what they say:
  - A cached refresh token is tried first (three attempts). If the server refuses the token itself
    (400/401/403 whose JSON `message` is exactly one of the refresh RPC's own errors: `invalid or
    expired refresh token`, `refresh token expired`, `not a refresh token`, `invalid payload:
    refresh_token required`) the device login runs, `Refreshing -> AwaitingUser`.
  - A transient failure (no connection, 5xx, 408, 429, an unreadable response) of the cached
    refresh or of the device-code request is retried after 5, 15, 45, 135 and 300 s; the cache is
    kept and the player is not prompted for it.
  - Any other 4xx (a bare 401/403, which is also nakama's answer to a wrong `http_key`; a 400
    `missing payload`; a 404 for a missing RPC) is one attempt, no backoff: the cache is kept, the
    player is not prompted, an Error is logged with the status (never the body), and the login is
    `Failed`.
  - A `Failed` login that is not final is attempted again every five minutes with one request, for
    as long as the process runs, logging one Warning per failure class. Final, because the player
    was involved: the server refused a poll with a 4xx, or the bound on unanswered codes was
    reached. A code that no mechanism could show (the file not written and the game text refused)
    is not polled; one `{"mechanism":"all","result":"not_shown"}` line says so, and a new code is
    tried at the next recovery attempt.
  - A code that runs out (the server answers `expired`, or its five minutes pass) is replaced: the
    state stays `AwaitingUser`, a new code is requested (no sooner than 30 s after the previous
    request) and shown in place of the old one, and the prompt is not taken down in between.
    `Session::kMaxUnansweredCodes` (6) bounds the codes a session issues without a sign-in, counted
    across every device login of the session (renewals and recovery attempts alike; a sign-in
    resets it). The server does not rate-limit code requests, so this is the client's bound: per
    game start without a sign-in, at most six codes, at least 30 s apart. After the sixth the
    player is told "Sign-in timed out. Restart the game to try again.", or "No sign-in code could
    be shown. Restart the game to try again." when none of those codes could be shown, and the
    login is `Failed`, final. The bound is checked before a device login sets `AwaitingUser`.
  - A poll that answers `verified` is taken even when it returns after the code's deadline: the
    server deletes the code when it hands out the tokens (`evr_device_auth.go`, the verified branch
    of the poll RPC).
  - While the player holds a link, poll failures that are transient (no connection, 5xx, 408, 429)
    are waited out until the code's own five-minute deadline at the normal poll interval.
  - After login, a refresh token that has expired or that the server refuses publishes `Expired`,
    logs once and starts the device login again; other refresh failures keep the login and retry
    next period.
