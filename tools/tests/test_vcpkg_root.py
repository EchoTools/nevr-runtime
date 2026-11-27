"""Each checkout installs with its own vcpkg root, so concurrent builds do not share a vcpkg lock."""
from __future__ import annotations

import json
import os
import pathlib
import re
import shutil
import subprocess
import tempfile
import time
import unittest

REPO = pathlib.Path(__file__).resolve().parents[2]
SCRIPT = REPO / "tools/vcpkg_root.sh"



def copy_script_with_lib(src, dst):
    """Copy a tool script and the lib/ files it sources (owned.sh, work_root.sh), beside it under dst's lib/."""
    dst = pathlib.Path(dst)
    shutil.copy(src, dst)
    (dst.parent / "lib").mkdir(exist_ok=True)
    for lib in ("owned.sh", "work_root.sh"):
        shutil.copy(REPO / "tools/lib" / lib, dst.parent / "lib" / lib)


def git(*args, cwd):
    subprocess.run(["git", "-c", "user.name=t", "-c", "user.email=t@example.invalid", *args], cwd=cwd,
                   check=True, capture_output=True, text=True)


def git_head(path):
    """The commit a checkout is at, or None when path is not a git checkout."""
    r = subprocess.run(["git", "-C", str(path), "rev-parse", "HEAD"], capture_output=True, text=True)
    return r.stdout.strip() if r.returncode == 0 else None


