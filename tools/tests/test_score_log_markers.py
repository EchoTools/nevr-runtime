#!/usr/bin/env python3
"""Regression tests for current-format smoke-log markers."""

import os
import pathlib
import subprocess
import sys
import tempfile
import unittest


REPO = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO / "tools"))
import work_root  # noqa: E402
SCORE_LOG = REPO / "tests" / "smoke" / "score-log.sh"
SUBPROCESS_TIMEOUT_SECONDS = 120


def scratch_root() -> pathlib.Path:
    """The work root's test scratch, named when a test makes its directory, never at import."""
    return work_root.test_scratch()


def score(log: str, group: str = "server") -> subprocess.CompletedProcess[str]:
    with tempfile.TemporaryDirectory(prefix="score-log-markers-", dir=scratch_root()) as temp_dir:
        temp = pathlib.Path(temp_dir)
        log_path = temp / "captured.log"
        log_path.write_text(log, encoding="utf-8")
        environment = os.environ.copy()
        environment["TMPDIR"] = str(temp)
        return subprocess.run(
            [str(SCORE_LOG), str(log_path), group],
            cwd=REPO,
            env=environment,
            capture_output=True,
            check=False,
            text=True,
        )


def row(output: str, row_id: str) -> str:
    return next(line for line in output.splitlines() if line.split()[:1] == [row_id])


