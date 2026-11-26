/* The observe build's input sampler (#2875, seam B1): a poller thread that READS the game's own input state and pose arrays
 * from libr15's memory, and writes a JSON line whenever one of them changed. It hooks nothing and writes no code page
 * (AGENTS.md N151; ADR 0051 rule 3 does not apply: nothing wraps a function).
 *
 * What it reads, and where. Every address is an ELF virtual address in the patched libr15; B, the load base, is the address the
 * image was mapped at (FindLoadedImage's `base`, the dlpi_addr of the module), so the run-time address is B + the ELF address.
 * The layout is the one the observe build's address report pins (libr15 sha256 8dd9a961...1d8b20, the stock file; the patched file
 * keeps these bytes, see the identity gate below). The report is not in the tree; it is cited here by its sections:
 *   section 1  the flags and the pose arrays (tracked, connected, valid, device id; pose array A: two 0x68 records, hand 0 first)
 *   section 2  the pose record: status u32 at +0, orientation f32[4] (x, y, z, w) at +0x08, position f32[3] at +0x18
 *   section 3  the input-state blocks (stride 0x48): Buttons u32 at +0x10, index-trigger f32 at +0x24, grip f32 at +0x28,
 *              thumbstick x and y f32 at +0x34 and +0x38. The names of the last three are INFERRED from the getters' names.
 *   section 4  the motion-controller device set (T, a CInputDeviceSet of 0x19f0 bytes): eight devices at T + 0x1400 + 0xb0*k, key
 *              i64 at +0x18 (-1 unbound), 33 f32 slots at +0x28 + 4*s (slot 31 is never written and is not logged)
 *   section 5  the sampler recipe: the flag, the record and the flag again (a torn read is dropped), and the identity gate.
 * Every read goes through a Window (a checked range of the image's bytes) and nothing dereferences an address the windows do not hold.
 *
 * The identity gate, before any read (fail closed; one Warning line with the expected and actual values when it refuses):
 *   - the libr15 that is mapped carries the tree's PATCHED build ID (sentinel::pinned::LibR15PatchedBuildId, libr15_identity.h).
 *     The stock file's digest (kLibR15StockSha256, quest/patch/libr15_patch_table.h) is not the one a patched APK maps, so the
 *     report's section 5 step 1 (a sha256 of the mapped file) is not used;
 *   - the words the report pins at run time: u32 at B+0x1a71808 == 0xd10603ff (the wrapper's prologue), u32 at B+0x2536688 ==
 *     0xb914290b, and the relocated pointer table at B+0x3660690: u64 == B+0x37a36f0, B+0x37a3290 and B+0x37a37c0. The patch table
 *     (quest/patch/libr15_patch_table.h) has no row at either code address, so the patcher does not write them; the table is in
 *     .data.rel.ro and no row names it either. None of the three can differ from the stock layout through the patcher's own rows.
 *
 * Lines (one JSON object each, through sentinel::Emit; the event names are the ones the observe build's readers match):
 *   observe_start       once, first, when the variant is `observe`: variant, identity, caps, sample_interval_ms,
 *                       missed_short_press_limit_ms, source_offsets (each name's ELF offset), and `status` "inferred" for the names
 *   observe_sampler     once: result "started", or Warning "refused" with reason, expected and actual (Rule 6)
 *   observe_hand        one per hand per changed sample: hand, t_ms, tracked, connected, valid, devid, status, quat_ok, pos, rot,
 *                       game_pos, game_rot, buttons, index_trigger, grip_trigger, stick
 *   observe_mc          one per bound device per sample with a changed slot: t_ms, device, key, slots (changed slots only)
 *   observe_suppressed  when a window's line budget ran out: kind (hand or mc), count (lines not written), window_ms
 *   observe_torn        when the torn-read guard dropped samples: count, window_ms (reported once per window that had any)
 * The records are measurement data of a measurement build (docs/standards/logging.md, the [NEVR.PROBE] row: per change, never per
 * frame). Sample interval and budgets are named constants below; the start line says the interval.
 *
 * Documented practice: AGENTS.md "Reverse engineering" (the address and the offsets come from the game's binary, the status of each
 * is in the report); docs/standards/logging.md Rule 1 and Rule 13 (a record names its event, its identifier and its outcome; each
 * changed sample is one line, the window budget counts the rest); src/quest/sentinel/hand_pose_log_hook.cpp (the seqlock-free poller
 * shape: a thread named for the feature, a monotonic deadline, one pass at a time); observe_log.h (RateCap, ChangeFilter and the
 * JSON builders). This file's translation unit is built with exceptions (nlohmann::json); it is not on any hook path.
 */
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "quest/sentinel/build_variant.h"
#include "quest/sentinel/got_hook.h"
#include "quest/sentinel/observe_log.h"
#include "quest/sentinel/quest_config.h"

