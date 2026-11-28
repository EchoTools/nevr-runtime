---
# atwd read contract
read: whole
read_via: cat docs/adr/0036-predict-before-every-headset-run.md
audience: all
areas: [docs-process]
summary: A headset or client run is proposed to be read against a row with H, Predict, Refuted if, Then and Test written first.
---

# ADR 0036: a headset or client run is checked against a row written before it

Status: proposed. Applies to every run on a headset or a game client meant to show a change works or a defect is there: a PR's headset check, an issue's falsifier run, a probe build's measurement.

## Context

A headset run read after the fact ('it didn't look right before, it looks right now') cannot tell a fix from a coincidence, and cannot catch a regression nobody was looking for.

The general rule (AGENTS.md 'Every check carries a decision rule', `docs/standards/verification.md`) does not say what a run's written result must contain so a tester can read the run against it in minutes. This ADR fixes that form.

Prior art: preregistration fixes hypotheses and analysis before the data are seen, because the same data cannot both generate a hypothesis and test it; exploratory tests stay allowed when kept apart from confirmatory ones (Center for Open Science, cos.io/initiatives/prereg).

## Decision

1. **A run has a row for each check, written before it**, in the ADR, the commit message (a change's check) or the issue (a defect's falsifier), committed or posted before the run. The row holds:
   - **H**: the hypothesis, one sentence.
   - **Predict**: the exact log lines (event and fields) and values expected, per headset or platform where they differ (a Quest 2 and a Quest 3 are named separately when a value depends on the headset).
   - **Refuted if**: the observation that proves H wrong.
   - **Then**: what is done if it is refuted (back to the code, a revert, a new issue), decided before the run.
   - **Test**: the steps, the build (its version and variant, ADR 0040) and what to capture.

An issue's Falsifier serves as its row's 'Refuted if'. A run whose expected result AGENTS.md already states has that statement as its row: the PC login test after a release cut, whose log shows the four keys, then `LOGIN SUCCESS` and `to logged in` (AGENTS.md 'Verification before landing').

2. **The result is read against the row.** The report quotes the lines the run produced and says, per row, matched or refuted. It never re-describes the prediction after the run, and a prediction is never edited once the run started: a changed prediction is a new row and a new run.

3. **A refuted row follows its Then** (AGENTS.md: 'Run it N times' is neither proof nor a done condition).
4. **A run with no row is exploratory** and is reported as such; it can suggest a row, never confirm a change.

5. **An owed run is a task line on the issue** (`docs/standards/planning.md`): a PR whose rows still wait for their run links the issue with `Refs`, and the issue is closed with the run's quoted result.

## Finding a violation

Scope: PRs and issues from this ADR on, and the headset sheets under `docs/testing/`.

- **P1.** A PR or issue that names a headset or client run to be made and has no row with H, Predict, Refuted if, Then and Test for it. A PR that makes no run is not a hit.
- **P2.** A run report that states a result without quoting the run's lines, or without matched or refuted per row.
- **P3.** A row edited after the run it predicts (the edit history shows it).
- **P4.** A headset sheet that does not say, for each check it makes, what refutes it and what follows, either per step or in one 'Pass and fail' section that names each check.

## Not claimed

That a row catches every regression: it catches the ones it predicts. Behaviour nobody wrote a row for is still found by testers and filed as a defect.
