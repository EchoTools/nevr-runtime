"""tools/run_tool_tests.py: every tools/tests run leaves a record that names its failures (#913).

These tests run the real script, as `just test-tools` does, against small suites written for each case.
"""

import ast
import concurrent.futures
import datetime
import getpass
import importlib.metadata
import importlib.util
import io
import json
import os
import resource
import select
import shlex
import shutil
import signal
import stat
import subprocess
import sys
import tempfile
import threading
import time
import types
import unittest
from unittest import mock
import xml.etree.ElementTree as ET
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
SCRIPT = REPO / "tools" / "run_tool_tests.py"
JUSTFILE = REPO / "justfile"

SUITE = '''
def test_holds():
    assert True

def test_breaks():
    assert 1 == 2
'''

ERROR_SUITE = '''
import pytest

@pytest.fixture
def broken():
    raise RuntimeError("fixture setup fails")

def test_uses_broken(broken):
    pass
'''

SLOW_SUITE = '''
import os, pathlib, time

def test_waits():
    # pytest's own process group, then its parent's (the wrapper's), written whole (rename) so the
    # test never reads it half-written.
    marker = pathlib.Path(os.environ["RUN_TOOL_TESTS_MARKER"])
    tmp = marker.with_suffix(".tmp")
    tmp.write_text(f"{os.getpgid(0)} {os.getpgid(os.getppid())}")
    tmp.rename(marker)
    go = os.environ.get("RUN_TOOL_TESTS_GO")
    deadline = time.monotonic() + 60
    while time.monotonic() < deadline and not (go and pathlib.Path(go).exists()):
        time.sleep(0.05)
'''

# Ignores the first SIGINT, so only a second signal can stop it.
STUBBORN_SUITE = SLOW_SUITE.replace("import os, pathlib, time", "import os, pathlib, signal, time").replace(
    "    marker = ", "    signal.signal(signal.SIGINT, signal.SIG_IGN)\n    marker = ")

# Exits at once but leaves a process holding pytest's output open (run with -s).
STRAY_SUITE = '''
import subprocess

def test_leaves_a_child():
    subprocess.Popen(["sleep", "300"])
'''

XFAIL_SUITE = '''
import pytest

@pytest.mark.xfail(strict=True)
def test_known():
    assert False
'''

# Deletes the JUnit XML after pytest's junitxml plugin wrote it.
DELETE_CONFTEST = '''
import os

def pytest_unconfigure(config):
    path = config.option.xmlpath
    if path and os.path.exists(path):
        os.remove(path)
'''

# Overwrites the JUnit XML after pytest's junitxml plugin wrote it (sessionfinish), before pytest exits.
GARBLE_CONFTEST = '''
def pytest_unconfigure(config):
    path = config.option.xmlpath
    if path:
        with open(path, "w") as f:
            f.write("<not xml")
'''

# Writes the environment pytest was started with to $RUN_TOOL_TESTS_ENVDUMP (whole, by rename).
ENV_SUITE = '''
import json, os, pathlib

def test_dumps_its_environment():
    dump = pathlib.Path(os.environ["RUN_TOOL_TESTS_ENVDUMP"])
    tmp = dump.with_suffix(".tmp")
    tmp.write_text(json.dumps(dict(os.environ)))
    tmp.rename(dump)
'''

# Makes a repository, a signed-by-default commit and an annotated tag the way a tool test does, with no identity of its own.
GIT_SUITE = '''
import pathlib, subprocess, tempfile

def run(repo, *args):
    done = subprocess.run(["git", "-C", str(repo), *args], capture_output=True, text=True)
    assert done.returncode == 0, done.stderr
    return done.stdout.strip()

def test_commits_and_tags_with_the_caller_wanting_signatures():
    with tempfile.TemporaryDirectory() as tmp:
        repo = pathlib.Path(tmp)
        run(repo, "init", "-q")
        (repo / "a.txt").write_text("one\\n")
        run(repo, "add", "a.txt")
        run(repo, "commit", "-q", "-m", "one")
        run(repo, "tag", "-a", "v1", "-m", "one")
        assert run(repo, "log", "-1", "--format=%an <%ae> %G?") == "nevr-test <test@example.invalid> N"
        assert run(repo, "symbolic-ref", "--short", "HEAD") == "main"
'''

# Runs git in a repository under the work root and in one outside it, each as if another account owned it (git's own
# GIT_TEST_ASSUME_DIFFERENT_OWNER, which makes its ownership check fail), with the child's git environment as it is.
SAFE_DIRECTORY_SUITE = '''
import os, subprocess

def rc(repo):
    env = dict(os.environ, GIT_TEST_ASSUME_DIFFERENT_OWNER="1")
    return subprocess.run(["git", "-C", repo, "ls-files"], capture_output=True, text=True, env=env).returncode

def test_a_repository_another_account_owns_is_read_under_the_work_root_and_refused_outside_it():
    assert rc(os.environ["RUN_TOOL_TESTS_INSIDE"]) == 0
    assert rc(os.environ["RUN_TOOL_TESTS_OUTSIDE"]) == 128
'''


PASS_SUITE = '''
def test_holds():
    assert True
'''

# Passes only in a pytest the runner started with plugin autoload off.
AUTOLOAD_PROBE_SUITE = '''
import os

def test_plugin_autoload_is_off():
    assert os.environ.get("PYTEST_DISABLE_PLUGIN_AUTOLOAD") == "1"
'''

# Passes only in a pytest-xdist worker.
WORKER_PROBE_SUITE = AUTOLOAD_PROBE_SUITE + '''
def test_runs_in_a_worker():
    assert os.environ.get("PYTEST_XDIST_WORKER", "").startswith("gw")
'''

# Exits at once but leaves a process in a session of its own holding pytest's output open (run with
# -s): a kill of pytest's process group does not reach it. Its pid goes to $RUN_TOOL_TESTS_MARKER.
SETSID_STRAY_SUITE = '''
import os, subprocess

def test_leaves_a_child_in_its_own_session():
    child = subprocess.Popen(["sleep", "300"], start_new_session=True)
    with open(os.environ["RUN_TOOL_TESTS_MARKER"], "w") as f:
        f.write(str(child.pid))
'''

# A prelude (see DRIVER) for a test that sends the runner a second signal: the runner writes a line to
# $RUN_TOOL_TESTS_HANDLED after it has handled each signal, so the test sends the next one when that state is
# reached and not after a guessed time, and the repeat window is `{repeat}` seconds, so the test does not depend
# on how long the runner took to get to its handler.
HANDLED_PRELUDE = (
    "real_on_signal = m.Run.on_signal\n"
    "def on_signal(self, signum, frame):\n"
    "    real_on_signal(self, signum, frame)\n"
    "    with open(os.environ['RUN_TOOL_TESTS_HANDLED'], 'a') as f:\n"
    "        f.write('handled\\n')\n"
    "m.Run.on_signal = on_signal\n"
    "m.REPEAT_S = {repeat}")

# Runs the script's main() with a change made first ({prelude}), as `python3 tools/run_tool_tests.py` would.
DRIVER = '''
import importlib.util, os, signal, subprocess, sys
spec = importlib.util.spec_from_file_location("run_tool_tests", {script!r})
m = importlib.util.module_from_spec(spec)
spec.loader.exec_module(m)
{prelude}
sys.exit(m.main(sys.argv[1:]))
'''


def kill_group(pgid: int) -> None:
    try:
        os.killpg(pgid, signal.SIGKILL)
    except (ProcessLookupError, PermissionError):
        pass


def load_script():
    spec = importlib.util.spec_from_file_location("run_tool_tests", SCRIPT)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


