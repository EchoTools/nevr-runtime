#!/usr/bin/env python3
"""Run one social scenario end to end with nobody touching anything.

Design: docs/design/2026-10-01-social-scenario-harness.md. The client is launched exactly as
launch-client.sh launches it (nested display :101, pristine install and restore, production login),
with the mingw-scenario build (BugSplat64.dll and the nevr-runtime.dll beside it), whose runtime carries the
test-only control endpoint (src/runtime/scenario/scenario_control.cpp). Steps come from a YAML file; each one either waits
for a line in the game's console log, talks to the control endpoint, or expects a line after the
previous action. The first failing step stops the run and is named. Exit 0 only if every step passed.

Usage:
  tools/scenario/run_scenario.py tools/scenario/scenarios/invite.yaml [--dll PATH] [--out DIR]
"""
from __future__ import annotations

import argparse
import datetime
import functools
import getpass
import json
import os
import pathlib
import re
import shutil
import signal
import socket
import string
import subprocess
import sys
import time

import yaml

REPO = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO / "tools"))
import work_root  # noqa: E402
import host_stop_cause  # noqa: E402

DEFAULT_DLL = REPO / "build/mingw-scenario/bin/BugSplat64.dll"
SCRATCH_PURPOSE = ("Runs of the social scenario harness (tools/scenario/run_scenario.py and run_all.py): "
                   "one directory per run or suite, with the console log, the game's JSONL log and result.json.")
SCRATCH_REMOVED = "when the PR that cites a run merges, unless the PR keeps it as evidence."
# The exit code of a refusal: the run or suite did not start (run_all.py returns it too).
REFUSED_EXIT = 2


def scratch_root() -> pathlib.Path:
    """The folder the scenario runs write under, in the work root: named when a run needs it, never at import
    (outside a checkout with no $NEVR_RUNTIME_WORK_ROOT the root cannot be named; a run given --out needs none)."""
    return work_root.work_root() / "scenario-runs"


@functools.lru_cache(maxsize=None)
def wineprefix() -> pathlib.Path:
    """The game's Wine prefix. launch-client.sh is the one place that resolves the game root (NEVR_GAME_ROOT, a copy of
    the install; it refuses when that is unset), so ask it and pass its refusal on."""
    out = subprocess.run([str(REPO / "launch-client.sh"), "--print-game-root"],
                         capture_output=True, text=True)
    if out.returncode != 0:
        raise SystemExit(f"cannot resolve the game root: {out.stderr.strip()}")
    return pathlib.Path(out.stdout.strip()) / "echovr/.wineprefix"


def nevr_root_logs() -> pathlib.Path:
    """The prefix's nevr root logs folder (src/core/nevr_root.h): where every process writes its main log."""
    return wineprefix() / "drive_c/users" / getpass.getuser() / "AppData/Local/nevr/echovr/logs"


MARKER = b"[NEVR.SCENARIO]"
ANSI = re.compile(r"\x1b\[[0-9;]*m")
STEP_KINDS = ("wait_log", "expect_log", "state_until", "inject", "fire")
# Lines in the game's own log that mean the run is over: a wait stops on the first one and reports
# it, instead of sitting out its timeout on a game that already failed (2026-10-01 run
# 20261001T142307 waited 240 s on a client that had died at 0.2 s: "no driver could be loaded").
FATAL_PATTERNS = [
    r"no driver could be loaded",
    r"DirectX error: E_OUTOFMEMORY",
    r"Unknown error while loading the game",
    r"\[NEVR\.CRASH\] HandleCrashDump ENTERED",
    r"\[NEVR\.FATAL\]",
    r"NetGame switching state \(from [^)]*, to (login failed|service unavailable|logged out)\)",
    r"Lost connection to the login service",
    # The client was dropped by its lobby host: it leaves the session and no scenario step can
    # continue (2026-10-18, suite 20261018T065159, party_data_receive: "R14NetClient: Destroy Peer
    # 0 [...] (communication timeout)" then "Disconnected from server due to timeout"). Without
    # this the first step's timeout-free wait hung the whole suite for 38 minutes (#674).
    r"NetClientLobby switching state \(from [^)]*, to timed out\)",
    r"Disconnected from server due to timeout",
]
FATAL = re.compile("|".join(FATAL_PATTERNS))
STATE = re.compile(r"NetGame switching state \(from [^)]*, to [^)]*\)")
STATE_LINE = re.compile(
    r"^(?:(?P<ts>\d{4}-\d\d-\d\dT[\d:.]+Z)\s.*?)?NetGame switching state \(from (?P<from>[^,)]*), to (?P<to>[^)]*)\)",
    re.MULTILINE)
