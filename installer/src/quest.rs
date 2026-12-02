//! The Quest plan (ADR 0023, section 3): what to do to a headset, as data, from the release and what was observed; and
//! its execution over a `Device`. The plan never uninstalls without consent and never claims a signer it could not read.

use crate::artifact;
use crate::device::{run_with_timeout, Device};
use crate::error::{Error, Result};
use crate::log::Log;
use crate::manifest::{self, Android, Artifact};
use serde_json::{json, Value};
use std::collections::BTreeSet;
use std::path::{Path, PathBuf};
use std::time::Duration;

pub const PACKAGE: &str = "com.readyatdawn.r15";
/// Where game data goes (ADR 0013: no storage permission needed; where the community installers already put it).
pub const MEDIA_ROOT: &str = "/sdcard/Android/media/com.readyatdawn.r15/files";
/// Where this tree's earlier scripts wrote it.
pub const LEGACY_ROOT: &str = "/sdcard/readyatdawn";
const REMOTE_ZIP: &str = "/data/local/tmp/_nevr_data.zip";
const PLATFORM: &str = "android-arm64";
/// The `trust` field on every record written for a run that installs a local APK no manifest names (ADR 0023, 3a).
pub const DEV_TRUST: &str = "unverified dev artifact";

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Installed {
    pub version_code: u64,
    /// SHA-256 digests of the signing certificates; `None` when the backend cannot read them (adb).
    pub signers: Option<Vec<String>>,
}

#[derive(Debug, Clone, Copy, Default, PartialEq, Eq)]
pub struct DataRoots {
    pub legacy: bool,
    pub media: bool,
}

#[derive(Debug, Clone, Default)]
pub struct Observed {
    pub installed: Option<Installed>,
    /// `None`: not observed (no device).
    pub data: Option<DataRoots>,
    /// Free space on the headset, in KiB. `None`: not observed (no device).
    pub free: Option<FreeSpace>,
}

/// `df -Pk` of the two places the game data passes through; `None` for one that could not be read.
#[derive(Debug, Clone, Copy, Default, PartialEq, Eq)]
pub struct FreeSpace {
    pub sdcard_kb: Option<u64>,
    pub tmp_kb: Option<u64>,
}

/// The game data is downloaded to the host, pushed to `/data/local/tmp` and unpacked under `/sdcard`: a plan that
/// downloads it needs this much free in both (2.2 GiB, the figure the shell installer used).
pub const MIN_FREE_KB: u64 = 2_306_867;

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Outcome {
    Proceed,
    Unchanged,
    NeedsUser,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub enum Step {
    FetchApk,
    CheckApk,
    Uninstall,
    InstallApk { replace: bool },
    FetchData,
    ExtractData,
    VerifyInstalled,
}

impl Step {
    pub fn name(&self) -> &'static str {
        match self {
            Step::FetchApk => "fetch-apk",
            Step::CheckApk => "check-apk",
            Step::Uninstall => "uninstall",
            Step::InstallApk { replace: true } => "install-apk-replace",
            Step::InstallApk { replace: false } => "install-apk",
            Step::FetchData => "fetch-data",
            Step::ExtractData => "extract-data",
            Step::VerifyInstalled => "verify-installed",
        }
    }
}

#[derive(Debug, Clone)]
pub struct Plan {
    pub outcome: Outcome,
    pub decision: String,
    pub reasons: Vec<String>,
    pub steps: Vec<Step>,
    pub apk: Option<Artifact>,
    pub data: Option<Artifact>,
    /// What an uninstall deletes, listed when one is part of or asked for by the plan.
    pub consequences: Vec<String>,
    pub game_data: String,
    pub signer: String,
    /// The local APK this plan installs in place of the manifest's, when one was given (`--artifact-dir`).
    pub dev_artifact: Option<PathBuf>,
}