class RunToolTestsRecord(unittest.TestCase):
    def setUp(self):
        # An ignored signal survives exec, and the script keeps it ignored (as under nohup); a shell's
        # background job starts with SIGINT ignored. The script under test starts with the defaults.
        for s in (signal.SIGINT, signal.SIGTERM, signal.SIGHUP):
            if signal.getsignal(s) is signal.SIG_IGN:
                signal.signal(s, signal.SIG_DFL)
                self.addCleanup(signal.signal, s, signal.SIG_IGN)
        self.root = Path(tempfile.mkdtemp(prefix="run-tool-tests-"))
        self.addCleanup(shutil.rmtree, self.root, True)
        self.suite = self.write_suite("suite", SUITE)
        self.logs = self.root / "logs"

    def write_suite(self, name: str, body: str, conftest: str = "") -> Path:
        d = self.root / name
        d.mkdir(parents=True)
        (d / "test_sample.py").write_text(body, encoding="utf-8")
        # Pins pytest's rootdir to the suite, so test ids do not depend on where the temp dir sits.
        (d / "pytest.ini").write_text("[pytest]\n", encoding="utf-8")
        if conftest:
            (d / "conftest.py").write_text(conftest, encoding="utf-8")
        return d

    def env(self, log_dir: Path, **extra) -> dict:
        """The environment of a run of the script: the caller's, with the log directory, a serial pytest (a
        suite of two tests does not need workers) and none of the variables that change which plugins load or
        what they add (a test sets the ones it means to test); an `extra` value of None removes the variable."""
        env = dict(os.environ, NEVR_TEST_LOG_DIR=str(log_dir), NEVR_TEST_WORKERS="0")
        env.pop("PYTEST_ADDOPTS", None)
        env.pop("PYTEST_DISABLE_PLUGIN_AUTOLOAD", None)
        env.pop("PYTEST_XDIST_AUTO_NUM_WORKERS", None)
        for name in ("PYTEST_XDIST_WORKER", "PYTEST_XDIST_WORKER_COUNT", "PYTEST_XDIST_TESTRUNUID"):
            env.pop(name, None)  # the outer run may be a worker; the nested run is not one unless it starts workers
        env.update({k: v for k, v in extra.items() if v is not None})
        for name in [k for k, v in extra.items() if v is None]:
            env.pop(name, None)
        return env

    def run_script(self, log_dir: Path, *args: str, cwd: Path = REPO) -> subprocess.CompletedProcess:
        argv = list(args) if args else ["-q", "-p", "no:cacheprovider", str(self.suite)]
        return subprocess.run([sys.executable, str(SCRIPT), *argv], capture_output=True, text=True,
                              cwd=cwd, env=self.env(log_dir), timeout=120)

    def records(self, event: str = "end") -> list:
        lines = (self.logs / "runs.jsonl").read_text().splitlines()
        return [r for r in map(json.loads, lines) if r["event"] == event]

    def test_a_failing_run_keeps_its_output_names_the_failure_and_keeps_pytests_exit_code(self):
        result = self.run_script(self.logs)
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)

        records = self.records()
        self.assertEqual(len(records), 1)
        record = records[0]
        self.assertEqual(record["rc"], 1)
        self.assertEqual(record["failed"], ["test_sample::test_breaks"])
        self.assertEqual(record["junit_state"], "ok")
        self.assertFalse(record["interrupted"])
        self.assertIn("1 failed, 1 passed", record["summary"])
        self.assertIn(record["tree"], ("clean", "DIRTY"))
        self.assertRegex(record["head"], r"^[0-9a-f]{40}$")
        self.assertEqual(record["pytest"], importlib.metadata.version("pytest"))
        self.assertTrue(record["output_complete"])
        self.assertFalse(record["stray_kill_sent"])
        self.assertIsNone(record["read_error"])
        self.assertIsNone(record["log_error"])
        self.assertEqual(record["echo"], "complete")
        self.assertEqual(record["signals"], [])

        log = Path(record["log"]).read_text()
        self.assertEqual(Path(record["log"]).parent, self.logs)
        self.assertIn(f"test-tools: HEAD {record['head']}", log)
        self.assertIn(f"test-tools: cmd {' '.join(record['cmd'])}", log)
        self.assertIn("FAILED", log)
        self.assertIn("test_breaks", log)
        self.assertRegex(log, r"\ntest-tools: end \S+ rc=1\n$")

        cases = {c.get("name"): c for c in ET.parse(record["junit"]).getroot().iter("testcase")}
        self.assertIsNotNone(cases["test_breaks"].find("failure"))
        self.assertIsNone(cases["test_holds"].find("failure"))
        self.assertIn(f"test-tools: log {record['log']}", result.stdout)

    def test_the_installed_pytest_plugins_are_recorded(self):
        self.run_script(self.logs)
        record = self.records()[0]
        expected = {ep.name for ep in importlib.metadata.entry_points(group="pytest11")}
        self.assertEqual(set(record["plugins"]), expected)
        for name, dist in record["plugins"].items():
            self.assertRegex(dist, r"\S+ \S+")
        self.assertIn("test-tools: installed plugins ", Path(record["log"]).read_text())

    def test_an_xfail_run_keeps_its_summary(self):
        suite = self.write_suite("xfail", XFAIL_SUITE)
        result = self.run_script(self.logs, "-q", "-p", "no:cacheprovider", str(suite))
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("1 xfailed", self.records()[0]["summary"])

    def test_pytests_output_is_echoed_to_stdout(self):
        result = self.run_script(self.logs)
        self.assertIn("FAILED", result.stdout)
        self.assertIn("1 failed, 1 passed", result.stdout)
        self.assertIn("test-tools: end ", result.stdout)

    def test_output_that_is_not_utf8_is_kept_not_a_crash(self):
        suite = self.write_suite("bytes", "import sys\n\ndef test_prints():\n"
                                 "    sys.stdout.buffer.write(b'raw \\xff byte\\n')\n    sys.stdout.flush()\n")
        result = self.run_script(self.logs, "-q", "-s", "-p", "no:cacheprovider", str(suite))
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual(self.records()[0]["rc"], 0)
        self.assertIn("raw \ufffd byte", Path(self.records()[0]["log"]).read_text())

    def test_a_start_record_is_written_before_pytest_runs(self):
        self.run_script(self.logs)
        starts, ends = self.records("start"), self.records("end")
        self.assertEqual(len(starts), 1)
        self.assertEqual(starts[0]["log"], ends[0]["log"])
        self.assertNotIn("rc", starts[0])

    def test_each_run_appends_its_own_record(self):
        self.run_script(self.logs)
        self.run_script(self.logs)
        records = self.records()
        self.assertEqual(len(records), 2)
        self.assertEqual(len({r["junit"] for r in records} | {r["log"] for r in records}), 4)

    def test_two_runs_in_the_same_instant_get_different_files(self):
        module = load_script()
        now = datetime.datetime.now(datetime.timezone.utc)
        self.assertNotEqual(module.run_stem(now, "a" * 40), module.run_stem(now, "a" * 40))

    def test_an_errored_test_is_named_like_a_failed_one(self):
        suite = self.write_suite("errors", ERROR_SUITE)
        result = self.run_script(self.logs, "-q", "-p", "no:cacheprovider", str(suite))
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertEqual(self.records()[0]["failed"], ["test_sample::test_uses_broken"])

    def test_an_unparseable_junit_file_is_recorded_not_a_crash(self):
        suite = self.write_suite("garbled", SUITE, GARBLE_CONFTEST)
        result = self.run_script(self.logs, "-q", "-p", "no:cacheprovider", str(suite))
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        record = self.records()[0]
        self.assertEqual(record["junit_state"], "unparseable")
        self.assertEqual(record["failed"], [])

    def test_a_missing_junit_file_is_recorded(self):
        suite = self.write_suite("deleted", SUITE, DELETE_CONFTEST)
        result = self.run_script(self.logs, "-q", "-p", "no:cacheprovider", str(suite))
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        record = self.records()[0]
        self.assertEqual(record["junit_state"], "missing")
        self.assertEqual(record["failed"], [])

    def test_a_run_with_no_tests_keeps_its_summary(self):
        empty = self.root / "empty"
        empty.mkdir()
        (empty / "pytest.ini").write_text("[pytest]\n", encoding="utf-8")
        result = self.run_script(self.logs, "-q", "-p", "no:cacheprovider", str(empty))
        self.assertEqual(result.returncode, 5, result.stdout + result.stderr)
        self.assertIn("no tests ran", self.records()[0]["summary"])

    def test_with_no_arguments_it_runs_tools_tests_quietly(self):
        repo = self.root / "repo"
        (repo / "tools" / "tests").mkdir(parents=True)
        (repo / "tools" / "tests" / "test_sample.py").write_text(SUITE, encoding="utf-8")
        (repo / "pytest.ini").write_text("[pytest]\n", encoding="utf-8")
        result = subprocess.run([sys.executable, str(SCRIPT)], capture_output=True, text=True, cwd=repo,
                                env=self.env(self.logs), timeout=120)
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        record = self.records()[0]
        self.assertEqual(record["cmd"][-2:], ["-q", "tools/tests"])
        self.assertEqual(record["failed"], ["tools.tests.test_sample::test_breaks"])

    def test_a_passed_junitxml_is_refused(self):
        elsewhere = self.root / "elsewhere.xml"
        for spelling in (["--junitxml", str(elsewhere)], [f"--junitxml={elsewhere}"],
                         ["--junit-xml", str(elsewhere)], [f"--junit-xml={elsewhere}"]):
            with self.subTest(spelling=spelling[0]):
                result = self.run_script(self.logs, *spelling, str(self.suite))
                self.assertEqual(result.returncode, 2)
                self.assertIn("test-tools: FAIL --junitxml is not accepted", result.stderr)
                self.assertFalse((self.logs / "runs.jsonl").exists())
                self.assertFalse(elsewhere.exists())

    @unittest.skipIf(importlib.util.find_spec("pytest_randomly") is None, "pytest-randomly is not installed")
    def test_the_randomly_seed_is_drawn_passed_and_recorded(self):
        self.run_script(self.logs)
        record = self.records()[0]
        self.assertIsInstance(record["randomly_seed"], int)
        self.assertIn(f"--randomly-seed={record['randomly_seed']}", record["cmd"])
        self.assertIn(f"test-tools: randomly-seed {record['randomly_seed']}", Path(record["log"]).read_text())

    def test_randomly_disabled_in_the_arguments_adds_no_seed(self):
        self.run_script(self.logs, "-q", "-p", "no:cacheprovider", "-p", "no:randomly", str(self.suite))
        record = self.records()[0]
        self.assertIsNone(record["randomly_seed"])
        self.assertFalse(any(a.startswith("--randomly-seed") for a in record["cmd"]))

    @unittest.skipIf(importlib.util.find_spec("pytest_randomly") is None, "pytest-randomly is not installed")
    def test_randomly_disabled_in_pytest_addopts_adds_no_seed_and_the_run_still_runs(self):
        result = subprocess.run([sys.executable, str(SCRIPT), "-q", "-p", "no:cacheprovider", str(self.suite)],
                                capture_output=True, text=True, cwd=REPO, timeout=120,
                                env=self.env(self.logs, PYTEST_ADDOPTS="-p no:randomly"))
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        record = self.records()[0]
        self.assertIsNone(record["randomly_seed"])
        self.assertFalse(any(a.startswith("--randomly-seed") for a in record["cmd"]))
        self.assertEqual(record["failed"], ["test_sample::test_breaks"])

    @unittest.skipIf(importlib.util.find_spec("pytest_randomly") is None, "pytest-randomly is not installed")
    def test_a_given_seed_is_recorded_as_given(self):
        self.run_script(self.logs, "-q", "-p", "no:cacheprovider", "--randomly-seed=5", str(self.suite))
        record = self.records()[0]
        self.assertEqual(record["randomly_seed"], 5)
        self.assertEqual([a for a in record["cmd"] if a.startswith("--randomly-seed")], ["--randomly-seed=5"])

    @unittest.skipIf(importlib.util.find_spec("pytest_randomly") is None, "pytest-randomly is not installed")
    def test_a_path_that_says_randomly_still_gets_a_seed(self):
        named = self.root / "randomly_dir"
        shutil.copytree(self.suite, named)
        self.run_script(self.logs, "-q", "-p", "no:cacheprovider", str(named))
        self.assertIsInstance(self.records()[0]["randomly_seed"], int)

    @staticmethod
    def names_plugin(cmd: list, name: str) -> bool:
        return any(a == "-p" and b == name for a, b in zip(cmd, cmd[1:]))

    @unittest.skipIf(importlib.util.find_spec("xdist") is None, "pytest-xdist is not installed")
    def test_the_child_runs_on_xdist_workers_with_plugin_autoload_off(self):
        suite = self.write_suite("probe", WORKER_PROBE_SUITE)
        result = subprocess.run([sys.executable, str(SCRIPT), "-q", "-p", "no:cacheprovider", str(suite)],
                                capture_output=True, text=True, cwd=REPO, timeout=120,
                                env=self.env(self.logs, NEVR_TEST_WORKERS=None, PYTEST_XDIST_AUTO_NUM_WORKERS="2"))
        # The tests pass only in a worker, and only with the variable set in the child's environment.
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        for record in self.records("start") + self.records():
            cmd = record["cmd"]
            self.assertTrue(self.names_plugin(cmd, "xdist"), cmd)
            self.assertEqual(cmd[cmd.index("-n") + 1], "2")
            self.assertEqual((record["mode"], record["workers"], record["serial_reason"]), ("parallel", 2, None))
            self.assertEqual(record["plugin_autoload"], "off")
        if importlib.util.find_spec("pytest_randomly") is not None:
            self.assertTrue(self.names_plugin(self.records()[0]["cmd"], "randomly"))
        self.assertIn("test-tools: workers 2 (parallel)", Path(self.records()[0]["log"]).read_text())

    def test_a_serial_run_still_has_plugin_autoload_off(self):
        suite = self.write_suite("autoload", AUTOLOAD_PROBE_SUITE)
        result = self.run_script(self.logs, "-q", "-p", "no:cacheprovider", str(suite))
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        record = self.records()[0]
        self.assertEqual((record["mode"], record["workers"], record["serial_reason"]),
                         ("serial", 0, "NEVR_TEST_WORKERS=0"))
        self.assertNotIn("-n", record["cmd"])
        self.assertEqual(record["plugin_autoload"], "off")
        self.assertNotIn("WARN", result.stderr)
        self.assertIn("test-tools: workers 0 (serial: NEVR_TEST_WORKERS=0)\n", Path(record["log"]).read_text())

    @unittest.skipIf(importlib.util.find_spec("pytest") is None, "pytest is not installed")
    def test_without_xdist_the_run_is_serial_and_says_so_on_stderr_and_in_the_records(self):
        prelude = ("real = m.importlib.util.find_spec\n"
                   "m.importlib.util.find_spec = lambda name, *a: None if name == 'xdist' else real(name, *a)")
        result = self.run_driver(prelude, NEVR_TEST_WORKERS=None)
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        self.assertEqual(result.stderr.count("test-tools: WARN pytest-xdist is not installed"), 1, result.stderr)
        self.assertIn("serially", result.stderr)
        for record in self.records("start") + self.records():
            self.assertEqual((record["mode"], record["workers"]), ("serial", 0))
            self.assertIn("pytest-xdist is not installed", record["serial_reason"])
            self.assertNotIn("-n", record["cmd"])
            self.assertFalse(self.names_plugin(record["cmd"], "xdist"))
        self.assertIn("test-tools: workers 0 (serial: pytest-xdist is not installed)\n",
                      Path(self.records()[0]["log"]).read_text())
        self.assertEqual(self.records()[0]["failed"], ["test_sample::test_breaks"])

    @unittest.skipIf(importlib.util.find_spec("xdist") is None, "pytest-xdist is not installed")
    def test_the_workers_the_arguments_set_are_what_the_records_name(self):
        cases = (  # (arguments, mode, workers, serial_reason)
            (["-n", "0"], "serial", 0, "-n in the arguments is 0"),
            (["-n0"], "serial", 0, "-n in the arguments is 0"),
            (["-n", "3"], "parallel", 3, None),
            (["-n3"], "parallel", 3, None),
            (["--numprocesses", "3"], "parallel", 3, None),
            (["--numprocesses=3"], "parallel", 3, None),
            (["-n", "2", "-n", "3"], "parallel", 3, None),  # argparse keeps the last
            (["-p", "no:xdist"], "serial", 0, "-p no:xdist"),
        )
        # Each case is a whole run of the script on the suite, so the cases start together (each has its own log
        # directory): the test's wall time is one run's, not eight, and every case is still checked below.
        def run_case(i: int, given: list):
            logs = self.logs / str(i)
            return subprocess.run([sys.executable, str(SCRIPT), "-q", "-p", "no:cacheprovider", *given,
                                   str(self.suite)], capture_output=True, text=True, cwd=REPO, timeout=120,
                                  env=self.env(logs, NEVR_TEST_WORKERS="2"))

        with concurrent.futures.ThreadPoolExecutor(max_workers=len(cases)) as pool:
            runs = [pool.submit(run_case, i, list(given)) for i, (given, _, _, _) in enumerate(cases)]
            results = [run.result() for run in runs]
        for i, ((given, mode, workers, reason), result) in enumerate(zip(cases, results)):
            with self.subTest(arguments=given):
                logs = self.logs / str(i)
                self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
                records = [json.loads(line) for line in (logs / "runs.jsonl").read_text().splitlines()]
                for record in records:
                    self.assertEqual((record["mode"], record["workers"], record["serial_reason"]),
                                     (mode, workers, reason))
                    # The runner adds no worker count of its own beside the one the arguments give.
                    spellings = [a for a in record["cmd"] if a.startswith(("-n", "--numprocesses"))]
                    self.assertEqual(len(spellings), len([a for a in given if a.startswith(("-n", "--numprocesses"))]))
                log = Path(records[-1]["log"]).read_text()
                self.assertIn(f"test-tools: workers {workers} ({mode}", log)
                # What pytest really ran: the failure section names its worker only with workers.
                self.assertEqual("[gw" in log, workers > 0, log)

    @unittest.skipIf(importlib.util.find_spec("xdist") is None, "pytest-xdist is not installed")
    def test_the_workers_are_counted_by_the_runner_not_left_as_a_word(self):
        module = load_script()
        with mock.patch.dict(os.environ, {"PYTEST_XDIST_AUTO_NUM_WORKERS": "5"}):
            plan = module.plugin_plan(["-n", "auto"], {}, 2)
        self.assertEqual((plan["mode"], plan["workers"]), ("parallel", 5))
        self.assertNotIn("-n", plan["flags"])  # the argument carries it
        plan = module.plugin_plan([], {}, "logical")
        self.assertEqual(plan["flags"][-2:], ["-n", str(plan["workers"])])

    @unittest.skipIf(importlib.util.find_spec("xdist") is None, "pytest-xdist is not installed")
    def test_a_worker_count_xdist_will_not_give_is_left_to_xdist_and_recorded(self):
        module = load_script()
        with mock.patch("xdist.plugin.pytest_xdist_auto_num_workers", side_effect=TypeError("changed")):
            plan = module.plugin_plan([], {}, "logical")
        self.assertEqual(plan["flags"][-2:], ["-n", "logical"])
        self.assertEqual((plan["mode"], plan["workers"]), ("parallel", "logical"))
        self.assertIn("TypeError", plan["serial_reason"])
        with mock.patch("xdist.plugin.pytest_xdist_auto_num_workers", return_value=0):
            plan = module.plugin_plan([], {}, "auto")
        self.assertEqual((plan["mode"], plan["workers"], plan["serial_reason"]),
                         ("serial", 0, "xdist counted 0 workers"))

    @unittest.skipIf(importlib.util.find_spec("xdist") is None, "pytest-xdist is not installed")
    def test_a_worker_count_in_the_arguments_that_is_not_a_count_is_recorded_as_such(self):
        module = load_script()
        for given in ("many", "-1", "1.5", "\u00b2"):
            with self.subTest(given=given):
                plan = module.plugin_plan(["-n", given], {}, 2)
                self.assertEqual((plan["mode"], plan["workers"], plan["serial_reason"]),
                                 ("serial", 0, "-n in the arguments is not a count"))
                self.assertNotIn("-n", plan["flags"])  # the argument carries it, and pytest refuses it

    @unittest.skipIf(importlib.util.find_spec("xdist") is None, "pytest-xdist is not installed")
    def test_a_worker_count_left_to_xdist_is_a_warning_on_stderr(self):
        prelude = ("def broken(config):\n"
                   "    raise TypeError('changed')\n"
                   "import xdist.plugin\n"
                   "xdist.plugin.pytest_xdist_auto_num_workers = broken")
        result = self.run_driver(prelude, "-q", "-p", "no:cacheprovider", str(self.suite), NEVR_TEST_WORKERS="logical")
        self.assertEqual(result.stderr.count("test-tools: WARN worker count left to xdist (TypeError)"), 1,
                         result.stderr)
        for record in self.records("start") + self.records():
            self.assertEqual((record["mode"], record["workers"]), ("parallel", "logical"))
            self.assertIn("TypeError", record["serial_reason"])

    def test_a_workers_setting_that_is_not_a_count_refuses_the_run(self):
        for i, value in enumerate(("many", "-1", "1.5", "\u00b2")):
            with self.subTest(value=value):
                logs = self.logs / str(i)
                result = subprocess.run([sys.executable, str(SCRIPT), "-q", "-p", "no:cacheprovider",
                                         str(self.suite)], capture_output=True, text=True, cwd=REPO, timeout=120,
                                        env=self.env(logs, NEVR_TEST_WORKERS=value))
                self.assertEqual(result.returncode, 2, result.stdout + result.stderr)
                self.assertIn(f"test-tools: FAIL $NEVR_TEST_WORKERS={value!r} is not auto, logical or a whole number",
                              result.stderr)
                self.assertFalse((logs / "runs.jsonl").exists())

    def test_an_unwritable_log_directory_refuses_the_run(self):
        blocker = self.root / "a-file"
        blocker.write_text("")
        result = self.run_script(blocker / "logs")
        self.assertEqual(result.returncode, 2)
        self.assertIn("test-tools: FAIL cannot write the run record", result.stderr)
        self.assertNotIn("passed", result.stdout)

    @unittest.skipIf(os.geteuid() == 0, "root writes into a read-only directory")
    def test_a_read_only_log_directory_refuses_the_run(self):
        self.logs.mkdir()
        self.logs.chmod(stat.S_IRUSR | stat.S_IXUSR)
        self.addCleanup(self.logs.chmod, stat.S_IRWXU)
        result = self.run_script(self.logs)
        self.assertEqual(result.returncode, 2)
        self.assertIn("test-tools: FAIL cannot write the run record", result.stderr)
        self.assertEqual(list(self.logs.iterdir()), [])

    @unittest.skipIf(os.geteuid() == 0, "root appends to a read-only file")
    def test_a_start_record_that_cannot_be_appended_refuses_the_run(self):
        self.logs.mkdir()
        index = self.logs / "runs.jsonl"
        index.write_text("")
        index.chmod(stat.S_IRUSR)
        self.addCleanup(index.chmod, stat.S_IRUSR | stat.S_IWUSR)
        result = self.run_script(self.logs)
        self.assertEqual(result.returncode, 2, result.stdout + result.stderr)
        self.assertIn("test-tools: FAIL cannot append the start record", result.stderr)
        self.assertNotIn("passed", result.stdout)
        self.assertEqual(sorted(p.name for p in self.logs.iterdir()), ["runs.jsonl"])

    def start_slow(self, body: str = SLOW_SUITE, *extra_args: str, preexec_fn=None, merge_stderr=False,
                   prelude: str = "", **extra_env: str):
        """Start the wrapper in its own session on a suite that waits; return it once the test runs.

        With a `prelude` the wrapper runs through a driver that applies it first (see `run_driver`)."""
        slow = self.write_suite("slow", body)
        self.marker = self.root / "marker"
        self.go = self.root / "go"
        self.handled = self.root / "handled"
        env = self.env(self.logs, RUN_TOOL_TESTS_MARKER=str(self.marker), RUN_TOOL_TESTS_GO=str(self.go),
                       RUN_TOOL_TESTS_HANDLED=str(self.handled), **extra_env)
        entry = str(SCRIPT)
        if prelude:
            driver = self.root / "driver.py"
            driver.write_text(DRIVER.format(script=str(SCRIPT), prelude=prelude), encoding="utf-8")
            entry = str(driver)
        argv = [sys.executable, entry, "-q", "-p", "no:cacheprovider", *extra_args, str(slow)]
        proc = subprocess.Popen(argv, stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT if merge_stderr else subprocess.PIPE, text=True,
                                cwd=REPO, env=env, start_new_session=True, preexec_fn=preexec_fn)
        self.addCleanup(lambda: proc.poll() is None and os.killpg(proc.pid, signal.SIGKILL))
        deadline = time.monotonic() + 60
        while not self.marker.exists() and time.monotonic() < deadline:
            time.sleep(0.02)
        self.assertTrue(self.marker.exists(), "the slow test never started")
        self.addCleanup(kill_group, int(self.marker.read_text().split()[0]))  # pytest's own session
        return proc

    @unittest.skipIf(os.geteuid() == 0, "root appends to a read-only file")
    def test_an_end_record_that_cannot_be_appended_is_loud_and_never_green(self):
        proc = self.start_slow()
        # The test is running, so the start record is in; the end record finds the index read-only.
        index = self.logs / "runs.jsonl"
        index.chmod(stat.S_IRUSR)
        self.addCleanup(index.chmod, stat.S_IRUSR | stat.S_IWUSR)
        self.go.write_text("")
        stdout, stderr = proc.communicate(timeout=120)
        self.assertIn("1 passed", stdout)
        self.assertEqual(proc.returncode, 2, stdout + stderr)
        self.assertIn("test-tools: FAIL cannot append the end record", stderr)
        self.assertNotIn("test-tools: log ", stdout)

    def wait_until(self, condition, what: str, timeout: float = 60) -> None:
        """Poll `condition` until it holds, up to `timeout` seconds; the test fails naming `what` if it never does."""
        deadline = time.monotonic() + timeout
        while not condition():
            if time.monotonic() > deadline:
                self.fail(f"gave up after {timeout} s waiting for {what}")
            time.sleep(0.02)

    def wait_for_handled(self, count: int) -> None:
        """Wait until the runner has handled `count` signals: its handler (see HANDLED_PRELUDE) writes a line each."""
        def handled() -> bool:
            try:
                return len(self.handled.read_text().splitlines()) >= count
            except FileNotFoundError:
                return False

        self.wait_until(handled, f"the runner to handle signal {count}")

    @staticmethod
    def children_of(pid: int) -> list:
        """The pids of the processes `pid` started and that still run (Linux, /proc/<pid>/task/*/children)."""
        found = []
        for path in Path(f"/proc/{pid}/task").glob("*/children"):
            try:
                found += path.read_text().split()
            except OSError:  # the thread ended between the listing and the read
                pass
        return found

    def log_of_the_run(self) -> str:
        """The live log of the run (its start record names it), as written so far."""
        try:
            return Path(self.records("start")[0]["log"]).read_text(encoding="utf-8", errors="replace")
        except (OSError, FileNotFoundError, IndexError):
            return ""

    def read_stdout_until(self, proc, text: str, timeout: float = 30) -> str:
        """The wrapper's stdout up to the line containing `text`, read while it still runs."""
        seen = []

        def read():
            for line in iter(proc.stdout.readline, ""):
                seen.append(line)
                if text in line:
                    return

        reader = threading.Thread(target=read, daemon=True)
        reader.start()
        reader.join(timeout)
        return "".join(seen)

    def assert_interrupted(self, proc, sent: str, rc: int, signals: list) -> dict:
        started = time.monotonic()
        stdout, stderr = proc.communicate(timeout=90)
        self.assertLess(time.monotonic() - started, 25, "pytest was not stopped")
        self.assertEqual(proc.returncode, rc, stdout + stderr)
        self.assertNotIn("Traceback", stderr)
        record = self.records()[0]
        self.assertTrue(record["interrupted"])
        self.assertEqual(record["signals"], signals)
        self.assertEqual(record["rc"], rc)
        self.assertIsNotNone(record["pytest_rc"])
        self.assertIn(f"interrupted={sent}", Path(record["log"]).read_text())
        return record

    def test_an_interrupt_is_passed_on_and_still_recorded(self):
        proc = self.start_slow()
        # A terminal's CTRL+C goes to the wrapper's process group; pytest must not be in it.
        pytest_group, wrapper_group = self.marker.read_text().split()
        self.assertNotEqual(pytest_group, wrapper_group)
        # The log is on disk, and the header on stdout, while pytest still runs.
        live_log = Path(self.records("start")[0]["log"]).read_text()
        self.assertIn("test-tools: cmd ", live_log)
        self.assertIn("test-tools: cmd ", self.read_stdout_until(proc, "test-tools: cmd "))
        os.killpg(proc.pid, signal.SIGINT)
        record = self.assert_interrupted(proc, "SIGINT", 130, ["SIGINT"])
        # pytest got one SIGINT and wrote its own summary, which the log keeps.
        self.assertIn("KeyboardInterrupt", Path(record["log"]).read_text())

    def test_a_terminate_is_passed_on_as_an_interrupt_and_recorded(self):
        proc = self.start_slow()
        proc.send_signal(signal.SIGTERM)
        record = self.assert_interrupted(proc, "SIGTERM", 128 + signal.SIGTERM, ["SIGTERM"])
        self.assertIn("KeyboardInterrupt", Path(record["log"]).read_text())

    def test_a_hangup_is_passed_on_and_recorded(self):
        proc = self.start_slow()
        os.killpg(proc.pid, signal.SIGHUP)
        record = self.assert_interrupted(proc, "SIGHUP", 128 + signal.SIGHUP, ["SIGHUP"])
        self.assertIn("KeyboardInterrupt", Path(record["log"]).read_text())

    def test_a_second_signal_kills_pytest_and_is_still_recorded(self):
        # Every signal is a new event here (no repeat window): the window is tested by
        # test_a_signal_is_a_repeat_only_within_a_second_of_the_one_before_it.
        proc = self.start_slow(STUBBORN_SUITE, prelude=HANDLED_PRELUDE.format(repeat=0))
        os.killpg(proc.pid, signal.SIGINT)
        self.wait_for_handled(1)
        self.assertIsNone(proc.poll(), "the stubborn test stopped on the first SIGINT")
        os.killpg(proc.pid, signal.SIGINT)
        record = self.assert_interrupted(proc, "SIGINT", 130, ["SIGINT", "SIGINT"])
        self.assertEqual(record["pytest_rc"], -signal.SIGKILL)

    def test_pytest_is_killed_when_it_outlives_the_grace_period(self):
        proc = self.start_slow(STUBBORN_SUITE, NEVR_TEST_INTERRUPT_GRACE_S="2")
        os.killpg(proc.pid, signal.SIGINT)
        record = self.assert_interrupted(proc, "SIGINT", 130, ["SIGINT"])
        self.assertEqual(record["pytest_rc"], -signal.SIGKILL)

    def test_a_closed_stdout_loses_the_echo_not_the_record(self):
        proc = self.start_slow()
        proc.stdout.close()
        self.go.write_text("")
        _, stderr = proc.communicate(timeout=120)
        self.assertEqual(proc.returncode, 0, stderr)
        self.assertNotIn("Traceback", stderr)
        record = self.records()[0]
        self.assertEqual(record["rc"], 0)
        self.assertEqual(record["echo"], "closed")
        self.assertIn("1 passed", Path(record["log"]).read_text())
        self.assertRegex(Path(record["log"]).read_text(), r"\ntest-tools: end \S+ rc=0\n$")

    def test_a_process_left_holding_the_output_is_killed_and_recorded(self):
        stray = self.write_suite("stray", STRAY_SUITE)
        started = time.monotonic()
        result = subprocess.run([sys.executable, str(SCRIPT), "-q", "-s", "-p", "no:cacheprovider", str(stray)],
                                capture_output=True, text=True, cwd=REPO, timeout=120,
                                env=self.env(self.logs, NEVR_TEST_DRAIN_S="1"))
        self.assertLess(time.monotonic() - started, 60)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        record = self.records()[0]
        self.assertTrue(record["stray_kill_sent"])
        self.assertTrue(record["output_complete"])
        self.assertIn("1 passed", record["summary"])

    def test_output_written_shortly_after_pytest_exits_is_kept(self):
        # A child still writing for a moment after pytest exits is waited for, not killed.
        late = self.write_suite("late", "import subprocess\n\ndef test_leaves_a_writer():\n"
                                "    subprocess.Popen(['sh', '-c', 'sleep 1; echo LATE-LINE'])\n")
        result = self.run_script(self.logs, "-q", "-s", "-p", "no:cacheprovider", str(late))
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        record = self.records()[0]
        self.assertFalse(record["stray_kill_sent"])
        self.assertIn("LATE-LINE", Path(record["log"]).read_text())

    def test_a_log_that_cannot_be_written_is_loud_and_never_green(self):
        # A file-size limit makes the log's writes fail (Python ignores SIGXFSZ, so they raise) while
        # the small records and the XML still fit. pytest's output goes to a pipe, which the limit spares.
        loud = self.write_suite("loud", "def test_prints():\n    print('x' * 200_000)\n")
        limit = 64 * 1024
        result = subprocess.run([sys.executable, str(SCRIPT), "-q", "-s", "-p", "no:cacheprovider", str(loud)],
                                capture_output=True, text=True, cwd=REPO, env=self.env(self.logs), timeout=120,
                                preexec_fn=lambda: resource.setrlimit(resource.RLIMIT_FSIZE, (limit, limit)))
        self.assertEqual(result.returncode, 2, result.stdout[-2000:] + result.stderr)
        self.assertIn("test-tools: FAIL cannot write the log", result.stderr)
        record = self.records()[0]
        self.assertEqual(record["pytest_rc"], 0)
        self.assertIsNotNone(record["log_error"])

    def test_a_signal_before_pytest_starts_means_pytest_never_starts(self):
        # The signal lands once the start record is in and before pytest is started.
        prelude = ("real = m.append_record\n"
                   "def append_record(index, record):\n"
                   "    ok = real(index, record)\n"
                   "    if record['event'] == 'start':\n"
                   "        os.kill(os.getpid(), signal.SIGINT)\n"
                   "    return ok\n"
                   "m.append_record = append_record")
        marker = self.root / "marker"
        slow = self.write_suite("slow", SLOW_SUITE)
        result = self.run_driver(prelude, "-q", "-p", "no:cacheprovider", str(slow),
                                 RUN_TOOL_TESTS_MARKER=str(marker), RUN_TOOL_TESTS_GO=str(self.root / "go"))
        self.assertEqual(result.returncode, 130, result.stdout + result.stderr)
        record = self.records()[0]
        self.assertEqual(record["signals"], ["SIGINT"])
        self.assertIsNone(record["pytest_rc"])
        self.assertFalse(marker.exists(), "pytest ran after the signal")
        self.assertIn("interrupted=SIGINT", Path(record["log"]).read_text())

    def run_driver(self, prelude: str, *args: str, preexec_fn=None, **extra_env: str):
        """Run main() with `prelude` applied to the loaded script first."""
        driver = self.root / "driver.py"
        driver.write_text(DRIVER.format(script=str(SCRIPT), prelude=prelude), encoding="utf-8")
        argv = list(args) if args else ["-q", "-p", "no:cacheprovider", str(self.suite)]
        return subprocess.run([sys.executable, str(driver), *argv], capture_output=True, text=True, cwd=REPO,
                              env=self.env(self.logs, **extra_env), timeout=120, preexec_fn=preexec_fn)

    def test_output_stdout_cannot_encode_is_replaced_in_the_echo_and_kept_in_the_log(self):
        # pytest writes UTF-8 bytes; only the script's own stdout is ASCII.
        suite = self.write_suite("accents", "import sys\n\ndef test_prints():\n"
                                 "    sys.stdout.buffer.write('caf\\u00e9 done\\n'.encode())\n"
                                 "    sys.stdout.flush()\n")
        result = subprocess.run([sys.executable, str(SCRIPT), "-q", "-s", "-p", "no:cacheprovider", str(suite)],
                                capture_output=True, cwd=REPO, timeout=120,
                                env=self.env(self.logs, PYTHONIOENCODING="ascii"))
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn(b"caf? done", result.stdout)
        record = self.records()[0]
        self.assertTrue(record["output_complete"])
        self.assertIsNone(record["read_error"])
        self.assertIn("caf\u00e9 done", Path(record["log"]).read_text(encoding="utf-8"))
        self.assertIn("1 passed", record["summary"])

    def test_a_line_that_fails_to_echo_does_not_stop_the_reading(self):
        module = load_script()
        run = module.Run(io.StringIO())
        seen = []

        def emit(text):
            seen.append(text)
            if text == "a\n":
                raise RuntimeError("cannot echo")

        run.emit = emit
        run.proc = types.SimpleNamespace(stdout=iter(["a\n", "b\n", "1 passed in 0.10s\n"]))
        run.pump()
        self.assertEqual(seen, ["a\n", "b\n", "1 passed in 0.10s\n"])
        self.assertEqual(run.read_error, "RuntimeError: cannot echo")
        self.assertEqual(run.summary, "1 passed in 0.10s")

    def test_a_signal_that_lands_while_one_is_being_passed_on_is_passed_on_once(self):
        module = load_script()
        module.REPEAT_S = 0  # every signal here is a new event
        run = module.Run(io.StringIO())
        run.proc = types.SimpleNamespace(pid=0, poll=lambda: None)
        sent = []

        def kill_group(sig):
            sent.append(sig)
            if len(sent) == 1:  # a second signal arrives while the first is being sent
                run.on_signal(signal.SIGTERM, None)

        run.kill_group = kill_group
        run.on_signal(signal.SIGINT, None)
        self.assertEqual(sent, [signal.SIGINT, signal.SIGKILL])
        self.assertEqual(run.signals, ["SIGINT", "SIGTERM"])

    def test_output_that_could_not_be_read_is_loud_and_never_green(self):
        suite = self.write_suite("pass", PASS_SUITE)
        prelude = ("class Boom:\n    def search(self, line):\n        raise RuntimeError('boom')\n"
                   "m.SUMMARY_RE = Boom()")
        result = self.run_driver(prelude, "-q", "-p", "no:cacheprovider", str(suite))
        self.assertEqual(result.returncode, 2, result.stdout + result.stderr)
        self.assertIn("test-tools: FAIL pytest's output could not be read to its end: RuntimeError: boom",
                      result.stderr)
        record = self.records()[0]
        self.assertEqual(record["pytest_rc"], 0)
        self.assertFalse(record["output_complete"])
        self.assertEqual(record["read_error"], "RuntimeError: boom")
        log = Path(record["log"]).read_text()
        self.assertIn("1 passed", log)
        self.assertIn("output=incomplete", log)

    def test_a_signal_after_pytest_exits_still_leaves_the_end_record(self):
        prelude = ("real = m.failing_ids\n"
                   "def failing_ids(path):\n"
                   "    os.kill(os.getpid(), signal.SIGTERM)\n"
                   "    return real(path)\n"
                   "m.failing_ids = failing_ids")
        result = self.run_driver(prelude)
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        record = self.records()[0]
        self.assertEqual(record["rc"], 1)
        self.assertFalse(record["interrupted"])
        self.assertEqual(record["signals"], ["SIGTERM"])
        self.assertEqual(record["failed"], ["test_sample::test_breaks"])

    def test_a_signal_while_pytest_is_being_started_is_passed_on_once_it_has_started(self):
        prelude = ("class Popen(subprocess.Popen):\n"
                   "    def __init__(self, *a, **k):\n"
                   "        super().__init__(*a, **k)\n"
                   "        if '-m' in a[0] and 'pytest' in a[0]:\n"
                   "            os.kill(os.getpid(), signal.SIGINT)\n"
                   "m.subprocess.Popen = Popen")
        slow = self.write_suite("slow", SLOW_SUITE)
        started = time.monotonic()
        result = self.run_driver(prelude, "-q", "-p", "no:cacheprovider", str(slow),
                                 RUN_TOOL_TESTS_MARKER=str(self.root / "marker"),
                                 RUN_TOOL_TESTS_GO=str(self.root / "go"))
        # Not passed on, pytest would run until the 30 s grace kill.
        self.assertLess(time.monotonic() - started, 15)
        self.assertEqual(result.returncode, 130, result.stdout + result.stderr)
        record = self.records()[0]
        self.assertEqual(record["signals"], ["SIGINT"])
        self.assertIsNotNone(record["pytest_rc"])
        self.assertNotEqual(record["pytest_rc"], -signal.SIGKILL)

    def test_a_closed_stdout_at_launch_loses_the_echo_not_the_record(self):
        result = subprocess.run([sys.executable, str(SCRIPT), "-q", "-p", "no:cacheprovider", str(self.suite)],
                                stderr=subprocess.PIPE, text=True, cwd=REPO, env=self.env(self.logs),
                                timeout=120, preexec_fn=lambda: os.close(1))
        self.assertEqual(result.returncode, 1, result.stderr)
        self.assertNotIn("Traceback", result.stderr)
        record = self.records()[0]
        self.assertEqual(record["failed"], ["test_sample::test_breaks"])
        self.assertIn("1 failed, 1 passed", Path(record["log"]).read_text())

    def test_a_reader_that_goes_away_after_the_end_record_does_not_change_the_exit_code(self):
        suite = self.write_suite("pass", PASS_SUITE)
        prelude = ("real = m.append_record\n"
                   "def append_record(index, record):\n"
                   "    ok = real(index, record)\n"
                   "    if record['event'] == 'end':\n"
                   "        r, w = os.pipe()\n"
                   "        os.close(r)\n"
                   "        os.dup2(w, 1)\n"
                   "        os.close(w)\n"
                   "    return ok\n"
                   "m.append_record = append_record")
        result = self.run_driver(prelude, "-q", "-p", "no:cacheprovider", str(suite))
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertNotIn("Traceback", result.stderr)
        self.assertEqual(self.records()[0]["rc"], 0)

    def test_an_inherited_ignored_hangup_stays_ignored(self):
        # As under nohup: SIGHUP is ignored before the script starts.
        proc = self.start_slow(preexec_fn=lambda: signal.signal(signal.SIGHUP, signal.SIG_IGN))
        # The handlers are in before pytest starts, and the test is running: the kernel's own account says
        # whether SIGHUP is ignored, so the signal below is discarded when it is sent (no wait for a late death).
        status = dict(line.split(":\t", 1) for line in Path(f"/proc/{proc.pid}/status").read_text().splitlines()
                      if line.startswith(("SigIgn", "SigCgt")))
        hangup = 1 << (signal.SIGHUP - 1)
        self.assertTrue(int(status["SigIgn"], 16) & hangup, "the script does not ignore the SIGHUP it inherited")
        self.assertFalse(int(status["SigCgt"], 16) & hangup, "the script took over the ignored SIGHUP")
        proc.send_signal(signal.SIGHUP)
        self.assertIsNone(proc.poll())
        self.go.write_text("")
        stdout, stderr = proc.communicate(timeout=90)
        self.assertEqual(proc.returncode, 0, stdout + stderr)
        record = self.records()[0]
        self.assertEqual(record["signals"], [])
        self.assertFalse(record["interrupted"])

    def test_the_exit_code_names_the_first_of_two_different_signals(self):
        proc = self.start_slow(STUBBORN_SUITE, prelude=HANDLED_PRELUDE.format(repeat=0))
        proc.send_signal(signal.SIGHUP)
        self.wait_for_handled(1)
        self.assertIsNone(proc.poll(), "the stubborn test stopped on the first SIGINT")
        proc.send_signal(signal.SIGTERM)
        record = self.assert_interrupted(proc, "SIGHUP", 128 + signal.SIGHUP, ["SIGHUP", "SIGTERM"])
        self.assertEqual(record["pytest_rc"], -signal.SIGKILL)

    def test_the_same_signal_twice_at_once_is_one_interrupt(self):
        # `just` passes on a SIGTERM its process group also got: the script sees it twice.
        # An hour-long repeat window: the second signal is a repeat however long the first took to be handled.
        proc = self.start_slow(STUBBORN_SUITE, prelude=HANDLED_PRELUDE.format(repeat=3600),
                               NEVR_TEST_INTERRUPT_GRACE_S="3")
        sent = time.monotonic()
        proc.send_signal(signal.SIGTERM)
        self.wait_for_handled(1)  # two pending SIGTERMs would merge into one before delivery
        proc.send_signal(signal.SIGTERM)
        record = self.assert_interrupted(proc, "SIGTERM", 128 + signal.SIGTERM, ["SIGTERM", "SIGTERM"])
        # Not escalated: the stubborn test outlived the second signal and was killed at the grace period.
        self.assertGreater(time.monotonic() - sent, 2.5)
        self.assertEqual(record["pytest_rc"], -signal.SIGKILL)

    def test_a_process_out_of_reach_of_the_kill_is_recorded_as_incomplete_output(self):
        stray = self.write_suite("setsid", SETSID_STRAY_SUITE)
        marker = self.root / "marker"
        result = subprocess.run([sys.executable, str(SCRIPT), "-q", "-s", "-p", "no:cacheprovider", str(stray)],
                                stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True, cwd=REPO,
                                timeout=120,
                                env=self.env(self.logs, NEVR_TEST_DRAIN_S="1", RUN_TOOL_TESTS_MARKER=str(marker)))
        self.addCleanup(kill_group, int(marker.read_text()))
        self.assertEqual(result.returncode, 0, result.stderr)
        record = self.records()[0]
        self.assertTrue(record["stray_kill_sent"])
        self.assertFalse(record["output_complete"])
        self.assertIn("output=incomplete", Path(record["log"]).read_text())

    @unittest.skipUnless(sys.platform.startswith("linux"), "the parent-death signal is Linux's")
    def test_pytest_dies_with_the_script(self):
        proc = self.start_slow()
        pytest_pid = int(self.marker.read_text().split()[0])  # pytest leads its own session
        os.kill(proc.pid, signal.SIGKILL)
        proc.wait(timeout=30)

        def alive() -> bool:
            try:
                state = Path(f"/proc/{pytest_pid}/stat").read_text().rsplit(") ", 1)[1][:1]
            except (FileNotFoundError, ProcessLookupError):
                return False
            return state != "Z"

        deadline = time.monotonic() + 10
        while alive() and time.monotonic() < deadline:
            time.sleep(0.05)
        self.assertFalse(alive(), "pytest outlived the script")

    def test_a_collection_error_is_named_by_its_file(self):
        suite = self.write_suite("broken", "def test_x(:\n    pass\n")
        result = self.run_script(self.logs, "-q", "-p", "no:cacheprovider", str(suite))
        self.assertEqual(result.returncode, 2, result.stdout + result.stderr)
        failed = self.records()[0]["failed"]
        self.assertEqual(len(failed), 1)
        self.assertFalse(failed[0].startswith("::"), failed)
        self.assertIn("test_sample", failed[0])

    def test_a_cut_short_line_in_the_index_keeps_the_next_record_whole(self):
        self.logs.mkdir()
        index = self.logs / "runs.jsonl"
        index.write_text('{"event": "end", "cut sho')
        self.run_script(self.logs)
        lines = index.read_text().splitlines()
        self.assertEqual(lines[0], '{"event": "end", "cut sho')
        self.assertEqual([json.loads(l)["event"] for l in lines[1:]], ["start", "end"])

    @unittest.skipIf(importlib.util.find_spec("pytest_randomly") is None, "pytest-randomly is not installed")
    def test_no_seed_when_plugins_do_not_load_automatically(self):
        module = load_script()
        off = {"PYTEST_DISABLE_PLUGIN_AUTOLOAD": "1"}
        self.assertEqual(module.randomly_seed([], off), ([], None))
        extra, seed = module.randomly_seed(["-p", "randomly"], off)
        self.assertIsInstance(seed, int)
        self.assertEqual(extra, [f"--randomly-seed={seed}"])

    def test_unbalanced_pytest_addopts_does_not_crash_the_script(self):
        module = load_script()
        extra, seed = module.randomly_seed([], {"PYTEST_ADDOPTS": "-k 'unclosed"})
        self.assertEqual(len(extra), 0 if seed is None else 1)

    def test_the_waits_are_read_from_the_environment(self):
        with mock.patch.dict(os.environ, {"NEVR_TEST_DRAIN_S": "1.5", "NEVR_TEST_INTERRUPT_GRACE_S": "2.5"}):
            module = load_script()
        self.assertEqual((module.DRAIN_S, module.INTERRUPT_GRACE_S), (1.5, 2.5))

    def test_a_wait_that_is_not_a_positive_number_of_seconds_refuses_the_run(self):
        cases = (("NEVR_TEST_DRAIN_S", "inf"), ("NEVR_TEST_DRAIN_S", "0"),
                 ("NEVR_TEST_INTERRUPT_GRACE_S", "30s"), ("NEVR_TEST_INTERRUPT_GRACE_S", "nan"))
        for i, (name, value) in enumerate(cases):
            with self.subTest(name=name, value=value):
                logs = self.logs / str(i)  # one directory each: a run one case lets through spoils no other
                result = subprocess.run([sys.executable, str(SCRIPT), "-q", "-p", "no:cacheprovider",
                                         str(self.suite)], capture_output=True, text=True, cwd=REPO,
                                        timeout=120, env=self.env(logs, **{name: value}))
                self.assertEqual(result.returncode, 2, result.stdout + result.stderr)
                self.assertIn(f"test-tools: FAIL ${name}={value!r} is not a positive number of seconds",
                              result.stderr)
                self.assertNotIn("Traceback", result.stderr)
                self.assertFalse((logs / "runs.jsonl").exists())

    def test_a_stdout_nobody_reads_holds_up_the_echo_not_the_run(self):
        # More output than a pipe holds, a stdout never read, and an interrupt: the run still ends,
        # with its end record.
        loud = SLOW_SUITE.replace("    marker = ", "    for _ in range(2000):\n"
                                  "        print('y' * 99, flush=True)\n    marker = ")
        proc = self.start_slow(loud, "-s", NEVR_TEST_INTERRUPT_GRACE_S="2", NEVR_TEST_DRAIN_S="1")
        # The test has printed everything (its marker is written after the loop): wait until the runner has
        # read it all into the log, with nobody reading the runner's stdout.
        self.wait_until(lambda: self.log_of_the_run().count("y" * 99) >= 2000, "the runner to read the output")
        os.killpg(proc.pid, signal.SIGINT)
        try:
            proc.wait(timeout=60)
        except subprocess.TimeoutExpired:
            self.fail("the runner hung on a stdout nobody reads")
        self.assertEqual(proc.returncode, 130)
        record = self.records()[0]
        self.assertEqual(record["echo"], "stalled")
        self.assertIn("y" * 99, Path(record["log"]).read_text())
        self.assertIn(f"test-tools: the echo to stdout is stalled; the whole output is in {record['log']}",
                      proc.stderr.read())

    def test_a_log_whose_short_lines_cannot_be_written_still_gets_its_end_record(self):
        # Short lines leave unwritten bytes in the log's buffer, so closing it fails too.
        chatty = self.write_suite("chatty", "def test_prints():\n    for i in range(2000):\n"
                                  "        print(f'line {i}', flush=True)\n")
        limit = 10 * 1024
        result = subprocess.run([sys.executable, str(SCRIPT), "-q", "-s", "-p", "no:cacheprovider", str(chatty)],
                                capture_output=True, text=True, cwd=REPO, env=self.env(self.logs), timeout=120,
                                preexec_fn=lambda: resource.setrlimit(resource.RLIMIT_FSIZE, (limit, limit)))
        self.assertEqual(result.returncode, 2, result.stdout[-2000:] + result.stderr)
        self.assertNotIn("Traceback", result.stderr)
        record = self.records()[0]
        self.assertEqual(record["pytest_rc"], 0)
        self.assertIsNotNone(record["log_error"])

    def test_an_echo_that_falls_too_far_behind_is_dropped_not_waited_for(self):
        module = load_script()
        module.ECHO_BACKLOG = 3
        read_end, write_end = os.pipe()
        stream = open(write_end, "w")
        self.addCleanup(stream.close)
        self.addCleanup(os.close, read_end)
        echo = module.Echo(stream)

        def put_all():
            for _ in range(20):  # the writer blocks on the full pipe; the backlog then fills
                echo.put("x" * 70_000 + "\n")

        # On a thread of its own, so a put that blocks fails this test instead of hanging the suite
        # (closing the read end, a cleanup above, then frees it).
        putter = threading.Thread(target=put_all, daemon=True)
        putter.start()
        putter.join(10)
        self.assertFalse(putter.is_alive(), "put blocked on a stdout nobody reads")
        self.assertEqual(echo.state, "stalled")

    def test_a_line_read_after_the_log_is_closed_is_not_a_log_error(self):
        module = load_script()
        run = module.Run(io.StringIO())
        run.close_log()
        run.emit("a line from a process pytest left behind\n")
        self.assertIsNone(run.log_error)

    @unittest.skipIf(importlib.util.find_spec("pytest_randomly") is None, "pytest-randomly is not installed")
    def test_a_given_seed_of_other_digits_is_recorded_as_given(self):
        module = load_script()
        self.assertEqual(module.randomly_seed(["--randomly-seed=\u00b2"], {}), ([], "\u00b2"))

    def test_outside_a_repository_the_tree_is_unknown(self):
        elsewhere = self.root / "not-a-repo"
        elsewhere.mkdir()
        result = subprocess.run([sys.executable, str(SCRIPT), "-q", "-p", "no:cacheprovider", str(self.suite)],
                                capture_output=True, text=True, cwd=elsewhere, timeout=120,
                                env=self.env(self.logs, GIT_CEILING_DIRECTORIES=str(self.root)))
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        record = self.records()[0]
        self.assertEqual((record["head"], record["tree"]), ("unknown", "unknown"))

    def test_no_log_directory_and_no_work_root_is_refused_in_one_line(self):
        elsewhere = self.root / "not-a-repo"
        elsewhere.mkdir()
        result = subprocess.run([sys.executable, str(SCRIPT), "-q", "-p", "no:cacheprovider", str(self.suite)],
                                capture_output=True, text=True, cwd=elsewhere, timeout=120,
                                env=self.env(self.logs, NEVR_TEST_LOG_DIR=None, NEVR_RUNTIME_WORK_ROOT=None,
                                             NEVR_WORK_ROOT=None, HOME=None, XDG_CACHE_HOME=None,
                                             GIT_CEILING_DIRECTORIES=str(self.root)))
        self.assertEqual(result.returncode, 2, result.stdout + result.stderr)
        self.assertNotIn("Traceback (most recent call last):", result.stderr)
        self.assertIn("test-tools: FAIL no log directory: NEVR_RUNTIME_WORK_ROOT is not set", result.stderr)
        self.assertIn("or set $NEVR_TEST_LOG_DIR", result.stderr)
        self.assertFalse(self.logs.exists())

    def test_the_record_says_whether_the_tree_was_clean(self):
        repo = self.root / "repo"
        repo.mkdir()
        git = ["git", "-C", str(repo), "-c", "user.name=t", "-c", "user.email=t@t", "-c", "commit.gpgsign=false"]
        subprocess.run([*git, "init", "-q"], check=True)
        (repo / "f").write_text("x")
        subprocess.run([*git, "add", "f"], check=True)
        subprocess.run([*git, "commit", "-q", "-m", "c"], check=True)
        self.run_script(self.logs, "-q", "-p", "no:cacheprovider", str(self.suite), cwd=repo)
        (repo / "untracked").write_text("y")
        self.run_script(self.logs, "-q", "-p", "no:cacheprovider", str(self.suite), cwd=repo)
        self.assertEqual([r["tree"] for r in self.records()], ["clean", "DIRTY"])

    @unittest.skipIf(shutil.which("just") is None, "just is not installed")
    def test_the_recipe_passes_each_argument_through_whole(self):
        spaced = self.root / "dir with spaces"
        shutil.copytree(self.suite, spaced)
        # The recipe's Go half runs `go test` over the whole tools module, which is the slow part of this test and not
        # what it checks. A fake `go` on PATH answers that one command with nothing; every other go command (the
        # recipe's build of its tools) is the real go. The argument is a file in the spaced directory, not the
        # directory: a directory is a whole run, which the recipe hands to the suite-run wrapper (a recorded run).
        shim = self.root / "shim"
        shim.mkdir()
        real_go = shutil.which("go")
        self.assertIsNotNone(real_go, "go is needed to build the recipe's tools")
        go = shim / "go"
        go.write_text("#!/bin/sh\n"
                      "case \" $* \" in *\" test \"*) exit 0 ;; esac\n"
                      f"exec {shlex.quote(real_go)} \"$@\"\n", encoding="utf-8")
        go.chmod(go.stat().st_mode | stat.S_IXUSR | stat.S_IXGRP | stat.S_IXOTH)
        env = self.env(self.logs)
        env["PATH"] = f"{shim}{os.pathsep}{env['PATH']}"
        suite_file = spaced / "test_sample.py"
        result = subprocess.run(["just", "--justfile", str(JUSTFILE), "--working-directory", str(REPO),
                                 "test-tools", "-q", "-p", "no:cacheprovider", str(suite_file)],
                                capture_output=True, text=True, env=env, timeout=120)
        self.assertEqual(result.returncode, 1, result.stdout + result.stderr)
        record = self.records()[0]
        self.assertEqual(record["cmd"][-1], str(suite_file))
        self.assertEqual(record["failed"], ["test_sample::test_breaks"])

    def test_a_stderr_nobody_reads_holds_up_no_failure_line_nor_the_record(self):
        # The log fails while stdout and stderr share one pipe that is never read: the failure line
        # must not block the run, which still ends with its end record.
        loud = SLOW_SUITE.replace("    go = ", "    for _ in range(200):\n"
                                  "        print('z' * 4095, flush=True)\n    go = ")
        limit = 64 * 1024
        proc = self.start_slow(loud, "-s", merge_stderr=True, NEVR_TEST_INTERRUPT_GRACE_S="2",
                               NEVR_TEST_DRAIN_S="1",
                               preexec_fn=lambda: resource.setrlimit(resource.RLIMIT_FSIZE, (limit, limit)))
        # The log fills up to its size limit while the runner's stdout and stderr, one pipe, are never read.
        self.wait_until(lambda: len(self.log_of_the_run().encode()) >= limit - 4096, "the log to reach its limit")
        os.kill(proc.pid, signal.SIGINT)
        try:
            proc.wait(timeout=60)
        except subprocess.TimeoutExpired:
            self.fail("the runner hung on a stderr nobody reads")
        self.assertEqual(proc.returncode, 130)
        record = self.records()[0]
        self.assertIsNotNone(record["log_error"])
        self.assertEqual(record["echo"], "stalled")

    def test_a_signal_after_pytest_exits_while_its_output_drains_does_not_change_the_outcome(self):
        # pytest stays alive for 2 s after its summary has reached the runner (the flush puts it on the pipe, which
        # pytest would otherwise do at exit), so a signal sent at the summary would arrive while it still runs; the
        # test waits for its exit instead of for a time.
        slow_exit = "import sys, time\n\ndef pytest_unconfigure(config):\n    sys.stdout.flush()\n    time.sleep(2)\n"
        stray = self.write_suite("stray", STRAY_SUITE, slow_exit)
        proc = subprocess.Popen([sys.executable, str(SCRIPT), "-q", "-s", "-p", "no:cacheprovider", str(stray)],
                                stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, cwd=REPO,
                                env=self.env(self.logs, NEVR_TEST_DRAIN_S="5"), start_new_session=True)
        self.addCleanup(lambda: proc.poll() is None and os.killpg(proc.pid, signal.SIGKILL))
        for line in proc.stdout:
            if "1 passed" in line:
                break
        self.assertTrue(self.children_of(proc.pid), "pytest had already exited at its summary")
        # pytest has exited when the runner has no child left; its stray child (not the runner's) still holds
        # the output, so the run is draining.
        self.wait_until(lambda: not self.children_of(proc.pid), "pytest to exit")
        os.kill(proc.pid, signal.SIGINT)
        proc.stdout.read()
        proc.wait(timeout=60)
        self.assertEqual(proc.returncode, 0, proc.stderr.read())
        record = self.records()[0]
        self.assertEqual(record["pytest_rc"], 0)
        self.assertFalse(record["interrupted"])
        self.assertEqual(record["signals"], ["SIGINT"])
        self.assertTrue(record["stray_kill_sent"])

    def test_a_stalled_echo_is_not_waited_for_twice(self):
        module = load_script()
        read_end, write_end = os.pipe()
        stream = open(write_end, "w")
        self.addCleanup(stream.close)
        self.addCleanup(os.close, read_end)
        echo = module.Echo(stream)
        echo.put("x" * 200_000 + "\n")  # more than the pipe holds, and nobody reads it
        self.assertEqual(echo.flush(1), "stalled")
        started = time.monotonic()
        self.assertEqual(echo.flush(5), "stalled")
        self.assertLess(time.monotonic() - started, 1)

    def test_flushing_an_echo_waits_once_in_all_not_once_per_step(self):
        # The backlog is full, so the flush's marker waits for a place; the reader frees one at 0.9 s
        # and then stops, so the marker is queued but never reached. One deadline: about 1 s in all.
        module = load_script()
        module.ECHO_BACKLOG = 1
        read_end, write_end = os.pipe()
        stream = open(write_end, "w")
        self.addCleanup(stream.close)
        self.addCleanup(os.close, read_end)
        echo = module.Echo(stream)
        echo.put("a" * 100_000 + "\n")  # taken by the writer, which blocks on the full pipe
        deadline = time.monotonic() + 5
        while echo.lines.qsize() and time.monotonic() < deadline:
            time.sleep(0.01)
        echo.put("b" * 100_000 + "\n")  # fills the backlog

        def read_once():
            time.sleep(0.9)
            os.read(read_end, 65536)  # the writer finishes "a", takes "b" and blocks again

        reader = threading.Thread(target=read_once, daemon=True)
        reader.start()
        self.addCleanup(reader.join)
        started = time.monotonic()
        self.assertEqual(echo.flush(1), "stalled")
        self.assertLess(time.monotonic() - started, 1.45)  # two waits: about 1.9 s

    def test_a_non_blocking_stdout_that_is_slow_to_drain_still_gets_the_whole_echo(self):
        module = load_script()
        read_end, write_end = os.pipe()
        os.set_blocking(write_end, False)
        stream = open(write_end, "w")
        self.addCleanup(stream.close)
        self.addCleanup(os.close, read_end)
        echo = module.Echo(stream)
        line = "x" * 300_000 + "\n"
        echo.put(line)
        got = []
        deadline = time.monotonic() + 30

        def read_late():
            # Bounded, and done before the cleanups close the pipe: a read left blocked on a closed
            # descriptor would take the output of whatever reuses its number.
            time.sleep(0.5)
            while sum(map(len, got)) < len(line) and time.monotonic() < deadline:
                if select.select([read_end], [], [], 0.2)[0]:
                    got.append(os.read(read_end, 65536))

        reader = threading.Thread(target=read_late, daemon=True)
        reader.start()
        self.addCleanup(reader.join)
        self.assertEqual(echo.flush(30), "complete")
        reader.join(30)
        self.assertEqual(sum(map(len, got)), len(line))

    def test_pytest_that_cannot_be_started_is_loud_and_still_recorded(self):
        prelude = ("real = subprocess.Popen\n"
                   "def Popen(*a, **k):\n"
                   "    if '-m' in a[0] and 'pytest' in a[0]:\n"
                   "        raise BlockingIOError(11, 'Resource temporarily unavailable')\n"
                   "    return real(*a, **k)\n"
                   "m.subprocess.Popen = Popen")
        result = self.run_driver(prelude)
        self.assertEqual(result.returncode, 2, result.stdout + result.stderr)
        self.assertIn("test-tools: FAIL pytest could not be started", result.stderr)
        self.assertNotIn("Traceback", result.stderr)
        record = self.records()[0]
        self.assertIsNone(record["pytest_rc"])
        self.assertEqual(record["rc"], 2)
        self.assertIn("BlockingIOError", record["start_error"])

    def test_a_failure_line_still_queued_at_exit_is_written_before_the_run_ends(self):
        # The stderr writer takes a second per write, so the failure line written after the end
        # record is still on its way when main() returns; the run waits for it.
        suite = self.write_suite("pass", PASS_SUITE)
        prelude = ("class Boom:\n    def search(self, line):\n        raise RuntimeError('boom')\n"
                   "m.SUMMARY_RE = Boom()\n"
                   "real_write = m.os.write\n"
                   "def write(fd, data):\n"
                   "    if fd == 2:\n"
                   "        m.time.sleep(1)\n"
                   "    return real_write(fd, data)\n"
                   "m.os.write = write")
        result = self.run_driver(prelude, "-q", "-p", "no:cacheprovider", str(suite), NEVR_TEST_DRAIN_S="10")
        self.assertEqual(result.returncode, 2, result.stdout + result.stderr)
        self.assertIn("test-tools: FAIL pytest's output could not be read to its end", result.stderr)

    def test_a_full_stderr_is_recorded_as_a_stalled_stderr_echo(self):
        # stderr is a pipe filled before the run starts and read only after it ends; the failure
        # line cannot be written, and the record says so.
        prelude = ("real = subprocess.Popen\n"
                   "def Popen(*a, **k):\n"
                   "    if '-m' in a[0] and 'pytest' in a[0]:\n"
                   "        raise BlockingIOError(11, 'Resource temporarily unavailable')\n"
                   "    return real(*a, **k)\n"
                   "m.subprocess.Popen = Popen")
        driver = self.root / "driver.py"
        driver.write_text(DRIVER.format(script=str(SCRIPT), prelude=prelude), encoding="utf-8")
        read_end, write_end = os.pipe()
        self.addCleanup(os.close, read_end)
        os.set_blocking(write_end, False)
        try:
            while True:
                os.write(write_end, b"x" * 4096)
        except BlockingIOError:
            pass
        os.set_blocking(write_end, True)
        try:
            result = subprocess.run([sys.executable, str(driver), "-q", "-p", "no:cacheprovider", str(self.suite)],
                                    stdout=subprocess.PIPE, stderr=write_end, text=True, cwd=REPO,
                                    env=self.env(self.logs, NEVR_TEST_DRAIN_S="1"), timeout=120)
        finally:
            os.close(write_end)
        self.assertEqual(result.returncode, 2, result.stdout)
        record = self.records()[0]
        self.assertEqual(record["stderr_echo"], "stalled")
        self.assertIsNotNone(record["start_error"])

    def test_pytest_killed_by_a_signal_the_runner_did_not_send_exits_128_plus_it(self):
        suite = self.write_suite("killed", "import os, signal\n\ndef test_dies():\n"
                                 "    os.kill(os.getpid(), signal.SIGKILL)\n")
        result = self.run_script(self.logs, "-q", "-p", "no:cacheprovider", str(suite))
        self.assertEqual(result.returncode, 128 + signal.SIGKILL, result.stdout + result.stderr)
        self.assertIn("test-tools: FAIL pytest was killed by SIGKILL", result.stderr)
        record = self.records()[0]
        self.assertEqual(record["rc"], 128 + signal.SIGKILL)
        self.assertEqual(record["pytest_rc"], -signal.SIGKILL)
        self.assertFalse(record["interrupted"])

    def test_a_run_started_in_a_directory_that_is_gone_is_still_recorded(self):
        gone = self.root / "gone"
        gone.mkdir()
        result = subprocess.run([sys.executable, str(SCRIPT), "-q", "-p", "no:cacheprovider", str(self.suite)],
                                capture_output=True, text=True, cwd=gone, env=self.env(self.logs), timeout=120,
                                preexec_fn=lambda: os.rmdir(gone))
        self.assertNotIn("Traceback (most recent call last):\n  File \"" + str(SCRIPT), result.stderr)
        record = self.records()[0]
        self.assertIsNone(record["cwd"])
        self.assertIsNone(record["checkout"])

    def test_a_signal_with_no_name_is_named_by_its_number(self):
        module = load_script()
        self.assertEqual(module.signal_name(9), "SIGKILL")
        self.assertEqual(module.signal_name(35), "signal 35")  # between SIGRTMIN and SIGRTMAX

    def test_a_user_the_system_cannot_name_is_recorded_as_none(self):
        module = load_script()
        with mock.patch.object(module.getpass, "getuser", side_effect=OSError("no user")):
            self.assertIsNone(module.user())

    def test_the_records_name_the_checkout_the_user_and_the_stderr_echo(self):
        self.run_script(self.logs, "-q", "-p", "no:cacheprovider", str(self.suite), cwd=REPO / "tools")
        for record in self.records("start") + self.records():
            self.assertEqual(record["checkout"], str(REPO))
            self.assertEqual(record["cwd"], str(REPO / "tools"))
            self.assertEqual(record["user"], getpass.getuser())
        self.assertEqual(self.records()[0]["stderr_echo"], "complete")

    def test_a_refused_run_whose_log_cannot_be_removed_still_exits_2(self):
        prelude = ("def start(self):\n"
                   "    raise RuntimeError(\"can't start new thread\")\n"
                   "m.threading.Thread.start = start\n"
                   "def unlink(self, missing_ok=False):\n"
                   "    raise PermissionError(13, 'Permission denied')\n"
                   "m.pathlib.Path.unlink = unlink")
        result = self.run_driver(prelude)
        self.assertEqual(result.returncode, 2, result.stdout + result.stderr)
        self.assertIn("test-tools: FAIL cannot remove the refused run's log", result.stderr)
        self.assertIn("test-tools: FAIL cannot start the run", result.stderr)
        self.assertNotIn("Traceback", result.stderr)

    @unittest.skipIf(importlib.util.find_spec("pytest_randomly") is None, "pytest-randomly is not installed")
    def test_randomly_disabled_or_named_in_the_joined_spelling_is_honoured(self):
        module = load_script()
        self.assertEqual(module.randomly_seed(["-pno:randomly"], {}), ([], None))
        extra, seed = module.randomly_seed(["-p", "pytest_randomly"], {"PYTEST_DISABLE_PLUGIN_AUTOLOAD": "1"})
        self.assertIsInstance(seed, int)
        self.assertEqual(extra, [f"--randomly-seed={seed}"])

    def test_a_signal_is_a_repeat_only_within_a_second_of_the_one_before_it(self):
        # At 0, 0.8 and 1.6 s: the second is a repeat of the first; the third is 0.8 s after the
        # second, so a repeat too, though 1.6 s after the first.
        module = load_script()
        times = iter([100.0, 100.8, 101.6])
        module.time = types.SimpleNamespace(monotonic=lambda: next(times))
        with open(os.devnull, "w") as log:
            run = module.Run(log)
            for _ in range(3):
                run.on_signal(signal.SIGINT, None)
        self.assertEqual(run.escalations, 1)

    def test_a_signal_more_than_a_second_after_the_one_before_it_is_a_new_interrupt(self):
        # The window has an upper bound too: at 0 and 1.2 s the second signal escalates, so a second CTRL+C
        # still stops a pytest that ignored the first.
        module = load_script()
        times = iter([100.0, 101.2])
        module.time = types.SimpleNamespace(monotonic=lambda: next(times))
        with open(os.devnull, "w") as log:
            run = module.Run(log)
            for _ in range(2):
                run.on_signal(signal.SIGINT, None)
        self.assertEqual(run.escalations, 2)

    def test_the_grace_period_runs_from_the_first_signal_not_the_last(self):
        # Repeats every 0.6 s never escalate; pytest, which ignores SIGINT, is still killed once
        # the grace period has passed since the first signal. The repeats stop well inside the grace
        # period: a signal that arrives after the wrapper has put back the default handlers, as it
        # finishes, kills the wrapper itself (exit -2 instead of 130).
        grace = 3
        proc = self.start_slow(STUBBORN_SUITE, NEVR_TEST_INTERRUPT_GRACE_S=str(grace))
        started = time.monotonic()
        while proc.poll() is None and time.monotonic() - started < grace - 1:
            os.kill(proc.pid, signal.SIGINT)
            time.sleep(0.6)
        proc.communicate(timeout=60)
        elapsed = time.monotonic() - started
        self.assertLess(elapsed, 6, "the grace period restarted with each repeat")
        self.assertGreaterEqual(elapsed, grace, "a repeat escalated before the grace period ended")
        self.assertEqual(proc.returncode, 130)
        self.assertEqual(self.records()[0]["pytest_rc"], -signal.SIGKILL)

    def test_a_run_whose_threads_cannot_start_is_refused_and_leaves_nothing(self):
        prelude = ("def start(self):\n"
                   "    raise RuntimeError(\"can't start new thread\")\n"
                   "m.threading.Thread.start = start")
        result = self.run_driver(prelude)
        self.assertEqual(result.returncode, 2, result.stdout + result.stderr)
        self.assertIn("test-tools: FAIL cannot start the run", result.stderr)
        self.assertNotIn("Traceback", result.stderr)
        self.assertEqual([p.name for p in self.logs.iterdir() if not p.name.startswith(".")], [])

    def env_dump_run(self, **caller: str):
        """Run the script over ENV_SUITE with `caller` added to the caller's environment; (the child's environment, the start record)."""
        suite = self.write_suite("envdump", ENV_SUITE)
        dump = self.root / "env.json"
        env = self.env(self.logs, RUN_TOOL_TESTS_ENVDUMP=str(dump), **caller)
        result = subprocess.run([sys.executable, str(SCRIPT), "-q", "-p", "no:cacheprovider", str(suite)],
                                capture_output=True, text=True, cwd=REPO, env=env, timeout=120)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        return json.loads(dump.read_text()), self.records("start")[0]

    EXPECTED_GIT_ENV = {
        "GIT_CONFIG_GLOBAL": "/dev/null", "GIT_CONFIG_NOSYSTEM": "1", "GIT_CONFIG_COUNT": "5",
        "GIT_CONFIG_KEY_0": "user.name", "GIT_CONFIG_VALUE_0": "nevr-test",
        "GIT_CONFIG_KEY_1": "user.email", "GIT_CONFIG_VALUE_1": "test@example.invalid",
        "GIT_CONFIG_KEY_2": "commit.gpgsign", "GIT_CONFIG_VALUE_2": "false",
        "GIT_CONFIG_KEY_3": "tag.gpgsign", "GIT_CONFIG_VALUE_3": "false",
        "GIT_CONFIG_KEY_4": "init.defaultBranch", "GIT_CONFIG_VALUE_4": "main"}

    def expected_child_git_env(self, root: str) -> dict:
        """EXPECTED_GIT_ENV and, after its five settings, safe.directory scoped to the work root `root`."""
        return {**self.EXPECTED_GIT_ENV, "GIT_CONFIG_COUNT": "6",
                "GIT_CONFIG_KEY_5": "safe.directory", "GIT_CONFIG_VALUE_5": f"{root}/*"}

    def test_the_child_pytest_gets_a_fixed_git_identity_and_no_display_or_gpg_home(self):
        # The caller has a git setup of its own, a display and a gpg home; none of it reaches the child.
        work = str(self.root / "work")
        seen, _ = self.env_dump_run(DISPLAY=":9", WAYLAND_DISPLAY="wayland-9", GNUPGHOME="/nonexistent/gnupg",
                                    GIT_CONFIG_GLOBAL="/nonexistent/gitconfig", GIT_CONFIG_COUNT="1",
                                    GIT_CONFIG_KEY_0="commit.gpgsign", GIT_CONFIG_VALUE_0="true",
                                    NEVR_RUNTIME_WORK_ROOT=work)
        for key, value in self.expected_child_git_env(work).items():
            self.assertEqual(seen.get(key), value, key)
        for key in ("DISPLAY", "WAYLAND_DISPLAY", "GNUPGHOME"):
            self.assertNotIn(key, seen)

    CALLER_GIT_VARIABLES = ("GIT_CONFIG_PARAMETERS", "GIT_AUTHOR_NAME", "GIT_AUTHOR_EMAIL",
                            "GIT_COMMITTER_NAME", "GIT_COMMITTER_EMAIL")

    def test_the_child_pytest_gets_none_of_the_callers_git_config_parameters_or_authorship(self):
        # git sets GIT_CONFIG_PARAMETERS for `git -c` and for aliases, so a run started from one carries it.
        seen, start = self.env_dump_run(
            GIT_CONFIG_PARAMETERS="'core.hooksPath=/x' 'gpg.program=/bin/false' 'user.signingkey=ABC'",
            GIT_AUTHOR_NAME="leak", GIT_AUTHOR_EMAIL="leak@example.invalid",
            GIT_COMMITTER_NAME="leak", GIT_COMMITTER_EMAIL="leak@example.invalid")
        for key in self.CALLER_GIT_VARIABLES:
            self.assertFalse(key in seen, f"{key} reached the child pytest")
        for key in self.CALLER_GIT_VARIABLES:
            self.assertIn(key, start["env_removed"])

    def test_the_end_record_repeats_the_start_records_environment(self):
        self.env_dump_run(DISPLAY=":9", GNUPGHOME="/nonexistent/gnupg", GIT_AUTHOR_NAME="leak")
        start, end = self.records("start")[0], self.records("end")[0]
        self.assertEqual(end["env_set"], start["env_set"])
        self.assertEqual(end["env_removed"], start["env_removed"])
        self.assertIn("GIT_AUTHOR_NAME", end["env_removed"])
        self.assertIn("GNUPGHOME", end["env_removed"])

    def test_the_start_record_names_what_was_set_and_removed(self):
        work = str(self.root / "work")
        _, start = self.env_dump_run(DISPLAY=":9", WAYLAND_DISPLAY="wayland-9", GNUPGHOME="/nonexistent/gnupg",
                                     NEVR_RUNTIME_WORK_ROOT=work)
        self.assertEqual(start["env_set"], self.EXPECTED_GIT_ENV)
        self.assertEqual(start["env_scoped"], {"safe.directory": f"{work}/*"})
        self.assertIn(f"test-tools: env scoped safe.directory={work}/*\n", Path(start["log"]).read_text())
        self.assertEqual(start["env_removed"], ["DISPLAY", "WAYLAND_DISPLAY", "GNUPGHOME"])
        log = Path(start["log"]).read_text()
        self.assertIn("test-tools: env removed DISPLAY WAYLAND_DISPLAY GNUPGHOME\n", log)
        self.assertIn("test-tools: env set GIT_CONFIG_GLOBAL=/dev/null GIT_CONFIG_NOSYSTEM=1 GIT_CONFIG_COUNT=5 ", log)

    def test_a_variable_the_caller_never_had_is_not_recorded_as_removed(self):
        env = {k: v for k, v in os.environ.items() if k not in ("DISPLAY", "WAYLAND_DISPLAY", "GNUPGHOME")}
        suite = self.write_suite("envdump", ENV_SUITE)
        env.update(NEVR_TEST_LOG_DIR=str(self.logs), RUN_TOOL_TESTS_ENVDUMP=str(self.root / "env.json"))
        env.pop("PYTEST_ADDOPTS", None)
        result = subprocess.run([sys.executable, str(SCRIPT), "-q", "-p", "no:cacheprovider", str(suite)],
                                capture_output=True, text=True, cwd=REPO, env=env, timeout=120)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        start = self.records("start")[0]
        self.assertEqual(start["env_removed"], [])
        self.assertIn("test-tools: env removed none\n", Path(start["log"]).read_text())

    def test_a_child_that_commits_and_tags_ignores_the_callers_git_config_signing_hooks_and_identity(self):
        home = self.root / "home"
        hooks = home / "hooks"
        hooks.mkdir(parents=True)
        (hooks / "pre-commit").write_text("#!/bin/sh\nexit 1\n", encoding="utf-8")
        (hooks / "pre-commit").chmod(0o755)
        (home / ".gitconfig").write_text(
            "[commit]\n\tgpgsign = true\n[tag]\n\tgpgsign = true\n[gpg]\n\tprogram = /bin/false\n"
            "[user]\n\tname = Someone Else\n\temail = else@example.invalid\n[init]\n\tdefaultBranch = trunk\n"
            f"[core]\n\thooksPath = {hooks}\n", encoding="utf-8")
        suite = self.write_suite("gitsuite", GIT_SUITE)
        env = self.env(self.logs, HOME=str(home), XDG_CONFIG_HOME=str(home / "xdg"))
        result = subprocess.run([sys.executable, str(SCRIPT), "-q", "-p", "no:cacheprovider", str(suite)],
                                capture_output=True, text=True, cwd=REPO, env=env, timeout=120)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_the_verify_recipes_unittest_line_has_the_runners_environment(self):
        module = load_script()
        line = next(ln for ln in JUSTFILE.read_text().splitlines() if "unittest_ceiling.py discover" in ln)
        words = shlex.split(line)
        unset = [words[i + 1] for i in range(words.index("env") + 1, len(words) - 1) if words[i] == "-u"]
        self.assertEqual(unset, list(module.HERMETIC_UNSET))
        assigned = dict(w.split("=", 1) for w in words if w.startswith("GIT_") and "=" in w)
        self.assertEqual(assigned, module.HERMETIC_SET)
        self.assertEqual(module.HERMETIC_UNSET, ("DISPLAY", "WAYLAND_DISPLAY", "GNUPGHOME", "GIT_CONFIG_PARAMETERS",
                                                 "GIT_AUTHOR_NAME", "GIT_AUTHOR_EMAIL", "GIT_COMMITTER_NAME",
                                                 "GIT_COMMITTER_EMAIL"))
        self.assertLess(line.index("env"), line.index("unittest_ceiling.py"))

    def test_the_hermetic_set_is_the_five_git_settings_and_the_two_isolation_variables(self):
        self.assertEqual(load_script().HERMETIC_SET, self.EXPECTED_GIT_ENV)

    def test_safe_directory_is_scoped_to_the_callers_work_root_and_never_to_everything(self):
        env, _, scoped = load_script().hermetic_environment({"NEVR_RUNTIME_WORK_ROOT": "/elsewhere/work"})
        self.assertEqual({k: v for k, v in env.items() if k.startswith("GIT_")},
                         self.expected_child_git_env("/elsewhere/work"))
        self.assertEqual(scoped, {"safe.directory": "/elsewhere/work/*"})

    def test_no_safe_directory_is_set_when_no_work_root_can_be_named(self):
        # The old variable alone names no work root (tools/work_root.py refuses it), so nothing is scoped.
        # os.environ is cleared of both variables so the refusal must come from the explicit dict, not the shell (R3).
        cleared = {k: v for k, v in os.environ.items() if k not in ("NEVR_WORK_ROOT", "NEVR_RUNTIME_WORK_ROOT")}
        with mock.patch.dict(os.environ, cleared, clear=True):
            env, _, scoped = load_script().hermetic_environment({"NEVR_WORK_ROOT": "/old/name"})
            self.assertEqual({k: v for k, v in env.items() if k.startswith("GIT_")}, self.EXPECTED_GIT_ENV)
            self.assertEqual(scoped, {})

    def test_a_child_reads_a_repository_another_account_owns_under_the_work_root_only(self):
        work, outside = self.root / "work", self.root / "outside"
        for repo in (work / "wt", outside / "wt"):
            repo.mkdir(parents=True)
            subprocess.run(["git", "init", "-q", str(repo)], check=True, capture_output=True)
        suite = self.write_suite("safedir", SAFE_DIRECTORY_SUITE)
        env = self.env(self.logs, NEVR_RUNTIME_WORK_ROOT=str(work), RUN_TOOL_TESTS_INSIDE=str(work / "wt"),
                       RUN_TOOL_TESTS_OUTSIDE=str(outside / "wt"))
        result = subprocess.run([sys.executable, str(SCRIPT), "-q", "-p", "no:cacheprovider", str(suite)],
                                capture_output=True, text=True, cwd=REPO, env=env, timeout=120)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_a_junit_file_that_cannot_be_read_is_recorded_as_unreadable(self):
        module = load_script()
        self.assertEqual(module.failing_ids(self.root), ([], "unreadable"))  # a directory