NOTABLE = re.compile(r"\b(warn|error)\b.*")


def state_timeline(text: str) -> list[dict]:
    """Every NetGame state change in the console text, in order, with the timestamp of its line
    (None when the line carries none). A slow run is read from these: where the time went."""
    return [{"from": m["from"], "to": m["to"], "ts": m["ts"]} for m in STATE_LINE.finditer(ANSI.sub("", text))]


def read_loadavg(path: pathlib.Path = pathlib.Path("/proc/loadavg")) -> str | None:
    """The 1, 5 and 15 minute load averages as the kernel prints them; None when unreadable."""
    try:
        return " ".join(path.read_text().split()[:3])
    except OSError:
        return None


# The line launch-client.sh prints once the run copy's BugSplat64.dll is verified unchanged (ruling 7bl).
HOST_UNCHANGED_MARK = "BugSplat64.dll unchanged (sha256"


def host_unchanged_in(launcher_text: str) -> bool:
    """True when the launcher's output reports the run copy's BugSplat64.dll unchanged."""
    return HOST_UNCHANGED_MARK in launcher_text


def build_report(name: str, dll: pathlib.Path, passed: bool, host_unchanged: bool, loadavg_start: str | None,
                 console_text: str, results: list[dict]) -> dict:
    """The run's result.json: the verdict, the steps, the load at the start and every state change."""
    return {"scenario": name, "dll": str(dll), "passed": passed, "host_unchanged": host_unchanged,
            "loadavg_start": loadavg_start, "states": state_timeline(console_text), "steps": results}


class StepFailed(Exception):
    pass


def substitute(value, variables: dict):
    """Expands ${name} in strings (recursively); a string that is exactly one variable keeps the
    variable's type, so `id: ${friend_id}` stays an integer."""
    if isinstance(value, str):
        whole = re.fullmatch(r"\$\{(\w+)\}", value)
        if whole and whole.group(1) in variables:
            return variables[whole.group(1)]
        # A name not yet known is left for the run: a fire step can `save` a reply field into it.
        return string.Template(value).safe_substitute(variables)
    if isinstance(value, dict):
        return {k: substitute(v, variables) for k, v in value.items()}
    if isinstance(value, list):
        return [substitute(v, variables) for v in value]
    return value


def load_scenario(path: pathlib.Path) -> dict:
    data = yaml.safe_load(path.read_text())
    if not isinstance(data, dict) or "steps" not in data or "name" not in data:
        raise ValueError(f"{path}: a scenario needs 'name' and 'steps'")
    variables = {k: v for k, v in (data.get("vars") or {}).items()}
    steps = []
    for i, raw in enumerate(data["steps"]):
        kinds = [k for k in STEP_KINDS if k in raw]
        if "name" not in raw or len(kinds) != 1:
            raise ValueError(f"{path}: step {i + 1} needs a name and exactly one of {', '.join(STEP_KINDS)}")
        step = substitute(raw, variables)
        step["kind"] = kinds[0]
        steps.append(step)
    unsupported = [k for k in ("server", "peers", "friends", "met") if k in data]
    if unsupported:
        raise ValueError(f"{path}: {', '.join(unsupported)} not supported: scenarios run against the production login")
    if "join" in data:
        # The invite join's steps are made by the game-harness command (ADR 0052, #2875); this runner has none.
        raise ValueError(f"{path}: join not supported here: run it with the game-harness command, which makes the join")
    return {"name": data["name"], "description": data.get("description", ""), "steps": steps}


