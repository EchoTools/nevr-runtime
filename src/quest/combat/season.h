/* The holiday season package (`season`), ported from KotovR's afk_season.cpp at cae98284 (KotovR's afkxr sources, runtime/native/afkxr/afk_season.cpp:
 * the header :1-40, the pure part :64-380, the engine part :382-742).
 *
 * What it decides. One marker file `season.xmas`, `season.hall` or `season.summ` (in the media folder or the data folder of the app's package,
 * `<files>/afk/`) picks the season. No marker is the normal lobby: nothing changes and the word files of the season effects keep working (legacy).
 * One marker is a verdict: the season's own effect words are on, every other season effect word is off, and the word files are ignored. Any
 * refusal turns every season effect word off and creates no season effect. The verdict reads an APK table (`libafkseason.so`, text, in the
 * extracted lib dir of the APK: see season.cpp `LibDir`), checks the manifest and the package files the table names, and checks the engine's own
 * AddPackage slot and code words before anything is added.
 *
 * The hook (upstream afk_season_install :722-742). One JUMP_SLOT is taken, CResourceManager::AddPackage's (season_targets.h), through the sentinel's
 * hook manager (README rule 2): a caller-aware thunk whose handler calls the game's function first and passes every result through unchanged, for
 * every call. Only for the call that returns to InitGlobals' language add (base + kLangReturnVaddr), once, it runs the add's decision (LanguageAdd):
 * the packages' md5s (hashed on one background thread the install started, waited for at most kLanguageWaitS seconds), the check that the engine's own
 * paths are the files checked, then one more AddPackage call with the season's package name. A refusal before the add changes nothing.
 *
 * When it installs. The early step (combat_install.h): InitGlobals makes the language add during the engine's own start, before the normal step runs, so
 * the slot must be taken early. README rule 8 (an early function does not touch a slot a plugin may hook at its normal pass) was checked for this slot: no
 * sentinel file and no other module of this tree hooks AddPackage's slot or function (`git grep` over src/quest finds only comments of the data step's
 * boot stub and its test); a plugin that registers a hook on the slot later joins the chain the manager keeps, in front of this module's thunk
 * (got_hook.h). The install reads the verdict first and takes the slot only for a valid one (a legacy or refused verdict hooks nothing). The libr15 build ID and every word of season_targets.h are checked before the slot is touched; a slot that does not hold the
 * game's function is refused and left alone.
 *
 * README rule 9, its fourth exception. This module acts in every level, arena included, and has no scope test: its one action is a boot-time package add,
 * made once, by InitGlobals, before any level is loaded, so a combat-level test would refuse the one call the module exists for. The handler passes
 * every call but that one through to the game's function with the same arguments and does nothing else (no read of the game's data, no write, no line).
 *
 * Which APKs. The combat variants (combat::Active()), as every folded module; the upstream afkxr is in the combat build.
 *
 * Switch. `combat.season` in config.yaml, on unless the file says false (upstream's season module is on in its shipped build; with no marker nothing
 * changes, so on is safe).
 *
 * Not ported, and why. The season effect words' consumer (upstream's afk_particle_renderer reads FxAnswer and Live in every season effect and hub record gate) is not in
 * this repository's particle_renderer module: FxAnswer and Live have no caller yet. The marker's writer (the installer or the nEVR config) is another piece.
 *
 * Inputs. The package name (/proc/self/cmdline up to ':') and the path of libr15.so (the image name the install found it by, `ElfImage::name`: the
 * system loader maps libr15 by path from the APK's extracted lib dir, where the table is; this library is no source of the folder, because the shim
 * maps it by descriptor under a bare name) are inputs (season.cpp `Inputs`, `Files`, `Engine`), so the decision is tested on the host with fakes; the
 * device's reads are DeviceFiles and DeviceEngine (every read of the game's memory goes through combat::SafeRead, process_vm_readv). A caller that
 * cannot name an input gets `combat_season_input` with the reason and the verdict is legacy or refused.
 *
 * The md5 thread's end. It is started after the slot is taken and ended at the language add, the one place that waits for it: joined when its work is
 * done, detached when the wait ran out (`combat_season_hash_wait`) or when the language add failed and nothing is waited for, so a thread that is still
 * hashing frees itself when its work ends and no season package is added. A thread the game's boot never reaches the language add for ends with its
 * work and is reaped at process exit (the slot is only taken for a valid verdict, which is made right before InitGlobals).
 *
 * Frequency (ADR 0038). The slot is called by InitGlobals twice and by the engine's other package adds (a handful of boot-time calls, never per frame); each
 * is one thunk entry, one original call and one return-address compare. Not measured on a headset.
 *
 * Lines (sentinel log), all `combat_season_*`:
 *   install  {"event":"combat_season_install","result":"installed|idle|refused|off","reason":"..","season":"..","hook":"<GotStatus>|not_tried","consequence":".."}
 *   hook     {"event":"combat_season_hook","symbol":"..","status":"<GotStatus>","pins":"<n> words and <n> strings held","consequence":".."}
 *   verdict  {"event":"combat_season_verdict","result":"legacy|valid|refused","markers":"..","fx":"..","msg":".."}
 *   input    {"event":"combat_season_input","reason":"package_absent|library_absent","msg":".."}   Warning
 *   table    {"event":"combat_season_table","result":"ok|refused","md5":"..","rows":<n>,"detail":"..","msg":".."}
 *   refused  {"event":"combat_season_refused","reason":"..","detail":"..","msg":".."}   Warning: the verdict (or the add) refused
 *   hash     {"event":"combat_season_hash","bytes":<n>,"waited_ms":<n>,"hash_ms":<n>,"cap_s":<n>,"msg":".."}   the packages' md5s were waited for before the
 *            add: `hash_ms` is the thread's own time (0 while it is not done), the figure the cap is sized by
 *   hash_wait {"event":"combat_season_hash_wait","result":"timed_out","cap_ms":<n>,"consequence":".."}   Warning: the wait ran out and the thread was detached
 *   add      {"event":"combat_season_add","result":"added|refused","season":"..","name":"..","reason":"..","detail":"..","msg":".."}
 *   language {"event":"combat_season_language_add","outcome":"<AddResult>","language_returned":<n>,"season":"..","msg":".."}   once per process, when
 *            the language add was acted on (whatever the outcome)
 * Built with -fno-exceptions, like every combat translation unit.
 */