impl Plan {
    pub fn to_json(&self) -> Value {
        json!({
            "outcome": match self.outcome { Outcome::Proceed => "proceed", Outcome::Unchanged => "unchanged", Outcome::NeedsUser => "needs-user" },
            "decision": self.decision,
            "reasons": self.reasons,
            "steps": self.steps.iter().map(Step::name).collect::<Vec<_>>(),
            "apk": self.apk.as_ref().map(|a| json!({"path": a.path, "size": a.size, "sha256": a.sha256, "version_code": a.android.as_ref().map(|x| x.version_code)})),
            "game_data_artifact": self.data.as_ref().map(|a| json!({"path": a.path, "size": a.size, "sha256": a.sha256})),
            "uninstall_deletes": self.consequences,
            "game_data": self.game_data,
            "signer": self.signer,
            "dev_artifact": self.dev_artifact.as_ref().map(|p| p.display().to_string()),
        })
    }
}

fn consequences() -> Vec<String> {
    vec![
        format!("/data/data/{PACKAGE} (the app's private data)"),
        format!("/sdcard/Android/data/{PACKAGE} (settings and saves kept by the game)"),
        format!("the OBB of {PACKAGE}"),
        format!("{MEDIA_ROOT} may go with it; whether it survives was not measured (#965)"),
    ]
}

/// The Quest plan. `consent_uninstall` is the player's explicit agreement to remove a differently signed install.
pub fn plan(m: &Value, version: &str, obs: &Observed, consent_uninstall: bool) -> Plan {
    plan_with(m, version, obs, consent_uninstall, None)
}

/// The Quest APK kind the manifest lists for the combat build (the reference repack, docs/adr/0047).
pub const COMBAT_APK_KIND: &str = "quest-apk";

/// The APK kind installed by default: the arena build (docs/adr/0047).
pub const ARENA_APK_KIND: &str = "quest-apk-arena";

/// A local APK (section 3a of the ADR): its file, sha256 (checked against its sidecar) and what `aapt2` and `apksigner`
/// read from it. Nothing in it is signed by the project.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct DevApk {
    pub path: PathBuf,
    pub size: u64,
    pub sha256: String,
    pub android: Android,
}

/// The Quest plan, with `dev` standing in for the manifest's APK entry. The game data still comes from `m`. The APK is the
/// arena build (`ARENA_APK_KIND`); the combat build is asked for through `plan_for_kind`.
pub fn plan_with(m: &Value, version: &str, obs: &Observed, consent_uninstall: bool, dev: Option<&DevApk>) -> Plan {
    plan_for_kind(m, version, obs, consent_uninstall, dev, ARENA_APK_KIND)
}