class ConsoleLog:
    """The game's console output, read fresh on every poll; positions are character offsets."""

    def __init__(self, path: pathlib.Path, halted=None):
        self.path = path
        # Returns the sentence for a stop the host wrote for this run, or None. A host that stops the game leaves
        # it on a dialog nobody dismisses, so the game stays up and nothing else would end the wait (#1122).
        self.halted = halted

    def text(self) -> str:
        try:
            return ANSI.sub("", self.path.read_text(errors="replace"))
        except FileNotFoundError:
            return ""

    def wait(self, pattern: str, timeout: float | None, start: int = 0, alive=None) -> re.Match | None:
        """The first match of `pattern` after `start`. Raises StepFailed, quoting the log, as soon as
        the game logs a fatal line after `start`, or the game is gone (`alive` returns False); a
        timeout is reported with the game's last state and its last warnings and errors. With no
        timeout it waits as long as the game runs: how long a game takes to load is not a failure."""
        regex = re.compile(pattern)
        deadline = None if timeout is None else time.monotonic() + timeout
        while True:
            text = self.text()
            match = regex.search(text, start)
            if match:
                return match
            fatal = FATAL.search(text, start)
            if fatal:
                line = text[text.rfind("\n", 0, fatal.start()) + 1:text.find("\n", fatal.end())].strip()
                raise StepFailed(f"the game logged a fatal line before /{pattern}/: {line[:220]}")
            stopped = self.halted() if self.halted is not None else None
            if stopped:
                raise StepFailed(f"{stopped}; before /{pattern}/")
            if alive is not None and not alive():
                raise StepFailed(f"the game exited before /{pattern}/; {self.summary(start)}")
            if deadline is not None and time.monotonic() >= deadline:
                return None
            time.sleep(0.5)

    def check(self, start: int, alive) -> None:
        """Raises StepFailed if the game logged a fatal line after `start` or is gone."""
        self.wait(r"(?!)", 0, start, alive)

    def summary(self, start: int = 0) -> str:
        """The game's last NetGame state and last warnings/errors after `start`, for a failure report."""
        text = self.text()
        states = STATE.findall(text)
        notable = [m.group(0).strip()[:160] for m in NOTABLE.finditer(text, start)][-3:]
        return f"last state: {states[-1] if states else 'none logged'}; last warnings/errors: {notable or 'none'}"


# A fire's reply waits for the game's next frame. One frame can last a minute or more while the
# client loads the social lobby (a 98 s level load was measured on 2026-10-18), so the reply wait is
# generous: a false "no tick" aborts a scenario that would have passed (#674).
REPLY_TIMEOUT_SECONDS = 130


class Control:
    def __init__(self, port: int):
        self.sock = socket.create_connection(("127.0.0.1", port), timeout=REPLY_TIMEOUT_SECONDS)
        self.buffer = b""

    def call(self, command: dict) -> dict:
        self.sock.sendall((json.dumps(command) + "\n").encode())
        while b"\n" not in self.buffer:
            chunk = self.sock.recv(65536)
            if not chunk:
                raise StepFailed("control endpoint closed the connection")
            self.buffer += chunk
        line, self.buffer = self.buffer.split(b"\n", 1)
        return json.loads(line)

    def close(self):
        self.sock.close()


def state_value(state: dict, path: str):
    value = state
    for part in str(path).split("."):
        value = value.get(part) if isinstance(value, dict) else None
    return value


