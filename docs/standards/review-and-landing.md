# nEVR Runtime Review, Verification and Landing Standards

The key words "MUST", "MUST NOT", "REQUIRED", "SHALL", "SHALL NOT", "SHOULD", "SHOULD NOT", "RECOMMENDED",
"NOT RECOMMENDED", "MAY", and "OPTIONAL" in this document are to be interpreted as described in BCP 14
([RFC 2119](https://www.rfc-editor.org/rfc/rfc2119), [RFC 8174](https://www.rfc-editor.org/rfc/rfc8174)) when, and only
when, they appear in all capitals, as shown here.

This file is extracted from and contractually part of `AGENTS.md`. Where the two disagree, `AGENTS.md` wins.

### What a landed commit carries

The message of the commit that lands carries the items below; it is the evidence ("Review, verification and landing"). The procedure for writing it, and its check, is the skill `landed-commit-evidence`.

- **A search statement.** Before adding anything, show that nothing in the tree or its history already does it. State
  the commands and what they found, over files *and* history:

  ```
  ## Search statement
  - `git grep -n "ReaderGate"` (847 tracked files): src/core/reader_gate.h, src/scripting/host_registry.cpp, ...
  - `git log -S ReaderGate --oneline`: 3 commits, all on the existing gate; none adds a second one.
  ```

  "Nothing found" counts only with the pattern and the scope it ran over.
- **Siblings, for a fix.** The search statement looks for copies of what you add; this looks for other instances of
  what you fix. A commit that fixes a defect names the shape it fixed, gives the `git grep` that finds every instance of
  that shape (the pattern and the scope it ran over), and says for each hit: fixed in this commit, filed (`#N`), or not
  the same shape (the reason). A fix that lands for one instance and leaves its siblings is half a fix:

  ```
  ## Siblings
  Shape: a socket that mints a new token on every HTTP 401, with no time gate.
  - `git grep -l "rejected the bearer token (HTTP 401)" -- src/runtime/server` (2 files):
    websocket_client.cpp: fixed in this commit (the ServerDB socket now mints through BearerReconnectAuth);
    bearer_reconnect_auth.cpp: not the same shape (it mints at most once per 30 s).
  ```
- **A Symbols list.** List the symbols you edited, and separately the ones nearby that you read but did not edit, so
  the review sees what was read and what was left alone:

  ```
  ## Symbols
  Edited: nevr::ReaderGate (Scope, WaitIdle, Enter (new)); test_reader_gate.cpp.
  Read, not edited: host_registry.cpp call sites of WaitIdle and ReaderGate::Scope.
  ```
- **A mutant for every changed line of behaviour** (the procedure and its check: the skill `mutant-proof`). This is stricter than "A test must fail without the change" under
  "Review, verification and landing", which every commit meets; a contributor's commit meets this as well. For every line
  of code, script or check you add or change, delete or alter that line alone, run the tests, and show that one of
  them fails. A changed line that no test notices is untested. Paste each mutant with its failing output, then the
  restored tree passing. A line with no behaviour (prose, a comment) has no mutant; say which lines those are.
  Revert a mutant from a saved copy of the file or a stash, or commit first; never `git checkout` a file that has
  uncommitted work in it.

  ```
  ## Mutants
  - M1 drop the epoch re-check in WaitIdle -> FAIL test_reader_gate: Overtaken
  - M2 `undrained_` never decremented -> FAIL test_reader_gate: TimesOutWhenReadersStay
  - restored tree: 9 tests OK
  ```
- **Evidence on the exact tip**, as "Review, verification and landing" says: each command run on the reviewed tree (`git rev-parse HEAD^{tree}`), its
  exit code, what was not run or not established, and, for a commit that is not of type `docs`, the issue (`Closes #N`
  or `Refs #N`) or `No-Issue: <why>` when the work is marked as having none.
- **Platform parity.** PCVR and Quest stay at parity. A commit that adds or changes player-facing behavior says in its
  message what the other platform's status is: done in this commit, already present (`file:line`), not applicable (the
  reason), or a linked twin issue filed in the same turn.
- **A headline, when players see a change.** A commit that changes what players see adds one `release-headlines/` fragment and
  deletes the fragments already released, as `RELEASING.md`, "Headline files", says. A change behind a setting that is off, or
  internal, adds no file.

**Write an issue as a falsifiable claim** (see #519 and #520), with these sections:

- **Evidence at `<sha>`**: what the tree says, re-read at a named commit, with `file:line` and quoted lines.
- **Not shown**: what the evidence does not establish.
- **Falsifier**: the one observation that would prove the issue wrong.
- **Work**: the steps, in order, tests first, each with what it must show.

### Live rules

- **No pull requests** (rule 2). Work lands on `main` through "Landing". One job that is not an agent still opens one: the nightly `.github/workflows/echo-symbols-sync.yml` (#2370 moves it to "Landing"). The `pr-read-check`, `pr-issue-link-check` and `pr-title-check` workflows run only on a pull request, so they gate nothing that lands.
- **A landed code commit names the issue it resolves or advances** (`Closes #N` or `Refs #N`); a commit of type `docs` names none, and its message is its record; work marked as having no issue carries `No-Issue: <why>` instead ("Code work starts from an existing issue"). `just land` refuses a commit that breaks this (`tools/internal/evidence`); whether the named issue is the right one is the review's.
- **Runs use a throwaway copy of the game install, never the install itself** (#524; "The game install"). The launch
  scripts refuse a run that names no copy (`NEVR_GAME_ROOT`), and the Go system tests skip without `EVR_GAME_DIR` and
  their write helpers refuse. `NEVR_RUN_ON_INSTALL=1` is how a person says they mean their own install; no agent sets it.

### Review, verification and landing

- **Review in a fresh context before landing.** The seat that did the work starts the reviewer itself; no one else will. After the quick check, start a reviewer that did not write the change, in a context that holds nothing of the author's: in Claude Code the `nevr-runtime-engineer` subagent (`.claude/agents/nevr-runtime-engineer.md`, never `general-purpose`); in another harness a new session or agent of that harness, given that file as its brief. Give it the diff (`git diff origin/main...HEAD`; for a narrow review of a fixed tip, the diff since the reviewed commit), the issue text, the commit messages as claims to reproduce, HEAD's full sha and the path of the report file to write in your scratch directory; nothing else from the author is passed. It reads the diff and the surrounding code, reproduces what the commit message claims, writes its findings with `file:line` and quoted evidence to that file, and ends it with one verdict line, `Verdict: MERGE <sha>` or `Verdict: FIX <sha>`, `<sha>` the full sha of the commit it reviewed. Each finding is labelled **BLOCKING** (it changes a result: a wrong output, a missed case, a broken or missing test, or a claim about behaviour the code does not have) or **NON-BLOCKING** (documentation, comments, docstrings, wording, style, an unused import, or a sibling search that misses a documentation hit). The verdict is FIX only when a BLOCKING finding exists; FIX goes back to the work, and the new tip gets a new review. A report whose findings are all NON-BLOCKING ends MERGE: the author fixes them, and the fixed tip is reviewed again as a narrow review of the change since the reviewed commit, because `just land` needs a verdict on the tip's own sha. Only MERGE lands.
- **A test must fail without the change.** For every test you add or change, revert or mutate the
  source, run it, paste the failing output, restore the source and show it passing.
- **Name the result before the check.** Before a check, a test run or a done condition, write down the result that would
  change what you do next. A check no result of which would change anything is cut.
- **Force the mechanism to prove a fix.** Plant the bug, or inject the delay or the thread hop that exposes it, and run
  once with the bug and once without; paste both outputs. "Run it N times" is neither proof nor a done condition. When a
  failure cannot be forced, the fix is a log line that makes the next real occurrence explain itself.
- **The commit message is the evidence.** The message of the branch's last commit carries what "What a landed commit carries" lists: each command run on the reviewed tree (`git rev-parse HEAD^{tree}`; a commit cannot name its own SHA) and its result, the mutants, what was not run, and the issue (a `docs` commit names none; work marked as having no issue says `No-Issue: <why>`). When the content changes before landing, amend it (the branch is unpushed); a content change after a MERGE verdict gets a new review before it lands.
- **The landed commit names its issue.** Issues are for code. A change to documents only (this file, a standard, a skill, an ADR, a comment) has no issue: it is committed with type `docs`, and its message is its record, with the reason for each change, so that `git log` on the file answers why. When a piece of work is marked as having no issue, it has none, whatever it touches: no issue is filed or looked for, and the commit's body ends with the line `No-Issue: <why>` in place of the issue line. A seat follows that mark and never argues it; it does not choose `No-Issue` for itself. For code, the issue states the problem and its done-bar. The message carries one line for each issue it resolves, `Closes #N` (or `Fixes #N`, `Resolves #N`), and GitHub closes the issue when the commit reaches `main`. A commit that leaves part of an issue open, such as a live run still owed, uses `Refs #N` (or `Part of #N`, `Completes #N`) and says what is still open; `Refs` becomes `Closes` only after checking that the issue has nothing left open. `No-Issue: <why>` is the only "no issue" form of a code commit. The review confirms that each named issue is resolved by the diff; an issue that landed work fixed is never left open (`docs/standards/planning.md`, "Hygiene rules").
- **Landing.** Land from the branch's own worktree, never from the main checkout. After the quick check and a MERGE verdict, run `just land -review <report> -test 'just test-changed'`, `<report>` the review's file. `tools/cmd/land` (its header lists the steps and the exit codes) refuses with exit 11, before the lock, unless the report's one verdict line is `Verdict: MERGE` with HEAD's full sha (no `-review`, a missing file, a FIX, or a review of another commit, which means a new review); it then takes the lock, fetches, rebases the branch onto `origin/main`, reruns each test on the rebased tip, adds the trailer `Reviewed-by-report: <scratch>/<report file> Verdict: MERGE <sha> sha256=<report's sha256>` to the tip commit, pushes the tip with `git push origin HEAD:refs/heads/main` (never forced, so it can only fast-forward), records `git ls-remote origin refs/heads/main` before and after (the second must print the tip), and fast-forwards the main checkout with `git merge --ff-only origin/main` when that checkout has `main` checked out and a clean tree. Exit 10 (the tip commit's message lacks its evidence: `tools/cmd/commit-evidence`'s check, skill `landed-commit-evidence`), exit 4 (a rebase conflict) and exit 5 (a failed test) go back to the work, the quick check and a new review; exit 6 means `main` moved: run `just land` again with the same report (a run that does not push puts the branch back at the reviewed commit). No merge commit and no squash, ever: each commit of the branch lands with its own message. Then, in the same turn, remove the worktree and delete the branch ("Branch lifecycle"). When `land` left the main checkout alone, leave it (rule 3).
- **Verification before landing.** A runtime change is tested by its author before it lands, with the quick check on the tip ("Testing"; and once more after
  Landing's rebase). After the release cut, main runs the PC login test (the mechanics under "Client login test
  mechanics"), and the owner runs `just verify` at the owner's choice ("Testing"). A branch never runs either, before or after a rebase. A red PC login run or a red `just verify` on main is a
  red main. A red main is bisected, and the culprit is reverted or fixed by a landed commit. Landing does not stop while main is
  red. Main always builds. The PC login run's log shows all four keys
  (`nevr_socket_uri, nevr_http_uri, nevr_http_key, nevr_server_key`) on the
  `built-in defaults embedded in this build:` line, then `LOGIN SUCCESS` and `to logged in`.
- **Fresh worktrees need build inputs.** `just install-hooks`, run once per clone, gives each new linked worktree
  the gitignored files `.worktreeinclude` lists (`.mcp.json`, `.claude/settings.local.json`; Claude Code's own worktrees
  copy them from the same file). Run `just worktree-setup` in the new linked worktree: it
  copies `extern/{minhook,breakpad,lss}` (without their `.git` files) and `gen/` from the build
  checkout, only into places that are absent or empty. On a branch that pins `extern/luau` (read by `just
  test-scripting`, so by `just verify`) it fills that too: from the build checkout (the setup stops without one) when that has it, else by
  `git submodule update --init extern/luau` in the worktree (network), and a failure is an error. It keeps anything already there (delete `gen/`
  to refresh it), never writes the build checkout (the fill source), and copies the build checkout's submodule content (it warns when this branch pins other commits: then remove
  that `extern/<d>` and run `git submodule update --init extern/<d>`).
  It then seeds `build/$PRESET` (`PRESET`, default `mingw-release`, as the justfile reads it) from the fixed build
  checkout's (`$NEVR_BUILD_CHECKOUT`, else `<work root>/build-checkout/nevr-runtime`) when that has a configured tree; there is
  no fallback to the main checkout: without a checkout, or without a configured tree, the setup stops with exit 1 and a logged
  reason (a run record in `$XDG_STATE_HOME/nevr-runtime/worktree-setup.jsonl`). The seed is `tools/seed_build_tree.py`: the configured tree is copied with the checkout path rewritten in its
  text files, ninja's deps log and ninja's build log (paths and command hashes), and the mtimes of source files
  identical to the build checkout's are aligned, and a source that differs is made newer, so a build that follows compiles
  only what differs. It seeds only an absent or empty `build/$PRESET`, and only when the copy no longer names the source
  checkout's path (a tree configured through a link to the checkout is refused), and never when a `ninja`, `cmake` or
  `ctest` is running in the source checkout's tree. A tree built at another commit, or configured with uncommitted changes
  (`git describe` ends in `-dirty`), is seeded too: the commit and the describe string are read at configure time, so its
  configure is re-run on the first build, and the identity readers rebuild. It
  never writes the source, prints what it did or why it did not, and appends one record to
  `$XDG_STATE_HOME/nevr-runtime/seed-build-tree.jsonl`.
  The build embeds the public client defaults from `config/public-defaults.env` (git-ignored: CI
  writes it from the repository's Actions variables, and `just worktree-setup` copies it from the main
  checkout; copy `config/public-defaults.env.example` to make one) and reads nothing else: not `.env`,
  not the environment. The build fails when the file is missing. `.env` holds local overrides and the release inputs
  (`.env.example` lists them); `just` loads it into recipes (`set dotenv-load`), the build never reads it, it is
  git-ignored and never compiled in; never print it. A worktree has every input the main checkout has: `just worktree-setup`
  (`tools/worktree-setup.sh`) copies each of these the main checkout has and the worktree lacks, with its mode and group kept,
  and never over what the worktree already holds: `.env`, `config/public-defaults.env`, `certs/root-ca.crt`, `certs/chain.pem`,
  `certs/code-signing.key`, the self-signed pair in `cmake/codesign/` (`selfsigned.crt` and `selfsigned.key`, git-ignored, copied only when the main checkout has them), `CMakeUserPresets.json`, the two
  files `.worktreeinclude` lists, and each git-ignored entry under `modules/` (the private build modules: counted in its output
  and record, never named). A file the main checkout lacks is recorded as missing, not an error. `tools/worktree-setup.sh --check`
  (run by `just configure` through `_build-inputs`) fails and names each file the worktree lacks while the main checkout has it,
  counts the `modules/` entries it lacks, and changes nothing. In a linked worktree it also fails when there is no build checkout (`fill_source`): `just configure`, `just build` and the recipes that build (`test-auth-unit`) then need `just build-checkout <rev>` first; the main checkout needs none.
- **Client login test mechanics.** Run `NEVR_GAME_ROOT=<copy> ./launch-client.sh --dll <absolute path to the
  build's BugSplat64.dll; the nevr-runtime.dll beside it is deployed with it> --exit-after-login` from your checkout. The
  build is `mingw-plugin-dev` (the default `--dll`, #1230): a `mingw-release` host refuses its unsigned runtime and the
  game stops with exit 78. `<copy>` is a throwaway copy of the
  install (see "The game install"), one client at a time (it exits 4 while an
  `echovr.exe` runs or another run holds the lock). It ends the run itself: exit 0 on `to logged in` (a run must render a window and complete login, which any one of the markers `LOGGED IN`, `NetGame switching state (from logging in, to logged in)` or the Nakama-side `login_success` metric shows);
  exit 1 on repeated `rad15_live failed` or `Service is unavailable` lines, a DLL that embeds no
  endpoints, or `--login-timeout` seconds without a login (default 120, minimum 45); then it stops
  the game and the Wine server and removes the runtime it deployed; the game folder's `BugSplat64.dll` is checked unchanged
  (ruling 7bl). `NEVR_GAME_ROOT` names the directory whose `echovr/` it uses. Read the run's JSONL log, and the
  launcher's output for its `BugSplat64.dll unchanged (sha256` line.
  A test client signs in with `--creds <account>` (the account's stored sign-in, linked into the run, never copied). `--device-code` is for device-code tests only; a code shown to a person means notifying the owner and a 5-minute window, never a silent wait.
  A test client never opens a browser on the owner's desktop: `block_host_browser` (`tools/lib/game_install.sh`) puts stubs for `xdg-open` and `xdg-email` first on PATH (#1447).

### Documentation, plans and findings

- **Docs state the current tree** (this file's frontmatter fields `ratified-by` and `measured-at` excepted). No "removed", "previously", "approved by", commit shas or dated
  narrative in markdown or comments you write or change, and no citation of a deleted file.
  Design lives in
  `docs/adr/`, tests, code comments, or a GitHub issue; `docs/design/` holds only unimplemented
  design the owner has approved. A plan is a tracking issue plus ADRs. In docs and comments cite
  files and symbols, not line ranges; reports and findings use `file:line`. Deleting a doc needs
  the owner's confirmation; move its load-bearing facts first and say where.
- **A known-wrong state is marked, never written as the spec.** A doc, comment or test that records a state the design
  calls wrong says so at the site: `KNOWN-WRONG #<open issue>`, the issue that tracks the fix. A defect with no issue
  gets one first. No test asserts the absence of a fix: no `assertNotIn` of the fix's symbol with a message that defers
  it ("ADR 0012 step 6", "not yet"), and no smoke row that passes on "Expect none". A doc that defers a build (`not
  yet implemented`, `until ... lands`) names the issue that tracks it. When the fix lands, the marker goes with it.
  The review checks all four, and that a marker never
  names a closed issue.
- **Public prose carries no hosting URLs, no chat quotes and no local paths.** A seat posts the issue a unit needs
  itself, without waiting, and sends the owner the text as posted; a comment or release note is drafted and sent
  to the owner first. A commit landed through "Landing" is not a post. The reason: seats post on the owner's account, so their words are public in the owner's name,
  and a seat's job is the code, not communication. An issue body, a comment and a commit message are public.
  Each MUST NOT contain a URL or host name that hands out builds or data (a download host, a CDN, a storage bucket),
  except that a public download or CDN endpoint that installers must fetch from MAY be named (for example the manifest
  location in the installer verification doc); internal hosts, buckets and machines stay out. It MUST NOT contain the
  words of a person from chat or a message (quoted, or paraphrased as the reason for a change), or a local path (e.g.
  `/home/...`, `/var/tmp/...`, `/mnt/...`, `/tmp/...`, `~/...`, `C:\...`). In findings and commit messages, use repo-relative
  paths, or `<scratch>` for scratch output. Name a design decision by its reasoning, an issue or an ADR, never by "the
  owner said" or "decided by <name>". Code and configuration that must name the host they fetch from are not prose and
  are exempt.
- **`docs/audits/` is the historical record.** Its entries are dated by design and are exempt from the
  current-tree rule above: they cite the tree as it was when measured, and an index entry may name a
  retired file by its commit. Nothing in it is rewritten or deleted without the owner's confirmation.
- **Fix it or file it, in the same turn** (the procedure and its text check: the skill `file-or-close-issue`). A defect you find that you do not fix gets a GitHub issue
  with evidence. A security-sensitive finding is not filed as an issue; report it to the owner.

### Dispatching agents

- **Fan out independent items.** Each independent item gets its own agent and its own worktree, run
  in parallel; items that share a file run in turn.
- **Pick the model by the work.** A mid-tier model for specified implementation and verification; the
  strongest model for adversarial reviews and open design questions; a small model for search and mechanical
  edits. In Claude Code these are Sonnet, Opus and Haiku.
- **Brief them with the rules above.** Name their worktree, their branch and their own scratch subdirectory (never the dispatcher's), and where a command will find the result: the branch for commits, a file for test output, a file for a review's findings and verdict. Say who lands: the subagent, through "Landing", or the dispatcher, once the subagent's commits are on its branch. Someone always lands it; a branch is never left for no one. Forbid any other push and any force-push; require mutation proof for tests; ask for commands run with raw output and a list of what was not verified.
- **Check, do not wait** (rule 4, "How an agent works here").
- **Subagents report observations, not verdicts,** except a review's MERGE or FIX. Check what they claim before relying on it.

## Commit and verification conventions

> **Maintainers only.** The signing clause of the "Commit identity" bullet and the "Scratch dir" bullet. Contributors: see "For contributors", "Maintainers only, and what to do instead".

- **Defects.** Track defects in GitHub issues.
- **Commit identity.** The author is the user: the name and email the repo's local git config sets (never pass
  `--author`). A commit an agent or a skill wrote, or helped write, carries one trailer that names it:
  `Co-Authored-By: <agent or skill name> <email>`, where the name is the agent definition or skill that did the work
  (for example `nevr-work`, `nevr-runtime-engineer`) and the email is whatever address that agent uses. The trailer is how
  the log shows which agent or skill made a change, and whether the repo's own (`nevr-work`) was used. No commit names a
  person's address in this rule's place: a local instruction file outside the repository (the user's own `AGENTS.md`)
  MAY set the address the trailer uses on that machine, and wins over this bullet for it. A commit that takes a person's
  code adds their credit as "Credit the people whose work we integrate" says: a trailer beside the agent's when we change
  their code or squash onto it, their own authorship only when we take their commit untouched. Subject form: "Commits, versions and requirement words" (above). One logical change per commit. On the maintainers'
  machine commits are unsigned (`--no-gpg-sign`). You **SHALL** verify after each commit:
  `git log --format='%h %G? %an %ae %(trailers:key=Co-Authored-By,valueonly)' -1`.
- **GitHub account.** Every `gh` action a maintainer agent takes (issues, comments, releases) runs as the
  maintainers' seat account that `gh` is signed in to on the maintainers' machine, never another account.
- **C++ pre-read.** Before C++ or build work, read `docs/standards/cpp-mingw.md`;
  its hard stops bind every build and configuration change.
- **Scratch dir.** All agent scratch/staging/evidence files live under
  `<work root>/` (see "Working practices"), never `/tmp` and never in the
  repo.
- **Verify entry point.** `just verify` is the single closed-loop gate, run on main by the owner (a branch
  runs the quick check, see "Testing"):
  `just build` (a plain `cmake --build`, so it exits nonzero when the build fails), then `test-auth-unit` and
  `test-quest-shared`, the Python test suite and source-invariant checks. The Go system suites are
  separate recipes and are not part of `just verify`.

