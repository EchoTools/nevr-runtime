"""The work root: where every tool of this repository keeps what it writes outside the checkout.

The root is $NEVR_RUNTIME_WORK_ROOT, else `nevr-runtime-work` beside the main checkout: the parent of
`git rev-parse --path-format=absolute --git-common-dir`, so `<main checkout>/../nevr-runtime-work`, the same
directory from every worktree of one clone. It is never under a home directory. Outside a checkout with no override
there is no default, and the tool stops (WorkRootUnknown). The old name NEVR_WORK_ROOT alone is refused, with the
rename. The shell side is tools/lib/work_root.sh, the Go side tools/internal/runroot (WorkRoot); each language has
one definition of this rule, and tests/test_work_root_runs.py checks that the shell and this module agree.

A directory a tool creates under the root carries a README.md saying what it is for, whose it is and
when it is removed (AGENTS.md, "Working practices for every agent"). `ensure_dir` makes the
directory and writes that README at the top-level directory under the root and at the root itself;
it never overwrites a README that exists.
"""

from __future__ import annotations

import contextlib
import getpass
import os
import pathlib
import re
import subprocess

ENV_VAR = "NEVR_RUNTIME_WORK_ROOT"
OLD_ENV_VAR = "NEVR_WORK_ROOT"
ROOT_NAME = "nevr-runtime-work"

ROOT_PURPOSE = "Working files of the nevr-runtime tools and the agents that run them."
ROOT_REMOVED = "each item when its named end comes; its creator removes it that turn."


class WorkRootUnknown(RuntimeError):
    """The work root cannot be named: no override, no git checkout to take the default from, or the old variable alone."""


def _checkout_root() -> pathlib.Path:
    """The default: the sibling of the main checkout. git-common-dir is the main checkout's .git in every worktree of the
    clone, so its grandparent's sibling is the same directory from each of them."""
    try:
        done = subprocess.run(["git", "rev-parse", "--path-format=absolute", "--git-common-dir"],
                              capture_output=True, text=True, check=False)
    except OSError as err:
        raise WorkRootUnknown(f"{ENV_VAR} is not set and git cannot be run ({err}): set {ENV_VAR}") from err
    if done.returncode != 0:
        raise WorkRootUnknown(f"{ENV_VAR} is not set and this is not a git checkout, so there is no default work root: "
                              f"set {ENV_VAR}")
    common = pathlib.Path(done.stdout.strip())
    return common.parent.parent / ROOT_NAME


def work_root(environ=None) -> pathlib.Path:
    """$NEVR_RUNTIME_WORK_ROOT, else the sibling nevr-runtime-work of the main checkout. Read on every call, so a test can
    set the variable. The old name alone is refused, because a stale shell would otherwise pick another root silently.
    `environ` is the environment the variables are read from (os.environ when None): a caller that builds another
    process's environment names the root that process will see."""
    if environ is None:
        environ = os.environ
    override = environ.get(ENV_VAR)
    if override:
        return pathlib.Path(override)
    if environ.get(OLD_ENV_VAR):
        raise WorkRootUnknown(f"{OLD_ENV_VAR} is set and {ENV_VAR} is not: the variable was renamed to {ENV_VAR}; "
                              f"set {ENV_VAR} and unset {OLD_ENV_VAR}")
    return _checkout_root()


def _owner() -> str:
    try:
        return getpass.getuser()
    except (KeyError, OSError):
        return "the user who ran the tool"


def _write_readme(directory: pathlib.Path, purpose: str, removed: str) -> None:
    readme = directory / "README.md"
    text = f"# {directory.name}\n\n{purpose}\n\nOwner: {_owner()}\nRemoved: {removed}\n"
    try:
        with open(readme, "x", encoding="utf-8") as handle:
            handle.write(text)
    except FileExistsError:
        pass


