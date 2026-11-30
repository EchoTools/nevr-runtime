<!-- moved from ADR 0050, lines 303-329 (Q3): Layout rules a builder looks up when adding a component -->
- A **directory** under `src/combat/` groups the components of one area, named for the area, in lower case with `_`
  (`src/combat/drone/` groups the drone components, `drone_kill` and `drone_muzzle` among them; `medigun/` and
  `overcharge/` are the medigun and overcharge areas).
- Choose the area for a game function and its reconstruction using [ADR 0039 decision 5](../adr/0039-one-owner-per-game-behaviour.md).
- A **component** is a stem: its name is the file stem without its role suffix, and is named by naming.md "The name".
  `drone_kill_targets.h` is the `drone_kill` component's pins; `drone_muzzle_targets.h` is `drone_muzzle`'s.
- A component has at most one `<component>_rules.h`, the decisions, the message codec among them (encode, decode, the
  field bounds and `Admit`-style checks are pure, as `peer_message_rules.h` holds the host's codec), and at most one
  `<component>_targets.h`, the game's addresses it hooks or reads (naming.md "File roles"). The unsuffixed
  `<component>.h` and `<component>.cpp` hold the core that is not a pure rule; the PC edge is `<component>_windows.cpp`
  and the Quest edge `<component>_posix.cpp`. The codec has no file of its own: `codec` is not a role suffix, so a
  `<component>_codec.h` would be read as a second name.
- The tests of a directory are in its `tests/` (`src/combat/drone/tests/`): one `<stem>_test.cpp` per file under test,
  with its CMake fragment `<stem>_test.cmake` beside it. `<stem>` is the stem of the file the test runs, role suffix
  included: `drone_kill_targets_test.cpp` tests `drone_kill_targets.h`. The test of a component's `<component>_rules.h`
  is `<component>_rules_test.cpp`, the name naming.md "The name" gives the shared rules header's test; the two
  statements agree because the stem of that file is `<component>_rules`. `src/combat/CMakeLists.txt` picks up every
  fragment matching `*/tests/*.cmake` and `tests/*.cmake`, so a new test touches no shared CMake file.
- Each directory has one test-map file pair, `tools/test_map/components/src~combat~<dir>.jsonl` and
  `src~combat~<dir>~tests.jsonl` for its tests, as AGENTS.md "Builds" names the map's files. The components of one
  directory share its pair, so a branch that adds a component to a directory edits that directory's two files.
- The shared infrastructure of the combat area is no component. `combat_host.h` and `combat_messages.h` live directly
  under `src/combat/`, and their tests, `combat_host_test.cpp` and `combat_messages_test.cpp` with the fake
  `combat_host_fake.h`, live in `src/combat/tests/`, with the test-map files `src~combat.jsonl` and
  `src~combat~tests.jsonl`. No component lives there. The glob in `src/combat/CMakeLists.txt` picks up the fragments of
  both places.
- A component's log records are documented in `docs/quest/combat/<component>.md`, the doc naming.md gives a combat
  component on both platforms.
