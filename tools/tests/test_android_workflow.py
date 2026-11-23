"""The Android workflow runs only on demand (workflow_dispatch), and builds with the pinned NDK and vcpkg."""
from __future__ import annotations

import os
import pathlib
import shutil
import subprocess
import tempfile
import unittest

import yaml

REPO = pathlib.Path(__file__).resolve().parents[2]
WORKFLOW = REPO / ".github/workflows/android.yml"


class AndroidWorkflowTest(unittest.TestCase):
    def setUp(self):
        self.workflow = yaml.safe_load(WORKFLOW.read_text())
        self.triggers = self.workflow.get("on", self.workflow.get(True))

    def test_the_workflow_runs_only_on_demand(self):
        self.assertEqual(set(self.triggers), {"workflow_dispatch"})

    def test_the_job_builds_and_tests_with_the_pinned_ndk_and_vcpkg(self):
        text = WORKFLOW.read_text()
        self.assertIn("just test-android", text)
        self.assertIn("./.github/actions/setup-ndk", text)
        self.assertIn("30.0.16248370", (REPO / ".github/actions/setup-ndk/action.yml").read_text())
        self.assertIn('.vcpkg-commit', text)
        ndk = (REPO / "src/quest/CMakePresets.json").read_text()
        self.assertIn("NDK r30", ndk)


def pin_values() -> dict[str, str]:
    values = {}
    for line in (REPO / "tools/ndk.pin").read_text(encoding="utf-8").splitlines():
        if line and not line.startswith("#"):
            key, _, value = line.partition("=")
            values[key] = value
    return values


class NdkPinAgreementTest(unittest.TestCase):
    """tools/ndk.pin, the CI action and the Quest CMake check name one NDK, so they cannot drift apart."""

    def test_the_pin_names_r30_and_its_revision_and_build(self):
        pin = pin_values()
        self.assertEqual(pin["NDK_RELEASE"], "r30")
        self.assertEqual(pin["NDK_REVISION"], "30.0.16248370")
        self.assertEqual(pin["NDK_REVISION"], "30.0." + pin["NDK_BUILD"], "r30's Pkg.Revision is 30.0.<build>")

    def test_the_action_selects_the_pinned_revision_release_and_archive(self):
        pin = pin_values()
        action = (REPO / ".github/actions/setup-ndk/action.yml").read_text(encoding="utf-8")
        self.assertIn(f'echo "revision={pin["NDK_REVISION"]}" >> "$GITHUB_OUTPUT"', action)
        self.assertEqual(pin["NDK_URL"], f"https://dl.google.com/android/repository/android-ndk-{pin['NDK_RELEASE']}-linux.zip")
        self.assertIn(pin["NDK_URL"], action)
        self.assertIn(f"${{{{ runner.temp }}}}/android-ndk-{pin['NDK_RELEASE']}", action)
        self.assertIn(f"key: android-ndk-{pin['NDK_RELEASE']}-linux", action)
        self.assertIn("tools/ndk.pin", action, "the zip's sha256 is read from the pin, not copied into the action")
        self.assertIn("sha256sum -c", action)

    def test_cmake_checks_the_revision_the_pin_names_and_the_recipe_installs_it(self):
        quest = (REPO / "src/quest/CMakeLists.txt").read_text(encoding="utf-8")
        self.assertIn('include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/ndk_check.cmake")', quest, "the Quest project runs the check")
        cmake = CHECK.read_text(encoding="utf-8")
        self.assertIn('"${NEVR_NDK_REPO_ROOT}/tools/ndk.pin"', cmake, "the check reads the pin file, not a copy of its values")
        self.assertIn("IN ITEMS NDK_RELEASE NDK_REVISION", cmake)
        justfile = (REPO / "justfile").read_text(encoding="utf-8")
        self.assertIn("python3 -I tools/install_game_ndk.py --pin tools/ndk.pin", justfile)

    def test_the_missing_ndk_hint_names_the_recipe_without_running_it(self):
        """A backtick inside the recipe's double-quoted echo is a command substitution: it would run `just toolchain-ndk`, a download."""
        lines = (REPO / "justfile").read_text(encoding="utf-8").splitlines()
        recipe = lines.index("_require-ndk:")
        hint = lines[recipe + 1]
        self.assertIn("just toolchain-ndk", hint)
        self.assertNotIn("`", hint)


CHECK = REPO / "src/quest/cmake/ndk_check.cmake"
CMAKE = shutil.which("cmake")
CMAKE_TIMEOUT_S = 20
NDK_TOOLS_BIN = "toolchains/llvm/prebuilt/linux-x86_64/bin"
OTHER_NDK_REVISION = "26.3.11579264"

# The tool entries of a build tree configured with another NDK, as that tree's CMakeCache.txt holds them (the shape of a tree
# configured before the check existed: no entry records the NDK).
OTHER_NDK_CACHE = """\
# This is the CMakeCache file.
CMAKE_AR:FILEPATH={other}/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-ar
CMAKE_C_COMPILER_AR:FILEPATH={other}/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-ar
CMAKE_C_COMPILER_LAUNCHER:STRING=/usr/bin/ccache
CMAKE_LINKER:FILEPATH={other}/toolchains/llvm/prebuilt/linux-x86_64/bin/ld.lld
CMAKE_STRIP:FILEPATH={other}/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-strip
ANDROID_ABI:UNINITIALIZED=arm64-v8a
"""