def ensure_dir(path: pathlib.Path, purpose: str, removed: str) -> pathlib.Path:
    """Create `path` (and its parents). When it is under the work root, write the README of the
    top-level directory it sits in, from `purpose` and `removed`, and the root's own if it is missing.
    A path outside the root (a per-tool override) is only created. Raises OSError, loud, when the
    directory or a README cannot be written."""
    path = pathlib.Path(path)
    path.mkdir(parents=True, exist_ok=True)
    root = work_root()
    try:
        relative = path.resolve().relative_to(root.resolve())
    except ValueError:
        return path
    root.mkdir(parents=True, exist_ok=True)
    _write_readme(root, ROOT_PURPOSE, ROOT_REMOVED)
    if relative.parts:
        _write_readme(root / relative.parts[0], purpose, removed)
    return path


def test_scratch() -> pathlib.Path:
    """The directory the tools' own tests make their temporary directories in (each test removes its
    own when the test ends)."""
    return ensure_dir(
        work_root() / "test-scratch",
        "Temporary directories of the tests under tools/tests; each test removes its own when it ends.",
        "a directory in here left behind by an interrupted test run can be removed at any time; this directory when no test run is live.",
    )


class RunRootRefused(RuntimeError):
    """A run root the Go tool refused (make or remove). Nothing was removed."""


REPO = pathlib.Path(__file__).resolve().parents[1]
RUN_ROOT_BINARY = REPO / "build" / "go-tools" / "run-root"


def run_root_binary() -> pathlib.Path:
    """build/go-tools/run-root, the one implementation of run-root make and remove (tools/internal/runroot). It is built
    from tools/cmd/run-root when missing, with the same command `just go-tools` runs for it."""
    if not RUN_ROOT_BINARY.exists():
        out = REPO / "build" / "go-tools"
        out.mkdir(parents=True, exist_ok=True)
        subprocess.run(["go", "-C", str(REPO / "tools"), "build", "-trimpath", "-o", str(out) + os.sep, "./cmd/run-root"],
                       check=True)
    return RUN_ROOT_BINARY


def run_root_make(label: str) -> pathlib.Path:
    """Make a run root under the work root with the Go tool; returns its path."""
    done = subprocess.run([str(run_root_binary()), "make", label], capture_output=True, text=True, check=False)
    if done.returncode != 0:
        raise RunRootRefused(f"run-root make {label}: {done.stderr.strip() or done.returncode}")
    return pathlib.Path(done.stdout.strip())


def run_root_remove(path) -> None:
    """Remove one run root with the Go tool, which makes the checks of runroot.Remove. Refused means nothing removed."""
    done = subprocess.run([str(run_root_binary()), "remove", str(path)], capture_output=True, text=True, check=False)
    if done.returncode != 0:
        raise RunRootRefused(f"run-root remove {path}: {done.stderr.strip() or done.returncode}")


@contextlib.contextmanager
def run_root(label: str):
    """A run root for the length of a with-block: made by the Go tool, removed once by it on exit."""
    path = run_root_make(label)
    try:
        yield path
    finally:
        run_root_remove(path)


class RunRootDir:
    """What make_test_dir returns: `name` is a run root made by the Go tool. cleanup() (or leaving a with-block) removes it
    with the Go tool's remove; nothing else deletes it."""

    def __init__(self, label: str) -> None:
        self.path: pathlib.Path | None = run_root_make(label)
        self.name = str(self.path)

    def cleanup(self) -> None:
        if self.path is not None:
            run_root_remove(self.path)
            self.path = None

    def __enter__(self) -> str:
        return self.name

    def __exit__(self, *exc: object) -> None:
        self.cleanup()


def make_test_dir(prefix: str = "tmp-") -> RunRootDir:
    """A run root (made by the Go tool) for a test's scratch. The label is the prefix reduced to the characters a run root
    label allows; the directory is removed by cleanup() or on leaving a with-block."""
    label = re.sub(r"[^a-z0-9-]+", "-", prefix.lower()).strip("-") or "tmp"
    return RunRootDir(label[:64])
