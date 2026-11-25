# `[NEVR.CONTENT]` records

This doc holds the records of the `[NEVR.CONTENT]` tag, and a new record of the tag is written here.

The content pack the runtime serves (`runtime/content/content_pack.h`, #1424): one line per run with the decision, `content pack served id=.. version=.. manifests=.. packages=.. scripts=.. files_checked=..` and `no content pack installed` at Info, `content pack refused id=.. reason=<token> detail=".."` at Warning (the tokens are in `docs/reference/content-packs.md`); one `manifest served`, `package served` or `script served` line per file with `id`, `name`, `game_path`, `pack_file` and `count`, Info the first time a file is served and Debug after; a served open the game's function fails is a Warning with its `result`. A pack's file contents are never logged
