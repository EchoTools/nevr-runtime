# ADR 0053: the Quest signing keystore's passphrase is read from a file, not from an environment variable

Status: accepted for the file form, built (tools/cmd/quest-keystore, the signing recipe in the
justfile). The environment variable stays as the fallback until its last reader is gone; the last step of the "Plan"
below removes it.

## Read for this record

| Path | Read |
| --- | --- |
| `docs/adr/0044-tools-and-tests-are-go.md` | the tool rules: Go, the recipe-first rule |
| `tools/cmd/quest-keystore/main.go` | the `with` command, the mode-600 copy, the environment list, the input handling |
| `tools/quest_keystore.sh` | the shell wrapper that names `NEVR_QUEST_KEYSTORE_PASS` |
| `justfile` (the signing recipe) | the signing command, which read `--ks-pass env:NEVR_QUEST_KS_PASS` before this ADR |
| Host state, read with `stat` only (no content): the keystore file, its directory | the file is owned by the signing account, mode 660; its directory is owned by root, mode 2770, group write |

## Context

The Quest APK is signed with one persistent key. Its path is in `NEVR_QUEST_KEYSTORE` and its passphrase is in
`NEVR_QUEST_KEYSTORE_PASS`. The passphrase reaches `keytool` and `apksigner` through the environment: `keytool -storepass:env`
and `apksigner --ks-pass env:NEVR_QUEST_KS_PASS`. `tools/cmd/quest-keystore` copies the keystore into a mode-600 file in a
mode-700 directory and runs the signing command with the environment list it is given.

Two things make the variable a problem. First, a fresh clone must build with no variable set in its shell
(AGENTS.md "the fresh clone"; the fresh-clone run of the APK construction tool, which set none). Second, an environment
variable is inherited by every child process, and the passphrase is then present in the environment of every command the
signing step starts.

apksigner documents its passphrase sources as `pass:`, `env:`, `file:` and `stdin` (the apksigner manual,
https://developer.android.com/tools/apksigner, option `--ks-pass`). `file:` names a file that holds the passphrase; it is
not in any process's environment and not in its argument list. keytool documents `-storepass:file` for the same purpose.

## Decision

1. The passphrase is a file beside the keystore, named `<keystore>.pass`. The signing step reads it through
   `apksigner --ks-pass file:<path>` and `keytool -storepass:file <path>`. The passphrase is never an argument and never
   an environment variable of the signing step.
2. The tool refuses the passphrase file unless it is a regular file, its mode has no group or other permission bits
   (mode 0600 or stricter), and its owner is the account that runs the signing step. The refusal names the file and the
   mode it has.
3. `quest-keystore with` copies the passphrase file into its mode-700 directory, as a mode-600 file, and runs the command
   with that copy's path in `NEVR_QUEST_KS_PASS_FILE`. The copy is removed when the command ends, as the keystore copy is.
4. The signing recipes pass `--ks-pass file:$NEVR_QUEST_KS_PASS_FILE`, and leave `--key-pass` out: the passphrase file
   holds one line, and apksigner, given no key password, takes the keystore's password for the key (its own help text).
5. Fallback: `NEVR_QUEST_KEYSTORE_PASS` is still read while any reader of it remains (a `git grep` of the tree is the
   check). When the grep is empty, the piece that empties it removes the fallback in the same change. Until then the
   environment variable works as it does today, and the file takes precedence when both are present.

## Where the file lives, and who owns the directory

The keystore's directory is owned by root (mode 2770, setgid, group write). The keystore file is owned by the signing
account (mode 660). The passphrase file is written once, by a person, beside the keystore; the tool only reads it. The
tool does not check the directory: it checks the file (regular file, no group or other bit, owned by the signing account)
and refuses otherwise, naming the file. The directory's owner and mode are a fact of this host, recorded here so that the
next person does not assume the signing account owns it. The keystore file's own mode (660) is outside this decision: it
is readable by its group, and a separate change would have to narrow it.

## Departures from the apksigner and keytool documentation

- The file is beside the keystore, not in a secret store: the repo has no secret store, and a per-machine path is an input
  (AGENTS.md "Nothing that only one machine has").
- The refusal rule (no group or other bit) is stricter than apksigner's, which reads the file without checking its mode.
- The fallback to the environment variable is a departure from the "no variable" acceptance until the readers are gone.

## Consequences

- A fresh clone that has no passphrase file cannot sign: the signing recipes refuse, naming the file they need. That is the
  intended behaviour; the signed repack is not part of the fresh-clone acceptance until the file exists.
- A passphrase file in the wrong mode is refused, not repaired. The tool never changes a file's mode.

## Plan

1. This ADR (docs only).
2. The file form in `tools/cmd/quest-keystore`: the refusal of a file whose mode or owner is wrong, a test for each
   refusal and for the accepted 0600 file, a test that `with` copies the file to a mode-600 copy and removes it.
3. The signing recipes use `file:`; the fallback stays; a fake apksigner records the argument it received.
4. The fresh-clone check: the signed repack runs with the file present and the variable absent, in an `env -i` shell.
5. The fallback is removed when the `git grep` of the readers is empty, in its own piece.

Each step is its own change with its own test, reviewed on its own.
