"""The commit and the version reach only the translation units that read them (#930).

A new commit, or an uncommitted edit (git describe says `-dirty`), changes the build identity. Every compile
command that carries it is then out of date: when the definitions were global (`add_compile_definitions`) that was
every compile edge, 375 of 480 steps of the full tree (and every precompiled header), for a change nobody
reads. The identity is now defined per source file, on the files that read it, so a new commit recompiles those and
relinks.

The tests read the `build.ninja` of the configured tree (like test_build_identity_literal.py, they skip with no tree)
and the sources it compiles:

  - a compile edge carries exactly the identity macros its source file names, and no other;
  - the commit, the short commit and the describe string appear on no edge but those compile edges (no include
    path, no link line, no generated header can carry them past the check above);
  - the macros are read only in the .cpp/.c files, so a definition per source file is enough: a header that read one
    would be compiled into files that were given none (globals.h holds the fallbacks only)."""
from __future__ import annotations

import pathlib
import re
import unittest

REPO = pathlib.Path(__file__).resolve().parents[2]
BUILD = REPO / "build" / "mingw-release"
NINJA = BUILD / "build.ninja"

IDENTITY_MACROS = (
    "NEVR_PROJECT_VERSION",
    "NEVR_PROJECT_VERSION_MAJOR",
    "NEVR_PROJECT_VERSION_MINOR",
    "NEVR_PROJECT_VERSION_PATCH",
    "NEVR_PROJECT_VERSION_TWEAK",
    "NEVR_GIT_COMMIT_HASH",
    "NEVR_GIT_COMMIT_FULL",
    "NEVR_GIT_DESCRIBE",
)
MACRO = re.compile(r"\b(" + "|".join(IDENTITY_MACROS) + r")\b")
DEFINED_ON_COMMAND_LINE = re.compile(r"-D(" + "|".join(IDENTITY_MACROS) + r")=")
COMMENTS = re.compile(r"//[^\n]*|/\*.*?\*/", re.S)
EDGE = re.compile(r"^build (?P<outputs>[^:]+?): (?P<rule>\S+) (?P<inputs>[^|\n]*)", re.M)
SOURCE_SUFFIXES = (".c", ".cc", ".cpp", ".cxx")
TEST_TARGET = "test_behavioral"
# The compile edges of build_identity.cpp a tree has with the test targets configured: nevr_core's, and the copy that
# test_behavioral compiles for itself (src/runtime/tests/targets/test_behavioral.cmake). Without them, nevr_core's
# alone.
BUILD_IDENTITY_COMPILES_WITH_TEST_TARGETS = 2
BUILD_IDENTITY_COMPILES_WITHOUT_TEST_TARGETS = 1


def edges(text: str | None = None):
    """(outputs, rule, first input, whole text) of every build statement of build.ninja, or of `text` when given."""
    if text is None:
        text = NINJA.read_text(errors="replace")
    starts = [m.start() for m in re.finditer(r"^build ", text, re.M)] + [len(text)]
    for begin, end in zip(starts, starts[1:]):
        block = text[begin:end]
        m = EDGE.match(block)
        if m:
            inputs = m.group("inputs").split()
            yield m.group("outputs"), m.group("rule"), (inputs[0] if inputs else ""), block


def named_in(path: pathlib.Path) -> set[str]:
    """The identity macros a source file names outside its comments."""
    try:
        text = path.read_text(errors="replace")
    except OSError:
        return set()
    return set(MACRO.findall(COMMENTS.sub("", text)))


def source_path(first_input: str) -> pathlib.Path:
    p = pathlib.Path(first_input)
    return p if p.is_absolute() else BUILD / p


def compile_edges(text: str | None = None):
    for outputs, rule, first, block in edges(text):
        if "COMPILER" in rule and not rule.startswith("RC_") and "RC_COMPILER" not in rule:
            yield outputs, first, block


