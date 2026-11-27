# ADR 0044 recorded reason: tests the work root's run folders through the Python helper tools/work_root.py, which stays until #2132 ports it.
"""tools/work_root.py run roots: run_root_make and run_root_remove call build/go-tools/run-root, the one implementation. A run root that is a link, outside run-roots, or misnamed is refused with its canary intact.
"""

from __future__ import annotations

import os
import pathlib
import subprocess
import sys
import tempfile
import unittest
from unittest import mock

REPO = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO / "tools"))

import work_root  # noqa: E402
from work_root import RunRootRefused, run_root_make, run_root_remove  # noqa: E402



class RunRootTests(unittest.TestCase):
    def setUp(self) -> None:
        self._tmp = tempfile.TemporaryDirectory()
        self.base = pathlib.Path(self._tmp.name)
        self.work = self.base / "work"
        self.work.mkdir()
        self.canary = self.base / "canary"
        self.canary.mkdir()
        (self.canary / "keep.txt").write_text("canary\n")
        self._env = mock.patch.dict(os.environ, {work_root.ENV_VAR: str(self.work)})
        self._env.start()

    def tearDown(self) -> None:
        self._env.stop()
        self._tmp.cleanup()

    def test_make_then_remove_removes_that_run_root_only(self) -> None:
        made = run_root_make("unit")
        self.assertRegex(made.name, r"^unit-\d{8}T\d{6}Z-\d+$")
        self.assertEqual(made.parent, self.work / "run-roots")
        (made / "scratch.txt").write_text("x")
        run_root_remove(made)
        self.assertFalse(os.path.lexists(made))
        self.assertTrue((self.work / "run-roots").is_dir())

    def test_link_run_root_is_refused_and_canary_survives(self) -> None:
        runs = self.work / "run-roots"
        runs.mkdir()
        link = runs / "unit-20261114T030405Z-1"
        os.symlink(self.canary, link)
        with self.assertRaises(RunRootRefused):
            run_root_remove(link)
        self.assertEqual((self.canary / "keep.txt").read_text(), "canary\n")

    def test_run_root_outside_run_roots_is_refused(self) -> None:
        outside = self.work / "unit-20261114T030405Z-2"
        outside.mkdir()
        with self.assertRaises(RunRootRefused):
            run_root_remove(outside)
        self.assertTrue(outside.is_dir())

    def test_misnamed_run_root_is_refused(self) -> None:
        runs = self.work / "run-roots"
        runs.mkdir()
        bad = runs / "Not A Name"
        bad.mkdir()
        with self.assertRaises(RunRootRefused):
            run_root_remove(bad)
        self.assertTrue(bad.is_dir())

    def test_dot_dot_path_is_refused(self) -> None:
        made = run_root_make("unit")
        with self.assertRaises(RunRootRefused):
            run_root_remove(str(made) + "/..")
        self.assertTrue(made.is_dir())

    def test_run_roots_directory_that_is_a_link_is_refused(self) -> None:
        elsewhere = self.base / "elsewhere"
        elsewhere.mkdir()
        (elsewhere / "unit-20261114T030405Z-3").mkdir()
        os.symlink(elsewhere, self.work / "run-roots")
        with self.assertRaises(RunRootRefused):
            run_root_remove(self.work / "run-roots" / "unit-20261114T030405Z-3")
        self.assertTrue((elsewhere / "unit-20261114T030405Z-3").is_dir())


HERMETIC_GIT = {
    "GIT_CONFIG_GLOBAL": "/dev/null", "GIT_CONFIG_NOSYSTEM": "1",
    "GIT_AUTHOR_NAME": "t", "GIT_AUTHOR_EMAIL": "t@example.invalid",
    "GIT_COMMITTER_NAME": "t", "GIT_COMMITTER_EMAIL": "t@example.invalid",
}
RENAME_FRAGMENT = "NEVR_RUNTIME_WORK_ROOT"
SHELL_LIB = REPO / "tools" / "lib" / "work_root.sh"


