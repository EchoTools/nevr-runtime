---
# atwd read contract
read: whole
read_via: cat docs/adr/0010-signed-plugins-only.md
audience: all
areas: [pc-plugin-trust]
summary: A -require-signed-plugins run refuses plugins release-signer did not sign, with listed gaps; a default run warns.
---

# ADR 0010: plugins are checked against the release-signer pipeline, and a run can require the signature

Status: accepted, implemented by #745 (merge 712fb5c4226335f9084ef5dcd42da986e62efc04: signature check; signed-only and dev builds) and #746 (merge 99eb052bc9debfc0ff332f35127b06437142c71f: dependencies, later loads, one refusal dialog) (#741); amended by #924 (default and argument, section 3). The text states what main does.

Mode of a run: `unsigned-allowed` or `signed-only`. Every build starts `unsigned-allowed`: release-signer signs the runtime, not plugins yet, so plugins players and authors can install today are unsigned. A run started with `-require-signed-plugins` is `signed-only` and the Decision applies in full. When release-signer signs plugins, a separate change flips the default to `signed-only` and decides whether the argument stays.

## Context
`LoadPlugins` loads every DLL that `config.yaml`'s `plugins:` list names from the plugins directory and runs its `NevrPluginInit*` inside the game process with the runtime's authority. Nothing asks who built the file. The signing pipeline for releases exists (`thesprockee/release-signer`, Azure Artifact Signing, profile `andrew-bates-public`); the runtime does not use its output for plugins.

## Threat model
The gate protects a player from a plugin handed around between players (a DLL from a chat, mod pack or download page, put in `plugins/` and listed in `config.yaml`). It does not protect against anything that can also replace `BugSplat64.dll` or `echovr.exe` or write the runtime's memory (an installer, a script run as the player, another program under the same account), against a compromised signing profile beyond the denylist (section 2), or against a game copy's own owner (the owner chooses the mode of their run, section 3).

The runtime itself is checked by its Authenticode signature from the same pipeline (`BugSplat64.dll` is in the `sign:` list of `release-signer/config/sources.yml`), verifiable by a player or installer (`Get-AuthenticodeSignature`; `SIGNING.txt` in the package). Nothing in the game process checks it: the game imports `BugSplat64.dll` statically (`tools/verify_pe_contract.py`). This ADR does not add that check.

