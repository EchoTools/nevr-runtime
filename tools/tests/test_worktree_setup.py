"""tools/worktree-setup.sh on a throwaway main checkout and worktree: it never touches the real repo."""
from __future__ import annotations

import json
import os
import pathlib
import shutil
import signal
import stat
import subprocess
import sys
import tempfile
import time
import unittest
from unittest import mock

REPO = pathlib.Path(__file__).resolve().parents[2]
SCRIPT = REPO / "tools/worktree-setup.sh"
SEEDER = REPO / "tools/seed_build_tree.py"

def copy_script_with_lib(src, dst):
    """Copy a tool script and the lib/owned.sh it sources, beside it under dst's lib/ (the script sources it by path)."""
    dst = pathlib.Path(dst)
    shutil.copy(src, dst)
    (dst.parent / "lib").mkdir(exist_ok=True)
    shutil.copy(REPO / "tools/lib/owned.sh", dst.parent / "lib/owned.sh")
    # The script sources the work-root rule too (its build checkout is the seed source).
    shutil.copy(REPO / "tools/lib/work_root.sh", dst.parent / "lib/work_root.sh")
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
sys.path.insert(0, str(REPO / "tools"))
from gitenv import clean_env, git  # noqa: E402
from test_proto_stamp import FAKE_BUF  # noqa: E402
import proto_stamp  # noqa: E402
SECRET = "NEVR_API_KEY=do-not-print-me"
ENV_TEXT = f"# local overrides\n{SECRET}\nNEVR_REGION=test\n"  # two keys: the record says 2, never a name or a value
DEFAULTS = "NEVR_SOCKET_URI=wss://example.invalid/nevr\n"
KEY_TEXT = "-----PRIVATE KEY do-not-print-me-----\n"
# The git-ignored files a checkout carries that a recipe or a signer reads (AGENTS.md "Fresh worktrees need build inputs").
FILE_INPUTS = (".env", "config/public-defaults.env", "certs/root-ca.crt", "certs/chain.pem", "certs/code-signing.key",
               "cmake/codesign/selfsigned.crt", "cmake/codesign/selfsigned.key")
# The paths .worktreeinclude lists: read by Claude Code, not by a build.
INCLUDED = (".mcp.json", ".claude/settings.local.json")
ALL_INPUTS = FILE_INPUTS + INCLUDED
KEY_FILES = ("certs/code-signing.key", "cmake/codesign/selfsigned.key")
KEY_MODE = 0o600  # generate-ca.sh chmods its keys 600
FILE_MODE = 0o664  # group-writable: a copy that drops the mode gets 0644 under the usual umask, so the mode check sees it


def write_untracked_inputs(root):
    """The git-ignored inputs a real checkout has, each with its own mode (a key is 0600)."""
    for rel in ALL_INPUTS:
        path = root / rel
        path.parent.mkdir(parents=True, exist_ok=True)
        if rel == ".env":
            text = ENV_TEXT
        elif rel == "config/public-defaults.env":
            text = DEFAULTS
        elif rel in KEY_FILES:
            text = KEY_TEXT
        else:
            text = f"{rel} fixture\n"
        path.write_text(text)
        path.chmod(KEY_MODE if rel in KEY_FILES else FILE_MODE)
# The real pin and a different one, so a test can make the copied gen/ stale by editing the worktree's justfile.
PIN = "259a506a3e1b490ba3482e24e92ba4db"
NEW_PIN = "0123456789abcdef0123456789abcdef"
# The files a fixture needs so that gen/ can be a stamped, current output (tools/proto_stamp.py reads the pin from the justfile).
GEN_INPUTS = ("justfile", "buf.gen.yaml", "tools/proto_stamp.py", "tools/owned_remove.py")


def copy_gen_inputs(main):
    for rel in GEN_INPUTS:
        shutil.copy(REPO / rel, main / rel)


def stamp_gen(root):
    """Record the fixture's cpp/x.pb.cc as the generator's output for the justfile's pin, as a real generate would."""
    proto_stamp.record_existing(root, ["cpp/x.pb.cc"])


