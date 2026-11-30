---
# atwd read contract
read: whole
read_via: cat docs/adr/0046-combat-is-part-of-the-quest-runtime.md
audience: all
areas: [quest-combat]
summary: Combat is Quest runtime code via the hook manager; PC-shared logic is to live in src/combat, one Quest file uses it.
---

# ADR 0046: combat is part of the Quest runtime, and the combat plugin is folded into it

Status: accepted; amended by ADR 0051 rule 4: decision 1 holds as written for a Quest-only combat behaviour; for a combat behaviour the PC also has, its module in `src/quest/combat/` holds only the Quest hook binding and the logic is in the shared combat core under `src/combat/`. Applies to the Quest build. Builds on ADR 0019 (plugin loader), 0021 (libr15 patched at build time), 0034 (one hook manager per process), 0035 (shipped files and reconstructions trace to source), 0038 (hot-path rule), 0039 (one owner per game behaviour), 0040 (every build names its variant). Tracking issue: #2168. Rule 5 is amended by ADR 0047 (which Quest APK is the default build).

## Context

The combat plugin (two libraries, normal pass and early pass; sources imported in #1591) is built by this tree's CMake and packaged beside the sentinel by `release-quest-variant-apk` and `release-quest-combat-apk` (`justfile`). The code is in this public tree, so the plugin boundary separates nothing. It costs:

- A second hook mechanism: the plugin writes GOT and vtable words itself (got_swap.cpp: own lock, `mprotect`, compare-and-swap), outside the manager's registry (ADR 0034 H1, H2). Where the sentinel holds a slot first, the plugin's install refuses by code (#2000: refresh-rate and clock-level hooks).
- Two owners of one behaviour: the plugin's clock module and the sentinel's `clock_levels` both decide the clock levels (ADR 0039 O1).
- Switches outside the config: 35 files under the data directory (`legacy_switch.h`, module_switch.h) turn modules on or off and 41 build options set defaults; N133 says every config key is read from `config.yaml`.
- A second library for timing: heaps and memsys must act before `android_main` reads the heap sizes, so they are a plugin in the loader's early phase, which depends on a constructor-time `dlopen` never observed on a headset (ADR 0019 P10).
- Its own log path (`ctx->log`, dropped without a context), packaging (variant recipes take plugin libraries from outside the tree: `release-quest-variant-apk <tag> <plugins>`, the release timer's `NEVR_VARIANT_DIR`) and a test project of 128 files beside the `test-quest-*` groups.

## Decision

This decision names: `combat::Active()` (`src/quest/combat/combat_active.h`), `combat_config`, `combat.force`, the `combat:` section of `config.yaml`, the `combat` host-test group (`src/quest/host_tests/groups/combat.cmake`), `test-quest-combat`, and the sentinel's export of `re33_ec_page`. The units of #2168 created them.

1. **Combat is runtime code.** A combat behaviour with no PC twin is a module in `src/quest/combat/` (target `nevr_quest_combat`, namespace `nevr_quest::combat::<module>`, log events `combat_<module>_*`), linked into the sentinel and tested in a `combat` host-test group, with the stated platform reason ADR 0051 rule 4 asks for. For a combat behaviour the PC also has, the module in `src/quest/combat/` holds only the Quest hook binding (the install against the sentinel's hook manager); the logic is in the shared combat core under `src/combat/` (ADR 0050 section 10, ADR 0051 rule 4). The combat plugin is removed when its last module has moved. The plugin loader, its manifest, the hook service and the script-redirect registry stay for third-party plugins (ADR 0019). The hook service stays in the development API only; the release API stays without it, because the plugin that would have used it (#2002) is folded into the runtime instead.

2. **Every combat hook goes through the manager.** A named JUMP_SLOT or GLOB_DAT is a pinned target installed with `InstallThunk`. The manager gains three operations, each under its lock and registry, with the expected original and one log line: (a) a pinned ABS64 target (a vtable or factory word that names a symbol; PC twin: ADR 0034 decision 1, `PatchSlot`); (b) a checked write of a data slot (a GLOB_DAT that holds a data pointer, ADR 0019 section 5 (iii), kept in the manager's file by N151); (c) an install path for a reviewed assembly entry that needs its caller's registers, declared by a record the frame sensor walks, which stays the newest handler on its slot.

3. **One owner per behaviour.** Clock levels belong to the sentinel's `clock_levels`; the plugin's clock module is deleted and its `args: {clock: raise}` becomes `diagnostics.clock_levels_override: true`. The refresh rate belongs to the combat refresh-rate rule, a decision the render-configuration handler asks as it asks `clock_levels`; render_config logs the value applied. The handler runs in every APK, so the rule answers with the game's own rate unless `combat::Active()` (rule 5). `combat::Active()` is per APK and arena runs on the same APK as combat, so the decision also depends on the loaded level (`combat_level.h`): only a combat map (and, with `combat.refresh_rate_lobby`, the combat lobby) asks for the level rate; an Echo Arena level and every lobby arena players use keep the game's own rate. Headset facts come from the identity step (ADR 0031 decision 4), not from a module's own reads.

4. **Switches are `config.yaml` keys** under a `combat:` section, one per module and one per option, each defaulting to the shipped behaviour, parsed by `quest_config`, logged once with value and source (`combat_config`). A module's switch file stops being read in the change that moves the module; a former switch file found is a Warning. Player-state files (the gun-hand default markers in the data directory) stay where they are.

5. **The variant gates folded combat features.** The packaging step writes the APK's variant word (ADR 0040 rule 1). The sentinel reads it before its first line and writes it in that line beside the build kind (`nevr_build::kIsDev`). `combat::Active()` is true for `q15t` and `combat`. Folded combat features activate only when it is true. Only a development build may force it with `combat.force`. `match_tags` and `equip_refire` are inside the gate (ADR 0047 decision 3). `new_unlocks_clear` is outside it: it repairs a profile call that arena makes too (#2410, the same rules as the PC fix that `initialize.cpp` installs on every PC run), installs on every launch from `InstallPermissionWaitHook` and says so in its header. The combat code is compiled into every sentinel, so the release loader asset serves every variant.

   For game function integrations, determine the binding's install conditions from ADR 0039 decision 5.

6. **Folded feature startup follows the plugin's schedule.** Modules that must precede `android_main` start in a constructor step after Attach and before the clock hook. The rest start in a post-load action of their own, right after the normal plugin pass when there is one, at the first post-load call. The game subsystem schedules its bindings under ADR 0039 decision 5.

7. **A variant's plugin libraries are built from its tag.** Until the plugin is gone, a variant or combat APK carries the plugin libraries its own tag builds, so a module is in exactly one place in any APK built from a tag. During the move a plugin module and a runtime module never share a slot, except the game tick: the runtime's handler joins the plugin's wrapper through the manager's first-handler rule until the plugin's last ticked module has moved (marked `KNOWN-WRONG #2168` at the site). That rule holds only when the plugin installs first, so the combat area's post-load step runs after the plugin pass has finished, on the thread that ran it.

8. **A move keeps a hook's form and needs no ADR 0038 measurement.** ADR 0038 covers hooks and patches added from that ADR on, in `src/runtime` and `src/quest`; the plugin's hooks were in `src/quest` before it. A move within `src/quest` that keeps the hook a hook adds none. A module that turns a hook into a hot-path form, or a later hook, follows ADR 0038.

9. **Origin and credit travel with the code.** A moved module's header names its origin: the reference build's source file and line at its commit (`afk_*` files, as #1737 cites them), and EchoCombat's upstream file and line at its commit where the module ports its rules (VeilNet, PowerBoost, DroneFix). The reconstruction index of ADR 0035 gets its row, and the commit credits the people whose work it draws on (AGENTS.md, Commits, versions and requirement words).

## Finding a violation

Scope: `src/quest`, `justfile`, `tools/`, `config/`.

- **C1.** A combat module writes a code or data pointer of a game library other than through the manager (ADR 0034 H1, H2); after the fold, a plugin under `src/quest/plugins/` hooks libr15 other than through the host's hook service.
- **C2.** A folded module's switch is read from anything but `config.yaml` (a file-existence check under the app's files directory), other than the player-state files of rule 4.
- **C3.** A folded feature activates, or a sentinel hook applies its feature policy, outside the variants and exceptions in decision 5.
- **C4.** A combat module and another module both change the same behaviour (ADR 0039 O1).
- **C5.** A moved module's header cites no origin, or its commit lacks the credit of rule 9.
- **C6.** A variant or combat recipe packages plugin libraries it did not build from the tag.

## Consequences

- #2000 is fixed when the refresh-rate rule and the clock module leave the plugin; ADR 0034's consequence for the combat plugin is met; got_swap.cpp leaves N151's allowlist; #2002 is superseded.
- heaps and memsys stop depending on ADR 0019 P10.
- The release timer and the variant recipes stop reading libraries from outside the tree (part of #2009, ADR 0035 P4).

- The sentinel exports `re33_ec_page` for the EC script libraries, a third dynamic export, defined outside the archive that `--exclude-libs` hides; the export allowlist test (`TestExportAllowlist`) gains it in the same change.
- `config.yaml` gains a top-level `combat` key; an older runtime rejects a file that has it.

## Alternatives

- **Keep the plugin and move its hooks onto the hook service (#2002).** Rejected: it fixes H1 and H2 but keeps the two libraries, the early phase, the packaging and the file switches, and the service would need a longer symbol limit (28 of the hooked symbols exceed its 64 bytes), release-build availability, eight modules' rollbacks rewritten onto `unregister_slot_hook`, process-lifetime originals, and an exception to its handler contract (no lock, no log, no call into the game). It pays for a boundary that separates nothing.

- **A new host-API member `config_get` so the plugin's switch files retire before its modules move.** Rejected: each switch retires with its module, once; a plugin already has a configuration channel (its `config.yaml` entry's `args`, handed to `NevrPluginInitEx`); a new member of the published SDK struct is a public ABI addition nothing asks for.

## Not claimed

- That the constructor step runs before `android_main` reads the heap sizes on a headset: it follows from the load order (the sentinel's constructor runs while the linker resolves libr15's `DT_NEEDED` closure, before the activity's entry) and is the first headset run's question.
- That the EC script libraries reach `re33_ec_page` in the sentinel by `dlsym(RTLD_DEFAULT)` on bionic.
