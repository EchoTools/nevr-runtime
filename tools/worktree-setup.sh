#!/usr/bin/env bash
# Make a fresh `git worktree add` checkout buildable.
#
# A new worktree has empty extern/{minhook,breakpad,lss} (submodules) and no gen/ (gitignored,
# generated), so `cmake --preset ...` fails on the first missing file. This fills those from the build checkout
# (<work root>/build-checkout/nevr-runtime, or $NEVR_BUILD_CHECKOUT), which has the initialised submodules and the
# generated gen/. It also fills extern/luau (read by `just test-scripting`, so by `just verify`) on a branch that pins it:
# from the build checkout when that has it, else by `git submodule update --init extern/luau` here.
# The git-ignored inputs are not in the build checkout, so they come from the MAIN checkout, the only place they exist:
# config/public-defaults.env (the public client defaults the build embeds), .env (the justfile loads it into every recipe),
# the signing files a recipe reads, CMakeUserPresets.json (a configure reads it), and the two files .worktreeinclude
# lists. Each is copied only when the worktree lacks it, with its mode and group kept; see file_inputs below. The
# git-ignored private build modules under modules/ are copied from the main checkout the same way, as entries, and only
# ever counted in the output and the record: their names are private (see fill_modules).
#
# It then seeds build/$PRESET (default mingw-release, as in the justfile) with tools/seed_build_tree.py from the build
# checkout's build/$PRESET (<work root>/build-checkout/nevr-runtime, or $NEVR_BUILD_CHECKOUT), so the first build in this
# worktree compiles only what differs from that tree's commit. That is done only when build/$PRESET is absent or empty, and
# says why when it cannot be. There is no fallback to the main checkout for the seed or the submodules.
#
# What it will and will not do:
#   - It runs only inside a LINKED worktree (never the main checkout), whatever env or arguments say.
#   - It writes only where the destination is absent or an empty directory. It never deletes or
#     replaces anything that has content: an initialised submodule is kept. An existing gen/ is kept too, but a
#     gen/ that is not the generator's output for the justfile's pin is regenerated in place by tools/proto_stamp.py,
#     which removes only the files its own stamp lists. A gen/ that has other content but no generated source is
#     refused, not overwritten.
#   - It copies the build checkout's submodule CONTENT: a worktree on a branch that pins different
#     submodule commits should run `git submodule update --init` instead.
#   - It never touches the main checkout. Copies are made in `.nevr-worktree-setup/` at the worktree root
#     (the same filesystem as the destinations, so a move is an atomic rename, and a name nothing else uses) and
#     moved into place, under a lock. A file input the main checkout lacks is recorded missing, not an error.
#
#   tools/worktree-setup.sh          fill in the missing inputs
#   tools/worktree-setup.sh --check-inputs  the same without gen/: run by `just configure` before the vcpkg install.
#   tools/worktree-setup.sh --check  report what a root-preset build is missing (used by `just
#                                    configure`): extern/minhook, a gen/ that passes tools/proto_stamp.py check, and
#                                    each file input the main checkout has that this worktree lacks, and how many private
#                                    modules/ entries it lacks (counted, never named). Changes nothing.
#
# Each run appends one JSON record to $XDG_STATE_HOME/nevr-runtime/worktree-setup.jsonl (default
# ~/.local/state): per input, `filled`, `kept`, `missing` or `refused`, with the file it came from and, for .env,
# the number of keys. It never holds a key name or a value. --check writes no record.
#
# NEVR_MAIN_CHECKOUT names the main checkout when it cannot be derived (a bare repository).
set -euo pipefail
# The script may only ever act on the checkout it lives in: ignore any git env pointing elsewhere.
unset GIT_DIR GIT_WORK_TREE GIT_COMMON_DIR GIT_INDEX_FILE
self=$(readlink -f "${BASH_SOURCE[0]}")
cd "$(dirname "$self")/.."
here=$(pwd -P)
. "$here/tools/lib/owned.sh"
# shellcheck source=lib/work_root.sh
. "$here/tools/lib/work_root.sh"

# Content is a regular, non-dot file (a `.git` pointer, a `.keep` or an empty directory tree is not).
has_files() { [[ -d "$1" && -n "$(find "$1" -name .git -prune -o -type f ! -name '.*' -print -quit 2>/dev/null)" ]]; }
has_gen() { [[ -n "$(find "$1/gen/cpp" -type f \( -name '*.pb.cc' -o -name '*.pb.h' \) -size +0 -print -quit 2>/dev/null)" ]]; }
# Absent, or a directory with nothing in it (not even dotfiles): safe to fill.
is_fillable() { [[ ! -e "$1" && ! -L "$1" ]] || { [[ -d "$1" && ! -L "$1" && -z "$(ls -A "$1")" ]]; }; }