/// The Quest plan for the manifest entry of kind `apk_kind` (`ARENA_APK_KIND` or `COMBAT_APK_KIND`). A release that lists no
/// artifact of that kind is refused by name: the plan never falls back to the other kind.
pub fn plan_for_kind(m: &Value, version: &str, obs: &Observed, consent_uninstall: bool, dev: Option<&DevApk>, apk_kind: &str) -> Plan {
    let mut p = Plan {
        outcome: Outcome::Proceed,
        decision: String::new(),
        reasons: vec![],
        steps: vec![],
        apk: None,
        data: None,
        consequences: vec![],
        game_data: String::new(),
        signer: String::new(),
        dev_artifact: dev.map(|d| d.path.clone()),
    };
    let refuse = |mut p: Plan, why: String| {
        p.outcome = Outcome::Unchanged;
        p.decision = "refused".into();
        p.reasons.push(why);
        p
    };
    let (apk, android) = match dev {
        Some(d) => {
            let file = d.path.file_name().map(|n| n.to_string_lossy().into_owned()).unwrap_or_else(|| "quest.apk".into());
            let art = Artifact { kind: "quest-apk".into(), platform: Some(PLATFORM.into()), path: file, size: d.size, sha256: d.sha256.clone(), android: Some(d.android.clone()), game_data: None, content_pack: None, contents: vec![] };
            (art, d.android.clone())
        }
        None => {
            let apk = match manifest::find(m, version, apk_kind, Some(PLATFORM)) {
                Ok(a) => a,
                Err(e) => return refuse(p, e.msg),
            };
            let android = match &apk.android {
                Some(a) if a.package == PACKAGE => a.clone(),
                Some(a) => return refuse(p, format!("the {apk_kind} is for package {}, not {PACKAGE}", a.package)),
                None => return refuse(p, format!("the {apk_kind} entry has no android object")),
            };
            if android.signer_cert_sha256.is_empty() {
                return refuse(p, format!("the {apk_kind} entry has no signer_cert_sha256: nothing to check the signer against"));
            }
            (apk, android)
        }
    };
    p.apk = Some(apk);
    p.signer = match &obs.installed {
        None => "no package installed".into(),
        Some(Installed { signers: Some(s), .. }) => format!("installed signer(s) {}", s.join(",")),
        Some(Installed { signers: None, .. }) => "unknown-until-install".into(),
    };

    // The APK.
    let mut needs_user = false;
    let mut apk_steps: Vec<Step> = vec![];
    match &obs.installed {
        None => {
            p.decision = "install".into();
            apk_steps = vec![Step::FetchApk, Step::CheckApk, Step::InstallApk { replace: false }];
        }
        Some(inst) => {
            let want: BTreeSet<&String> = android.signer_cert_sha256.iter().collect();
            let same_signer = match &inst.signers {
                Some(s) => Some(s.iter().collect::<BTreeSet<_>>() == want),
                None => None,
            };
            if same_signer == Some(false) {
                p.consequences = consequences();
                if consent_uninstall {
                    p.decision = "reinstall-after-uninstall".into();
                    apk_steps = vec![Step::FetchApk, Step::CheckApk, Step::Uninstall, Step::InstallApk { replace: false }];
                } else {
                    p.decision = "signer-mismatch".into();
                    p.reasons.push("the installed package is signed differently and cannot be updated in place; removing it deletes the items listed in uninstall_deletes. Re-run with consent to allow it".into());
                    needs_user = true;
                }
            } else if inst.version_code > android.version_code {
                p.decision = "downgrade-refused".into();
                p.reasons.push(format!("installed versionCode {} is above the release's {}; Android cannot downgrade", inst.version_code, android.version_code));
                needs_user = true;
            } else if inst.version_code == android.version_code {
                p.decision = "apk-current".into();
            } else {
                p.decision = "update".into();
                apk_steps = vec![Step::FetchApk, Step::CheckApk, Step::InstallApk { replace: true }];
            }
        }
    }

    // The game data: present in either root counts as present.
    let data_present = obs.data.map(|d| d.legacy || d.media);
    p.game_data = match obs.data {
        None => "presence not observed".into(),
        Some(d) if d.legacy || d.media => format!("present in {}", [(d.media, MEDIA_ROOT), (d.legacy, LEGACY_ROOT)].iter().filter(|x| x.0).map(|x| x.1).collect::<Vec<_>>().join(" and ")),
        Some(_) => "absent".into(),
    };
    let mut data_steps: Vec<Step> = vec![];
    if data_present != Some(true) {
        match manifest::find(m, version, "game-data", Some(PLATFORM)) {
            Ok(a) => {
                p.game_data = format!("{}; the release lists {} ({} bytes), extracted under {MEDIA_ROOT}", p.game_data, a.path, a.size);
                p.data = Some(a);
                data_steps = vec![Step::FetchData, Step::ExtractData];
            }
            Err(_) => {
                p.game_data = format!("{}; game-data: none in release {version}", p.game_data);
                p.reasons.push(format!("the game data is not on the device and release {version} lists no game-data artifact"));
                needs_user = true;
            }
        }
    }

    if !data_steps.is_empty() {
        if let Some(f) = obs.free {
            for (what, kb) in [("/sdcard", f.sdcard_kb), ("/data/local/tmp", f.tmp_kb)] {
                match kb {
                    None => return refuse(p, format!("the free space on {what} could not be read; the game data needs {MIN_FREE_KB} KiB free there")),
                    Some(kb) if kb < MIN_FREE_KB => return refuse(p, format!("{what} has {kb} KiB free, need {MIN_FREE_KB} KiB for the game data")),
                    Some(_) => {}
                }
            }
        }
    }

    if needs_user {
        p.outcome = Outcome::NeedsUser;
        return p;
    }
    p.steps = apk_steps;
    p.steps.extend(data_steps);
    if p.steps.is_empty() {
        p.outcome = Outcome::Unchanged;
        p.decision = "unchanged".into();
        p.reasons.push("the package is current and the game data is present".into());
    } else {
        p.steps.push(Step::VerifyInstalled);
    }
    p
}