class CurrentSmokeMarkerTest(unittest.TestCase):
    def test_shutdown_marker_requires_the_console_handler(self):
        old_signal = score("[NEVR.PATCH] POSIX signal handlers installed\n")
        self.assertNotIn("PASS", row(old_signal.stdout, "S31"))
        console = score("[NEVR.PATCH] console ctrl handler installed\n")
        self.assertIn("PASS", row(console.stdout, "S31"))

    def test_current_boot_redirect_and_login_success_markers_score(self):
        log = (
            "[NEVR.PATCH] boot hooks installed ok=TrUe\n"
            "[NEVR.PATCH] service redirect key=auth from=source to=target\n"
            "[NEVR.WS] LOGIN SUCCESS\n"
            "[NEVR.HEADLESS] engine flags 0x1 -> 0x0 (bit0_render=CLEAR(HEADLESS))\n"
            "[NEVR.PATCH] hook FAILED name=LoadLibraryW reason=MH_ERROR_ALREADY_CREATED\n"
        )
        result = score(log, group="all")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("PASS", row(result.stdout, "B03"))
        self.assertIn("PASS", row(result.stdout, "S15"))
        self.assertIn("PASS", row(result.stdout, "S20"))
        self.assertIn("PASS", row(result.stdout, "S44"))

    def test_false_boot_marker_and_login_failure_override_success(self):
        log = (
            "[NEVR.PATCH] boot hooks installed ok=true\n"
            "[NEVR.PATCH] boot hooks installed ok=FALSE\n"
            "[NEVR.WS] LOGIN SUCCESS\n"
            "[NEVR.WS] login failed status=400\n"
            "[NEVR.HEADLESS] engine flags 0x1 -> 0x0 (bit0_render=CLEAR(HEADLESS))\n"
        )
        result = score(log, group="all")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("FAIL", row(result.stdout, "B03"))
        self.assertIn("FAIL", row(result.stdout, "S20"))

    def test_a_partial_loadlibrary_hook_install_scores_fail_and_a_full_one_passes(self):
        # #632: B09 had no fail pattern, so a partial install scored ABSENT. A partial install also ends the boot
        # with ok=false (the hooks are required), which B03 scores FAIL.
        partial = (
            "[NEVR.DLLHOOK] warn; hook FAILED name=LoadLibraryExA reason=MH_ERROR_MEMORY_PROTECT\n"
            "[NEVR.DLLHOOK] warn; LoadLibrary hooks PARTIAL (3/4)\n"
            "[NEVR.PATCH] warn; dll load hooks PARTIAL (3/4): loads through an unhooked variant\n"
            "[NEVR.PATCH] boot hooks installed ok=false\n"
        )
        result = score(partial, group="boot")
        self.assertIn("FAIL", row(result.stdout, "B09"))
        self.assertIn("FAIL", row(result.stdout, "B03"))
        self.assertNotEqual(result.returncode, 0)
        full = score("[NEVR.DLLHOOK] info; LoadLibrary hooks OK (4/4)\n[NEVR.PATCH] info; dll load hooks installed\n"
                     "[NEVR.PATCH] boot hooks installed ok=true\n", group="boot")
        self.assertIn("PASS", row(full.stdout, "B09"))
        self.assertIn("PASS", row(full.stdout, "B03"))

    def test_missing_login_marker_remains_absent(self):
        result = score("[NEVR.PATCH] boot hooks installed ok=true\n")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("ABSENT", row(result.stdout, "S20"))

    def test_client_auth_and_http_success_markers_still_score(self):
        log = (
            "[NEVR.AUTH] Configured: url=https://service.example/auth\n"
            "[NEVR.AUTH] Token refreshed successfully expires_in=3600s\n"
        )
        result = score(log, group="client")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("PASS", row(result.stdout, "C03"))
        self.assertIn("PASS", row(result.stdout, "C08"))

    def test_explicit_auth_http_failures_override_success_markers(self):
        log = (
            "[NEVR.AUTH] Configured: url=https://service.example/auth\n"
            "[NEVR.AUTH] Missing nevr_http_uri or nevr_http_key\n"
            "[NEVR.AUTH] Token refreshed successfully expires_in=3600s\n"
            "[NEVR.AUTH] token refresh failed (1 consecutive attempt) — will retry in 60s\n"
        )
        result = score(log, group="client")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("FAIL", row(result.stdout, "C03"))
        self.assertIn("FAIL", row(result.stdout, "C08"))

    def test_telemetry_transport_failure_marker_is_retained(self):
        log = (
            "[NEVR.TELEMETRY] Connected to telemetry server reconnect_count=0\n"
            "[NEVR.TELEMETRY] Connection error: http_status=502 retries=1 reconnect_count=1\n"
        )
        result = score(log, group="server")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("FAIL", row(result.stdout, "S30"))

    def test_status_form_real_hook_failure_overrides_boot_success(self):
        log = (
            "[NEVR.PATCH] boot hooks installed ok=true\n"
            "[NEVR.PATCH] hook failed name=NewHook status=MH_ERROR_UNSUPPORTED_FUNCTION\n"
            "[NEVR.HEADLESS] engine flags 0x1 -> 0x0 (bit0_render=CLEAR(HEADLESS))\n"
        )
        result = score(log, group="all")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("FAIL", row(result.stdout, "S44"))

    def test_msxml6_hook_row_passes_when_installed_and_fails_when_not(self):
        installed = ("[NEVR.MODULE] platform_compat initialized: 3/3 hooks installed "
                     "(tls=ok createdir=ok msxml6=ok)\n")
        result = score(installed, group="all")
        self.assertIn("PASS", row(result.stdout, "M04"))
        missing = ("[NEVR.MODULE] platform_compat initialized: 2/3 hooks installed "
                   "(tls=ok createdir=ok msxml6=FAILED)\n"
                   "[NEVR.MODULE] MSXML6 pass-through hook NOT installed \u2014 requests still reach the system "
                   "XMLHTTP object, but the pass-through line will not be logged\n")
        result = score(missing, group="all")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("FAIL", row(result.stdout, "M04"))

    def test_c12_scores_the_loadout_round_trip(self):
        # #772: the game server sends the loadout save again, so C12 scores the success line; a save the
        # runtime could not send (no session, no base address) turns it red.
        ok = score("[NEVR.GAMESERVER] [SAVE_SUCCESS] size=12\n", group="client")
        self.assertIn("PASS", row(ok.stdout, "C12"))
        self.assertIn("ABSENT", row(score("", group="client").stdout, "C12"))
        dropped = score("[NEVR.GAMESERVER] [SAVE_LOADOUT] Not in active session, slot=3 \u2014 loadout not sent\n",
                        group="client")
        self.assertIn("FAIL", row(dropped.stdout, "C12"))
        no_session = score("[NEVR.GAMESERVER] [SAVE_LOADOUT] No accepted client session for slot=3; not sending\n",
                           group="client")
        self.assertIn("FAIL", row(no_session.stdout, "C12"))
        base = score("[NEVR.GAMESERVER] [SAVE_LOADOUT] No game base address\n", group="client")
        self.assertIn("FAIL", row(base.stdout, "C12"))


class ImportOutsideCheckoutTest(unittest.TestCase):
    """The module names the work root when a test makes its directory, never at import: outside a checkout with
    $NEVR_RUNTIME_WORK_ROOT unset, pytest can still collect the file."""

    def test_the_module_imports_outside_a_checkout_without_the_work_root(self):
        probe = ("import importlib.util, sys\n"
                 "spec = importlib.util.spec_from_file_location('score_log_markers_probe', sys.argv[1])\n"
                 "module = importlib.util.module_from_spec(spec)\n"
                 "spec.loader.exec_module(module)\n"
                 "print('imported')\n")
        with tempfile.TemporaryDirectory() as here:
            environment = {key: value for key, value in os.environ.items()
                           if key not in ("NEVR_RUNTIME_WORK_ROOT", "NEVR_WORK_ROOT")}
            environment["GIT_CEILING_DIRECTORIES"] = str(pathlib.Path(here).parent)
            result = subprocess.run([sys.executable, "-c", probe, str(pathlib.Path(__file__).resolve())],
                                    cwd=here, env=environment, capture_output=True, text=True, check=False,
                                    timeout=SUBPROCESS_TIMEOUT_SECONDS)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("imported", result.stdout)
        self.assertNotIn("Traceback", result.stderr)


if __name__ == "__main__":
    unittest.main()
