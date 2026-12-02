#!/bin/bash
# merge-fold for one queued piece (skill merge-fold, sections 1-8).
# Usage: fold.sh <batch N> <tip sha> <verdict file> <foreman mailbox>
# The release line is release/v6.20.0 unless FOLD_RELEASE_BRANCH names another (this fleet's is main, so a fold here is
# run with FOLD_RELEASE_BRANCH=main).
# Stops at the first red gate and leaves the batch worktree in place as evidence (invariant 6).
# Local only: never a push, never just land, fast-forward only (invariant 1).
set -u
# Machine inputs: the work root (NEVR_RUNTIME_WORK_ROOT, else $XDG_CACHE_HOME/nevr-runtime-work, else $HOME/.cache/nevr-runtime-work) and the release
# worktree (the one with release/v6.20.0 checked out). The optional FOLD_NOTIFY names a notifier run as
# <notifier> <mailbox> <message>; unset, nothing is sent. FOLD_NOTIFY_TO adds mailboxes (space-separated) to the foreman.
# The work root is tools/lib/work_root.sh's, the one shell definition of the rule, read from this script's own tree
# (<tree>/.claude/skills/merge-fold/fold.sh), not from the tree of the directory it is started in. Sourcing it names the
# root in NEVR_RUNTIME_WORK_ROOT, or leaves that empty after saying why on stderr; the reason is not repeated here.
WORK_ROOT_LIB=$(dirname "$(dirname "$(dirname "$(dirname "$(readlink -f "$0")")")")")/tools/lib/work_root.sh
[ -f "$WORK_ROOT_LIB" ] || { echo "fold.sh: $WORK_ROOT_LIB is missing, so the work root cannot be named" >&2; exit 2; }
W=$(. "$WORK_ROOT_LIB" && printf '%s' "$NEVR_RUNTIME_WORK_ROOT")
[ -n "$W" ] || exit 2
# The batch is seeded from a checkout that has built mingw-release. Without one, worktree-setup refuses (`the worktree is
# not built cold`) and the fold dies before its first gate, which reads like a fault in the piece (2026-12-01). The seed is
# named here, and refused here, rather than discovered halfway through.
SEED_CHECKOUT=${NEVR_BUILD_CHECKOUT:-$W/build-checkout/nevr-runtime}
[ -f "$SEED_CHECKOUT/build/mingw-release/.ninja_log" ] || {
  echo "fold.sh: the seed checkout $SEED_CHECKOUT has no build/mingw-release/.ninja_log; set NEVR_BUILD_CHECKOUT to a checkout that has built mingw-release" >&2
  exit 2
}
export NEVR_BUILD_CHECKOUT=$SEED_CHECKOUT
REL_BRANCH=${FOLD_RELEASE_BRANCH:-release/v6.20.0}
REL=$(git worktree list --porcelain | awk -v b="refs/heads/$REL_BRANCH" '/^worktree /{w=substr($0,10)} $0=="branch "b {print w}')
[ -n "$REL" ] || { echo "fold.sh: no worktree has $REL_BRANCH checked out" >&2; exit 2; }
# Single source: the procedure runs only from the release worktree's copy, so its records name the copy that ran.
SELF=$(readlink -f "$0")
case "$SELF" in "$(readlink -f "$REL")"/*) ;;
  *) echo "fold.sh: run the copy in the release worktree ($REL/.claude/skills/merge-fold/fold.sh), not $SELF" >&2; exit 2 ;;
esac
[ $# -eq 4 ] || { echo "usage: fold.sh <batch N> <tip sha> <verdict file> <foreman mailbox>" >&2; exit 2; }
N=$1; TIPARG=$2; VF=$3; FOREMAN=$4
# Every run keeps its own records (a ruling of the PM seat, after the batch 212 and 213 evals): run K writes into
# batches/<N>/run-<K>/, the first K with no such directory, and no run writes into an earlier run's files.
K=1; while [ -e "$W/batches/$N/run-$K" ]; do K=$((K+1)); done
D=$W/batches/$N/run-$K
B=$W/worktrees/nevr-runtime-merge-handler/batch-$N
BR=batch/v6.20.0/$N
LOG=$D/fold.log
mkdir -p "$D"
# Every line carries its UTC time, and `timed` records a stage's exit and wall time as one line: a fold's cost is then read
# from its own log instead of being remembered. Neither changes what a gate runs.
say() { printf '[%s] %s\n' "$(date -u +%H:%M:%S)" "$*" | tee -a "$LOG"; }
timed() { # timed <label> <output file> <command...>
  local label=$1 out=$2 t0 t1 rc
  shift 2
  t0=$(date +%s%N); "$@" > "$out" 2>&1; rc=$?; t1=$(date +%s%N)
  say "$label=$rc ($(( (t1 - t0) / 1000000 )) ms)"
  return $rc
}
# The test gates of a fold are waived: a reviewed piece folds without a test run (the merge rule; the test gates cannot run
# before the cutover). Unset, FOLD_RUN_TESTS leaves the go, pytest and native test gates unrun, each recorded WAIVED;
# commit-evidence, go-tools, the mingw build of a CODE piece and the fast-forward still run. FOLD_RUN_TESTS=1 runs the gates.
RUN_TESTS=${FOLD_RUN_TESTS:-0}
case "$RUN_TESTS" in
  0) TEST_NOTE=waived ;;
  1) TEST_NOTE=run ;;
  *) echo "fold.sh: FOLD_RUN_TESTS must be 0 or 1, not '$RUN_TESTS'" >&2; exit 2 ;;
esac
SCRIPT_BLOB=$(git -C "$REL" hash-object "$SELF")
SKILL_BLOB=$(git -C "$REL" hash-object "$REL/.claude/skills/merge-fold/SKILL.md")
REL_START=$(git -C "$REL" rev-parse HEAD)
say "script: $SELF (blob $SCRIPT_BLOB); skill: $REL/.claude/skills/merge-fold/SKILL.md (blob $SKILL_BLOB); release tip at start: $REL_START"
BK_MADE=0
red() {
  say "RED: $*"; echo "RED: $*" > "$D/RESULT.txt"
  if [ "$BK_MADE" = 1 ]; then
    if git -C "$REL" branch -D "$BK" >> "$LOG" 2>&1; then
      say "lifecycle: this batch's backup $BK deleted (batch aborted)"
      sed -i "\#^| $BK |# s#| [^|]* |\$#| REMOVED (batch $N aborted, backup deleted) |#" "$W/LEDGER.md"
    else
      say "WARN: this batch's backup $BK could not be deleted; delete it by hand"
    fi
  fi
  exit 1
}

# piece_class <changed paths, one per line> [ref]: the change class. DOCS: markdown, docs/ and the skills folder, but not its
# scripts. TOOLS: Go under tools/, tools/go.mod, tools/go.sum, the justfile, the map rows under tools/test_map/ (only the Go
# tools read them, and no compiled input names them), the scripts of the skills folder (the fold's own scripts compile
# nothing), and Python or shell under tools/ that no build file names. A tools script that a CMakeLists.txt, a *.cmake file
# or CMakePresets.json names at ref (a generator, a stamp) is a build input and is CODE: the class is read from what the build
# reads, with no list. CODE: any other path, and an empty set (the safe default). A set is DOCS when all of it is DOCS, and
# TOOLS when all of it is DOCS or TOOLS and some of it is TOOLS.
piece_class() {
  local p b any=0 any_tools=0 ref=${2:-}
  while IFS= read -r p; do
    [ -n "$p" ] || continue
    any=1
    if [[ ( $p =~ ^docs/ && ! $p =~ \.sh$ ) || $p =~ \.md$ || ( $p =~ ^\.claude/skills/ && ! $p =~ \.sh$ ) ]]; then
      :
    elif [[ $p == .claude/skills/merge-fold/fold.sh ]]; then
      # The fold script is CODE, not TOOLS (the coordinator's ruling after the 2026-12-01 unit that could not prove the
      # build path): a change to the gate is a change to what every fold depends on, and its own fold must run the build.
      echo CODE; return
    elif [[ $p =~ ^\.claude/skills/.*\.sh$ || $p =~ ^tools/test_map/ || $p =~ ^tools/([^/]+/)*[^/]+\.go$ || $p =~ ^tools/go\.(mod|sum)$ || $p == justfile ]]; then
      any_tools=1
    elif [[ $p =~ ^tools/([^/]+/)*[^/]+\.(py|sh)$ && -n "$ref" ]]; then
      b=$(basename "$p")
      if git -C "$REL" grep -q -F -e "$b" "$ref" -- 'CMakeLists.txt' '*CMakeLists.txt' '*.cmake' 'CMakePresets.json' >/dev/null 2>&1; then
        echo CODE; return
      fi
      any_tools=1
    else
      echo CODE; return
    fi
  done <<< "$1"
  if [ "$any" = 0 ]; then echo CODE; return; fi
  if [ "$any_tools" = 1 ]; then echo TOOLS; else echo DOCS; fi
}

TIP=$(git -C "$REL" rev-parse --verify --quiet "$TIPARG^{commit}") || red "tip $TIPARG does not resolve"
PREV=$(git -C "$REL" rev-parse "$REL_BRANCH")
say "== batch $N: piece tip $TIP; release tip before $PREV"

# 1. the review file: one verdict line, equal to the piece
nv=$(grep -c '^Verdict:' "$VF")
[ "$nv" = 1 ] || red "verdict file $VF has $nv Verdict lines"
grep -qx "Verdict: MERGE $TIP" "$VF" || red "verdict line is not 'Verdict: MERGE $TIP'"
say "verdict: $(grep '^Verdict:' "$VF") ($VF)"
# BEGIN new_commits
# The commits of the piece that the release line does not hold yet, oldest first. git cherry marks a commit whose patch is
# already on the release line "-": a stacked piece's parent, folded by its own batch, has another sha, so it is left out.
# Messages go to stderr: the caller captures stdout.
new_commits() {
  local rel=$1 prev=$2 tip=$3 cherry revs merges first mark sha out="" skipped=""
  local -A fresh=()
  cherry=$(git -C "$rel" cherry "$prev" "$tip") || { say "git cherry failed" >&2; return 2; }
  revs=$(git -C "$rel" rev-list --reverse "$prev..$tip") || { say "rev-list failed" >&2; return 2; }
  merges=$(git -C "$rel" rev-list --merges "$prev..$tip") || { say "rev-list failed" >&2; return 2; }
  if [ -n "$merges" ]; then first=${merges%%$'\n'*}; say "the piece holds a merge commit (${first:0:9}); the fold replays no merge" >&2; return 3; fi
  while read -r mark sha; do
    [ -n "$sha" ] || continue
    if [ "$mark" = "+" ]; then fresh[$sha]=1; else skipped+="${sha:0:9} "; fi
  done <<< "$cherry"
  while read -r sha; do
    [ -n "$sha" ] || continue
    if [ -n "${fresh[$sha]:-}" ]; then out+="$sha"$'\n'; fi
  done <<< "$revs"
  if [ -n "$skipped" ]; then say "already on the release line, not replayed: $skipped" >&2; fi
  out=${out%$'\n'}
  if [ -z "$out" ]; then say "every commit of the tip is already on the release line: nothing to fold" >&2; return 1; fi
  printf '%s\n' "$out"
}
# END new_commits
COMMITS=$(new_commits "$REL" "$PREV" "$TIP") || red "no commit of the piece can be replayed (see the lines above)"
mapfile -t ORIG <<< "$COMMITS"
say "piece commits, oldest first: ${ORIG[*]}"
EARLY_CLASS=$(piece_class "$(git -C "$REL" diff --no-renames --name-only "$PREV...$TIP")" "$PREV")
say "change class of the piece: $EARLY_CLASS"

# 2. batch worktree, lock, description, ledger row, worktree setup
if [ "${FOLD_RESUME:-0}" = 1 ]; then
  say "FOLD_RESUME=1: batch $N was created and its replay done by hand (row-file union); steps 2 and 3 skipped"
  cd "$B" || red "cd $B failed"
else
[ -e "$B" ] && red "$B already exists"
git -C "$REL" show-ref --verify --quiet "refs/heads/$BR" && red "branch $BR already exists"
git -C "$REL" worktree add --no-track -b "$BR" "$B" "$REL_BRANCH" >> "$LOG" 2>&1 || red "worktree add failed"
REASON="nevr-runtime-merge-handler: batch $N, delete when folded or when red evidence is filed"
git -C "$REL" worktree lock --reason "$REASON" "$B" >> "$LOG" 2>&1 || red "worktree lock failed"
git -C "$REL" config "branch.$BR.description" "$REASON"
printf '%s\n' "| $B (branch $BR) | nevr-runtime-merge-handler | v6.20.0 batch $N: queued piece ${TIP:0:9} (MERGE verified) replayed onto ${PREV:0:9} for the fold; locked | delete when folded or when red evidence is filed |" >> "$W/LEDGER.md"
cd "$B" || red "cd $B failed"
# The seed copies trees from the build checkout, so the checkout moves to the release base first. A checkout behind the base
# gives a seed whose "made newer" count holds the base's own changes, not the piece's, and a seed that is not the base's tree
# (eval check 2, batches 217 and 221). The move is the checkout's own sync; it refuses a dirty checkout, and the fold stops.
just build-checkout "$PREV" > "$D/build-checkout-seed.txt" 2>&1; bc=$?; say "build-checkout to the release base ${PREV:0:9} before the seed: exit $bc"
[ "$bc" = 0 ] || red "build-checkout ${PREV:0:9} exit $bc (the seed would come from a checkout behind the base; see build-checkout-seed.txt)"
# DOCS gets --gen-extern: its only gate that reads the inputs is doc-paths, which reads gen/ and extern/ (batch 219 went red
# when the setup was skipped altogether). CODE and TOOLS keep the full setup: a TOOLS plan selects pytest files that read
# build/mingw-release/bin and skip without it (test_pe_version_info BuiltFilesTest), and a skip would fold a red as green.
if [ "$EARLY_CLASS" = DOCS ]; then
  tools/worktree-setup.sh --gen-extern > "$D/worktree-setup.txt" 2>&1; rc=$?; say "worktree-setup=$rc (--gen-extern: class DOCS reads gen/ and extern/ only)"
else
  just worktree-setup > "$D/worktree-setup.txt" 2>&1; rc=$?; say "worktree-setup=$rc (full: class $EARLY_CLASS)"
fi
[ $rc = 0 ] || red "worktree-setup exit $rc"
fi

# 3. replay the piece, oldest commit first
if [ "${FOLD_RESUME:-0}" != 1 ] && ! git -c rerere.enabled=false -c core.commentChar=';' cherry-pick -x "${ORIG[@]}" > "$D/cherry-pick.txt" 2>&1; then
  cat "$D/cherry-pick.txt" >> "$LOG"
  git status --porcelain >> "$LOG"
  red "cherry-pick stopped; $B is left mid-pick for resolution under invariant 5"
fi
mapfile -t NEW < <(git rev-list --reverse "$PREV..HEAD")
say "replayed as: ${NEW[*]}"
[ "${#NEW[@]}" = "${#ORIG[@]}" ] || red "replayed ${#NEW[@]} commits, the piece has ${#ORIG[@]}"
pid() { git show --format= "$1" -- . | git patch-id --stable | cut -d' ' -f1; }
pidcode() { git show --format= "$1" -- . ':(exclude)tools/test_map' | git patch-id --stable | cut -d' ' -f1; }
for k in "${!ORIG[@]}"; do
  p1=$(pid "${ORIG[$k]}"); p2=$(pid "${NEW[$k]}")
  if [ "$p1" = "$p2" ]; then
    say "patch-id ${ORIG[$k]:0:9} $p1 | batch ${NEW[$k]:0:9} $p2 EQUAL"
  else
    c1=$(pidcode "${ORIG[$k]}"); c2=$(pidcode "${NEW[$k]}")
    say "patch-id ${ORIG[$k]:0:9} $p1 | batch ${NEW[$k]:0:9} $p2 differs; code-only $c1 | $c2"
    [ "$c1" = "$c2" ] || red "code-only patch-id differs at commit ${ORIG[$k]:0:9}"
    say "  the difference is in tools/test_map only (row-file union, batch 178 resolver); code-only EQUAL"
  fi
done

# 4. gate, in the batch worktree. The change class comes from the paths the batch changes (CH):
#    DOCS, TOOLS and CODE: piece_class (above) decides; the replay must have the piece's class.
CH=$(git diff --no-renames --name-only "$PREV" HEAD)
CLASS=$(piece_class "$CH" "$PREV")
say "change class: $CLASS ($(echo "$CH" | grep -c .) changed paths)"
[ "$CLASS" = "$EARLY_CLASS" ] || red "the class of the replay ($CLASS) differs from the piece ($EARLY_CLASS)"

# One go build of the tools per fold: the recipe builds them here, and every later step uses those binaries.
just go-tools > "$D/go-tools.txt" 2>&1; rc=$?; say "go-tools=$rc (the fold's one go build of the tools)"
[ $rc = 0 ] || red "go-tools exit $rc"
build/go-tools/commit-evidence -rev HEAD > "$D/commit-evidence.txt" 2>&1; rc=$?
say "commit-evidence=$rc $(tail -1 "$D/commit-evidence.txt")"
[ $rc = 0 ] || red "commit-evidence exit $rc"
# The Quest config test is compiled by the Android build alone; no PC or host target builds it, so a member the tree changes
# can rot there unbuilt (the 2026-12-01 break sat on main from 867f754c9 to 05acf02b4). The host syntax compile is about half
# a second and needs no NDK.
timed quest-config-syntax "$D/quest-config-syntax.txt" just quest-config-syntax; rc=$?
say "quest-config-syntax tail: $(tail -1 "$D/quest-config-syntax.txt")"
[ $rc = 0 ] || red "quest-config-syntax exit $rc"
if [ "$RUN_TESTS" = 1 ]; then
timed gate-b "$D/gate-b.txt" build/go-tools/build-gate go -C tools test -count=1 ./cmd/test-map ./internal/testmap ./internal/policy ./cmd/one-home ./internal/buildgate ./cmd/build-gate ./internal/combatwiring ./cmd/standards-audit ./internal/treetests ./internal/questwiring ./internal/logwiring ./internal/afkdefaulton; rc=$?
say "gate-b detail: $(grep -c '^ok' "$D/gate-b.txt") ok lines, $(grep -c 'FAIL' "$D/gate-b.txt") FAIL lines"
[ $rc = 0 ] || red "gate b exit $rc"
grep -q 'in neither files' "$D/gate-b.txt" && red "an uncovered tracked file (gate b)"
else
  say "gate-b: WAIVED (go test of the twelve tools packages and the map coverage check not run; FOLD_RUN_TESTS unset)"
fi

# TOOLS: the changed Go packages are built and tested (go help test: a package's tests run once per invocation).
if [ "$CLASS" = TOOLS ]; then
  mapfile -t PKGS_ALL < <(echo "$CH" | grep '\.go$' | sed 's#^tools/##' | xargs -r -n1 dirname | sort -u | sed 's#^#./#')
  PKGS=()
  for p in "${PKGS_ALL[@]}"; do [ -d "tools/${p#./}" ] && PKGS+=("$p"); done
  if [ "${#PKGS[@]}" -gt 0 ] && [ "$RUN_TESTS" != 1 ]; then say "changed Go packages (${PKGS[*]}): WAIVED (not run; FOLD_RUN_TESTS unset)"; fi
  if [ "${#PKGS[@]}" -gt 0 ] && [ "$RUN_TESTS" = 1 ]; then
    build/go-tools/build-gate go -C tools test -count=1 "${PKGS[@]}" > "$D/changed-packages.txt" 2>&1; rc=$?
    say "changed Go packages (${PKGS[*]}): exit $rc"
    [ $rc = 0 ] || red "changed Go packages exit $rc"
  fi
fi

# The plan. test-changed -n is a dry run: it runs nothing, so it is recorded as NOT RUN, never as a pass.
build/go-tools/test-changed -n > "$D/test-changed-plan.txt" 2>&1; prc=$?
PL=$(grep 'in this order:' "$D/test-changed-plan.txt" | tail -1)
SEL=${PL#*in this order: }
say "plan: NOT RUN (a dry run, exit $prc); selected: ${SEL:-<no in-this-order line>}"
[ -n "$PL" ] || say "plan: NOT RUN, no ids selected (test-changed -n exit $prc); the class gate still runs"
# go_scope <package>: the package directory and the tools packages it imports, followed through their imports, read as text at
# PREV and at HEAD (so a package the piece deletes is in the scope too). A go: id is accepted as pre-existing only when the piece
# changes none of them: the ruling's "the files that id selects or imports".
go_scope() {
  local pkg=$1 d f t
  local -A seen=()
  local -a todo=("tools/$pkg") out=()
  while [ "${#todo[@]}" -gt 0 ]; do
    d=${todo[0]}; todo=("${todo[@]:1}")
    if [ -n "${seen[$d]:-}" ]; then continue; fi
    seen[$d]=1
    out+=("$d")
    while IFS= read -r t; do
      todo+=("${t#EchoTools/nevr-runtime/}")
    done < <( while IFS= read -r f; do { git show "$PREV:$f" 2>/dev/null; cat "$f" 2>/dev/null; }; done < <( { git ls-tree -r --name-only "$PREV" -- "$d"; git ls-files -- "$d"; } | grep -E '\.go$' | sort -u ) | grep -oE 'EchoTools/nevr-runtime/tools/[A-Za-z0-9_./-]+' | sort -u )
  done
  printf '%s\n' "${out[@]}" tools/go.mod tools/go.sum
}
# known_base_red <plan id> <piece exit>: 0 when a plan id that failed on the piece is pre-existing on the release base, 1 when
# it is a red from the piece. The ruling (batch 213, round 2) covers the plan ids that have a runner here: go: and pytest:.
# Each is accepted only when all the checks hold, and each is recorded in fold.log:
#   a. (go: only) the piece's diff is empty for every file the id selects or imports: the package directory, the tools
#      packages it imports (go_scope), tools/go.mod and tools/go.sum;
#   b. the same id exits non-zero in the release worktree at the release tip before the fast-forward;
#   c. each side names at least one failing test, and the names are identical (go: "--- FAIL" lines; pytest: the
#      "_ name _" failure headers). A collection error is not a test failure: it is refused, on either side.
# For pytest ids the two evidence checks (b and c) are the rule; no scope analysis is done for them (PM steer, batch 213
# round 2): a piece that changes a test's behaviour changes its names or its exit.
# Any other id (native-unit, the scanners, gtest) is not covered and stays red. The list is not kept by hand.
known_base_red() {
  local id=$1 rc=$2 kind key base_rc pn bn name_pat
  local -a scope=()
  case "$id" in
    go:*)
      kind=go
      key=$(echo "${id#go:}" | tr '/' '~')
      mapfile -t scope < <(go_scope "${id#go:}")
      name_pat='--- FAIL'
      ;;
    pytest:*)
      kind=pytest
      key=${id#pytest:}
      name_pat='^_+ .* _+$'
      ;;
    *) return 1 ;;
  esac
  if [ "$kind" = go ]; then
    if [ "${#scope[@]}" = 0 ]; then say "plan id $id exit $rc: no file in its scope; not a pre-existing red"; return 1; fi
    if [ -n "$(git diff --name-only "$PREV" HEAD -- "${scope[@]}")" ]; then
      say "plan id $id exit $rc: the piece changes a file the id selects or imports ($(git diff --name-only "$PREV" HEAD -- "${scope[@]}" | tr '\n' ' ')): a red from the piece"; return 1
    fi
  fi
  case "$kind" in
    go)
      [ -x "$REL/build/go-tools/build-gate" ] || (cd "$REL" && just go-tools > /dev/null 2>&1) || { say "plan id $id: the release base's gate could not be built"; return 1; }
      ( cd "$REL" && build/go-tools/build-gate go -C tools test -count=1 "./${id#go:}" ) > "$D/base-$key.txt" 2>&1; base_rc=$? ;;
    pytest)
      ( cd "$REL" && build/go-tools/build-gate python3 tools/run_tool_tests.py "tools/tests/$key.py" ) > "$D/base-$key.txt" 2>&1; base_rc=$? ;;
  esac
  say "plan id $id: exit $base_rc on the release base $PREV (run in $REL; $D/base-$key.txt)"
  [ "$base_rc" != 0 ] || { say "plan id $id: exit $rc on the piece and passes on the base, so the piece broke it"; return 1; }
  if grep -q 'ERROR collecting' "$D/plan-$key.txt" "$D/base-$key.txt" 2>/dev/null; then
    say "plan id $id: a collection error on the piece or the base: not a test failure this rule covers, a red"; return 1
  fi
  # The rule covers test failures only: a build, vet or timeout failure names no test, and two empty name lists would compare
  # equal, so each side must name at least one failing test.
  pn=$(grep -cE -- "$name_pat" "$D/plan-$key.txt" || true); bn=$(grep -cE -- "$name_pat" "$D/base-$key.txt" || true)
  if [ "${pn:-0}" = 0 ] || [ "${bn:-0}" = 0 ]; then
    say "plan id $id: no failing test name on the piece ($pn) or on the base ($bn): not a test failure this rule covers, a red"; return 1
  fi
  if [ "$kind" = go ]; then
    names() { grep -E -- "$name_pat" "$1" | sed 's/ (.*//' | sort; }
  else
    names() { grep -E -- "$name_pat" "$1" | sort; }
  fi
  if ! diff <(names "$D/plan-$key.txt") <(names "$D/base-$key.txt") > "$D/base-diff-$key.txt"; then
    say "plan id $id: the failing tests on the piece differ from the base's (see $D/base-diff-$key.txt): a red from the piece"; return 1
  fi
  say "plan id $id: PRE-EXISTING on $PREV, recorded and not blocking: the same $pn failing test names on the piece and the base (in $D/plan-$key.txt and $D/base-$key.txt); the piece's diff is empty for ${scope[*]}"
  return 0
}
# The most test files one runner call takes (issue #2893). A fold-side bound, not the runner's: tools/run_tool_tests.py has no
# file-count cap, and a list of every test file runs the whole suite, so a chunk must stay short of that.
FOLD_PYTEST_CHUNK=20
# pytest_chunks <test paths...>: the paths in chunks of at most FOLD_PYTEST_CHUNK, one chunk per line, the paths
# space-separated. It reads no value from the runner.
pytest_chunks() {
  local max="$FOLD_PYTEST_CHUNK" n=0 chunk="" f
  for f in "$@"; do
    if [ "$n" = "$max" ]; then echo "$chunk"; chunk=""; n=0; fi
    chunk="${chunk:+$chunk }$f"; n=$((n+1))
  done
  [ -z "$chunk" ] || echo "$chunk"
}
# The CODE build runs before the plan's ids (a ruling after batch 225): a build-reading test (pytest or go) then reads the
# piece's own configure, not the tree the setup seeded. A DOCS or TOOLS batch skips it, as before.
if [ "$CLASS" = CODE ]; then
  # A fresh tree, and any tree configured without BUILD_TESTING, has no test target: `just build` would then compile none of
  # them and a fold that adds or breaks one passes green. Configure them in before the build; `just build`'s own configure
  # keeps the cached value.
  ct0=$(date +%s%N); just configure-tests > "$D/configure-tests.txt" 2>&1; crc=$?; ct1=$(date +%s%N)
  say "configure-tests=$crc ($(( (ct1 - ct0) / 1000000 )) ms; BUILD_TESTING=ON so the build has every test target)"
  [ $crc = 0 ] || red "configure-tests exit $crc"
  bt0=$(date +%s%N); { printf '\n=== pass %s ===\n' "$(date -u +%H:%M:%S)"; just build; } >> "$D/build.txt" 2>&1; rc=$?; bt1=$(date +%s%N)
