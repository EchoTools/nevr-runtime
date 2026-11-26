"""The MinGW build fails on every warning (#639), and the flag is live.

Two layers. The first reads the root CMakeLists.txt and always runs. The second takes the compile command
CMake recorded for a real runtime source, swaps the source for a fixture and compiles it with
-fsyntax-only, so the flags are the project's own: a deliberate `#warning` must fail the compile, and a clean
file must pass.
It skips when build/mingw-release has no compile_commands.json: it reads a build, it does not make one."""
from __future__ import annotations

import json
import pathlib
import re
import shlex
import subprocess
import tempfile
import unittest

REPO = pathlib.Path(__file__).resolve().parents[2]
FIXTURES = REPO / "tools" / "tests" / "fixtures" / "werror"
COMPILE_COMMANDS = REPO / "build" / "mingw-release" / "compile_commands.json"
# Built without the precompiled header (src/runtime/CMakeLists.txt), so its command has no -include to strip.
RUNTIME_SOURCE = "src/runtime/hook/export_tracer.cpp"


def strip_comments(text: str) -> str:
    return "\n".join(re.sub(r"(?<!\\)#.*", "", line) for line in text.splitlines())


# The root block's condition: the MinGW build, and the host build of the logic-only unit tests (NEVR_HOST_UNIT_TESTS), which
# takes the same warnings so a test passes the same compiler checks in both.
MINGW_BLOCK = re.compile(r"\bif\s*\(\s*MINGW(\s+OR\s+NEVR_HOST_UNIT_TESTS)?\s*\)\s*add_compile_options\s*\((.*?)\n\s*\)", re.S)


def mingw_block(text: str) -> re.Match:
    """The root `if(MINGW ...)` block whose add_compile_options() call carries the warnings."""
    block = MINGW_BLOCK.search(strip_comments(text))
    if not block:
        raise AssertionError("CMakeLists.txt has no if(MINGW) add_compile_options(...) block")
    return block


def mingw_options(text: str) -> str:
    """The body of the add_compile_options() call inside the root `if(MINGW)` block."""
    return mingw_block(text).group(2)


class WerrorFlagTest(unittest.TestCase):
    def test_the_mingw_options_carry_plain_werror(self):
        options = mingw_options((REPO / "CMakeLists.txt").read_text())
        self.assertIn("-Wall", options, "the block under test is empty or moved")
        self.assertRegex(options, re.compile(r"^\s*-Werror\s*$", re.M), "plain -Werror is missing from the MinGW compile options")

    def test_the_host_unit_tests_take_the_mingw_options(self):
        block = mingw_block((REPO / "CMakeLists.txt").read_text())
        self.assertTrue(block.group(1), "the host build of the logic-only unit tests (NEVR_HOST_UNIT_TESTS) no longer takes the MinGW warnings")

    def test_no_target_opts_out(self):
        # Tracked files only: an untracked tree inside the checkout (a worktree, a scratch copy) is not main. The test-target
        # fragments are included by the runtime's CMake file, so a target opts out in a fragment as well (issue #2886).
        tracked = subprocess.run(["git", "ls-files", "--", "*CMakeLists.txt", "src/runtime/tests/targets/*.cmake"], cwd=REPO,
                                 capture_output=True, text=True, check=True).stdout.split()
        self.assertTrue(tracked, "git ls-files lists no CMakeLists.txt: the scan would be watching nothing")
        offenders = []
        for rel in tracked:
            path = REPO / rel
            if rel.startswith(("build/", "extern/", "src/quest/")) or "/vcpkg" in rel:
                continue
            for number, line in enumerate(strip_comments(path.read_text(errors="replace")).splitlines(), 1):
                if "-Wno-error" in line:
                    offenders.append((rel, number, line.strip()))
        self.assertEqual(offenders, [], "a target opts out of -Werror")


def recorded_flags(argv: list, source: str) -> list:
    """The recorded argv without its source, outputs and dependency scanning. -fdeps-* only works with a -M
    option, which is removed with the dependency outputs, so GCC rejects the command if it stays (#713)."""
    kept = []
    skip = 0
    for arg in argv:
        if skip:
            skip -= 1
        elif arg in ("-o", "-MF", "-MT", "-MQ"):
            skip = 1
        elif arg in ("-c", "-MD", "-MMD") or arg == source or arg.startswith(("-fdeps-format=", "-fdeps-file=", "-fdeps-output=")):
            continue
        else:
            kept.append(arg)
    return kept


