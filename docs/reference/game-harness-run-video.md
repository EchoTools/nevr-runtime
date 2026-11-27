<!-- moved from ADR 0052, lines 346-348 (Q3): Sidecar text file content spec; an agent writing the recorder looks it up -->
- Beside each video, `<stamp>-<label>.txt` (plain text, no ledger ids): what the run tried (the milestone, the build's commit, the
  flags, the prefix template, the `scenario.yaml` keys); how it ended (passed, failed or crashed, and where in the video); and the key
  log lines, each with its offset (mm:ss from the recording start, about a second of precision) and its line in the run's main log.
