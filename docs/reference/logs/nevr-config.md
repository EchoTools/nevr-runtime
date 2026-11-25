# `[NEVR.CONFIG]` records

This doc holds the records of the `[NEVR.CONFIG]` tag, and a new record of the tag is written here.

Config loading, service redirects; on Quest the sentinel's `http_connect` record, one per `CSysHttp::CreateConnection` the game makes (`quest/redirect/connect_log.h`, nevr-runtime#408): `seq`, `game_host` and `used_host` (host and port only, never a path, query or userinfo), `class` (`api_base`, `api_environment`, `oculus_graph`, `rad_bugsplat`, `amazon_s3`, `readyatdawn_other`, `external`), `decision` (`redirected`, `pass_through`, `refused`, `null_url`), the original's `result` and `host_truncated`, at Info; a burst past the 32-slot ring is one `http_connect_dropped` Warning with the running `total` and a `consequence`