#pragma once

#include <cstddef>
#include <cstdint>

#include "quest/combat/combat_install.h"
#include "quest/sentinel/got_hook.h"

namespace nevr_quest::combat::season {

inline constexpr int kSeasons = 3;          // xmas, hall, summ: the marker words
inline constexpr std::size_t kMaxPkgs = 8;  // packages per accepted row
inline constexpr int kMaxRows = 32;         // rows in the table
inline constexpr std::size_t kMaxTable = 65536;  // bytes of the table file
inline constexpr std::size_t kRefusalBytes = 700;  // the text of a refusal's reason
inline constexpr std::size_t kDirBytes = 512;      // a package folder or a library folder, with the NUL
inline constexpr std::size_t kMd5HexBytes = 33;    // an md5 as 32 lower-case hex digits and the NUL

// One package file as the file system reports it: the identity a check compares (the same file, not the same name).
struct FileId {
  std::uint64_t dev = 0, ino = 0, size = 0;
  std::int64_t mtimeS = 0, mtimeNs = 0;
};
bool SameFile(const FileId& a, const FileId& b) noexcept;

// One accepted package build (a table row): the manifest and the packages with their md5 and size. The strings point into the table's text.
struct Row {
  const char* word = nullptr;
  std::uint64_t name = 0;
  const char* manMd5 = nullptr;
  std::uint64_t manSize = 0;
  std::uint32_t n = 0;
  const char* pkgMd5[kMaxPkgs] = {};
  std::uint64_t pkgSize[kMaxPkgs] = {};
};

// The table: its text (the rows point into it) and the rows. Read once, by Decide.
struct Table {
  char text[kMaxTable + 1] = {};
  Row rows[kMaxRows] = {};
  int count = 0;
};

// What the verdict is: legacy (no marker, or no package name), refused (a marker and no valid season), or valid (season `season`).
enum class Mode { kLegacy, kRefused, kValid };

// The verdict Decide made. `row` points into the Table it was given; `ids` are the file identities the early check saw (manifest, then the
// packages); `dir` is the packages' data dir the early check read.
struct Verdict {
  Mode mode = Mode::kLegacy;
  int season = -1;  // 0..2 when valid, else -1
  const Row* row = nullptr;
  FileId ids[1 + kMaxPkgs] = {};
  char dir[kDirBytes] = {};
};

// The inputs that name the device's places. A null field is absent: the verdict logs `combat_season_input` for it and takes the legacy path.
struct Inputs {
  const char* packageName = nullptr;   // the app's package (from /proc/self/cmdline up to ':'); null: the media and data folders cannot be named
  const char* libraryPath = nullptr;  // libr15.so's path (its image name), whose directory holds libafkseason.so; null: the table cannot be located. InstallAt sets it
};

// How a read of the table ended: the four ways it can fail are four reasons (a refusal says which).
enum class TableStatus { kOk, kMissingOrLink, kNotRegular, kBadSize, kUnreadable };
struct TableRead {
  TableStatus status = TableStatus::kOk;
  int err = 0;                // errno of the failing call (0: none, or a short read)
  std::int64_t size = 0;      // the file's size when the open succeeded and it is a regular file (kBadSize: the figure refused)
  std::size_t got = 0;        // the bytes read (kOk)
};

// The file reads. Each answers false on any failure, and a failure is a refusal, never a guess.
class Files {
 public:
  virtual bool Exists(const char* path) = 0;                    // the path names a file or a folder (access F_OK)
  virtual bool Stat(const char* path, FileId* id) = 0;          // a regular file: its identity
  virtual bool Md5(const char* path, char out[kMd5HexBytes]) = 0;  // the file's md5, lower-case hex
  virtual bool Writable(const char* path) = 0;                  // the app can write the path
  // The table file: a regular file, read whole into `buf` (at most `cap` bytes). It does not follow a link. A failure says which, with errno.
  virtual TableRead ReadTable(const char* path, char* buf, std::size_t cap) = 0;
  virtual ~Files() = default;
};

// The engine's memory: libr15's base (0 when it is not loaded) and the reads of its data.
class Engine {
 public:
  virtual std::uintptr_t LibR15Base() = 0;
  virtual bool Read(std::uintptr_t address, void* out, std::size_t length) = 0;
  virtual ~Engine() = default;
};

// Makes the verdict: the marker, the table, the code words, the slot and the early check of the table's row. It logs its line.
Verdict Decide(const Inputs& inputs, Files& files, Engine& engine, Table& table) noexcept;

// afk_particle_renderer's answer for one fx word file: -1 = not decided here (the word file decides, as before), 0 = off, 1 = on.
int FxAnswer(const Verdict& verdict, const char* word) noexcept;
// "xmassnow.on xmasfx.on ..." for season s (s < 0: none). Writes "none" when the list is empty.
void FxList(int season, char* out, std::size_t n) noexcept;

// The season's effects may be created (no marker, or the season package was added). A valid verdict is not live until the add returns 0.
bool Live(const Verdict& verdict, bool added) noexcept;

// The md5 of the packages (the thread the caller runs): the state it reached, its byte count and time, and why it failed.
struct Hashing {
  int state = 0;  // 0 not done, 1 every package matches its row, -1 a mismatch or an unreadable file
  std::uint64_t bytes = 0;
  std::uint64_t ms = 0;
  char why[kRefusalBytes] = {};
};
// Hashes the row's packages against the table (the full check the early check cannot make), into `out`.
void HashPackages(const Verdict& verdict, Files& files, Hashing* out) noexcept;

// The language add's decision (the second AddPackage call of InitGlobals, which the hook would call with `langReturn` = its result):
// the season package is added only when the language add returned 0, the hash matched, and the engine's own paths name the checked files.
enum class AddResult { kAdded, kLanguageFailed, kHashNotDone, kHashMismatch, kDataDirUnreadable, kPathsDiffer, kAddFailed, kNotValid };
using AddFn = int (*)(void* resourceManager, std::uint64_t name, const char* path);
AddResult LanguageAdd(const Verdict& verdict, const Hashing& hashing, int langReturn, std::uint64_t waitedMs, void* resourceManager,
                      Engine& engine, Files& files, AddFn add) noexcept;



// The name of an AddResult for the language-add record (a fixed token, never a value).
const char* AddResultName(AddResult result) noexcept;

// ---- the device ---------------------------------------------------------------------------------------------------------------------------------

// The device's file reads: stat, open and read as the upstream did (a table opened O_NOFOLLOW, a regular file, at most kMaxTable bytes).
Files& DeviceFiles() noexcept;
// The device's reads of libr15's memory over a libr15 loaded at `libr15Base`: every read through combat::SafeRead (never a fault).
Engine& DeviceEngine(std::uintptr_t libr15Base) noexcept;

// What the install is given: the inputs, and the reads (null: the device's). `inputs.libraryPath` is not read: InstallAt sets it to the name of the
// libr15 image it found.
struct Setup {
  Inputs inputs;
  Files* files = nullptr;
  Engine* engine = nullptr;
};

// The early step (combat_install.h): `on` is the `combat.season` switch. Reads the verdict and, for a valid one, takes the AddPackage slot and starts the
// md5 thread. The inputs are the device's.
ModuleResult Install(bool on) noexcept;
// The same over `lookup` (the image the build ID and the slot are read in) and `setup` (a host test's fakes).
ModuleResult InstallAt(sentinel::ImageLookup lookup, const Setup& setup, bool on) noexcept;

// True once the season package was added this run (the language add's decision returned kAdded).
bool Added() noexcept;

// ---- test support ------------------------------------------------------------------------------------------------------

// The return address the handler acts on, in place of base + kLangReturnVaddr (a host test's call site).
void SetLanguageSiteForTest(std::uintptr_t site) noexcept;
// The return address the handler acts on now: the test's, or base + kLangReturnVaddr of the libr15 the install found (0 before it).
std::uintptr_t LanguageSiteForTest() noexcept;
// The cap on the md5 wait, in milliseconds, in place of kLanguageWaitS seconds (a host test makes the wait run out).
void SetHashWaitMsForTest(unsigned long ms) noexcept;
// True while the md5 thread was created and is neither joined nor detached (after the install: true; after the language add: false).
bool HashThreadJoinableForTest() noexcept;
// True when the md5 thread is detached (the thread must still be running: a finished thread's handle names nothing).
bool HashThreadDetachedForTest() noexcept;
// Ends the md5 thread (joins it, or waits for a detached one to finish), forgets the verdict, the hook and what was acted on.
void ResetForTest() noexcept;

}  // namespace nevr_quest::combat::season
