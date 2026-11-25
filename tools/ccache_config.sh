#!/usr/bin/env bash
# Keeps one ccache config for every build (#1736): copies tools/ccache.conf into the cache directory and prints that path.
#
# CCACHE_CONFIGPATH used to be <worktree>/tools/ccache.conf. A process started from a worktree that was later removed keeps the dead
# path, and ccache then reads no config at all and silently caps the shared cache at its 5 GiB default. A file inside the cache
# directory goes with nothing but the cache. It is also the file ccache reads when only CCACHE_DIR is set.
#
#   tools/ccache_config.sh <cache dir>
#
# Prints the cache directory's ccache.conf, or tools/ccache.conf itself when ccache is not installed (CI and release builds do
# not use it) or the cache directory cannot be written. Never fails: the justfile calls it on every invocation.
set -u
here=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd -P)
src="$here/tools/ccache.conf"
dir=${1:-}
command -v ccache >/dev/null 2>&1 || { echo "$src"; exit 0; }
[ -n "$dir" ] || { echo "$src"; exit 0; }
dest="$dir/ccache.conf"
mkdir -p "$dir" 2>/dev/null || { echo "$src"; exit 0; }
# One owner of the shared config: the newest checkout. A checkout whose template has an older config-version (or none, as the
# old template had) leaves the shared file as it is, so it cannot reset max_size or base_dir (#2885).
version_of() { sed -n 's/^# config-version: *\([0-9][0-9]*\).*$/\1/p' "$1" 2>/dev/null | head -n 1; }
old_v=$(version_of "$dest")
new_v=$(version_of "$src")
if [ "${old_v:-0}" -gt "${new_v:-0}" ]; then echo "$dest"; exit 0; fi
# base_dir is the parent of the main checkout, as the justfile sets CCACHE_BASEDIR: written here so a process that reads the cache's
# config without the justfile's environment hashes the same relative paths. Absent when git cannot name the main checkout.
base=""
if common=$(git -C "$here" rev-parse --path-format=absolute --git-common-dir 2>/dev/null); then
  base=$(dirname "$(dirname "$common")")
fi
gen="$dest.$$.gen"
if { cat "$src"; [ -n "$base" ] && printf '# base_dir: the parent of the main checkout (generated here; the justfile sets the same in CCACHE_BASEDIR).\nbase_dir = %s\n' "$base"; } > "$gen" 2>/dev/null; then
  if cmp -s "$gen" "$dest" 2>/dev/null; then
    rm -f "$gen"
    echo "$dest"
    exit 0
  fi
  if mv -f "$gen" "$dest" 2>/dev/null; then
    echo "$dest"
    exit 0
  fi
fi
rm -f "$gen" 2>/dev/null
echo "$src"
