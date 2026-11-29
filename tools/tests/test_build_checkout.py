"""The fixed build checkout and the one ccache config (#1736).

tools/build_checkout.py decides where a cached build may run: only the fixed checkout, only while `git status --porcelain` is
empty. These tests drive it against real git repositories (a main checkout and the fixed checkout it creates), and read the
justfile for the wiring no test can run (the Quest configure needs the NDK).
"""
import os
import re
import shutil
import stat
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import just_recipe  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
TOOL = ROOT / "tools" / "build_checkout.py"
CONFIG_SH = ROOT / "tools" / "ccache_config.sh"
JUSTFILE = (ROOT / "justfile").read_text()


HERMETIC_GIT_ENV = {
    "GIT_CONFIG_GLOBAL": "/dev/null", "GIT_CONFIG_NOSYSTEM": "1", "GIT_CONFIG_COUNT": "5",
    "GIT_CONFIG_KEY_0": "user.name", "GIT_CONFIG_VALUE_0": "nevr-test",
    "GIT_CONFIG_KEY_1": "user.email", "GIT_CONFIG_VALUE_1": "test@example.invalid",
    "GIT_CONFIG_KEY_2": "commit.gpgsign", "GIT_CONFIG_VALUE_2": "false",
    "GIT_CONFIG_KEY_3": "tag.gpgsign", "GIT_CONFIG_VALUE_3": "false",
    "GIT_CONFIG_KEY_4": "init.defaultBranch", "GIT_CONFIG_VALUE_4": "main"}


def run(args, cwd, env_extra=None, path=None):
    env = {k: v for k, v in os.environ.items() if not k.startswith(("GIT_", "NEVR_")) and k != "CCACHE_MAXSIZE"}
    env.update({"GIT_AUTHOR_NAME": "t", "GIT_AUTHOR_EMAIL": "t@example.com", "GIT_COMMITTER_NAME": "t",
                "GIT_COMMITTER_EMAIL": "t@example.com"})
    # Dropping every GIT_ variable also drops the ones the runner sets, so this test sets its own: git reads no user or
    # system configuration (no signing, whatever the person running it has) and starts a repository on `main`.
    env.update(HERMETIC_GIT_ENV)
    env.update(env_extra or {})
    if path is not None:
        env["PATH"] = path
    return subprocess.run(args, cwd=cwd, env=env, capture_output=True, text=True)


def git(cwd, *args):
    done = run(["git", *args], cwd)
    assert done.returncode == 0, done.stderr
    return done.stdout.strip()


class World:
    """A main checkout with two commits, a bare 'origin', and the fixed checkout's path in a temporary work root."""

    def __init__(self, test):
        self.tmp = Path(tempfile.mkdtemp(prefix="build-checkout-test-"))
        test.addCleanup(shutil.rmtree, self.tmp, ignore_errors=True)
        self.origin = self.tmp / "origin.git"
        git(self.tmp, "init", "-q", "--bare", "-b", "main", str(self.origin))
        self.main = self.tmp / "main"
        git(self.tmp, "clone", "-q", str(self.origin), str(self.main))
        (self.main / "a.txt").write_text("one\n")
        git(self.main, "add", "a.txt")
        git(self.main, "commit", "-q", "-m", "one")
        git(self.main, "push", "-q", "origin", "HEAD:refs/heads/main")
        self.first = git(self.main, "rev-parse", "HEAD")
        self.fixed = self.tmp / "work" / "build-checkout" / "nevr-runtime"
        self.env = {"NEVR_BUILD_CHECKOUT": str(self.fixed)}

    def second_commit(self):
        (self.main / "a.txt").write_text("two\n")
        git(self.main, "commit", "-q", "-am", "two")
        git(self.main, "push", "-q", "origin", "HEAD:refs/heads/main")
        return git(self.main, "rev-parse", "HEAD")

    def tool(self, *args, cwd=None):
        return run([sys.executable, "-I", str(TOOL), *args], cwd or self.main, self.env)

    def sync(self, rev="origin/main"):
        return self.tool("sync", rev, cwd=self.main)


