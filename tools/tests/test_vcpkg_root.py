"""Each checkout installs with its own vcpkg root, so concurrent builds do not share a vcpkg lock."""
from __future__ import annotations

import json
import os
import pathlib
import re
import shutil
import subprocess
import tempfile
import unittest

REPO = pathlib.Path(__file__).resolve().parents[2]
SCRIPT = REPO / "tools/vcpkg_root.sh"



def copy_script_with_lib(src, dst):
    """Copy a tool script and the lib/owned.sh it sources, beside it under dst's lib/ (the script sources it by path)."""
    dst = pathlib.Path(dst)
    shutil.copy(src, dst)
    (dst.parent / "lib").mkdir(exist_ok=True)
    shutil.copy(REPO / "tools/lib/owned.sh", dst.parent / "lib/owned.sh")


def git(*args, cwd):
    subprocess.run(["git", "-c", "user.name=t", "-c", "user.email=t@example.invalid", *args], cwd=cwd,
                   check=True, capture_output=True, text=True)


class VcpkgRootTest(unittest.TestCase):
    def setUp(self):
        self.tmp = pathlib.Path(tempfile.mkdtemp(prefix="vcpkg-root-test-"))
        self.addCleanup(shutil.rmtree, self.tmp, ignore_errors=True)
        self.source = self.tmp / "source"
        self.source.mkdir()
        git("init", "-q", cwd=self.source)
        (self.source / "vcpkg").write_text("#!/bin/sh\nexit 0\n")
        (self.source / "vcpkg").chmod(0o755)
        git("add", "-A", cwd=self.source)
        git("commit", "-q", "-m", "pin", cwd=self.source)
        self.commit = subprocess.run(["git", "rev-parse", "HEAD"], cwd=self.source, check=True,
                                     capture_output=True, text=True).stdout.strip()

    def checkout(self, name):
        root = self.tmp / name
        (root / "tools").mkdir(parents=True)
        copy_script_with_lib(SCRIPT, root / "tools/vcpkg_root.sh")
        (root / ".vcpkg-commit").write_text(self.commit + "\n")
        return root

    def run_script(self, checkout):
        env = dict(os.environ, NEVR_VCPKG_SOURCE=str(self.source))
        return subprocess.run([str(checkout / "tools/vcpkg_root.sh")], env=env, capture_output=True, text=True)

    def test_a_checkout_gets_its_own_root_on_the_pinned_revision(self):
        a, b = self.checkout("a"), self.checkout("b")
        ra, rb = self.run_script(a), self.run_script(b)
        self.assertEqual(ra.returncode, 0, ra.stderr)
        self.assertEqual(rb.returncode, 0, rb.stderr)
        self.assertEqual(ra.stdout.strip(), str(a.resolve() / "build/vcpkg-root"))
        self.assertEqual(rb.stdout.strip(), str(b.resolve() / "build/vcpkg-root"))
        self.assertNotEqual(ra.stdout, rb.stdout)
        for out in (ra.stdout, rb.stdout):
            root = pathlib.Path(out.strip())
            head = subprocess.run(["git", "-C", str(root), "rev-parse", "HEAD"], capture_output=True, text=True)
            self.assertEqual(head.stdout.strip(), self.commit)
            self.assertTrue(os.access(root / "vcpkg", os.X_OK))

    def test_a_second_call_reuses_the_root(self):
        a = self.checkout("a")
        first = self.run_script(a)
        self.assertEqual(first.returncode, 0, first.stderr)
        marker = pathlib.Path(first.stdout.strip()) / "buildtrees-marker"
        marker.write_text("kept")
        second = self.run_script(a)
        self.assertEqual(second.returncode, 0, second.stderr)
        self.assertEqual(marker.read_text(), "kept")

    def test_a_missing_source_fails_loudly(self):
        a = self.checkout("a")
        env = dict(os.environ, NEVR_VCPKG_SOURCE=str(self.tmp / "nope"))
        r = subprocess.run([str(a / "tools/vcpkg_root.sh")], env=env, capture_output=True, text=True)
        self.assertNotEqual(r.returncode, 0)
        self.assertIn("not a vcpkg checkout", r.stderr)

    def test_an_unset_vcpkg_root_fails_naming_it(self):
        a = self.checkout("a")
        env = {k: v for k, v in os.environ.items() if k not in ("VCPKG_ROOT", "NEVR_VCPKG_SOURCE")}
        r = subprocess.run([str(a / "tools/vcpkg_root.sh")], env=env, capture_output=True, text=True)
        self.assertNotEqual(r.returncode, 0)
        self.assertIn("VCPKG_ROOT is not set", r.stderr)
        self.assertFalse((a / "build/vcpkg-root").exists())

    def run_named(self, checkout, *args):
        env = dict(os.environ, NEVR_VCPKG_SOURCE=str(self.source))
        return subprocess.run([str(checkout / "tools/vcpkg_root.sh"), *args], env=env, capture_output=True, text=True)

    def test_a_named_root_is_its_own_directory_and_leaves_the_default_root_alone(self):
        a = self.checkout("a")
        r = self.run_named(a, "vcpkg-root-quest-host")
        self.assertEqual(r.returncode, 0, r.stderr)
        root = pathlib.Path(r.stdout.strip())
        self.assertEqual(root, a.resolve() / "build/vcpkg-root-quest-host")
        self.assertTrue(os.access(root / "vcpkg", os.X_OK))
        self.assertFalse((a / "build/vcpkg-root").exists())

    def test_a_root_name_that_leaves_the_build_directory_is_refused(self):
        a = self.checkout("a")
        for bad in ("../escape", "a/b", ".."):
            r = self.run_named(a, bad)
            self.assertNotEqual(r.returncode, 0, bad)
            self.assertIn("vcpkg root name", r.stderr, bad)
        self.assertFalse((a / "build").exists())

    def test_the_quest_host_install_has_its_own_root_so_the_mingw_root_lock_cannot_delay_it(self):
        # #1408: vcpkg takes flock(2) on <root>/.vcpkg-root for a whole install, and a child it started can hold
        # that lock after it exits. The quest-host install must not share the mingw install's root.
        justfile = (REPO / "justfile").read_text()
        mingw = re.search(r"^_vcpkg-mingw: go-tools\n((?:[ \t]+.*\n|\n)*)", justfile, re.M)
        quest = re.search(r"^_vcpkg-quest-host: go-tools\n((?:[ \t]+.*\n|\n)*)", justfile, re.M)
        self.assertIsNotNone(mingw, "justfile no longer has a _vcpkg-mingw recipe")
        self.assertIsNotNone(quest, "justfile no longer has a _vcpkg-quest-host recipe")
        self.assertRegex(mingw.group(1), r'vcpkg_root\.sh"\)', "_vcpkg-mingw is the default root (no argument)")
        named = re.search(r'vcpkg_root\.sh" ([A-Za-z0-9._-]+)\)', quest.group(1))
        self.assertIsNotNone(named, "_vcpkg-quest-host must name its own vcpkg root")
        self.assertNotEqual(named.group(1), "vcpkg-root")
        self.assertIn('./vcpkg install', quest.group(1))

    def test_the_install_recipe_uses_the_checkout_root_and_configure_does_not_reinstall(self):
        justfile = (REPO / "justfile").read_text()
        recipe = justfile[justfile.index("_vcpkg-mingw:"):]
        recipe = recipe[:recipe.index("\n\n") if "\n\n" in recipe else len(recipe)]
        self.assertIn("tools/vcpkg_root.sh", recipe)
        self.assertNotIn('cd "$HOME/.vcpkg"', recipe)
        presets = json.loads((REPO / "CMakePresets.json").read_text())
        base = next(p for p in presets["configurePresets"] if p["name"] == "mingw-base")
        self.assertEqual(base["cacheVariables"]["VCPKG_MANIFEST_INSTALL"], "OFF")
        self.assertRegex(justfile, re.compile(r"worktree-setup:\n    tools/worktree-setup\.sh\n    tools/vcpkg_root\.sh"))


if __name__ == "__main__":
    unittest.main()
