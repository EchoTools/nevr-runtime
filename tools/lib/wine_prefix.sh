# wine_prefix.sh: the one place that decides which Wine prefix a recipe's `wine` runs in (the GTest binaries of
# `just test-auth-unit`, the scripting tests of `just test-scripting`). Source it; do not run it. A prefix the machine
# happens to have as its default (~/.wine) is never used: a default prefix can lack the `z:` drive, and a test whose
# paths go through `z:` (NEVR_TEST_RUN_ROOT as `winepath -w` writes it, a symbolic link made under it) then fails or crashes
# for a reason that is not the code's (the OwnedRemoveWin32Test link cases, a test_behavioral death test).
#
# wine_prefix_ensure
#   Exports WINEPREFIX and says which prefix it chose, and why, on stderr. Returns non-zero, saying why on stderr, when
#   it cannot be made or lacks `z:`.
#   - WINEPREFIX set by the caller wins and is not rewritten; an existing one without `z:` is refused (named line).
#   - Otherwise the prefix is <work root>/wine-prefix/gtest (the work root of tools/lib/work_root.sh,
#     NEVR_RUNTIME_WORK_ROOT; a missing root fails naming that variable). It is made once, by `wineboot -i` (which links
#     `z:` to `/`), under a lock, then checked: `dosdevices/z:` must be a link to `/`, and only then is the marker
#     `.nevr-prefix-ready` written. Later runs reuse it, so a run costs no prefix setup.
#   - A marker with no `z:` is a broken prefix: the run stops naming it; remove that directory (its path is in the line)
#     and the next run makes a new one. A directory without the marker (a creation that was interrupted) is made again in
#     place. Two runs may share the prefix: Wine starts one wineserver per prefix, and creation is serialized by flock.
#
# DISPLAY and WAYLAND_DISPLAY are removed from the creation only, so a prefix made by a recipe never opens a window.

_wine_prefix_has_z() {
  [ -L "$1/dosdevices/z:" ] && [ "$(readlink -- "$1/dosdevices/z:")" = "/" ]
}

# Makes the prefix under a lock on <prefix>.lock. The lock is file descriptor 9 of the subshell only: it closes when the subshell
# ends, on every path, and wineboot (and the wineserver it starts) does not inherit it.
_wine_prefix_create() {
  local prefix=$1 marker=$2
  (
    flock 9 || { echo "ERROR: cannot lock $prefix.lock" >&2; exit 1; }
    [ -e "$marker" ] && exit 0
    echo "wine-prefix: making $prefix (once)" >&2
    if ! env -u DISPLAY -u WAYLAND_DISPLAY WINEPREFIX="$prefix" WINEDEBUG=-all wineboot -i 9>&- >"$prefix.create.log" 2>&1; then
      echo "ERROR: wineboot failed making wine prefix $prefix (its output is in $prefix.create.log)" >&2
      exit 1
    fi
    if ! _wine_prefix_has_z "$prefix"; then
      echo "ERROR: wine prefix $prefix was made without a dosdevices/z: link to /: remove that directory and run again" >&2
      exit 1
    fi
    : >"$marker" || { echo "ERROR: cannot write $marker" >&2; exit 1; }
  ) 9>"$prefix.lock"
}

wine_prefix_ensure() {
  local prefix source marker
  if [ -n "${WINEPREFIX:-}" ]; then
    prefix=$WINEPREFIX
    source="set by the caller (WINEPREFIX)"
    if [ -d "$prefix" ] && ! _wine_prefix_has_z "$prefix"; then
      echo "ERROR: wine prefix $prefix (WINEPREFIX) has no dosdevices/z: link to /; use a prefix made by wineboot, or unset WINEPREFIX so the recipe makes its own" >&2
      return 1
    fi
  else
    if [ -z "${NEVR_RUNTIME_WORK_ROOT:-}" ]; then
      echo "ERROR: no wine prefix: WINEPREFIX is not set and NEVR_RUNTIME_WORK_ROOT is empty, so the recipe has no work root to make one under; set NEVR_RUNTIME_WORK_ROOT or WINEPREFIX" >&2
      return 1
    fi
    prefix=$NEVR_RUNTIME_WORK_ROOT/wine-prefix/gtest
    source="made by the recipe under the work root"
    marker=$prefix/.nevr-prefix-ready
    work_dir "$NEVR_RUNTIME_WORK_ROOT/wine-prefix" "Wine prefixes the test recipes run in (tools/lib/wine_prefix.sh); each has a z: drive and is reused across runs." \
      "remove a prefix directory when it is broken (the recipe says so) or no test run is live; the next run makes it again." || return 1
    if [ -e "$marker" ] && ! _wine_prefix_has_z "$prefix"; then
      echo "ERROR: wine prefix $prefix is broken (marked ready, but dosdevices/z: is not a link to /): remove that directory and run again" >&2
      return 1
    fi
    if [ ! -e "$marker" ]; then
      _wine_prefix_create "$prefix" "$marker" || return 1
    fi
  fi
  export WINEPREFIX=$prefix
  echo "wine-prefix: using $prefix ($source)" >&2
}