@unittest.skipUnless(CMAKE, "cmake is not on PATH, so src/quest/cmake/ndk_check.cmake cannot be run as a script")
class QuestNdkCheckTest(unittest.TestCase):
    """src/quest/cmake/ndk_check.cmake, run with `cmake -P` against fake NDK directories (a source.properties each)."""

    def setUp(self):
        scratch = tempfile.TemporaryDirectory()
        self.addCleanup(scratch.cleanup)
        self.scratch = pathlib.Path(scratch.name)
        self.pinned = pin_values()["NDK_REVISION"]

    def fake_ndk(self, name: str, revision: str | None) -> pathlib.Path:
        ndk = self.scratch / name
        ndk.mkdir()
        if revision is not None:
            (ndk / "source.properties").write_text(f"Pkg.Desc = Android NDK\nPkg.Revision = {revision}\n", encoding="utf-8")
        return ndk

    def run_check(self, ndk: pathlib.Path, env_ndk: str | None = None, defines: dict[str, str] | None = None):
        """env_ndk is ANDROID_NDK_HOME (None: the NDK itself); defines are the cached entries of a configured tree."""
        env = dict(os.environ)
        env.pop("ANDROID_NDK_HOME", None)
        if env_ndk != "":
            env["ANDROID_NDK_HOME"] = str(ndk) if env_ndk is None else env_ndk
        args = [CMAKE, f"-DCMAKE_ANDROID_NDK={ndk}"]
        args += [f"-D{key}={value}" for key, value in (defines or {}).items()]
        args += ["-P", str(CHECK)]
        result = subprocess.run(args, cwd=self.scratch, env=env, capture_output=True, text=True, timeout=CMAKE_TIMEOUT_S, check=False)
        result.stderr = " ".join(result.stderr.split())  # cmake wraps a message at 80 columns: compare the words
        return result

    def tools_under(self, ndk: pathlib.Path) -> dict[str, str]:
        return {"CMAKE_AR": f"{ndk}/{NDK_TOOLS_BIN}/llvm-ar", "CMAKE_LINKER": f"{ndk}/{NDK_TOOLS_BIN}/ld.lld"}

    def test_the_pinned_revision_passes(self):
        ndk = self.fake_ndk("ndk-pinned", self.pinned)
        result = self.run_check(ndk)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn(f"nevr_quest: NDK {self.pinned} (r30, pinned by tools/ndk.pin) at {ndk}", result.stdout)

    def test_another_revision_is_refused_naming_both(self):
        result = self.run_check(self.fake_ndk("ndk-other", OTHER_NDK_REVISION))
        self.assertNotEqual(result.returncode, 0)
        self.assertIn(OTHER_NDK_REVISION, result.stderr)
        self.assertIn(self.pinned, result.stderr)
        self.assertIn("not verified", result.stderr, "the message states the consequence")

    def test_an_ndk_with_no_source_properties_is_refused(self):
        result = self.run_check(self.fake_ndk("ndk-bare", None))
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("has no source.properties", result.stderr)

    def test_a_toolchain_that_is_not_the_ndk_named_by_android_ndk_home_is_refused(self):
        ndk = self.fake_ndk("ndk-pinned", self.pinned)
        other = self.fake_ndk("ndk-named", self.pinned)
        result = self.run_check(ndk, env_ndk=str(other))
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("not ANDROID_NDK_HOME", result.stderr)

    def test_an_unset_android_ndk_home_is_refused(self):
        result = self.run_check(self.fake_ndk("ndk-pinned", self.pinned), env_ndk="")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("ANDROID_NDK_HOME is not set", result.stderr)

    def test_a_tree_whose_tools_are_under_the_ndk_in_use_passes(self):
        ndk = self.fake_ndk("ndk-pinned", self.pinned)
        result = self.run_check(ndk, defines=self.tools_under(ndk))
        self.assertEqual(result.returncode, 0, result.stderr)

    def test_a_tree_whose_tools_are_under_another_ndk_is_refused(self):
        ndk = self.fake_ndk("ndk-pinned", self.pinned)
        other = self.fake_ndk("ndk-old", OTHER_NDK_REVISION)
        result = self.run_check(ndk, defines=self.tools_under(other))
        self.assertNotEqual(result.returncode, 0)
        self.assertIn(str(other), result.stderr, "the message names the other NDK")
        self.assertIn(str(ndk), result.stderr, "the message names the NDK in use")
        self.assertIn("Delete this build tree", result.stderr)
        self.assertIn("set ANDROID_NDK_HOME back", result.stderr)

    def test_a_tree_configured_before_the_check_existed_is_refused(self):
        """Its cache records no NDK: the refusal rests on the cached tools alone."""
        ndk = self.fake_ndk("ndk-pinned", self.pinned)
        cache = OTHER_NDK_CACHE.format(other=self.scratch / "old-sdk/ndk" / OTHER_NDK_REVISION)
        defines = {}
        for line in cache.splitlines():
            if line and not line.startswith("#"):
                name_and_type, _, value = line.partition("=")
                defines[name_and_type.partition(":")[0]] = value
        result = self.run_check(ndk, defines=defines)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("was configured with another NDK", result.stderr)
        self.assertIn(str(self.scratch / "old-sdk/ndk" / OTHER_NDK_REVISION), result.stderr)


if __name__ == "__main__":
    unittest.main()