def state_matches(state: dict, step: dict) -> tuple[bool, str]:
    spec = step["state_until"]
    if "party_joinable" in spec:
        party = state.get("party", {})
        ok = bool(party.get("joinable")) == bool(spec["party_joinable"])
        return ok, f"party id={party.get('id')} joinable={party.get('joinable')} members={party.get('members')}"
    if "path" in spec:
        value = state
        for part in str(spec["path"]).split("."):
            if isinstance(value, list) and part.isdigit():  # a list index, e.g. recently_met.users.0.name
                value = value[int(part)] if int(part) < len(value) else None
            else:
                value = value.get(part) if isinstance(value, dict) else None
        if ("contains" in spec or "lacks" in spec) and isinstance(value, str):
            want_in, want_out = spec.get("contains"), spec.get("lacks")
            ok = (want_in is None or str(want_in) in value) and (want_out is None or str(want_out) not in value)
            return ok, f"{spec['path']}={value!r} (want text containing {want_in!r}, lacking {want_out!r})"
        if "contains" in spec or "lacks" in spec:
            items = [str(v) for v in value] if isinstance(value, list) else None
            want_in, want_out = spec.get("contains"), spec.get("lacks")
            ok = items is not None and (want_in is None or str(want_in) in items) and (want_out is None or str(want_out) not in items)
            return ok, f"{spec['path']}={value!r} (want contains {want_in!r}, lacks {want_out!r})"
        if "bits_set" in spec or "bits_clear" in spec:
            mask_set, mask_clear = int(spec.get("bits_set", 0)), int(spec.get("bits_clear", 0))
            ok = isinstance(value, int) and (value & mask_set) == mask_set and (value & mask_clear) == 0
            return ok, f"{spec['path']}={value!r} (want bits set {mask_set:#x}, clear {mask_clear:#x})"
        want = spec.get("equals")
        ok = value is not None and (value == want or (isinstance(want, str) and str(value) == want))
        return ok, f"{spec['path']}={value!r} (want {want!r})"
    if "party_members" in spec:
        party = state.get("party", {})
        members = party.get("members", [])
        ok = len(members) == int(spec["party_members"])
        if ok and "party_id" in spec:
            ok = int(party.get("id", 0)) == int(spec["party_id"])
        return ok, f"party id={party.get('id')} members={members}"
    if "party_joining" in spec:
        party = state.get("party", {})
        ok = bool(party.get("joining")) == bool(spec["party_joining"])
        if ok and "party_room" in spec:
            ok = int(party.get("room", 0)) == int(spec["party_room"])
        return ok, f"party id={party.get('id')} room={party.get('room')} joining={party.get('joining')}"
    if "friend" in spec:
        want = spec["friend"]
        target = int(want["id"])
        row = next((f for f in state.get("friends", []) if int(f["id"]) == target), None)
        if row is None:
            return False, f"friend {target} is not in the roster ({len(state.get('friends', []))} friends)"
        ok = all(str(row.get(k)) == str(v) for k, v in want.items() if k != "id")
        return ok, f"friend {target} " + " ".join(f"{k}={row.get(k)!r}" for k in ("online", "text", "party"))
    if "friend_invitable" in spec:
        target = int(spec["friend_invitable"])
        row = next((f for f in state.get("friends", []) if int(f["id"]) == target), None)
        if row is None:
            return False, f"friend {target} is not in the roster ({len(state.get('friends', []))} friends)"
        return row["invitable"] == 1, f"friend {target} online={row['online']} invitable={row['invitable']}"
    if "invite_count" in spec:
        invites = state.get("invites", [])
        want = int(spec["invite_count"])
        sender = spec.get("invite_sender")
        ok = len(invites) == want and (sender is None or (invites and int(invites[0]["sender"]) == int(sender)))
        return ok, f"invites={invites}"
    raise StepFailed(f"state_until has no known check: {sorted(spec)}")


# Tuning value: free GPU memory the client needs to reach the lobby. Observed (2026-10-01): runs started with up
# to ~4 GiB already in use passed; runs started with 5.6-5.9 GiB in use died on "DirectX error: E_OUTOFMEMORY"
# before the lobby, with other processes holding the GPU.
GPU_FREE_NEEDED_MIB = 4096
GPU_POLL_SECONDS = 10


def nested_display() -> str:
    """The nested X display the client runs on: NEVR_NESTED_DISPLAY, default :101 (the convention in AGENTS.md)."""
    return os.environ.get("NEVR_NESTED_DISPLAY", ":101")


