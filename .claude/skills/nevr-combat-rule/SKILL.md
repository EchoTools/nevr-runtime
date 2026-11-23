---
name: nevr-combat-rule
description: Use when a seam adds a combat decision, the combat core's port, its fake edge, or a platform edge that binds the core to the game. Puts the decision in a pure rules header behind a concept, proves it on the fake, and keeps the new code inert until its area's cutover seam installs it.
---

# A combat rule and its edges

The combat core is one implementation for PC and Quest, behind a port (the skill `design-multiplatform-feature`
is the design procedure; this skill is the build procedure for one seam of it). A rule decides from values it is
handed; an edge reads the game and calls the rule; the port is the list of what an edge must offer.

## 1. Where things go

- **The decision**: `<component>_rules.h`, header only, pure C++ (naming.md "File roles"): no `<windows.h>`, no game
  memory, no OS call, no log write except through a seam the caller passes. It is the file a host test drives.
- **The port**: a C++ concept in the combat core's host header, naming every call an edge offers (send, listen,
  authority peer, clock, log). Results are status values; nothing in the port throws. (`CombatHost` is the concept in
  `src/combat/combat_host.h`; the fake edge is `src/combat/tests/combat_host_fake.h`.)
- **The fake edge**: under the core's `tests/`, records every call and lets a test deliver input. It is the first edge
  built and the one every rule is proven on.
- **A platform edge**: `<component>_windows.cpp` on PC; it binds the port to the game and to the plugin ABI. It holds
  no decision the core could make.
- Every edge carries `static_assert(CombatHost<ThatEdge>)` (or the component's own concept), so an edge that drifts
  from the port fails to compile, on the edge that drifted.
- Upstream names (EchoCombat's `ec`, VeilNet, DroneFix, PowerBoost) are never a stem, a namespace, an event or a key.
  The upstream file survives only in the origin note at the top of the component's header, cited by file and line at
  its commit.

File names follow `docs/adr/0050-combat-message-schema.md` section 10 (a component's codec is in its `<component>_rules.h`,
never a `_codec` file) and `docs/standards/naming.md` "File roles".

## 2. Write the rule

1. Read the behaviour being re-expressed in its current home (the seam names it) and its history
   (`git log --follow`). Read; never copy its code.
2. State each decision as a function of its inputs: `Decide(state, input) -> (new state, outputs)`. Time is an input
   (milliseconds handed in), never a clock read. Randomness is an input.
3. Every numeric constant is named; a limit the game fixes cites the game's address (AGENTS.md "Limit source").
4. A decision with an operator-visible outcome returns a reason token the edge logs; the rule never logs.
5. Server and client are separate functions where they decide different things; the server decides, the client
   applies what the server announced.

## 3. C++ traps in this tree

- The C++20/23 traps (aggregate initialisation, `<atomic>` and pthread, range loops, `u8path`) are `nevr-builder` traps 2 to
  5 and apply to every file of a rule or an edge. A rules header needs no atomic: state is handed in. An edge that
  needs a lock uses `std::mutex`.
- No C-style cast, no `catch(...)`, no `#define` constant, no raw `new`/`delete`.

## 4. Prove it on the fake

- One case per decision branch, driven through the fake edge with an injected clock.
- The server case and the client case are separate tests; a case shows the client refuses an announcement that did
  not come from the authority.
- A state reset (a new session, a new round) has a case.
- The `static_assert` on the fake is part of the test target: drop a member from the fake and the build fails.

## 5. Bind on PC, still inert

- The PC edge is written and tested in the seam that binds it, but nothing installs it: the component's install
  function exists and is called only by its area's cutover seam, which also removes the code it replaces. Until then
  the edge is compiled and its tests run, and the game is unchanged.
- The edge's test uses a fake plugin context (status values for every call) and shows: the retry rule of `nevr-combat-message`
  section 5, a received message reaches the rule with its sender, and an output of the rule is sent.
- The edge logs what the rule decided, with the rule's token, under `[NEVR.COMBAT]`, once per event and bounded; the
  component's records are listed in its doc (`docs/quest/combat/<name>.md`, naming.md "The name").

## 6. Platform parity

The commit says the Quest status of the decision: built in this commit (shared header), already present
(`file:line`), not applicable (the reason), or a twin issue filed in the same turn (AGENTS.md "What a landed commit
carries").

## Checklist

- [ ] Decision in `<component>_rules.h`: pure, header only, no Windows header, no log, no clock read.
- [ ] Port concept names every call; each edge has its `static_assert`.
- [ ] No upstream name as a stem, namespace, event or key; origin note cites the upstream file and line.
- [ ] Behaviour re-expressed from a read, not copied; history read.
- [ ] Every constant named; game limits cite their address.
- [ ] Fake-edge tests: each branch, server and client apart, reset, wrong sender.
- [ ] PC edge tested on a fake context; installed by nothing until the cutover seam.
- [ ] Log records listed in the component's doc and asserted.
- [ ] Quest status stated in the commit.