class FixedCheckoutTest(unittest.TestCase):
    def test_a_commit_is_never_signed_whatever_the_callers_git_config_says(self):
        home = Path(tempfile.mkdtemp(prefix="build-checkout-home-"))
        self.addCleanup(shutil.rmtree, home, ignore_errors=True)
        (home / ".gitconfig").write_text("[commit]\n\tgpgsign = true\n[gpg]\n\tprogram = /bin/false\n")
        world = World(self)
        done = run(["git", "commit", "-q", "--allow-empty", "-m", "unsigned"], world.main,
                   env_extra={"HOME": str(home), "XDG_CONFIG_HOME": str(home / "xdg")})
        self.assertEqual(done.returncode, 0, done.stderr)

    def test_the_path_is_the_environment_override_or_under_the_work_root(self):
        world = World(self)
        self.assertEqual(world.tool("path").stdout.strip(), str(world.fixed))
        done = run([sys.executable, "-I", str(TOOL), "path"], world.main, {"NEVR_RUNTIME_WORK_ROOT": "/w"})
        self.assertEqual(done.stdout.strip(), "/w/build-checkout/nevr-runtime")

    def test_sync_creates_the_checkout_at_the_commit_locks_it_and_writes_its_readme(self):
        world = World(self)
        done = world.sync()
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertEqual(git(world.fixed, "rev-parse", "HEAD"), world.first)
        self.assertEqual(git(world.fixed, "status", "--porcelain"), "")
        self.assertIn("locked", git(world.main, "worktree", "list", "--porcelain"))
        readme = (world.fixed.parent / "README.md").read_text()
        for word in ("What:", "Whose:", "Removed:"):
            self.assertIn(word, readme)
        self.assertFalse((world.fixed / "README.md").exists(), "a README inside the checkout would make it dirty")

    def test_sync_moves_a_clean_checkout_to_the_new_commit(self):
        world = World(self)
        self.assertEqual(world.sync().returncode, 0)
        second = world.second_commit()
        done = world.sync()
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertEqual(git(world.fixed, "rev-parse", "HEAD"), second)

    def test_sync_refuses_a_dirty_checkout_names_the_file_and_does_not_move_it(self):
        world = World(self)
        self.assertEqual(world.sync().returncode, 0)
        world.second_commit()
        (world.fixed / "stray.txt").write_text("x\n")
        done = world.sync()
        self.assertEqual(done.returncode, 1)
        self.assertIn("REFUSED", done.stderr)
        self.assertIn("stray.txt", done.stderr)
        self.assertEqual(git(world.fixed, "rev-parse", "HEAD"), world.first)

    def test_sync_refuses_a_commit_that_does_not_exist(self):
        world = World(self)
        done = world.sync("no-such-rev")
        self.assertEqual(done.returncode, 2)
        self.assertFalse(world.fixed.exists())

    def test_is_fixed_is_true_only_in_the_fixed_checkout(self):
        world = World(self)
        self.assertEqual(world.sync().returncode, 0)
        self.assertEqual(world.tool("is-fixed", cwd=world.fixed).returncode, 0)
        self.assertEqual(world.tool("is-fixed", cwd=world.main).returncode, 1)
        (world.fixed / "sub").mkdir()
        self.assertEqual(world.tool("is-fixed", cwd=world.fixed / "sub").returncode, 0, "a subdirectory is the same checkout")

    def test_guard_refuses_only_a_dirty_fixed_checkout(self):
        world = World(self)
        self.assertEqual(world.sync().returncode, 0)
        self.assertEqual(world.tool("guard", cwd=world.fixed).returncode, 0, "clean")
        (world.fixed / "stray.txt").write_text("x\n")
        refused = world.tool("guard", cwd=world.fixed)
        self.assertEqual(refused.returncode, 1)
        self.assertIn("stray.txt", refused.stderr)
        (world.fixed / "stray.txt").unlink()
        (world.fixed / "a.txt").write_text("changed\n")
        self.assertEqual(world.tool("guard", cwd=world.fixed).returncode, 1, "a modified tracked file")
        (world.main / "stray.txt").write_text("x\n")
        self.assertEqual(world.tool("guard", cwd=world.main).returncode, 0, "any other tree is not checked")

    def test_the_quest_launcher_is_kept_only_in_the_clean_fixed_checkout(self):
        world = World(self)
        self.assertEqual(world.sync().returncode, 0)
        kept = world.tool("quest-launcher", "/usr/bin/ccache", cwd=world.fixed)
        self.assertEqual((kept.returncode, kept.stdout.strip()), (0, "/usr/bin/ccache"))
        elsewhere = world.tool("quest-launcher", "/usr/bin/ccache", cwd=world.main)
        self.assertEqual((elsewhere.returncode, elsewhere.stdout.strip()), (0, ""))
        self.assertIn("off", elsewhere.stderr)
        empty = world.tool("quest-launcher", "", cwd=world.fixed)
        self.assertEqual((empty.returncode, empty.stdout.strip()), (0, ""), "no launcher configured stays none")
        (world.fixed / "stray.txt").write_text("x\n")
        dirty = world.tool("quest-launcher", "/usr/bin/ccache", cwd=world.fixed)
        self.assertEqual(dirty.returncode, 1)
        self.assertEqual(dirty.stdout.strip(), "")
        self.assertIn("REFUSED", dirty.stderr)


