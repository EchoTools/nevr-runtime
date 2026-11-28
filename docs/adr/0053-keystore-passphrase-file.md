---
# atwd read contract
read: whole
read_via: cat docs/adr/0053-keystore-passphrase-file.md
audience: all
areas: [release-packaging]
summary: The Quest keystore passphrase is a mode-0600 file beside the keystore; NEVR_QUEST_KEYSTORE_PASS remains the fallback.
---

# ADR 0053: the Quest signing keystore's passphrase is read from a file, not from an environment variable

Status: accepted for the file form, built (tools/cmd/quest-keystore, the signing recipe in the justfile). NEVR_QUEST_KEYSTORE_PASS stays as the fallback until its last reader is gone (Decision 5).

Moved: `docs/audits/2026-11-27-quest-keystore-host-state.md`.

The Quest APK is signed with one persistent key: NEVR_QUEST_KEYSTORE (path), passphrase NEVR_QUEST_KEYSTORE_PASS, passed as keytool -storepass:env and apksigner --ks-pass env:NEVR_QUEST_KS_PASS.

Reasons: (1) the passphrase is a per-machine input (AGENTS.md "Nothing that only one machine has"): the tool reads it from the file beside the keystore, or from the fallback variable, and refuses, naming both, when neither is there (tools/cmd/quest-keystore/main.go); (2) an environment variable is inherited by every child process, so the passphrase would be in the environment of every command the signing step starts; the file form (apksigner --ks-pass file:) keeps it out.

apksigner --ks-pass accepts pass:, env:, file: and stdin (https://developer.android.com/tools/apksigner); keytool accepts -storepass:file. A file: source is in no process's environment and no argument list.

1. The passphrase is <keystore>.pass beside the keystore, read via apksigner --ks-pass file:<path> and keytool -storepass:file <path>; never an argument, never an environment variable of the signing step (except the fallback, 5).

2. The tool refuses the passphrase file unless it is a regular file, mode 0600 or stricter (no group or other bit), owned by the account that runs the signing step; the refusal names the file and its mode.

3. `quest-keystore with` copies the passphrase file into its mode-700 directory as a mode-600 file, sets NEVR_QUEST_KS_PASS_FILE to the copy's path, and removes the copy when the command ends, as the keystore copy is.

4. The signing recipes pass --ks-pass file:$NEVR_QUEST_KS_PASS_FILE and omit --key-pass: the file holds one line, and apksigner with no key password uses the keystore's password for the key (apksigner help text).

5. Fallback: NEVR_QUEST_KEYSTORE_PASS is read while any reader of it remains (check: git grep of the tree). The file takes precedence when both are present. The change that empties the grep removes the fallback.

The tool only reads the passphrase file; it checks the file (regular, no group or other bit, owned by the signing account), not its directory, and refuses otherwise, naming the file.

The file is beside the keystore, not in a secret store: the repo has no secret store, and a per-machine path is an input (AGENTS.md "Nothing that only one machine has").

The refusal rule is stricter than apksigner, which reads the file without checking its mode.

With no passphrase file and no NEVR_QUEST_KEYSTORE_PASS, signing is refused, naming the file and the fallback variable; with no NEVR_QUEST_KEYSTORE it is refused, naming that variable (tools/cmd/quest-keystore/main.go). That is intended.

A passphrase file in the wrong mode is refused, not repaired; the tool never changes a file's mode.

Acceptance: the signed repack runs with the passphrase file present and NEVR_QUEST_KEYSTORE_PASS unset (NEVR_QUEST_KEYSTORE still set).