/// `package: name='x' versionCode='N' ...` from `aapt2 dump badging`.
pub fn parse_badging(text: &str) -> Option<(String, u64)> {
    let line = text.lines().find(|l| l.starts_with("package: "))?;
    let field = |key: &str| -> Option<String> {
        let tag = format!("{key}='");
        let start = line.find(&tag)? + tag.len();
        Some(line[start..].split('\'').next()?.to_string())
    };
    Some((field("name")?, field("versionCode")?.parse().ok()?))
}

/// The distinct `certificate SHA-256 digest:` values of `apksigner verify --print-certs`.
pub fn parse_certs(text: &str) -> Vec<String> {
    let mut v: Vec<String> = text
        .lines()
        .filter_map(|l| l.split("certificate SHA-256 digest: ").nth(1))
        .map(|d| d.trim().to_string())
        .filter(|d| crate::util::is_sha256_hex(d))
        .collect();
    v.sort();
    v.dedup();
    v
}

/// What the host's `aapt2` and `apksigner` read from an APK: package, versionCode, and the signing certificates' digests.
pub fn inspect_apk(apk: &Path) -> Result<(String, u64, Vec<String>)> {
    let p = apk.to_string_lossy();
    let badging = run_with_timeout("aapt2", &["dump", "badging", &p], Duration::from_secs(120)).map_err(|e| Error::new(8, e))?;
    if badging.code != 0 {
        return Err(Error::new(8, format!("aapt2 could not read {p}")));
    }
    let (pkg, code) = parse_badging(&badging.text).ok_or_else(|| Error::new(8, "aapt2 printed no package line"))?;
    let certs = run_with_timeout("apksigner", &["verify", "--print-certs", &p], Duration::from_secs(120)).map_err(|e| Error::new(8, e))?;
    if certs.code != 0 {
        return Err(Error::new(8, format!("apksigner does not accept {p}")));
    }
    let digests = parse_certs(&certs.text);
    if digests.is_empty() {
        return Err(Error::new(8, "apksigner printed no signing certificate"));
    }
    Ok((pkg, code, digests))
}

/// The APK itself against the manifest's `android` object, before install (host-side `aapt2` and `apksigner`).
pub fn check_apk(apk: &Path, want: &Android) -> Result<Vec<String>> {
    let (pkg, code, digests) = inspect_apk(apk)?;
    if pkg != want.package {
        return Err(Error::new(8, format!("the APK package is '{pkg}', the manifest says '{}'", want.package)));
    }
    if code != want.version_code {
        return Err(Error::new(8, format!("the APK versionCode is '{code}', the manifest says '{}'", want.version_code)));
    }
    if let Some(d) = digests.iter().find(|d| !want.signer_cert_sha256.contains(d)) {
        return Err(Error::new(8, format!("the APK is signed by {d}, which the manifest does not list")));
    }
    Ok(digests)
}