def is_dist(outputs: str, rule: str) -> bool:
    """The dist-* utility targets name their archive after the version (nevr-runtime-v<version>-windows-server.tar.zst);
    they are not part of `all`, so a new commit does not run them."""
    return rule == "CUSTOM_COMMAND" and "CMakeFiles/dist" in outputs


def is_reader_scan(outputs: str, rule: str, first: str, block: str) -> bool:
    """CMake's dyndep scan of a source file (`<source>.obj.ddi`, rule CXX_SCAN__*) preprocesses that file with the
    compile command's definitions, so the scan edge of a reader carries exactly what the reader's own compile edge
    carries. That is the same reader, not another place the commit reaches; a scan of a file that names no macro, or
    that carries other macros than its source names, is not allowed."""
    if not (outputs.endswith(".ddi") and "SCAN" in rule and first.endswith(SOURCE_SUFFIXES)):
        return False
    have = defined_on(block)
    return bool(have) and have == named_in(source_path(first))


def defined_on(block: str) -> set[str]:
    return set(DEFINED_ON_COMMAND_LINE.findall(block))


def names_test_target(outputs: str) -> bool:
    """A build edge's outputs name the test target: its link output (bin/test_behavioral.exe) or an object of its own
    (src/runtime/CMakeFiles/test_behavioral.dir/...). An input does not: a link that takes a test object is no test
    target."""
    return any(o.endswith(f"{TEST_TARGET}.exe") or f"{TEST_TARGET}.dir/" in o for o in outputs.split())


def expected_build_identity_compiles(text: str) -> int | None:
    """How many compile edges of build_identity.cpp the build.ninja `text` has: 2 when it configures the test targets,
    1 when it does not. None when the text has no build statement at all (empty, or not ninja): the caller fails on
    None, it does not read it as either count."""
    outputs = [o for o, _, _, _ in edges(text)]
    if not outputs:
        return None
    if any(names_test_target(o) for o in outputs):
        return BUILD_IDENTITY_COMPILES_WITH_TEST_TARGETS
    return BUILD_IDENTITY_COMPILES_WITHOUT_TEST_TARGETS


def check_build_identity_compiles(case: unittest.TestCase, text: str) -> None:
    """build_identity.cpp is compiled as many times as the premise of `text` says, and every compile of it carries
    -DCMAKE_BUILD_TYPE= (its reader reports unknown-build-type without it). A text with no premise fails: it is not a
    pass and not a skip."""
    expected = expected_build_identity_compiles(text)
    case.assertIsNotNone(expected, "build.ninja has no build statement, so whether the test targets are configured "
                                   "cannot be read")
    compiles = [(outputs, block) for outputs, first, block in compile_edges(text)
                if pathlib.Path(first).name == "build_identity.cpp"]
    case.assertEqual(len(compiles), expected,
                     f"build_identity.cpp has {len(compiles)} compile edges, and the premise of this build.ninja "
                     f"(its test targets configured or not) expects {expected}")
    missing = [outputs for outputs, block in compiles if not re.search(r"-DCMAKE_BUILD_TYPE=", block)]
    case.assertEqual(missing, [], "compiles of build_identity.cpp without -DCMAKE_BUILD_TYPE: that build reports "
                                  "unknown-build-type; add BUILD_TYPE to its nevr_build_identity_define READS")


