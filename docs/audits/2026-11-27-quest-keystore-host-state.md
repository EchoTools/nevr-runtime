<!-- moved from ADR 0053, lines 15-16 (Q3): Host-state measurement (stat of the keystore file and directory): evidence, not decision; dated audit. -->
| Host state, read with `stat` only (no content): the keystore file, its directory | the file is owned by the signing account, mode 660; its directory is owned by root, mode 2770, group write |


<!-- moved from ADR 0053, lines 49-52 (Q3): Host fact (directory root 2770 setgid, keystore 660 owned by signing account; passphrase file written once by a person): evidence of this host, dated audit. -->
## Where the file lives, and who owns the directory

The keystore's directory is owned by root (mode 2770, setgid, group write). The keystore file is owned by the signing
account (mode 660). The passphrase file is written once, by a person, beside the keystore; the tool only reads it. The

<!-- moved from ADR 0053, lines 55-57 (Q3): Why the host fact is recorded and that the keystore's own 660 mode is outside this decision: evidence and an out-of-scope note, dated audit with the host fact. -->
next person does not assume the signing account owns it. The keystore file's own mode (660) is outside this decision: it
is readable by its group, and a separate change would have to narrow it.