/// Reads the local tester APK in `dir` (section 3a): exactly one `.apk`, its sha256 sidecar, and its own facts. Every
/// check that can be made without the manifest is made here; none of them makes the file trusted.
pub fn read_dev_apk(dir: &Path) -> Result<DevApk> {
    let entries = std::fs::read_dir(dir).map_err(|e| Error::new(8, format!("{}: {e}", dir.display())))?;
    let mut apks: Vec<PathBuf> = entries.flatten().map(|e| e.path()).filter(|p| p.is_file() && p.extension().is_some_and(|x| x.eq_ignore_ascii_case("apk"))).collect();
    apks.sort();
    if apks.len() != 1 {
        return Err(Error::new(8, format!("{} must hold exactly one .apk (found {})", dir.display(), apks.len())));
    }
    let path = apks.remove(0);
    let name = path.file_name().map(|n| n.to_string_lossy().into_owned()).unwrap_or_default();
    let first_hash = |text: &str| text.split_whitespace().next().filter(|h| crate::util::is_sha256_hex(h)).map(str::to_string);
    let sidecar = std::fs::read_to_string(dir.join(format!("{name}.sha256"))).ok().and_then(|t| first_hash(&t)).or_else(|| {
        let sums = std::fs::read_to_string(dir.join("SHA256SUMS")).ok()?;
        let lines: Vec<&str> = sums.lines().filter(|l| l.split_whitespace().nth(1).map(|n| n.trim_start_matches('*')) == Some(name.as_str())).collect();
        if lines.len() == 1 { first_hash(lines[0]) } else { None }
    });
    let want = sidecar.ok_or_else(|| Error::new(8, format!("no sidecar for {name}: expected {name}.sha256 or exactly one line for it in SHA256SUMS")))?;
    let (size, sha) = crate::fetch::sha256_file(&path).map_err(|e| Error::new(8, format!("{}: {e}", path.display())))?;
    if sha != want {
        return Err(Error::new(8, format!("sha256 of {name} is {sha}, its sidecar says {want}")));
    }
    let (package, version_code, signers) = inspect_apk(&path)?;
    if package != PACKAGE {
        return Err(Error::new(8, format!("{name} is package '{package}', not {PACKAGE}")));
    }
    Ok(DevApk { path, size, sha256: sha, android: Android { package, version_code, signer_cert_sha256: signers } })
}

fn sh_quote(s: &str) -> String {
    format!("'{}'", s.replace('\'', "'\\''"))
}

/// Reads the headset: the package, the free space, and which roots hold every `contents` path of `data` at its size.
pub fn observe(dev: &dyn Device, data: Option<&Artifact>, log: &Log) -> Result<Observed> {
    let io = |e: String| Error::new(9, e);
    let pm = dev.shell(&format!("pm path {PACKAGE}"), 30).map_err(io)?;
    let installed = if pm.code == 0 && pm.text.contains("package:") {
        let d = dev.shell(&format!("dumpsys package {PACKAGE}"), 30).map_err(io)?;
        let code = d.text.lines().find_map(|l| l.trim().strip_prefix("versionCode=")).and_then(|r| r.split_whitespace().next()).and_then(|n| n.parse::<u64>().ok());
        Some(Installed { version_code: code.ok_or_else(|| Error::new(9, "dumpsys printed no versionCode for the installed package"))?, signers: None })
    } else if pm.code == 0 || pm.text.trim().is_empty() {
        None
    } else {
        return Err(Error::new(9, format!("package check failed (exit {}): {}", pm.code, pm.text.trim())));
    };
    let mut facts = json!({"serial_fp": dev.fingerprint(), "package": installed.as_ref().map(|i| json!({"version_code": i.version_code, "signers": "unknown-until-install"}))});
    for (key, prop) in [("model", "ro.product.model"), ("android_sdk", "ro.build.version.sdk")] {
        if let Ok(o) = dev.shell(&format!("getprop {prop}"), 30) {
            facts[key] = json!(o.text.trim());
        }
    }
    let mut free = [None, None];
    for (i, (key, path)) in [("free_kb_sdcard", "/sdcard"), ("free_kb_tmp", "/data/local/tmp")].into_iter().enumerate() {
        let o = dev.shell(&format!("df -Pk {path}"), 30).map_err(io)?;
        free[i] = o.text.lines().nth(1).and_then(|l| l.split_whitespace().nth(3)).and_then(|n| n.parse::<u64>().ok());
        facts[key] = json!(free[i]);
    }
    let roots = match data {
        Some(a) => Some(DataRoots { media: roots_hold(dev, MEDIA_ROOT, a)?, legacy: roots_hold(dev, LEGACY_ROOT, a)? }),
        None => None,
    };
    facts["data_present"] = json!(roots.map(|r| json!({"media": r.media, "legacy": r.legacy})));
    log.info("device", 9, facts)?;
    Ok(Observed { installed, data: roots, free: Some(FreeSpace { sdcard_kb: free[0], tmp_kb: free[1] }) })
}

