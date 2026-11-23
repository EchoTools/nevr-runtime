"""tools/reap_merged.py on throwaway repositories: each refusal and the apply path, with a stub gh."""
from __future__ import annotations

import json
import os
import pathlib
import shutil
import subprocess
import sys
import tempfile
import unittest

REPO = pathlib.Path(__file__).resolve().parents[2]
SCRIPT = REPO / "tools/reap_merged.py"
TOOL_TIMEOUT_S = 120  # the longest one run of the tool may take under test
sys.path.insert(0, str(REPO / "tools/tests"))
import gitenv  # noqa: E402
import real_repo_guard  # noqa: E402


def sgit(cwd, *args, check=True):
    """gitenv.git for a repository with submodules cloned from a local path."""
    return gitenv.git(cwd, *args, check=check, env=real_repo_guard.SUBMODULE_ENV)


def git(cwd, *args, check=True):
    return subprocess.run(["git", "-c", "user.name=t", "-c", "user.email=t@example.invalid", "-C", str(cwd), *args],
                          check=check, capture_output=True, text=True)


class ReapMergedTest(unittest.TestCase):
    def setUp(self):
        self.tmp = pathlib.Path(tempfile.mkdtemp(prefix="reap-merged-test-", dir="/var/tmp"))
        self.addCleanup(shutil.rmtree, self.tmp)
        self.origin = self.tmp / "origin.git"
        git(self.tmp, "init", "-q", "--bare", "-b", "main", str(self.origin))
        self.main = self.tmp / "main"
        git(self.tmp, "clone", "-q", str(self.origin), str(self.main))
        (self.main / "tools").mkdir()
        shutil.copy(SCRIPT, self.main / "tools/reap_merged.py")
        shutil.copy(REPO / "tools/remove_worktree.py", self.main / "tools/remove_worktree.py")
        shutil.copy(REPO / "tools/work_root.py", self.main / "tools/work_root.py")
        git(self.main, "checkout", "-q", "-b", "main")
        (self.main / ".gitignore").write_text("build/\n")
        git(self.main, "add", "tools", ".gitignore")
        git(self.main, "commit", "-q", "-m", "init", "--no-gpg-sign")
        git(self.main, "push", "-q", "origin", "main")
        (self.main / ".claude/worktrees").mkdir(parents=True)
        self.ledger_rows = []
        self.gh_prs = {}  # branch -> list of {"number", "headRefOid", "state"}

    def add_worktree(self, name, *, commit=True, push=False, owner="seat-a", lock=True, remote_name=None):
        wt = self.main / ".claude/worktrees" / name
        git(self.main, "worktree", "add", "-q", "--no-track", "-b", name, str(wt))
        if commit:
            (wt / f"{name}.txt").write_text(name)
            git(wt, "add", f"{name}.txt")
            git(wt, "commit", "-q", "-m", name, "--no-gpg-sign")
        if push:
            git(wt, "push", "-q", "origin", f"{name}:refs/heads/{remote_name or name}")
        if lock:
            git(self.main, "worktree", "lock", "--reason", "test", str(wt))
        if owner:
            self.ledger_rows.append(f"| .claude/worktrees/{name} (branch {name}) | {owner} | test | when merged |")
        return wt

    def land(self, name):
        """Merge the branch into origin/main with a merge commit, so the tip becomes an ancestor."""
        git(self.main, "fetch", "-q", "origin")
        git(self.main, "checkout", "-q", "main")
        git(self.main, "merge", "-q", "--no-ff", "--no-gpg-sign", "-m", f"merge {name}", name)
        git(self.main, "push", "-q", "origin", "main")

    def run_tool(self, *args, cwd=None):
        ledger = self.tmp / "ledger.md"
        ledger.write_text("# ledger\n\n| artifact | owner | purpose | remove-when |\n|---|---|---|---|\n"
                          + "\n".join(self.ledger_rows) + "\n")
        gh = self.tmp / "gh"
        gh.write_text("#!/usr/bin/env python3\nimport json,sys\nprs=json.load(open(%r))\n"
                      "if sys.argv[1:3]==['repo','view']:\n"
                      "    print(json.dumps({'defaultBranchRef':{'name':'main'}})); sys.exit(0)\n"
                      "out=[]\n"
                      "if '--head' in sys.argv:\n"
                      "    b=sys.argv[sys.argv.index('--head')+1]\n"
                      "    out=[dict(p,headRefName=b) for p in prs.get(b,[])]\n"
                      "elif '--search' in sys.argv:\n"
                      "    q=sys.argv[sys.argv.index('--search')+1]\n"
                      "    out=[dict(p,headRefName=b) for b,l in prs.items() for p in l if q in p.get('commits',[])]\n"
                      "print(json.dumps(out))\n" % str(self.tmp / "prs.json"))
        gh.chmod(0o755)
        (self.tmp / "prs.json").write_text(json.dumps(self.gh_prs))
        env = dict(os.environ, REAP_LEDGER=str(ledger), REAP_LOG=str(self.tmp / "log/reap.jsonl"), REAP_GH=str(gh))
        return subprocess.run([sys.executable, "-I", str(self.main / "tools/reap_merged.py"), *args],
                              cwd=cwd or self.tmp, env=env, capture_output=True, text=True, timeout=TOOL_TIMEOUT_S)

    def records(self):
        return [json.loads(line) for line in (self.tmp / "log/reap.jsonl").read_text().splitlines()]

    def add_submodule(self):
        """A submodule in the main checkout, pushed to origin, that worktrees initialise (the stand-in for extern/luau)."""
        up = self.tmp / "up-luau"
        sgit(self.tmp, "init", "-q", "-b", "master", str(up))
        (up / "file.txt").write_text("luau 1\n")
        sgit(up, "add", "file.txt")
        sgit(up, "commit", "-q", "-m", "luau 1", "--no-gpg-sign")
        sgit(self.main, "submodule", "add", "-q", str(up), "extern/luau")
        sgit(self.main, "commit", "-q", "-m", "add luau", "--no-gpg-sign")
        sgit(self.main, "push", "-q", "origin", "main")

    def shared_submodule_config(self):
        return sgit(self.main, "config", "--get-regexp", r"^submodule\.", check=False).stdout

    def run_tool_default_ledger(self, work_root):
        env = {k: v for k, v in os.environ.items() if k != "REAP_LEDGER"}
        env.update(NEVR_RUNTIME_WORK_ROOT=str(work_root), REAP_LOG=str(self.tmp / "log/reap.jsonl"))
        return subprocess.run([sys.executable, "-I", str(self.main / "tools/reap_merged.py")],
                              cwd=self.tmp, env=env, capture_output=True, text=True, timeout=TOOL_TIMEOUT_S)

    def test_without_reap_ledger_the_default_ledger_is_made_in_the_work_root(self):
        wr = self.tmp / "wr"
        result = self.run_tool_default_ledger(wr)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual((wr / "LEDGER.md").read_text(),
                         "| artifact | owner | purpose | remove-when |\n|---|---|---|---|\n")

    def test_an_empty_reap_ledger_is_the_default_as_an_empty_dotenv_value_sets_it(self):
        wr = self.tmp / "wr"
        env = dict(os.environ, NEVR_RUNTIME_WORK_ROOT=str(wr), REAP_LEDGER="",
                   REAP_LOG=str(self.tmp / "log/reap.jsonl"))
        result = subprocess.run([sys.executable, "-I", str(self.main / "tools/reap_merged.py")],
                                cwd=self.tmp, env=env, capture_output=True, text=True, timeout=TOOL_TIMEOUT_S)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertTrue((wr / "LEDGER.md").exists())

    def test_an_existing_default_ledger_is_kept_as_it_is(self):
        wr = self.tmp / "wr"
        wr.mkdir()
        (wr / "LEDGER.md").write_text("| a | b | c | d |\n|---|---|---|---|\n| row | s | p | r |\n")
        result = self.run_tool_default_ledger(wr)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("| row | s | p | r |", (wr / "LEDGER.md").read_text())

    def test_a_named_ledger_that_is_absent_is_refused_and_not_made(self):
        env = dict(os.environ, REAP_LEDGER=str(self.tmp / "nope.md"), REAP_LOG=str(self.tmp / "log/reap.jsonl"))
        result = subprocess.run([sys.executable, "-I", str(self.main / "tools/reap_merged.py")],
                                cwd=self.tmp, env=env, capture_output=True, text=True, timeout=TOOL_TIMEOUT_S)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("cannot read the ledger", result.stderr)
        self.assertFalse((self.tmp / "nope.md").exists())

    def test_a_worktree_with_an_initialised_submodule_is_reaped_and_the_shared_config_keeps_its_entry(self):
        self.add_submodule()
        gone = self.add_worktree("gone", push=True)
        stays = self.add_worktree("stays", push=True)
        for wt in (gone, stays):
            sgit(wt, "submodule", "update", "--init", "extern/luau")
        self.land("gone")
        before = self.shared_submodule_config()
        self.assertIn("submodule.extern/luau.active true", before)
        with real_repo_guard.real_repo_unchanged(self):
            result = self.run_tool("--apply", "--owner", "seat-a")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertFalse(gone.exists())
        self.assertIn("done: worktree removed", result.stdout)
        self.assertEqual(self.shared_submodule_config(), before)
        self.assertRegex(sgit(stays, "submodule", "status", "extern/luau").stdout, r"^ [0-9a-f]{40} extern/luau")
        actions = [r["action"] for r in self.records()]
        for a in ("submodule-gitfile-removed", "modules-moved-aside", "git-worktree-remove", "worktree-remove"):
            self.assertIn(a, actions)

    def test_a_submodule_commit_on_no_remote_keeps_the_worktree(self):
        self.add_submodule()
        wt = self.add_worktree("held", push=True)
        sgit(wt, "submodule", "update", "--init", "extern/luau")
        sub = wt / "extern/luau"
        pinned = sgit(sub, "rev-parse", "HEAD").stdout.strip()
        sgit(sub, "checkout", "-q", "-b", "side")
        (sub / "work.txt").write_text("unpushed\n")
        sgit(sub, "add", "work.txt")
        sgit(sub, "commit", "-q", "-m", "unpushed work", "--no-gpg-sign")
        sgit(sub, "checkout", "-q", "--detach", pinned)
        self.land("held")
        with real_repo_guard.real_repo_unchanged(self):
            result = self.run_tool("--apply")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertRegex(result.stdout, r"KEEP  \.claude/worktrees/held[^\n]*\n\s+- extern/luau: 1 commit\(s\) in its repository are on no remote")
        self.assertTrue(wt.exists())
        self.assertEqual(sgit(sub, "log", "--format=%s", "side", "-1").stdout.strip(), "unpushed work")

    def test_dry_run_changes_nothing_and_applies_every_proof(self):
        merged = self.add_worktree("merged", push=True)
        self.land("merged")
        (merged / "build").mkdir()
        (merged / "build/obj.o").write_text("x")
        self.add_worktree("unmerged")
        dirty = self.add_worktree("dirty")
        (dirty / "scratch.txt").write_text("work")
        self.land("dirty")
        logs = self.add_worktree("logs")
        self.land("logs")
        (logs / ".gitignore").write_text("*.log\n")
        git(logs, "add", ".gitignore")
        git(logs, "commit", "-q", "-m", "ignore", "--no-gpg-sign")
        self.land("logs")
        (logs / "run.log").write_text("evidence")
        self.add_worktree("unledgered", owner=None)
        self.land("unledgered")
        before = git(self.main, "worktree", "list").stdout
        result = self.run_tool()
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        out = result.stdout
        self.assertIn("REAP  .claude/worktrees/merged", out)
        self.assertIn("build/", out)
        self.assertRegex(out, r"KEEP  \.claude/worktrees/unmerged[^\n]*\n\s+- not merged")
        self.assertRegex(out, r"KEEP  \.claude/worktrees/dirty[^\n]*\n(.*\n)*?\s+- uncommitted or untracked work: \?\? scratch.txt")
        self.assertRegex(out, r"KEEP  \.claude/worktrees/logs[^\n]*\n(.*\n)*?\s+- ignored files that are not build output.*run\.log")
        self.assertRegex(out, r"KEEP  \.claude/worktrees/unledgered[^\n]*\n(.*\n)*?\s+- not in the ledger")
        self.assertEqual(git(self.main, "worktree", "list").stdout, before, "a dry run changed the worktrees")
        self.assertTrue((merged / "build/obj.o").exists())

    def test_a_process_with_its_cwd_inside_blocks_removal(self):
        wt = self.add_worktree("busy")
        self.land("busy")
        proc = subprocess.Popen(["sleep", "30"], cwd=wt)
        self.addCleanup(lambda: (proc.kill(), proc.wait()))
        result = self.run_tool()
        self.assertRegex(result.stdout, rf"KEEP  \.claude/worktrees/busy[^\n]*\n\s+- process cwd inside: {proc.pid} sleep")

    def test_apply_removes_worktree_branches_and_writes_ledger_and_log(self):
        wt = self.add_worktree("done", push=True)
        self.land("done")
        (wt / "build").mkdir()
        (wt / "build/obj.o").write_text("x")
        result = self.run_tool("--apply")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertFalse(wt.exists())
        self.assertEqual(git(self.main, "branch", "--list", "done").stdout.strip(), "")
        # The branch is merged by ancestry but no PR proves it, so origin keeps its branch.
        self.assertIn("done", git(self.main, "ls-remote", "--heads", "origin", "done").stdout)
        self.assertIn("origin branch kept", result.stdout)
        ledger = (self.tmp / "ledger.md").read_text()
        self.assertRegex(ledger, r"\| \.claude/worktrees/done \+ branch done \(tip [0-9a-f]{12}\) \| seat-a \|.*removed ")
        actions = [r["action"] for r in self.records()]
        for a in ("start", "unlock", "worktree-remove", "branch-delete-local", "ledger-row", "end"):
            self.assertIn(a, actions)

    def test_a_squash_merged_pr_with_the_exact_head_is_reaped_and_origin_branch_deleted(self):
        wt = self.add_worktree("squashed", push=True)
        tip = git(wt, "rev-parse", "HEAD").stdout.strip()
        self.gh_prs["squashed"] = [{"number": 7, "headRefOid": tip, "state": "MERGED"}]
        result = self.run_tool("--apply")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertFalse(wt.exists())
        self.assertEqual(git(self.main, "ls-remote", "--heads", "origin", "squashed").stdout.strip(), "")
        self.assertIn("origin branch squashed deleted", result.stdout)

    def test_failed_remote_delete_still_records_the_local_removal_in_ledger(self):
        wt = self.add_worktree("push-denied", push=True)
        tip = git(wt, "rev-parse", "HEAD").stdout.strip()
        self.gh_prs["push-denied"] = [{"number": 8, "headRefOid": tip, "state": "MERGED"}]
        git(self.origin, "config", "receive.denyDeletes", "true")

        result = self.run_tool("--apply")

        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertFalse(wt.exists(), result.stdout + result.stderr)
        self.assertEqual(git(self.main, "branch", "--list", "push-denied").stdout.strip(), "")
        self.assertIn("push-denied", git(self.main, "ls-remote", "--heads", "origin", "push-denied").stdout)
        ledger = (self.tmp / "ledger.md").read_text()
        self.assertIn("origin branch push-denied deletion failed", ledger)
        actions = [record["action"] for record in self.records()]
        self.assertIn("ledger-row", actions)
        self.assertIn("failed", actions)

    def test_a_pr_whose_head_ref_differs_from_the_local_branch_name_is_found(self):
        wt = self.add_worktree("local-name", push=True, remote_name="remote-name")
        git(wt, "config", "branch.local-name.remote", "origin")
        git(wt, "config", "branch.local-name.merge", "refs/heads/remote-name")  # its configured upstream
        tip = git(wt, "rev-parse", "HEAD").stdout.strip()
        self.gh_prs["remote-name"] = [{"number": 9, "headRefOid": tip, "state": "MERGED"}]
        result = self.run_tool("--apply")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertFalse(wt.exists())
        self.assertEqual(git(self.main, "ls-remote", "--heads", "origin", "remote-name").stdout.strip(), "")
        self.assertIn("origin branch remote-name deleted", result.stdout)

    def test_a_pr_found_only_by_the_tip_sha_is_found(self):
        wt = self.add_worktree("by-sha", push=True, remote_name="renamed-after-push")
        tip = git(wt, "rev-parse", "HEAD").stdout.strip()
        git(self.main, "push", "-q", "origin", ":refs/heads/renamed-after-push")  # the ref name is gone
        git(wt, "push", "-q", "origin", "by-sha:refs/heads/gone-name")
        self.gh_prs["gone-name"] = [{"number": 11, "headRefOid": tip, "state": "MERGED", "commits": [tip]}]
        git(self.main, "push", "-q", "origin", ":refs/heads/gone-name")
        result = self.run_tool("--apply")
        self.assertFalse(wt.exists(), result.stdout + result.stderr)
        self.assertIn("origin branch gone-name already gone", result.stdout)

    def test_main_merged_into_the_pr_branch_after_the_local_tip(self):
        wt = self.add_worktree("with-merge", push=True)
        tip = git(wt, "rev-parse", "HEAD").stdout.strip()
        # Someone pushes a merge commit onto the PR branch; the PR merges at that head.
        other = self.tmp / "other"
        git(self.tmp, "clone", "-q", str(self.origin), str(other))
        git(other, "checkout", "-q", "-B", "with-merge", "origin/with-merge")
        git(other, "commit", "-q", "--allow-empty", "-m", "merge main into the PR branch", "--no-gpg-sign")
        git(other, "push", "-q", "origin", "with-merge:refs/heads/with-merge")
        head = git(other, "rev-parse", "HEAD").stdout.strip()
        self.assertNotEqual(head, tip)
        self.gh_prs["with-merge"] = [{"number": 12, "headRefOid": head, "state": "MERGED"}]
        result = self.run_tool("--apply")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertFalse(wt.exists())
        self.assertEqual(git(self.main, "ls-remote", "--heads", "origin", "with-merge").stdout.strip(), "")
        self.assertIn("origin branch with-merge deleted", result.stdout)

    def test_another_agents_merged_pr_that_carries_the_tip_never_costs_its_origin_branch(self):
        # #310: a merged PR found only by the tip's sha can be someone else's branch that merged this
        # work. It proves the work landed; it does not make its head ref ours to delete.
        wt = self.add_worktree("mine", push=True)
        tip = git(wt, "rev-parse", "HEAD").stdout.strip()
        other = self.tmp / "other"
        git(self.tmp, "clone", "-q", str(self.origin), str(other))
        git(other, "checkout", "-q", "-b", "theirs", "origin/mine")
        git(other, "commit", "-q", "--allow-empty", "-m", "their work on top of mine", "--no-gpg-sign")
        git(other, "push", "-q", "origin", "theirs:refs/heads/theirs")
        head = git(other, "rev-parse", "HEAD").stdout.strip()
        self.gh_prs["theirs"] = [{"number": 21, "headRefOid": head, "state": "MERGED", "commits": [tip]}]
        result = self.run_tool("--apply")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertFalse(wt.exists(), "the work did land, so the worktree is redundant")
        self.assertIn("theirs", git(self.main, "ls-remote", "--heads", "origin", "theirs").stdout)
        self.assertIn("origin branch theirs kept (not this worktree's branch)", result.stdout)

    def test_a_branch_under_another_name_without_an_upstream_is_kept(self):
        # #310: pushed by explicit refspec under another name, no upstream configured: the merged PR
        # proves the work landed, but nothing proves that origin branch is this worktree's.
        wt = self.add_worktree("local-only-name", push=True, remote_name="pushed-name")
        tip = git(wt, "rev-parse", "HEAD").stdout.strip()
        self.gh_prs["pushed-name"] = [{"number": 22, "headRefOid": tip, "state": "MERGED"}]
        result = self.run_tool("--apply")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertFalse(wt.exists())
        self.assertIn("pushed-name", git(self.main, "ls-remote", "--heads", "origin", "pushed-name").stdout)
        self.assertIn("origin branch pushed-name kept (not this worktree's branch)", result.stdout)

    def test_a_live_branch_found_only_by_the_tip_sha_is_kept(self):
        wt = self.add_worktree("by-sha-live", push=True, remote_name="live-name")
        tip = git(wt, "rev-parse", "HEAD").stdout.strip()
        git(self.main, "push", "-q", "origin", ":refs/heads/live-name")
        git(wt, "push", "-q", "origin", "by-sha-live:refs/heads/other-live")
        self.gh_prs["other-live"] = [{"number": 23, "headRefOid": tip, "state": "MERGED", "commits": [tip]}]
        result = self.run_tool("--apply")
        self.assertFalse(wt.exists(), result.stdout + result.stderr)
        self.assertIn("other-live", git(self.main, "ls-remote", "--heads", "origin", "other-live").stdout)

    def test_a_sibling_branch_at_the_same_tip_with_a_merged_pr_survives(self):
        # Lane A's worktree tip is also the tip of lane B's origin branch, and B's PR merged.
        wt = self.add_worktree("lane-a", push=True)
        tip = git(wt, "rev-parse", "HEAD").stdout.strip()
        git(wt, "push", "-q", "origin", "lane-a:refs/heads/lane-b")
        self.gh_prs["lane-b"] = [{"number": 24, "headRefOid": tip, "state": "MERGED"}]
        result = self.run_tool("--apply")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertFalse(wt.exists(), "the merged PR carries the tip")
        self.assertIn("lane-b", git(self.main, "ls-remote", "--heads", "origin", "lane-b").stdout)
        self.assertIn("origin branch lane-b kept (not this worktree's branch)", result.stdout)

    def test_the_default_branch_is_never_deleted_whatever_the_pr_data_says(self):
        wt = self.add_worktree("weird", push=True)
        git(wt, "config", "branch.weird.remote", "origin")
        git(wt, "config", "branch.weird.merge", "refs/heads/main")  # hostile: upstream is the default branch
        self.land("weird")
        main_tip = git(self.main, "rev-parse", "HEAD").stdout.strip()
        tip = git(wt, "rev-parse", "HEAD").stdout.strip()
        self.gh_prs["main"] = [{"number": 25, "headRefOid": main_tip, "state": "MERGED", "commits": [tip]}]
        result = self.run_tool("--apply")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn(main_tip, git(self.main, "ls-remote", "--heads", "origin", "main").stdout)
        self.assertIn("refused: main is the default branch", result.stdout)

    def test_a_detached_head_worktree_is_reaped_without_touching_any_branch(self):
        wt = self.main / ".claude/worktrees/detached"
        git(self.main, "worktree", "add", "-q", "--detach", str(wt))
        (wt / "d.txt").write_text("d")
        git(wt, "add", "d.txt")
        git(wt, "commit", "-q", "-m", "detached work", "--no-gpg-sign")
        sha = git(wt, "rev-parse", "HEAD").stdout.strip()
        git(self.main, "worktree", "lock", "--reason", "test", str(wt))
        self.ledger_rows.append("| .claude/worktrees/detached | seat-a | test | when merged |")
        git(self.main, "checkout", "-q", "main")
        git(self.main, "merge", "-q", "--no-ff", "--no-gpg-sign", "-m", "merge detached", sha)
        git(self.main, "push", "-q", "origin", "main")
        heads = git(self.main, "ls-remote", "--heads", "origin").stdout
        result = self.run_tool("--apply")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertFalse(wt.exists())
        self.assertEqual(git(self.main, "ls-remote", "--heads", "origin").stdout, heads)

    def test_origin_branch_pushed_after_the_pr_merged_is_kept(self):
        wt = self.add_worktree("pushed-later", push=True)
        tip = git(wt, "rev-parse", "HEAD").stdout.strip()
        self.gh_prs["pushed-later"] = [{"number": 13, "headRefOid": tip, "state": "MERGED"}]
        (wt / "later.txt").write_text("x")
        git(wt, "add", "later.txt")
        git(wt, "commit", "-q", "-m", "after the merge", "--no-gpg-sign")
        git(wt, "push", "-q", "origin", "pushed-later:refs/heads/pushed-later")
        result = self.run_tool("--apply")
        self.assertTrue(wt.exists(), "the local commit made after the merge is not on any merged PR head")
        self.assertIn("do not contain the tip", result.stdout)

    def test_a_merged_pr_with_a_different_head_keeps_the_worktree(self):
        wt = self.add_worktree("later", push=True)
        self.gh_prs["later"] = [{"number": 8, "headRefOid": "0" * 40, "state": "MERGED"}]
        result = self.run_tool("--apply")
        self.assertTrue(wt.exists())
        self.assertIn("do not contain the tip", result.stdout)

    def test_a_record_that_cannot_be_written_aborts(self):
        self.add_worktree("x")
        blocker = self.tmp / "log"
        blocker.write_text("a file where the log directory must go")
        result = self.run_tool()
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("cannot open log", result.stderr)


if __name__ == "__main__":
    unittest.main()
