<!-- moved from ADR 0025, lines 95-124 (Q3): route file grammar, limits, controls and derived button/touch bits: a spec route authors look up; route.h cites this section as its spec and nothing else holds the grammar -->

A small text file, one directive per line, `#` to the end of a line is a comment, blank lines ignored. UTF-8 is not
needed; the parser accepts printable ASCII only and refuses anything else with the line number.

```
autopilot-route 1          # first directive: the format and its version
name lobby_loop            # [a-z0-9_]{1,32}; logged with every event
start_after 5              # seconds from the start point to the first step (0 to 600)
repeat 3                   # play the step list this many times (1 to 1000; default 1)
step 2.0                                      # every control at rest
step 3.0 left.stick=0,1                       # left stick fully forward
step 1.5 right.stick=1,0                      # right stick fully right
step 2.0 left.stick=0,1 right.trigger=1       # two controls at once
step 0.5 right.grip=1 right.buttons=a+b       # grip held, A and B held
```

- `step <seconds> [control=value ...]`: the whole controller state for that long, 0.01 to 600 seconds. A control the
  step does not name is at rest (0, released). At most 256 steps; the whole route (start delay aside) at most 3600
  seconds; the file at most 64 KiB.
- Controls: `left.` or `right.` followed by `stick=x,y` (each -1 to 1), `trigger=v` and `grip=v` (0 to 1), and
  `buttons=` a `+`-joined set. The left hand may hold `x`, `y`, `thumb` and `menu`; the right `a`, `b` and `thumb`
  (the SDK header VrApi_Input.h, `ovrButton`: A 0x1, B 0x2, RThumb 0x4, X 0x100, Y 0x200, LThumb 0x400, Enter
  0x100000, the menu button on the left controller). A button named on the wrong hand is a refusal.
- What the plugin derives, so the state reads like a controller in a hand: `trigger >= 0.5` adds `ovrButton_Trigger`
  (0x20000000), `grip >= 0.5` adds `ovrButton_GripTrigger` (0x04000000), `thumb` adds `ovrButton_Joystick`
  (0x80000000) with the hand's thumb bit. Touches follow the same header (`ovrTouch`): a pressed button touches its
  key, a trigger above 0 touches the trigger, and a stick off centre or a pressed `thumb` touches the stick and the
  hand's thumb. A hand with no thumb touch reports `ThumbUp` (0x100), and one with no trigger touch reports
  `IndexPointing` (0x200), as the header says an untouched controller does. The 0.5 thresholds are this ADR's
  choice. The game's own reading of each control (which one moves, turns, boosts or grabs) is a prediction (P6).
