<!-- moved from ADR 0052, lines 298-305 (Q3): per-stage vr_hands run results with run ids; evidence -->
  Results (runs `20261126T0815Z-h3-hands-0-stock-baseline`, `-1-stage1`, `-2-stage2`, `-3-stage3`, a table of 18 sites, two more than
  the 16 of the table now: the two turning sites): every stage boots to in game with no exception. The stock baseline shows one arm at the
  lower right and logs the hand table (`count=1`, one pinned record). At stage 1 (3 of 3 sites applied) the windowed hand-pose writer
  no longer runs (no `hand pose pinned` and no `hand table` line), both arms are in the picture before any pose op, and after the
  `track` ops for hand 0 and hand 1 the left hand is at the lower left and the right hand at the lower right with a large gauntlet-like
  object; stages 2 and 3 look the same. Not tested: whether the grip or trigger registers, which hand index is the left one, and whether
  the weapon is drawn.