# These launch `python3 -m pytest` through tools/run_tool_tests.py. The verify suite also runs under unittest on an
# image with no pytest (#820), where they cannot run: they skip with that reason and run wherever pytest exists.
NEEDS_PYTEST = (
    "test_a_process_out_of_reach_of_the_kill_is_recorded_as_incomplete_output",
    "test_an_end_record_that_cannot_be_appended_is_loud_and_never_green",
    "test_a_closed_stdout_at_launch_loses_the_echo_not_the_record",
    "test_a_closed_stdout_loses_the_echo_not_the_record",
    "test_a_collection_error_is_named_by_its_file",
    "test_a_failing_run_keeps_its_output_names_the_failure_and_keeps_pytests_exit_code",
    "test_a_failure_line_still_queued_at_exit_is_written_before_the_run_ends",
    "test_a_hangup_is_passed_on_and_recorded",
    "test_a_log_that_cannot_be_written_is_loud_and_never_green",
    "test_a_log_whose_short_lines_cannot_be_written_still_gets_its_end_record",
    "test_a_process_left_holding_the_output_is_killed_and_recorded",
    "test_a_reader_that_goes_away_after_the_end_record_does_not_change_the_exit_code",
    "test_a_run_with_no_tests_keeps_its_summary",
    "test_a_second_signal_kills_pytest_and_is_still_recorded",
    "test_a_signal_after_pytest_exits_still_leaves_the_end_record",
    "test_a_signal_after_pytest_exits_while_its_output_drains_does_not_change_the_outcome",
    "test_a_stderr_nobody_reads_holds_up_no_failure_line_nor_the_record",
    "test_a_stdout_nobody_reads_holds_up_the_echo_not_the_run",
    "test_a_serial_run_still_has_plugin_autoload_off",
    "test_a_terminate_is_passed_on_as_an_interrupt_and_recorded",
    "test_a_workers_setting_that_is_not_a_count_refuses_the_run",
    "test_an_errored_test_is_named_like_a_failed_one",
    "test_an_inherited_ignored_hangup_stays_ignored",
    "test_an_interrupt_is_passed_on_and_still_recorded",
    "test_an_unparseable_junit_file_is_recorded_not_a_crash",
    "test_an_xfail_run_keeps_its_summary",
    "test_output_stdout_cannot_encode_is_replaced_in_the_echo_and_kept_in_the_log",
    "test_output_that_could_not_be_read_is_loud_and_never_green",
    "test_output_that_is_not_utf8_is_kept_not_a_crash",
    "test_output_written_shortly_after_pytest_exits_is_kept",
    "test_pytest_dies_with_the_script",
    "test_pytest_is_killed_when_it_outlives_the_grace_period",
    "test_pytest_killed_by_a_signal_the_runner_did_not_send_exits_128_plus_it",
    "test_pytests_output_is_echoed_to_stdout",
    "test_a_child_that_commits_and_tags_ignores_the_callers_git_config_signing_hooks_and_identity",
    "test_a_child_reads_a_repository_another_account_owns_under_the_work_root_only",
    "test_a_variable_the_caller_never_had_is_not_recorded_as_removed",
    "test_the_child_pytest_gets_a_fixed_git_identity_and_no_display_or_gpg_home",
    "test_the_exit_code_names_the_first_of_two_different_signals",
    "test_the_start_record_names_what_was_set_and_removed",
    "test_the_grace_period_runs_from_the_first_signal_not_the_last",
    "test_the_recipe_passes_each_argument_through_whole",
    "test_the_same_signal_twice_at_once_is_one_interrupt",
    "test_with_no_arguments_it_runs_tools_tests_quietly",
)
for _name in NEEDS_PYTEST:
    setattr(RunToolTestsRecord, _name, unittest.skipIf(importlib.util.find_spec("pytest") is None,
                                                       "pytest is not installed")(getattr(RunToolTestsRecord, _name)))