class WorktreeSetupTest(unittest.TestCase):
    def setUp(self):
        self.tmp = pathlib.Path(tempfile.mkdtemp(prefix="worktree-setup-test-", dir="/var/tmp"))
        self.addCleanup(shutil.rmtree, self.tmp)
        self.main = self.tmp / "main"
        (self.main / "tools").mkdir(parents=True)
        copy_script_with_lib(SCRIPT, self.main / "tools/worktree-setup.sh")
        shutil.copy(SEEDER, self.main / "tools/seed_build_tree.py")
        (self.main / "src").mkdir()
        (self.main / "src/in.txt").write_text("input\n")
        copy_gen_inputs(self.main)
        # The real list of what a worktree is given, so the fixture and the script read the same file.
        shutil.copy(REPO / ".worktreeinclude", self.main / ".worktreeinclude")
        git(self.main, "init", "-q")
        git(self.main, "add", "tools/worktree-setup.sh", "tools/lib/owned.sh", "tools/lib/work_root.sh", "tools/seed_build_tree.py", "src/in.txt",
            ".worktreeinclude", *GEN_INPUTS)
        # The seeder appends to a log under XDG_STATE_HOME: keep a test run out of the real one.
        # The main checkout stands in for the build checkout (extern/, gen/, its build tree): never the real one.
        patcher = mock.patch.dict(os.environ, {"XDG_STATE_HOME": str(self.tmp / "state"),
                                               "NEVR_BUILD_CHECKOUT": str(self.main)})
        patcher.start()
        self.addCleanup(patcher.stop)
        git(self.main, "commit", "-q", "-m", "init", "--no-gpg-sign")
        # The inputs a build needs, untracked like the real submodules/gen in a worktree (and a .env the build ignores).
        for name in ("minhook", "breakpad", "lss"):
            d = self.main / "extern" / name
            d.mkdir(parents=True)
            (d / "CMakeLists.txt").write_text(f"# {name}\n")
            (d / ".git").write_text("gitdir: elsewhere\n")
        (self.main / "gen/cpp").mkdir(parents=True)
        (self.main / "gen/cpp/x.pb.cc").write_text("// generated\n")
        stamp_gen(self.main)
        write_untracked_inputs(self.main)
        self.wt = self.tmp / "wt"
        git(self.main, "worktree", "add", "-q", "--no-track", "-b", "feature", str(self.wt))
        # A real worktree has the submodule directories, empty (a gitlink checks out as an empty directory).
        for name in ("minhook", "breakpad", "lss"):
            (self.wt / "extern" / name).mkdir(parents=True)
        # A refused seed stops the setup, so the main checkout a test runs the script against has
        # its build tree, as a real one does. A test about a main checkout with no build removes it first.
        self.build_main_tree("mingw-release")

    def run_script(self, cwd, *args):
        return subprocess.run([str(cwd / "tools/worktree-setup.sh"), *args], cwd=cwd, capture_output=True, text=True,
                              timeout=60)

    def test_a_fresh_worktree_gets_the_inputs_and_the_main_checkout_is_untouched(self):
        before = sorted(str(p.relative_to(self.main)) for p in self.main.rglob("*") if ".git/" not in str(p))
        result = self.run_script(self.wt)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        for name in ("minhook", "breakpad", "lss"):
            self.assertTrue((self.wt / "extern" / name / "CMakeLists.txt").exists(), name)
            self.assertFalse((self.wt / "extern" / name / ".git").exists(), f"{name}/.git must not be copied")
        self.assertTrue((self.wt / "gen/cpp/x.pb.cc").exists())
        self.assertEqual((self.wt / ".env").read_text(), ENV_TEXT, ".env is copied into a worktree")
        after = sorted(str(p.relative_to(self.main)) for p in self.main.rglob("*") if ".git/" not in str(p))
        self.assertEqual(before, after, "the main checkout changed")

    def build_main_tree(self, preset):
        build = self.main / "build" / preset
        build.mkdir(parents=True, exist_ok=True)
        (build / "CMakeCache.txt").write_text(
            f"CMAKE_HOME_DIRECTORY:INTERNAL={self.main}\nCMAKE_CACHEFILE_DIR:INTERNAL={build}\n")
        commit = git(self.main, "rev-parse", "HEAD").stdout.strip()
        # The compile commands of the real tree carry the commit (root CMakeLists.txt); the seeder reads it from here.
        (build / "build.ninja").write_text(
            f"rule cp\n  command = cp $in $out # -DNEVR_GIT_COMMIT_FULL=\\\"{commit}\\\"\nbuild out.txt: cp {self.main}/src/in.txt\n")
        subprocess.run(["ninja", "-C", str(build)], check=True, capture_output=True)
        time.sleep(0.05)
        return build

    def test_a_main_checkout_without_a_build_tree_stops_the_setup_and_says_why(self):
        # A refused seed is loud: the setup exits non-zero, names the reason, and builds nothing cold.
        shutil.rmtree(self.main / "build")
        result = self.run_script(self.wt)
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("not seeded", result.stderr)
        self.assertIn("build/mingw-release", result.stderr)
        self.assertIn("was refused or failed", result.stderr)
        self.assertFalse((self.wt / "build/mingw-release").exists())

    def test_gen_extern_seeds_no_build_tree(self):
        # --gen-extern is the setup of a DOCS fold (issue #2893): it runs the fill and seeds no build tree. The test checks the
        # exit, that no seed ran, and that no build tree exists; the fill itself is not asserted here.
        self.build_main_tree("mingw-release")
        result = self.run_script(self.wt, "--gen-extern")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertNotIn("seeded build/", result.stdout)
        self.assertFalse((self.wt / "build" / "mingw-release").exists())

    def test_a_built_main_checkout_seeds_the_worktree_build_tree(self):
        self.build_main_tree("mingw-release")
        result = self.run_script(self.wt)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("seeded build/mingw-release", result.stdout)
        out = subprocess.run(["ninja", "-C", str(self.wt / "build/mingw-release"), "-n"], check=True,
                             capture_output=True, text=True).stdout
        self.assertIn("no work to do", out)
        again = self.run_script(self.wt)
        self.assertIn("kept: build/mingw-release already has content", again.stdout)

    def test_the_preset_to_seed_is_the_PRESET_the_justfile_uses(self):
        self.build_main_tree("mingw-debug")
        env = dict(os.environ, PRESET="mingw-debug")
        result = subprocess.run([str(self.wt / "tools/worktree-setup.sh")], cwd=self.wt, capture_output=True, text=True,
                                env=env, timeout=60)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("seeded build/mingw-debug", result.stdout)
        self.assertFalse((self.wt / "build/mingw-release").exists())

    def test_a_seeder_failure_fails_the_setup_and_names_the_build_tree(self):
        self.build_main_tree("mingw-release")
        blocker = self.tmp / "not-a-directory"
        blocker.write_text("a file where the log directory would go\n")
        env = dict(os.environ, XDG_STATE_HOME=str(blocker))
        result = subprocess.run([str(self.wt / "tools/worktree-setup.sh")], cwd=self.wt, capture_output=True, text=True,
                                env=env, timeout=60)
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("build/mingw-release", result.stderr)
        self.assertIn("was refused or failed", result.stderr)

    def test_the_public_defaults_keep_the_main_checkouts_mtime(self):
        old = 1_700_000_000
        os.utime(self.main / "config/public-defaults.env", (old, old))
        self.assertEqual(self.run_script(self.wt).returncode, 0)
        self.assertEqual(int((self.wt / "config/public-defaults.env").stat().st_mtime), old)

    def test_the_secret_is_never_printed_or_logged(self):
        result = self.run_script(self.wt)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        for needle in ("do-not-print-me", "NEVR_API_KEY", "NEVR_REGION", "PRIVATE KEY"):
            self.assertNotIn(needle, result.stdout + result.stderr)
            self.assertNotIn(needle, self.log_text(), needle)

    def test_check_names_what_is_missing_and_the_fix(self):
        result = self.run_script(self.wt, "--check")
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("extern/minhook", result.stderr)
        self.assertIn("gen/", result.stderr)
        self.assertIn("just worktree-setup", result.stderr)

    def test_check_passes_after_setup(self):
        self.assertEqual(self.run_script(self.wt).returncode, 0)
        self.assertEqual(self.run_script(self.wt, "--check").returncode, 0)

    def test_running_it_in_the_main_checkout_is_refused(self):
        result = self.run_script(self.main)
        self.assertEqual(result.returncode, 2, result.stdout + result.stderr)
        self.assertIn("main checkout", result.stderr)

    def test_missing_gen_in_the_main_checkout_is_a_clear_error(self):
        shutil.rmtree(self.main / "gen")
        result = self.run_script(self.wt)
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("just proto", result.stderr)
        self.assertFalse((self.wt / "extern/minhook/CMakeLists.txt").exists(), "nothing is copied on error")

    def test_the_public_defaults_file_is_copied_and_an_existing_one_is_kept(self):
        result = self.run_script(self.wt)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual((self.wt / "config/public-defaults.env").read_text(), DEFAULTS)
        (self.wt / "config/public-defaults.env").write_text("OWN=1\n")
        again = self.run_script(self.wt)
        self.assertEqual(again.returncode, 0, again.stdout + again.stderr)
        self.assertEqual((self.wt / "config/public-defaults.env").read_text(), "OWN=1\n")
        self.assertIn("config/public-defaults.env", again.stdout.split("kept what this worktree already has:")[1])

    def test_a_missing_defaults_file_is_a_warning_naming_the_example(self):
        (self.main / "config/public-defaults.env").unlink()
        result = self.run_script(self.wt)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("config/public-defaults.env.example", result.stderr)
        self.assertFalse((self.wt / "config/public-defaults.env").exists())

    def test_running_it_twice_is_safe_and_does_not_nest_gen(self):
        self.assertEqual(self.run_script(self.wt).returncode, 0)
        self.assertEqual(self.run_script(self.wt).returncode, 0)
        self.assertFalse((self.wt / "gen/gen").exists())
        self.assertTrue((self.wt / "gen/cpp/x.pb.cc").exists())

    def test_empty_submodule_directories_count_as_missing_for_check(self):
        result = self.run_script(self.wt, "--check")
        self.assertEqual(result.returncode, 1)
        self.assertIn("extern/minhook", result.stderr)

    def test_a_submodule_holding_only_its_git_pointer_is_not_initialised(self):
        (self.wt / "extern/minhook/.git").write_text("gitdir: elsewhere\n")
        self.assertEqual(self.run_script(self.wt, "--check").returncode, 1)
        for p in (self.main / "extern/lss").iterdir():
            if p.name != ".git":
                p.unlink()
        result = self.run_script(self.wt)
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("not initialised", result.stderr)

    def test_a_symlinked_path_to_the_main_checkout_is_still_refused_and_nothing_is_deleted(self):
        link = self.tmp / "main-link"
        link.symlink_to(self.main)
        result = self.run_script(link)
        self.assertEqual(result.returncode, 2, result.stdout + result.stderr)
        self.assertTrue((self.main / "gen/cpp/x.pb.cc").exists(), "the main checkout's gen/ was deleted")

    def test_outside_a_git_checkout_it_fails_before_touching_anything(self):
        loose = self.tmp / "loose"
        (loose / "tools").mkdir(parents=True)
        copy_script_with_lib(SCRIPT, loose / "tools/worktree-setup.sh")
        (loose / "gen/cpp").mkdir(parents=True)
        (loose / "gen/cpp/own.pb.cc").write_text("own\n")
        env = dict(os.environ, GIT_CEILING_DIRECTORIES=str(self.tmp))
        result = subprocess.run([str(loose / "tools/worktree-setup.sh")], cwd=loose, capture_output=True, text=True,
                                env=env, timeout=60)
        self.assertEqual(result.returncode, 2, result.stdout + result.stderr)
        self.assertIn("not inside a git checkout", result.stderr)
        self.assertTrue((loose / "gen/cpp/own.pb.cc").exists())

    def test_a_gen_with_other_content_is_refused_not_replaced(self):
        (self.wt / "gen/go").mkdir(parents=True)
        (self.wt / "gen/go/own.go").write_text("own\n")
        (self.wt / "gen/.dot").write_text("own\n")
        result = self.run_script(self.wt)
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("not touched: gen/", result.stderr)
        self.assertEqual((self.wt / "gen/go/own.go").read_text(), "own\n")
        self.assertEqual((self.wt / "gen/.dot").read_text(), "own\n")

    def test_a_failed_copy_leaves_no_partial_gen_and_no_temporary(self):
        unreadable = self.main / "gen/cpp/secret.pb.cc"
        unreadable.write_text("x\n")
        unreadable.chmod(0)
        self.addCleanup(unreadable.chmod, 0o644)
        if os.access(unreadable, os.R_OK):
            self.skipTest("running as a user that can read mode-0 files")
        result = self.run_script(self.wt)
        self.assertNotEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertFalse((self.wt / "gen").exists(), "a partial gen/ was left in place")
        self.assertFalse((self.wt / ".nevr-worktree-setup").exists(), "temporary copy left behind")

    def test_a_worktrees_own_env_is_left_alone(self):
        (self.wt / ".env").write_text("OWN=1\n")
        result = self.run_script(self.wt)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual((self.wt / ".env").read_text(), "OWN=1\n")
        self.assertEqual(self.entries(self.records()[-1])[".env"]["state"], "kept")

    def test_a_worktrees_own_initialised_submodule_and_gen_are_never_replaced(self):
        (self.wt / "extern/minhook").mkdir(exist_ok=True)
        (self.wt / "extern/minhook/own.txt").write_text("local work\n")
        (self.wt / "gen/cpp").mkdir(parents=True)
        (self.wt / "gen/cpp/own.pb.cc").write_text("own\n")
        result = self.run_script(self.wt)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual((self.wt / "extern/minhook/own.txt").read_text(), "local work\n")
        self.assertFalse((self.wt / "extern/minhook/CMakeLists.txt").exists())
        self.assertEqual((self.wt / "gen/cpp/own.pb.cc").read_text(), "own\n")
        self.assertIn("kept what this worktree already has", result.stdout)
        self.assertTrue((self.wt / "extern/breakpad/CMakeLists.txt").exists(), "the missing ones are still filled")

    def test_a_submodule_with_a_git_directory_only_is_not_initialised(self):
        for d in ("minhook",):
            shutil.rmtree(self.main / "extern" / d)
            (self.main / "extern" / d / ".git").mkdir(parents=True)
            (self.main / "extern" / d / ".git/HEAD").write_text("ref: x\n")
        result = self.run_script(self.wt)
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("not initialised", result.stderr)
        (self.wt / "extern/minhook/.git").mkdir(parents=True, exist_ok=True)
        (self.wt / "extern/minhook/.git/HEAD").write_text("ref: x\n")
        self.assertEqual(self.run_script(self.wt, "--check").returncode, 1)

    def test_an_override_can_never_aim_the_script_at_the_main_checkout(self):
        other = self.tmp / "other"
        shutil.copytree(self.main / "extern", other / "extern")
        (other / "gen/cpp").mkdir(parents=True)
        (other / "gen/cpp/o.pb.cc").write_text("o\n")
        before = sorted(str(p.relative_to(self.main)) for p in self.main.rglob("*") if ".git/" not in str(p))
        env = dict(os.environ, NEVR_MAIN_CHECKOUT=str(other))
        result = subprocess.run([str(self.main / "tools/worktree-setup.sh")], cwd=self.main, capture_output=True,
                                text=True, env=env, timeout=60)
        self.assertEqual(result.returncode, 2, result.stdout + result.stderr)
        after = sorted(str(p.relative_to(self.main)) for p in self.main.rglob("*") if ".git/" not in str(p))
        self.assertEqual(before, after)

    def test_a_symlinked_extern_is_refused_and_the_target_is_untouched(self):
        shutil.rmtree(self.wt / "extern")
        (self.wt / "extern").symlink_to(self.main / "extern")
        result = self.run_script(self.wt)
        self.assertEqual(result.returncode, 2, result.stdout + result.stderr)
        self.assertIn("symlink", result.stderr)
        for name in ("minhook", "breakpad", "lss"):
            self.assertTrue((self.main / "extern" / name / "CMakeLists.txt").exists(), name)

    def log_path(self):
        return pathlib.Path(os.environ["XDG_STATE_HOME"]) / "nevr-runtime" / "worktree-setup.jsonl"

    def log_text(self):
        return self.log_path().read_text() if self.log_path().exists() else ""

    def records(self):
        return [json.loads(line) for line in self.log_text().splitlines()]

    def entries(self, record):
        return {entry["path"]: entry for entry in record["inputs"]}

    def listing(self, root):
        return sorted(str(p.relative_to(root)) for p in root.rglob("*") if ".git" not in p.relative_to(root).parts)

    def test_each_file_input_is_filled_from_the_main_checkout_with_its_mode_and_group(self):
        result = self.run_script(self.wt)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        entries = self.entries(self.records()[-1])
        for rel in ALL_INPUTS:
            with self.subTest(rel=rel):
                src, dst = self.main / rel, self.wt / rel
                self.assertEqual(dst.read_bytes(), src.read_bytes())
                self.assertEqual(stat.S_IMODE(dst.stat().st_mode), stat.S_IMODE(src.stat().st_mode), "mode")
                self.assertEqual(dst.stat().st_gid, src.stat().st_gid, "group")
                self.assertEqual(entries[rel]["state"], "filled")
                self.assertEqual(entries[rel]["source"], os.path.realpath(src))

    def test_the_inputs_come_from_the_main_checkout_when_the_build_checkout_has_none(self):
        # The real build checkout holds the submodules and gen/, never the git-ignored inputs: a stand-in with none of them.
        build = self.tmp / "build-only"
        for name in ("minhook", "breakpad", "lss"):
            d = build / "extern" / name
            d.mkdir(parents=True)
            (d / "CMakeLists.txt").write_text(f"# {name}\n")
        (build / ".git").write_text("gitdir: elsewhere\n")
        (build / "gen/cpp").mkdir(parents=True)
        (build / "gen/cpp/x.pb.cc").write_text("// generated\n")
        with mock.patch.dict(os.environ, {"NEVR_BUILD_CHECKOUT": str(build)}):
            self.run_script(self.wt)  # the seed is refused (no build tree there): only the inputs are checked here
        entries = self.entries(self.records()[-1])
        for rel in ALL_INPUTS:
            with self.subTest(rel=rel):
                self.assertEqual((self.wt / rel).read_bytes(), (self.main / rel).read_bytes())
                self.assertEqual(entries[rel]["state"], "filled")
                self.assertEqual(entries[rel]["source"], os.path.realpath(self.main / rel))

    def test_an_input_already_in_the_worktree_is_kept_and_never_replaced(self):
        for rel in ALL_INPUTS:
            (self.wt / rel).parent.mkdir(parents=True, exist_ok=True)
            (self.wt / rel).write_text("OWN\n")
        result = self.run_script(self.wt)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        entries = self.entries(self.records()[-1])
        for rel in ALL_INPUTS:
            with self.subTest(rel=rel):
                self.assertEqual((self.wt / rel).read_text(), "OWN\n")
                self.assertEqual(entries[rel]["state"], "kept")
                self.assertIsNone(entries[rel]["source"])
                if rel == ".env":
                    self.assertEqual(entries[rel]["keys"], 0, "a kept .env is counted from the worktree's own file")

    def test_a_file_that_appears_during_the_copy_is_never_replaced(self):
        shim = self.tmp / "shim-env"
        shim.mkdir()
        real_mv = shutil.which("mv")
        (shim / "mv").write_text(
            "#!/bin/bash\n"
            'dest="${@: -1}"\n'
            'if [[ "$dest" == */.env ]]; then echo mine > "$dest"; fi\n'
            f'exec {real_mv} "$@"\n')
        (shim / "mv").chmod(0o755)
        env = dict(os.environ, PATH=f"{shim}{os.pathsep}{os.environ['PATH']}")
        result = subprocess.run([str(self.wt / "tools/worktree-setup.sh")], cwd=self.wt, capture_output=True, text=True,
                                env=env, timeout=60)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual((self.wt / ".env").read_text(), "mine\n")
        self.assertEqual(self.entries(self.records()[-1])[".env"]["state"], "kept")
        self.assertFalse((self.wt / ".nevr-worktree-setup").exists(), "temporary copy left behind")

    def test_a_symlinked_directory_on_an_input_path_is_refused_and_nothing_goes_through_it(self):
        elsewhere = self.tmp / "elsewhere-certs"
        elsewhere.mkdir()
        (self.wt / "certs").symlink_to(elsewhere)
        result = self.run_script(self.wt)
        self.assertEqual(result.returncode, 2, result.stdout + result.stderr)
        self.assertIn("symlink", result.stderr)
        self.assertEqual(list(elsewhere.iterdir()), [], "a copy went through the link")

    def test_an_input_the_main_checkout_lacks_is_recorded_missing_and_is_not_an_error(self):
        absent = (".env", "certs/code-signing.key")
        for rel in absent:
            (self.main / rel).unlink()
        result = self.run_script(self.wt)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        entries = self.entries(self.records()[-1])
        for rel in absent:
            with self.subTest(rel=rel):
                self.assertEqual(entries[rel]["state"], "missing")
                self.assertIsNone(entries[rel]["source"])
                self.assertFalse((self.wt / rel).exists())

    def test_the_env_record_counts_its_keys_and_never_names_or_values_them(self):
        self.assertEqual(self.run_script(self.wt).returncode, 0)
        self.assertEqual(self.entries(self.records()[-1])[".env"]["keys"], 2)
        text = self.log_text()
        for needle in ("NEVR_API_KEY", "do-not-print-me", "NEVR_REGION", "local overrides"):
            self.assertNotIn(needle, text)

    def test_one_record_per_run_and_a_check_writes_none(self):
        self.assertEqual(self.run_script(self.wt).returncode, 0)
        self.assertEqual(self.run_script(self.wt).returncode, 0)
        first, second = self.records()
        self.assertEqual(len(self.log_text().splitlines()), 2)
        for record in (first, second):
            self.assertEqual(record["tool"], "worktree-setup")
            self.assertEqual(record["worktree"], os.path.realpath(self.wt))
            self.assertIn("ts", record)
        self.assertEqual(self.entries(first)["extern/minhook"]["state"], "filled")
        self.assertEqual(self.entries(second)["extern/minhook"]["state"], "kept")
        self.assertEqual(self.entries(second)[".env"]["state"], "kept")
        before = self.log_text()
        self.assertEqual(self.run_script(self.wt, "--check").returncode, 0)
        self.assertEqual(self.log_text(), before, "--check wrote a record")

    def test_check_names_each_missing_input_exits_1_and_changes_nothing(self):
        self.assertEqual(self.run_script(self.wt).returncode, 0)
        (self.wt / ".env").unlink()
        (self.wt / ".mcp.json").unlink()
        before, log_before = self.listing(self.wt), self.log_text()
        result = self.run_script(self.wt, "--check")
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn(".env", result.stderr)
        self.assertIn(".mcp.json", result.stderr)
        self.assertNotIn("certs/chain.pem", result.stderr, "a present input is not named")
        self.assertEqual(self.listing(self.wt), before)
        self.assertEqual(self.log_text(), log_before)

    def test_check_passes_when_every_input_the_main_checkout_has_is_here(self):
        self.assertEqual(self.run_script(self.wt).returncode, 0)
        self.assertEqual(self.run_script(self.wt, "--check").returncode, 0)

    def test_check_does_not_require_an_input_the_main_checkout_lacks(self):
        (self.main / ".env").unlink()
        (self.main / "certs/code-signing.key").unlink()
        self.assertEqual(self.run_script(self.wt).returncode, 0)
        self.assertEqual(self.run_script(self.wt, "--check").returncode, 0)

    def test_check_names_a_symlink_standing_in_for_a_file_input(self):
        self.assertEqual(self.run_script(self.wt).returncode, 0)
        (self.wt / ".env").unlink()
        (self.wt / ".env").symlink_to(self.main / "config/public-defaults.env")
        result = self.run_script(self.wt, "--check")
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn(".env", result.stderr)

    def test_check_in_the_main_checkout_demands_no_copies(self):
        self.assertEqual(self.run_script(self.main, "--check").returncode, 0)

    def test_a_symlinked_file_input_is_refused_and_its_target_is_untouched(self):
        target = self.tmp / "elsewhere-env"
        target.write_text("outside\n")
        (self.wt / ".env").symlink_to(target)
        result = self.run_script(self.wt)
        self.assertEqual(result.returncode, 2, result.stdout + result.stderr)
        self.assertIn("symlink", result.stderr)
        self.assertEqual(target.read_text(), "outside\n")

    def test_an_unreadable_env_fails_and_leaves_no_partial_file_or_scratch(self):
        env = self.main / ".env"
        env.chmod(0)
        self.addCleanup(env.chmod, FILE_MODE)
        if os.access(env, os.R_OK):
            self.skipTest("running as a user that can read mode-0 files")
        result = self.run_script(self.wt)
        self.assertNotEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertFalse((self.wt / ".env").exists(), "a partial .env was left in place")
        self.assertFalse((self.wt / ".nevr-worktree-setup").exists(), "temporary copy left behind")

    def test_cmake_user_presets_is_filled_like_the_other_inputs(self):
        # The git-ignored presets a configure reads: a copy keeps the content and the mode, like any file input.
        presets = self.main / "CMakeUserPresets.json"
        presets.write_text('{"version": 6}\n')
        presets.chmod(FILE_MODE)
        result = self.run_script(self.wt)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        copied = self.wt / "CMakeUserPresets.json"
        self.assertEqual(copied.read_text(), '{"version": 6}\n')
        self.assertEqual(copied.stat().st_mode & 0o777, FILE_MODE)
        self.assertEqual(self.entries(self.records()[-1])["CMakeUserPresets.json"]["state"], "filled")

    def make_private_modules(self):
        """Two git-ignored build modules in the main checkout (names a test must never see in its output)."""
        for rel, text in (("modules/private-a/CMakeLists.txt", "# a\n"), ("modules/private-b/src/x.cpp", "// b\n")):
            (self.main / rel).parent.mkdir(parents=True, exist_ok=True)
            (self.main / rel).write_text(text)
            (self.main / rel).chmod(FILE_MODE)

    def test_private_modules_are_filled_and_recorded_by_count_only(self):
        self.make_private_modules()
        result = self.run_script(self.wt)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual((self.wt / "modules/private-a/CMakeLists.txt").read_text(), "# a\n")
        self.assertEqual((self.wt / "modules/private-b/src/x.cpp").read_text(), "// b\n")
        self.assertEqual((self.wt / "modules/private-a/CMakeLists.txt").stat().st_mode & 0o777, FILE_MODE)
        self.assertNotIn("private-", result.stdout + result.stderr)
        record = self.records()[-1]
        self.assertNotIn("private-", json.dumps(record))
        self.assertEqual(self.entries(record)["modules/"]["state"], "filled")
        self.assertEqual(self.entries(record)["modules/"]["entries"], 2)

    def test_a_private_module_missing_here_is_named_by_count_only(self):
        self.make_private_modules()
        self.assertEqual(self.run_script(self.wt).returncode, 0)
        self.assertEqual(self.run_script(self.wt, "--check").returncode, 0)
        shutil.rmtree(self.wt / "modules/private-b")
        result = self.run_script(self.wt, "--check")
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("modules/ (1 of 2 entries the main checkout has; absent here)", result.stderr)
        self.assertNotIn("private-", result.stdout + result.stderr)
        self.assertFalse((self.wt / "modules/private-b").exists(), "--check changed the worktree")

    def test_a_symlink_on_the_modules_path_is_refused_and_its_target_is_untouched(self):
        self.make_private_modules()
        target = self.tmp / "elsewhere-modules"
        target.mkdir()
        (self.wt / "modules").symlink_to(target)
        result = self.run_script(self.wt)
        self.assertEqual(result.returncode, 2, result.stdout + result.stderr)
        self.assertEqual(list(target.iterdir()), [], "a copy went through the symlink")

    def test_a_symlinked_private_module_in_the_main_checkout_is_refused_by_count(self):
        self.make_private_modules()
        target = self.tmp / "outside-module"
        target.mkdir()
        (target / "CMakeLists.txt").write_text("# outside\n")
        (self.main / "modules/linked").symlink_to(target)
        result = self.run_script(self.wt)
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertFalse((self.wt / "modules/linked").exists(), "a symlinked module was copied")
        self.assertNotIn("linked", result.stdout + result.stderr)
        self.assertEqual(self.entries(self.records()[-1])["modules/"]["state"], "refused")

    def test_an_unreadable_file_in_a_private_module_is_refused_and_its_name_never_printed(self):
        # cp and mv name the entry in their own errors: the copy's stderr is discarded, the failure is counted.
        self.make_private_modules()
        secret = self.main / "modules/private-a/secret.txt"
        secret.write_text("secret\n")
        secret.chmod(0)
        self.addCleanup(secret.chmod, FILE_MODE)
        if os.access(secret, os.R_OK):
            self.skipTest("running as a user that can read mode-0 files")
        result = self.run_script(self.wt)
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertNotIn("private-", result.stdout + result.stderr)
        self.assertNotIn("secret", result.stdout + result.stderr)
        record = self.records()[-1]
        self.assertNotIn("private-", json.dumps(record))
        self.assertFalse((self.wt / "modules/private-a").exists(), "a module that could not be copied was left in place")
        self.assertEqual(self.entries(record)["modules/"]["state"], "refused")

    def assert_no_private_name_or_stage(self, result, record):
        self.assertNotIn("private-", result.stdout + result.stderr)
        self.assertNotIn("secret", result.stdout + result.stderr)
        self.assertNotIn("private-", json.dumps(record))
        self.assertFalse((self.wt / ".nevr-worktree-setup").exists(), "a staged copy was left in the worktree")

    def test_an_interrupted_copy_of_a_module_leaves_no_private_name_and_a_second_run_works(self):
        # A signal stops the run while cp -a copies a module holding a 0555 subdirectory. The failure-site cleanup never
        # runs on a signal, so the EXIT trap must remove the stage itself, silently. The shim cp copies private-a (the
        # module with the 0555 directory), marks the copy done, then waits: the test sends SIGINT to the run's process
        # group, as a Ctrl-C does.
        self.addCleanup(subprocess.run, ["chmod", "-R", "u+rwX", str(self.tmp)])
        self.make_private_modules()
        sub = self.main / "modules/private-a/sub"
        sub.mkdir()
        (sub / "secret.txt").write_text("secret\n")
        sub.chmod(0o555)
        shim = self.tmp / "shim-cp"
        shim.mkdir()
        copied = self.tmp / "copied"
        real_cp = shutil.which("cp")
        (shim / "cp").write_text(
            "#!/bin/bash\n"
            'case " $* " in\n'
            '  *" -a "*private-a*) ;;\n'
            f'  *) exec {real_cp} "$@" ;;\n'
            "esac\n"
            f'{real_cp} "$@" || exit $?\n'
            f"touch {copied}\n"
            "exec sleep 60\n")
        (shim / "cp").chmod(0o755)
        env = dict(os.environ, PATH=f"{shim}{os.pathsep}{os.environ['PATH']}")
        run = subprocess.Popen([str(self.wt / "tools/worktree-setup.sh")], cwd=self.wt, stdout=subprocess.PIPE,
                               stderr=subprocess.PIPE, text=True, env=env, start_new_session=True)
        deadline = time.monotonic() + 30
        while not copied.exists() and run.poll() is None and time.monotonic() < deadline:
            time.sleep(0.05)
        self.assertTrue(copied.exists(), "the shimmed copy never ran")
        os.killpg(run.pid, signal.SIGINT)
        out, err = run.communicate(timeout=30)
        self.assertNotEqual(run.returncode, 0, out + err)
        self.assertNotIn("private-", out + err)
        self.assertNotIn("secret", out + err)
        records = self.wt / ".nevr-worktree-setup"
        self.assertFalse(records.exists(), "a staged copy was left in the worktree")
        self.assertNotIn("private-", self.log_text())
        # A second run, with the shim gone, places the module: nothing the interrupted run left blocks it.
        second = self.run_script(self.wt)
        self.assertEqual(second.returncode, 0, second.stdout + second.stderr)
        self.assertNotIn("private-", second.stdout + second.stderr)
        self.assertTrue((self.wt / "modules/private-a/CMakeLists.txt").exists())

    def test_a_read_only_subdirectory_is_removed_silently_when_the_module_cannot_be_placed(self):
        # cp -a copies the 0555 subdirectory, then mv cannot create the entry in a read-only modules/: the staged copy
        # must be removed at the failure, so the EXIT trap has no private path left to name.
        self.addCleanup(subprocess.run, ["chmod", "-R", "u+rwX", str(self.tmp)])
        self.make_private_modules()
        sub = self.main / "modules/private-a/sub"
        sub.mkdir()
        (sub / "secret.txt").write_text("secret\n")
        sub.chmod(0o555)
        (self.wt / "modules").mkdir()
        (self.wt / "modules").chmod(0o555)
        if os.access(self.wt / "modules", os.W_OK):
            self.skipTest("running as a user that can write to a read-only directory")
        result = self.run_script(self.wt)
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assert_no_private_name_or_stage(result, self.records()[-1])
        self.assertFalse((self.wt / "modules/private-a").exists())
        # A second run, once the target can be written, places the module: the first run left nothing that blocks it.
        (self.wt / "modules").chmod(0o755)
        second = self.run_script(self.wt)
        self.assertEqual(second.returncode, 0, second.stdout + second.stderr)
        self.assertNotIn("private-", second.stdout + second.stderr)
        self.assertTrue((self.wt / "modules/private-a/CMakeLists.txt").exists())

    def test_a_read_only_subdirectory_with_an_unreadable_sibling_leaves_nothing_behind(self):
        # cp -a copies the 0555 subdirectory, then fails on the unreadable sibling: the partial staged copy is removed.
        self.addCleanup(subprocess.run, ["chmod", "-R", "u+rwX", str(self.tmp)])
        self.make_private_modules()
        sub = self.main / "modules/private-a/sub"
        sub.mkdir()
        (sub / "secret.txt").write_text("secret\n")
        sub.chmod(0o555)
        sibling = self.main / "modules/private-a/zz-secret.txt"
        sibling.write_text("x\n")
        sibling.chmod(0)
        self.addCleanup(sibling.chmod, FILE_MODE)
        if os.access(sibling, os.R_OK):
            self.skipTest("running as a user that can read mode-0 files")
        result = self.run_script(self.wt)
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assert_no_private_name_or_stage(result, self.records()[-1])
        self.assertFalse((self.wt / "modules/private-a").exists())
        sibling.chmod(FILE_MODE)
        second = self.run_script(self.wt)
        self.assertEqual(second.returncode, 0, second.stdout + second.stderr)
        self.assertNotIn("private-", second.stdout + second.stderr)
        self.assertTrue((self.wt / "modules/private-a/CMakeLists.txt").exists())

    def test_an_unlistable_main_modules_directory_is_refused_and_never_read_as_missing(self):
        # find cannot list a modules/ it cannot read: that is a refusal, not a checkout with no modules.
        self.make_private_modules()
        modules = self.main / "modules"
        modules.chmod(0)
        self.addCleanup(modules.chmod, 0o755)
        if os.access(modules, os.R_OK):
            self.skipTest("running as a user that can read a mode-0 directory")
        result = self.run_script(self.wt)
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("modules/ (could not be listed)", result.stderr)
        self.assertNotIn("private-", result.stdout + result.stderr)
        record = self.records()[-1]
        self.assertEqual(self.entries(record)["modules/"]["state"], "refused")
        check = self.run_script(self.wt, "--check")
        self.assertEqual(check.returncode, 1, check.stdout + check.stderr)
        self.assertIn("modules/ (could not be listed)", check.stderr)
        self.assertNotIn("private-", check.stdout + check.stderr)

    def run_setup(self, env=None):
        return subprocess.run([str(self.wt / "tools/worktree-setup.sh")], cwd=self.wt, capture_output=True, text=True,
                              env=env, timeout=120)

    def bump_pin(self, pin):
        justfile = self.wt / "justfile"
        justfile.write_text(justfile.read_text().replace(PIN, pin))

    def fake_protoc(self, preset="mingw-release"):
        protoc = self.wt / f"build/{preset}/vcpkg_installed/x64-linux/tools/protobuf/protoc"
        protoc.parent.mkdir(parents=True)
        protoc.write_text("#!/bin/sh\nexit 0\n")
        protoc.chmod(0o755)

    def fake_buf_env(self, files, fail=False):
        shim = self.tmp / "shim"
        shim.mkdir(exist_ok=True)
        (shim / "buf").write_text(FAKE_BUF)
        (shim / "buf").chmod(0o755)
        env = dict(os.environ, PATH=f"{shim}{os.pathsep}{os.environ['PATH']}", FAKE_BUF_LOG=str(self.tmp / "buf.log"),
                   FAKE_BUF_FILES=json.dumps(files), XDG_STATE_HOME=str(self.tmp / "state"))
        env.pop("FAKE_BUF_FAIL", None)
        if fail:
            env["FAKE_BUF_FAIL"] = "1"
        return env

    def test_a_stamped_gen_whose_file_was_edited_fails_check(self):
        self.assertEqual(self.run_script(self.wt).returncode, 0)
        (self.wt / "gen/cpp/x.pb.cc").write_text("edited\n")
        result = self.run_script(self.wt, "--check")
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("gen/cpp/x.pb.cc differs", result.stderr)

    def test_a_gen_without_a_stamp_fails_check_and_names_the_reason(self):
        self.assertEqual(self.run_script(self.wt).returncode, 0)
        (self.wt / "gen/.proto-stamp").unlink()
        result = self.run_script(self.wt, "--check")
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("no stamp", result.stderr)

    def test_a_stale_gen_is_regenerated_at_the_justfile_pin_with_the_build_trees_protoc(self):
        self.assertEqual(self.run_script(self.wt).returncode, 0)
        self.bump_pin(NEW_PIN)
        self.fake_protoc()
        result = self.run_setup(self.fake_buf_env({"cpp/x.pb.cc": "regenerated\n"}))
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual((self.wt / "gen/cpp/x.pb.cc").read_text(), "regenerated\n")
        self.assertIn(f"buf.build/echotools/nevr-api:{NEW_PIN}", (self.tmp / "buf.log").read_text())
        self.assertEqual(self.run_script(self.wt, "--check").returncode, 0)

    def test_without_the_protoc_a_stale_gen_is_named_and_left_alone(self):
        self.assertEqual(self.run_script(self.wt).returncode, 0)
        self.bump_pin(NEW_PIN)
        result = self.run_script(self.wt)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("gen/ is not current", result.stderr)
        self.assertIn("just configure regenerates it", result.stderr)
        self.assertEqual((self.wt / "gen/cpp/x.pb.cc").read_text(), "// generated\n")
        self.assertEqual(self.run_script(self.wt, "--check").returncode, 1)

    def test_a_failed_regeneration_fails_the_setup_and_names_gen(self):
        self.assertEqual(self.run_script(self.wt).returncode, 0)
        self.bump_pin(NEW_PIN)
        self.fake_protoc()
        result = self.run_setup(self.fake_buf_env({}, fail=True))
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("regenerating it at the justfile's pin failed", result.stderr)
        self.assertEqual((self.wt / "gen/cpp/x.pb.cc").read_text(), "// generated\n")

    def gitdir(self):
        return pathlib.Path(git(self.wt, "rev-parse", "--path-format=absolute", "--git-dir").stdout.strip())

    def test_scratch_from_a_killed_run_is_removed_and_user_directories_are_never_touched(self):
        scratch = self.wt / ".nevr-worktree-setup/tmp/minhook"
        scratch.mkdir(parents=True)
        (scratch / "stale").write_text("x\n")
        (self.wt / ".nevr-worktree-setup/.created-by-worktree-setup").write_text("")
        for mine in (".gen.backup", ".gen.abcdef", ".gen.??????"):
            (self.wt / mine).mkdir()
            (self.wt / mine / "keep").write_text("mine\n")
        (self.wt / "extern/.lss.orig12").mkdir()
        (self.wt / "extern/.lss.orig12/keep").write_text("mine\n")
        self.assertEqual(self.run_script(self.wt).returncode, 0)
        self.assertFalse(scratch.exists())
        for mine in (".gen.backup", ".gen.abcdef", ".gen.??????", "extern/.lss.orig12"):
            self.assertEqual((self.wt / mine / "keep").read_text(), "mine\n", mine)

    def test_git_environment_cannot_make_the_main_checkout_look_like_a_linked_worktree(self):
        # GIT_DIR naming a LINKED worktree's git dir would make `git rev-parse --git-dir` differ from the
        # common dir even when the script sits in the main checkout.
        env = dict(os.environ, GIT_DIR=str(self.gitdir()), GIT_WORK_TREE=str(self.wt))
        result = subprocess.run([str(self.main / "tools/worktree-setup.sh")], cwd=self.main, capture_output=True,
                                text=True, env=env, timeout=60)
        self.assertEqual(result.returncode, 2, result.stdout + result.stderr)
        self.assertIn("not a linked worktree", result.stderr)

    def test_a_main_checkout_with_a_separate_git_dir_is_still_refused_under_an_override(self):
        sep = self.tmp / "sepmain"
        git(self.tmp, "clone", "-q", "--separate-git-dir", str(self.tmp / "sep.git"), str(self.main), str(sep))
        shutil.copytree(self.main / "extern", sep / "extern", dirs_exist_ok=True)
        (sep / "gen").mkdir()
        (sep / "gen/NOTES").write_text("hand written\n")
        env = dict(os.environ, NEVR_MAIN_CHECKOUT=str(self.wt))
        result = subprocess.run([str(sep / "tools/worktree-setup.sh")], cwd=sep, capture_output=True, text=True,
                                env=env, timeout=60)
        self.assertEqual(result.returncode, 2, result.stdout + result.stderr)
        self.assertEqual((sep / "gen/NOTES").read_text(), "hand written\n")
        self.assertFalse((sep / ".env").exists())

    def test_the_script_acts_on_the_checkout_it_lives_in_even_when_invoked_through_a_symlink(self):
        home = self.tmp / "home"
        (home / "bin").mkdir(parents=True)
        (home / "bin/ws").symlink_to(self.wt / "tools/worktree-setup.sh")
        (home / "gen").mkdir()
        (home / "gen/data.txt").write_text("mine\n")
        env = dict(os.environ, NEVR_MAIN_CHECKOUT=str(self.main))
        result = subprocess.run([str(home / "bin/ws")], cwd=home, capture_output=True, text=True, env=env, timeout=60)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertTrue((self.wt / "extern/minhook/CMakeLists.txt").exists())
        self.assertEqual((home / "gen/data.txt").read_text(), "mine\n")
        self.assertFalse((home / "extern").exists())
        self.assertFalse((home / ".env").exists())

    def test_dangling_symlink_destinations_are_refused(self):
        for victim in ("gen", "extern/lss"):
            link = self.wt / victim
            if link.exists() or link.is_symlink():
                shutil.rmtree(link) if link.is_dir() and not link.is_symlink() else link.unlink()
            link.symlink_to(self.tmp / "nowhere")
            result = self.run_script(self.wt)
            self.assertEqual(result.returncode, 2, f"{victim}: {result.stdout}{result.stderr}")
            self.assertIn("symlink", result.stderr)
            link.unlink()
            if victim == "extern/lss":
                link.mkdir()

    def test_simultaneous_runs_do_not_nest_copies_or_fail_halfway(self):
        runs = [subprocess.Popen([str(self.wt / "tools/worktree-setup.sh")], cwd=self.wt, stdout=subprocess.PIPE,
                                 stderr=subprocess.PIPE, text=True) for _ in range(8)]
        codes = []
        for r in runs:
            r.communicate(timeout=60)
            codes.append(r.returncode)
        self.assertTrue(set(codes) <= {0, 1}, codes)
        self.assertIn(0, codes)
        for name in ("minhook", "breakpad", "lss"):
            self.assertTrue((self.wt / "extern" / name / "CMakeLists.txt").exists(), name)
            self.assertEqual([p.name for p in (self.wt / "extern" / name).iterdir()], ["CMakeLists.txt"], name)
        self.assertEqual(sorted(p.name for p in self.wt.glob("extern/.*")), [])
        self.assertTrue((self.wt / "gen/cpp/x.pb.cc").exists())
        self.assertFalse((self.wt / "gen/gen").exists())

    def test_a_destination_that_appears_during_the_copy_is_never_nested_into_or_deleted(self):
        shim = self.tmp / "shim"
        shim.mkdir()
        real_tar = shutil.which("tar")
        (shim / "tar").write_text(
            "#!/bin/bash\n"
            'if [[ "$*" == *breakpad* && ! -e "$PWD/extern/.shim-done" ]]; then\n'
            '  mkdir -p "$PWD/extern/breakpad"; echo mine > "$PWD/extern/breakpad/USERWORK"; touch "$PWD/extern/.shim-done"\n'
            "fi\n"
            f'exec {real_tar} "$@"\n')
        (shim / "tar").chmod(0o755)
        env = dict(os.environ, PATH=f"{shim}:{os.environ['PATH']}")
        result = subprocess.run([str(self.wt / "tools/worktree-setup.sh")], cwd=self.wt, capture_output=True, text=True,
                                env=env, timeout=60)
        self.assertNotEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual((self.wt / "extern/breakpad/USERWORK").read_text(), "mine\n")
        self.assertFalse((self.wt / "extern/breakpad/breakpad").exists(), "the copy was nested into a directory that appeared")
        self.assertFalse((self.wt / ".nevr-worktree-setup").exists())

    def test_a_destination_created_between_the_rmdir_and_the_mv_is_not_nested_into(self):
        shim = self.tmp / "shim-mv"
        shim.mkdir()
        real_mv = shutil.which("mv")
        (shim / "mv").write_text(
            "#!/bin/bash\n"
            'dest="${@: -1}"\n'
            'if [[ "$dest" == "extern/lss" ]]; then mkdir -p "$dest"; echo mine > "$dest/USERWORK"; fi\n'
            f'exec {real_mv} "$@"\n')
        (shim / "mv").chmod(0o755)
        env = dict(os.environ, PATH=f"{shim}:{os.environ['PATH']}")
        result = subprocess.run([str(self.wt / "tools/worktree-setup.sh")], cwd=self.wt, capture_output=True, text=True,
                                env=env, timeout=60)
        self.assertNotEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual((self.wt / "extern/lss/USERWORK").read_text(), "mine\n")
        self.assertFalse((self.wt / "extern/lss/lss").exists(), "the copy was nested into a directory that appeared")

    def test_a_users_directory_with_the_scratch_name_is_refused_not_deleted(self):
        mine = self.wt / ".nevr-worktree-setup"
        mine.mkdir()
        (mine / "notes.txt").write_text("precious\n")
        result = self.run_script(self.wt)
        self.assertEqual(result.returncode, 2, result.stdout + result.stderr)
        self.assertIn("not created by this script", result.stderr)
        self.assertEqual((mine / "notes.txt").read_text(), "precious\n")
        mine_file = self.wt / "other"
        self.assertFalse(mine_file.exists())

    def test_the_pin_warning_is_only_for_what_this_run_filled(self):
        # The build checkout pins a different commit, so the copy this run fills is one the branch does not pin (#2890).
        git(self.main, "update-index", "--add", "--cacheinfo", "160000,1111111111111111111111111111111111111111,extern/minhook")
        git(self.main, "commit", "-q", "-m", "pin", "--no-gpg-sign")
        git(self.wt, "update-index", "--add", "--cacheinfo", "160000,2222222222222222222222222222222222222222,extern/minhook")
        git(self.wt, "commit", "-q", "-m", "pin", "--no-gpg-sign")
        if (self.main / "extern/minhook/.git").exists():
            (self.main / "extern/minhook/.git").unlink()
        first = self.run_script(self.wt)
        self.assertIn("pins extern/minhook", first.stderr)
        second = self.run_script(self.wt)
        self.assertNotIn("pins extern/", second.stderr)

    def test_a_destination_on_another_filesystem_is_refused(self):
        script = (
            f"set -e; mount -t tmpfs tmpfs {self.wt}/extern 2>/dev/null || exit 77; "
            f"cd {self.wt}; mkdir -p extern/minhook; {self.wt}/tools/worktree-setup.sh")
        result = subprocess.run(["unshare", "-rm", "bash", "-c", script], capture_output=True, text=True, timeout=60)
        if result.returncode == 77 or "unshare" in result.stderr and "failed" in result.stderr:
            self.skipTest("cannot create a mount namespace here")
        self.assertEqual(result.returncode, 2, result.stdout + result.stderr)
        self.assertIn("different filesystem", result.stderr)

    def test_dotfile_only_directories_are_not_content(self):
        (self.wt / "extern/minhook").mkdir(parents=True, exist_ok=True)
        (self.wt / "extern/minhook/.keep").write_text("")
        (self.wt / "gen/cpp").mkdir(parents=True)
        (self.wt / "gen/cpp/empty.pb.h").write_text("")
        result = self.run_script(self.wt, "--check")
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("extern/minhook", result.stderr)
        self.assertIn("no stamp", result.stderr)

    def test_a_copy_of_the_script_below_the_worktree_root_is_refused(self):
        (self.wt / "sub/tools").mkdir(parents=True)
        copy_script_with_lib(SCRIPT, self.wt / "sub/tools/worktree-setup.sh")
        result = subprocess.run([str(self.wt / "sub/tools/worktree-setup.sh")], cwd=self.wt / "sub", capture_output=True,
                                text=True, timeout=60)
        self.assertEqual(result.returncode, 2, result.stdout + result.stderr)
        self.assertIn("not at the root", result.stderr)
        self.assertFalse((self.wt / "sub/extern").exists())

    def test_a_branch_that_pins_other_submodule_commits_gets_a_warning(self):
        gitlink = "160000 commit 1111111111111111111111111111111111111111\textern/minhook\n"
        git(self.main, "update-index", "--add", "--cacheinfo", "160000,1111111111111111111111111111111111111111,extern/minhook")
        git(self.main, "commit", "-q", "-m", "pin", "--no-gpg-sign")
        git(self.wt, "update-index", "--add", "--cacheinfo", "160000,2222222222222222222222222222222222222222,extern/minhook")
        git(self.wt, "commit", "-q", "-m", "other pin", "--no-gpg-sign")
        (self.main / "extern/minhook/.git").unlink()  # a plain copy, as `just worktree-setup` makes it: the pin is read from the tree
        result = self.run_script(self.wt)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("pins extern/minhook at 222222222222", result.stderr)

    def test_a_plain_copy_whose_build_checkout_pins_the_same_commit_gets_no_warning(self):
        # The build checkout's copy is a plain directory with no .git, as `just worktree-setup` makes them. Its superproject pins
        # the commit this branch pins, so nothing differs. `git -C <copy> rev-parse HEAD` reports the enclosing repository's HEAD
        # here, which is not a pin; the check must read the build checkout's pin instead (#2890).
        pin = "2222222222222222222222222222222222222222"
        git(self.main, "update-index", "--add", "--cacheinfo", f"160000,{pin},extern/minhook")
        git(self.main, "commit", "-q", "-m", "pin", "--no-gpg-sign")
        git(self.wt, "update-index", "--add", "--cacheinfo", f"160000,{pin},extern/minhook")
        git(self.wt, "commit", "-q", "-m", "same pin", "--no-gpg-sign")
        if (self.main / "extern/minhook/.git").exists():
            (self.main / "extern/minhook/.git").unlink()
        result = self.run_script(self.wt)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertNotIn("this branch pins", result.stderr)

    def test_directories_with_only_empty_subdirectories_do_not_pass_the_check(self):
        (self.wt / "extern/minhook/src").mkdir(parents=True)
        (self.wt / "gen/cpp").mkdir(parents=True)
        (self.wt / "gen/cpp/.gitkeep").write_text("")
        result = self.run_script(self.wt, "--check")
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("extern/minhook", result.stderr)
        self.assertIn("no stamp", result.stderr)

    def test_gen_keeps_the_main_checkouts_mode(self):
        (self.main / "gen").chmod(0o755)
        self.assertEqual(self.run_script(self.wt).returncode, 0)
        self.assertEqual((self.wt / "gen").stat().st_mode & 0o777, 0o755)

    def test_a_bare_layout_fills_from_the_build_checkout_and_stops_without_one(self):
        bare = self.tmp / "proj"
        bare.mkdir()
        git(self.tmp, "clone", "-q", "--bare", str(self.main), str(bare / ".bare"))
        wt = bare / "wt"
        git(bare / ".bare", "worktree", "add", "-q", "--no-track", "-b", "b", str(wt))
        for name in ("minhook", "breakpad", "lss"):
            (wt / "extern" / name).mkdir(parents=True, exist_ok=True)
        # The build checkout names the source of the fills; a bare layout names its main checkout for the git-ignored inputs
        # (NEVR_MAIN_CHECKOUT, as the base requires).
        ok = subprocess.run([str(wt / "tools/worktree-setup.sh")], cwd=wt, capture_output=True, text=True, timeout=120,
                            env=dict(os.environ, NEVR_BUILD_CHECKOUT=str(self.main), NEVR_MAIN_CHECKOUT=str(self.main)))
        self.assertEqual(ok.returncode, 0, ok.stdout + ok.stderr)
        self.assertIn("fills from:", ok.stdout)
        stopped = subprocess.run([str(wt / "tools/worktree-setup.sh")], cwd=wt, capture_output=True, text=True, timeout=60,
                                 env=dict(os.environ, NEVR_BUILD_CHECKOUT=str(self.tmp / "no-build-checkout"),
                                          NEVR_MAIN_CHECKOUT=str(self.main)))
        self.assertEqual(stopped.returncode, 1, stopped.stdout + stopped.stderr)
        self.assertIn("no build checkout", stopped.stderr)

    def test_check_needs_minhook_and_a_generated_source_but_not_the_quest_submodules(self):
        shutil.copytree(self.main / "extern/minhook", self.wt / "extern/minhook", dirs_exist_ok=True)
        (self.wt / "gen/cpp").mkdir(parents=True)
        self.assertEqual(self.run_script(self.wt, "--check").returncode, 1)  # gen/cpp holds no file
        (self.wt / "gen/cpp/g.pb.cc").write_text("g\n")
        self.assertEqual(self.run_script(self.wt, "--check").returncode, 1)  # an unstamped gen/ file is not an output
        proto_stamp.record_existing(self.wt, ["cpp/g.pb.cc"])
        # The file inputs the main checkout has are required too, so the worktree is given them.
        for rel in ALL_INPUTS:
            (self.wt / rel).parent.mkdir(parents=True, exist_ok=True)
            shutil.copy(self.main / rel, self.wt / rel)
        self.assertEqual(self.run_script(self.wt, "--check").returncode, 0)  # breakpad and lss still empty
        shutil.rmtree(self.wt / "extern/minhook")
        (self.wt / "extern/minhook").mkdir()
        self.assertEqual(self.run_script(self.wt, "--check").returncode, 1)

    def test_check_inputs_is_the_check_before_vcpkg_and_leaves_the_generated_source_to_check(self):
        # --check-inputs is what configure runs before the vcpkg install: the submodule and the file inputs, not gen/, which is
        # regenerated after vcpkg and checked by --check then (#2887).
        shutil.copytree(self.main / "extern/minhook", self.wt / "extern/minhook", dirs_exist_ok=True)
        for rel in ALL_INPUTS:
            (self.wt / rel).parent.mkdir(parents=True, exist_ok=True)
            shutil.copy(self.main / rel, self.wt / rel)
        self.assertEqual(self.run_script(self.wt, "--check-inputs").returncode, 0)
        self.assertEqual(self.run_script(self.wt, "--check").returncode, 1)  # gen/ has no generator output yet
        shutil.rmtree(self.wt / "extern/minhook")
        (self.wt / "extern/minhook").mkdir()
        self.assertEqual(self.run_script(self.wt, "--check-inputs").returncode, 1)

    def test_an_unknown_argument_is_rejected(self):
        self.assertEqual(self.run_script(self.wt, "--check", "bogus").returncode, 2)
        self.assertEqual(self.run_script(self.wt, "bogus").returncode, 2)

    def test_a_bare_layout_needs_the_main_checkout_named(self):
        env = dict(os.environ, NEVR_MAIN_CHECKOUT=str(self.main))
        result = subprocess.run([str(self.wt / "tools/worktree-setup.sh")], cwd=self.wt, capture_output=True,
                                text=True, env=env, timeout=60)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        bad = dict(os.environ, NEVR_MAIN_CHECKOUT=str(self.tmp / "nowhere"))
        result = subprocess.run([str(self.wt / "tools/worktree-setup.sh")], cwd=self.wt, capture_output=True,
                                text=True, env=bad, timeout=60)
        self.assertEqual(result.returncode, 2)

    def test_a_main_checkout_without_extern_stops_the_setup_as_a_bare_layout_does(self):
        # The guard that refuses a main checkout with no extern/ (a bare repository's parent) is kept from the base.
        empty = self.tmp / "no-extern"
        empty.mkdir()
        env = dict(os.environ, NEVR_MAIN_CHECKOUT=str(empty))
        result = subprocess.run([str(self.wt / "tools/worktree-setup.sh")], cwd=self.wt, capture_output=True,
                                text=True, env=env, timeout=60)
        self.assertEqual(result.returncode, 2, result.stdout + result.stderr)
        self.assertIn("bare repository?", result.stderr)

    def test_the_fills_come_from_the_build_checkout_when_it_has_one(self):
        # The fixture's main checkout stands in for the build checkout here: it has extern/, gen/ and its build tree.
        with mock.patch.dict(os.environ, {"NEVR_BUILD_CHECKOUT": str(self.main)}):
            result = self.run_script(self.wt)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn(f"fills from: {os.path.realpath(self.main)} (build checkout)", result.stdout)
        self.assertNotIn("the fills and the seed come from the main checkout", result.stderr)

    def test_without_a_build_checkout_the_setup_stops_with_a_nonzero_exit_and_a_logged_reason(self):
        with mock.patch.dict(os.environ, {"NEVR_BUILD_CHECKOUT": str(self.tmp / "no-build-checkout")}):
            result = self.run_script(self.wt)
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("no build checkout", result.stderr)
        self.assertNotIn("filled from", result.stdout)
        record = self.records()[-1]
        self.assertEqual(record["outcome"], "stopped")
        self.assertEqual(record["inputs"][0]["state"], "refused")
        self.assertIn("no build checkout", record["inputs"][0]["reason"])

    def test_check_without_a_build_checkout_fails_and_names_it(self):
        with mock.patch.dict(os.environ, {"NEVR_BUILD_CHECKOUT": str(self.tmp / "no-build-checkout")}):
            result = self.run_script(self.wt, "--check")
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        # The help line also says "the build checkout": only the missing item carries this text.
        self.assertIn("no checkout with extern/ there", result.stderr)

    def test_check_in_a_plain_checkout_needs_no_build_checkout(self):
        # CI and a clone with no worktrees check out the main checkout alone: its --check (run by `just configure`) must pass.
        with mock.patch.dict(os.environ, {"NEVR_BUILD_CHECKOUT": str(self.tmp / "no-build-checkout")}):
            result = self.run_script(self.main, "--check")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)


