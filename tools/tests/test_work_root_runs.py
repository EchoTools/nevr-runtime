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
    """The default work root is the sibling `nevr-runtime-work` of the main checkout, from the main checkout and from a
    linked worktree of it; it is never under a home directory; the override wins; the old variable name is refused with
    the rename; the shell and the Python answer agree."""

    def setUp(self) -> None:
        self._tmp = tempfile.TemporaryDirectory()
        self.base = pathlib.Path(os.path.realpath(self._tmp.name))
        self.main = self.base / "nevr-runtime"
        self.main.mkdir()
        self.home = self.base / "home"
        self.home.mkdir()
        self.expected = self.base / "nevr-runtime-work"
        self.git(self.main, "init", "-q", "-b", "main")
        self.git(self.main, "commit", "-q", "--allow-empty", "-m", "one")
        self.linked = self.base / "linked"
        self.git(self.main, "worktree", "add", "-q", "-b", "side", str(self.linked), "HEAD")

    def tearDown(self) -> None:
        self._tmp.cleanup()

    def env(self, **extra: str) -> dict:
        env = {"PATH": os.environ.get("PATH", ""), "HOME": str(self.home), **HERMETIC_GIT}
        env.update(extra)
        return env

    def git(self, cwd: pathlib.Path, *args: str) -> None:
        done = subprocess.run(["git", "-c", "commit.gpgsign=false", *args], cwd=cwd, capture_output=True, text=True,
                              env=self.env(), check=False)
        self.assertEqual(done.returncode, 0, done.stderr)

    def python_root(self, cwd: pathlib.Path, **extra: str) -> subprocess.CompletedProcess:
        code = f"import sys; sys.path.insert(0, {str(REPO / 'tools')!r}); import work_root; print(work_root.work_root())"
        return subprocess.run([sys.executable, "-c", code], cwd=cwd, env=self.env(**extra), capture_output=True,
                              text=True, check=False)

    def shell_root(self, cwd: pathlib.Path, **extra: str) -> subprocess.CompletedProcess:
        return subprocess.run(["bash", "-c", '. "$1"; work_root_path', "_", str(SHELL_LIB)], cwd=cwd,
                              env=self.env(**extra), capture_output=True, text=True, check=False)

    def test_the_default_from_the_main_checkout_is_the_sibling_directory(self) -> None:
        done = self.python_root(self.main)
        self.assertEqual((done.returncode, done.stdout.strip()), (0, str(self.expected)), done.stderr)

    def test_the_default_from_a_linked_worktree_is_the_same_directory(self) -> None:
        done = self.python_root(self.linked)
        self.assertEqual((done.returncode, done.stdout.strip()), (0, str(self.expected)), done.stderr)

    def test_no_home_directory_is_in_the_default(self) -> None:
        for cwd in (self.main, self.linked):
            done = self.python_root(cwd)
            self.assertNotIn(str(self.home), done.stdout, "the default names the home directory")

    def test_the_override_wins_over_the_checkout(self) -> None:
        done = self.python_root(self.main, NEVR_RUNTIME_WORK_ROOT="/x/root")
        self.assertEqual((done.returncode, done.stdout.strip()), (0, "/x/root"), done.stderr)

    def test_the_old_name_alone_is_refused_and_the_message_names_the_rename(self) -> None:
        done = self.python_root(self.main, NEVR_WORK_ROOT="/x/old")
        self.assertNotEqual(done.returncode, 0, "the old variable alone must not pick a root")
        self.assertIn(RENAME_FRAGMENT, done.stderr)
        self.assertIn("renamed", done.stderr)

    def test_outside_a_checkout_without_an_override_it_fails_and_names_the_variable(self) -> None:
        done = self.python_root(self.base)
        self.assertNotEqual(done.returncode, 0, "no checkout and no override must be an error, not a home directory")
        self.assertIn(RENAME_FRAGMENT, done.stderr)

    def test_the_shell_answers_what_python_answers_from_both_places(self) -> None:
        for cwd in (self.main, self.linked):
            py = self.python_root(cwd)
            sh = self.shell_root(cwd)
            self.assertEqual((sh.returncode, sh.stdout.strip()), (0, py.stdout.strip()), sh.stderr)

    def test_the_shell_override_wins_and_the_old_name_is_refused(self) -> None:
        sh = self.shell_root(self.main, NEVR_RUNTIME_WORK_ROOT="/x/root")
        self.assertEqual((sh.returncode, sh.stdout.strip()), (0, "/x/root"), sh.stderr)
        old = self.shell_root(self.main, NEVR_WORK_ROOT="/x/old")
        self.assertNotEqual(old.returncode, 0)
        self.assertIn(RENAME_FRAGMENT, old.stderr)


if __name__ == "__main__":
    unittest.main()
