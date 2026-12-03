//! The PC plan (ADR 0023, section 2): the semantics of `tools/package-release/install.ps1`, made data and tested, with the
//! layout of ADR 0012. The only files written beside `echovr.exe` are the host, `BugSplat64.dll`, and the core installer,
//! `install-nevr-runtime.exe`, which the host runs to fetch a runtime the root no longer has (ADR 0012, "A missing runtime is
//! fetched"); the runtime, the record and every set-aside file go to the nevr root. The game's own `BugSplat64.dll` is copied aside, never deleted; the runtime is
//! written before the host that loads it; every file is read back; any failure puts every changed file back, and the run
//! says `restored` only when that worked.

use crate::error::{Error, Result};
use crate::log::Log;
use crate::util::{now_utc, semver_cmp, sha256_hex};
use serde_json::{json, Value};
use std::collections::{BTreeMap, BTreeSet};
use std::fs;
use std::io::Write;
use std::path::{Path, PathBuf};

pub const HOST: &str = "BugSplat64.dll";
pub const RUNTIME: &str = "nevr-runtime.dll";
/// The core installer, copied from the package beside the host: a reset deletes the nevr root, and the host runs this file to
/// fetch the runtime again (ADR 0012).
pub const TOOL: &str = "install-nevr-runtime.exe";
pub const STATE_FILE: &str = "nevr-install.txt";
/// What this installer writes as `owner` in the record. Another installer that manages the same folder writes its own
/// name (the launcher writes `launcher`); a record with any other owner is not ours to change (#1285).
pub const OWNER: &str = "nevr-install";

/// The SHA-256 of the game's own `BugSplat64.dll` (build 34.4.631547.1, 630,288 bytes), so a copy can be checked by hand.
pub const VANILLA_HOST_SHA256: &str = "618e34d3bfde69846c0202d42951366bff5e03cd2885b6825f55e09fb2cf160b";

/// What to do when an uninstall finds no copy of the game's own `BugSplat64.dll`: the record says `original=unknown`
/// (the root was lost and the install adopted), or the copy is gone.
pub fn recovery_without_original() -> String {
    format!(
        "the game's own BugSplat64.dll was not kept: verify the game's files on the platform (Steam, Oculus) to restore it; if verification doesn't restore it, reinstall the game. The game's own file has SHA-256 {VANILLA_HOST_SHA256}; check a copy with sha256sum or Get-FileHash before using it"
    )
}

/// Where the plan reads and writes: `game` is the folder with `echovr.exe`, `root` the nevr root.
#[derive(Debug, Clone)]
pub struct Layout {
    pub game: PathBuf,
    pub root: PathBuf,
}

impl Layout {
    pub fn new(game: impl Into<PathBuf>, root: impl Into<PathBuf>) -> Layout {
        Layout { game: game.into(), root: root.into() }
    }
    /// The host, the one file the plan writes in the game folder.
    pub fn host(&self) -> PathBuf {
        self.game.join(HOST)
    }
    pub fn runtime(&self) -> PathBuf {
        self.root.join(RUNTIME)
    }
    /// The core installer beside the host, where the host's fetch of an absent runtime runs it from.
    pub fn tool(&self) -> PathBuf {
        self.game.join(TOOL)
    }
    /// Where the runtime loads plugins from (ADR 0012). The install makes it and puts nothing in it.
    pub fn plugins(&self) -> PathBuf {
        self.root.join("plugins")
    }
    /// An earlier layout put the runtime beside the game.
    pub fn legacy_runtime(&self) -> PathBuf {
        self.game.join(RUNTIME)
    }
    pub fn legacy_dbgcore(&self) -> PathBuf {
        self.game.join("dbgcore.dll")
    }
    /// An earlier installer kept its record beside the game.
    pub fn legacy_record(&self) -> PathBuf {
        self.game.join(STATE_FILE)
    }
    pub fn record(&self) -> PathBuf {
        self.root.join("installer").join(STATE_FILE)
    }
    /// Every file the plan sets aside lands here.
    pub fn aside_dir(&self) -> PathBuf {
        self.root.join("installer").join("aside")
    }
}

/// The files the plan installs, taken from the verified zip, and the release they belong to.
#[derive(Debug, Clone)]
pub struct Package {
    pub host: Vec<u8>,
    pub runtime: Vec<u8>,
    /// The core installer, when the package's manifest lists it; a package without it installs no copy beside the host.
    pub tool: Option<Vec<u8>>,
    pub version: String,
}

impl Package {
    pub fn host_sha(&self) -> String {
        sha256_hex(&self.host)
    }
    pub fn runtime_sha(&self) -> String {
        sha256_hex(&self.runtime)
    }
    pub fn tool_sha(&self) -> Option<String> {
        self.tool.as_deref().map(sha256_hex)
    }
}

/// `nevr-install.txt`: `key=value` lines, UTF-8 without a BOM.
#[derive(Debug, Clone, Default, PartialEq, Eq)]
pub struct Record {
    pub values: BTreeMap<String, String>,
}

/// What a record says; every key `uninstall` reads.
#[derive(Debug, Default)]
pub struct RecordFields<'a> {
    pub backup: &'a str,
    pub legacy: &'a str,
    pub runtime_aside: &'a str,
    pub runtime_legacy: &'a str,
    pub runtime_root: &'a str,
    pub game_dir: &'a str,
    pub release: &'a str,
    pub installed: &'a str,
    pub runtime: &'a str,
    /// The sha256 of the core installer this install put beside the host; empty when it put none.
    pub tool: &'a str,
    pub previous: Option<&'a str>,
    /// The game's own host was not kept (the install adopted a NEVR host with no record): writes `original=unknown`.
    pub original_unknown: bool,
}

impl Record {
    pub fn parse(text: &str) -> Record {
        let mut values = BTreeMap::new();
        for line in text.lines() {
            if let Some((k, v)) = line.split_once('=') {
                if !k.is_empty() && k.bytes().all(|b| b.is_ascii_lowercase() || b.is_ascii_digit() || b == b'_') {
                    values.insert(k.to_string(), v.to_string());
                }
            }
        }
        Record { values }
    }

    pub fn get(&self, k: &str) -> Option<&str> {
        self.values.get(k).map(String::as_str)
    }

    /// The record says the game's own `BugSplat64.dll` was not kept.
    pub fn original_unknown(&self) -> bool {
        self.get("original") == Some("unknown")
    }

    /// Every host hash this folder's installs put there: the recorded one and the earlier ones.
    pub fn known(&self) -> Vec<String> {
        let mut k = vec![self.get("installed_sha256").unwrap_or("").to_string()];
        if let Some(p) = self.get("previous_sha256").filter(|p| !p.is_empty()) {
            k.extend(p.split(',').map(str::to_string));
        }
        k
    }