namespace nevr_quest::observe_sampler {

// The module the image is looked up by: the name pinned_targets.h's kLibR15 holds. This header cannot include pinned_targets.h (it pulls
// callback_thunk.h, which is built without exceptions and this file is built with them), so the name is written once here.
inline constexpr const char* kLibR15Module = "libr15.so";

// ---- ELF virtual addresses in the patched libr15 (report sections 1 to 5; run-time address = B + value) -------------------------
inline constexpr std::uint64_t kTrackedVaddr = 0x37a3400;       // int32[2] tracked (1 = tracked this frame); hand h at +4h
inline constexpr std::uint64_t kConnectedVaddr = 0x37a3418;     // int32[2] connected
inline constexpr std::uint64_t kValidVaddr = 0x37a3428;         // int32[2] valid (the game's stored flag)
inline constexpr std::uint64_t kDeviceIdVaddr = 0x37a3430;      // int32[2] vrapi device id (sanity only)
inline constexpr std::uint64_t kPoseVaddr = 0x37a36f0;          // pose array A: two 0x68 records, hand 0 first
inline constexpr std::uint64_t kInputBlockVaddr = 0x37a3660;    // input-state blocks, stride 0x48, hand 0 first
inline constexpr std::uint64_t kTPointerVaddr = 0x376ce10;      // T: the CInputDeviceSet pointer (zero when none)
// The image window the flags, the blocks and the pose array sit in (0x37a3290 holds the previous-pose array; the window is read
// only at the addresses above). Origin and size are fixed by the layout, not by any reading of the file.
inline constexpr std::uint64_t kImageWindowOrigin = 0x37a3290;
inline constexpr std::uint64_t kImageWindowBytes = 0x600;

// The identity words (section 5, step 2 and 3).
inline constexpr std::uint64_t kFingerprintCodeA = 0x1a71808;   // u32: the wrapper's first instruction, sub sp,sp,#0x180
inline constexpr std::uint64_t kFingerprintCodeB = 0x2536688;   // u32: str w11,[x8,#0x1428] in the motion-controller callback
inline constexpr std::uint64_t kFingerprintTable = 0x3660690;   // u64 x3: relocated pointers into the pose arrays (.data.rel.ro)
inline constexpr std::uint32_t kExpectedCodeA = 0xd10603ffU;
inline constexpr std::uint32_t kExpectedCodeB = 0xb914290bU;
inline constexpr std::uint64_t kExpectedPoseA = 0x37a36f0;      // the table's three addends (pose arrays A, B and C)
inline constexpr std::uint64_t kExpectedPoseB = 0x37a3290;
inline constexpr std::uint64_t kExpectedPoseC = 0x37a37c0;
inline constexpr std::size_t kFingerprintCount = 5;             // codeA, codeB and the three table words

// ---- record layouts ----------------------------------------------------------------------------------------------------------------
inline constexpr std::size_t kHands = 2;                        // hand 0 is left, hand 1 right (report section 3)
inline constexpr std::size_t kPosComponents = 3;                // x, y, z
inline constexpr std::size_t kQuatComponents = 4;               // x, y, z, w
inline constexpr std::size_t kStickComponents = 2;             // x, y
inline constexpr std::size_t kHandFloats = 11;                  // pos 3, quat 4, index, grip, stick x, stick y
inline constexpr std::uint64_t kPoseStride = 0x68;              // one pose record
inline constexpr std::uint64_t kPoseStatusOffset = 0x00;
inline constexpr std::uint64_t kPoseQuatOffset = 0x08;          // x, y, z, w as stored
inline constexpr std::uint64_t kPosePosOffset = 0x18;           // x, y, z
inline constexpr std::size_t kPoseReadBytes = 0x24;             // status through the position: nothing past it is read
inline constexpr std::uint64_t kBlockStride = 0x48;             // one input-state block
inline constexpr std::uint64_t kBlockButtonsOffset = 0x10;
inline constexpr std::uint64_t kBlockIndexOffset = 0x24;
inline constexpr std::uint64_t kBlockGripOffset = 0x28;
inline constexpr std::uint64_t kBlockStickXOffset = 0x34;
inline constexpr std::uint64_t kBlockStickYOffset = 0x38;
inline constexpr std::size_t kBlockReadBytes = 0x3c;            // through the last four bytes read (+0x38 .. +0x3B)
inline constexpr std::uint64_t kDeviceSetBytes = 0x19f0;        // CInputDeviceSet
inline constexpr std::uint64_t kDeviceBase = 0x1400;            // the first device, from T
inline constexpr std::uint64_t kDeviceStride = 0xb0;
inline constexpr std::size_t kDeviceCount = 8;
inline constexpr std::uint64_t kDeviceKeyOffset = 0x18;         // i64: the index the device is bound to, -1 unbound
inline constexpr std::uint64_t kDeviceSlotBase = 0x28;          // f32 slots, 4 bytes apart
inline constexpr std::size_t kSlotCount = 33;                   // slots 0 .. 32 (report section 4)
inline constexpr std::size_t kUnusedSlot = 31;                  // never written by the game (report section 4): never logged
inline constexpr std::int64_t kUnboundKey = -1;

// ---- sampling, change and budget (named here; the start line states the interval) -----------------------------------------------
inline constexpr std::uint64_t kSampleIntervalMs = 17;          // about 59 Hz: the ceiling is 60 Hz, so the interval is at least 17 ms
inline constexpr std::uint64_t kMissedShortPressLimitMs = kSampleIntervalMs;  // a press shorter than one interval can be missed
// A power of two in both float and double, so the change boundary of a ChangeFilter is exact.
inline constexpr double kPoseEpsilon = 0x1p-13;                 // position (metres) and orientation components
inline constexpr double kAnalogEpsilon = 0x1p-10;               // triggers and thumbstick
// 2^-21, the bit pattern 0x35000000 the game's CSysMotionController::Update compares a slot against (report section 4): a slot is
// logged exactly when the game forwards it.
inline constexpr double kSlotChangeEpsilon = 0x1p-21;
// The orientation's norm is 1 within this (INFERRED by the report; the sample is logged either way, with quat_ok false when it is
// outside).
inline constexpr double kQuatNormTolerance = 0.01;
inline constexpr std::uint64_t kLineWindowMs = 10000;
// The budgets are a guard against a runaway, not a sampling rate: a full window of changes at the sample rate fits. Two hands at
// about 59 Hz write at most 118 lines a second, 1180 a window; a bound device at the same rate writes one line per sample.
inline constexpr unsigned kHandLinesPerWindow = 1200;
inline constexpr unsigned kMcLinesPerWindow = 2400;

// ---- windows: checked ranges of the game's bytes ------------------------------------------------------------------------------------

// `data` holds the bytes from `origin` (an ELF address, or an offset from T for the device set) up to origin + size. Every read
// names its address and width; a read that does not lie wholly inside the window is refused.
struct Window {
  const std::uint8_t* data = nullptr;
  std::uint64_t origin = 0;
  std::uint64_t size = 0;
};

// Copies `width` bytes at `vaddr` into `out`. False, and nothing copied, when the range is not wholly inside the window.
bool ReadBytes(const Window& window, std::uint64_t vaddr, std::size_t width, void* out) noexcept;
bool ReadU32(const Window& window, std::uint64_t vaddr, std::uint32_t* out) noexcept;
bool ReadI32(const Window& window, std::uint64_t vaddr, std::int32_t* out) noexcept;
bool ReadI64(const Window& window, std::uint64_t vaddr, std::int64_t* out) noexcept;
bool ReadU64(const Window& window, std::uint64_t vaddr, std::uint64_t* out) noexcept;
bool ReadF32(const Window& window, std::uint64_t vaddr, float* out) noexcept;

// ---- one hand's sample ---------------------------------------------------------------------------------------------------------------

// The bytes and flags one hand's sample is taken from: the flag, the pose record and the flag again, the status word read again
// after the record (the torn-read guard compares them), and the input-state block's first kBlockReadBytes bytes.
struct RawHand {
  bool readable = true;             // false when the bytes were not in the image (ReadRawHand); PassRaw skips such a hand
  std::int32_t trackedBefore = 0;
  std::int32_t trackedAfter = 0;
  std::uint32_t statusBefore = 0;   // the record's status, read with the record
  std::uint32_t statusAfter = 0;    // the record's status, read again after it
  std::uint8_t record[kPoseReadBytes] = {};
  std::uint8_t block[kBlockReadBytes] = {};
  std::int32_t connected = 0;
  std::int32_t valid = 0;
  std::int32_t deviceId = 0;
};

// The decoded sample. `quat` and `pos` are the raw record's values; the game-facing ones are derived from them (GameFacing).
struct HandSample {
  std::int32_t tracked = 0;
  std::int32_t connected = 0;
  std::int32_t valid = 0;
  std::int32_t deviceId = 0;
  std::uint32_t status = 0;
  float quat[kQuatComponents] = {};  // x, y, z, w as stored
  float pos[kPosComponents] = {};    // x, y, z as stored
  std::uint32_t buttons = 0;
  float index = 0.0f;
  float grip = 0.0f;
  float stickX = 0.0f;
  float stickY = 0.0f;
};

// Reads the hand's bytes at the layout's addresses for hand `hand` (0 or 1). False when any read is outside `image`.
bool ReadRawHand(const Window& image, std::size_t hand, RawHand* out) noexcept;
// True when the flag and the status word did not change between the reads of a sample (section 5: a torn sample is dropped).
bool TornReadStable(const RawHand& raw) noexcept;
// The decoded fields of a stable sample (the record's and the block's fields at their offsets).
HandSample DecodeHand(const RawHand& raw) noexcept;
// The game-facing values the consumer uses: position (-x, y, -z), orientation (-x, y, -z, w) (report section 2).
void GameFacing(const HandSample& sample, float pos[kPosComponents], float quat[kQuatComponents]) noexcept;
// True when the orientation's norm is 1 within kQuatNormTolerance.
bool QuatNormOk(const float quat[kQuatComponents]) noexcept;

// ---- identity gate --------------------------------------------------------------------------------------------------------------------

// One pinned word the gate reads: its ELF address, the value the pinned file holds there, and the value found (the expected and
// actual of a Rule 6 line). `ok` is actual == expected; `readable` is false when the window did not hold the address.
struct FingerprintRead {
  const char* name = "";
  std::uint64_t vaddr = 0;
  std::uint64_t expected = 0;
  std::uint64_t actual = 0;
  bool readable = false;
  bool ok = false;
};

// Reads the five pinned words at `base` (B). `codeA` and `codeB` each hold one u32 at their origin, `table` the three u64 at
// kFingerprintTable. `out` receives kFingerprintCount rows in the order above.
void ReadFingerprints(const Window& codeA, const Window& codeB, const Window& table, std::uint64_t base,
                      FingerprintRead (&out)[kFingerprintCount]) noexcept;

// ---- the sampler -------------------------------------------------------------------------------------------------------------------------

// A line is handed to this function with its level, one JSON object without a newline. The production sink is sentinel::Emit; a test
// passes its own.
using LineSink = void (*)(const std::string& line, nevr_quest::LogLevel level);

// Writes one Warning line per row that did not hold (the name, the address, the expected and the actual word; "unreadable" for a
// word the window did not hold). Returns how many rows did not hold; 0 writes nothing.
std::size_t ReportFingerprints(const FingerprintRead (&rows)[kFingerprintCount], LineSink sink);

// One sampler. Each object belongs to one thread: the poller's (or a test's). It allocates (the filters' vectors and the lines),
// so it is never used on a hooked function's path.
class Sampler {
 public:
  Sampler();