def gpu_free_mib() -> tuple[int | None, str]:
    """Free GPU memory in MiB and who holds the rest, from nvidia-smi; (None, why) if it can't say."""
    try:
        free = subprocess.run(["nvidia-smi", "--query-gpu=memory.free", "--format=csv,noheader,nounits"],
                              capture_output=True, text=True, check=True).stdout.split()
        apps = subprocess.run(["nvidia-smi", "--query-compute-apps=pid,used_memory", "--format=csv,noheader"],
                              capture_output=True, text=True, check=True).stdout.strip().replace("\n", "; ")
    except (OSError, subprocess.CalledProcessError) as exc:
        return None, f"nvidia-smi failed: {exc}"
    return int(free[0]), apps or "no compute processes"


def wait_for_gpu_memory(needed: int = GPU_FREE_NEEDED_MIB) -> None:
    """Wait, with no time limit, until the GPU has room for the client; log every change in holders."""
    last = None
    while True:
        free, holders = gpu_free_mib()
        if free is None:
            print(f"scenario: cannot read GPU memory ({holders}); launching anyway", flush=True)
            return
        if free >= needed:
            if last is not None:
                print(f"scenario: GPU has {free} MiB free; launching", flush=True)
            return
        pids = tuple(sorted(part.split(",")[0].strip() for part in holders.split(";")))
        if pids != last:  # log when who holds it changes, not on every byte
            print(f"scenario: waiting for GPU memory: {free} MiB free, need {needed}; held by {holders}", flush=True)
            last = pids
        time.sleep(GPU_POLL_SECONDS)


# The launcher's own candidate pattern (tools/lib/game_install.sh ECHOVR_CMDLINE); the command line decides (#1490).
GAME_CMDLINE = r"(^|[/\\])echovr\.exe( |$)"


def _cmdline_name(arg: str) -> str:
    """The last path element of a command-line word, split on / or \\ (game_install.sh game_pids does the same)."""
    return re.split(r"[/\\]", arg)[-1]


def is_game_process(pid: str) -> bool:
    """argv[0] is echovr.exe, or argv[0] is a Wine loader and argv[1] is echovr.exe. The same rule as game_pids in
    tools/lib/game_install.sh; a process that merely names the file in an argument is not the game."""
    try:
        with open(f"/proc/{pid}/cmdline", "rb") as f:
            argv = [a.decode(errors="replace") for a in f.read().split(b"\0")[:-1]]
    except OSError:
        return False
    if not argv:
        return False
    if _cmdline_name(argv[0]) == "echovr.exe":
        return True
    return len(argv) > 1 and _cmdline_name(argv[0]).startswith("wine") and _cmdline_name(argv[1]) == "echovr.exe"


def game_pids() -> list[str]:
    out = subprocess.run(["pgrep", "-u", str(os.getuid()), "-f", GAME_CMDLINE],
                         capture_output=True, text=True)
    return [pid for pid in out.stdout.split() if is_game_process(pid)]


def wait_for_game_exit(timeout: float = 30.0) -> bool:
    """The client can outlive the Wine server by a moment, and launch-client.sh refuses to start
    beside a live echovr.exe (exit 4). Suite 20261018T061805 lost its invite scenario to exactly
    that: the previous scenario's client was still up when the next launch ran (#674)."""
    deadline = time.monotonic() + timeout
    pids = game_pids()
    while pids and time.monotonic() < deadline:
        time.sleep(0.5)
        pids = game_pids()
    for pid in pids:
        subprocess.run(["kill", "-9", pid], capture_output=True)
    return not pids


def wait_for_wineserver_exit() -> None:
    """Block until the prefix's wineserver has exited (`wineserver -w`). `-k` only signals it; a
    client launched while the old server is still going down started with a broken socket layer
    (2026-10-01, suite 20261001T212821 party_join_errors: proxy bind failed, curl init failed and the
    login connection was refused, 2.8 s after the previous game's last line)."""
    env = dict(os.environ, WINEPREFIX=str(wineprefix()))
    started = time.monotonic()
    subprocess.run(["wineserver", "-w"], env=env, capture_output=True)
    waited = time.monotonic() - started
    if waited >= 1:
        print(f"scenario: waited {waited:.1f} s for the previous wineserver to exit", flush=True)


