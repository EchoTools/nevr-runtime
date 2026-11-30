# nEVR Runtime Branch, Worktree and Working Practices Standards

The key words "MUST", "MUST NOT", "REQUIRED", "SHALL", "SHALL NOT", "SHOULD", "SHOULD NOT", "RECOMMENDED",
"NOT RECOMMENDED", "MAY", and "OPTIONAL" in this document are to be interpreted as described in BCP 14
([RFC 2119](https://www.rfc-editor.org/rfc/rfc2119), [RFC 8174](https://www.rfc-editor.org/rfc/rfc8174)) when, and only
when, they appear in all capitals, as shown here.

This file is extracted from and contractually part of `AGENTS.md`. Where the two disagree, `AGENTS.md` wins.

## Branch lifecycle (every agent-created branch)

**Whoever creates a branch deletes it.** Nothing else cleans it up.

Every branch an agent creates has a documented deletion point from the moment it exists. A landed branch is scratch: `main` keeps the commits, so never keep one "for reference".

- **One branch per unit of work.** Name it `<seat>/<issue>-<slug>`, or `<seat>/<slug>` for a `docs` change, which has no issue.
- **One command does the fetch, the create, the lock, the description and the ledger row:** `just new-worktree [-base <rev>] <seat>/<slug>`; `-base` names the commit the branch is cut from (default `origin/main`; a release-line worktree passes its release branch, for example `-base release/v6.20.0`, which needs no fetch; the lock reason and the ledger row name that base) (`tools/cmd/new-worktree`; `-purpose <text>` fills the ledger's purpose cell; "Ownership and cleanup" says what the row is). The bullets below say what it does; run them by hand only if it cannot run.
- **Create:** `git fetch origin main && git worktree add --no-track -b <branch> .claude/worktrees/<branch> origin/main`, fetch first, every time: a worktree made from an unfetched `origin/main` starts from wherever the last fetch left it, hours behind. `--no-track` stops the branch inheriting `origin/main` as its upstream, which sends a bare push to main.
- **Declare the end:** `git worktree lock --reason "<seat>: delete when it lands on <base> or is abandoned" .claude/worktrees/<branch>`, with `<base>` the branch's base (`origin/main` by default, as `just new-worktree` writes it).
- **The branch stays local.** Commits in a worktree survive a dead session (rule 5), and a branch on origin could not be rebased at landing. The one push is `main` ("Landing"); a contributor without push access pushes to their fork instead ("For contributors").
- **On landing or abandoning:** the seat that created the branch removes its worktree and deletes the branch in the same turn. `tools/reap_merged.py` is a backstop, not the plan.
- **"Landed" means** the tip is in `origin/main`: `git merge-base --is-ancestor <branch> origin/main` succeeds.
- **Before deleting an unmerged branch,** print its tip SHA, and check `git -C <worktree> status --porcelain` is empty. Uncommitted work is work.
- **Remove a worktree with `just remove-worktree <absolute path>`** (`tools/remove_worktree.py`; `--dry-run` proves and changes nothing; run it from the main checkout or another worktree, never from inside the one it removes). Before it changes anything it refuses when a process has its cwd inside (a shell of your own session included), when anything is uncommitted or ignored beyond build output, when an initialised submodule has uncommitted work or a commit that is on no remote, or when a plain copy under `extern/` (what `just worktree-setup` makes) differs from every checkout that has it (the main checkout, and the build checkout the setup fills from). It runs no `git submodule deinit` and no `--force`, and leaves the shared submodule config as it found it. `tools/reap_merged.py` removes through it. A check that only prints, followed by a removal, is not the check. Before a removal, prove it is redundant: the branch tip
is merged into `origin/main` by ancestry or `git cherry`, or is on a remote, and any run log you need is moved out of the
worktree first. `just remove-worktree` unlocks the worktree and makes the remaining proofs. Never `--force`, never `git submodule deinit`, never a recursive removal of a worktree's `modules`
directory by hand.

**Join the steps of any cleanup (copy, check, delete) with `&&`, or run them under `set -e`; never `;`.** A failed copy or
check stops every delete after it, and a delete is never the step after an unchecked one:

```sh
just remove-worktree <absolute path> && git branch -D <branch>
```

## Continuity

Other agents worked here before this session, and others will after it. Act like it.

- **Search before you build.** The answer probably already exists in the game's disassembly, the project's own git history, or the nakama server source. Before you say a tool, script or source does not exist, read `tools/README.md` (the index of the tools), look in the tool's own directory (`tools/scenario/`, `tools/cmd/`, `tools/internal/`), grep the repo, and name in the claim the scope you searched.
- **The reconstruction is the source of truth.** If the game binary knows something and the reconstruction doesn't, that's a bug in the reconstruction — fix it, don't work around it. Never defer to external collaborators for information that exists in the binary.
- **Use subagents aggressively.** Research questions, codebase searches, and independent investigations should be parallelized across subagents. Other agents work in this repo at the same time. Stop doing sequential searches when you could dispatch five agents at once.
- **Leave the codebase better than you found it.** Every finding gets committed. Every mapping gets documented. Every `unknown_0x*` you identify gets renamed. Future agents should never repeat your work.
- **Don't hand off what you can finish.** Writing a handoff doc is not progress. Finishing the work is progress. A session can end without warning, so what a successor needs is already in commits, the issue and the ledger (rule 5), not in a handoff doc.
- **Measure everything before concluding anything.** One data point is not a finding. If you measure registered component types, also measure loaded component resources. If you compare arena vs combat, compare at every layer — code registration, resource data, runtime state, rendered output. A conclusion from a single measurement is a guess. Cross-validate before declaring anything "critical."
- **Confirmation bias is not acceptable.** When a measurement supports your current theory, that is the moment to look hardest for contradicting evidence. If you're about to write "CRITICAL FINDING" or pivot an entire approach based on one result, stop — find at least one independent measurement that could disprove you. If you can't disprove it, you haven't tried hard enough.

## Working-tree hygiene and commit cadence

- **Keep the pending diff bounded.** Before implementation, record `git status --short` and identify pre-existing user changes. Preserve those changes and never stage them unless explicitly asked. Never discard them (rule 3). At any point, the agent-authored uncommitted diff should cover only the current logical tranche and its tests.
- **Stage intentionally.** Prefer explicit file paths or reviewed hunks. Do not use blanket staging (`git add -A` / `git add .`) in a shared checkout with pre-existing changes. Inspect the staged diff before every commit.
- **Commit before handing work off.** A verified tranche is committed before it is handed over. If implementation is in a separate worktree, commit there, integrate that commit, and remove the worktree only after confirming the changes are safely integrated. Do not leave abandoned dirty worktrees.
- **Close each commit loop.** Follow the commit identity rules in `docs/standards/review-and-landing.md` ("Commit identity"), verify the commit identity immediately, and run the required post-commit checks. If a required check cannot run or fails, report the exact blocker.
- **End-of-turn status.** Report the commit hash for completed work and identify any uncommitted changes as belonging only to the active, unfinished tranche. Do not leave completed work uncommitted without an explicit blocker and a clear recovery step.

## Working practices for every agent

These bind every agent that works here, whatever its model or vendor. Another agent's
worktrees, branches and scratch are theirs; do not touch them without being told to.
Work lands on `main` through "Landing" ("Review, verification and landing"). `<agent>` below is
your seat name, for example `claude-main` or `codex`.

### Ownership and cleanup

- **Keep a ledger.** The file `REAP_LEDGER` names (default `<work root>/LEDGER.md`, which `tools/reap_merged.py` and `just new-worktree` make with its header row when it is absent) is a markdown table
  (artifact, owner, purpose, remove-when) of every worktree, branch, scratch file, stash and issue an agent has made; the owner is your seat name. Add the row in
  the same turn you create the thing. Read the ledger before deleting anything; an item not in it
  is not yours. Each row's `remove-when` is a condition the creator can check, in the form the tool that writes the row
  uses: a worktree or branch row names its base and ends "when it lands on <base> or is abandoned" (`just new-worktree`,
  `tools/cmd/new-worktree/main.go`); any other row ends at a commit that landed (its sha), a run's stop (its exit line in
  the run's own log), or a date. `owner decides` is allowed only for an artifact the owner keeps (the install, a source, or
  a credential the owner gave), and the row names the decision.
- **A hold has an end.** A hold put by an owner, a coordinator or a peer is written in each ledger row it covers, with the
  decision it waits for. A hold never keeps alive an artifact whose own `remove-when` is met. A hold that names no decision
  is reported to the owner, and the seat asks what it waits for.
- **A seat removes what its rows name, once the row's end is met,** by the holding-directory method below. It needs no
  further word from the owner, a peer or a coordinator. The owner's word is needed only for a row marked `owner decides`,
  or for an artifact the seat did not create. Removing a copy whose source remains is recoverable; the source is never touched.
- **Worktrees say whose they are.** Create and lock one as "Branch lifecycle" says, then
  `git config branch.<branch>.description "<the lock reason>"`.
- **Scratch is per agent.** Files you create by hand go under `<work root>/<agent>/`;
  files the repo's own tools write at the work root stay where they are. When you are done,
  delete what you created, not into the user's trash, in one of two ways: move each finished item, by its exact
  path, into a new holding directory under your own scratch root (`<work root>/<seat>/to-delete-<n>/`), list it,
  then remove that literal path with `rm -r -- <holding dir>`, the one sanctioned recursive removal; or write one `rm` per exact absolute path into a
  script (`set -eu`, no globs), read it back, check each path is yours under the work root, then run it. Never
  another recursive removal (`rm -r`, `-R`, `-rf`, `-fr`, `find ... -delete`), including a chained last step: a
  rerun removes whatever the path names then (#2270). Never delete a directory another agent may still be working
  in. A run's logs and evidence are kept until their end (next bullet). Never `rm` anything inside a shared folder, and never delete by pattern across it.
- **Everything in the work root has a named end.** The work root is `$NEVR_RUNTIME_WORK_ROOT`, else the per-user cache
  root `$XDG_CACHE_HOME/nevr-runtime-work` (`$HOME/.cache/nevr-runtime-work` when `XDG_CACHE_HOME` is unset or is not an absolute path; a checkout
  whose work root is elsewhere sets the variable): the default scratch location of every seat and every tool. Every file or directory a seat
  creates there has a named end when it is made: a game copy ends when its test ends; a run's output ends when the commit
  citing it lands, unless the commit keeps it as evidence. The creator removes it, by exact path, the turn that end
  comes. A seat's summary lists what it has live there, each item with its end condition. Each directory directly
  under the root carries a `README.md` saying what it is for, whose it is and when it is removed; a tool that makes
  one writes it (`tools/lib/work_root.sh`, `tools/work_root.py`).
- **Ownership is proven, never inferred.** Remove a worktree, branch or scratch path only when your ledger row
  (the ledger above) names it. A name that looks like yours, or a location under your scratch
  directory, is not proof: another seat's live worktree can sit there. Anything you cannot prove is another
  seat's; leave it and ask its owner.
- **Remove a worktree only after proving it is redundant** ("Branch lifecycle" gives the proofs and the command). Afterwards
  delete the branch locally (and on origin, if it was ever pushed there) and update the ledger row.
- **Disk.** Check `df -h /` before starting a worktree build, keep one build tree per agent, and
  remove it when its branch lands.

### Git

- **Branches are cut with `--no-track`; `main` is pushed only by "Landing"** (`docs/standards/review-and-landing.md`, the one home of the push, its refspec and the `git ls-remote` record before and after it); read the `->` line of every push.
- **Update with `git fetch` and `git rebase origin/main` on the unpushed branch** ("Landing"), never `git pull` and never a merge of `main` into the branch: a merge commit would land on `main` with a subject that is not a Conventional Commit.
- **A contributor's fork branch is fetched with `git fetch --no-tags <fork-url> <branch>`.** Fetching a fork into the shared clone (a named remote, or a refspec that stores refs) brings the fork's tags, and a local tag that is not on origin makes the release preflight refuse (#1463). To land it, `git worktree add --no-track -b <seat>/<issue>-<slug> .claude/worktrees/<seat>/<issue>-<slug> FETCH_HEAD`, then the quick check, the review and "Landing" as for any branch.
- **Do not rewrite pushed history.** No rebase, amend, squash or force-push of anything that is on origin, no squash merge ever, and never a force-push of `main`. Fix a pushed mistake with a new commit.
- **Branches start from `origin/main`.** Do not base a branch on another feature branch.
- **Report a mistake the moment you see it,** with the command and its output.