/// Whether every `contents` path of `data` exists under `root` with the listed size.
pub fn roots_hold(dev: &dyn Device, root: &str, data: &Artifact) -> Result<bool> {
    if data.contents.is_empty() {
        return Ok(false);
    }
    let list: Vec<String> = data.contents.iter().map(|c| sh_quote(&format!("{root}/{}", c.path))).collect();
    let o = dev.shell(&format!("for f in {}; do stat -c '%n %s' \"$f\" 2>/dev/null; done", list.join(" ")), 120).map_err(|e| Error::new(9, e))?;
    let found: Vec<(&str, u64)> = o.text.lines().filter_map(|l| l.rsplit_once(' ')).filter_map(|(n, s)| Some((n, s.trim().parse().ok()?))).collect();
    Ok(data.contents.iter().all(|c| found.iter().any(|(n, s)| *n == format!("{root}/{}", c.path) && *s == c.size)))
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct End {
    pub state: &'static str,
    pub reason: String,
}

pub struct RunOpts<'a> {
    pub work_dir: PathBuf,
    pub base: &'a str,
    pub consent_uninstall: bool,
}

/// Adds the dev-artifact `trust` field to a record's fields when the run installs a local APK.
pub fn with_trust(mut fields: Value, dev: bool) -> Value {
    if dev {
        fields["trust"] = json!(DEV_TRUST);
    }
    fields
}

fn step_log(log: &Log, step: &Step, ok: bool, reason: &str, started: u64, dev: bool) -> Result<()> {
    log.event(if ok { "INFO" } else { "ERROR" }, "step_end", 9, with_trust(json!({"step_id": step.name(), "ok": ok, "reason": reason, "step_ms": log.elapsed_ms() - started}), dev))
}

/// A log line that cannot be written. While nothing on the headset has changed it is the run's error, as everywhere (the run is
/// `unchanged`). Once the package or the data has changed it is not: the state is the headset's, so the failure is kept to be said in
/// the end's reason and the run goes on (ADR 0023 section 5: `unchanged` only when the log could say so; the PC path does the same,
/// `Session::end_after_change`).
fn after_change(changed: bool, written: Result<()>, lost: &mut Option<String>) -> Result<()> {
    match written {
        Err(e) if changed => {
            lost.get_or_insert_with(|| e.to_string());
            Ok(())
        }
        other => other,
    }
}

/// The end's reason with the log failure, when a line was lost after the headset changed.
fn with_lost_log(reason: String, lost: &Option<String>) -> String {
    match lost {
        Some(l) if reason.is_empty() => format!("the log could not record a step: {l}"),
        Some(l) => format!("{reason}; and the log could not record a step: {l}"),
        None => reason,
    }
}

