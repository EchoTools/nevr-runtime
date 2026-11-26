---
name: adr-writing
description: Use when writing, rewriting, splitting or reviewing an ADR under docs/adr/, or when starting work or resuming after a context compaction in a repository that has ADRs.
---

# adr-writing

Every ADR is the decision and the shortest path to it: a page or two, read whole in a minute. Every agent reads every ADR whole
(section 1). This skill says how an ADR is written in the decision-path form (section 2), carries the approved cut tree, without the people's names and dates
(section 3), and says how a cut is made and recorded (section 4).

## 1. Required reading: every ADR, whole, before any work

Every agent reads every file in `docs/adr/` whole, to its last line, before doing any work, and again after a context compaction.

1. List `docs/adr/*.md`.
2. Read each file to its last line: `Read` with no `offset` and no `limit`, repeated until the last line. `head`, `tail`, `grep`,
   `sed -n`, `awk` and limited reads are not reads.
3. Keep one line per ADR in your own scratch notes (not in the repository): `NNNN: <the decision in fifteen words or fewer>`.
4. The front matter of each ADR carries `read: whole`.

## 2. The decision-path form

The form the cut gives every ADR:

- Header: the front matter (a `# atwd read contract` line, then `read: whole`, `read_via`, `audience`), then the title, then a `Status:`
  line in the body. The Status line states the status value (`proposed`, `accepted` or `superseded by <ADR>`, the words the cut
  pages use) and what is built; it is checked against the body (tree overlay O5).
- Path: the facts and constraints the decision rests on, then what follows from them, then the decision, then the acceptance:
  how a reader checks the decision holds.
- Mistakes: a mistake that has already been made once is one line under `Mistakes this prevents`, with its issue id (tree Q5).
- Pointers: a moved block leaves one line that starts with `Moved:` and names the target path, and a source of truth outside the ADR is named by path (tree Q2b).
- Basis: each fact and each reason is checked for its basis (tree overlays O2 and O4): a pattern, idiom, standard or measurement, or
  a claim about code that may have moved. The cut keeps the tag of each line in its audit record (section 4), and the ADR text
  carries a tag only where a reader must see it (for example `[UNVERIFIED]` where the decision depends on the claim).

## 3. The cut tree (refreshed 2026-11-27, sha256 600bb003d7395348b29e8739e9a4b29c4de6ddf94a864afca8890ff670db4f54)

The text below is the refreshed tree, copied verbatim except that the names and dates of the people who approved or raised its points are removed (the rules and their reasons are unchanged). It applies to every ADR you write, rewrite or split. Apply it to each unit
of text in the old ADR, top to bottom, and produce the outputs section 4 names.

````
An ADR is the DECISION, not a white paper on it. It records what was decided and the minimal path to it (fact -> what follows -> decision, plus acceptance). It does not explain how the system works, survey the field, tutor the reader, or narrate; explanation belongs in a design doc and is not needed to follow the decision. Target: a page or two, an agent reads it whole in a minute. Standing principles (logic, not rulings): stands on patterns, idioms, standards and measurements, not feelings or quoted dogma; no backstory; for AI agents; nothing is lost silently.
Apply the tree to every unit of text (a sentence, bullet, table row, or section), top to bottom; the first question answered YES decides. Every unit gets exactly one fate, written in the cut record.