@unittest.skipUnless(NINJA.exists(), "no configured tree in build/mingw-release")
class IdentityScope(unittest.TestCase):
    def test_a_compile_edge_carries_exactly_the_identity_macros_its_source_names(self):
        wrong = []
        seen = 0
        for outputs, first, block in compile_edges():
            seen += 1
            want = named_in(source_path(first)) if first.endswith(SOURCE_SUFFIXES) else set()
            have = defined_on(block)
            if have != want:
                wrong.append((outputs, sorted(have - want), sorted(want - have)))
        self.assertGreater(seen, 100, "the parser found too few compile edges to mean anything")
        self.assertEqual(wrong[:5], [], f"{len(wrong)} compile edges carry other macros than their source names "
                                        "(outputs, carried but not named, named but not carried)")

    def test_the_known_readers_are_given_what_they_read(self):
        carried = {}
        for outputs, first, block in compile_edges():
            if first.endswith(SOURCE_SUFFIXES) and defined_on(block):
                carried.setdefault(pathlib.Path(first).name, set()).update(defined_on(block))
        self.assertEqual(carried.get("build_identity.cpp"),
                         {"NEVR_PROJECT_VERSION", "NEVR_GIT_COMMIT_HASH", "NEVR_GIT_COMMIT_FULL", "NEVR_GIT_DESCRIBE"})
        self.assertEqual(carried.get("ws_bridge.cpp"), {"NEVR_PROJECT_VERSION"})
        self.assertEqual(carried.get("initialize.cpp"), {"NEVR_PROJECT_VERSION"})
        # The host states the build identity in a literal of its own, equal to the runtime's (#853).
        self.assertEqual(carried.get("host_identity.cpp"), {"NEVR_PROJECT_VERSION", "NEVR_GIT_COMMIT_FULL"})
        self.assertEqual(set(carried), {"build_identity.cpp", "ws_bridge.cpp", "initialize.cpp", "host_identity.cpp"},
                         "another file now reads the identity: give it its definition in its CMakeLists.txt")

    def test_every_compile_of_build_identity_is_given_the_build_type(self):
        # build_identity.cpp reports CMAKE_BUILD_TYPE and falls back to "unknown-build-type" without it, so every compile
        # of it (nevr_core in the shipped DLL, test_behavioral) must carry the define. The check is per compile edge: a
        # target that drops the entry from its nevr_build_identity_define READS list fails here, not in a unit test.
        # How many compiles there are depends on whether the tree configures the test targets (#2894): the count is the
        # premise's, read from the same build.ninja, and it must be equal to it, not at least it.
        check_build_identity_compiles(self, NINJA.read_text(errors="replace"))

    def test_every_edge_that_defines_a_macro_gives_it_the_same_value_and_the_values_belong_together(self):
        values: dict[str, set[str]] = {}
        for _, first, block in compile_edges():
            for name in IDENTITY_MACROS:
                for m in re.finditer(rf'-D{name}=\\"([^"\\]+)\\"', block):
                    values.setdefault(name, set()).add(m.group(1))
        one = {name: next(iter(v)) for name, v in values.items() if len(v) == 1}
        self.assertEqual({n: sorted(v) for n, v in values.items() if len(v) != 1}, {}, "one macro, two values")
        full, short = one["NEVR_GIT_COMMIT_FULL"], one["NEVR_GIT_COMMIT_HASH"]
        self.assertRegex(full, r"^[0-9a-f]{40}$")
        self.assertRegex(short, r"^[0-9a-f]{7,39}$", "NEVR_GIT_COMMIT_HASH is the abbreviated commit")
        self.assertTrue(full.startswith(short), f"the short commit {short} is not the start of {full}")
        self.assertRegex(one["NEVR_PROJECT_VERSION"], r"^\d+\.\d+\.\d+(-dev\.\d+\+[0-9a-f]{7,40})?$")
        # `git describe --tags --always --dirty`: a tag, or <tag>-<N>-g<abbreviated commit>, or the abbreviated commit
        # alone; "-dirty" may follow. Never the full commit and never a version.
        described = one["NEVR_GIT_DESCRIBE"].removesuffix("-dirty")
        at = re.search(r"-g([0-9a-f]+)$", described)
        self.assertTrue(
            (at and full.startswith(at.group(1))) or re.fullmatch(r"v\d+\.\d+\.\d+", described)
            or (re.fullmatch(r"[0-9a-f]{7,12}", described) and full.startswith(described)),
            f"{described!r} is not what git describe --tags --always gives for {full}")

    def test_the_commit_and_the_describe_string_are_on_no_edge_but_those_compile_edges(self):
        values = set()
        for _, first, block in compile_edges():
            for name in ("NEVR_GIT_COMMIT_FULL", "NEVR_GIT_COMMIT_HASH", "NEVR_GIT_DESCRIBE"):
                m = re.search(rf'-D{name}=\\"([^"\\]+)\\"', block)
                if m:
                    values.add(m.group(1))
        self.assertTrue(values, "no edge carries the commit: the tree has no reader at all")
        stray = [outputs for outputs, rule, first, block in edges()
                 if any(v in block for v in values)
                 and not (("COMPILER" in rule) and first.endswith(SOURCE_SUFFIXES) and defined_on(block))
                 and not is_dist(outputs, rule)
                 and not is_reader_scan(outputs, rule, first, block)]
        self.assertEqual(stray[:5], [], f"{len(stray)} edges other than the readers' compile edges carry the commit")