  // One pass at time `nowMs` (monotonic milliseconds): reads both hands from `image` (ReadRawHand) and, when `devices` is not null,
  // the bound motion-controller devices from it, then PassRaw. A hand whose bytes are not in `image` is skipped. Returns the lines
  // written.
  int Pass(const Window& image, const Window* devices, std::uint64_t nowMs, LineSink sink);

  // The decisions of a pass on bytes already read: a hand whose torn-read guard fails is dropped and counted, a stable hand writes
  // its line when a value changed beyond its epsilon (through the hand budget), and the bound devices write theirs (through the
  // device budget). Returns the lines written.
  int PassRaw(const RawHand (&hands)[kHands], const Window* devices, std::uint64_t nowMs, LineSink sink);

  // Writes the count line of each budget whose window has ended by `nowMs` with lines it did not write, and the torn count once it
  // has been running for a window. Returns the lines written.
  int Flush(std::uint64_t nowMs, LineSink sink);

  // Test support: the samples the guard dropped and not yet reported.
  std::uint64_t TornSamplesForTest() const noexcept;

 private:
  // The last logged values of one hand: the floats in kHandFloats order (pos, quat, index, grip, stick x, stick y), each with its
  // own filter, and the integer fields compared exactly.
  struct HandState {
    std::vector<observe_log::ChangeFilter> floats;
    bool logged = false;
    std::int32_t tracked = 0;
    std::int32_t connected = 0;
    std::int32_t valid = 0;
    std::int32_t deviceId = 0;
    std::uint32_t status = 0;
    std::uint32_t buttons = 0;
  };
  // One motion-controller device: its key (compared exactly) and its slots, one filter each.
  struct DeviceState {
    std::vector<observe_log::ChangeFilter> slots;
    bool logged = false;
    std::int64_t key = kUnboundKey;
  };

