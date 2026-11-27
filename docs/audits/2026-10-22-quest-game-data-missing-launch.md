<!-- moved from ADR 0011, lines 33-47 (Q3): Launch log of the missing-data failure, likely cause, pm clear measurement: diagnostic evidence -->
**The failure, confirmed once.** On a Quest 2 with `_data` hidden (the t5-no-game-data run, #758), every launch logged, in order,
`RAD: Initialization Error: Unknown error while loading the game.`, then
`Failed to find package manifest file /storage/emulated/0/readyatdawn/_data/5932408047/rad15/android/manifests/48037dc70b0ecab2`,
then the sentinel's `android_main_returned ... exit_code=0` (ADR 0020, `0020-quest-process-end.md`). The process ended; the player saw Home. The build on the
headset (`c4b37a28`) predates #755; #755 adds the one `data_root` log line and fails the same way.

**The likely cause for players who already had the data.** The data version is not the cause: the `_data.zip` that
Mia's installer extracts has the same version folder and manifest id (`5932408047`, `48037dc70b0ecab2`) as the one this build asks
for. The t5 manifest line above came from our own hidden-data test. What differs is where the data sits: the Quest installer at
quest.echovr.de (Mia / Crafter-1's Quest-EchoVR-Installer) extracts to
`/storage/emulated/0/Android/media/com.readyatdawn.r15/files`, and builds before #755 look only at `/sdcard/readyatdawn`; #755
resolves `Android/media` first (`data_root.h`). `adb shell pm clear com.readyatdawn.r15` deletes `Android/media/<pkg>/files` with its `_data` (seen on a Quest 3: about 937 MB gone), as well as
`Android/data/<pkg>`; `/sdcard/readyatdawn` survives it. Not measured: whether `Android/media/<pkg>` survives uninstalling the store app
(measurement 5). The `adb shell ls` of both roots on an affected headset still separates this cause from a missing `_data`.