class WorkRootDefaultTests(unittest.TestCase):
    """The default work root is the per-user cache root: $XDG_CACHE_HOME/nevr-runtime-work, else
    $HOME/.cache/nevr-runtime-work (a relative XDG_CACHE_HOME is ignored, as the XDG Base Directory specification says).
    It is the same from the main checkout, a linked worktree and a directory in no checkout, and never beside the main
    checkout; the override wins; the old variable name is refused with the rename; with no root to name the tool stops
    naming the variable; the shell and the Python answer agree."""

    def setUp(self) -> None:
        self._tmp = tempfile.TemporaryDirectory()
        self.base = pathlib.Path(os.path.realpath(self._tmp.name))
        self.main = self.base / "nevr-runtime"
        self.main.mkdir()
        self.home = self.base / "home"
        self.home.mkdir()
        self.cache = self.base / "cache"
        self.outside = self.base / "outside"
        self.outside.mkdir()
        self.home_root = self.home / ".cache" / "nevr-runtime-work"
        self.cache_root = self.cache / "nevr-runtime-work"
        self.beside = self.base / "nevr-runtime-work"
        self.git(self.main, "init", "-q", "-b", "main")
        self.git(self.main, "commit", "-q", "--allow-empty", "-m", "one")
        self.linked = self.base / "linked"
        self.git(self.main, "worktree", "add", "-q", "-b", "side", str(self.linked), "HEAD")
        self.places = (self.main, self.linked, self.outside)

    def tearDown(self) -> None:
        self._tmp.cleanup()

    def env(self, drop: tuple = (), **extra: str) -> dict:
        env = {"PATH": os.environ.get("PATH", ""), "HOME": str(self.home), **HERMETIC_GIT}
        env.update(extra)
        for key in drop:
            env.pop(key, None)
        return env

    def git(self, cwd: pathlib.Path, *args: str) -> None:
        done = subprocess.run(["git", "-c", "commit.gpgsign=false", *args], cwd=cwd, capture_output=True, text=True,
                              env=self.env(), check=False)
        self.assertEqual(done.returncode, 0, done.stderr)

    def python_root(self, cwd: pathlib.Path, drop: tuple = (), **extra: str) -> subprocess.CompletedProcess:
        code = f"import sys; sys.path.insert(0, {str(REPO / 'tools')!r}); import work_root; print(work_root.work_root())"
        return subprocess.run([sys.executable, "-c", code], cwd=cwd, env=self.env(drop, **extra), capture_output=True,
                              text=True, check=False)

    def shell_root(self, cwd: pathlib.Path, drop: tuple = (), **extra: str) -> subprocess.CompletedProcess:
        return subprocess.run(["bash", "-c", '. "$1"; work_root_path', "_", str(SHELL_LIB)], cwd=cwd,
                              env=self.env(drop, **extra), capture_output=True, text=True, check=False)

    def assert_root(self, done: subprocess.CompletedProcess, want) -> None:
        self.assertEqual((done.returncode, done.stdout.strip()), (0, str(want)), done.stderr)

    def test_the_default_is_under_the_home_cache_from_every_place(self) -> None:
        for reader in (self.python_root, self.shell_root):
            for cwd in self.places:
                with self.subTest(reader=reader.__name__, cwd=str(cwd)):
                    self.assert_root(reader(cwd), self.home_root)

    def test_the_default_is_under_the_xdg_cache_home_when_it_is_set(self) -> None:
        for reader in (self.python_root, self.shell_root):
            for cwd in self.places:
                with self.subTest(reader=reader.__name__, cwd=str(cwd)):
                    self.assert_root(reader(cwd, XDG_CACHE_HOME=str(self.cache)), self.cache_root)

    def test_trailing_slashes_give_the_path_the_go_reader_prints(self) -> None:
        # Go's filepath.Join drops trailing slashes (runroot TestWorkRootDropsTrailingSlashes pins the same strings), so
        # every reader prints one string for one directory, with no "//".
        for reader in (self.python_root, self.shell_root):
            with self.subTest(reader=reader.__name__, base="XDG_CACHE_HOME"):
                self.assert_root(reader(self.main, XDG_CACHE_HOME=str(self.cache) + "//"), self.cache_root)
            with self.subTest(reader=reader.__name__, base="HOME"):
                self.assert_root(reader(self.main, HOME=str(self.home) + "/"), self.home_root)

    def test_a_relative_xdg_cache_home_is_ignored(self) -> None:
        for reader in (self.python_root, self.shell_root):
            with self.subTest(reader=reader.__name__):
                self.assert_root(reader(self.main, XDG_CACHE_HOME="rel/cache"), self.home_root)

    def test_the_default_is_never_beside_the_main_checkout(self) -> None:
        for reader in (self.python_root, self.shell_root):
            for cwd in (self.main, self.linked):
                with self.subTest(reader=reader.__name__, cwd=str(cwd)):
                    self.assertNotEqual(reader(cwd).stdout.strip(), str(self.beside))

    def test_with_no_root_to_name_it_fails_and_names_the_variable(self) -> None:
        for reader in (self.python_root, self.shell_root):
            with self.subTest(reader=reader.__name__):
                done = reader(self.main, drop=("HOME",))
                self.assertNotEqual(done.returncode, 0, "no override, no cache directory and no HOME must be an error")
                self.assertIn(RENAME_FRAGMENT, done.stderr)

    def test_the_override_wins_over_the_default(self) -> None:
        for reader in (self.python_root, self.shell_root):
            with self.subTest(reader=reader.__name__):
                self.assert_root(reader(self.main, NEVR_RUNTIME_WORK_ROOT="/x/root", XDG_CACHE_HOME=str(self.cache)),
                                 "/x/root")

    def test_the_environment_a_caller_names_is_the_one_read(self) -> None:
        # work_root(environ) names the root another process will see (run_tool_tests.py builds its children's
        # environment): the default comes from that environment, not from this process's.
        got = work_root.work_root({"HOME": "/named/home"})
        self.assertEqual(got, pathlib.Path("/named/home/.cache/nevr-runtime-work"))
        got = work_root.work_root({"HOME": "/named/home", "XDG_CACHE_HOME": "/named/cache"})
        self.assertEqual(got, pathlib.Path("/named/cache/nevr-runtime-work"))

    def test_the_old_name_alone_is_refused_and_the_message_names_the_rename(self) -> None:
        for reader in (self.python_root, self.shell_root):
            with self.subTest(reader=reader.__name__):
                done = reader(self.main, NEVR_WORK_ROOT="/x/old")
                self.assertNotEqual(done.returncode, 0, "the old variable alone must not pick a root")
                self.assertIn(RENAME_FRAGMENT, done.stderr)
                self.assertIn("renamed", done.stderr)


if __name__ == "__main__":
    unittest.main()
