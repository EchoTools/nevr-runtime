---
name: standards-audit
description: Use when a section of code (a directory, a component, the files a cutover touches) must be audited against the ADRs, AGENTS.md and docs/standards, when someone asks whether code violates an ADR, an N-rule or a ruling, when two audits of the same code must be compared, or before a cutover or release that promises "no VIOLATES row outside the debt list".
---

# Standards audit

An audit is a run of one Go command over a scope at a rev. Its rules are code (`tools/cmd/standards-audit/catalog.go`
and `scan.go`), so two runs on one rev and scope give the same finding ids and verdicts, and two reports compare with
one command. Nobody writes findings by hand: a violation the command cannot see is a rule to add to the catalog, or a
line under "Not checked" in your answer.

## Steps

1. **Name the scope and the rev.** The scope is one or more repository paths; the rev is a commit (a release tip, a
   branch tip). The rules are read at the same rev unless `-rules-rev` names another (to hold old code to today's rules).
2. **Run it** from the repository root:

   ```sh
   go -C tools run ./cmd/standards-audit run -repo .. -rev <rev> -scope <path>[,<path>...] -agent <your seat> -model <your model id>
   ```

   It prints the report's path and the counts. The report's one place is
   `$XDG_STATE_HOME/nevr-runtime/standards-audit/<rev 12>-<scope key>-<UTC time>.json` (`~/.local/state` when
   `XDG_STATE_HOME` is unset); quote the printed path, never copy the file elsewhere as "the" report.
3. **Compare** with an earlier report of the same scope:

   ```sh
   go -C tools run ./cmd/standards-audit diff <older report> <newer report>
   ```

   One line per finding (`NEW`, `RESOLVED`, `CHANGED` with the old and new verdict, `UNCHANGED`), then
   `new= resolved= changed= unchanged=`. Two runs of one rev and scope print `new=0 resolved=0 changed=0`. A changed
   catalog version is printed first: then a change may be the catalog's, not the tree's.
4. **Read the report, not your memory of the code.** Each finding has its rule (`adr:0034:H1`, `agents:Guardrails:...`,
   `n-rule:N125`, `adr:0051:S1`), verdict (`VIOLATES`, `COMPLIANT`, `UNVERIFIED`), `file:line`, the line as evidence, the
   basis of the verdict, and `live` or `dead` with its basis (an `#ifdef` of a macro nothing defines, a
   `constexpr bool k... = false` gate, a file that says "Not installed in this build"; runtime switches are not
   evaluated). Some rules read the commit that last changed the site's line (git blame at the rev): ADR 0038 covers only
   lines added after its first commit, T1 reads the measurement in that commit's message, and a Quest copy's platform
   reason is read there too; the basis names the commit. `rule_sources` lists every ADR with its `Status:` line, its
   "Finding a violation" items (and `unlabelled_items`, bullets with no id), and which items the catalog checks: an item
   not in `checked_items` was not audited. `reviewed_by_hand` lists those items, the violation items no catalog rule
   decides in their order, and your answer lists them as not checked; the summary's `items_checked` and
   `items_by_hand` total them over every source.
5. **Answer from the report:** its path, the counts, the VIOLATES rows that matter to the question, and "Not checked":
   the ADR items outside `checked_items` that bear on the scope, each with why no rule decides it.
6. **Check `validate`** when a report came from elsewhere: `go -C tools run ./cmd/standards-audit validate <report>`.

## Adding or changing a rule

A violation the catalog misses is fixed in the catalog, in the same branch as the audit that found it:

1. Read the rule's source whole (an ADR says `read: whole`). Cite it by its own id: an ADR's "Finding a violation" item
   (`adr:0038:T1`), else its decision number (`adr:0038:decision-1`); an `AGENTS.md` section and a short name; an N-rule
   id. A ruling with no ADR yet is kind `ruling` with section `no ADR yet (#<the issue that tracks its ADR>)`; when an
   ADR records it, the rule moves to kind `adr` under a new id and the catalog version changes.
2. Write the detector as a predicate over code text (comments and literals are blanked) in `scan.go`, or over the
   commit of the site's line when the rule puts its record there (`decide` in `scanFile`). State the rule as its source
   states it: a detector never adds a condition the rule lacks. A verdict that neither can decide is `UNVERIFIED` with
   the basis saying what a reader must check.
3. Test first in `main_test.go`: a planted line that the rule must refuse, a compliant line it must pass, and the
   mutant proof of each decision line (`mutant-proof`).
4. Add the ADR item to `adrItemsChecked` when the rule decides one; bump `catalogVersion` whenever a rule is added,
   removed or decides differently. Never reuse a rule id.
5. A change to the report's fields is a new schema version: a new `report.schema.json` `$id`, a new `schemaID`, and
   `TestSchemaMatchesTheReportType` green.

## Artifact and consumer

The report (`report.schema.json`, version `nevr-standards-audit/v2`). Consumer: `tools/cmd/standards-audit` itself
(`validate` and `diff` refuse a report that breaks the schema or its invariants; they still read a v1 report by the
rules of v1, which has no `reviewed_by_hand` and no item totals), registered in
`docs/standards/guards.txt` and proven by `just test-tools`. The run log is
`$XDG_STATE_HOME/nevr-runtime/standards-audit.jsonl` (`invoked`, `audited` with the report's path and counts,
`finished`).

## Done when

The report's path is quoted, its counts and the VIOLATES rows asked about are stated, and every item in a source's
`reviewed_by_hand` that bears on the question is named as not checked.

## Proof of the check

`go -C tools test ./cmd/standards-audit`: a planted line of every shape is refused (`TestPlantedViolationsAreFound`), a
compliant file gives no VIOLATES, a moved line keeps its id, two runs on the real tree give identical ids and verdicts,
and a report with an unknown field, a wrong schema, a bad verdict, a repeated id or a summary that does not count its
findings is refused.
