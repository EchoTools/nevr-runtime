<!-- moved from ADR 0011, lines 146-165 (Q3): Presenter candidate mechanisms and system-UI findings; design reference for the open problem -->
## What the player sees (the open problem)

The sign-in path (`game_error_text`, `login_prompt_hook.cpp:264`) is not available: it needs the game's net game running, and
the game returns from `Run` before that when its data is missing (findings, section 4; an inference from the code and the log,
not tested). `docs/quest/SIGN-IN.md` itself says it is unconfirmed on a headset. What the log does show is that the headset
displays system UI that our process causes during launch: the Meta unofficial-app dialog and the storage `GrantPermissionsActivity`
(findings, launch 1, L5492 and L6317), the latter started by the game's own JNI `requestPermissions` call
(`src/quest/sentinel/pinned_targets.h`, the `RequestPermissions` notes). The sentinel already attaches a thread to the game's
JavaVM and holds the activity object for JNI (`JniSession`, `src/quest/diag/hwdump_android.h:19`). Candidate mechanisms, none of
them measured in a headset:

1. A system-panel activity started through that JNI session (an Intent): for example a page shown by the headset's browser. Text
   and a static page only; no live progress; needs network for the page itself.
2. An Android `Toast` or `AlertDialog` on the activity: whether Horizon OS draws either over an immersive native app is unknown.
3. Our own frames: a minimal VrApi session drawing text and a progress bar before the engine starts. The only candidate that can
   show live progress with no dependency on the OS UI; the largest piece of work, and it must hand the session to the engine
   afterwards.
4. A separate Java activity in the APK: needs a manifest and dex change to the repacked store APK (the repack tooling was not
   read for this ADR).


<!-- moved from ADR 0011, lines 200-207 (Q3): Unbuilt toast fallback plan; design reference for the presenter -->
### Toast fallback plan (measurement 1; written, not built)

The toast is requested from the `android_main` thread, whose Looper is prepared but never run (target SDK 29, legacy TN path), so
it may not draw. The sentinel log says `requested`, never `shown`: `Toast.show()` returning says nothing about the display. If
measurement 1 finds no toast, the fallbacks in order are: (a) post the same `makeText(...).show()` to the main looper through a
`Handler(Looper.getMainLooper())`, which the activity's own thread does run; (b) mechanisms 1 or 4 above; (c) mechanism 3, the
game's own frames. Nothing of this is built until the measurement says it is needed.