class CcacheConfigTest(unittest.TestCase):
    def fake_ccache(self):
        tmp = Path(tempfile.mkdtemp(prefix="ccache-config-test-"))
        self.addCleanup(shutil.rmtree, tmp, ignore_errors=True)
        bin_dir = tmp / "bin"
        bin_dir.mkdir()
        tool = bin_dir / "ccache"
        tool.write_text("#!/bin/sh\nexit 0\n")
        tool.chmod(tool.stat().st_mode | stat.S_IXUSR)
        return tmp, f"{bin_dir}:/usr/bin:/bin"

    def expected_config(self):
        """What tools/ccache_config.sh writes: the template verbatim, then its base_dir comment and line. The base is the parent
        of the main checkout, named as the script names it: git's common directory, then its parent, taken twice."""
        template = (ROOT / "tools" / "ccache.conf").read_text()
        self.assertTrue(template.endswith("\n"), "the base_dir line is appended after the template, so the template must end in a newline")
        common = git(ROOT, "rev-parse", "--path-format=absolute", "--git-common-dir")
        base = os.path.dirname(os.path.dirname(common))
        comment = "# base_dir: the parent of the main checkout (generated here; the justfile sets the same in CCACHE_BASEDIR).\n"
        return template + comment + f"base_dir = {base}\n"

    def test_the_config_is_copied_into_the_cache_directory_and_that_path_is_printed(self):
        tmp, path = self.fake_ccache()
        cache = tmp / "cache"
        done = run([str(CONFIG_SH), str(cache)], ROOT, path=path)
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertEqual(done.stdout.strip(), str(cache / "ccache.conf"))
        self.assertEqual((cache / "ccache.conf").read_text(), self.expected_config())

    def test_an_older_checkout_leaves_a_newer_shared_config_alone(self):
        tmp, path = self.fake_ccache()
        cache = tmp / "cache"
        cache.mkdir()
        newer = "# config-version: 9\nmax_size = 60G\n"
        (cache / "ccache.conf").write_text(newer)
        done = run([str(CONFIG_SH), str(cache)], ROOT, path=path)
        self.assertEqual((done.returncode, done.stdout.strip()), (0, str(cache / "ccache.conf")), done.stderr)
        self.assertEqual((cache / "ccache.conf").read_text(), newer)

    def test_a_newer_checkout_replaces_an_older_shared_config(self):
        tmp, path = self.fake_ccache()
        cache = tmp / "cache"
        cache.mkdir()
        (cache / "ccache.conf").write_text("# config-version: 1\nmax_size = 5G\n")
        run([str(CONFIG_SH), str(cache)], ROOT, path=path)
        self.assertEqual((cache / "ccache.conf").read_text(), self.expected_config())

    def test_a_changed_config_replaces_the_copy_and_an_unchanged_one_is_left_alone(self):
        tmp, path = self.fake_ccache()
        cache = tmp / "cache"
        cache.mkdir()
        (cache / "ccache.conf").write_text("max_size = 5G\n")
        run([str(CONFIG_SH), str(cache)], ROOT, path=path)
        self.assertEqual((cache / "ccache.conf").read_text(), self.expected_config())
        before = (cache / "ccache.conf").stat().st_mtime_ns
        run([str(CONFIG_SH), str(cache)], ROOT, path=path)
        self.assertEqual((cache / "ccache.conf").stat().st_mtime_ns, before)
        self.assertEqual([p.name for p in cache.iterdir()], ["ccache.conf"], "no temporary file is left")

    def test_without_ccache_or_with_an_unwritable_directory_the_repo_config_is_named(self):
        repo_conf = str(ROOT / "tools" / "ccache.conf")
        done = run([str(CONFIG_SH), "/nonexistent-cache"], ROOT, path="/usr/bin:/bin")
        self.assertEqual((done.returncode, done.stdout.strip()), (0, repo_conf), "no ccache on PATH")
        tmp, path = self.fake_ccache()
        blocked = tmp / "blocked"
        blocked.write_text("a file, not a directory")
        done = run([str(CONFIG_SH), str(blocked / "cache")], ROOT, path=path)
        self.assertEqual((done.returncode, done.stdout.strip()), (0, repo_conf), "the cache directory cannot be made")

    def test_the_repo_config_names_a_size_and_keeps_the_cross_worktree_settings(self):
        conf = (ROOT / "tools" / "ccache.conf").read_text()
        self.assertRegex(conf, r"(?m)^max_size = \d+G$")
        self.assertRegex(conf, r"(?m)^hash_dir = false$")