    pub fn render(f: &RecordFields) -> String {
        let mut lines = vec![
            format!("backup={}", f.backup),
            format!("legacy={}", f.legacy),
            format!("runtime_aside={}", f.runtime_aside),
            format!("runtime_legacy={}", f.runtime_legacy),
            format!("runtime_root={}", f.runtime_root),
            format!("game_dir={}", f.game_dir),
            format!("release={}", f.release),
            format!("installed_sha256={}", f.installed),
            format!("runtime_sha256={}", f.runtime),
            format!("tool_sha256={}", f.tool),
        ];
        if let Some(p) = f.previous {
            lines.push(format!("previous_sha256={p}"));
        }
        if f.original_unknown {
            lines.push("original=unknown".to_string());
        }
        lines.push(format!("owner={OWNER}"));
        lines.join("\n") + "\n"
    }
}

/// A NEVR runtime carries the `NEVR-BUILD ` identity literal; one built before it carries the CDN user agent.
pub fn is_nevr_runtime(bytes: &[u8]) -> bool {
    let has = |needle: &[u8]| bytes.windows(needle.len()).any(|w| w == needle);
    has(b"NEVR-BUILD ") || has(b"nevr-runtime/1.0")
}

#[derive(Debug, Clone, Default)]
pub struct Observed {
    pub has_exe: bool,
    pub game_running: bool,
    pub target_sha: Option<String>,
    pub target_is_nevr: bool,
    /// The record, from the root or, failing that, from beside the game (an earlier installer put it there).
    pub record: Option<Record>,
    pub record_path: Option<PathBuf>,
    pub record_in_root: bool,
    pub backup_exists: bool,
    pub backup_is_nevr: bool,
    pub backup_sha: Option<String>,
    /// The runtime in the root.
    pub runtime_sha: Option<String>,
    /// The file beside the host under the core installer's name.
    pub tool_sha: Option<String>,
    pub dbgcore_present: bool,
    /// A runtime beside the game that carries the NEVR identity: the earlier layout, moved into the root's aside folder.
    /// A file of that name that is not ours is left alone.
    pub legacy_runtime_is_nevr: bool,
    /// The runtime in the root carries the NEVR identity (uninstall sets it aside only then).
    pub runtime_is_nevr: bool,
    /// Any file stands beside the game as `nevr-runtime.dll` (the earlier layout's name for it).
    pub legacy_runtime_present: bool,
    /// The set-aside files the record names are in the folders they were moved to (uninstall needs each one).
    pub legacy_aside_present: bool,
    pub runtime_aside_present: bool,
    pub runtime_legacy_present: bool,
}

/// The hashes a package's `SHA256SUMS` lists for `BugSplat64.dll`, lowercase, as uninstall.ps1 reads them (its
/// `^([0-9a-fA-F]{64})\s+\*?(.+)$` line with the name `BugSplat64.dll`).
pub fn host_hashes_in_sums(text: &str) -> Vec<String> {
    text.lines()
        .filter_map(|line| {
            let hash = line.get(..64)?;
            let rest = &line[64..];
            if !hash.bytes().all(|b| b.is_ascii_hexdigit()) || !rest.starts_with(char::is_whitespace) {
                return None;
            }
            let rest = rest.trim_start();
            let name = rest.strip_prefix('*').unwrap_or(rest);
            (name == HOST).then(|| hash.to_ascii_lowercase())
        })
        .collect()
}

