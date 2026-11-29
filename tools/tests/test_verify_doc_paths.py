#!/usr/bin/env python3
"""Regression coverage for documented paths absent from a fresh worktree."""

from __future__ import annotations

import pathlib
import subprocess
import sys
import tempfile
import unittest

REPO = pathlib.Path(__file__).resolve().parents[2]
VERIFIER = REPO / "tools" / "verify_doc_paths.py"
sys.path.insert(0, str(REPO / "tools"))
import verify_doc_paths  # noqa: E402


class VerifyDocPathsSetupHintTest(unittest.TestCase):
    """A fresh worktree has no gen/ and no filled extern/; the tool must say so once, and still fail."""

    def _temp_repo(self, files):
        tmp = tempfile.TemporaryDirectory(prefix="verify-doc-paths-")
        self.addCleanup(tmp.cleanup)
        root = pathlib.Path(tmp.name)
        (root / "tools").mkdir()
        (root / "tools" / "verify_doc_paths.py").write_text(VERIFIER.read_text())
        for rel, text in files.items():
            path = root / rel
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(text)
        subprocess.run(["git", "init", "-q"], cwd=root, check=True)
        subprocess.run(["git", "add", "-A"], cwd=root, check=True)
        return root

    def _run_verifier(self, root):
        result = subprocess.run([sys.executable, str(root / "tools" / "verify_doc_paths.py")],
                                cwd=root, capture_output=True, text=True)
        return result.returncode, result.stdout + result.stderr

    def test_unfilled_gen_and_extern_say_so_once_and_still_fail(self):
        # The bare state as `git ls-files extern` shows it: the tracked CMakeLists.txt, and the four
        # submodule directories empty (no submodule checked out).
        root = self._temp_repo({
            "AGENTS.md": "Generated: `gen/cpp/x.pb.h`, `gen/`, submodule: `extern/breakpad/src/a.cc`.\n",
            "extern/CMakeLists.txt": "# tracked\n",
        })
        (root / "extern" / "breakpad").mkdir(parents=True)
        code, out = self._run_verifier(root)
        self.assertEqual(code, 1, out)
        hints = [line for line in out.splitlines() if "worktree-setup" in line]
        self.assertEqual(len(hints), 1, out)
        self.assertIn("gen/ and extern/ are filled by 'just worktree-setup'", hints[0])
        self.assertNotIn("doc-paths: FAIL", out, out)

    def test_missing_path_inside_a_filled_directory_still_fails(self):
        # The claims sit under a directory that holds files, so the checkout has filled it: a real defect.
        root = self._temp_repo({
            "AGENTS.md": "Submodule: `extern/minhook/include/Missing.h`; `extern/minhook/src/nope.c`.\n",
            "extern/minhook/include/MinHook.h": "// filled\n",
        })
        code, out = self._run_verifier(root)
        self.assertEqual(code, 1, out)
        self.assertIn("doc-paths: FAIL AGENTS.md claims `extern/minhook/include/Missing.h` — no such path", out)
        self.assertIn("doc-paths: FAIL AGENTS.md claims `extern/minhook/src/nope.c` — no such path", out)
        self.assertNotIn("worktree-setup", out, out)

    def test_filled_checkout_whose_claims_resolve_passes(self):
        root = self._temp_repo({
            "AGENTS.md": "`gen/cpp/x.pb.h` and `extern/minhook/include/MinHook.h`\n",
            "gen/cpp/x.pb.h": "// generated\n",
            "extern/minhook/include/MinHook.h": "// filled\n",
        })
        code, out = self._run_verifier(root)
        self.assertEqual(code, 0, out)
        self.assertIn("doc-paths: OK", out)