class JustfileWiringTest(unittest.TestCase):
    def recipe(self, name):
        text = just_recipe.recipe(JUSTFILE, name)
        self.assertIsNotNone(text, name)
        return text

    def test_no_quest_configure_blanks_the_launcher_unconditionally(self):
        # #1868: the Quest configure passes the ccache launcher in every checkout, read from the environment. It
        # must not clear it, and must pass it to both compilers.
        self.assertNotRegex(JUSTFILE, r"CMAKE_C_COMPILER_LAUNCHER= CMAKE_CXX_COMPILER_LAUNCHER=",
                            "a Quest configure that always clears the launcher runs every Quest build uncached")
        for name in ("configure-android", "_quest-apk"):
            body = self.recipe(name)
            self.assertIn('launcher="${CMAKE_CXX_COMPILER_LAUNCHER:-}"', body, name)
            self.assertIn('CMAKE_CXX_COMPILER_LAUNCHER="$launcher"', body, name)
            self.assertIn('CMAKE_C_COMPILER_LAUNCHER="$launcher"', body, name)

    def test_the_guard_runs_before_every_configure_that_can_use_the_cache(self):
        self.assertRegex(JUSTFILE, r"(?m)^_build-guard:\n    @python3 -I tools/build_checkout\.py guard$")
        # The dependencies are the words after the header's colon; a recipe's own variadic parameter and
        # a parenthesised dependency call does not change which words are dependencies.
        for name in ("configure", "configure-android", "_quest-apk"):
            header = just_recipe.header(JUSTFILE, name)
            self.assertIsNotNone(header, name)
            self.assertIn("_build-guard", header.split(":", 1)[1].split(), f"{name} does not depend on _build-guard: {header}")

    def test_ccache_reads_one_config_that_lives_in_the_cache_directory(self):
        self.assertNotRegex(JUSTFILE, r'CCACHE_CONFIGPATH :=\s*justfile_directory\(\)',
                            "a path inside a worktree dies with the worktree and ccache falls back to its 5 GiB default")
        # The config path is computed from the justfile's own CCACHE_DIR, passed as the argument (a backtick would not see it).
        self.assertRegex(JUSTFILE, r"export CCACHE_CONFIGPATH := shell\('tools/ccache_config\.sh \"\$1\"[^']*', CCACHE_DIR\)")

    @unittest.skipUnless(shutil.which("just"), "just is not installed")
    def test_a_justfile_without_the_tools_directory_still_evaluates_and_names_the_repo_config(self):
        # tools/tests/test_verify_parallel.py runs a copy of the justfile in a bare directory: the config backtick must not fail there.
        tmp = Path(tempfile.mkdtemp(prefix="justfile-copy-"))
        self.addCleanup(shutil.rmtree, tmp, ignore_errors=True)
        (tmp / "justfile").write_text(JUSTFILE)
        # No tools/ here: the default cache directory is read from the work root's shell library, so this
        # justfile names its cache directory explicitly; the test is about CCACHE_CONFIGPATH's fallback.
        done = run(["just", "--no-dotenv", "--evaluate", "CCACHE_CONFIGPATH"], tmp, {"CCACHE_DIR": "/c/cache"})
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertTrue(done.stdout.strip().endswith("/ccache.conf"), done.stdout)
        # Without the template the limit is the fallback in the justfile, and it is the template's value.
        limit = run(["just", "--no-dotenv", "--evaluate", "CCACHE_MAXSIZE"], tmp, {"CCACHE_DIR": "/c/cache"})
        template = re.search(r"^max_size\s*=\s*(\S+)", (ROOT / "tools" / "ccache.conf").read_text(), re.MULTILINE)
        self.assertEqual(limit.returncode, 0, limit.stderr)
        self.assertEqual(limit.stdout.strip(), template.group(1))

    def test_the_quest_cmake_skips_the_module_scan_under_a_launcher(self):
        cmake = (ROOT / "src" / "quest" / "CMakeLists.txt").read_text()
        self.assertRegex(cmake, r'if\(CMAKE_CXX_COMPILER_LAUNCHER MATCHES "ccache"\)\s*set\(CMAKE_CXX_SCAN_FOR_MODULES OFF\)')

    def test_the_gated_limit_is_the_templates_max_size(self):
        # The value is the template's. CCACHE_DIR is a scratch directory, so the justfile's config write (CCACHE_CONFIGPATH)
        # stays out of the shared cache. Whether a recipe gets it is the next test: --evaluate prints an unexported variable too.
        with tempfile.TemporaryDirectory() as scratch:
            env = {k: v for k, v in os.environ.items() if k != "CCACHE_MAXSIZE"}
            env["CCACHE_DIR"] = scratch
            result = subprocess.run(["just", "--no-dotenv", "--evaluate", "CCACHE_MAXSIZE"], cwd=ROOT, capture_output=True, text=True,
                                    env=env, timeout=120)
        self.assertEqual(result.returncode, 0, result.stderr)
        template = re.search(r"^max_size\s*=\s*(\S+)", (ROOT / "tools" / "ccache.conf").read_text(), re.MULTILINE)
        self.assertIsNotNone(template)
        self.assertEqual(result.stdout.strip(), template.group(1))

    def test_a_limit_the_caller_names_is_the_one_a_recipe_gets(self):
        # CI sets CCACHE_MAXSIZE for its own cache (build.yml) and runs just verify: the justfile keeps the caller's value.
        with tempfile.TemporaryDirectory() as scratch:
            work = Path(scratch)
            subprocess.run(["git", "init", "-q", str(work)], check=True, capture_output=True)
            (work / "tools").symlink_to(ROOT / "tools")
            (work / "justfile").write_text(JUSTFILE + "\nprobe-limit:\n    @printenv CCACHE_MAXSIZE\n")
            env = {k: v for k, v in os.environ.items() if k != "CCACHE_MAXSIZE"}
            env.update(CCACHE_DIR=str(work / "cache"), CCACHE_MAXSIZE="500M")
            done = subprocess.run(["just", "--no-dotenv", "probe-limit"], cwd=work, capture_output=True, text=True, env=env, timeout=120)
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertEqual(done.stdout.strip(), "500M")

    def test_the_gated_recipes_see_the_limit_in_their_environment(self):
        # `export` puts CCACHE_MAXSIZE in a recipe's environment (ccache reads it over its config file, measured). A probe
        # recipe prints the variable from a copy of the justfile that can see tools/; the copy is a temporary git repository
        # so the justfile's CCACHE_BASEDIR evaluates.
        with tempfile.TemporaryDirectory() as scratch:
            work = Path(scratch)
            subprocess.run(["git", "init", "-q", str(work)], check=True, capture_output=True)
            (work / "tools").symlink_to(ROOT / "tools")
            (work / "justfile").write_text(JUSTFILE + "\nprobe-limit:\n    @printenv CCACHE_MAXSIZE\n")
            # The caller's environment may already carry CCACHE_MAXSIZE (a recipe exports it), so it is removed here:
            # only the justfile's export can put the limit in the probe's environment.
            env = {key: value for key, value in os.environ.items() if key != "CCACHE_MAXSIZE"}
            env["CCACHE_DIR"] = str(work / "cache")
            done = subprocess.run(["just", "--no-dotenv", "probe-limit"], cwd=work, capture_output=True, text=True, env=env, timeout=120)
        self.assertEqual(done.returncode, 0, done.stderr)
        template = re.search(r"^max_size\s*=\s*(\S+)", (ROOT / "tools" / "ccache.conf").read_text(), re.MULTILINE)
        self.assertEqual(done.stdout.strip(), template.group(1))

    def test_a_cold_build_says_so_before_it_starts(self):
        # The first dependency of configure prints one line when build/<preset> has no configured tree (J1135, #2887).
        self.assertIsNotNone(re.search(r"^configure: _cold-notice _build-guard ", JUSTFILE, re.MULTILINE))
        self.assertIn("if [ ! -f build/{{ preset }}/CMakeCache.txt ]", JUSTFILE)  # the notice is for a tree with no configure
        self.assertIn("--cold-notice", JUSTFILE)

    def test_the_worktree_inputs_are_checked_before_vcpkg_installs_into_the_build_tree(self):
        # A build attempt in a fresh worktree must stop before vcpkg writes build/<preset>/vcpkg_installed: the seed keeps any
        # non-empty build/<preset>, so a vcpkg install before the input check disables the seed for that worktree (#2887).
        with tempfile.TemporaryDirectory() as scratch:
            env = {k: v for k, v in os.environ.items() if k != "CCACHE_MAXSIZE"}
            env["CCACHE_DIR"] = scratch
            done = subprocess.run(["just", "--no-dotenv", "--dry-run", "configure"], cwd=ROOT, capture_output=True, text=True, env=env, timeout=120)
        out = done.stdout + done.stderr
        check = out.find("tools/worktree-setup.sh --check-inputs")
        vcpkg = out.find("./vcpkg install")
        self.assertNotEqual(check, -1, out)
        self.assertNotEqual(vcpkg, -1, out)
        self.assertLess(check, vcpkg, "configure installs with vcpkg before it checks the worktree inputs")