class HeadersDoNotRead(unittest.TestCase):
    """A definition per source file reaches the files that name the macro. A header that read one would be
    compiled into files that got none."""

    def test_only_globals_h_names_an_identity_macro_outside_a_comment_and_only_to_default_it(self):
        offenders = {}
        for suffix in ("*.h", "*.hpp"):
            for path in sorted((REPO / "src").rglob(suffix)) + sorted((REPO / "sdk").rglob(suffix)):
                rel = path.relative_to(REPO).as_posix()
                if rel.startswith("src/quest/"):
                    continue
                names = named_in(path)
                if names:
                    offenders[rel] = sorted(names)
        self.assertEqual(sorted(offenders), ["src/core/globals.h"], offenders)
        text = COMMENTS.sub("", (REPO / "src/core/globals.h").read_text())
        for line in text.splitlines():
            if MACRO.search(line):
                self.assertRegex(line, r"^\s*(#ifndef|#define)\s", f"globals.h may only default the macros: {line!r}")


# Synthetic build.ninja text for the premise: no tree is configured for these cases. Each block is one build statement
# with its variables; the first input is an absolute path, as CMake writes it.
CORE_COMPILE_OF_IDENTITY = r"""build src/core/CMakeFiles/nevr_core.dir/build_identity.cpp.obj: CXX_COMPILER__nevr_core_unscanned_Release /tree/src/core/build_identity.cpp || cmake_object_order_depends_target_nevr_core
  DEFINES = -DNDEBUG -DCMAKE_BUILD_TYPE=\"Release\" -DNEVR_PROJECT_VERSION=\"6.19.0-dev.116+e7d38d1e3\"
"""
TEST_COMPILE_OF_IDENTITY = r"""build src/runtime/CMakeFiles/test_behavioral.dir/__/core/build_identity.cpp.obj: CXX_COMPILER__test_behavioral_unscanned_Release /tree/src/core/build_identity.cpp || cmake_object_order_depends_target_test_behavioral
  DEFINES = -DNDEBUG -DCMAKE_BUILD_TYPE=\"Release\" -DNEVR_PROJECT_VERSION=\"6.19.0-dev.116+e7d38d1e3\"
"""
TEST_COMPILE_WITHOUT_BUILD_TYPE = r"""build src/runtime/CMakeFiles/test_behavioral.dir/__/core/build_identity.cpp.obj: CXX_COMPILER__test_behavioral_unscanned_Release /tree/src/core/build_identity.cpp || cmake_object_order_depends_target_test_behavioral
  DEFINES = -DNDEBUG -DNEVR_PROJECT_VERSION=\"6.19.0-dev.116+e7d38d1e3\"
"""
OTHER_COMPILE_OF_IDENTITY = r"""build src/other/CMakeFiles/other.dir/build_identity.cpp.obj: CXX_COMPILER__other_unscanned_Release /tree/src/core/build_identity.cpp
  DEFINES = -DNDEBUG -DCMAKE_BUILD_TYPE=\"Release\"
"""
TEST_LINK = r"""build bin/test_behavioral.exe: CXX_EXECUTABLE_LINKER__test_behavioral_Release src/runtime/CMakeFiles/test_behavioral.dir/tests/test_behavioral.cpp.obj
  LINK_LIBRARIES = -lgtest
"""
TEST_LINK_SECOND_OUTPUT = r"""build stamp.txt bin/test_behavioral.exe: CXX_EXECUTABLE_LINKER__test_behavioral_Release src/runtime/tests/test_behavioral.cpp.obj
"""
TOOL_LINK_OF_A_TEST_OBJECT = r"""build bin/tool.exe: CXX_EXECUTABLE_LINKER__tool src/runtime/CMakeFiles/test_behavioral.dir/tests/test_behavioral.cpp.obj
"""


