<!-- moved from ADR 0021, lines 271-320 (Q3): extra-rows file format 1: a spec a file author looks up -->
**The extra-rows file, format 1.** One UTF-8 JSON object. Every field below is required, an unknown field at any level is a
refusal, and so is a duplicate key in one object (the patcher reads the file with a parser that sees duplicates). The example
uses invented values.

```json
{
  "format": "nevr-libr15-extra-rows",
  "version": 1,
  "stock_build_id": "b243509c08ce677aeb95fa348016949b3fc45230",
  "rows": [
    {
      "id": "x.example_guard",
      "kind": "word_patch",
      "disasm_va": "0x1500010",
      "words": [
        { "offset": 0, "stock_bytes": "e0031faa", "new_bytes": "1f2003d5" },
        { "offset": 8, "stock_bytes": "00010054", "new_bytes": "1f2003d5" }
      ]
    }
  ]
}
```

- `format` is exactly `nevr-libr15-extra-rows` and `version` is the integer 1. `stock_build_id` is 40 lowercase hex digits and
  must equal the patcher's pinned stock ID: the file is bound to one libr15, and a file for another is refused before any row is
  read.
- A **row is identified by `id`**: `x.` followed by 1 to 62 characters of `[a-z0-9_.]`, unique in the file and never equal to a
  public row's id (public ids do not start with `x.`). Every refusal, report line and log line names the row by `id`.
- `kind` is exactly `word_patch` (the only kind a file may carry). `disasm_va` is the disassembly address of the first word the row
  may touch, as `0x` followed by lowercase hex without leading zeros; the patcher derives the file address with
  `kDisasmBias` (section 1) and the typed value is the only address in the file. It is a multiple of 4.
- `words` holds 1 to 64 entries in strictly increasing `offset` order. `offset` is a JSON integer, a multiple of 4, 0 to 4092, the
  distance in bytes from `disasm_va`. A file holds at most 256 words in all.
- **A word is written as bytes in memory order**: `stock_bytes` and `new_bytes` are each exactly 8 lowercase hex digits, the four
  bytes in the order they stand in the file and in `xxd` or `objdump -s` output, without a prefix. They are not the little-endian
  value of the instruction: the A64 instruction `0xd503201f` (NOP) is `1f2003d5`. The patcher's report prints both forms
  (`stock_bytes` and `stock_word`) for every word, so a reader can compare against a disassembler.
- A row is refused when any `stock_bytes` differs from the stock file at `disasm_va + offset - kDisasmBias` (the message names
  the `id` and the `offset`), when a word lies outside the text segment, when it lies in a byte a public row or another extra row
  also writes, when it lies in the ELF header, the program header table, the section header table or the build-ID note, or in a
  byte the patcher writes itself (the `p_memsz` of the grown segment, the `sh_size` of the section that ends it; the build ID is
  in the note) (the refusal is `protected_region`, naming the `id` and the region), or when `new_bytes` equals `stock_bytes`. A
  public row's site is held to the same rule.
- Build identity: the extra rows are part of the canonical serialisation of section 7, which defines the bytes (the `extra` line,
  then one binary record per row, rows sorted by `disasm_va` and then by `id`), so the build ID does not depend on the file's
  key order, spacing or the order of its rows. `extra_rows_sha256` in the report is the digest of the file's bytes as given.
- Public prose and the file: the file is supplied at build time by whoever builds the variant. It is not committed, and the
  tests use only invented addresses, in a fixture file beside the patcher tests that is the example above made into a file
  for the synthetic ELF of test 9.