class VcpkgRootTest(unittest.TestCase):
    def setUp(self):
        self.tmp = pathlib.Path(tempfile.mkdtemp(prefix="vcpkg-root-test-"))
        self.addCleanup(shutil.rmtree, self.tmp, ignore_errors=True)
        self.source = self.tmp / "source"
        self.source.mkdir()
        git("init", "-q", cwd=self.source)
        (self.source / "vcpkg").write_text("#!/bin/sh\nexit 0\n")
        (self.source / "README.md").write_text("upstream readme\n")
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

    def fetch_env(self, **extra):
        """No VCPKG_ROOT and no NEVR_VCPKG_SOURCE: the pinned commit comes from NEVR_VCPKG_URL into the work root's cache."""
        env = {k: v for k, v in os.environ.items()
               if k not in ("VCPKG_ROOT", "NEVR_VCPKG_SOURCE", "NEVR_VCPKG_URL", "NEVR_RUNTIME_WORK_ROOT", "NEVR_WORK_ROOT")}
        env["NEVR_RUNTIME_WORK_ROOT"] = str(self.tmp / "work")
        env["NEVR_VCPKG_URL"] = str(self.source)
        env.update(extra)
        return env

    def test_an_unset_vcpkg_root_fetches_the_pinned_commit_into_the_work_root_cache(self):
        a = self.checkout("a")
        r = subprocess.run([str(a / "tools/vcpkg_root.sh")], env=self.fetch_env(), capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertEqual(r.stdout, f"{a.resolve() / 'build/vcpkg-root'}\n")
        self.assertEqual(git_head(self.tmp / "work/vcpkg-cache/vcpkg"), self.commit)
        self.assertEqual(git_head(a / "build/vcpkg-root"), self.commit)
        self.assertTrue(os.access(a / "build/vcpkg-root/vcpkg", os.X_OK))
        self.assertEqual((a / "build/vcpkg-root/README.md").read_text(), "upstream readme\n")
        self.assertEqual((self.tmp / "work/vcpkg-cache/vcpkg/README.md").read_text(), "upstream readme\n")
        # AGENTS.md: a directory directly under the work root carries a README saying what it is for and when it goes.
        readme = (self.tmp / "work/vcpkg-cache/README.md").read_text()
        self.assertIn("vcpkg cache", readme)
        self.assertIn("Removed:", readme)

    def test_the_cache_is_kept_and_moved_to_a_new_pin_without_a_second_clone(self):
        a = self.checkout("a")
        env = self.fetch_env()
        first = subprocess.run([str(a / "tools/vcpkg_root.sh")], env=env, capture_output=True, text=True)
        self.assertEqual(first.returncode, 0, first.stderr)
        marker = self.tmp / "work/vcpkg-cache/vcpkg/cache-marker"
        marker.write_text("kept")
        again = subprocess.run([str(a / "tools/vcpkg_root.sh")], env=env, capture_output=True, text=True)
        self.assertEqual(again.returncode, 0, again.stderr)
        self.assertEqual(marker.read_text(), "kept")
        (self.source / "vcpkg-next.txt").write_text("next\n")
        git("add", "-A", cwd=self.source)
        git("commit", "-q", "-m", "next", cwd=self.source)
        next_commit = git_head(self.source)
        (a / ".vcpkg-commit").write_text(next_commit + "\n")
        moved = subprocess.run([str(a / "tools/vcpkg_root.sh")], env=env, capture_output=True, text=True)
        self.assertEqual(moved.returncode, 0, moved.stderr)
        self.assertEqual(git_head(self.tmp / "work/vcpkg-cache/vcpkg"), next_commit)
        self.assertEqual(git_head(a / "build/vcpkg-root"), next_commit)
        self.assertEqual(marker.read_text(), "kept")

    def test_a_fetch_that_fails_against_an_existing_cache_stops_and_moves_nothing(self):
        a = self.checkout("a")
        env = self.fetch_env()
        first = subprocess.run([str(a / "tools/vcpkg_root.sh")], env=env, capture_output=True, text=True)
        self.assertEqual(first.returncode, 0, first.stderr)
        (self.source / "vcpkg-next.txt").write_text("next\n")
        git("add", "-A", cwd=self.source)
        git("commit", "-q", "-m", "next", cwd=self.source)
        next_commit = git_head(self.source)
        (a / ".vcpkg-commit").write_text(next_commit + "\n")
        r = subprocess.run([str(a / "tools/vcpkg_root.sh")], env=self.fetch_env(NEVR_VCPKG_URL=str(self.tmp / "gone")),
                           capture_output=True, text=True)
        self.assertNotEqual(r.returncode, 0)
        self.assertIn(f"cannot fetch vcpkg {next_commit}", r.stderr)
        # The fetch failure is the last thing the script says: it stops there, and does not go on to a checkout.
        self.assertTrue(r.stderr.strip().splitlines()[-1].startswith("vcpkg_root: cannot fetch vcpkg"), r.stderr)
        self.assertEqual(git_head(self.tmp / "work/vcpkg-cache/vcpkg"), self.commit)
        self.assertEqual(git_head(a / "build/vcpkg-root"), self.commit)

    def test_the_cache_mode_prints_the_cache_at_the_pin_and_makes_no_root(self):
        a = self.checkout("a")
        r = subprocess.run([str(a / "tools/vcpkg_root.sh"), "--cache"], env=self.fetch_env(), capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertEqual(r.stdout, f"{self.tmp / 'work/vcpkg-cache/vcpkg'}\n")
        self.assertEqual(git_head(self.tmp / "work/vcpkg-cache/vcpkg"), self.commit)
        self.assertFalse((a / "build").exists())

    def test_the_cache_mode_fails_with_the_fetch_message_and_prints_nothing_when_the_repository_is_missing(self):
        a = self.checkout("a")
        r = subprocess.run([str(a / "tools/vcpkg_root.sh"), "--cache"],
                           env=self.fetch_env(NEVR_VCPKG_URL=str(self.tmp / "no-such-repo")), capture_output=True, text=True)
        self.assertNotEqual(r.returncode, 0)
        self.assertIn("cannot fetch vcpkg", r.stderr)
        self.assertEqual(r.stdout, "")
        self.assertFalse((a / "build").exists())

    def test_a_run_waits_while_another_holds_the_cache_lock(self):
        a = self.checkout("a")
        cache_dir = self.tmp / "work/vcpkg-cache"
        cache_dir.mkdir(parents=True)
        ready = self.tmp / "ready"
        holder = subprocess.Popen(["flock", str(cache_dir / ".lock"), "-c", f"touch {ready}; sleep 5"])
        try:
            for _ in range(200):
                if ready.exists():
                    break
                time.sleep(0.05)
            self.assertTrue(ready.exists(), "the holder never took the lock")
            with self.assertRaises(subprocess.TimeoutExpired):
                subprocess.run([str(a / "tools/vcpkg_root.sh")], env=self.fetch_env(), capture_output=True,
                               text=True, timeout=2)
        finally:
            holder.wait(timeout=60)
        r = subprocess.run([str(a / "tools/vcpkg_root.sh")], env=self.fetch_env(), capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stderr)

    def test_an_unreachable_repository_fails_naming_it_and_leaves_no_root(self):
        a = self.checkout("a")
        missing = str(self.tmp / "no-such-repo")
        r = subprocess.run([str(a / "tools/vcpkg_root.sh")], env=self.fetch_env(NEVR_VCPKG_URL=missing),
                           capture_output=True, text=True)
        self.assertNotEqual(r.returncode, 0)
        self.assertIn("cannot fetch vcpkg", r.stderr)
        self.assertIn(missing, r.stderr)
        self.assertNotIn("is not a vcpkg checkout", r.stderr)
        self.assertFalse((a / "build/vcpkg-root").exists())
        self.assertFalse((self.tmp / "work/vcpkg-cache/vcpkg").exists())
        self.assertEqual(list((self.tmp / "work/vcpkg-cache").glob("vcpkg.new.*")), [])

    def test_no_work_root_and_no_vcpkg_root_fails_naming_both(self):
        a = self.checkout("a")
        env = self.fetch_env()
        # No root to name: no override and no per-user cache root (XDG_CACHE_HOME, else HOME; tools/lib/work_root.sh).
        for name in ("NEVR_RUNTIME_WORK_ROOT", "XDG_CACHE_HOME", "HOME"):
            env.pop(name, None)
        r = subprocess.run([str(a / "tools/vcpkg_root.sh")], env=env, capture_output=True, text=True)
        self.assertNotEqual(r.returncode, 0)
        self.assertIn("VCPKG_ROOT is not set", r.stderr)
        self.assertIn("NEVR_RUNTIME_WORK_ROOT", r.stderr)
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


def recipe_body(justfile, name):
    """The body of a just recipe, by its header line (the lines indented under it, up to the next blank line)."""
    m = re.search(r"^" + re.escape(name) + r"\b[^\n]*\n((?:[ \t]+.*\n|\n)*)", justfile, re.M)
    assert m, f"justfile has no {name} recipe"
    return m.group(1)


class QuestVcpkgRootTest(unittest.TestCase):
    """The Quest configure and the pin check read the vcpkg root through tools/vcpkg_root.sh when VCPKG_ROOT is unset (J1771)."""

    def test_every_android_configure_recipe_exports_the_quest_vcpkg_root(self):
        justfile = (REPO / "justfile").read_text()
        for recipe in ("configure-android", "build-android-observe", "_quest-apk"):
            with self.subTest(recipe=recipe):
                body = recipe_body(justfile, recipe)
                self.assertIn('vcpkg="$(just _quest-vcpkg-root)"', body)
                self.assertIn('export VCPKG_ROOT="$vcpkg"', body)
                self.assertLess(body.index('export VCPKG_ROOT="$vcpkg"'), body.index("cmake --preset"), recipe)
                self.assertLess(body.index('vcpkg="$(just _quest-vcpkg-root)"'), body.index('export VCPKG_ROOT="$vcpkg"'), recipe)

    def test_the_unset_helper_asks_for_the_android_root_by_name(self):
        # A stub stands in for tools/vcpkg_root.sh in a copy of the justfile: the helper must pass the android root's name.
        with tempfile.TemporaryDirectory() as tmp:
            d = pathlib.Path(tmp)
            shutil.copy(REPO / "justfile", d / "justfile")
            (d / "tools").mkdir()
            stub = d / "tools/vcpkg_root.sh"
            stub.write_text('#!/bin/sh\nprintf "%s\\n" "$@"\n')
            stub.chmod(0o755)
            env = {k: v for k, v in os.environ.items() if k != "VCPKG_ROOT"}
            r = subprocess.run(["just", "--justfile", str(d / "justfile"), "--working-directory", str(d), "_quest-vcpkg-root"],
                               env=env, capture_output=True, text=True)
            self.assertEqual(r.returncode, 0, r.stderr)
            self.assertEqual(r.stdout, "vcpkg-root-android\n")

    def test_the_pin_check_reads_the_quest_root_through_the_helper(self):
        justfile = (REPO / "justfile").read_text()
        self.assertIn('vcpkg_root="$(just _quest-vcpkg-root)"', recipe_body(justfile, "vcpkg-pin-check"))

    def test_the_helper_prints_a_set_vcpkg_root_as_it_is(self):
        env = {k: v for k, v in os.environ.items() if k != "VCPKG_ROOT"}
        env["VCPKG_ROOT"] = "/nonexistent/vcpkg-override"
        r = subprocess.run(["just", "_quest-vcpkg-root"], cwd=REPO, env=env, capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertEqual(r.stdout, "/nonexistent/vcpkg-override\n")


if __name__ == "__main__":
    unittest.main()