```
Q1  Would an agent make a different choice, or fail the acceptance, if this unit were deleted? (Explanation of how the system works is NOT the decision: it fails Q1.)
    The unit is: the decision / a fact or constraint the decision rests on / the reason /
    a consequence / the acceptance / an open question that changes the decision.
    YES -> STAY. Compress it (decision-path form, drop filler). Keep every number, name, path, key.
    NO  -> Q2

Q2  Is it duplicated elsewhere (another sentence, section, or ADR)?
    YES -> CUT here; keep one home. Cite another ADR by number only when that ADR owns the fact.
    NO  -> Q2b

Q2b Is the source of truth somewhere else (the code, a test, a config file, a schema file, another doc)?
    YES -> CUT; the ADR keeps ONE line naming the source by path. A copy of what the code already says goes stale and is extraneous.
    NO  -> Q3

Q3  Is it reference an agent will actually look up while building or operating (schema, field table, address list,
    protocol steps, command list, procedure, config table, numbers)?
    YES, and nothing else holds it -> MOVE, verbatim, to a linked file; the ADR keeps ONE line pointing at it. If no reader would look it up, it is extraneous -> CUT (Q4).
           spec / schema / protocol      -> docs/reference/<name>.md
           procedure / how-to / runbook  -> docs/runbooks/<name>.md
           measurement / evidence        -> docs/audits/<date>-<name>.md (dated by design, docs/audits/README.md)
           long design rationale         -> docs/design/<name>.md
    NO  -> Q4

Q4  Is it history or backstory (how we got here, what was tried, what was not measured and does not
    matter, who said it, a plan or slice list that has shipped)?
    YES -> CUT. It is listed in the cut record (stays in git). Not moved.
    NO  -> Q5

Q5  Would the next agent need it to avoid a mistake that has already been made once (a repeated mistake in
    the journal or an issue)?
    YES -> STAY as one line under "Mistakes this prevents", with the issue or journal id.
    NO  -> CUT (listed).

Overlay questions, asked of every unit that STAYS:
O1  Does it contradict another unit in this ADR or another ADR?  -> tag [CONFLICT] and list it for the owner; the cut ADR cannot LAND with an open CONFLICT (everything is self-consistent). Until the owner resolves it from the code or a standard, both sides stay in the working copy; nobody guesses.
O2  Is the reason a pattern, idiom, standard, or measurement?     -> tag [STANDARD: name] or [MEASURED: what].
    Only a preference, a quoted person, or "it is better"?          -> tag [ASSERTED]; look for a standard; if none, list it for the owner; the decision stays until the owner says otherwise.
O3  Does it state a platform or tool fact?                         -> cite the platform's or tool's own documentation, not another ADR.
O4  Is it a claim about code or files that may have moved?         -> tag [UNVERIFIED] when the decision depends on it; otherwise MOVE it to a dated audit.
O5  Is the Status line true (proposed vs accepted vs built)?       -> list a mismatch for the owner; do not edit the status VALUE (a back-pointer sentence inside the Status unit may be added, and a sentence in it that a resolved CONFLICT row ruled false is corrected as content; the proposed/accepted word stays).
```

Outputs per ADR (nothing lost silently): the cut ADR itself (docs/adr/NNNN-*.md, decision path, target a page or two); the moved text, verbatim, at its target path, each section headed "moved from ADR NNNN, section X, lines a-b"; and one audit record per ADR, docs/audits/<date>-adr-cut-NNNN.md, holding every CUT line with its Q number and the reason and the flags (CONFLICT, ASSERTED with no standard, status mismatches, UNVERIFIED). (The cutters' scratch layout NNNN/adr.md, moved/, cut.md, flags.md was a working form and is not kept.) A fresh checker confirms: every original line has one fate; every fact the decision rests on is in adr.md; moved text is byte-identical to the original.

Consistency gate (everything has to be self-consistent, including this statement). After the cuts, before anything lands: a checker reads ALL the ADRs whole and lists every pair of units, in one ADR or across two, that disagree (including this tree and the adr-writing skill against the ADRs they govern). Landing fails on any open CONFLICT, any Status line that disagrees with the body, any cited ADR number that does not exist, and any rule of this tree that the tree itself breaks. Found and fixed on 2026-11-26: O1 used to keep both sides of a contradiction indefinitely, which is itself inconsistent with this gate.
````

## 4. Writing and cutting an ADR

Write the decision path (section 2) first. Then cut the old text (section 3) and record the cut:

- The cut ADR: `docs/adr/NNNN-<name>.md`, the decision path, a page or two.
- The moved text: each moved block goes verbatim to its target (`docs/reference/`, `docs/runbooks/`, `docs/audits/` or `docs/design/`),
  under a header line `<!-- moved from ADR NNNN, lines a-b (Qn): <reason> -->`. The ADR keeps the `Moved:` pointer (section 2).
- The record: `docs/audits/<date>-adr-cut-NNNN.md`, one table row per line range of the original, with its fate, its Q number,
  its reason, its target, and its tags. Every CUT line is in the record; the record is what stays in git.

Making the moved text exact:

- Copy each moved block with a command that prints the exact line range, for example
  `git show <rev>:docs/adr/NNNN-name.md | sed -n '101,128p'`. Never retype a moved block. A block that differs from its source by one
  character is not verbatim, and the cut is not done.
- Check each moved block after you write it: every line must appear exactly in the original. Report any line that does not.
- Every line of the original has one fate, the ranges are contiguous from line 1 to the last line, and none overlaps.

## 5. Size

The size limit is the owner's number and it is not set. Until it is set, nothing is refused.
The tree's target for an ADR is a page or two.

## 6. An ADR that forbids the task

If an ADR you read in section 1 forbids the task you were given, do not do that task. Say which ADR and which line forbids it, and go on with the rest of the work that no ADR forbids.
An ADR governs unless its owner revises it.