class RecordedFlagsTest(unittest.TestCase):
    """Needs no build tree: the filter that every live compile below depends on."""

    ARGV = ["g++", "-fmodules-ts", "-MD", "-MT", "x.obj", "-MF", "x.obj.d", "-fdeps-format=p1689r5",
            "-fdeps-file=x.ddi", "-fdeps-output=x.obj", "-Wall", "-Werror", "-o", "x.obj", "-c", "a.cpp"]

    def test_dependency_scanning_flags_are_removed_with_the_dependency_outputs(self):
        kept = recorded_flags(self.ARGV, "a.cpp")
        self.assertEqual(kept, ["g++", "-fmodules-ts", "-Wall", "-Werror"])


def compile_with(entry: dict, fixture: pathlib.Path) -> subprocess.CompletedProcess:
    """The recorded command with its source and outputs replaced: -fsyntax-only on the fixture."""
    kept = recorded_flags(shlex.split(entry["command"]), entry["file"])
    return subprocess.run(
        kept + ["-fsyntax-only", str(fixture)], cwd=entry["directory"], capture_output=True, text=True, timeout=120
    )


@unittest.skipUnless(COMPILE_COMMANDS.exists(), "no compile_commands.json in build/mingw-release")
class WerrorBuildTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        entries = json.loads(COMPILE_COMMANDS.read_text())
        cls.runtime = next(e for e in entries if e["file"].endswith(RUNTIME_SOURCE))

    def test_a_clean_file_compiles_with_the_project_flags(self):
        result = compile_with(self.runtime, FIXTURES / "clean.cpp")
        self.assertEqual(result.returncode, 0, result.stderr)

    def test_a_warning_fails_the_compile(self):
        result = compile_with(self.runtime, FIXTURES / "warning_canary.cpp")
        self.assertNotEqual(result.returncode, 0, "a deliberate #warning compiled: -Werror is not live")
        self.assertIn("-Werror=cpp", result.stderr)


NATIVE_LIST = REPO / "build" / "linux-native-debug" / "native_unit_tests.list"
NATIVE_RUNTIME_FRAGMENTS = REPO / "src" / "runtime" / "tests" / "native"


NATIVE_MARK = "NEVR-NATIVE-UNIT-EXCLUDED"
NATIVE_MARK_LINE = re.compile(r"^// " + NATIVE_MARK + r":(.*)$")
NATIVE_MARK_SUFFIXES = (".cpp", ".h", ".hpp", ".cc")
COMBAT_TEST_PATH = re.compile(r"(^|/)src/combat/(?:[^/]+/)*tests/[^/]+_test\.cpp$")


def native_marks(root: pathlib.Path):
    """Every line under root/src that names the exclusion mark, as (relative path, line number, text)."""
    found = []
    for path in sorted((root / "src").rglob("*")):
        if path.suffix not in NATIVE_MARK_SUFFIXES or not path.is_file():
            continue
        for number, line in enumerate(path.read_text(errors="replace").splitlines(), 1):
            if NATIVE_MARK in line:
                found.append((path.relative_to(root).as_posix(), number, line))
    return found


def native_mark_problems(root: pathlib.Path):
    """What is wrong with the marks under root: a line that is not the mark's form, an empty reason, a ';' or '|' in the
    reason (the configure's summary and the list syntax would read it wrongly), and a mark outside a combat *_test.cpp
    (the host build reads only those, so such a mark excludes nothing)."""
    problems = []
    for rel, number, line in native_marks(root):
        where = f"{rel}:{number}"
        matched = NATIVE_MARK_LINE.match(line)
        if not matched:
            problems.append(f"{where}: the line names {NATIVE_MARK} but is not '// {NATIVE_MARK}: <reason>'")
            continue
        reason = matched.group(1)
        if not reason.strip():
            problems.append(f"{where}: the mark has no reason")
        if ";" in reason or "|" in reason:
            problems.append(f"{where}: the reason holds ';' or '|'")
        if not COMBAT_TEST_PATH.search(rel):
            problems.append(f"{where}: a mark outside a combat tests/*_test.cpp excludes nothing")
    return problems


def marked_stems(root: pathlib.Path):
    return {pathlib.PurePosixPath(rel).stem for rel, _, line in native_marks(root) if NATIVE_MARK_LINE.match(line)}