/// Runs a `Proceed` plan against the headset. Every step is logged; a failure after nothing was changed is `unchanged`,
/// a failure after the package changed is `needs-user` with the reason (the next run starts from the plan again).
pub fn execute(dev: &dyn Device, m: &Value, version: &str, plan: &Plan, opts: &RunOpts, log: &Log) -> Result<End> {
    let mut apk_path: Option<PathBuf> = None;
    let mut data_zip: Option<PathBuf> = None;
    let mut changed = false;
    let mut lost: Option<String> = None;
    let fail = |changed: bool, why: String, lost: &Option<String>| -> Result<End> { Ok(End { state: if changed { "needs-user" } else { "unchanged" }, reason: with_lost_log(why, lost) }) };
    std::fs::create_dir_all(&opts.work_dir).map_err(|e| Error::new(9, format!("{}: {e}", opts.work_dir.display())))?;
    let is_dev = plan.dev_artifact.is_some();
    for step in &plan.steps {
        let t0 = log.elapsed_ms();
        after_change(changed, log.info("step_start", 9, with_trust(json!({"step_id": step.name()}), is_dev)), &mut lost)?;
        let res: std::result::Result<(), String> = (|| match step {
            Step::FetchApk if plan.dev_artifact.is_some() => {
                // The local file is used where it is; it is hashed again so a change after the checks is refused.
                let a = plan.apk.as_ref().expect("apk in plan");
                let path = plan.dev_artifact.as_ref().expect("checked by the guard");
                let (_, sha) = crate::fetch::sha256_file(path).map_err(|e| format!("{}: {e}", path.display()))?;
                if sha != a.sha256 {
                    return Err(format!("{} changed after it was checked (sha256 {sha}, checked {})", path.display(), a.sha256));
                }
                log.info("artifact_use", 8, with_trust(json!({"kind": "quest-apk", "path": path.display().to_string(), "sha256": sha, "ok": true}), true)).map_err(|e| e.to_string())?;
                apk_path = Some(path.clone());
                Ok(())
            }
            Step::FetchApk => {
                let a = plan.apk.as_ref().expect("apk in plan");
                let out = opts.work_dir.join(a.path.rsplit('/').next().unwrap_or("quest.apk"));
                let url = format!("{}/{}", opts.base, a.path);
                let f = artifact::download(&url, a, &out).map_err(|e| e.to_string())?;
                log.info("artifact_fetch", 8, json!({"kind": a.kind, "url": url, "size": a.size, "bytes": f.bytes, "sha256": f.sha256, "ok": true, "resumed_from": f.resumed_from})).map_err(|e| e.to_string())?;
                apk_path = Some(out);
                Ok(())
            }
            Step::CheckApk => {
                let a = plan.apk.as_ref().and_then(|a| a.android.as_ref()).expect("android in plan");
                let fetched = apk_path.as_ref().expect("fetched");
                // A local APK (`--artifact-dir`) is the developer's own file: only a download is deleted when its check fails.
                let digests = check_apk(fetched, a).map_err(|e| if plan.dev_artifact.is_some() { e } else { artifact::discard_on_error(fetched, e) }.to_string())?;
                log.info("verify_installed", 8, json!({"ok": true, "what": "apk", "expected": {"package": a.package, "version_code": a.version_code}, "observed": {"signers": digests}})).map_err(|e| e.to_string())?;
                Ok(())
            }
            Step::Uninstall => {
                log.info("consent", 9, json!({"what": "uninstall", "given": opts.consent_uninstall})).map_err(|e| e.to_string())?;
                let o = dev.uninstall(PACKAGE)?;
                changed = true;
                if o.code != 0 || !o.text.contains("Success") {
                    return Err(format!("uninstall of {PACKAGE} failed: {}", o.text.trim()));
                }
                Ok(())
            }
            Step::InstallApk { replace } => {
                let apk = apk_path.as_ref().expect("fetched");
                let o = dev.install(apk, *replace)?;
                if o.text.contains("INSTALL_FAILED_UPDATE_INCOMPATIBLE") {
                    log.info("consent", 9, json!({"what": "uninstall", "given": opts.consent_uninstall})).map_err(|e| e.to_string())?;
                    if !opts.consent_uninstall {
                        return Err("INSTALL_FAILED_UPDATE_INCOMPATIBLE: the installed package is signed differently; re-run with consent to uninstall it (this deletes the app data listed by the plan)".into());
                    }
                    let u = dev.uninstall(PACKAGE)?;
                    changed = true;
                    if u.code != 0 || !u.text.contains("Success") {
                        return Err(format!("uninstall of {PACKAGE} failed: {}", u.text.trim()));
                    }
                    let again = dev.install(apk, false)?;
                    if again.code != 0 || !again.text.contains("Success") {
                        return Err(format!("install after uninstall failed: {}", again.text.trim()));
                    }
                } else if o.code != 0 || !o.text.contains("Success") {
                    return Err(format!("adb install failed (exit {}): {}", o.code, o.text.trim()));
                }
                changed = true;
                Ok(())
            }
            Step::FetchData => {
                let a = plan.data.as_ref().expect("data in plan");
                let out = opts.work_dir.join(a.path.rsplit('/').next().unwrap_or("data.zip"));
                let url = format!("{}/{}", opts.base, a.path);
                let f = artifact::download(&url, a, &out).map_err(|e| e.to_string())?;
                log.info("artifact_fetch", 8, json!({"kind": "game-data", "url": url, "size": a.size, "bytes": f.bytes, "sha256": f.sha256, "ok": true, "resumed_from": f.resumed_from})).map_err(|e| e.to_string())?;
                artifact::verify_zip(&out, a, true).map_err(|e| artifact::discard_on_error(&out, e).to_string())?;
                data_zip = Some(out);
                Ok(())
            }
            Step::ExtractData => {
                let zip = data_zip.as_ref().expect("fetched");
                // A push that fails part way leaves a partial copy of the zip: it is removed on every path.
                let pushed = dev.push(zip, REMOTE_ZIP);
                if !matches!(&pushed, Ok(o) if o.code == 0) {
                    let _ = dev.shell(&format!("rm -f {}", sh_quote(REMOTE_ZIP)), 60);
                    let o = pushed?;
                    return Err(format!("adb push failed: {}", o.text.trim()));
                }
                let x = dev.shell(&format!("mkdir -p {r} && cd {r} && unzip -o {z}", r = sh_quote(MEDIA_ROOT), z = sh_quote(REMOTE_ZIP)), 900);
                let _ = dev.shell(&format!("rm -f {}", sh_quote(REMOTE_ZIP)), 60);
                changed = true;
                let x = x?;
                if x.code != 0 {
                    return Err(format!("unzip on the headset failed (partial files may remain in {MEDIA_ROOT}): {}", x.text.trim()));
                }
                Ok(())
            }
            Step::VerifyInstalled => {
                let after = observe(dev, plan.data.as_ref().or(None), log).map_err(|e| e.to_string())?;
                let apk = plan.apk.as_ref().and_then(|a| a.android.as_ref()).expect("android");
                let inst = after.installed.ok_or("the package is not installed after the install")?;
                if inst.version_code != apk.version_code && plan.steps.iter().any(|s| matches!(s, Step::InstallApk { .. })) {
                    return Err(format!("installed versionCode is {}, the manifest says {}", inst.version_code, apk.version_code));
                }
                if plan.data.is_some() && after.data.map(|d| d.media) != Some(true) {
                    return Err(format!("game data under {MEDIA_ROOT} does not match the manifest's contents"));
                }
                log.info("verify_installed", 10, json!({"ok": true, "expected": {"version_code": apk.version_code}, "observed": {"version_code": inst.version_code, "data_media_root": after.data.map(|d| d.media)}})).map_err(|e| e.to_string())?;
                Ok(())
            }
        })();
        match res {
            Ok(()) => after_change(changed, step_log(log, step, true, "", t0, is_dev), &mut lost)?,
            Err(why) => {
                after_change(changed, step_log(log, step, false, &why, t0, is_dev), &mut lost)?;
                return fail(changed, why, &lost);
            }
        }
    }
    let _ = m;
    let _ = version;
    Ok(End { state: "installed", reason: with_lost_log(String::new(), &lost) })
}

/// The first-launch witness (ADR 0013): the `data_check` line that says the game used the data it found.
pub fn launch_witness(log_text: &str) -> Option<&str> {
    log_text.lines().find(|l| l.contains("data_check") && l.contains("use"))
}