class Run:
    def __init__(self, scenario: dict, dll: pathlib.Path, out: pathlib.Path, config: pathlib.Path | None = None,
                 creds: str | None = None):
        self.scenario, self.dll, self.out, self.config = scenario, dll, out, config
        # The account whose stored sign-in the client signs in with (launch-client.sh --creds). None is not a run: the
        # launcher refuses a run with no sign-in, and that refusal fails this scenario's launch.
        self.creds = creds
        self.results: list[dict] = []
        self.console: ConsoleLog | None = None
        self.control: Control | None = None
        self.mark = 0  # console offset at the last action; expect_log looks after it
        self.saved: dict = {}  # fire reply fields saved by a step's `save`, for later ${name}
        self.launcher: subprocess.Popen | None = None
        self.xephyr: subprocess.Popen | None = None

    # -- environment -------------------------------------------------------------------------------
    @staticmethod
    def display_ready() -> bool:
        # The socket file appears before the server accepts clients; Wine then fails with "no driver
        # could be loaded" (measured 2026-10-01, run 20261001T142307-invite). Ready = a client connects.
        env = {k: v for k, v in os.environ.items() if k != "WAYLAND_DISPLAY"}
        env["DISPLAY"] = nested_display()
        return subprocess.run(["xdpyinfo"], env=env, capture_output=True).returncode == 0

    def ensure_xephyr(self):
        if not self.display_ready():
            if subprocess.run(["pgrep", "-f", f"Xephyr {nested_display()}"], capture_output=True).returncode != 0:
                self.xephyr = subprocess.Popen(["Xephyr", nested_display(), "-screen", "1920x1080"],
                                               stdout=(self.out / "xephyr.log").open("w"),
                                               stderr=subprocess.STDOUT, start_new_session=True)
            deadline = time.monotonic() + 20
            while not self.display_ready():
                if time.monotonic() > deadline or (self.xephyr is not None and self.xephyr.poll() is not None):
                    raise StepFailed(f"display {nested_display()} never accepted a client; see {self.out / 'xephyr.log'}")
                time.sleep(0.5)

    def host_stopped(self):
        """The host's own words for a stop it made since this launch, or None (tools/host_stop_cause.py)."""
        return host_stop_cause.cause(nevr_root_logs(), self.launched_at)

    def launch(self):
        launcher_out = self.out / "launch-client.out"
        self.launched_at = time.time()
        # -mp is the game's own multiplayer flag: with -windowed alone a client reaches the menu
        # and waits for a hand on Play, so no scenario waiting for "in game" can ever pass (#674).
        # --require-in-game arms launch-client.sh's own gate so the launcher also fails (in its log
        # and exit code) if the client never entered multiplayer, not only if it never logged in.
        command = [str(REPO / "launch-client.sh"), "--dll", str(self.dll), "--game-arg", "-mp",
                   "--require-in-game"]
        if self.config is not None:
            command += ["--config", str(self.config)]
        if self.creds is not None:
            command += ["--creds", self.creds]
        self.launcher = subprocess.Popen(
            command, cwd=REPO,
            stdout=launcher_out.open("w"), stderr=subprocess.STDOUT, start_new_session=True)
        deadline = time.monotonic() + 30
        while time.monotonic() < deadline:
            m = re.search(r"=== Console log: (\S+) ===", launcher_out.read_text())
            if m:
                self.console = ConsoleLog(pathlib.Path(m.group(1)), halted=self.host_stopped)
                return
            if self.launcher.poll() is not None:
                raise StepFailed(f"launch-client.sh exited early (rc={self.launcher.returncode}); see {launcher_out}")
            time.sleep(0.3)
        raise StepFailed("launch-client.sh never printed its console log path")

    def teardown(self):
        if self.control:
            self.control.close()
        env = dict(os.environ, WINEPREFIX=str(wineprefix()))
        subprocess.run(["wineserver", "-k"], env=env, capture_output=True)
        wait_for_wineserver_exit()
        if not wait_for_game_exit():
            print("scenario: killed a client that outlived its Wine server", flush=True)
        if self.launcher:
            try:
                self.launcher.wait(timeout=90)
            except subprocess.TimeoutExpired:
                os.killpg(self.launcher.pid, signal.SIGTERM)
                self.launcher.wait(timeout=30)
        if self.xephyr:
            self.xephyr.terminate()
            self.xephyr.wait(timeout=15)

    def alive(self) -> bool:
        """The game is still running: launch-client.sh returns only after echovr.exe exits."""
        return self.launcher is not None and self.launcher.poll() is None

    # -- steps -------------------------------------------------------------------------------------
    def connect(self):
        if self.control:
            return
        m = re.search(r"\[NEVR\.SCENARIO\] control listening on 127\.0\.0\.1:(\d+)", self.console.text())
        if not m:
            raise StepFailed("the control endpoint never logged its port (is this the mingw-scenario DLL?)")
        self.control = Control(int(m.group(1)))

    def do(self, step: dict) -> str:
        step = substitute(step, self.saved)
        kind = step["kind"]
        if kind == "wait_log":
            spec = step["wait_log"]
            timeout = spec.get("timeout")
            m = self.console.wait(spec["pattern"], None if timeout is None else float(timeout), alive=self.alive)
            if not m:
                raise StepFailed(f"no line matching /{spec['pattern']}/ within {timeout} s; {self.console.summary()}")
            return m.group(0)[:160]
        if kind == "expect_log":
            spec = step["expect_log"]
            m = self.console.wait(spec["pattern"], float(spec.get("timeout", 10)), self.mark, alive=self.alive)
            if not m:
                found = []
                text = self.console.text()[self.mark:]
                for pattern in step.get("diagnose", []):
                    found += [line.strip()[:200] for line in text.splitlines() if re.search(pattern, line)]
                why = f"no line matching /{spec['pattern']}/ within {spec.get('timeout', 10)} s after the last action"
                if found:
                    why += "; instead: " + " | ".join(found[:4])
                why += "; " + self.console.summary(self.mark)
                raise StepFailed(why)
            return m.group(0)[:160]
        self.connect()
        if kind == "state_until":
            deadline = time.monotonic() + float(step["state_until"].get("timeout", 15))
            detail = ""
            while time.monotonic() < deadline:
                self.console.check(self.mark, self.alive)
                state = self.control.call({"op": "state"})
                if not state.get("ok"):
                    raise StepFailed(f"state failed: {state.get('error')}")
                ok, detail = state_matches(state, step)
                if ok:
                    for name, path in (step["state_until"].get("save") or {}).items():
                        self.saved[name] = state_value(state, path)
                    return detail
                time.sleep(1)
            raise StepFailed(f"condition not met: {detail}; {self.console.summary(self.mark)}")
        command = {"op": kind, **step[kind]}
        self.mark = len(self.console.text())
        reply = self.control.call(command)
        if not reply.get("ok"):
            raise StepFailed(f"{kind} failed: {reply.get('error')}")
        for name, field in (step.get("save") or {}).items():  # reply fields later steps can use as ${name}
            if field not in reply:
                raise StepFailed(f"{kind} reply has no {field!r} to save as {name}: {json.dumps(reply)[:160]}")
            self.saved[name] = reply[field]
        return json.dumps(reply)[:160]

    def execute(self) -> bool:
        started = time.monotonic()
        try:
            self.ensure_xephyr()
            wait_for_gpu_memory()
            wait_for_wineserver_exit()
            self.launch()
        except StepFailed as exc:
            self.results.append({"step": "launch the client", "result": "FAIL", "seconds": 0, "detail": str(exc)})
            return False
        failed = False
        for step in self.scenario["steps"]:
            if failed:
                self.results.append({"step": step["name"], "result": "SKIP", "seconds": 0, "detail": ""})
                continue
            t0 = time.monotonic()
            try:
                detail = self.do(step)
                result = "PASS"
            except (StepFailed, OSError, json.JSONDecodeError) as exc:
                detail, result, failed = str(exc), "FAIL", True
            self.results.append({"step": step["name"], "result": result,
                                 "seconds": round(time.monotonic() - t0, 1), "detail": detail})
        self.results.append({"step": "(total)", "result": "FAIL" if failed else "PASS",
                             "seconds": round(time.monotonic() - started, 1), "detail": ""})
        return not failed


