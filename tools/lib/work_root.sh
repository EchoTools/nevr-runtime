# The work root for the shell tools: $NEVR_RUNTIME_WORK_ROOT, else the per-user cache root $XDG_CACHE_HOME/nevr-runtime-work,
# else $HOME/.cache/nevr-runtime-work (an XDG_CACHE_HOME that is not an absolute path is ignored, as the XDG Base Directory
# specification says). The default does not depend on the checkout, so it is the same from every clone and worktree; a
# checkout whose work root is elsewhere sets NEVR_RUNTIME_WORK_ROOT. The Python tools use tools/work_root.py and the Go
# tools tools/internal/runroot (WorkRoot); each language has one definition of this rule.
# Source it. It sets NEVR_RUNTIME_WORK_ROOT (empty when no root can be named: work_root_path has said why on stderr),
# and defines work_root_path and work_dir. No other side effect.
#
# work_root_path
#   Prints the work root. Fails, saying why on stderr, when NEVR_RUNTIME_WORK_ROOT is not set and either the old
#   NEVR_WORK_ROOT is set (it was renamed; the old name alone is refused) or there is neither an absolute
#   XDG_CACHE_HOME nor a HOME to take the default from.
#
# work_dir <dir> <what it is for> <when it is removed>
#   Makes <dir>. When <dir> is the root or under it, it also writes README.md (what it is for, whose it is,
#   when it is removed) in the root, if missing, and in the top-level directory under the root that holds
#   <dir>. A README that exists is kept. A directory outside the root (a per-tool override) is only made.
#   Returns non-zero, and says why on stderr, when a directory or README cannot be written, or no root is named.

work_root_path() {
  if [ -n "${NEVR_RUNTIME_WORK_ROOT:-}" ]; then
    printf '%s\n' "$NEVR_RUNTIME_WORK_ROOT"
    return 0
  fi
  if [ -n "${NEVR_WORK_ROOT:-}" ]; then
    echo "ERROR: NEVR_WORK_ROOT is set and NEVR_RUNTIME_WORK_ROOT is not: the variable was renamed to NEVR_RUNTIME_WORK_ROOT; set NEVR_RUNTIME_WORK_ROOT and unset NEVR_WORK_ROOT" >&2
    return 1
  fi
  # The trailing slashes of a base are dropped, so the path has no "//" and is the string the Go (filepath.Join) and
  # Python (pathlib) readers print.
  local base
  case "${XDG_CACHE_HOME:-}" in
    /*) base=${XDG_CACHE_HOME%"${XDG_CACHE_HOME##*[!/]}"}
        printf '%s\n' "$base/nevr-runtime-work"; return 0 ;;
  esac
  if [ -n "${HOME:-}" ]; then
    base=${HOME%"${HOME##*[!/]}"}
    printf '%s\n' "$base/.cache/nevr-runtime-work"
    return 0
  fi
  echo "ERROR: NEVR_RUNTIME_WORK_ROOT is not set and there is neither an absolute XDG_CACHE_HOME nor a HOME, so there is no default work root: set NEVR_RUNTIME_WORK_ROOT" >&2
  return 1
}

NEVR_RUNTIME_WORK_ROOT=$(work_root_path) || NEVR_RUNTIME_WORK_ROOT=""

_work_readme() {
  local dir=$1 purpose=$2 removed=$3
  [[ -e "$dir/README.md" ]] && return 0
  printf '# %s\n\n%s\n\nOwner: %s\nRemoved: %s\n' "${dir##*/}" "$purpose" "$(id -un)" "$removed" \
    >"$dir/README.md" || { echo "ERROR: cannot write $dir/README.md" >&2; return 1; }
}

work_dir() {
  local dir=$1 purpose=$2 removed=$3 relative top
  [ -n "$NEVR_RUNTIME_WORK_ROOT" ] || { echo "ERROR: no work root is named (NEVR_RUNTIME_WORK_ROOT is empty; see the message above)" >&2; return 1; }
  mkdir -p -- "$dir" || { echo "ERROR: cannot make $dir" >&2; return 1; }
  case "$dir" in
    "$NEVR_RUNTIME_WORK_ROOT"|"$NEVR_RUNTIME_WORK_ROOT"/*)
      _work_readme "$NEVR_RUNTIME_WORK_ROOT" "Working files of the nevr-runtime tools and the agents that run them." \
        "each item when its named end comes; its creator removes it that turn." || return 1
      [[ "$dir" == "$NEVR_RUNTIME_WORK_ROOT" ]] && return 0
      relative=${dir#"$NEVR_RUNTIME_WORK_ROOT"/}
      top=$NEVR_RUNTIME_WORK_ROOT/${relative%%/*}
      _work_readme "$top" "$purpose" "$removed" || return 1 ;;
  esac
}
