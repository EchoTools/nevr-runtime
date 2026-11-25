# nEVR Runtime Documentation

## Design

Design documents, architecture decisions, and porting analysis.

| File | Description | Audience |
| ---- | ----------- | -------- |
| `2026-07-13-quest-crash-reporter-injection.md` | Quest arm64 crash-reporter injection design via libovrplatformloader.so hijack | Quest porting developers |
| `2026-09-21-mic-provider-voip-fix.md` | Microphone provider selection and VOIP initialization analysis | Runtime and Quest developers |
| `2026-10-01-social-scenario-harness.md` | One-client scenario tests for friends and parties: why one client is enough, the owner's constraints, where a scenario may enter the game, and what to build once | Runtime developers and agents testing social features |
| `2026-10-01-social-nakama-proposal.md` | Nakama-side protocol proposal for social feature support | Runtime and game-service developers |
| `2026-10-01-social-features-test-plan.md` | Every social feature the game exposes (from the facade slots, session events, SNS messages and UserProviderID callers), prioritized, with status and the scenario that tests each | Runtime developers and agents testing social features |

## Architecture decisions

| File | Description | Audience |
| ---- | ----------- | -------- |
| `adr/0001-serverdb-token-auth.md` | Game-server ServerDB registration authenticates with a JWT on its own `/nevr` route | Runtime and ops developers |
| `adr/0002-crash-report-ingest.md` | Crash reports reach the game service through a spool and a deferred uploader (not yet implemented, #1303) | Runtime and Quest developers |
| `adr/0003-quest-networking-port.md` | Quest networking shares the PCVR protocol core and differs only in adapters (tracked in #158) | Quest porting developers |
| `adr/0004-quest-verification-regime.md` | Quest networking is verified against the exact binaries, offline | Quest porting developers |
| `adr/0005-cosmetics-cdn-format.md` | Superseded by `docs/adr/0045-cdn-texture-delivery.md`; nothing in the tree implements it | CDN tooling and game-hook developers |

## Players

What a player does, for builds that include the feature.

| File | Description | Audience |
| ---- | ----------- | -------- |
| `quest/SIGN-IN.md` | Signing in to EchoVRCE on Quest with a device code: what the headset shows, what to do, and what to do if the game closes first | Quest players and testers |
| `reference/maps-channel.md` | The custom-map channel: what it does, the `maps.*` keys, the cache location, what runs on PC and Quest, the server's hold and the log lines to look for | Players and server operators |

## Installers

Checks an installer or launcher makes before it puts nEVR on a player's machine.

| File | Description | Audience |
| ---- | ----------- | -------- |
| `reference/verifying-a-release.md` | Verify a release end to end from the signed manifest: signature and pinned keys, version and expiry, every artifact and zip member, the Quest APK, what the PC host checks, what to tell the player, with commands and test vectors (`reference/release-verification/`) | Installer and launcher maintainers |
| `reference/launcher-install-root.md` | What a launcher or installer puts where (the host in the game folder, the runtime in the nevr root), what the host does when the runtime is missing or refused (exit 78), the host log records a launcher can read, the flags it may pass, and what still writes in the game folder | Launcher and installer developers |

## Process

Operational procedures and testing protocols.

| File | Description | Audience |
| ---- | ----------- | -------- |
| `testing/smoke-checklist.md` | Every feature a tester can check on a PC game client, a Quest game client or a game server, with the player action and the log line that proves it | Testers and release managers |
| `testing/b1-tac-mod-scenario.md` | The harness spec for the tac-mod rows: the value each pass reads and from which line, the pass window, the run and pass rules, and the lines still missing | Testers and agents building the combat harness |
| `.claude/skills/design-multiplatform-feature/SKILL.md` | The seven steps for a feature that runs on PC, Quest and a test double: the port, where PC already does it, one core implementation, thin edges chosen by file, one name, proof on the test edge first, and the review check | Developers and agents designing a cross-platform feature |
| *(see `just --list` for automated test and verification recipes)* | | |

## Standards

Coding and verification standards that bind all work in this repo.

| File | Description | Audience |
| ---- | ----------- | -------- |
| `logging.md` | Structured logging format, noise suppression rules, and identity-on-login requirements | All developers |
| `verification.md` | Evidence ladder (rank 1–5), falsification discipline, and gate contract | All developers and agents |
| `planning.md` | Release milestones by outcome, Fibonacci points, sprints by work, story states, and the hygiene rules for issues, PRs, branches and milestones | All developers and agents |

## Engine

How echovr.exe itself works, traced from the decompilation.

| File | Description | Audience |
| ---- | ----------- | -------- |
| `engine/asset-system.md` | How the engine names, finds, requests, reads and builds an asset (manifests, packages, archives, levels, script DLLs), what triggers each step, the order things become ready, and the predicted log trace of a plugin-carried asset on the normal path | Runtime and plugin developers |

## References

Current behavior and reference material lives in `reference/`; each page covers
one subsystem, protocol surface, or measured game path.

| Directory | Contents | Audience |
| --------- | -------- | -------- |
| `reference/` | Runtime behavior, configuration, protocol surfaces, and test harnesses | Runtime developers and operators |

## Audits

`audits/README.md` indexes the audit records; their open findings are GitHub issues.