def table(results: list[dict]) -> str:
    rows = ["| # | step | result | s | detail |", "|---|---|---|---|---|"]
    for i, r in enumerate(results, 1):
        detail = r["detail"].replace("|", "\\|")
        rows.append(f"| {i} | {r['step']} | {r['result']} | {r['seconds']} | {detail} |")
    return "\n".join(rows)


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("scenario", type=pathlib.Path)
    parser.add_argument("--dll", type=pathlib.Path, default=DEFAULT_DLL)
    parser.add_argument("--out", type=pathlib.Path)
    parser.add_argument("--config", type=pathlib.Path,
                        help="a config.json whose directory holds the run's config.yaml (launch-client.sh --config), "
                             "e.g. to run the suite with network.session_router: all (#708)")
    parser.add_argument("--creds", metavar="ACCOUNT",
                        help="the account whose stored sign-in the client signs in with (launch-client.sh --creds); "
                             "a run without one is refused by the launcher")
    args = parser.parse_args(argv)

    scenario = load_scenario(args.scenario)
    # The control endpoint is compiled into the runtime, which the launcher deploys beside the host.
    runtime = args.dll.with_name("nevr-runtime.dll")
    if not args.dll.is_file() or not runtime.is_file() or MARKER not in runtime.read_bytes():
        print(f"ERROR: {args.dll} is not a scenario build (missing, or its {runtime.name} is missing or has no {MARKER.decode()}); "
              "run `just preset=mingw-scenario build`", file=sys.stderr)
        return REFUSED_EXIT
    stamp = datetime.datetime.now().strftime("%Y%m%dT%H%M%S")
    try:
        out = args.out or scratch_root() / f"{stamp}-{scenario['name']}"
        work_root.ensure_dir(out, SCRATCH_PURPOSE, SCRATCH_REMOVED)
    except work_root.WorkRootUnknown as exc:
        print(f"ERROR: no run folder: {exc}", file=sys.stderr)
        return REFUSED_EXIT

    loadavg_start = read_loadavg()
    run = Run(scenario, args.dll, out, args.config, creds=args.creds)
    try:
        passed = run.execute()
    finally:
        run.teardown()
    if run.console and run.console.path.exists():
        shutil.copy(run.console.path, out / "console.log")
    console_text = (out / "console.log").read_text(errors="replace") if (out / "console.log").exists() else ""
    launcher_text = (out / "launch-client.out").read_text() if (out / "launch-client.out").exists() else ""
    game_log = re.search(r"=== game log: (\S+) ===", launcher_text)
    if game_log and pathlib.Path(game_log.group(1)).exists():
        shutil.copy(game_log.group(1), out / "game.jsonl")
    host_unchanged = host_unchanged_in(launcher_text)

    report = build_report(scenario["name"], args.dll, passed, host_unchanged, loadavg_start, console_text, run.results)
    (out / "result.json").write_text(json.dumps(report, indent=2))
    md = f"# scenario {scenario['name']}: {'PASS' if passed else 'FAIL'}\n\n{table(run.results)}\n"
    md += f"\nDLL: {args.dll}\nInstall BugSplat64.dll unchanged: {host_unchanged}\n"
    (out / "table.md").write_text(md)
    print(md)
    print(f"run folder: {out}")
    if not host_unchanged:
        print("WARNING: launch-client.sh did not report the install's BugSplat64.dll unchanged; check "
              f"{out / 'launch-client.out'}", file=sys.stderr)
        return 1
    return 0 if passed else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