# The git-ignored files a worktree is given when the main checkout has them (AGENTS.md "Fresh worktrees need build
# inputs"): .env (the justfile loads it into every recipe), the public defaults the build embeds, the signing files a
# recipe or sign.sh reads, CMakeUserPresets.json (a configure reads it), and the two files .worktreeinclude lists.
# tools/tests/test_worktree_setup.py and tools/remove_worktree.py (IGNORED_OK) keep the same list.
file_inputs=(.env config/public-defaults.env certs/root-ca.crt certs/chain.pem certs/code-signing.key
  cmake/codesign/selfsigned.crt cmake/codesign/selfsigned.key CMakeUserPresets.json)
# The plain relative paths .worktreeinclude lists, one per line (blank lines and # comments skipped; an absolute path,
# a `..` or a glob character is not a path this script copies).
included_paths() {
  local line
  [[ -f "$here/.worktreeinclude" ]] || return 0
  while IFS= read -r line || [[ -n "$line" ]]; do
    line=${line%$'\r'}
    case "$line" in '' | '#'*) continue ;; esac
    case "$line" in
      /* | *..* | *'*'* | *'?'* | *'['* | *'\'*) echo "warning: a .worktreeinclude entry is not a plain relative path; not copied" >&2; continue ;;
    esac
    printf '%s\n' "$line"
  done < "$here/.worktreeinclude"
}
mapfile -t included < <(included_paths)
# The git-ignored private build modules: each entry directly under modules/ that the repository does not track
# (modules/README.md is tracked). Sets the array module_names to their names and returns 0. Returns 1 when modules/
# exists and cannot be listed: a caller refuses it, never reads it as a checkout with no modules. Nothing here prints
# a name. The listing is one basename a line, so a name holding a line break is not an entry this script handles.
module_names=()
module_entries() {
  local root=$1 listing name
  module_names=()
  [[ -d "$root/modules" && ! -L "$root/modules" ]] || return 0
  listing=$(find "$root/modules" -mindepth 1 -maxdepth 1 -printf '%f\n' 2>/dev/null) || return 1
  while IFS= read -r name; do
    [[ -n "$name" ]] || continue
    [[ -z "$(git -C "$root" ls-files -- "modules/$name" 2>/dev/null)" ]] || continue
    module_names+=("$name")
  done <<< "$listing"
}
# True when $1 is a symbolic link or holds one: a copy of it would reach outside its tree.
holds_link() { [[ -n "$(find "$1" -type l -print -quit 2>/dev/null)" ]]; }
# True when a component of the relative path $1 is a symbolic link: a copy through it would land in another tree.
has_link_on_path() {
  local acc="" part
  local IFS=/
  for part in $1; do
    acc="${acc:+$acc/}$part"
    [[ ! -L "$acc" ]] || return 0
  done
  return 1
}
# The main checkout this linked worktree was made from, printed. Fails in the main checkout itself and outside git.
main_checkout() {
  local gd cd_
  gd=$(git rev-parse --path-format=absolute --git-dir 2>/dev/null) || return 1
  cd_=$(git rev-parse --path-format=absolute --git-common-dir 2>/dev/null) || return 1
  [[ "$gd" != "$cd_" ]] || return 1
  if [[ -n "${NEVR_MAIN_CHECKOUT:-}" ]]; then (cd "$NEVR_MAIN_CHECKOUT" && pwd -P)
  else (cd "$cd_/.." && pwd -P); fi
}

# The build checkout the fills and the seed come from (AGENTS, "Cached builds come from one fixed, clean checkout"): the path
# $NEVR_BUILD_CHECKOUT names, else <work root>/build-checkout/nevr-runtime. It has no fallback (a worktree is never filled from another checkout): a path that
# is not a checkout with extern/ is an error, and the setup stops.
build_checkout_path() {
  printf '%s' "${NEVR_BUILD_CHECKOUT:-$(work_root_path 2>/dev/null || true)/build-checkout/nevr-runtime}"
}
fill_source() {
  local bc
  bc=$(build_checkout_path)
  if [[ -e "$bc/.git" && -d "$bc/extern" ]]; then
    (cd "$bc" && pwd -P)
    return 0
  fi
  echo "error: no build checkout at $bc (a checkout with extern/): the fills and the seed come from it; run 'just build-checkout <rev>', or set NEVR_BUILD_CHECKOUT to one" >&2
  return 1
}

if [[ ( "${1-}" == "--check" || "${1-}" == "--check-inputs" ) && $# -eq 1 ]]; then
  missing=()
  has_files extern/minhook || missing+=(extern/minhook)
  # gen/ must be the generator's output for the pin the justfile names (tools/proto_stamp.py), not merely present.
  # --check-inputs leaves gen/ out: configure runs it before vcpkg, and gen/ is regenerated after vcpkg, then checked by --check.
  if [[ "$1" == "--check" ]] && ! gen_reason=$(python3 -I tools/proto_stamp.py --root "$here" check 2>&1 >/dev/null); then
    missing+=("gen/ ($gen_reason)")
  fi
  # A file input the main checkout has is required here too: fill_file copies it. One the main checkout lacks is not.
  if main_path=$(main_checkout 2>/dev/null); then
    for rel in "${file_inputs[@]}" "${included[@]}"; do
      if [[ -f "$main_path/$rel" && ( -L "$here/$rel" || ! -e "$here/$rel" ) ]]; then
        missing+=("$rel (the main checkout has it; absent here)")
      fi
    done
    # The private modules the main checkout has and this worktree lacks: counted, never named (their names are private).
    mods_absent=0; mods_total=0
    if ! module_entries "$main_path"; then
      missing+=("modules/ (could not be listed)")
    else
      for e in "${module_names[@]}"; do
        mods_total=$((mods_total + 1))
        if has_link_on_path "modules/$e" || { [[ ! -e "$here/modules/$e" && ! -L "$here/modules/$e" ]]; }; then
          mods_absent=$((mods_absent + 1))
        fi
      done
      if [[ $mods_absent -gt 0 ]]; then
        missing+=("modules/ ($mods_absent of $mods_total entries the main checkout has; absent here)")
      fi
    fi
  fi
  # A linked worktree is filled from the build checkout, so --check demands one there. The main checkout (and CI, which
  # checks out the main checkout) builds from its own submodules and demands none: main_checkout fails there.
  if main_checkout >/dev/null 2>&1 && ! fill_source >/dev/null 2>&1; then
    missing+=("the build checkout ($(build_checkout_path)): no checkout with extern/ there (run 'just build-checkout <rev>', or set NEVR_BUILD_CHECKOUT)")
  fi
  if [[ ${#missing[@]} -gt 0 ]]; then
    echo "error: build inputs missing: ${missing[*]}" >&2
    echo "  in a git worktree, run: just worktree-setup (copies the inputs from the main checkout, the submodules and gen/ from the build checkout)" >&2
    echo "  in the main checkout: git submodule update --init, and just proto for gen/" >&2
    exit 1
  fi
  exit 0
fi
# --gen-extern: the setup of a fold whose gates read gen/ and extern/ only (a DOCS batch, issue #2893). It fills
# extern/ and gen/ as the full setup does, and seeds no build tree; the record says so.
gen_extern_only=0
if [[ "${1-}" == "--gen-extern" && $# -eq 1 ]]; then gen_extern_only=1; shift; fi
[[ $# -eq 0 ]] || { echo "usage: worktree-setup.sh [--check|--check-inputs|--gen-extern]" >&2; exit 2; }

gitdir=$(git rev-parse --path-format=absolute --git-dir 2>/dev/null) || { echo "error: not inside a git checkout" >&2; exit 2; }
common=$(git rev-parse --path-format=absolute --git-common-dir)
top=$(git rev-parse --show-toplevel)
if [[ "$(cd "$top" && pwd -P)" != "$here" ]]; then
  echo "error: this script is not at the root of its worktree ($top); it only runs from tools/ at the worktree root" >&2
  exit 2
fi
if [[ "$gitdir" == "$common" ]]; then
  echo "error: this is not a linked worktree (it is the main checkout); initialise it with 'git submodule update --init' and 'just proto'" >&2
  exit 2
fi
if [[ -n "${NEVR_MAIN_CHECKOUT:-}" ]]; then
  main=$(cd "$NEVR_MAIN_CHECKOUT" && pwd -P) || { echo "error: NEVR_MAIN_CHECKOUT is not a directory" >&2; exit 2; }
else
  main=$(cd "$common/.." && pwd -P)
fi
if [[ "$main" == "$here" || ! -d "$main/extern" ]]; then
  echo "error: no separate main checkout with an extern/ directory at $main (bare repository?)" >&2
  echo "  set NEVR_MAIN_CHECKOUT to the checkout that has the initialised submodules" >&2
  exit 2
fi
# refuse_run writes the run record of a setup that stops before it fills anything, and says why on stderr (a logged reason).
refuse_run() {
  local path=$1 source=$2 reason=$3 log
  log="${XDG_STATE_HOME:-$HOME/.local/state}/nevr-runtime/worktree-setup.jsonl"
  if { mkdir -p "$(dirname "$log")" && jq -cn --arg ts "$(date -u +%Y-%m-%dT%H:%M:%SZ)" --arg main "$main" --arg wt "$here" \
      --arg path "$path" --arg src "$source" --arg reason "$reason" \
      '{ts: $ts, tool: "worktree-setup", main: $main, worktree: $wt, outcome: "stopped", inputs: [{path: $path, state: "refused", source: $src, reason: $reason}]}' >> "$log"; }; then
    echo "error: the setup stopped: $reason (logged in $log)" >&2
  else
    echo "error: the setup stopped: $reason (the run record $log cannot be written either)" >&2
  fi
}
if ! fill_from=$(fill_source); then
  refuse_run "build checkout" "$(build_checkout_path)" "no build checkout to fill and seed from (see above)"
  exit 1
fi
echo "fills from: $fill_from (build checkout)"
if [[ "$fill_from" == "$here" || ! -d "$fill_from/extern" ]]; then
  echo "error: the build checkout ($fill_from) is this worktree or has no extern/ directory: set NEVR_BUILD_CHECKOUT to a separate build checkout" >&2
  exit 2
fi

# The run record is written with jq: refuse before anything is copied when jq is absent.
command -v jq >/dev/null 2>&1 || { echo "error: jq is needed to write the run record (worktree-setup.jsonl); install jq" >&2; exit 2; }
# Destinations must be real directories inside this worktree (a symlink, even a dangling one, would
# send a copy into another tree), and so must every directory on the path to a file input.
for p in extern gen modules extern/minhook extern/breakpad extern/lss "${file_inputs[@]}" "${included[@]}"; do
  if [[ -L "$p" ]] || has_link_on_path "$p"; then echo "error: $p is a symlink (or a directory on its path is); remove it first" >&2; exit 2; fi
done
mkdir -p extern

for d in minhook breakpad lss; do
  has_files "$fill_from/extern/$d" || { echo "error: $fill_from/extern/$d is not initialised; run 'git submodule update --init' in the build checkout first" >&2; exit 1; }
done
has_gen "$fill_from" || { echo "error: $fill_from/gen/cpp holds no generated source; run 'just proto' in the build checkout first" >&2; exit 1; }

# One run at a time. The lock lives in the git dir; the copies are made in a directory at the worktree
# root with a fixed name (so cleaning it never matches anything else).
mkdir -p "$gitdir/worktree-setup"
exec 9>"$gitdir/worktree-setup/lock"
flock -n 9 || { echo "error: another worktree-setup is running in this worktree" >&2; exit 1; }
scratch="$here/.nevr-worktree-setup"
[[ ! -L "$scratch" ]] || { echo "error: $scratch is a symlink; remove it first" >&2; exit 2; }
# Only a directory this script made (it holds our marker) or an empty one may be cleared: the name is
# git-ignored, so anything else there is the user's and must not be deleted.
if [[ -e "$scratch" ]]; then
  if [[ -f "$scratch/.created-by-worktree-setup" || ( -d "$scratch" && -z "$(ls -A "$scratch")" ) ]]; then
    owned_build_tree_rm "$scratch" "$here"
  else
    echo "error: $scratch exists and was not created by this script; move it away first" >&2; exit 2
  fi
fi
mkdir "$scratch" "$scratch/tmp"
: > "$scratch/.created-by-worktree-setup"
# The EXIT trap also runs on a signal, where the failure-site cleanup (fill_modules) never ran. A staged copy can hold a
# directory nothing may write into (cp -a keeps its mode), so the write bit is restored first, then the scratch is
# removed silently: its entries are private module names and its removal must not print them.
cleanup_scratch() {
  chmod -R u+rwX -- "$scratch" 2>/dev/null || true
  owned_build_tree_rm "$scratch" "$here" 2>/dev/null || true
}
trap cleanup_scratch EXIT
# A rename only stays atomic within one filesystem: refuse a destination on another (a mount point
# for extern/ or the worktree root would turn the move into a copy that a kill can leave truncated).
for p in extern .; do
  [[ "$(stat -c %d "$p")" == "$(stat -c %d "$scratch/tmp")" ]] || { echo "error: $p is on a different filesystem than $scratch; setup would copy instead of rename" >&2; exit 2; }
done

filled=()
kept=()
refused=()
# One entry of this run's record: the input, its state (filled, kept, missing or refused), the file it came from and,
# for .env, its number of keys. A key name or a value is never written.
records=()
note() {
  local extra='{}'
  if [[ -n "${4:-}" ]]; then extra=$(jq -cn --argjson k "$4" '{keys: $k}'); fi
  records+=("$(jq -cn --arg p "$1" --arg s "$2" --arg src "${3:-}" --argjson x "$extra" \
    '{path: $p, state: $s, source: (if $src == "" then null else $src end)} + $x')")
}
# A file input: copied from the main checkout when this worktree lacks it, never replaced. The copy is staged in the
# scratch directory and renamed into place (one filesystem, so no reader sees half a file), with its mode and group
# kept (cp -p). A file the main checkout lacks is recorded missing: not an error (.env is optional).
fill_file() {
  local rel="$1" src="$main/$1" dst="$here/$1" stage keys=""
  if [[ -e "$dst" || -L "$dst" ]]; then
    [[ "$rel" != .env ]] || keys=$(grep -cE '^[A-Za-z_][A-Za-z0-9_]*=' "$dst" || true)
    kept+=("$rel")
    note "$rel" kept "" "$keys"
    return 0
  fi
  if [[ ! -f "$src" ]]; then
    note "$rel" missing ""
    [[ "$rel" != config/public-defaults.env ]] || echo "warning: no $rel in $main: copy config/public-defaults.env.example to it and fill the four values; the build fails without it" >&2
    return 0
  fi
  [[ "$rel" != .env ]] || keys=$(grep -cE '^[A-Za-z_][A-Za-z0-9_]*=' "$src" || true)
  mkdir -p "$(dirname "$dst")"
  stage="$scratch/tmp/$(printf '%s' "$rel" | tr / _)"
  cp -p "$src" "$stage"
  mv -T -n "$stage" "$dst"
  # `mv -n` skips silently when the file appeared meanwhile: believe the filesystem, not the exit status.
  if [[ -e "$stage" ]]; then
    kept+=("$rel")
    note "$rel" kept "" "$keys"
  else
    filled+=("$rel")
    note "$rel" filled "$src" "$keys"
  fi
}
for d in minhook breakpad lss; do
  if has_files "extern/$d"; then kept+=("extern/$d"); note "extern/$d" kept ""; continue; fi
  if ! is_fillable "extern/$d"; then refused+=("extern/$d (has content but no files)"); note "extern/$d" refused ""; continue; fi
  mkdir "$scratch/tmp/$d"
  tar -C "$fill_from/extern/$d" --exclude=.git -cf - . | tar -C "$scratch/tmp/$d" -xf -
  [[ ! -d "extern/$d" ]] || rmdir "extern/$d"
  mv -T "$scratch/tmp/$d" "extern/$d"
  filled+=("extern/$d")
  note "extern/$d" filled "$fill_from/extern/$d"
done
# extern/luau (the scripting VM; only `just test-scripting` reads it) is filled only on a branch that pins it:
# copied from the build checkout when that has it, else initialised in this worktree (it needs the network then).
# A failure is refused below, so the exit status is non-zero and the line names it.
if [[ -n "$(git ls-tree HEAD extern/luau 2>/dev/null)" ]]; then
  if has_files extern/luau; then
    kept+=(extern/luau); note extern/luau kept ""
  elif ! is_fillable extern/luau; then
    refused+=("extern/luau (has content but no files)"); note extern/luau refused ""
  elif has_files "$fill_from/extern/luau"; then
    mkdir "$scratch/tmp/luau"
    tar -C "$fill_from/extern/luau" --exclude=.git -cf - . | tar -C "$scratch/tmp/luau" -xf -
    [[ ! -d extern/luau ]] || rmdir extern/luau
    mv -T "$scratch/tmp/luau" extern/luau
    filled+=(extern/luau); note extern/luau filled "$fill_from/extern/luau"
  elif git submodule update --init extern/luau >"$scratch/luau-init.log" 2>&1 && has_files extern/luau; then
    filled+=(extern/luau); note extern/luau filled "git submodule update --init extern/luau"
  else
    refused+=("extern/luau (the build checkout has none and 'git submodule update --init extern/luau' failed: $(tail -n 1 "$scratch/luau-init.log" 2>/dev/null))")
    note extern/luau refused ""
  fi
fi
if has_gen "$here"; then
  kept+=(gen/); note gen/ kept ""
elif is_fillable gen; then
  mkdir "$scratch/tmp/gen"
  tar -C "$fill_from/gen" -cf - . | tar -C "$scratch/tmp/gen" -xf -
  [[ ! -d gen ]] || rmdir gen
  mv -T "$scratch/tmp/gen" gen
  filled+=(gen/); note gen/ filled "$fill_from/gen"
else
  refused+=("gen/ (has other content but no generated source: move it away, then run again)")
  note gen/ refused ""
fi
# The git-ignored file inputs, then the ones .worktreeinclude lists (fill_file: copied when absent here, never replaced).
for rel in "${file_inputs[@]}" "${included[@]}"; do fill_file "$rel"; done
# The private modules (module_entries): each entry the main checkout has and this worktree lacks is copied whole with
# cp -a (its mode and group kept), staged in the scratch directory and renamed into place, never replaced. An entry that
# holds a symbolic link is refused whole, so no copy reaches outside its tree. Entries are counted here and in the
# record, never named: their names are private.
fill_modules() {
  local i=0 n=0 copied=0 refused_n=0 failed_n=0 e src dst stage state
  local -a names
  if ! module_entries "$main"; then
    # A modules/ that cannot be listed is refused whole: it is not a checkout with no modules. No name is printed.
    refused+=("modules/ (could not be listed)")
    records+=("$(jq -cn --arg src "$main/modules" '{path: "modules/", state: "refused", source: $src, entries: null}')")
    return 0
  fi
  names=("${module_names[@]}")
  n=${#names[@]}
  for e in "${names[@]}"; do
    i=$((i + 1))
    src="$main/modules/$e"
    dst="$here/modules/$e"
    if holds_link "$src"; then refused_n=$((refused_n + 1)); continue; fi
    if [[ -e "$dst" || -L "$dst" ]]; then continue; fi
    mkdir -p "$here/modules"
    stage="$scratch/tmp/module-$i"
    # cp and mv name the entry in their own error text, which is a private name: their stderr is discarded and a
    # failure is counted. cp -a copies the owner's directories with their modes, so the stage can hold one that
    # nothing may write into: the write bit is restored, then the stage is removed here, silently, with the
    # scratch tool (owned_build_tree_rm: only inside $scratch). Left to the EXIT trap, its rm would print the path.
    if ! cp -a "$src" "$stage" 2>/dev/null || ! mv -T -n "$stage" "$dst" 2>/dev/null; then
      failed_n=$((failed_n + 1))
      chmod -R u+rwX -- "$stage" 2>/dev/null || true
      owned_build_tree_rm "$stage" "$scratch" 2>/dev/null || true
      continue
    fi
    # `mv -n` skips silently when the entry appeared meanwhile: believe the filesystem, as fill_file does.
    if [[ ! -e "$stage" ]]; then copied=$((copied + 1)); fi
  done
  if [[ $refused_n -gt 0 ]]; then refused+=("modules/ ($refused_n of $n entries hold a symbolic link: not copied)"); fi
  if [[ $failed_n -gt 0 ]]; then refused+=("modules/ ($failed_n of $n entries could not be copied)"); fi
  if [[ $refused_n -gt 0 || $failed_n -gt 0 ]]; then state=refused
  elif [[ $copied -gt 0 ]]; then state=filled
  elif [[ $n -eq 0 ]]; then state=missing
  else state=kept
  fi
  case $state in
    filled) filled+=("modules/") ;;
    kept) kept+=("modules/") ;;
  esac
  records+=("$(jq -cn --arg s "$state" --arg src "$main/modules" --argjson n "$n" \
    '{path: "modules/", state: $s, source: (if $n == 0 then null else $src end), entries: $n}')")
}
fill_modules
# Warn when what was just copied is not the commit this branch pins (only for what this run filled).
for f in "${filled[@]:-}"; do
  [[ "$f" == extern/* ]] || continue
  d=${f#extern/}
  mine=$(git ls-tree HEAD "extern/$d" 2>/dev/null | awk '{print $3}')
  # The build checkout's pin, read from its tree: a plain copy under extern/ has no HEAD of its own (rev-parse would report the
  # enclosing repository's HEAD), and a submodule's checked-out commit is not what the superproject pins (#2890).
  theirs=$(git -C "$fill_from" ls-tree HEAD "extern/$d" 2>/dev/null | awk '{print $3}' || true)
  if [[ -n "$mine" && -n "$theirs" && "$mine" != "$theirs" ]]; then
    echo "warning: this branch pins extern/$d at ${mine:0:12} but the build checkout has ${theirs:0:12}: remove extern/$d and run 'git submodule update --init extern/$d' for this branch's version" >&2
  fi
done
echo "filled from $fill_from: ${filled[*]:-nothing}"
[[ ${#kept[@]} -eq 0 ]] || echo "kept what this worktree already has: ${kept[*]}"
# The build tree. Its source is the fixed build checkout's build/$preset when that checkout has a configured tree for the
# preset (AGENTS, "Cached builds come from one fixed, clean checkout"); there is no fallback (a refused seed stops the setup).
# The build checkout is kept at
# the release base, so a worktree made from that base compiles only what differs from it. Its CMakeCache names its real path,
# which the seeder's spelling check accepts; a cache that names a link spelling of its path is refused by the seeder. The seeder prints what it did (or why it did not) and appends a record to its log; it only reads the source
# and writes nothing in this worktree unless build/$preset is absent or empty.
preset=${PRESET:-mingw-release}
seed_from=$fill_from
echo "seed source: $seed_from/build/$preset"
seed_rc=0
if [[ $gen_extern_only -eq 1 ]]; then
  note "build/$preset" skipped "gen-extern: this fold reads gen/ and extern/ only; no build tree is seeded"
else
  python3 -I tools/seed_build_tree.py --main "$seed_from" --worktree "$here" --preset "$preset" || seed_rc=$?
  if [[ $seed_rc -ne 0 ]]; then
    # A refused or failed seed stops the setup: the worktree is never built cold silently (exit 3 = refused, 1 = error).
    note "build/$preset" refused "$seed_from"
    refused+=("build/$preset (seeding it from $seed_from was refused or failed, exit $seed_rc: see above; the worktree is not built cold)")
  fi
fi
# gen/ must be the generator's output for the pin the justfile names. A copy from the build checkout can be stale
# (#1053): regenerate it here with the protoc of this worktree's build tree, which the seeded tree may have just
# supplied. With no such protoc, leave it and say so: `just configure` regenerates it after vcpkg has installed protoc.
# Skipped when the seed stopped the setup: the setup then exits 1 with the reason.
if [[ $seed_rc -eq 0 ]]; then
  protoc_dir="$here/build/$preset/vcpkg_installed/x64-linux/tools/protobuf"
  if ! gen_reason=$(python3 -I tools/proto_stamp.py --root "$here" check 2>&1 >/dev/null); then
    if [[ -x "$protoc_dir/protoc" ]]; then
      python3 -I tools/proto_stamp.py --root "$here" ensure --protoc-dir "$protoc_dir" \
        || refused+=("gen/ (regenerating it at the justfile's pin failed: see above)")
    else
      echo "warning: gen/ is not current ($gen_reason); just configure regenerates it once vcpkg has installed protoc" >&2
    fi
  fi
fi
# One record for this run, appended to the state log the seeder's record also goes to (XDG state, never the checkout).
log="${XDG_STATE_HOME:-$HOME/.local/state}/nevr-runtime/worktree-setup.jsonl"
if ! { mkdir -p "$(dirname "$log")" && printf '%s\n' "${records[@]}" \
  | jq -cs --arg ts "$(date -u +%Y-%m-%dT%H:%M:%SZ)" --arg main "$main" --arg wt "$here" \
    '{ts: $ts, tool: "worktree-setup", main: $main, worktree: $wt, inputs: .}' >> "$log"; }; then
  refused+=("the run record $log (its directory or file cannot take it: see above)")
fi
if [[ ${#refused[@]} -gt 0 ]]; then
  printf 'error: not touched: %s\n' "${refused[@]}" >&2
  exit 1
fi
