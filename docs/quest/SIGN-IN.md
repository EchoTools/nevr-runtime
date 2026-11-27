# Signing in on Quest

The first time you start the game, and whenever your saved sign-in can no longer be used, the
headset asks you to sign in to EchoVRCE with a short code.

This applies to Quest builds whose sentinel starts NEVR token auth (`QuestTokenAuth`); the sentinel
built from `src/quest/sentinel/` on its own does not, and shows the game's own login error instead.
That the game's login error screen displays the sign-in text has not been confirmed on a headset;
in those builds the run log holds the page and the expiry (below) whether or not the screen shows
the code.

## What you see

When the game cannot log in yet, its login error screen shows:

```
Sign in to play: on a phone or computer, open
echovrce.com/device
and enter the code XXXX
Each code lasts 5 minutes, then a new one is issued.
```

No file is written to the headset (#2927). The run log carries one bare JSON record per code shown,
`{"event":"login_prompt","mechanism":"file","result":"shown",...}`, with the page URL and `expires_unix`
(it has no `[NEVR.AUTH]` tag). A
development build also writes the code in that record; a release build never does. It is the
sentinel's run log, the file the other records go to (docs/standards/logging.md, Rule 17).

## What to do

1. On a phone or computer, open `https://echovrce.com/device` and sign in with Discord.
2. Enter the code shown in the headset.
3. When the headset says "Signed in to EchoVRCE. Select RETRY to finish.", select RETRY. The game
   logs in with the saved sign-in, now and every time it starts. If the screen does not change,
   wait about ten seconds after the web page confirms your sign-in (the headset checks every three
   seconds); if it still says the code, restart the game.

A code works for 5 minutes. If it runs out, the headset shows a new one in its place; use the
newest code. After six codes without a sign-in it stops and says "Sign-in timed out. Restart the
game to try again." (or "No sign-in code could be shown." if none of them could be displayed):
restart the game to get a new code.

## If the game closes before you finish

Start it again and enter the new code it shows. The old code no longer signs this headset in.