RENAME_FRAGMENT = "NEVR_RUNTIME_WORK_ROOT"


class WorkRootDefaultWiringTest(unittest.TestCase):
    """The default work root and the ccache directory under it: one rule, from any checkout of the clone (the per-user cache
    root, $XDG_CACHE_HOME/nevr-runtime-work), with the override first, the old name refused with the rename, and the cache's
    umask group-readable."""

    def setUp(self):
        self.world = World(self)
        self.cache = Path(os.path.realpath(self.world.tmp)) / "cache"
        self.default_root = self.cache / "nevr-runtime-work"

    def evaluate(self, name, **env_extra):
        return run(["just", "--no-dotenv", "--evaluate", name], ROOT, env_extra)

    def test_the_build_checkout_default_is_under_the_per_user_cache_root(self):
        done = run([sys.executable, "-I", str(TOOL), "path"], self.world.main, {"XDG_CACHE_HOME": str(self.cache)})
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertEqual(done.stdout.strip(), str(self.default_root / "build-checkout" / "nevr-runtime"), done.stderr)

    def test_the_ccache_directory_default_follows_the_per_user_cache_root(self):
        done = self.evaluate("CCACHE_DIR", CCACHE_DIR="", XDG_CACHE_HOME=str(self.cache))
        self.assertEqual((done.returncode, done.stdout.strip()), (0, str(self.default_root / "ccache")), done.stderr)

    def test_the_ccache_directory_defaults_under_the_work_root(self):
        done = self.evaluate("CCACHE_DIR", CCACHE_DIR="", NEVR_RUNTIME_WORK_ROOT="/w/root")
        self.assertEqual((done.returncode, done.stdout.strip()), (0, "/w/root/ccache"), done.stderr)

    def test_the_ccache_directory_override_wins(self):
        done = self.evaluate("CCACHE_DIR", CCACHE_DIR="/c/cache", NEVR_RUNTIME_WORK_ROOT="/w/root")
        self.assertEqual((done.returncode, done.stdout.strip()), (0, "/c/cache"), done.stderr)

    def test_the_old_variable_alone_fails_the_justfile_and_names_the_rename(self):
        done = self.evaluate("CCACHE_DIR", CCACHE_DIR="", NEVR_WORK_ROOT="/w/old")
        self.assertNotEqual(done.returncode, 0, "the old name alone must not pick a cache directory")
        self.assertIn(RENAME_FRAGMENT, done.stderr)

    def test_the_ccache_config_path_follows_the_default_cache_directory(self):
        # A just backtick sees the process environment, not the justfile's own CCACHE_DIR, so CCACHE_CONFIGPATH must be
        # computed from the justfile's value: with CCACHE_DIR unset, the config is written into the default cache directory.
        if shutil.which("ccache") is None:
            self.skipTest("ccache is not on PATH; tools/ccache_config.sh prints the source file without it")
        work = Path(self.world.tmp) / "wr"
        done = self.evaluate("CCACHE_CONFIGPATH", CCACHE_DIR="", NEVR_RUNTIME_WORK_ROOT=str(work))
        expected = work / "ccache" / "ccache.conf"
        self.assertEqual((done.returncode, done.stdout.strip()), (0, str(expected)), done.stderr)
        self.assertRegex(expected.read_text(), r"(?m)^umask = 002$")

    def test_the_repo_ccache_config_sets_a_group_readable_umask_with_a_reason(self):
        conf = (ROOT / "tools" / "ccache.conf").read_text()
        self.assertRegex(conf, r"(?m)^umask = 002$")
        self.assertRegex(conf, r"(?m)^# .*group.*$", "the umask needs a comment that says why")


if __name__ == "__main__":
    unittest.main()