class BuildIdentityPremise(unittest.TestCase):
    """The premise the test above reads, on synthetic text. It is a function of build.ninja's text, so these cases run on
    every checkout, configured or not."""

    def test_a_link_output_of_the_test_target_configures_the_test_targets(self):
        self.assertEqual(expected_build_identity_compiles(CORE_COMPILE_OF_IDENTITY + TEST_LINK),
                         BUILD_IDENTITY_COMPILES_WITH_TEST_TARGETS)

    def test_an_object_of_the_test_target_configures_the_test_targets(self):
        self.assertEqual(expected_build_identity_compiles(CORE_COMPILE_OF_IDENTITY + TEST_COMPILE_OF_IDENTITY),
                         BUILD_IDENTITY_COMPILES_WITH_TEST_TARGETS)

    def test_the_link_output_counts_as_any_one_of_an_edges_outputs(self):
        self.assertEqual(expected_build_identity_compiles(CORE_COMPILE_OF_IDENTITY + TEST_LINK_SECOND_OUTPUT),
                         BUILD_IDENTITY_COMPILES_WITH_TEST_TARGETS)

    def test_without_the_test_targets_one_compile_is_expected(self):
        self.assertEqual(expected_build_identity_compiles(CORE_COMPILE_OF_IDENTITY),
                         BUILD_IDENTITY_COMPILES_WITHOUT_TEST_TARGETS)

    def test_an_edge_that_takes_a_test_object_as_input_does_not_configure_the_test_targets(self):
        self.assertEqual(expected_build_identity_compiles(CORE_COMPILE_OF_IDENTITY + TOOL_LINK_OF_A_TEST_OBJECT),
                         BUILD_IDENTITY_COMPILES_WITHOUT_TEST_TARGETS)

    def test_an_empty_text_has_no_premise(self):
        self.assertIsNone(expected_build_identity_compiles(""))

    def test_a_text_that_is_not_ninja_has_no_premise(self):
        self.assertIsNone(expected_build_identity_compiles("this is not a build.ninja file\n"))

    def test_the_check_passes_a_tree_with_the_test_targets(self):
        check_build_identity_compiles(self, CORE_COMPILE_OF_IDENTITY + TEST_COMPILE_OF_IDENTITY + TEST_LINK)

    def test_the_check_passes_a_tree_without_the_test_targets(self):
        check_build_identity_compiles(self, CORE_COMPILE_OF_IDENTITY)

    def test_the_check_fails_a_test_target_that_lacks_its_compile_of_the_identity(self):
        with self.assertRaisesRegex(AssertionError, "compile edges"):
            check_build_identity_compiles(self, CORE_COMPILE_OF_IDENTITY + TEST_LINK)

    def test_the_check_fails_a_second_compile_when_the_test_targets_are_absent(self):
        with self.assertRaisesRegex(AssertionError, "compile edges"):
            check_build_identity_compiles(self, CORE_COMPILE_OF_IDENTITY + OTHER_COMPILE_OF_IDENTITY)

    def test_the_check_fails_a_compile_of_the_identity_without_the_build_type(self):
        with self.assertRaisesRegex(AssertionError, "without -DCMAKE_BUILD_TYPE"):
            check_build_identity_compiles(
                self, CORE_COMPILE_OF_IDENTITY + TEST_COMPILE_WITHOUT_BUILD_TYPE + TEST_LINK)

    def test_the_check_refuses_a_text_with_no_premise_and_does_not_pass_it(self):
        with self.assertRaisesRegex(AssertionError, "cannot be read"):
            check_build_identity_compiles(self, "")


if __name__ == "__main__":
    unittest.main()