class WorktreeSetupLuauTest(unittest.TestCase):
    """extern/luau is a submodule the main checkout may not have initialised: setup fills it either way (#893)."""

    ENV = dict(clean_env(), GIT_CONFIG_COUNT="1", GIT_CONFIG_KEY_0="protocol.file.allow", GIT_CONFIG_VALUE_0="always",
           NEVR_BUILD_CHECKOUT="/nonexistent/no-build-checkout")  # never the real build checkout

    def setUp(self):
        self.tmp = pathlib.Path(tempfile.mkdtemp(prefix="worktree-setup-luau-test-", dir="/var/tmp"))
        self.addCleanup(shutil.rmtree, self.tmp)
        self.upstream = self.tmp / "luau-upstream"
        (self.upstream / "VM/src").mkdir(parents=True)
        (self.upstream / "VM/src/lapi.cpp").write_text("// luau\n")
        git(self.upstream, "init", "-q")
        git(self.upstream, "add", "VM/src/lapi.cpp")
        git(self.upstream, "commit", "-q", "-m", "luau", "--no-gpg-sign")
        self.main = self.tmp / "main"
        (self.main / "tools").mkdir(parents=True)
        copy_script_with_lib(SCRIPT, self.main / "tools/worktree-setup.sh")
        shutil.copy(SEEDER, self.main / "tools/seed_build_tree.py")
        copy_gen_inputs(self.main)
        git(self.main, "init", "-q")
        git(self.main, "add", "tools/worktree-setup.sh", "tools/lib/owned.sh", "tools/lib/work_root.sh", "tools/seed_build_tree.py", *GEN_INPUTS)
        git(self.main, "commit", "-q", "-m", "init", "--no-gpg-sign")
        git(self.main, "submodule", "add", "-q", str(self.upstream), "extern/luau", env=self.ENV)
        git(self.main, "commit", "-q", "-m", "pin luau", "--no-gpg-sign")
        for name in ("minhook", "breakpad", "lss"):
            d = self.main / "extern" / name
            d.mkdir(parents=True)
            (d / "CMakeLists.txt").write_text(f"# {name}\n")
        (self.main / "gen/cpp").mkdir(parents=True)
        (self.main / "gen/cpp/x.pb.cc").write_text("// generated\n")
        stamp_gen(self.main)
        (self.main / "config").mkdir()
        (self.main / "config/public-defaults.env").write_text(DEFAULTS)
        # A refused seed stops the setup: the main checkout has its build tree, as a real one does.
        (self.main / "src").mkdir()
        (self.main / "src/in.txt").write_text("input\n")
        build = self.main / "build/mingw-release"
        build.mkdir(parents=True)
        (build / "CMakeCache.txt").write_text(f"CMAKE_HOME_DIRECTORY:INTERNAL={self.main}\nCMAKE_CACHEFILE_DIR:INTERNAL={build}\n")
        commit = git(self.main, "rev-parse", "HEAD").stdout.strip()
        (build / "build.ninja").write_text(
            f"rule cp\n  command = cp $in $out # -DNEVR_GIT_COMMIT_FULL=\\\"{commit}\\\"\nbuild out.txt: cp {self.main}/src/in.txt\n")
        subprocess.run(["ninja", "-C", str(build)], check=True, capture_output=True)
        self.wt = self.tmp / "wt"
        git(self.main, "worktree", "add", "-q", "--no-track", "-b", "feature", str(self.wt))
        for name in ("minhook", "breakpad", "lss"):
            (self.wt / "extern" / name).mkdir(parents=True)

    def run_script(self):
        return subprocess.run([str(self.wt / "tools/worktree-setup.sh")], cwd=self.wt, capture_output=True, text=True,
                              timeout=120, env=dict(self.ENV, XDG_STATE_HOME=str(self.tmp / "state"),
                                            NEVR_BUILD_CHECKOUT=str(self.main)))

    def test_luau_is_copied_from_a_main_checkout_that_has_it(self):
        self.assertTrue((self.main / "extern/luau/VM/src/lapi.cpp").exists(), "the fixture's main has luau")
        result = self.run_script()
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertTrue((self.wt / "extern/luau/VM/src/lapi.cpp").exists())
        self.assertFalse((self.wt / "extern/luau/.git").exists(), "the main checkout's .git pointer is not copied")
        self.assertIn("extern/luau", result.stdout.split("filled from")[1].splitlines()[0])

    def test_luau_is_initialised_in_the_worktree_when_the_main_checkout_lacks_it(self):
        git(self.main, "submodule", "deinit", "-q", "-f", "extern/luau")
        self.assertFalse((self.main / "extern/luau/VM").exists(), "the fixture's main has no luau content")
        result = self.run_script()
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertTrue((self.wt / "extern/luau/VM/src/lapi.cpp").exists())
        self.assertFalse((self.main / "extern/luau/VM").exists(), "the main checkout is untouched")

    def test_a_luau_that_cannot_be_initialised_fails_loudly_after_the_rest_is_filled(self):
        git(self.main, "submodule", "deinit", "-q", "-f", "extern/luau")
        shutil.rmtree(self.upstream)
        shutil.rmtree(self.main / ".git/modules/extern/luau")
        result = self.run_script()
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertIn("extern/luau", result.stderr)
        self.assertTrue((self.wt / "extern/minhook/CMakeLists.txt").exists(), "the other inputs are still filled")
        self.assertFalse((self.wt / "extern/luau/VM").exists())

    def test_an_existing_luau_is_kept(self):
        self.assertEqual(self.run_script().returncode, 0)
        (self.wt / "extern/luau/VM/src/lapi.cpp").write_text("// mine\n")
        again = self.run_script()
        self.assertEqual(again.returncode, 0, again.stdout + again.stderr)
        self.assertEqual((self.wt / "extern/luau/VM/src/lapi.cpp").read_text(), "// mine\n")
        self.assertIn("extern/luau", again.stdout.split("kept what this worktree already has:")[1])

    def test_a_branch_that_does_not_pin_luau_gets_none(self):
        git(self.wt, "reset", "-q", "--hard", "HEAD~1")
        pinned = git(self.wt, "ls-tree", "HEAD", "extern/luau")
        self.assertEqual(pinned.stdout.strip(), "", "the branch pins no luau")
        result = self.run_script()
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertFalse((self.wt / "extern/luau").exists())
        self.assertNotIn("extern/luau", result.stdout + result.stderr)


if __name__ == "__main__":
    unittest.main()