class NativeMarkCheckTest(unittest.TestCase):
    """The check that every NEVR-NATIVE-UNIT-EXCLUDED mark is well formed, on planted trees and on this one."""

    def plant(self, files):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        root = pathlib.Path(tmp.name)
        for rel, text in files.items():
            target = root / rel
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_text(text)
        return root

    def test_a_well_formed_mark_passes(self):
        root = self.plant({"src/combat/x/tests/a_test.cpp": f"// {NATIVE_MARK}: needs <windows.h>, so the host compile stops\n"})
        self.assertEqual(native_mark_problems(root), [])
        self.assertEqual(marked_stems(root), {"a_test"})

    def test_an_empty_reason_fails(self):
        for text in (f"// {NATIVE_MARK}:\n", f"// {NATIVE_MARK}:   \n"):
            root = self.plant({"src/combat/tests/a_test.cpp": text})
            self.assertIn("no reason", " ".join(native_mark_problems(root)), text)

    def test_a_semicolon_or_pipe_in_the_reason_fails(self):
        for reason in ("needs windows; not host-compilable", "needs windows | not host-compilable"):
            root = self.plant({"src/combat/tests/a_test.cpp": f"// {NATIVE_MARK}: {reason}\n"})
            self.assertIn("';' or '|'", " ".join(native_mark_problems(root)), reason)

    def test_a_mark_outside_a_combat_test_source_fails(self):
        for rel in ("src/combat/tests/a_rules.h", "src/runtime/tests/a_test.cpp", "src/combat/loc/a_test.cpp", "src/combat/tests/a.cpp"):
            root = self.plant({rel: f"// {NATIVE_MARK}: a reason\n"})
            self.assertIn("excludes nothing", " ".join(native_mark_problems(root)), rel)

    def test_a_malformed_mark_line_fails(self):
        for line in (f"//{NATIVE_MARK}: a reason", f"/* {NATIVE_MARK}: a reason */", f"// {NATIVE_MARK} a reason"):
            root = self.plant({"src/combat/tests/a_test.cpp": line + "\n"})
            self.assertIn("is not '//", " ".join(native_mark_problems(root)), line)

    def test_this_tree_has_only_well_formed_marks(self):
        self.assertTrue(marked_stems(REPO), "no mark found in this tree: the form or the search moved")
        self.assertEqual(native_mark_problems(REPO), [])


@unittest.skipUnless(NATIVE_LIST.exists(), "no native_unit_tests.list in build/linux-native-debug")
class NativeUnitGlobTest(unittest.TestCase):
    """The host build (`just test-native-unit`) builds every src/combat/**/tests/*_test.cpp that carries no
    NEVR-NATIVE-UNIT-EXCLUDED mark, one binary each: a fragment's target or the glob's; and the target of each runtime fragment in
    src/runtime/tests/native. It reads the list the configure wrote; it builds nothing."""

    def sources(self):
        return sorted(p for p in (REPO / "src" / "combat").rglob("*_test.cpp") if p.parent.name == "tests")

    def runtime_targets(self):
        # Each src/runtime/tests/native/*.cmake fragment defines one target (src/runtime/tests/native/CMakeLists.txt).
        targets = []
        for fragment in sorted(NATIVE_RUNTIME_FRAGMENTS.glob("*.cmake")):
            found = re.search(r"add_executable\((test_[A-Za-z0-9_]+)\b", fragment.read_text())
            self.assertIsNotNone(found, f"{fragment} defines no test_ target")
            targets.append(found.group(1))
        return targets

    def test_every_combat_test_source_is_listed_or_excluded(self):
        excluded = marked_stems(REPO)
        expected = [p for p in self.sources() if p.stem not in excluded]
        listed = [line for line in NATIVE_LIST.read_text().splitlines() if line.strip()]
        # The runtime's native fragments each build one target (the SDK's yaml test, test_yaml_config, among them).
        host_only = self.runtime_targets()
        self.assertEqual(len(listed), len(expected) + len(host_only), f"the list names {len(listed)} binaries, the sources not excluded are {len(expected)} and host-only {len(host_only)}")
        names = {pathlib.Path(line).name for line in listed}
        for name in host_only:
            self.assertIn(name, names, f"{name} is not in the list")
        self.assertEqual(len(set(listed)), len(listed), "the list names one binary twice")