say "build=$rc ($(( (bt1 - bt0) / 1000000 )) ms; forced at every CODE fold; every pass of this run is kept in its build.txt)"
say "ccache in force: $(ccache -p 2>/dev/null | grep -E ' (max_size|base_dir|hash_dir) = ' | sed 's/^(.*) //' | tr -s ' ' | tr '\n' ';')"
  [ $rc = 0 ] || red "build exit $rc"
else
  say "build: skipped ($CLASS change: no mingw compile)"
fi

# The selected pytest files run in chunks (issue #2893): one runner invocation per chunk. A chunk that exits 0 gives each of its
# ids exit 0 in the record; a chunk that does not is re-run file by file in the loop, so each id keeps its own exit and output.
declare -A PT_CHUNK_RC=()
if [ "$CLASS" != DOCS ] && [ "$RUN_TESTS" = 1 ]; then
  PT_FILES=()
  for id in $SEL; do case "$id" in pytest:*) [ -f "tools/tests/${id#pytest:}.py" ] && PT_FILES+=("tools/tests/${id#pytest:}.py") ;; esac; done
  chunks=$(pytest_chunks "${PT_FILES[@]}") || red "pytest_chunks failed"
  k=0
  while IFS= read -r chunk; do
    [ -n "$chunk" ] || continue
    k=$((k+1))
    build/go-tools/build-gate python3 tools/run_tool_tests.py $chunk > "$D/pytest-chunk-$k.txt" 2>&1; crc=$?
    say "pytest chunk $k: $(echo $chunk | wc -w) files, exit $crc (one runner invocation)"
    for f in $chunk; do PT_CHUNK_RC[$f]=$crc; done
  done <<< "$chunks"
