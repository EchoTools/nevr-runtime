#pragma once

// The session map pin (docs/adr/0048 decision 9): players match only on the same map version. The server writes the pin of
// the map it mounted for the session's level into the session's owner JSON as `nevr_map_pin`; a client whose channel lists the
// session's level compares it with its own copy and leaves on a mismatch, with a notice saying why. The login carries the
// staged and mounted maps as `nevr_maps`. The registration does not carry the same entries yet: `RegistrationEntries` has no
// caller (KNOWN-WRONG #2796).
//
// Owner (ADR 0039 decisions 1 and 4): this tick is the one owner of the session's leave, of its notice and of the two owner-JSON pin
// keys, nevr_map_pin and nevr_cargo_pin. Its inputs are the view and the mounted maps (the map pin), and the cargo pin's two setters
// (SetCargoServerPin for a server's set, SetCargoDecide for a client's decision, PLAN-v7 5.5); a platform that sets neither has the
// map pin alone. The cargo decision (core/cargo_session_pin.h) is an input and never leaves on its own.
//
// This header and map_session_pin.cpp are the pure part, compiled on both platforms (src/core/maps.cmake): the pin value, the
// view, the decision table, the notice line, the login and registration entries, both level names of a map, and the tick over
// a GameAccess. Each platform keeps only its game half, which reads and writes the game through its own address table and
// formats the events the tick emits:
//   runtime/content/map_session_pin_game.cpp (PC): echovr.exe's owner-JSON calls (addresses.h), the error block, the return
//     to lobby, and the Log() lines. Platform reason: the PC's addresses and its log are the PC's.
//   quest/cdn/map_pin_game.cpp (Quest): libr15's owner-JSON call and return to lobby (pinned_targets.h), the frame
//     dispatcher's tick and the sentinel log. Platform reason: libr15 is patched and proven on the Quest, and the Quest has no Log().

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/map_run.h"
#include "core/map_server_hold.h"