  observe_log::RateCap handCap_;
  observe_log::RateCap mcCap_;
  std::uint64_t torn_ = 0;
  std::uint64_t tornSinceMs_ = 0;  // when the first sample of the running torn count was dropped
  std::vector<HandState> hands_;
  std::vector<DeviceState> devices_;
};

// ---- the install ---------------------------------------------------------------------------------------------------------------------------

// The observe build's install, called by the constructor sequence after the libr15 attach step accepted its file. Installs nothing
// and writes nothing unless `variant` is `observe` (build_variant.h). For observe it writes observe_start, runs the identity gate and,
// when the gate holds, starts the poller thread `nevr-observe`. `version` and `commit` are the build's own identity (NEVR-BUILD).
// Returns true when the poller started.
bool Install(build_variant::Variant variant, const char* version, const char* commit) noexcept;

// The install on a given image lookup and sink, the thread not started when `startThread` is false (the host test). Install is this
// with FindLoadedImage, the production sink and the thread.
bool InstallAt(sentinel::ImageLookup lookup, build_variant::Variant variant, const char* version, const char* commit,
               LineSink sink, bool startThread) noexcept;

// The name of the first window of a loaded libr15 at load base `base` that the mapping does not allow to be read ("image",
// "T pointer", "code A", "code B", "table"), or nullptr when every window is readable. The gate reads through these windows.
const char* UnreadableWindow(std::uintptr_t base) noexcept;

// One poller tick on the installed image, as the thread runs it (test support). Returns the lines written; 0 when nothing is installed.
int PollOnceForTest();

// The start line of the observe build, as Install writes it (test support: the shape the readers match).
std::string StartLineText(build_variant::Variant variant, const char* version, const char* commit);

// The production sink: sentinel::Emit at the line's level. The sink InstallAt and the poller use unless a test replaces it.
void EmitLine(const std::string& line, nevr_quest::LogLevel level);

}  // namespace nevr_quest::observe_sampler