class SuiteHygiene(unittest.TestCase):
    """Properties of the test files themselves, read from their text."""

    # socketserver's serve_forever notices a stop request once per poll_interval (0.5 s by default), so
    # every shutdown() of a test server waits out up to that long. A test server polls at 0.05 s or less.
    MAX_POLL_INTERVAL = 0.05
    maxDiff = None

    @staticmethod
    def serve_forever_problems(source, name):
        """One line per serve_forever in the source that is not given a poll_interval of MAX_POLL_INTERVAL or less."""
        tree = ast.parse(source, filename=name)
        problems = []
        accounted = set()

        def interval_of(keywords, what):
            for keyword in keywords:
                if keyword.arg == "poll_interval":
                    value = keyword.value
                    if isinstance(value, ast.Constant) and isinstance(value.value, (int, float)):
                        if value.value <= SuiteHygiene.MAX_POLL_INTERVAL:
                            return None
                        return "%s: poll_interval=%r is over %s" % (what, value.value, SuiteHygiene.MAX_POLL_INTERVAL)
                    return "%s: poll_interval is not a literal number" % what
            return "%s: no poll_interval (the default is 0.5 s)" % what

        for node in ast.walk(tree):
            if not isinstance(node, ast.Call):
                continue
            func = node.func
            if isinstance(func, ast.Attribute) and func.attr == "serve_forever":
                accounted.add(id(func))
                found = interval_of(node.keywords, "serve_forever call")
                if found is not None:
                    problems.append("%s:%d: %s" % (name, node.lineno, found))
                continue
            for keyword in node.keywords:
                value = keyword.value
                if keyword.arg == "target" and isinstance(value, ast.Attribute) and value.attr == "serve_forever":
                    accounted.add(id(value))
                    kwargs = [k.value for k in node.keywords if k.arg == "kwargs"]
                    if len(kwargs) == 1 and isinstance(kwargs[0], ast.Dict):
                        pairs = [ast.keyword(arg=key.value, value=item) for key, item in zip(kwargs[0].keys, kwargs[0].values)
                                 if isinstance(key, ast.Constant) and isinstance(key.value, str)]
                    else:
                        pairs = []
                    found = interval_of(pairs, "Thread target=serve_forever")
                    if found is not None:
                        problems.append("%s:%d: %s" % (name, value.lineno, found))
        for node in ast.walk(tree):
            if isinstance(node, ast.Attribute) and node.attr == "serve_forever" and id(node) not in accounted:
                problems.append("%s:%d: serve_forever used in a way this scan does not read; start it as "
                                "Thread(target=x.serve_forever, kwargs={\"poll_interval\": 0.01}) or x.serve_forever(poll_interval=0.01)"
                                % (name, node.lineno))
        return sorted(problems)

    def test_every_serve_forever_in_the_test_files_sets_a_short_poll_interval(self):
        problems = []
        scanned = 0
        for path in sorted((REPO / "tools" / "tests").glob("*.py")):
            source = path.read_text(encoding="utf-8")
            if "serve_forever" not in source:
                continue
            scanned += 1
            problems += self.serve_forever_problems(source, path.relative_to(REPO).as_posix())
        self.assertGreater(scanned, 0, "no test file mentions serve_forever: the scan reads nothing")
        self.assertEqual([], problems, "a serve_forever with the default poll_interval makes shutdown() wait up to "
                         "0.5 s; pass poll_interval=0.01 at each call")

    def test_the_scan_reads_each_way_a_call_can_be_written(self):
        check = self.serve_forever_problems
        self.assertEqual([], check("import threading\nthreading.Thread(target=s.serve_forever, kwargs={\"poll_interval\": 0.01}).start()\n", "a.py"))
        self.assertEqual([], check("s.serve_forever(poll_interval=0.05)\n", "a.py"))
        self.assertEqual(1, len(check("import threading\nthreading.Thread(target=s.serve_forever).start()\n", "a.py")))
        self.assertEqual(1, len(check("import threading\nthreading.Thread(target=s.serve_forever, kwargs={\"poll_interval\": 0.5}).start()\n", "a.py")))
        self.assertEqual(1, len(check("s.serve_forever()\n", "a.py")))
        self.assertEqual(1, len(check("s.serve_forever(0.5)\n", "a.py")))
        self.assertEqual(1, len(check("run(s.serve_forever)\n", "a.py")))


if __name__ == "__main__":
    unittest.main()