fi
for id in $SEL; do
  if [ "$RUN_TESTS" != 1 ] && [ "$CLASS" != DOCS ] && [[ "$id" == go:* || "$id" == pytest:* ]]; then
    say "plan id $id: WAIVED (not run; FOLD_RUN_TESTS unset)"; continue
  fi
  case "$id" in
    build)
      if [ "$CLASS" = CODE ]; then say "plan id build: run in step e (forced at every fold)"
      else say "plan id build: skipped ($CLASS change: no mingw compile)"; fi ;;
    gtest:*)
      say "plan id $id: NOT RUN in the fold (a Wine GTest; the branch's own quick check runs it)" ;;
    doc-paths)
      # The verifier's own FAIL lines are waived only when each is named, exactly, in tools/doc-paths-waiver.txt (cmd/doc-paths-gate).
      # A new FAIL line, or an unlisted pre-existing one, stops the fold. There is no flag that skips this.
      timed doc-paths "$D/doc-paths.txt" python3 tools/verify_doc_paths.py; rc=$?
      if [ $rc != 0 ]; then
        # go -C tools changes directory, so both paths are made absolute first.
        go -C tools run ./cmd/doc-paths-gate -rc "$rc" -in "$(realpath "$D/doc-paths.txt")" -waiver "$(realpath tools/doc-paths-waiver.txt)" > "$D/doc-paths-gate.txt" 2>&1; grc=$?
        say "doc-paths-gate=$grc (verifier exit $rc; waiver tools/doc-paths-waiver.txt; output $D/doc-paths-gate.txt)"
        [ $grc = 0 ] || red "doc-paths: unwaived FAIL line(s), see $D/doc-paths-gate.txt"
      fi ;;
    go:cmd/one-home)
      if [ "$RUN_TESTS" = 1 ]; then say "plan id go:cmd/one-home: covered by gate b"
      else say "plan id go:cmd/one-home: WAIVED (gate b not run; FOLD_RUN_TESTS unset)"; fi ;;
    go:*)
      if [ "$CLASS" = DOCS ]; then say "plan id $id: skipped (DOCS: only the doc scanners run)"
      else
        build/go-tools/build-gate go -C tools test -count=1 "./${id#go:}" > "$D/plan-$(echo "${id#go:}" | tr '/' '~').txt" 2>&1; rc=$?
        say "plan id $id: exit $rc"
        if [ $rc != 0 ] && ! known_base_red "$id" "$rc"; then red "plan id $id exit $rc"; fi
      fi ;;
    pytest:*)
      if [ "$CLASS" != DOCS ] && [ -f "tools/tests/${id#pytest:}.py" ]; then
        if [ "${PT_CHUNK_RC[tools/tests/${id#pytest:}.py]:-x}" = 0 ]; then
          say "plan id $id: exit 0 (its chunk passed in one runner invocation)"
        else
        build/go-tools/build-gate python3 tools/run_tool_tests.py "tools/tests/${id#pytest:}.py" > "$D/plan-${id#pytest:}.txt" 2>&1; rc=$?
        say "plan id $id: exit $rc"
        if [ $rc != 0 ] && ! known_base_red "$id" "$rc"; then red "plan id $id exit $rc"; fi
        fi
      elif [ "$CLASS" != DOCS ]; then say "plan id $id: NOT RUN in the fold (no tools/tests/${id#pytest:}.py; no runner in this procedure yet)"
      else say "plan id $id: skipped (DOCS change: not a doc scanner or a Go package)"; fi ;;
    host-seams|pe-contract)
      say "plan id $id: NOT RUN in the fold (a scanner that reads the built DLLs; no runner in this procedure yet)" ;;
    log-rules|agents-imports|crash-ingest-vet)
      say "plan id $id: NOT RUN in the fold (no runner in this procedure yet; the branch's quick check runs it)" ;;
    *) say "plan id $id: NOT RUN in the fold (no runner in this procedure yet)" ;;
  esac