class VerifyDocPathsTest(unittest.TestCase):
    def test_doc_path_gate_passes_on_current_docs(self):
        result = subprocess.run([sys.executable, str(VERIFIER)], cwd=REPO,
                                 capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("doc-paths: OK", result.stdout)

    def test_source_comment_citation_to_a_missing_document_is_reported(self):
        files = {"a.cpp": "// see docs/design/gone.md for why\nint x;\n"}
        bad = verify_doc_paths.bad_source_refs(files, read=files.__getitem__, exists=lambda p: False)
        self.assertEqual(bad, [("a.cpp", 1, "docs/design/gone.md")])

    def test_source_comment_citation_to_an_existing_document_passes(self):
        files = {"a.h": "/// spec: docs/adr/0005-x.md\n"}
        bad = verify_doc_paths.bad_source_refs(files, read=files.__getitem__, exists=lambda p: True)
        self.assertEqual(bad, [])

    def test_other_repository_reference_is_not_checked_here(self):
        text = "// (echovr-reconstruction docs/earlyquit_field_analysis.md, from the disassembly)\n"
        self.assertEqual(list(verify_doc_paths.source_doc_refs(text)), [])
        # The marker only exempts what follows it on the same line.
        self.assertEqual(list(verify_doc_paths.source_doc_refs("// docs/a.md and echovr-reconstruction\n")),
                         [(1, "docs/a.md")])

    def test_every_tracked_source_citation_resolves_now(self):
        self.assertEqual(verify_doc_paths.bad_source_refs(verify_doc_paths.tracked_source_files()), [])


class VerifyDocPathsDocumentExcuseTest(unittest.TestCase):
    """A citation excused for one document is checked in every other document that names it."""

    # The citations the Quest combat documents make that do not resolve, as the check reported them when they were
    # absent from the tree. Each is excused for its own document, and only that one.
    QUEST_CITATIONS = {
        "docs/quest/combat/ceasefire_filter.md": (
            ["src/combat/match_control/ceasefire_filter_rules.h",
             "src/combat/match_control/ceasefire_filter_targets.h",
             "src/combat/match_control/ceasefire_filter.h",
             "src/combat/match_control/tests/ceasefire_filter_rules_test.cpp"],
            ["ceasefire_filter.cpp", "ceasefire_filter_test.cpp", "ceasefire_filter_rules.h"]),
        "docs/quest/combat/match_control_messages.md": (
            [], ["clock_pause.h", "orb_pause.cpp"]),
        "docs/quest/combat/pause_effects.md": (
            ["src/combat/match_control/pause_effects_rules.h", "src/runtime/combat/bindings/pause_effects.cpp"],
            ["pause_effects_targets.h", "pause_effects.h", "pause_effects_rules_test.cpp",
             "pause_effects_targets_test.cpp", "pause_effects_test.cpp", "pause_effects_binding_test.cpp"]),
        "docs/quest/combat/script_lifts.md": (["src/runtime/combat/rules_button.h"], []),
        "docs/quest/combat/powerboost.md": (["src/runtime/combat/powerboost.cpp"], []),
    }

    def _verify(self, files):
        tmp = tempfile.TemporaryDirectory(prefix="verify-doc-paths-")
        self.addCleanup(tmp.cleanup)
        root = pathlib.Path(tmp.name)
        (root / "tools").mkdir()
        (root / "tools" / "verify_doc_paths.py").write_text(VERIFIER.read_text())
        for rel, text in files.items():
            path = root / rel
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(text)
        subprocess.run(["git", "init", "-q"], cwd=root, check=True)
        subprocess.run(["git", "add", "-A"], cwd=root, check=True)
        result = subprocess.run([sys.executable, str(root / "tools" / "verify_doc_paths.py")],
                                cwd=root, capture_output=True, text=True)
        return result.returncode, result.stdout + result.stderr

    def test_each_logged_quest_citation_is_excused_in_its_own_document(self):
        files = {doc: "".join(f"Cites `{p}`.\n" for p in paths) + "".join(f"Names `{n}`.\n" for n in names)
                 for doc, (paths, names) in self.QUEST_CITATIONS.items()}
        code, out = self._verify(files)
        self.assertEqual(code, 0, out)
        self.assertIn("doc-paths: OK", out)

    def test_the_adr_citation_of_the_same_path_is_still_reported(self):
        files = {
            "docs/quest/combat/powerboost.md": "Cites `src/runtime/combat/powerboost.cpp`.\n",
            "docs/adr/0050-combat-message-schema.md": "Line 116 cites `src/runtime/combat/powerboost.cpp`.\n",
        }
        code, out = self._verify(files)
        self.assertEqual(code, 1, out)
        self.assertIn("doc-paths: FAIL docs/adr/0050-combat-message-schema.md claims "
                      "`src/runtime/combat/powerboost.cpp` — no such path", out)
        self.assertNotIn("FAIL docs/quest/combat/powerboost.md", out)

    def test_a_bare_name_excused_for_one_document_is_checked_in_another(self):
        files = {
            "docs/quest/combat/match_control_messages.md": "Names `orb_pause.cpp`.\n",
            "docs/design/other.md": "Names `orb_pause.cpp`.\n",
        }
        code, out = self._verify(files)
        self.assertEqual(code, 1, out)
        self.assertIn("doc-paths: FAIL docs/design/other.md names `orb_pause.cpp`", out)
        self.assertNotIn("FAIL docs/quest/combat/match_control_messages.md", out)


if __name__ == "__main__":
    unittest.main()