namespace nevr_map_session_pin {

// The owner-JSON names and the notice both platforms use.
inline constexpr const char* kOwnerPinKey = "nevr_map_pin";
// The cargo pin's owner-JSON name (PLAN-v7 5.5 "One leave owner"): a server writes the pin of the set it serves here (its boot set's,
// then each session demand's set's), a client reads it.
inline constexpr const char* kOwnerCargoPinKey = "nevr_cargo_pin";
inline constexpr const char* kOwnerLevelKey = "level";
inline constexpr const char* kNoticeTitle = "Map version mismatch";
inline constexpr std::size_t kNoticeLineMax = 63;  // the game's error block keeps 63 bytes of a line (WriteErrorBlock)
// The clause that says an update to a map this run already mounts waits for the next start (ADR 0048 decision 16): the request entry
// says it (core/map_request.cpp RequestConsequence); the pin's own leave for it reads "restart the game to play it" (DecideClient).
inline constexpr const char* kAppliesAtNextStartClause = "applies the next time you start the game";
// A leave the game refuses is retried for this long (the session pin's retry window).
inline constexpr std::uint64_t kLeaveRetryMs = 10000;
// The game states of a client in a session: EchoVR::NetGameState ServerLoading (6) to InGame (9), src/abi/echovr.h:364-367.
// The values are written here and not included: echovr.h includes windows.h, which this pure part does not have on the Quest
// (src/quest/host_tests/groups/shared.cmake compiles it there). Outside them the client decides nothing.
inline constexpr std::int32_t kFirstSessionState = 6;
inline constexpr std::int32_t kLastSessionState = 9;

// One map as the session pin sees it: its id, version and the two hashes that tie the PC and Quest packages of one version.
struct MapPin {
  std::string id, version, index_sha256, platform, source_sha256, title;
  std::uint64_t level = 0;  // rad_hash(id): the owner-JSON name on both platforms (the Quest's own level is <id>_lowspec)
};

// rad_hash("<id>@<version>@<first 16 hex of source_sha256>"). Never 0 for a published map.
std::uint64_t PinValue(const MapPin& pin);

// The two names one map's level goes by in a session: rad_hash(<id>) (the owner-JSON name a PC server publishes) and
// rad_hash(<id> + nevr_maps::kQuestLevelSuffix) (the name the Quest's own main level carries: CR15Game::LoadLevelName appends it).
std::uint64_t SessionLevelOf(const std::string& id);
std::uint64_t LowspecLevelOf(const std::string& id);

// "0x" and sixteen hex digits: how the logs and the login spell a level or a pin. Both platforms format their records with it.
std::string HexText(std::uint64_t value);
// Lowercase hex of `n` bytes, two digits each, no separators: the expected and the actual bytes of a prologue check (logging.md
// Rule 6). Both platforms format their records with it.
std::string HexBytesText(const std::uint8_t* bytes, std::size_t n);

// The fields of a `map_pin status=off` record (docs/reference/logs/nevr-maps.md), as (key, value) text in the order they are written. With
// `name` null the record gives the reason only (a module or build check); with it, the record also names the function, its VA and
// the expected and the actual bytes (logging.md Rule 6). The consequence is the same words on both platforms.
using PinField = std::pair<std::string, std::string>;
using PinFields = std::vector<PinField>;
PinFields PinOffFields(const char* reason, const char* name, std::uint64_t va, const std::uint8_t* expected,
                       const std::uint8_t* actual, std::size_t n);

// True when the n bytes at `at` agree with `expected` (the caller's rule). A byte rule that accepts a hook's jmp is passed as `same`.
using SameBytesFn = bool (*)(const std::uint8_t* at, const std::uint8_t* expected, std::size_t n);
bool SameBytesExact(const std::uint8_t* at, const std::uint8_t* expected, std::size_t n);
// True when the bytes at `at` (the game function at virtual address `va`) agree under `same`. Otherwise `refusal` receives the
// record's fields for `reason` and `name`, and the function returns false.
bool CheckGameBytes(const std::uint8_t* at, std::uint64_t va, const std::uint8_t* expected, std::size_t n, SameBytesFn same,
                    const char* reason, const char* name, PinFields& refusal);

// The fields as the text one log line carries: `key=value` separated by spaces, a value with a space in double quotes.
std::string FormatFields(const PinFields& fields);

// One piece of a notice line. A field (an id, a version, a token) is cut when the line is too long; the fixed words stay whole.
struct Part {
  std::string text;
  bool field = false;
};
// The notice line, at most kNoticeLineMax bytes: the longest field is cut first, two bytes at a time, and marked with '~'. A
// piece that is not a field is never cut; a line of fixed words longer than the maximum is cut at the maximum.
std::string FitLine(std::vector<Part> parts);

// What this run's channel holds, as the session pin reads it. Replaced whole by SetChannelView.
struct ChannelView {
  std::vector<std::pair<std::uint64_t, std::string>> listed;     // level -> id, both names of every map listed for this platform
  std::vector<std::pair<std::string, std::string>> local;        // (id, local map path): a local copy overrides the channel's (PC)
  std::vector<std::pair<std::string, std::string>> not_mounted;  // (id, token) for a map that did not mount
  std::vector<MapPin> staged;                                    // registered at boot, mount not yet run
  std::vector<std::pair<std::string, std::string>> superseded;   // (id, version) the cache holds, newer than the mounted one
};

// The view of this run from a mount report: both level names of every listed map, the staged maps, the not-mounted tokens.
ChannelView ViewFromMount(const nevr_maps::MountReport& report);

// Replace, under a mutex: each call replaces what the last one set (the boot thread and the game thread both call them).
void SetChannelView(ChannelView view);
void SetMountedPins(std::vector<MapPin> pins);
std::vector<MapPin> MountedPins();  // any thread; a copy taken under the same mutex

// True when the view lists `id` and the run holds it stored at the listed version without having mounted it (the not_asked token of an
// on-demand boot): a request for it needs no fetch, only its mount (core/map_request.h). Not a map the cache lacks, a stale copy or a
// refused one. Any thread.
bool CachedMapAwaitsMount(const std::string& id);

using FetchRequestFn = void (*)(const std::string& id);
void SetFetchRequest(FetchRequestFn fn);  // default none: no request is made

// The server's pin for a session at `level`: the pin of the mounted map with that level, or 0 when none is mounted for it.
std::uint64_t ServerPinFor(std::uint64_t level);

enum class ClientAction { kNone, kUnpinned, kLocal, kLeave };

// The cargo side of a session decision (PLAN-v7 5.5 "The decision and the notice"). core/cargo_session_pin.h decides it, and
// nevr_cargo_pin::OutcomeOf turns each decision into this: the tick needs no more than the leave, the notice and the inputs the
// decision named. A stay row names its reason (or none); a leave names the row's reason and its notice.
struct CargoOutcome {
  bool leave = false;
  std::string id;      // the label the decision concerns ("combat_content")
  std::string reason;  // the row's reason; empty for a stay that names none
  std::string title;   // the notice's title, when it leaves
  std::string line;    // the notice line, when it leaves
  std::uint64_t local = 0;   // B, the pin of the set this run mounted
  bool manifest_known = false;
  std::uint64_t manifest = 0;  // M, the pin of the newest manifest this run parsed (when manifest_known)
};
// A client's cargo decision for one session: the level and the server's pin (the owner JSON's nevr_cargo_pin, 0 when absent).
using CargoDecideFn = std::function<CargoOutcome(std::uint64_t level, std::uint64_t server_pin)>;

struct ClientDecision {
  ClientAction action = ClientAction::kNone;
  std::string id, reason, notice_line, local_path;
  std::string old_version, new_version;  // reason updated: the version this run mounted, and the newer one the channel lists
  bool request_fetch = false;
  // A fetch and the mount that follows it can make this client current in this run, so a join hold may wait for them (HoldLoadBegin):
  // the map is not cached, stale, or not yet asked for, or held at no version at all. A copy held at another version stays mounted
  // (a mounted set is never replaced in this process), so no wait cures it.
  bool holdable = false;
  // The map is on disk at the listed version and only needs its mount (not_asked): the notices say "Loading", not "Downloading".
  bool cached = false;
};

// The decision table (ADR 0048 decision 9), over the view and the mounted and staged pins. `pin` is the owner JSON's
// nevr_map_pin, 0 when absent:
//   level 0, or a level no listed map has                      -> none
//   pin 0                                                       -> unpinned (the server states no version; never a leave). A map this client
//                                                                  lists and holds on disk (not_asked) is requested and held for, like a pinned one
//   the channel lists a newer version than this run mounted     -> leave (reason updated: mounted_other_version), whatever `pin` is;
//                                                                  the newer one plays after a restart
//   a mounted or staged pin of the same map equals `pin`        -> none
//   a local copy of the map (PC only)                           -> local (stays; no leave, no fetch)
//   the map has a not-mounted token                             -> leave (reason not_mounted); fetch only for stock_changed
//   otherwise                                                   -> leave (reason version); fetch
ClientDecision DecideClient(std::uint64_t level, std::uint64_t pin);

// What the platform does with a decision and the tick (see GameAccess). Each is one record the platform writes.
enum class PinEventKind {
  kServerSet,
  kServerCleared,
  kUnpinned,
  kLocalMap,
  kSkew,
  kLeaveScheduled,
  kLeaveFailed,
  kNoticeNotWritten,
  kCargoServerSet,  // a server wrote its cargo pin (pin)
  kSessionDecision,  // a session's decision with a cargo input: map and cargo reasons, which one leaves (reason, cargo_reason, leave)
  kCargoSkew,        // a client leaves for the cargo pin (reason, level, pin = the server's, local, manifest_known, manifest, notice)
  kHoldArmed,        // the client's level load is held for a map it lacks (id, level, pin, timeout_ms, notice, fetch)
  kHoldReleased,     // the map mounted and the held load is replayed (id, level, pin, waited_ms)
  kHoldDropped,      // the session changed under the hold: nothing is replayed, no leave (id, level, pin, reason, waited_ms)
};

struct PinEvent {
  PinEventKind kind = PinEventKind::kSkew;
  std::uint64_t level = 0, pin = 0;
  std::string id, reason, notice, local_path;
  std::string old_version, new_version;   // kSkew with reason updated: the mounted version and the newer listed one
  bool fetch = false;
  std::string cargo_reason, leave;  // kSessionDecision: the cargo reason ("none" when it names none), and map, cargo or none
  std::uint64_t local = 0, manifest = 0;  // kCargoSkew: B, and M when manifest_known
  bool manifest_known = false;
  std::uint64_t waited_ms = 0, timeout_ms = 0;  // kHoldArmed (the timeout it starts with), kHoldReleased and kHoldDropped (the wait)
};

// The game half behind an interface, so the tick runs in a test with no game. Each platform implements it once.
class GameAccess {
 public:
  virtual ~GameAccess() = default;
  virtual bool Callable() = 0;          // false: the game's code is not the build this pin expects; nothing else is called
  virtual bool IsServer() = 0;          // a dedicated server writes the pin; a client decides it (the Quest is never a server)
  virtual std::uint64_t Lobby() = 0;    // the lobby, 0 when there is none
  virtual std::int32_t NetState() = 0;  // the net game's state
  virtual std::uint64_t OwnerSymbol(std::uint64_t lobby, const char* key) = 0;  // 0 when absent
  virtual void SetOwnerSymbol(std::uint64_t lobby, const char* key, std::uint64_t value) = 0;  // server only
  virtual std::uint64_t MainLevel() = 0;                                        // 0 when the game holds no level
  virtual bool WriteNotice(const char* title, const char* line) = 0;
  virtual bool ScheduleLeave() = 0;  // the return to lobby; false when it could not be scheduled now
  virtual std::uint64_t NowMs() = 0;
  virtual void Event(const PinEvent& event) = 0;  // every record the pin writes; the platform formats it
  // The client's join hold (HoldLoadBegin): true when the platform skips the game's level load on request and can run the same load
  // again later. The default is a platform that cannot: the session leaves and joins again, as before the hold.
  virtual bool CanHoldLoad() { return false; }
  // Runs the level load HoldLoadBegin made the platform skip, on the game thread, with the arguments the game gave it. False when
  // it could not be run (no load was held, or the game refused).
  virtual bool ReplayLoad() { return false; }
};

// The level a session is at: the owner JSON's `level` when a lobby exists and it is non-zero, else the main level.
std::uint64_t SessionLevelWith(GameAccess& game);

// The cargo pin's two inputs (PLAN-v7 5.5 "One leave owner"), both unset by default: a server's B (written to nevr_cargo_pin on
// change, apart from the map pin's early return), and a client's decision (the tick reads nevr_cargo_pin in each session and keys
// its decision on it). A platform that sets neither has the map pin's tick and nothing else.
void SetCargoServerPin(std::uint64_t pin);
void SetCargoDecide(CargoDecideFn decide);

// The tick, on the game thread: a server sets nevr_map_pin on change only; a client decides once per (lobby, level, map pin, cargo
// pin) in a session, and the one leave takes the map's notice when both leave, else the cargo's. A leave is retried for
// kLeaveRetryMs. With no listed map, no mounted pin and no cargo input, it makes no game call at all.
void TickWith(GameAccess& game);

// The client's join hold (KFC-PORT K4; ADR 0048 decision 16): a join to a map the client lacks waits for the download and the mount, then
// loads the same join, with no restart. Nothing blocks: the platform's level-load call asks HoldLoadBegin, which returns true to skip
// the load, and the tick replays it (GameAccess::ReplayLoad) once the registry's mount of the session's map is told (NoteMapsMounted)
// and the session's version is the mounted one. The leave stays this tick's (ClientLeaveOnce): a fetch that failed (NoteFetchFailed),
// a timeout (the server hold's rule, nevr_maps::MapHoldTimeoutMs, over the plan NoteHoldProgress gives), a replay the game refused,
// or a decision no mount can cure ends the hold with that leave and its notice. A session that changed (lobby, level or pin) drops
// the hold with no leave. The tick runs the hold in any game state: the load can be skipped before the game's state is in a session.
//
// Game thread, called from the platform's level-load detour: true = skip the load now. False when the platform cannot hold
// (CanHoldLoad), on a server, outside a lobby, or when no fetch and mount can cure the decision.
bool HoldLoadBegin(GameAccess& game);

// Any thread. The maps a mount granted (the worker or the boot, on both platforms): their pins are kept until the registry's mount of
// them completes. A map that is granted again at another version replaces the kept pin.
void NoteMapsGranted(const nevr_maps::MountReport& report);

// Any thread. The registry's mount of these map ids completed (the mount observer; the view names a map as soon as it is granted,
// before the registry mounts it, so the view alone never releases a hold). The ids are map ids, never owners ("map:<id>"). Each id
// whose pin NoteMapsGranted kept becomes a mounted pin (SetMountedPins over MountedPins): the pin a server writes into its sessions
// (ServerPinFor) and a client decides a version skew from. One writer at a time: the mount observer.
void NoteMapsMounted(const std::vector<std::string>& ids);

// Any thread. The registry refused the sets of these map ids at a mount (the mount observer, nevr_resource_sets::RefusedMapIds): a
// stock key, a level that needs a resource nothing serves, or a shadow that could not be built, so no mount this run serves
// the map. A join held for one of them leaves at the next
// tick with its own notice instead of waiting out its timeout; a refusal before the hold armed, or of another map, is ignored.
// Ported from C-Luddy's NoteMountRefused (fdfd7346e).
void NoteMapsRefused(const std::vector<std::string>& ids);

// Any thread. A fetch that named `id` failed, with the request's consequence. Ignored unless a hold stands for `id`.
void NoteFetchFailed(const std::string& id, const std::string& consequence);

// Any thread. The progress of the fetch the hold waits for: its timeout is nevr_maps::MapHoldTimeoutMs of this plan.
void NoteHoldProgress(const nevr_maps::HoldPlan& plan);

// The login's nevr_maps: the mounted maps, then the staged maps not yet mounted (each with "mounted"). An empty array when none.
nlohmann::json LoginEntries();

// The registration's entries (one JSON object each, without "mounted"): the mounted maps, then the staged maps not yet mounted.
// KNOWN-WRONG #2796: nothing calls this, and the registration message has no field to carry it: GameServerRegistrationMessage
// (gen/cpp/gameservice/v1/gameservice.pb.h) has installed_levels, guilds and features only. The field is a schema change in the
// BSR proto, then `just proto` (ADR 0048 decision 9).
std::vector<std::string> RegistrationEntries();

// Forgets the view, the mounted pins, the fetch request, the cargo inputs and the tick state. For tests.
void ResetForTest();

}  // namespace nevr_map_session_pin