done

if [ "$CLASS" = CODE ] && [ "$RUN_TESTS" != 1 ]; then
  NATIVE_RC=waived; S0=waived; SN=waived
  say "native-unit: WAIVED (test-native-unit not run; FOLD_RUN_TESTS unset)"
elif [ "$CLASS" = CODE ]; then
  NAT_FROM=$(( $(wc -l 2>/dev/null < "$D/smoke-native-unit.txt" || echo 0) + 1 ))
{ printf '\n=== pass %s ===\n' "$(date -u +%H:%M:%S)"; env -u DISPLAY -u WAYLAND_DISPLAY just test-native-unit; } >> "$D/smoke-native-unit.txt" 2>&1; rc=$?
  NATIVE_RC=$rc
  S0=$(tail -n +"$NAT_FROM" "$D/smoke-native-unit.txt" | grep -cE '^test-native-unit: [^ ]+ exit=0$' || true)
  SN=$(tail -n +"$NAT_FROM" "$D/smoke-native-unit.txt" | grep -cE '^test-native-unit: [^ ]+ exit=[1-9][0-9]*$' || true)
  say "native-unit=$rc binaries exit0=$S0 nonzero=$SN"
  [ $rc = 0 ] || red "native-unit exit $rc"
  [ "$SN" = 0 ] || red "native-unit: $SN binaries non-zero"