pub fn observe(l: &Layout, game_running: bool) -> Result<Observed> {
    let io = |what: &Path, e: std::io::Error| Error::new(9, format!("{}: {e}", what.display()));
    let read_opt = |p: &Path| -> Result<Option<Vec<u8>>> {
        match fs::read(p) {
            Ok(b) => Ok(Some(b)),
            Err(e) if e.kind() == std::io::ErrorKind::NotFound => Ok(None),
            Err(e) => Err(io(p, e)),
        }
    };
    let target = read_opt(&l.host())?;
    let runtime = read_opt(&l.runtime())?;
    let legacy_runtime = read_opt(&l.legacy_runtime())?;
    let (record_bytes, record_path) = match read_opt(&l.record())? {
        Some(b) => (Some(b), Some(l.record())),
        None => match read_opt(&l.legacy_record())? {
            Some(b) => (Some(b), Some(l.legacy_record())),
            None => (None, None),
        },
    };
    let record = record_bytes.map(|b| Record::parse(&String::from_utf8_lossy(&b)));
    let backup = match record.as_ref().and_then(|r| r.get("backup")).filter(|b| !b.is_empty()) {
        Some(b) => read_opt(Path::new(b))?,
        None => None,
    };
    let recorded_present = |key: &str| {
        record.as_ref().and_then(|r| r.get(key)).filter(|p| !p.is_empty()).is_some_and(|p| Path::new(p).exists())
    };
    let (legacy_aside_present, runtime_aside_present, runtime_legacy_present) =
        (recorded_present("legacy"), recorded_present("runtime_aside"), recorded_present("runtime_legacy"));
    Ok(Observed {
        has_exe: l.game.join("echovr.exe").is_file(),
        runtime_is_nevr: runtime.as_deref().is_some_and(is_nevr_runtime),
        legacy_runtime_present: legacy_runtime.is_some(),
        legacy_aside_present,
        runtime_aside_present,
        runtime_legacy_present,
        game_running,
        target_is_nevr: target.as_deref().is_some_and(is_nevr_runtime),
        target_sha: target.as_deref().map(sha256_hex),
        record,
        record_in_root: record_path.as_deref() == Some(l.record().as_path()),
        record_path,
        backup_exists: backup.is_some(),
        backup_is_nevr: backup.as_deref().is_some_and(is_nevr_runtime),
        backup_sha: backup.as_deref().map(sha256_hex),
        runtime_sha: runtime.as_deref().map(sha256_hex),
        tool_sha: read_opt(&l.tool())?.as_deref().map(sha256_hex),
        dbgcore_present: l.legacy_dbgcore().exists(),
        legacy_runtime_is_nevr: legacy_runtime.as_deref().is_some_and(is_nevr_runtime),
    })
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Action {
    /// Set the game's own file aside and install.
    First,
    /// A NEVR host this folder's install put there is replaced; the first original stays.
    Update,
    /// This package's host was copied in by hand: record it and bring the runtime beside it.
    RecordOnly,
    /// A NEVR host with no record (the root was lost): record it, keep it working, and note the game's own file is unknown.
    Adopt,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Outcome {
    Proceed,
    Unchanged,
    NeedsUser,
}

#[derive(Debug, Clone)]
pub struct Plan {
    pub outcome: Outcome,
    pub action: Option<Action>,
    pub decision: String,
    pub reasons: Vec<String>,
    /// A record that no longer describes the folder (Verify Files restored the game's own file) is set aside first.
    pub stale_record: bool,
}

impl Plan {
    pub fn to_json(&self) -> Value {
        json!({
            "outcome": match self.outcome { Outcome::Proceed => "proceed", Outcome::Unchanged => "unchanged", Outcome::NeedsUser => "needs-user" },
            "decision": self.decision,
            "reasons": self.reasons,
            "action": self.action.map(|a| format!("{a:?}")),
            "stale_record": self.stale_record,
        })
    }
}

pub fn plan(obs: &Observed, pkg: &Package, allow_downgrade: bool) -> Plan {
    let ours = pkg.host_sha();
    let ours_rt = pkg.runtime_sha();
    let p = |outcome, action, decision: &str, reason: Option<String>, stale: bool| Plan {
        outcome,
        action,
        decision: decision.into(),
        reasons: reason.into_iter().collect(),
        stale_record: stale,
    };
    let needs = |why: &str| p(Outcome::NeedsUser, None, "needs-user", Some(why.to_string()), false);
    if !obs.has_exe {
        return needs("no echovr.exe in the folder");
    }
    if obs.game_running {
        return needs("echovr.exe is running; close the game first");
    }
    let Some(orig) = obs.target_sha.as_deref() else {
        return needs("no BugSplat64.dll in the folder to set aside");
    };
    let mut record = obs.record.clone();
    let mut stale = false;
    if let Some(r) = &record {
        let known = r.known();
        // The game's own file is back when it equals the kept copy, or when no copy was kept (the check below rules out NEVR's).
        let recorded_backup_is_orig = r.original_unknown() || (obs.backup_exists && obs.backup_sha.as_deref() == Some(orig));
        if orig != ours && !known.iter().any(|k| k == orig) && recorded_backup_is_orig && !obs.target_is_nevr {
            stale = true;
            record = None;
        }
    }
    match record {
        Some(r) => {
            if let Some(owner) = r.get("owner").filter(|o| *o != OWNER) {
                return needs(&format!("this install is owned by {owner}: update it with its own installer; nothing was changed"));
            }
            for key in ["backup", "legacy", "installed_sha256"] {
                if r.get(key).is_none() {
                    return needs(&format!("nevr-install.txt has no {key}"));
                }
            }
            let original_unknown = r.original_unknown();
            if !original_unknown && !obs.backup_exists {
                return needs("the backup named in nevr-install.txt is gone; nothing was changed");
            }
            if obs.dbgcore_present {
                return needs("a dbgcore.dll exists again; run uninstall.ps1 first");
            }
            if !original_unknown && obs.backup_is_nevr {
                return needs("the recorded backup is a NEVR runtime, not the game's own file; restore the game's BugSplat64.dll (Verify Files), delete nevr-install.txt, then run again");
            }
            // An empty release is no release recorded (a record from before the key), the same as a missing one.
            if let Some(installed) = r.get("release").filter(|v| !v.is_empty()).filter(|_| !allow_downgrade) {
                match semver_cmp(installed, &pkg.version) {
                    Some(std::cmp::Ordering::Greater) => {
                        return needs(&format!("release {installed} is installed and newer than the offered {}; pass --allow-downgrade to install the older one", pkg.version));
                    }
                    Some(_) => {}
                    // Not comparable (not X.Y.Z, or a number past u64::MAX): refused, never taken for an older release.
                    None => {
                        return needs(&format!("the installed release {installed} in nevr-install.txt cannot be compared with the offered {}; correct its release= line if it was edited by hand, or pass --allow-downgrade to install over it; nothing was changed", pkg.version));
                    }
                }
            }
            if orig == ours {
                let runtime_current = obs.runtime_sha.as_deref() == Some(ours_rt.as_str());
                // The core installer beside the host is this package's (or the package carries none).
                let tool_current = pkg.tool_sha().is_none_or(|t| obs.tool_sha.as_deref() == Some(t.as_str()));
                if r.get("installed_sha256") == Some(ours.as_str()) && runtime_current && tool_current && r.get("release") == Some(pkg.version.as_str()) && obs.record_in_root && !obs.legacy_runtime_is_nevr {
                    return p(Outcome::Unchanged, None, "unchanged", Some("the installed BugSplat64.dll and nevr-runtime.dll are already this package".into()), false);
                }
                return p(Outcome::Proceed, Some(Action::RecordOnly), "record", None, false);
            }
            if !r.known().iter().any(|k| k == orig) {
                return needs(if obs.target_is_nevr {
                    "BugSplat64.dll is a NEVR runtime this installer did not record; run uninstall.ps1 first, then install again"
                } else {
                    "BugSplat64.dll is neither one this installer put there nor a NEVR runtime; restore the game's own file (Verify Files), delete nevr-install.txt, then run again"
                });
            }
            p(Outcome::Proceed, Some(Action::Update), "update", None, false)
        }
        None => {
            if obs.target_is_nevr || orig == ours {
                return p(Outcome::Proceed, Some(Action::Adopt), "adopt", Some(format!("nevr-install.txt is missing and BugSplat64.dll is a NEVR host: the install is recorded again here and the game's own file is marked unknown; {}", recovery_without_original())), stale);
            }
            p(Outcome::Proceed, Some(Action::First), "install", None, stale)
        }
    }
}

fn stamp() -> String {
    let t = now_utc().unwrap_or_else(|_| "19700101T000000Z".into());
    t.replace(['-', ':'], "").replace('T', "-").trim_end_matches('Z').to_string()
}

/// `dir/name`, or `dir/name-2`, `-3`... when that exists: a set-aside file is never overwritten and a second install in
/// the same second does not refuse.
fn fresh(dir: &Path, name: &str) -> PathBuf {
    let first = dir.join(name);
    if !first.exists() {
        return first;
    }
    (2..).map(|n| dir.join(format!("{name}-{n}"))).find(|p| !p.exists()).expect("an unused name exists")
}

fn verify_file(path: &Path, sha: &str) -> std::result::Result<(), String> {
    let b = fs::read(path).map_err(|e| format!("{}: {e}", path.display()))?;
    if sha256_hex(&b) != sha {
        return Err(format!("{} does not match the package after writing", path.display()));
    }
    Ok(())
}

/// A temporary file in the same folder, renamed over `path`: a reader sees the old file or the new one, never half of
/// either. The temporary is removed when the write or the rename fails.
fn put(path: &Path, bytes: &[u8]) -> std::io::Result<()> {
    let name = path.file_name().map(|n| n.to_string_lossy().into_owned()).unwrap_or_default();
    let tmp = path.with_file_name(format!("{name}.nevr-new-{}", std::process::id()));
    let r = (|| {
        let mut f = fs::File::create(&tmp)?;
        f.write_all(bytes)?;
        f.sync_all()?;
        drop(f);
        fs::rename(&tmp, path)
    })();
    if r.is_err() {
        let _ = fs::remove_file(&tmp);
    }
    r
}

/// Copies `src` to `dst`, reads the copy back, and only then removes `src`; returns the bytes for an undo. Across volumes
/// a rename is a copy, so this is the move.
fn move_out(src: &Path, dst: &Path) -> std::result::Result<Vec<u8>, String> {
    let b = fs::read(src).map_err(|e| format!("{}: {e}", src.display()))?;
    put(dst, &b).map_err(|e| format!("{}: {e}", dst.display()))?;
    verify_file(dst, &sha256_hex(&b))?;
    fs::remove_file(src).map_err(|e| format!("{}: {e}", src.display()))?;
    Ok(b)
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct End {
    pub state: &'static str,
    pub reason: String,
}

/// Test hooks: make the named step, or the named undo, fail as an I/O error would. Steps: `runtime_written`,
/// `host_written`, `tool_written`, `legacy_moved`, `verify_installed`, `record_written` (before the record is written), `record_final` (after). Undos: `legacy_runtime`, `legacy_dbgcore`, `host`,
/// `runtime`.
#[derive(Debug, Default, Clone)]
pub struct Seam {
    pub fail_step: Option<&'static str>,
    pub fail_undo: Option<&'static str>,
}

impl Seam {
    fn step(&self, name: &str) -> std::result::Result<(), String> {
        if self.fail_step == Some(name) {
            Err(format!("injected failure at {name}"))
        } else {
            Ok(())
        }
    }
}

/// One change to take back.
enum Undo {
    /// Write `bytes` back to `path`.
    Restore { what: &'static str, path: PathBuf, bytes: Vec<u8> },
    /// Move `from` back to `to`.
    Move { what: &'static str, from: PathBuf, to: PathBuf },
    /// Delete a file this run created.
    Remove { what: &'static str, path: PathBuf },
    /// Keep a failed install's file: move `path` into the aside folder under `name`.
    SetAside { what: &'static str, path: PathBuf, dir: PathBuf, name: String },
    /// Move `from` back to `to` by the copy, read-back and remove of `move_out` (a move an uninstall made).
    Relocate { what: &'static str, from: PathBuf, to: PathBuf },
}

impl Undo {
    fn what(&self) -> &'static str {
        match self {
            Undo::Restore { what, .. } | Undo::Move { what, .. } | Undo::SetAside { what, .. } | Undo::Remove { what, .. } | Undo::Relocate { what, .. } => what,
        }
    }
    fn run(&self) -> std::io::Result<()> {
        match self {
            Undo::Restore { path, bytes, .. } => put(path, bytes),
            Undo::Move { from, to, .. } => fs::rename(from, to),
            Undo::SetAside { path, dir, name, .. } => fs::rename(path, fresh(dir, name)),
            Undo::Remove { path, .. } => fs::remove_file(path),
            Undo::Relocate { from, to, .. } => move_out(from, to).map(|_| ()).map_err(std::io::Error::other),
        }
    }
    fn target(&self) -> &Path {
        match self {
            Undo::Restore { path, .. } => path,
            Undo::Move { to, .. } | Undo::Relocate { to, .. } => to,
            Undo::SetAside { path, .. } | Undo::Remove { path, .. } => path,
        }
    }
}

/// Takes every change back, newest first, whatever the log does. Returns what could not be taken back and the log writes
/// that failed along the way (the run's end says so; a record lost is never silent).
fn rollback(undo: Vec<Undo>, seam: &Seam, log: &Log) -> (Vec<String>, Vec<String>) {
    let mut failed = Vec::new();
    let mut log_lost = Vec::new();
    for u in undo.into_iter().rev() {
        let r = if seam.fail_undo == Some(u.what()) { Err(std::io::Error::other(format!("injected failure at undo {}", u.what()))) } else { u.run() };
        let logged = match r {
            Ok(()) => log.info("file_restore", 9, json!({"path": u.target().display().to_string(), "what": u.what(), "ok": true})),
            Err(e) => {
                failed.push(format!("{} ({}: {e})", u.target().display(), u.what()));
                log.error("restore_failed", 9, json!({"path": u.target().display().to_string(), "what": u.what(), "reason": e.to_string()}))
            }
        };
        if let Err(e) = logged {
            log_lost.push(e.to_string());
        }
    }
    (failed, log_lost)
}

/// What a lost log record adds to the end reason.
fn log_lost_note(lost: &[String]) -> String {
    match lost.first() {
        Some(first) => format!("; {} log record(s) could not be written during the rollback: {first}", lost.len()),
        None => String::new(),
    }
}

/// Executes a `Proceed` plan with the verified package. Every change is logged as a `file_write`.
pub fn execute(l: &Layout, plan: &Plan, obs: &Observed, pkg: &Package, log: &Log) -> Result<End> {
    execute_with(l, plan, obs, pkg, log, &Seam::default())
}

pub fn execute_with(l: &Layout, plan: &Plan, obs: &Observed, pkg: &Package, log: &Log, seam: &Seam) -> Result<End> {
    let mut undo: Vec<Undo> = Vec::new();
    match apply(l, plan, obs, pkg, log, seam, &mut undo) {
        Ok(()) => Ok(End { state: "installed", reason: String::new() }),
        Err(why) => Ok(settle(l, why, undo, seam, log)),
    }
}

/// How a run that failed part-way ends: `unchanged` when nothing had changed, `restored` when every change was taken back,
/// `needs-user` (with the files that stayed changed) when one could not be. Shared by install and uninstall, so the two
/// put files back the same way.
fn settle(l: &Layout, why: String, undo: Vec<Undo>, seam: &Seam, log: &Log) -> End {
    if undo.is_empty() {
        return End { state: "unchanged", reason: why };
    }
    // The rollback runs whatever the log does: a log that cannot be written must not leave the files changed.
    let mut lost: Vec<String> = log.error("install_failed", 9, json!({"reason": why, "changes_to_take_back": undo.len()})).err().map(|e| e.to_string()).into_iter().collect();
    let (failed, lost_in_rollback) = rollback(undo, seam, log);
    lost.extend(lost_in_rollback);
    let note = log_lost_note(&lost);
    if failed.is_empty() {
        End { state: "restored", reason: format!("{why}{note}") }
    } else {
        End { state: "needs-user", reason: format!("{why}; these files could not be put back: {}; the set-aside copies are in {}{note}", failed.join("; "), l.aside_dir().display()) }
    }
}

/// `pc uninstall` (#1497): the steps of `uninstall.ps1`, in its order, decided by `plan_uninstall`. Executes a `Proceed` plan.
pub fn execute_uninstall(l: &Layout, obs: &Observed, log: &Log) -> Result<End> {
    execute_uninstall_with(l, obs, log, &Seam::default())
}

pub fn execute_uninstall_with(l: &Layout, obs: &Observed, log: &Log, seam: &Seam) -> Result<End> {
    let mut undo: Vec<Undo> = Vec::new();
    match uninstall_apply(l, obs, log, seam, &mut undo) {
        Ok(()) => Ok(End { state: "uninstalled", reason: String::new() }),
        Err(why) => Ok(settle(l, why, undo, seam, log)),
    }
}

/// The uninstall's changes. Each is logged as a `file_restore` and its undo is pushed before the next step runs.
fn uninstall_apply(l: &Layout, obs: &Observed, log: &Log, seam: &Seam, undo: &mut Vec<Undo>) -> std::result::Result<(), String> {
    let r = obs.record.as_ref().expect("an uninstall with no record is planned as unchanged");
    let io = |p: &Path, e: std::io::Error| format!("{}: {e}", p.display());
    let restored = |what: &'static str, path: &Path, from: &str| {
        log.info("file_restore", 9, json!({"path": path.display().to_string(), "what": what, "from": from, "ok": true})).map_err(|e| e.to_string())
    };
    let kept = |what: &'static str, path: &Path, why: &str| {
        log.info("file_restore", 9, json!({"path": path.display().to_string(), "what": what, "ok": true, "kept": true, "reason": why})).map_err(|e| e.to_string())
    };
    let st = stamp();
    let aside = l.aside_dir();
    fs::create_dir_all(&aside).map_err(|e| io(&aside, e))?;

    // 1. The game's own host goes back over ours, copied from the backup, which is kept (uninstall.ps1: Copy-Item).
    let backup = r.get("backup").unwrap_or("").to_string();
    let backup_bytes = fs::read(&backup).map_err(|e| io(Path::new(&backup), e))?;
    let host = l.host();
    let prior = fs::read(&host).ok();
    put(&host, &backup_bytes).map_err(|e| io(&host, e))?;
    undo.push(match prior {
        Some(bytes) => Undo::Restore { what: "host", path: host.clone(), bytes },
        None => Undo::Remove { what: "host", path: host.clone() },
    });
    verify_file(&host, &sha256_hex(&backup_bytes))?;
    restored("host", &host, &backup)?;
    seam.step("uninstall_restored")?;

    // 1b. The core installer this install put beside the host goes, when it is still the recorded file; any other file
    // under that name is left alone.
    let tool = l.tool();
    let tool_recorded = r.get("tool_sha256").unwrap_or("");
    if let Some(present) = obs.tool_sha.as_deref() {
        if !tool_recorded.is_empty() && present == tool_recorded {
            let bytes = fs::read(&tool).map_err(|e| io(&tool, e))?;
            fs::remove_file(&tool).map_err(|e| io(&tool, e))?;
            undo.push(Undo::Restore { what: "tool", path: tool.clone(), bytes });
            restored("tool_removed", &tool, "")?;
            seam.step("uninstall_tool_removed")?;
        } else {
            kept("tool", &tool, "not the install-nevr-runtime.exe this install recorded, so install did not put it there")?;
        }
    }

    // 2. A legacy dbgcore.dll goes back beside echovr.exe (uninstall.ps1: Move-Item of dbgcore.dll.legacy-<stamp>).
    let legacy = r.get("legacy").unwrap_or("").to_string();
    if !legacy.is_empty() {
        let to = l.legacy_dbgcore();
        move_out(Path::new(&legacy), &to)?;
        undo.push(Undo::Relocate { what: "legacy_dbgcore", from: to.clone(), to: PathBuf::from(&legacy) });
        restored("legacy_dbgcore", &to, &legacy)?;
    }

    // 3. A NEVR runtime in the root is set aside, never deleted; any other file under that name is left alone (uninstall.ps1).
    let runtime = l.runtime();
    if obs.runtime_sha.is_some() {
        if obs.runtime_is_nevr {
            let to = fresh(&aside, &format!("{RUNTIME}.uninstalled-{st}"));
            move_out(&runtime, &to)?;
            undo.push(Undo::Relocate { what: "runtime_set_aside", from: to.clone(), to: runtime.clone() });
            restored("runtime_set_aside", &to, &runtime.display().to_string())?;
        } else {
            kept("runtime", &runtime, "not a NEVR runtime (it carries neither the build identity literal nor the nevr-runtime/1.0 user agent), so install did not put it there")?;
        }
    }

    // 4. The root's nevr-runtime.dll from before the install goes back, when the name is free.
    let prior_aside = r.get("runtime_aside").unwrap_or("").to_string();
    if !prior_aside.is_empty() {
        if runtime.exists() {
            kept("runtime_aside", Path::new(&prior_aside), "nevr-runtime.dll is in the root and was not touched")?;
        } else {
            move_out(Path::new(&prior_aside), &runtime)?;
            undo.push(Undo::Relocate { what: "runtime_aside", from: runtime.clone(), to: PathBuf::from(&prior_aside) });
            restored("runtime_aside", &runtime, &prior_aside)?;
        }
    }

    // 5. The nevr-runtime.dll the earlier layout moved out of the game folder goes back there, when the name is free.
    let moved = r.get("runtime_legacy").unwrap_or("").to_string();
    if !moved.is_empty() {
        let beside = l.legacy_runtime();
        if beside.exists() {
            kept("runtime_legacy", Path::new(&moved), "nevr-runtime.dll is in the game folder and was not touched")?;
        } else {
            move_out(Path::new(&moved), &beside)?;
            undo.push(Undo::Relocate { what: "runtime_legacy", from: beside.clone(), to: PathBuf::from(&moved) });
            restored("runtime_legacy", &beside, &moved)?;
        }
    }

    // 6. The record is set aside, so a second uninstall finds nothing to undo (uninstall.ps1: nevr-install.txt.undone-<stamp>).
    let record_path = obs.record_path.clone().expect("a record was read");
    let to = fresh(&aside, &format!("{STATE_FILE}.undone-{st}"));
    move_out(&record_path, &to)?;
    undo.push(Undo::Relocate { what: "record", from: to.clone(), to: record_path.clone() });
    restored("record", &to, &record_path.display().to_string())?;
    seam.step("uninstall_record_moved")?;
    Ok(())
}

/// What `pc uninstall` does, decided from what was observed. The refusals are uninstall.ps1's, checked in its order; a run
/// with no record changes nothing and exits 0 (`unchanged`). `extra_known` is the hashes the package's `SHA256SUMS` names.
pub fn plan_uninstall(obs: &Observed, extra_known: &[String]) -> Plan {
    let p = |outcome, decision: &str, reason: Option<String>| Plan { outcome, action: None, decision: decision.into(), reasons: reason.into_iter().collect(), stale_record: false };
    let refuse = |why: String| p(Outcome::NeedsUser, "needs-user", Some(why));
    let Some(r) = obs.record.as_ref() else {
        return p(Outcome::Unchanged, "unchanged", Some("no nevr-install.txt in the nevr folder or beside echovr.exe: nothing installed by nevr-install to undo".into()));
    };
    if let Some(owner) = r.get("owner").filter(|o| *o != OWNER) {
        return refuse(format!("this install is owned by {owner}: undo it with its own installer; nothing was changed"));
    }
    if obs.game_running {
        return refuse("echovr.exe is running; close the game first".into());
    }
    for key in ["backup", "legacy", "installed_sha256"] {
        if r.get(key).is_none() {
            return refuse(format!("nevr-install.txt has no {key}; nothing was changed"));
        }
    }
    // The game's own file was not kept (the install adopted a NEVR host): put it back by hand. Nothing is changed here.
    if r.original_unknown() {
        return refuse(recovery_without_original());
    }
    if !obs.backup_exists {
        return refuse("the backup named in nevr-install.txt is gone; nothing was changed".into());
    }
    if obs.backup_is_nevr {
        return refuse("the backup named in nevr-install.txt is a NEVR runtime, not the game's own file (an earlier install.ps1 saved it); nothing was changed. Restore the game's original BugSplat64.dll (Verify Files in the Meta Horizon app or Steam), then set nevr-install.txt aside".into());
    }
    // A BugSplat64.dll that is none of ours and not a NEVR runtime is the player's to keep: refused. An absent one is restored.
    if let Some(orig) = obs.target_sha.as_deref() {
        let ours = r.known().iter().any(|k| k == orig) || obs.backup_sha.as_deref() == Some(orig) || extra_known.iter().any(|k| k == orig);
        if !ours && !obs.target_is_nevr {
            return refuse("BugSplat64.dll is not the one install put there (changed since); nothing was changed".into());
        }
    }
    let legacy = r.get("legacy").unwrap_or("");
    if !legacy.is_empty() {
        if !obs.legacy_aside_present {
            return refuse(format!("the set-aside dbgcore.dll is gone: {legacy}; nothing was changed"));
        }
        if obs.dbgcore_present {
            return refuse("a dbgcore.dll exists again; nothing was changed".into());
        }
    }
    let runtime_aside = r.get("runtime_aside").unwrap_or("");
    if !runtime_aside.is_empty() && !obs.runtime_aside_present {
        return refuse(format!("the set-aside nevr-runtime.dll is gone: {runtime_aside}; nothing was changed"));
    }
    let runtime_legacy = r.get("runtime_legacy").unwrap_or("");
    if !runtime_legacy.is_empty() && !obs.runtime_legacy_present {
        return refuse(format!("the set-aside nevr-runtime.dll is gone: {runtime_legacy}; nothing was changed"));
    }
    p(Outcome::Proceed, "uninstall", None)
}

/// The steps. Each change pushes its undo first-hand, so an error at any point leaves `undo` holding exactly what changed.
fn apply(l: &Layout, plan: &Plan, obs: &Observed, pkg: &Package, log: &Log, seam: &Seam, undo: &mut Vec<Undo>) -> std::result::Result<(), String> {
    let action = plan.action.expect("a Proceed plan has an action");
    let (host, runtime) = (l.host(), l.runtime());
    let (ours, ours_rt) = (pkg.host_sha(), pkg.runtime_sha());
    let orig = obs.target_sha.clone().expect("observed");
    let st = stamp();
    let aside = l.aside_dir();
    let write_log = |path: &Path, sha: &str, replaced: &str, aside: &str| log.info("file_write", 9, json!({"path": path.display().to_string(), "sha256": sha, "replaced_sha256": replaced, "set_aside": aside})).map_err(|e| e.to_string());
    let io = |p: &Path, e: std::io::Error| format!("{}: {e}", p.display());

    fs::create_dir_all(&aside).map_err(|e| io(&aside, e))?;
    let host_bytes = fs::read(&host).map_err(|e| io(&host, e))?;
    if sha256_hex(&host_bytes) != orig {
        return Err(format!("{} changed after it was read for the plan", host.display()));
    }

    // A record that no longer describes the folder is set aside first.
    let mut old_record_text: Option<Vec<u8>> = None;
    if plan.stale_record {
        if let Some(rp) = &obs.record_path {
            let to = fresh(&aside, &format!("{STATE_FILE}.stale-{st}"));
            let b = move_out(rp, &to)?;
            undo.push(Undo::Restore { what: "stale_record", path: rp.clone(), bytes: b });
            write_log(rp, "", "", &to.display().to_string())?;
        }
    } else if let Some(rp) = obs.record_path.as_ref().filter(|p| **p == l.legacy_record()) {
        old_record_text = fs::read(rp).ok();
    }
    let record = if plan.stale_record { None } else { obs.record.clone() };

    let mut backup = record.as_ref().and_then(|r| r.get("backup")).unwrap_or("").to_string();
    let mut legacy = record.as_ref().and_then(|r| r.get("legacy")).unwrap_or("").to_string();
    let mut runtime_aside = record.as_ref().and_then(|r| r.get("runtime_aside")).unwrap_or("").to_string();
    let mut runtime_legacy = record.as_ref().and_then(|r| r.get("runtime_legacy")).unwrap_or("").to_string();

    // The host is written for every action but a record of a host already in place (a hand copy, or an adopted file that is
    // this package's own).
    let writes_host = match action {
        Action::RecordOnly => false,
        Action::Adopt => orig != ours,
        Action::First | Action::Update => true,
    };
    let original_unknown = action == Action::Adopt || record.as_ref().is_some_and(Record::original_unknown);

    if action == Action::First {
        // The game's own file, copied before anything replaces it.
        let b = fresh(&aside, &format!("{HOST}.original-{st}"));
        put(&b, &host_bytes).map_err(|e| io(&b, e))?;
        verify_file(&b, &orig).map_err(|e| format!("{e} (delete the bad copy by hand)"))?;
        write_log(&b, &orig, "", &host.display().to_string())?;
        backup = b.display().to_string();
    } else if writes_host {
        // The host an update or an adoption replaces is kept too, so a kill mid-apply cannot lose its bytes (#1245). The
        // record does not name this copy: uninstall never restores it.
        let b = fresh(&aside, &format!("{HOST}.replaced-{st}"));
        put(&b, &host_bytes).map_err(|e| io(&b, e))?;
        undo.push(Undo::Remove { what: "host_replaced_copy", path: b.clone() });
        write_log(&b, &orig, "", &host.display().to_string())?;
    }
    if action == Action::First || action == Action::Adopt {
        if obs.dbgcore_present {
            let to = fresh(&aside, &format!("dbgcore.dll.legacy-{}", &st[..8]));
            let bytes = move_out(&l.legacy_dbgcore(), &to)?;
            undo.push(Undo::Restore { what: "legacy_dbgcore", path: l.legacy_dbgcore(), bytes });
            write_log(&l.legacy_dbgcore(), "", "", &to.display().to_string())?;
            legacy = to.display().to_string();
        }
    }
    log.info(
        "host_original",
        9,
        if action == Action::First {
            json!({"state": "saved", "sha256": orig, "pinned_sha256": VANILLA_HOST_SHA256, "matches_pinned": orig == VANILLA_HOST_SHA256, "backup": backup})
        } else if original_unknown {
            json!({"state": "unknown", "pinned_sha256": VANILLA_HOST_SHA256, "recovery": recovery_without_original()})
        } else {
            json!({"state": "kept", "backup": backup})
        },
    )
    .map_err(|e| e.to_string())?;

    // The runtime, into the root. A different file already there is set aside first; it is put back on failure.
    let prior_runtime = fs::read(&runtime).ok();
    if writes_host || obs.runtime_sha.as_deref() != Some(ours_rt.as_str()) {
        fs::create_dir_all(&l.root).map_err(|e| io(&l.root, e))?;
        // An empty plugins folder for the runtime to load from; anything already in it stays as it is.
        let plugins = l.plugins();
        fs::create_dir_all(&plugins).map_err(|e| io(&plugins, e))?;
        if prior_runtime.is_some() && action == Action::First {
            let to = fresh(&aside, &format!("{RUNTIME}.original-{st}"));
            fs::rename(&runtime, &to).map_err(|e| io(&to, e))?;
            undo.push(Undo::Move { what: "runtime_aside", from: to.clone(), to: runtime.clone() });
            write_log(&runtime, "", obs.runtime_sha.as_deref().unwrap_or(""), &to.display().to_string())?;
            runtime_aside = to.display().to_string();
        }
        // A runtime an update replaces is kept too (#1245). The record does not name this copy: uninstall never restores it.
        if let Some(prior) = prior_runtime.as_ref().filter(|p| action != Action::First && sha256_hex(p.as_slice()) != ours_rt) {
            let to = fresh(&aside, &format!("{RUNTIME}.replaced-{st}"));
            put(&to, prior).map_err(|e| io(&to, e))?;
            undo.push(Undo::Remove { what: "runtime_replaced_copy", path: to.clone() });
            write_log(&to, &sha256_hex(prior), "", "")?;
        }
        // The runtime first: until the host is replaced nothing loads it.
        put(&runtime, &pkg.runtime).map_err(|e| io(&runtime, e))?;
        match &prior_runtime {
            Some(prior) if action != Action::First => undo.push(Undo::Restore { what: "runtime", path: runtime.clone(), bytes: prior.clone() }),
            _ => undo.push(Undo::SetAside { what: "runtime", path: runtime.clone(), dir: aside.clone(), name: format!("{RUNTIME}.failed-{st}") }),
        }
        write_log(&runtime, &ours_rt, obs.runtime_sha.as_deref().unwrap_or(""), "")?;
        verify_file(&runtime, &ours_rt)?;
        seam.step("runtime_written")?;
    }

    if writes_host {
        put(&host, &pkg.host).map_err(|e| io(&host, e))?;
        undo.push(Undo::Restore { what: "host", path: host.clone(), bytes: host_bytes });
        write_log(&host, &ours, &orig, if action == Action::First { &backup } else { "" })?;
        verify_file(&host, &ours)?;
        seam.step("host_written")?;
    }

    // The core installer beside the host, so a start that finds the root gone can fetch the runtime again (ADR 0012). A file
    // under that name that is not this package's is copied aside first and put back on failure; one that is already this
    // package's is left as it is.
    let mut tool_recorded = record.as_ref().and_then(|r| r.get("tool_sha256")).unwrap_or("").to_string();
    if let (Some(tool_bytes), Some(tool_sha)) = (pkg.tool.as_ref(), pkg.tool_sha()) {
        let tool = l.tool();
        let prior_tool = fs::read(&tool).ok();
        if prior_tool.as_deref().map(sha256_hex).as_deref() != Some(tool_sha.as_str()) {
            if let Some(prior) = prior_tool.as_ref() {
                let to = fresh(&aside, &format!("{TOOL}.replaced-{st}"));
                put(&to, prior).map_err(|e| io(&to, e))?;
                undo.push(Undo::Remove { what: "tool_replaced_copy", path: to.clone() });
                write_log(&to, &sha256_hex(prior), "", &tool.display().to_string())?;
            }
            put(&tool, tool_bytes).map_err(|e| io(&tool, e))?;
            undo.push(match prior_tool.clone() {
                Some(bytes) => Undo::Restore { what: "tool", path: tool.clone(), bytes },
                None => Undo::Remove { what: "tool", path: tool.clone() },
            });
            write_log(&tool, &tool_sha, &prior_tool.as_deref().map(sha256_hex).unwrap_or_default(), "")?;
            verify_file(&tool, &tool_sha)?;
            seam.step("tool_written")?;
        }
        tool_recorded = tool_sha;
    }

    // The earlier layout's runtime beside the game goes last, so a failure above leaves it where it was.
    if obs.legacy_runtime_is_nevr {
        let to = fresh(&aside, &format!("{RUNTIME}.legacy-{st}"));
        let bytes = move_out(&l.legacy_runtime(), &to)?;
        undo.push(Undo::Restore { what: "legacy_runtime", path: l.legacy_runtime(), bytes });
        write_log(&l.legacy_runtime(), "", "", &to.display().to_string())?;
        runtime_legacy = to.display().to_string();
        seam.step("legacy_moved")?;
    }

    // The record an earlier installer left beside the game moves into the root with the rest.
    if let (Some(text), Some(rp)) = (old_record_text, obs.record_path.as_ref()) {
        let to = fresh(&aside, &format!("{STATE_FILE}.legacy-{st}"));
        move_out(rp, &to)?;
        undo.push(Undo::Restore { what: "legacy_record", path: rp.clone(), bytes: text });
        write_log(rp, "", "", &to.display().to_string())?;
    }

    verify_installed(l, pkg, log, seam)?;

    // An adopted host is one of this folder's hosts from now on: a later update recognizes it.
    let adopted = if action == Action::Adopt { vec![orig.clone()] } else { Vec::new() };
    let previous: Vec<String> = record
        .as_ref()
        .map(|r| r.known())
        .unwrap_or_default()
        .into_iter()
        .chain(adopted)
        .filter(|k| *k != ours && !k.is_empty())
        .collect::<std::collections::BTreeSet<_>>()
        .into_iter()
        .collect();
    let previous = previous.join(",");
    let text = Record::render(&RecordFields {
        backup: &backup,
        legacy: &legacy,
        runtime_aside: &runtime_aside,
        runtime_legacy: &runtime_legacy,
        runtime_root: &l.root.display().to_string(),
        game_dir: &l.game.display().to_string(),
        release: &pkg.version,
        installed: &ours,
        runtime: &ours_rt,
        tool: &tool_recorded,
        previous: if action == Action::First { None } else { Some(&previous) },
        original_unknown,
    });
    seam.step("record_written")?;
    let rec = l.record();
    fs::create_dir_all(rec.parent().expect("the record has a folder")).map_err(|e| io(&l.root, e))?;
    let prior_record = if obs.record_in_root { fs::read(&rec).ok() } else { None };
    put(&rec, text.as_bytes()).map_err(|e| io(&rec, e))?;
    undo.push(match prior_record {
        Some(bytes) => Undo::Restore { what: "record", path: rec.clone(), bytes },
        None => Undo::Remove { what: "record", path: rec.clone() },
    });
    write_log(&rec, &sha256_hex(text.as_bytes()), "", "")?;
    seam.step("record_final")?;
    Ok(())
}

/// Step 10: every installed file read back against the manifest's hashes (the package was checked against them when it was read).
pub fn verify_installed(l: &Layout, pkg: &Package, log: &Log, seam: &Seam) -> std::result::Result<(), String> {
    let mut observed = serde_json::Map::new();
    let mut ok = true;
    let mut files = vec![(HOST, l.host(), pkg.host_sha()), (RUNTIME, l.runtime(), pkg.runtime_sha())];
    if let Some(tool_sha) = pkg.tool_sha() {
        files.push((TOOL, l.tool(), tool_sha));
    }
    for (name, path, want) in files {
        let got = fs::read(&path).map(|b| sha256_hex(&b)).unwrap_or_default();
        ok &= got == want;
        observed.insert(name.into(), json!({"expected": want, "observed": got}));
    }
    ok &= seam.step("verify_installed").is_ok();
    log.event(if ok { "INFO" } else { "ERROR" }, "verify_installed", 10, json!({"ok": ok, "files": observed})).map_err(|e| e.to_string())?;
    if ok {
        Ok(())
    } else {
        Err("an installed file does not match the manifest".into())
    }
}

/// True for the name of a process's main log: `nevr-<UTC creation time>.jsonl` (`nevr-2026-11-04T10-43-51.990.jsonl`), or
/// `nevr-pid<hex>.jsonl` when the process's creation time could not be read (`src/core/run_log_path.h`). The installer's own
/// `nevr-update.jsonl` and a rotation's archive (`nevr-<time>.<n>.jsonl`) are not.
pub fn is_run_log_name(name: &str) -> bool {
    let Some(stem) = name.strip_prefix("nevr-").and_then(|n| n.strip_suffix(".jsonl")) else { return false };
    if let Some(hex) = stem.strip_prefix("pid") {
        return !hex.is_empty() && hex.chars().all(|c| c.is_ascii_hexdigit());
    }
    let b = stem.as_bytes();
    // YYYY-MM-DDTHH-MM-SS.mmm
    b.len() == 23
        && b.iter().enumerate().all(|(i, c)| match i {
            4 | 7 | 13 | 16 => *c == b'-',
            10 => *c == b'T',
            19 => *c == b'.',
            _ => c.is_ascii_digit(),
        })
}

/// The file that makes a folder an Echo VR install (`bin\win10\echovr.exe`).
pub const EXE_NAME: &str = "echovr.exe";

/// The folders, under a fixed drive's root or under a library the Oculus app records, that an Echo VR install may sit in
/// (#1300): the drive root itself, the folders players have used by hand, and the Oculus and Meta Horizon libraries.
const FIND_FOLDERS: &[&[&str]] = &[
    &[],
    &["EchoVR"],
    &["Echo VR"],
    &["Games", "EchoVR"],
    &["Program Files", "Meta Horizon"],
    &["Program Files", "Oculus"],
    &["Program Files (x86)", "Oculus"],
    &["Oculus"],
    &["Meta Horizon"],
];

/// The three layouts of an install under a folder that `FIND_FOLDERS` names (the store and launcher layouts, newest first).
const FIND_SUFFIXES: &[&[&str]] = &[
    &["Software", "Software", "ready-at-dawn-echo-arena", "bin", "win10"],
    &["Software", "ready-at-dawn-echo-arena", "bin", "win10"],
    &["ready-at-dawn-echo-arena", "bin", "win10"],
];

/// Joins each part to `base` as a path component, so the same spelling works on every platform.
fn join_parts(base: &Path, parts: &[&str]) -> PathBuf {
    parts.iter().fold(base.to_path_buf(), |p, part| p.join(part))
}

/// The roots of the fixed drives this PC has (`C:\`, `D:\`, ...), enumerated by the OS: a drive letter is searched whatever it
/// is. Windows only; elsewhere there are none.
#[cfg(windows)]
pub fn fixed_drive_roots() -> Vec<PathBuf> {
    const DRIVE_FIXED: u32 = 3;
    const DRIVE_LETTERS: u32 = 26;
    extern "system" {
        #[link_name = "GetLogicalDrives"]
        fn get_logical_drives() -> u32;
        #[link_name = "GetDriveTypeW"]
        fn get_drive_type_w(root: *const u16) -> u32;
    }
    let mask = unsafe { get_logical_drives() };
    (0..DRIVE_LETTERS)
        .filter(|&bit| mask & (1u32 << bit) != 0)
        .filter_map(|bit| {
            let root = format!("{}:\\", char::from(b'A' + bit as u8));
            let wide: Vec<u16> = root.encode_utf16().chain(std::iter::once(0)).collect();
            (unsafe { get_drive_type_w(wide.as_ptr()) } == DRIVE_FIXED).then(|| PathBuf::from(root))
        })
        .collect()
}

/// The roots of the fixed drives this PC has. Only Windows has drive letters; elsewhere there are none.
#[cfg(not(windows))]
pub fn fixed_drive_roots() -> Vec<PathBuf> {
    Vec::new()
}

/// The folders that hold an `echovr.exe`, in search order: each drive root and each search root, joined with each
/// `FIND_FOLDERS` entry and then each `FIND_SUFFIXES` layout. A folder is reported once, whatever the case of its spelling.
/// A folder no drive or library has is simply absent (the file is looked for with `is_file`, which answers false).
pub fn find_installs(drives: &[PathBuf], search_roots: &[PathBuf]) -> Vec<PathBuf> {
    let mut bases: Vec<PathBuf> = drives.iter().flat_map(|d| FIND_FOLDERS.iter().map(move |f| join_parts(d, f))).collect();
    bases.extend(search_roots.iter().cloned());
    let mut seen = BTreeSet::new();
    let mut found = Vec::new();
    for base in &bases {
        for suffix in FIND_SUFFIXES {
            let folder = join_parts(base, suffix);
            if !folder.join(EXE_NAME).is_file() {
                continue;
            }
            if seen.insert(folder.to_string_lossy().to_ascii_lowercase()) {
                found.push(folder);
            }
        }
    }
    found
}

/// The newest process main log in `logs` (names sort by time), or None when the folder holds none.
pub fn newest_run_log(logs: &std::path::Path) -> Option<std::path::PathBuf> {
    let mut names: Vec<String> = std::fs::read_dir(logs)
        .ok()?
        .filter_map(|e| e.ok())
        .filter_map(|e| e.file_name().into_string().ok())
        .filter(|n| is_run_log_name(n))
        .collect();
    names.sort();
    names.pop().map(|n| logs.join(n))
}

/// Step 11 on PC: the host's own record of the last start, in the newest process main log of the nevr root. Returns the witness line when the
/// last `versions` record names the installed hashes and the last `runtime_load` was accepted.
pub fn launch_witness(run_log_jsonl: &str, host_sha: &str, runtime_sha: &str) -> std::result::Result<String, String> {
    let recs: Vec<Value> = run_log_jsonl.lines().filter_map(|l| serde_json::from_str(l).ok()).collect();
    let versions = recs.iter().rev().find(|r| r["event"] == "versions").ok_or("no versions record: the game has not started with this host")?;
    if versions["host_sha256"] != host_sha || versions["runtime_sha256"] != runtime_sha {
        return Err(format!("the last start ran other files: host {} runtime {}", versions["host_sha256"], versions["runtime_sha256"]));
    }
    let load = recs.iter().rev().find(|r| r["event"] == "runtime_load").ok_or("no runtime_load record")?;
    if load["verify"] != "accepted" {
        return Err(format!("runtime_load verify is {}, not accepted", load["verify"]));
    }
    if recs.iter().rev().take_while(|r| r["event"] != "versions").any(|r| r["event"] == "game_stop") {
        return Err("the host stopped the game after loading".into());
    }
    Ok(load.to_string())
}
