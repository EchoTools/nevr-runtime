"""#857: every place nEVR writes or reads resolves through core/nevr_root.h, and the one-time move runs first. KNOWN-WRONG #1232: the start-up log does not; it is written beside echovr.exe.

Source-shape sensors (the behaviour is src/runtime/tests/test_nevr_root.cpp, run under Wine):

  - the run log, the crash record and the asset cache each name nevr_root, and none of those files names
    the original game's %LOCALAPPDATA%\\EchoVR folder; the sign-in cache is the root's .credentials.json, and the one-time move
    only names an install's _local copy and the plugins folder beside the game (it never reads, copies or moves them); config.yaml
    is read from the root and never copied (the config choice, `nevr_config_yaml::Resolve`, #1255);
  - initialize.cpp runs the move after the boot log opens and before the main log, the config or any cache is opened;
  - the host's own folder names are tied to the same names at compile time;
  - the test target exists and both justfile lists run it.
"""

import re
import unittest
from pathlib import Path

from tools.tests.test_runtime_lifecycle_invariants import expanded_runtime_cmake, extract_braced_function, strip_comments


ROOT = Path(__file__).resolve().parents[2]


def read(path: str) -> str:
    return (ROOT / path).read_text()


class EveryWriterUsesTheRoot(unittest.TestCase):
    def test_each_site_resolves_through_nevr_root(self):
        sites = (
            ("src/runtime/log/run_log_writer.h", "inline bool Resolve(", "nevr_root::LogsDir("),
            ("src/runtime/lifecycle/crash_recovery.cpp", "static void PrepareCrashRecordPath(", "nevr_root::LogsDir("),
            ("src/runtime/patch/asset_cache.cpp", "std::wstring DefaultDir(", "nevr_root::CacheDir("),
        )
        for path, signature, call in sites:
            with self.subTest(path=path):
                self.assertIn(call, extract_braced_function(read(path), signature))

    def test_no_writer_names_the_original_games_folder(self):
        for path in (
            "src/runtime/log/builtin_filter.cpp",
            "src/runtime/lifecycle/crash_recovery.cpp",
            "src/runtime/patch/asset_cache.cpp",
        ):
            code = strip_comments(read(path))
            with self.subTest(path=path):
                self.assertNotIn("EchoVR\\\\logs", code)
                self.assertNotIn("\\\\EchoVR\\\\", code)
                self.assertNotIn("cosmetics\\\\v1", code, "the cosmetics folder is named once, in nevr_root.h")


class TheMoveRunsFirst(unittest.TestCase):
    def test_initialize_runs_the_move_between_the_boot_log_and_the_main_log(self):
        body = extract_braced_function(read("src/runtime/lifecycle/initialize.cpp"), "static VOID InitializeAfterGameImageGuard()")
        boot = body.index("nevr_boot_log_tee::Init()")
        move = body.index("nevr_root_move::RunAndLog()")
        log_filter = body.index("nevr_builtin_log_filter::Init(")
        self.assertLess(boot, move, "Log() reports through the boot tee only once it is open")
        self.assertLess(move, log_filter, "the main log must open in the root after the old logs have been moved")

    def test_the_boot_line_names_the_new_log_folder(self):
        code = read("src/runtime/lifecycle/initialize.cpp")
        self.assertIn("%%LOCALAPPDATA%%\\\\nevr\\\\echovr\\\\logs\\\\nevr-<timestamp>.jsonl", code)
        self.assertNotIn("%%LOCALAPPDATA%%\\\\EchoVR", code)

    def test_the_move_names_the_install_sign_in_cache_and_writes_no_cache(self):
        code = strip_comments(read("src/runtime/lifecycle/nevr_root_move.cpp"))
        # KNOWN-WRONG #857: config.yaml resolves under the root with the one-time move, so no pin of its absence here.
        self.assertEqual(len(re.findall(r"Names::kCredentials", code)), 1, "the one file named in _local")
        self.assertIn("Outcome::kNotLoaded", code, "a game-folder file is named as not loaded, never moved")
        self.assertNotIn("nevr_credential_write::", code, "the root's sign-in cache is written only by the sign-in cache's own save")

    def test_the_cache_is_selected_in_the_root_only(self):
        code = strip_comments(read("src/core/auth_token.h"))
        body = extract_braced_function(code, "inline CredentialCacheLocation SelectCredentialCacheLocation(const std::string& root)")
        self.assertIn("nevr_root::CredentialsPath(root)", body)
        for old in ("kLocalSuffixes", "SelectLegacyCredentialCacheLocation", "exeDir", "_local"):
            self.assertNotIn(old, code, "an old cache spot is never read again: only nevr_root_move touches one, once")

    def test_the_move_deletes_nothing(self):
        code = strip_comments(read("src/runtime/lifecycle/nevr_root_move.cpp"))
        self.assertEqual(re.findall(r"DeleteFileW\(", code), [], "a file is moved with MoveFileExW, never deleted")

    def test_config_yaml_is_chosen_by_the_config_choice(self):
        code = strip_comments(read("src/runtime/lifecycle/service_config.cpp"))
        self.assertIn("nevr_config_yaml::Resolve", code, "service_config.cpp asks the config choice where config.yaml is")

    def test_the_move_never_overwrites_and_deletes_nothing(self):
        code = strip_comments(read("src/runtime/lifecycle/nevr_root_move.cpp"))
        self.assertIn("MOVEFILE_COPY_ALLOWED", code)
        self.assertNotIn("MOVEFILE_REPLACE_EXISTING", code)
        self.assertNotIn("DeleteFileA", code)


class TheHostAndTheRuntimeNameTheSameFolders(unittest.TestCase):
    def test_host_paths_are_tied_to_nevr_root_at_compile_time(self):
        code = strip_comments(read("src/runtime/host/host_paths.h"))
        self.assertIn('#include "core/nevr_root.h"', read("src/runtime/host/host_paths.h"))
        self.assertIn("static_assert(IsRootChild(kLogsSubdirectory, nevr_root::Names<wchar_t>::kLogs)", code)
        self.assertIn("static_assert(IsRootChild(kCrashesSubdirectory, nevr_root::Names<wchar_t>::kCrashes)", code)


class TheTestRuns(unittest.TestCase):
    def test_the_target_is_built_and_both_justfile_lists_run_it(self):
        self.assertIn("add_executable(test_nevr_root", expanded_runtime_cmake(ROOT, "src/runtime/CMakeLists.txt", "src/runtime/tests/targets"))
        justfile = read("justfile")
        self.assertIn("--target test_nevr_root", justfile)
        loops = [m for m in re.findall(r"for test_name in ([^;]*); do", justfile) if "test_asset_cache" in m]
        self.assertEqual(len(loops), 1)
        self.assertIn("test_nevr_root", loops[0].split())


if __name__ == "__main__":
    unittest.main()