else
  NATIVE_RC=skipped; S0=0; SN=0
  say "native-unit: skipped ($CLASS change: no native code is compiled)"
fi

# 5. fold: backup lifecycle (one backup before the tip moves, the previous one deleted after the fast-forward is proven)
BKPFX=backup/${REL_BRANCH//\//-}
PREV_BKS=$(git -C "$REL" for-each-ref --format='%(refname:short)' "refs/heads/$BKPFX/")
say "backups before this fold: ${PREV_BKS:-none}"
[ -z "$(git -C "$REL" status --porcelain)" ] || red "release worktree not clean"
BK=$BKPFX/$(date -u +%Y%m%dT%H%M%SZ)
git -C "$REL" branch "$BK" "$REL_BRANCH" >> "$LOG" 2>&1 || red "backup ref failed"
BK_MADE=1
printf '%s\n' "| $BK | nevr-runtime-merge-handler | the tip before batch $N | at the next fold, once its gates are green |" >> "$W/LEDGER.md"
git -C "$REL" merge --ff-only "$BR" >> "$LOG" 2>&1 || red "ff-only refused: the release tip moved; batch $N kept"
BK_MADE=0   # the tip has moved: $BK is the backup of the tip it moved from, and a red from here keeps it
RT=$(git -C "$REL" rev-parse HEAD); BT=$(git -C "$B" rev-parse HEAD)
[ "$RT" = "$BT" ] || red "tips differ after ff: release $RT batch $BT (backup $BK kept)"
for prev in $PREV_BKS; do
  if git -C "$REL" branch -D "$prev" >> "$LOG" 2>&1; then
    say "lifecycle: previous backup $prev deleted"
    sed -i "\#^| $prev |# s#| [^|]* |\$#| REMOVED (deleted by batch $N) |#" "$W/LEDGER.md"
  else
    say "WARN: previous backup $prev could not be deleted after the fast-forward; batch $N landed, $BK is the backup; delete $prev by hand"
  fi
done
say "FOLDED: release $PREV -> $RT (backup $BK kept as the one backup)"

# 6. clean up: worktree, branch, ledger row
cd "$REL" || red "cd $REL failed"
just remove-worktree "$B" >> "$LOG" 2>&1 || red "remove-worktree refused (batch $N kept, release already at $RT)"
git -C "$REL" branch -D "$BR" >> "$LOG" 2>&1 || red "branch -D failed"
sed -i "/ batch $N: /s/| delete when folded or when red evidence is filed |\$/| REMOVED (tip ${RT:0:9}) |/" "$W/LEDGER.md"

# 7. records
# ccache at the end of the fold: the eval's check 3 reads the cache size and the hits from this line (ccache -s, not ccache -p).
CCS=$(ccache -s 2>/dev/null | grep -i -E 'cache size|^ *hits:|^ *misses:' | tr -s ' ' | tr '\n' ';') || true
{
  echo "# Batch $N: queued piece ${TIP} (merge-fold, MERGE verified)"
  echo
  echo "- Verdict file: $VF"
  echo "- Piece commits, oldest first: ${ORIG[*]}"
  echo "- Release tip before: $PREV"
  echo "- Release tip after: $RT (fast-forward)"
  echo "- Script run: $SELF (blob $SCRIPT_BLOB)"
  echo "- Skill: $REL/.claude/skills/merge-fold/SKILL.md (blob $SKILL_BLOB)"
  echo "- Release tip at the start: $REL_START"
  echo "- Backup kept at the end of this fold: $BK (the one backup)"
  echo "- Backups deleted by this fold: ${PREV_BKS:-none}"
  echo "- Batch worktree and branch removed; ledger row REMOVED."
  echo "- Nothing pushed; no map rows written; no just test-map run."
  echo "- ccache at the end of the fold: ${CCS:-not measured: ccache -s gave no lines}"
  echo
  echo "## Fold log (every exit code)"
  cat "$LOG"
} > "$D/BATCH.md"
printf '%s\n' "{\"batch\":$N,\"pieces\":[\"$TIP\"],\"verdict\":\"FOLDED: MERGE on ${TIP:0:9} (queue item, $FOREMAN); replayed onto ${PREV:0:9}\",\"folded_at\":\"$(date -u +%Y%m%dT%H%M%SZ)\",\"release_tip_before\":\"$PREV\",\"release_tip_after\":\"$RT\",\"backup_ref\":\"$BK\",\"conflicts\":{\"count\":0,\"files\":[]},\"gate\":\"see batches/$N/run-$K/fold.log\",\"smoke\":\"native-unit exit $NATIVE_RC; $S0 exit 0; $SN non-zero\"}" >> "$W/batches/ramp.jsonl"
{
  echo "FOLDED"
  echo "piece tip: $TIP"
  echo "release tip before: $PREV"
  echo "release tip after: $RT"
  echo "gates: commit-evidence OK; go-tools OK; quest-config-syntax OK; gate-b $([ "$RUN_TESTS" = 1 ] && echo 'exit 0' || echo WAIVED); configure-tests and build $([ "$CLASS" = CODE ] && echo 'exit 0' || echo "skipped ($CLASS class)"); native-unit $NATIVE_RC"
} > "$D/RESULT.txt"
MSG="FOLDED batch $N: queued piece ${TIP:0:9} (${ORIG[*]}) is on $REL_BRANCH; the tip is now $RT, replayed onto ${PREV:0:9}. Gates: commit-evidence OK; tests $TEST_NOTE; native-unit $NATIVE_RC. Backup $BK. Record batches/$N/run-$K/BATCH.md. The landed commits are replays of the reviewed ones (cherry-pick -x added one line to each message). Nothing pushed."
if [ -n "${FOLD_NOTIFY:-}" ]; then
  for to in "$FOREMAN" ${FOLD_NOTIFY_TO:-}; do "$FOLD_NOTIFY" "$to" "$MSG" >> "$LOG" 2>&1 || say "notify failed for $to"; done
fi
exit 0
