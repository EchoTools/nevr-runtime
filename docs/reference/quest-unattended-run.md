# Unattended Quest run

One command starts a Quest build with nobody wearing the headset and no controller held, and a second command brings its log
back over adb. The tool is `tools/cmd/quest-run`; the decision record for the autopilot route that builds on it is
`docs/adr/0025-quest-autopilot-route.md` (#1202).

```sh
just quest-run --serial <adb serial> [--args "-mp -gametype echo_combat_private"] [--apk <apk>]   # launch, return at the lobby
just quest-log --serial <adb serial>                                                                # pull the run's log
build/go-tools/quest-run stop --serial <adb serial>                                                 # stop the game, give the sensor back
```

`--serial` is optional when exactly one headset is attached and ready. A headset on USB and on wireless adb shows as two
serials of one device; name one.

## The commands

| Command | What it does | Changes on the headset |
| --- | --- | --- |
| `probe` | Reads the headset's model, build, power, input and window state, the installed package and one screenshot into a run folder. | Nothing. |
| `launch` | Makes the headset act as worn, force-stops the game, clears logcat, starts the game with its command line, and returns when the lobby line appears (the game keeps running), when Horizon OS blocks the launch, or at the timeout. `--apk` installs an APK first (`adb install -r`, which keeps the app's data). | The proximity override, the app's process, the logcat buffer, the installed app (with `--apk`). |
| `pull` | Saves the game's newest run log (`nevr-<timestamp>.jsonl` in the log folder below the media or the data folder) and the final logcat into the run folder `current.json` names. | Nothing. |
| `stop` | Force-stops the game and gives the proximity sensor back. | The app's process, the proximity override. |
| `auth` | Authorises the 4-character device code a headset shows, through the owner's signed-in browser (below). | Nothing on the headset. |

The game's command line is the launch intent's `args` extra (`am start -n <package>/com.oculus.gles3jni.MainActivity -e args
'<line>'`); the game logs it as `CL Args:`. A launch that Horizon OS holds behind a system dialog starts later without the `args`
extra (`docs/audits/2026-11-21-quest-perf-profile.md`, finding 6), so a held launch is never waited on: it is reported as
blocked, its evidence is saved, and the game is stopped.

The proximity override is Meta's scriptable-testing broadcast (`com.oculus.vrpowermanager.prox_close`, undone by
`com.oculus.vrpowermanager.automation_disable`). Nothing else from that guide is used: no property is set, no device is reset.
The tool starts, stops and reads the game of one Android package, `com.readyatdawn.r15`: the runtime's log and data folders name it too.

## What a run leaves

A run is a folder `quest-run/<UTC stamp>-<label>/` under the work root (or under `--out`):

| File | Holds |
| --- | --- |
| `events.jsonl` | One record per adb command and per decision of the tool, with the time. |
| `logcat.txt` | The logcat stream of the launch, from the start of the game. |
| `run-log.jsonl`, `logcat-final.txt` | After `pull`: the game's run log and the logcat at that time. |
| `screen.png`, `dumpsys-window.txt` | After a blocked or timed-out launch, and from `probe`: what the headset was showing. |

`current.json` in the output folder names the run `pull` and `stop` act on. Exit codes: 0 done, 1 failed, 2 usage or no
headset, 3 the launch was blocked, 4 the lobby did not appear before the timeout, 74 the tool's own run log could not be written.
A launch that did not reach the lobby stops the game and gives the sensor back before it returns.

The lobby is the game's own line `NetGame switching state (from <state>, to lobby)` (`--lobby` replaces the pattern). A launch
is blocked by a line `Launch is blocked because: <reason>`, by `RequiresControllersLaunchInterceptor: <package>/...`, or by another
`LaunchInterceptor` line that names the package.

Read the run's own log on the headset, not logcat, for anything after the launch: on a headset whose audio service logs a line
every few milliseconds, a logcat dump taken later no longer holds the game's lines. Only the stream `launch` keeps is complete.

## Measured on a Quest 2

Measured by the seat that wrote the tool, with the tool's own run folders (`events.jsonl`, `logcat.txt`) as the record; those folders are not in the repository, so these figures are that seat's measurements, `not checked` by anyone else, on one Quest 2
(Horizon OS, Android 14) with an installed nEVR build of the store package and nobody wearing it:

- `launch` reached the lobby in each of the three launches that were timed, after 77, 20 and about 17 seconds, and the log line
  `CL Args:` showed the command line given. With `-mp -gametype echo_combat_private` an observe build went on from the lobby to
  `NetGame switching state (from ready for game, to in game)` with no input.
- One launch was held by the system: `Launch is blocked because: a Reprojected OS dialog is currently showing`, and the window
  state named `com.oculus.vrshell/com.oculus.vrshell.systemdialog.launchcheck.UnOfficialAppDialogActivity`. The dialog was gone about
  twenty seconds later and the next launch was not held. Why it appeared once is not established.
- The headset had gone to sleep before a first run; `screen.png` is then empty. Waking it is not part of the tool.

Not established:

- Whether a controller was connected in those runs. Horizon OS refused to start the game with no controller connected in the
  measurement ADR 0025 records, and nothing here shows that the launches above had none. A run that is to prove the no-controller
  case needs the controllers' state recorded first (`probe` writes `dumpsys-input.txt`).
- Whether the "unofficial app" dialog can be avoided. A held launch ends as blocked; no property is set to suppress dialogs.
- A package other than `com.readyatdawn.r15`: the tool has no option for one, and the runtime's log and data folders name that
  package (`src/quest/sentinel/sentinel_log.cpp`), so a build under another name would not find them.

## Device codes through the browser

`quest-run auth --code ABCD [--cdp 127.0.0.1:9222]` opens a tab of its own at `https://echovrce.com/device` in a Chrome-family
browser that is signed in and was started with a remote-debugging port (`PUT /json/new`), waits for the page's four boxes, types
the four characters into them, presses its "Authorize Device" button, reads the page's text and closes its tab
(`GET /json/close/<id>`, also after a failure or a cancel, once the browser has named the tab with a usable id). It drives only that tab, with `Runtime.evaluate` and
`Input.insertText`, and it never asks the browser for its list of tabs, so the other tabs are neither listed nor touched; the page
sends its own request with its own session, so the tool never reads, prints, logs or stores a token. One `device_auth` line is
logged per call: who, the code, the tab's address and id, whether it was closed, the outcome and the latency. The exit code is 0
only for a recorded success text, and none is recorded yet (below), so every real outcome exits 1 today: a failure text prints
as `failed`, anything else as `unknown`.

KNOWN-WRONG #1202: `auth` has been run only against a fake devtools page. It has not been run against a real browser or a real
code, and the page's success text is not recorded, so a real success reads as an unknown outcome and exits 1 until that text is
added. How the headset's code is read from its screen or its log is not established either.

## Thread snapshots

`build/go-tools/thread-sample --pid <pid> --out <file> [--interval 1s]` records one process's threads from `/proc`, read only, on
a host where the process runs: a `thread_new` line once per thread (id, name, creation time), a `thread_cpu` line per thread per
interval (cumulative CPU seconds, the CPU it last ran on, its state) and `thread_gone` lines. It does not record a thread's start
address or first stack frame, which `/proc` does not give without ptrace. The tool reads a process on the machine it runs on;
on a headset the same `/proc/<pid>/task/<tid>` files can be read over adb by hand (a thread's name can change at run time: match
on id and creation order).