## Decision
In a signed-only run a plugin DLL loads only when all hold, checked on the file before `LoadLibrary`:
1. Embedded Authenticode signature (catalog signature or none is refused), digest matches.
2. Signer certificate chains to the pinned Microsoft Identity Verification Root CA 2020, built by the runtime against that root alone (exclusive-root chain engine, not the machine's trust store), and chain `dwErrorStatus == 0` (any nonzero refuses).
3. Signer certificate carries the pinned profile EKU (whole-OID compare) and the code-signing EKU. Subject is not pinned (section 2).
4. Certificate was valid at the time of an RFC 3161 timestamp bound to this signature (section 2); with no timestamp, accepted only while the leaf is itself within its validity.
5. Neither the leaf serial nor the signing time falls inside the denylist (section 2).
6. Every DLL the plugin imports, delay-loads or forwards to passes the same check, transitively (section 1).

Otherwise the plugin is refused with one line `[NEVR.PLUGIN] plugin=<name> file=<file> refused: <reason>`, recorded as a failed load in the plugin manifest the login carries (`PluginManifestEntry`), shown to the player (section 6), and for a `required` plugin the existing required-plugin failure path applies (N134). A refusal is final: no fallback load (section 1). In an unsigned-allowed run the plugin's own file is checked (items 1 to 5) and a plugin the check would refuse is logged at Warning (`UNSIGNED`, or the reason) and loads; item 6 is not run and no System32 dependency is pinned there (`CheckSignature`, `src/runtime/ext/plugin_loader.cpp`: the dependency walk is `enforcing ? CheckDependencies(...) : true`, `99eb052bc`; `65706e054`: "a run that does not require signatures pins nothing", test `AnUnsignedAllowedRunPinsNothing`).

## 1. Load paths
The current loader has one load site: `StageOne` (`src/runtime/ext/plugin_loader.cpp`) is the only caller of `LoadModule`, for the early pass (N146) and the normal pass alike. The check is in `StageOne`, between `PluginFileStaysInDirectory` and `LoadModule`, with the handle held open across the load: `VerifyPluginFile(HANDLE file, const Policy& policy, int64_t nowUnix)` in `src/runtime/ext/plugin_signature.{h,cpp}` takes a handle and a policy value, so a test calls it without a game. A refusal goes to `FailPluginLoad`; `LoadModule` stays a plain load that runs only after a pass. The v1 legacy runtime (`gamepatcheslegacy`), whose loader called `LoadLibraryA` on every DLL with no check, is not in the tree (#1264).

No fallback in a signed-only run: the unrestricted `LoadLibraryA` branch of `LoadModule` (default search order, used when the OS rejects the restricted flags) does not exist. `ERROR_INVALID_PARAMETER` from the restricted load is a refusal (`restricted search unsupported`), because a load the check did not shape is a load it did not cover. An unsigned-allowed run keeps the fallback.

Dependencies, delay loads and forwarders: N75 restricts a plugin's imports to its own directory and System32, so an unsigned DLL in the plugins directory that a signed plugin imports would load unchecked. `VerifyPluginTree` (`src/runtime/ext/plugin_tree.cpp`) checks every DLL named by the import table, delay-load directory and forwarded exports, transitively, with `VerifyPluginFile`, up to 64 files. An import or forwarder that is neither a file in the plugins directory nor system-supplied, and a name carrying a path, is refused. An absent delay-load is not refused: it resolves at first call through the late-load filter, and an optional one (`nvapi64.dll`) must not refuse the plugin. A name only System32 supplies is loaded from System32 by full path before the plugin and kept loaded until staged (`PinSystemDependencies`), because the loader searches the plugins directory first; a name that cannot be pinned refuses the plugin. Cases: `test_plugin_tree.cpp`.

Late loads (a `LoadLibrary` after init or from `DllMain`) go through the `DllLoadHook` filter (`src/runtime/hook/dll_load_hook.cpp`, `plugin_loader.cpp`) and the same verifier; a failure refuses (null, `ERROR_MOD_NOT_FOUND`). In a signed-only run: a name gets `.dll` when it has no extension; a bare name is checked against the plugins directory; a full path is checked when it lies in the plugins directory, compared by the file's final path (an 8.3 name, a `\\?\` prefix or a trailing dot or space cannot slip past a text compare), with the ANSI path converted through the code page. A relative path with a directory part is refused whatever it leads to (the loader appends it to every directory it searches, each through links, so no candidate list is complete; a plugin that needs it passes a full path). A full path the filter accepts is loaded by the final path of the file it checked and holds (`AddLoadRewriter`, real `LoadLibraryExW` with the caller's flags), not the caller's text, so a link repointed after the check cannot lead to an unchecked file. A bare name is left to the OS search (the plugins directory may not be on it), and a file the filter cannot name is refused (#1177).

The loader's own load of a staged plugin is not checked again (`StageOne` checked the file): the path being loaded is kept per thread for the call, and the filter lets it through only while this thread does not hold the loader lock. The plugin's `DllMain` runs inside that call with the lock held, so a load made there is checked (`PluginDllMainLoadTest`). A plugin's `DllMain` runs before its `NevrPluginGetInfo` export and API version are checked: signed-only, not those checks, keeps unknown code out.

An unsigned-allowed run logs a late load and allows it. Known gaps, not claimed closed: a load by an absolute path outside the plugins directory; under Wine a unix symbolic link to the plugins directory is not recognised by the final-path compare, so an unsigned file reached through it loads (#788, open); the lock order of the late-load filter against a load from a plugin's `DllMain` is not proven (#784, open); a direct `LdrLoadDll` or manual map by a plugin (already-signed code in the process can do anything); a plugin's own build flags (`/DEPENDENTLOADFLAG:0x800` makes its implicit imports resolve as N75 does; it lives in the plugin's repo and the runtime cannot enforce it).

Check and load are separate steps. `StageOne` opens the file with `FILE_SHARE_READ` only and keeps the handle open across `LoadModule`, so a Windows process cannot write or replace it in between. The load names the file the handle holds: `CheckSignature` takes the handle's final path (`GetFinalPathNameByHandleW`) and `LoadModule` loads that path, so a link, junction or renamed directory cannot map another file than the one checked. A signed-only run that cannot name the held file refuses the plugin (`cannot name the file it checked`); an unsigned-allowed run loads the configured path and says so at Warning. Tests drive the file-link form under Wine; the directory-link form is not run here.

Known gap: under Wine and Proton a Linux process of the same user can write the underlying file without Windows sharing rules. The section 5 test measures whether Wine honours the sharing mode against another Wine process, not a native Linux writer, which the threat model puts out of scope. Not adopted: copying the verified bytes to a private directory and loading the copy, because it breaks N75's directory-based dependency search; it is the option if the threat model widens.

## 2. What is pinned
Artifact Signing issues a leaf certificate valid 72 hours, renewed daily; the durable identity of the signing profile is its EKU, and deleting and recreating the profile changes it (https://learn.microsoft.com/en-us/azure/artifact-signing/concept-certificate-management). A timestamped signature stays valid after the leaf expires, and Windows trusts the chain through the Microsoft Identity Verification Root CA 2020 (https://learn.microsoft.com/en-us/answers/questions/5923488/how-to-trust-azure-artifact-signing-certificates-w).

The runtime pins these values; `release-signer` is their authority.
- Root: Microsoft Identity Verification Root CA 2020, compiled in as DER with its SHA-256 compiled in and checked (from `release-signer/config/ca/ms-identity-verification-root-2020.crt`, which the pipeline's verifier uses).
- Leaf EKU: whole OID `1.3.6.1.4.1.311.97.918669346.25014483.651891390.88972997`, compared as a whole string (every Artifact Signing customer shares the `1.3.6.1.4.1.311.97.` prefix). Confirmed against the leaf of the real signed v5.4.3 `BugSplat64.dll` (sha256 `a97767e62721503d4e249b016b734c42619a5aaa209ecdcd7a25a434f6d2a629`); `kPinsConfirmed` is true in `plugin_pins.cpp` (the pins moved there from `plugin_trust.cpp` so the host can verify `nevr-runtime.dll` with them: #1039, 73dfd46c9, ADR 0012); `RealSigned.*` in `test_plugin_trust.cpp` verifies that file against the pins.
- Code-signing EKU `1.3.6.1.5.5.7.3.3` also present (RFC 5280).
- Subject: not pinned (`kSubject` empty skips the check): the EKU and root already bind a file to this pipeline, and a short-lived leaf's subject text changes when the signer renews or renames (Microsoft's Artifact Signing guidance warns of this), so a pin would refuse every plugin signed after such a change.

Survival over leaf rotation: the pin is the EKU plus the root, neither changes with daily renewal. The leaf's validity is judged at signing time: the verifier reads the RFC 3161 counter-signature attribute (`1.3.6.1.4.1.311.3.3.1`), takes the time-stamp token's `genTime` and builds the chain with `CertGetCertificateChain(..., pTime = genTime, ...)`. The token's own signer chain (the Microsoft TSA) is verified the same way.

The chain is built from the cache only: `CERT_CHAIN_CACHE_ONLY_URL_RETRIEVAL` (`plugin_signature.cpp`), so an issuer is never fetched over the network (AIA) while a plugin loads: no network round trip, no hang. The pinned root and certificates embedded in the signature are what the chain is built from.

The timestamp is bound to the signature: the verifier compares the token's `TSTInfo.messageImprint` (hash algorithm and digest) with the hash, under that algorithm, of the `signature` OCTET STRING of the Authenticode `SignerInfo`; a mismatch is refused as `timestamp not bound to this signature`. Without this, a valid token copied from another signature would pass.

A signature with no timestamp is judged at the current time: it passes only while the 72-hour leaf is live and is refused with `no timestamp and signer certificate expired` afterwards. The pipeline timestamps everything it signs (`release-signer` verifies it in stage 60), so a pipeline file always carries one.

Revocation: no online check (the chain is built with `CERT_CHAIN_CACHE_ONLY_URL_RETRIEVAL` and no revocation flag, `plugin_signature.cpp`; `WinVerifyTrust` is not called, section 4), because short-lived certificates make it a failure mode of its own at game boot. A timestamped signature from a compromised day would stay valid forever, so the runtime ships a compiled-in denylist, changed only by a runtime release, with three entry kinds: a leaf serial; a signing-time interval (`genTime` from, until) for the profile, refusing everything stamped in a compromised window whatever the serial; a profile EKU (removed from the pin list and listed here so the reason line can say why). `ProductionPolicy` (`plugin_trust.cpp`) holds it; no entry today. A runtime that predates an entry cannot learn it: a plugin signed in the window stays loadable on older runtimes, and the release notes of the adding release say so.

Platform API: `CertGetCertificateChain` https://learn.microsoft.com/en-us/windows/win32/api/wincrypt/nf-wincrypt-certgetcertificatechain.

## 3. The mode of a run
The command line sets the mode: `-require-signed-plugins` makes the run `signed-only`; without it the run is `unsigned-allowed`. `PreflightRuntimeBootstrap` (`src/runtime/lifecycle/boot.cpp`) calls `nevr_plugin_trust::ApplyCommandLine(GetCommandLineW(), GetCommandLineA())` once, before the first original `PreprocessCommandLine` call, which is before the early plugin pass (N146). The early pass, the normal pass and the late-load filter all read `nevr_plugin_trust::ActiveMode()`, so they share one mode.

Any token the game would read as the argument counts. The command line is read two ways, the game's tokenizer over `GetCommandLineA()` (leading `-`, `+` and 0x96 skipped, A-Z lower-cased; `src/runtime/lifecycle/cmdline_strip.h`) and `CommandLineToArgvW` over `GetCommandLineW()`; `signed-only` wins if either finds the argument. If the line cannot be read or converted, or reading throws, the run is `signed-only` and the mode line says `source=command line unreadable` or `source=command line read failed` at Warning. The argument is registered with the game's parser (`cli.cpp`), because the game rejects a token with no syntax entry, and listed in the README.

No config key and no environment variable sets the mode: `config.yaml` is data a plugin or an installer can write, and the environment is inherited from whatever started the game; the command line is the one input a player types.

The log states the mode: one line per run from whichever plugin pass comes first, also when no plugin is configured: `[NEVR.PLUGIN] plugin trust: mode=<signed-only|unsigned-allowed> source=<default|-require-signed-plugins|command line unreadable> build=<release|dev> literal="NEVR-PLUGIN-TRUST <build>"`. A player's log shows whether signatures were enforced.

Testing a plugin's signed-only behaviour needs no special build: start any build with `-require-signed-plugins`.

The literal names the build, not the run. Every build embeds `\0NEVR-PLUGIN-TRUST <build>\0` with `<build>` `release` or `dev` (`kModeArray`, `src/runtime/ext/plugin_trust.cpp`); the log line, not the literal, says which mode a run had. `-DNEVR_ALLOW_UNSIGNED_PLUGINS=ON` (preset `mingw-plugin-dev`, which inherits `mingw-release`; `mingw-scenario` sets it too) makes the DLL say `dev`. `tools/package_release.py` requires exactly one such literal in the packaged `nevr-runtime.dll`, saying `release`, and refuses a `BugSplat64.dll` that carries one (the plugin loader is the runtime's, not the host's); it fails the package otherwise (`tools/tests/test_package_release.py`). The identity literal `\0NEVR-BUILD <version> <commit40>\0` is a cross-repo contract (rule 2.3, `release-signer/config/sources.yml`) and gets no new field; the literal is not the login's `nevr_identity` JSON (N112).

The dev build does not change how a run checks plugins; it is the build ADR 0012 relaxes other checks for, and the packaging check keeps it out of a release.

There is no signing route for a developer's local build: the project issues no development certificate.

Moved: `docs/audits/2026-11-27-winverifytrust-under-wine.md`.

## 4. WinVerifyTrust under Wine and Proton
Measured (wine-11.19; method and cases in the moved audit): under Wine, `WinVerifyTrust` returning 0 proves only that the digest matches a well-formed signature; it also returns 0 for a signature from a root nobody trusts. So the verifier does not call it (#744, 046074400): it reads the Authenticode `SignedData` itself and compares the signed digest with the file's (`Reason::DigestMismatch`), and root, EKU, status and denylist are decided by the runtime's own chain build. Wine does not populate counter-signers, so the runtime reads the timestamp itself (`CryptQueryObject` with `CERT_QUERY_CONTENT_FLAG_PKCS7_SIGNED_EMBED`, then `CryptMsgGetParam(CMSG_SIGNER_UNAUTH_ATTR_PARAM)` returned attribute `1.3.6.1.4.1.311.3.3.1`) and parses the token (`plugin_signature.cpp`). Embedded signatures only: a file with no embedded signature is refused (`Unsigned`) before any chain work, so a catalog signature is not accepted on native Windows. One code path serves native Windows and Wine; the Platform Trust List is not relied on.

Not shown: Proton (no Proton install was run; Proton ships Wine's crypt32 and wintrust, so the Wine result is expected, and the section 5 test runs against it when a prefix is available) and native Windows (the `just test-winvm` rig).

## 5. Tests
Acceptance: GTest under Wine (`src/runtime/tests/test_plugin_signature.cpp`, `test_plugin_tree.cpp`, `test_plugin_trust.cpp`, `test_behavioral.cpp`) has a row for every Decision item and each refusal reason, and the real signed v5.4.3 `BugSplat64.dll` (`RealSigned.*`, fed by `tools/fetch_real_signed_dll.py` through `just test-auth-unit`) is accepted by the production pins. Tests pin a test root and never the Microsoft one; one test pins the Microsoft root constant by hash.

Moved: `docs/reference/plugin-signature-mutants.md`.

Integration: a game copy with one signed fixture plugin and one unsigned, on the nested display; the run's log must contain the load line of the first and the refusal line of the second, and the login's `nevr_plugins` must list the second as failed.

Release contract: the packaging check for the `NEVR-PLUGIN-TRUST` literal (section 3), and the legacy targets (`gamepatcheslegacy`, `gameserverlegacy`) absent from release inputs (`package_release.py` input, `sources.yml`). `just test-winvm` runs the GTest on native Windows as the second platform. The rule is N147 (`docs/standards/n-rules.md`).

Each plugin that must keep working once the default flips is added to `release-signer/config/sources.yml` as a source (repo, workflow, start commit, exact file set; POLICY.md rules 1.2 and 3.3), so its release DLLs come out of the same pipeline. One release-signer PR per plugin repo; each plugin repo's workflow must produce the build attestation the signer demands. Order: signed plugin releases exist before the default flips.

A community plugin release that did not pass through `release-signer` is refused in a signed-only run like any unsigned DLL. Approved community releases must go through `release-signer` before publishing; how that join works is open, settled outside this repository.

A refusal shows the player one dialog per run, on a client with graphics only, after the log line and the manifest entry are written, naming each refused file (text in `plugin_refusal_notice.h`). It runs on its own thread so boot does not block. A refusal after `LoadPlugins` finished (a late load, N147) shows the dialog itself (`RecordLateRefusal`), so none falls in a gap. The log line, not the dialog, carries the exact reason (`unsigned`, `other signer`, `denylisted`, or the chain status in hex). On a dedicated server there is no dialog; the refusal line and the manifest entry are the record, and a `required` plugin ends the run through the existing path.

- One more pinned artifact in the binary (the root certificate), a second embedded literal (`NEVR-PLUGIN-TRUST`), and a dependency of the runtime's release on the profile EKU, which a recreated signing profile would change.
- Plugin authors keep the drop-a-DLL workflow on a release runtime; `-require-signed-plugins` lets them check the signed-only behaviour.
- A default run does not enforce the gate: the protection of the threat model (a DLL handed around between players) applies only to a run that asks for it, until the default flips.
- A stolen signing profile is the single point of trust, as it already is for `BugSplat64.dll`; the denylist is the response, and it moves at the speed of a runtime release.

Open: revocation beyond the compiled-in denylist is not checked; the denylist is enough for v5.5.0. Revisit when a signing profile is compromised, or when the signer signs releases for more than five repositories (third-party plugins in volume), whichever comes first.

Open: whether a client without a desktop (Wine without a display) skips the refusal dialog.
