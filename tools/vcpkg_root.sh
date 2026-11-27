#!/usr/bin/env bash
# Print the vcpkg root this checkout installs dependencies with, creating it first when absent.
#
# Every checkout gets its own root at build/vcpkg-root: a local clone of $VCPKG_ROOT (git hardlinks the
# objects) on the revision in .vcpkg-commit, with the vcpkg executable copied from the source (the fetched cache has
# none, so there vcpkg is bootstrapped). vcpkg
# takes an exclusive filesystem lock on its root (`<root>/.vcpkg-root`) for a whole install, and
# keeps buildtrees/ and packages/ there, so two checkouts sharing $VCPKG_ROOT serialise on the lock (or
# fail with "Failed to take the filesystem lock") and race in the same buildtrees/.
#
# Ports are still built once: the binary cache (~/.cache/vcpkg/archives, vcpkg's default `files`
# provider) is shared by every root, and the install root stays per checkout
# (build/<preset>/vcpkg_installed).
#
#   tools/vcpkg_root.sh            print the root, creating it when missing or on another revision
#   tools/vcpkg_root.sh NAME       the same for build/NAME, a second root for an install that must not wait on
#                                  the default root's lock: vcpkg keeps flock(2) on <root>/.vcpkg-root while a
#                                  child it started can outlive it (#1408)
#
# The clone source is VCPKG_ROOT, the standard vcpkg variable; NEVR_VCPKG_SOURCE overrides it for one run. When neither
# names a checkout, the pinned commit is fetched into <work root>/vcpkg-cache from NEVR_VCPKG_URL (the public
# repository by default), so a fresh machine needs no vcpkg checkout of its own (J1771).
set -euo pipefail
unset GIT_DIR GIT_WORK_TREE GIT_COMMON_DIR GIT_INDEX_FILE
cd "$(dirname "$(readlink -f "${BASH_SOURCE[0]}")")/.."
here=$(pwd -P)
. "$here/tools/lib/owned.sh"
name="${1:-vcpkg-root}"
case "$name" in
  .|..|*/*) echo "vcpkg_root: $name is not a vcpkg root name (one path element, under build/)" >&2; exit 2 ;;
esac
root="$here/build/$name"
source_root="${NEVR_VCPKG_SOURCE:-${VCPKG_ROOT:-}}"
want=$(tr -d '[:space:]' < "$here/.vcpkg-commit")

have=""
if [[ -d "$root/.git" ]]; then
  have=$(git -C "$root" rev-parse HEAD 2>/dev/null || true)
fi

# pinned_source COMMIT prints a vcpkg checkout at COMMIT, for a checkout that names none (J1771): a cache under the
# work root, cloned on first use from NEVR_VCPKG_URL and moved to COMMIT when it is on another revision. Progress and
# errors go to standard error; only the path goes to standard output. The caller runs it in a command substitution,
# where errexit is not inherited, so every failure here returns.
pinned_source() {
  local want=$1 url="${NEVR_VCPKG_URL:-https://github.com/microsoft/vcpkg.git}" cache head tmp
  . "$here/tools/lib/work_root.sh"
  [[ -n "$NEVR_RUNTIME_WORK_ROOT" ]] || { echo "vcpkg_root: VCPKG_ROOT is not set, and no work root is named to keep a vcpkg cache in: set VCPKG_ROOT to a vcpkg checkout, or NEVR_RUNTIME_WORK_ROOT" >&2; return 1; }
  # The checkout sits one level down, so the cache's README.md (work_dir, AGENTS.md) is beside it, not in it: vcpkg
  # tracks its own README.md at the root of its checkout, which work_dir would keep.
  # One fetch or move at a time: every checkout shares this cache. The lock is a file in the cache directory, held until
  # this function returns (its subshell exits).
  mkdir -p "$NEVR_RUNTIME_WORK_ROOT/vcpkg-cache" || return 1
  exec 8>"$NEVR_RUNTIME_WORK_ROOT/vcpkg-cache/.lock" || return 1
  flock 8 || return 1
  cache="$NEVR_RUNTIME_WORK_ROOT/vcpkg-cache/vcpkg"
  head=$(git -C "$cache" rev-parse HEAD 2>/dev/null || true)
  if [[ "$head" != "$want" ]]; then
    if [[ -d "$cache/.git" ]]; then
      git -C "$cache" fetch -q "$url" "+refs/heads/*:refs/remotes/origin/*" >&2 \
        && git -C "$cache" checkout -q --detach "$want" >&2 \
        || { echo "vcpkg_root: cannot fetch vcpkg $want from $url into $cache" >&2; return 1; }
    else
      [[ ! -e "$cache" ]] || { echo "vcpkg_root: $cache is not a vcpkg checkout; delete it and run again" >&2; return 1; }
      work_dir "$(dirname "$cache")" "The vcpkg cache: a checkout of the commit .vcpkg-commit pins, fetched by tools/vcpkg_root.sh when VCPKG_ROOT is unset (J1771). Each checkout's build/vcpkg-root is cloned from it." "when no checkout needs it; no tool removes it" >&2 || return 1
      tmp="$cache.new.$$"
      if git clone -q --no-checkout "$url" "$tmp" >&2 && git -C "$tmp" checkout -q --detach "$want" >&2; then
        mv "$tmp" "$cache"
      else
        owned_build_tree_rm "$tmp" "$NEVR_RUNTIME_WORK_ROOT" || true
        echo "vcpkg_root: cannot fetch vcpkg $want from $url into $cache" >&2
        return 1
      fi
    fi
  fi
  printf '%s\n' "$cache"
}

# --cache: the shared cache at the pin, for a caller that needs only the fetch (the release timer's preflight, debt 7cq).
# It prints the cache's path, or fails with pinned_source's message; it makes nothing else.
if [[ "${1:-}" == --cache ]]; then
  pinned_source "$want" || exit 1
  exit 0
fi

if [[ "$have" != "$want" ]]; then
  if [[ -z "$source_root" ]]; then
    source_root=$(pinned_source "$want") || exit 1
  fi
  [[ -d "$source_root/.git" ]] || { echo "vcpkg_root: $source_root is not a vcpkg checkout (clone https://github.com/microsoft/vcpkg there)" >&2; exit 1; }
  mkdir -p "$here/build"
  # Build in a name nothing else uses, then rename: a half-made root is never visible at $root.
  tmp="$here/build/vcpkg-root.new.$$"
  trap 'owned_build_tree_rm "$tmp" "$here/build"' EXIT
  if [[ -d "$root" ]]; then
    git -C "$root" fetch -q "$source_root" "$want" 2>/dev/null || true
    git -C "$root" checkout -q --detach "$want"
  else
    git clone -q --no-checkout "$source_root" "$tmp"
    git -C "$tmp" checkout -q --detach "$want"
    if [[ -x "$source_root/vcpkg" ]]; then
      cp "$source_root/vcpkg" "$tmp/vcpkg"
    else
      "$tmp/bootstrap-vcpkg.sh" -disableMetrics >&2
    fi
    mv "$tmp" "$root"
  fi
  have=$(git -C "$root" rev-parse HEAD)
  [[ "$have" == "$want" ]] || { echo "vcpkg_root: $root is at $have, want $want (.vcpkg-commit)" >&2; exit 1; }
fi
[[ -x "$root/vcpkg" ]] || { echo "vcpkg_root: $root/vcpkg is missing; delete $root and run again" >&2; exit 1; }
echo "$root"
