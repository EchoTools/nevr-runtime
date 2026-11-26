// The observe build's input sampler (#2875, seam B1): the decoding and the change and budget rules (pure, tested on a fake image),
// the identity gate, the install and the poller thread `nevr-observe`. The contract and the sources of every address are in
// observe_sampler.h. Built with exceptions (nlohmann::json); nothing here is on a hook path, and nothing here writes game memory.
#include "quest/sentinel/observe_sampler.h"

#include <pthread.h>
#include <time.h>

#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <exception>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "quest/sentinel/libr15_identity.h"
#include "quest/sentinel/mapping_perms.h"
#include "quest/sentinel/sentinel_log.h"

namespace nevr_quest::observe_sampler {
namespace {

using Json = nlohmann::json;

constexpr std::size_t kWordBytes = sizeof(std::uint32_t);
constexpr std::size_t kU64Bytes = sizeof(std::uint64_t);
constexpr std::size_t kTableWords = 3;
constexpr std::size_t kTableBytes = kTableWords * kU64Bytes;
constexpr std::size_t kIdxX = 0;
constexpr std::size_t kIdxY = 1;
constexpr std::size_t kIdxZ = 2;
constexpr std::size_t kIdxW = 3;
constexpr std::size_t kLeftHand = 0;
constexpr std::size_t kFloatAnalogFirst = kPosComponents + kQuatComponents;  // the floats from here on are analog (triggers, sticks)
constexpr std::size_t kCodeRowA = 0;
constexpr std::size_t kCodeRowB = 1;
constexpr std::size_t kTableRowFirst = 2;
constexpr std::size_t kBuildIdBytes = 80;   // the buffer ReadBuildId writes (quest/sentinel/hand_pose_log_hook.cpp uses the same size)
constexpr std::size_t kHexBytes = 32;
constexpr std::uint64_t kMillisPerSecond = 1000;
constexpr std::uint64_t kNanosPerMilli = 1000000;
constexpr double kUnitNorm = 1.0;
constexpr std::uint64_t kNoAddress = 0;

// The slot names: the getter each slot is read through in CSysMotionController::Update (report section 4). Slot kUnusedSlot is never
// written by the game and is an empty name here.
constexpr const char* kSlotNames[kSlotCount] = {
    "CVR::FaceButton1", "CVR::FaceButton2", "CVR::FaceButton3", "CVR::FaceButton4",
    "CVR::LeftAnalogStickClick", "CVR::RightAnalogStickClick", "CVR::LeftAnalogStickX", "CVR::LeftAnalogStickY",
    "CVR::RightAnalogStickX", "CVR::RightAnalogStickY", "CVR::LeftShoulder2Digital", "CVR::RightShoulder2Digital",
    "CVR::LeftShoulderDigital", "CVR::RightShoulderDigital", "CVR::LeftShoulder2Analog", "CVR::RightShoulder2Analog",
    "CVR::LeftShoulderAnalog", "CVR::RightShoulderAnalog", "CVR::FaceButton1Gesture", "CVR::FaceButton2Gesture",
    "CVR::FaceButton3Gesture", "CVR::FaceButton4Gesture", "CVR::LeftAnalogStickGesture", "CVR::RightAnalogStickGesture",
    "CVR::LeftAnalogStickGestureThumbUp", "CVR::RightAnalogStickGestureThumbUp", "CVR::LeftShoulder2Gesture",
    "CVR::RightShoulder2Gesture", "CVR::LeftShoulder2Point", "CVR::RightShoulder2Point", "CVR::EnterButton",
    "", "CVR::HomeButton"};

std::string HexU32(std::uint32_t value) {
  char buf[kHexBytes];
  std::snprintf(buf, sizeof buf, "0x%08x", static_cast<unsigned>(value));
  return buf;
}

std::string HexU64(std::uint64_t value) {
  char buf[kHexBytes];
  std::snprintf(buf, sizeof buf, "0x%016llx", static_cast<unsigned long long>(value));
  return buf;
}

std::string HexOffset(std::uint64_t value) {
  char buf[kHexBytes];
  std::snprintf(buf, sizeof buf, "+0x%llx", static_cast<unsigned long long>(value));
  return buf;
}

// The threshold of a float: position and orientation use kPoseEpsilon, the analog values kAnalogEpsilon.
double HandEpsilon(std::size_t index) noexcept { return index < kFloatAnalogFirst ? kPoseEpsilon : kAnalogEpsilon; }

std::uint64_t MonotonicMs() noexcept {
  timespec now{};
  clock_gettime(CLOCK_MONOTONIC, &now);
  return static_cast<std::uint64_t>(now.tv_sec) * kMillisPerSecond + static_cast<std::uint64_t>(now.tv_nsec) / kNanosPerMilli;
}

void SleepUntilMs(std::uint64_t ms) noexcept {
  timespec deadline{};
  deadline.tv_sec = static_cast<time_t>(ms / kMillisPerSecond);
  deadline.tv_nsec = static_cast<long>((ms % kMillisPerSecond) * kNanosPerMilli);
  while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &deadline, nullptr) == EINTR) {
  }
}

// The one line the record of a refusal or a start writes (the level is its own).
void WriteSampler(LineSink sink, const char* result, const char* reason, const std::string& expected, const std::string& actual,
                  nevr_quest::LogLevel level) {
  Json line = observe_log::Line<Json>("observe_sampler", {observe_log::Text("result", result), observe_log::Text("reason", reason)});
  if (!expected.empty()) line["expected"] = expected;
  if (!actual.empty()) line["actual"] = actual;
  sink(observe_log::Dump(line), level);
}

Json SuppressedLine(const char* kind, std::uint64_t count) {
  return observe_log::Line<Json>("observe_suppressed", {observe_log::Text("kind", kind), observe_log::Uint("count", count),
                                                         observe_log::Uint("window_ms", kLineWindowMs)});
}

Json TornLine(std::uint64_t count) {
  return observe_log::Line<Json>("observe_torn", {observe_log::Uint("count", count), observe_log::Uint("window_ms", kLineWindowMs)});
}

Json HandLine(std::size_t hand, std::uint64_t nowMs, const HandSample& s) {
  float gamePos[kPosComponents];
  float gameQuat[kQuatComponents];
  GameFacing(s, gamePos, gameQuat);
  const std::string status = HexU32(s.status);
  const std::string buttons = HexU32(s.buttons);
  Json line = observe_log::Line<Json>(
      "observe_hand", {observe_log::Text("hand", hand == kLeftHand ? "left" : "right"), observe_log::Uint("t_ms", nowMs),
                       observe_log::Int("tracked", s.tracked), observe_log::Int("connected", s.connected),
                       observe_log::Int("valid", s.valid), observe_log::Int("devid", s.deviceId),
                       observe_log::Text("status", status.c_str()), observe_log::Flag("quat_ok", QuatNormOk(s.quat)),
                       observe_log::Text("buttons", buttons.c_str()), observe_log::Real("index_trigger", s.index),
                       observe_log::Real("grip_trigger", s.grip)});
  line["pos"] = Json::array({s.pos[kIdxX], s.pos[kIdxY], s.pos[kIdxZ]});
  line["rot"] = Json::array({s.quat[kIdxX], s.quat[kIdxY], s.quat[kIdxZ], s.quat[kIdxW]});
  line["game_pos"] = Json::array({gamePos[kIdxX], gamePos[kIdxY], gamePos[kIdxZ]});
  line["game_rot"] = Json::array({gameQuat[kIdxX], gameQuat[kIdxY], gameQuat[kIdxZ], gameQuat[kIdxW]});
  line["stick"] = Json::array({s.stickX, s.stickY});
  return line;
}

struct SlotChange {
  std::size_t slot;
  float value;
};

Json McLine(std::uint64_t nowMs, std::size_t device, std::int64_t key, const std::vector<SlotChange>& changed) {
  Json line = observe_log::Line<Json>("observe_mc", {observe_log::Uint("t_ms", nowMs), observe_log::Uint("device", device),
                                                      observe_log::Int("key", key)});
  Json slots = Json::object();
  for (const SlotChange& change : changed) slots[kSlotNames[change.slot]] = change.value;
  line["slots"] = slots;
  return line;
}

// The windows the gate and the poller read through (set once, read on the poller thread only).
Window g_image;
Window g_tPointer;
Window g_codeA;
Window g_codeB;
Window g_table;
Sampler* g_sampler = nullptr;
LineSink g_sink = nullptr;
std::uint64_t g_deviceSet = kNoAddress;
Window g_devices;
bool g_devicesOk = false;

// The windows of one loaded libr15 at load base `base`. Each is a range MappingsAllow has checked readable; a range it refuses is
// not made a window.
bool MakeWindows(std::uintptr_t base) noexcept {
  const auto at = [base](std::uint64_t vaddr) { return base + static_cast<std::uintptr_t>(vaddr); };
  const auto bytesAt = [](std::uintptr_t address) {
    return reinterpret_cast<const std::uint8_t*>(address);  // NOLINT: the address of a mapped, readable range (checked above)
  };
  if (UnreadableWindow(base) != nullptr) return false;
  g_image = Window{bytesAt(at(kImageWindowOrigin)), kImageWindowOrigin, kImageWindowBytes};
  g_tPointer = Window{bytesAt(at(kTPointerVaddr)), kTPointerVaddr, kU64Bytes};
  g_codeA = Window{bytesAt(at(kFingerprintCodeA)), kFingerprintCodeA, kWordBytes};
  g_codeB = Window{bytesAt(at(kFingerprintCodeB)), kFingerprintCodeB, kWordBytes};
  g_table = Window{bytesAt(at(kFingerprintTable)), kFingerprintTable, kTableBytes};
  return true;
}

// One tick on the poller thread: the device set (re-checked when T changes), one pass, and the counts of the windows that ended.
// Returns the lines written.
int Tick() {
  std::uint64_t tDeviceSet = kNoAddress;
  const bool haveT = ReadU64(g_tPointer, kTPointerVaddr, &tDeviceSet);
  if (haveT && tDeviceSet != g_deviceSet) {
    g_deviceSet = tDeviceSet;
    g_devicesOk = tDeviceSet != kNoAddress &&
                  sentinel::MappingsAllow(static_cast<std::uintptr_t>(tDeviceSet), kDeviceSetBytes, false);
    g_devices = Window{g_devicesOk ? reinterpret_cast<const std::uint8_t*>(static_cast<std::uintptr_t>(tDeviceSet)) : nullptr, 0,
                       kDeviceSetBytes};
  }
  const std::uint64_t now = MonotonicMs();
  const Window* devices = haveT && g_devicesOk ? &g_devices : nullptr;
  const int passed = g_sampler->Pass(g_image, devices, now, g_sink);
  return passed + g_sampler->Flush(now, g_sink);
}

void* PollerMain(void*) {
  std::uint64_t next = MonotonicMs();
  for (;;) {
    next += kSampleIntervalMs;
    const std::uint64_t now = MonotonicMs();
    if (next < now) next = now;  // a late tick is not made up for: the next one is one interval after it
    SleepUntilMs(next);
    try {
      Tick();
    } catch (const std::exception&) {
      sentinel::EmitFixed(nevr_quest::LogLevel::kError, "observe_sampler: a sample pass threw; the next pass goes on");
    }
  }
  return nullptr;
}

}  // namespace

const char* UnreadableWindow(std::uintptr_t base) noexcept {
  const auto at = [base](std::uint64_t vaddr) { return base + static_cast<std::uintptr_t>(vaddr); };
  if (!sentinel::MappingsAllow(at(kImageWindowOrigin), kImageWindowBytes, false)) return "image";
  if (!sentinel::MappingsAllow(at(kTPointerVaddr), kU64Bytes, false)) return "T pointer";
  if (!sentinel::MappingsAllow(at(kFingerprintCodeA), kWordBytes, false)) return "code A";
  if (!sentinel::MappingsAllow(at(kFingerprintCodeB), kWordBytes, false)) return "code B";
  if (!sentinel::MappingsAllow(at(kFingerprintTable), kTableBytes, false)) return "table";
  return nullptr;
}

// ---- the pure rules ------------------------------------------------------------------------------------------------------------------------

bool ReadBytes(const Window& window, std::uint64_t vaddr, std::size_t width, void* out) noexcept {
  if (window.data == nullptr || vaddr < window.origin) return false;
  const std::uint64_t offset = vaddr - window.origin;
  if (offset > window.size || width > window.size - offset) return false;
  std::memcpy(out, window.data + offset, width);
  return true;
}

bool ReadU32(const Window& window, std::uint64_t vaddr, std::uint32_t* out) noexcept {
  std::uint32_t value = 0;
  if (!ReadBytes(window, vaddr, sizeof value, &value)) return false;
  *out = value;
  return true;
}

bool ReadI32(const Window& window, std::uint64_t vaddr, std::int32_t* out) noexcept {
  std::int32_t value = 0;
  if (!ReadBytes(window, vaddr, sizeof value, &value)) return false;
  *out = value;
  return true;
}

bool ReadI64(const Window& window, std::uint64_t vaddr, std::int64_t* out) noexcept {
  std::int64_t value = 0;
  if (!ReadBytes(window, vaddr, sizeof value, &value)) return false;
  *out = value;
  return true;
}

bool ReadU64(const Window& window, std::uint64_t vaddr, std::uint64_t* out) noexcept {
  std::uint64_t value = 0;
  if (!ReadBytes(window, vaddr, sizeof value, &value)) return false;
  *out = value;
  return true;
}

bool ReadF32(const Window& window, std::uint64_t vaddr, float* out) noexcept {
  float value = 0.0f;
  if (!ReadBytes(window, vaddr, sizeof value, &value)) return false;
  *out = value;
  return true;
}

bool ReadRawHand(const Window& image, std::size_t hand, RawHand* out) noexcept {
  const std::uint64_t perHand = kWordBytes * static_cast<std::uint64_t>(hand);
  const std::uint64_t record = kPoseVaddr + kPoseStride * static_cast<std::uint64_t>(hand);
  const std::uint64_t block = kInputBlockVaddr + kBlockStride * static_cast<std::uint64_t>(hand);
  RawHand raw;
  // Section 5: the flag, the record, the flag again, and the status word again (TornReadStable compares the pairs).
  const bool read = ReadI32(image, kTrackedVaddr + perHand, &raw.trackedBefore) &&
                    ReadBytes(image, record, kPoseReadBytes, raw.record) &&
                    ReadI32(image, kTrackedVaddr + perHand, &raw.trackedAfter) &&
                    ReadU32(image, record + kPoseStatusOffset, &raw.statusAfter) &&
                    ReadBytes(image, block, kBlockReadBytes, raw.block) &&
                    ReadI32(image, kConnectedVaddr + perHand, &raw.connected) &&
                    ReadI32(image, kValidVaddr + perHand, &raw.valid) &&
                    ReadI32(image, kDeviceIdVaddr + perHand, &raw.deviceId);
  if (!read) {
    *out = RawHand{};
    out->readable = false;
    return false;
  }
  std::memcpy(&raw.statusBefore, raw.record + kPoseStatusOffset, kWordBytes);
  *out = raw;
  return true;
}

bool TornReadStable(const RawHand& raw) noexcept {
  return raw.trackedBefore == raw.trackedAfter && raw.statusBefore == raw.statusAfter;
}

HandSample DecodeHand(const RawHand& raw) noexcept {
  HandSample s;
  s.tracked = raw.trackedBefore;
  s.connected = raw.connected;
  s.valid = raw.valid;
  s.deviceId = raw.deviceId;
  std::memcpy(&s.status, raw.record + kPoseStatusOffset, kWordBytes);
  std::memcpy(s.quat, raw.record + kPoseQuatOffset, kQuatComponents * kWordBytes);
  std::memcpy(s.pos, raw.record + kPosePosOffset, kPosComponents * kWordBytes);
  std::memcpy(&s.buttons, raw.block + kBlockButtonsOffset, kWordBytes);
  std::memcpy(&s.index, raw.block + kBlockIndexOffset, kWordBytes);
  std::memcpy(&s.grip, raw.block + kBlockGripOffset, kWordBytes);
  std::memcpy(&s.stickX, raw.block + kBlockStickXOffset, kWordBytes);
  std::memcpy(&s.stickY, raw.block + kBlockStickYOffset, kWordBytes);
  return s;
}

void GameFacing(const HandSample& sample, float pos[kPosComponents], float quat[kQuatComponents]) noexcept {
  pos[kIdxX] = -sample.pos[kIdxX];
  pos[kIdxY] = sample.pos[kIdxY];
  pos[kIdxZ] = -sample.pos[kIdxZ];
  quat[kIdxX] = -sample.quat[kIdxX];
  quat[kIdxY] = sample.quat[kIdxY];
  quat[kIdxZ] = -sample.quat[kIdxZ];
  quat[kIdxW] = sample.quat[kIdxW];
}

bool QuatNormOk(const float quat[kQuatComponents]) noexcept {
  double sum = 0.0;
  for (std::size_t i = 0; i < kQuatComponents; ++i) sum += static_cast<double>(quat[i]) * static_cast<double>(quat[i]);
  return std::fabs(std::sqrt(sum) - kUnitNorm) <= kQuatNormTolerance;
}

void ReadFingerprints(const Window& codeA, const Window& codeB, const Window& table, std::uint64_t base,
                      FingerprintRead (&out)[kFingerprintCount]) noexcept {
  std::uint32_t a = 0;
  const bool readA = ReadU32(codeA, kFingerprintCodeA, &a);
  out[kCodeRowA] = FingerprintRead{"code A: the wrapper's prologue", kFingerprintCodeA, kExpectedCodeA,
                                   static_cast<std::uint64_t>(a), readA, readA && a == kExpectedCodeA};
  std::uint32_t b = 0;
  const bool readB = ReadU32(codeB, kFingerprintCodeB, &b);
  out[kCodeRowB] = FingerprintRead{"code B: the motion-controller store", kFingerprintCodeB, kExpectedCodeB,
                                   static_cast<std::uint64_t>(b), readB, readB && b == kExpectedCodeB};
  const std::uint64_t expectedPose[kTableWords] = {base + kExpectedPoseA, base + kExpectedPoseB, base + kExpectedPoseC};
  const char* const names[kTableWords] = {"pose A pointer (relocated)", "pose B pointer (relocated)", "pose C pointer (relocated)"};
  for (std::size_t i = 0; i < kTableWords; ++i) {
    std::uint64_t value = 0;
    const bool read = ReadU64(table, kFingerprintTable + kU64Bytes * static_cast<std::uint64_t>(i), &value);
    out[kTableRowFirst + i] = FingerprintRead{names[i], kFingerprintTable + kU64Bytes * static_cast<std::uint64_t>(i), expectedPose[i],
                                              value, read, read && value == expectedPose[i]};
  }
}

// ---- the sampler -----------------------------------------------------------------------------------------------------------------------------

Sampler::Sampler() : handCap_(kHandLinesPerWindow, kLineWindowMs), mcCap_(kMcLinesPerWindow, kLineWindowMs), hands_(kHands), devices_(kDeviceCount) {
  for (HandState& hand : hands_) {
    for (std::size_t i = 0; i < kHandFloats; ++i) hand.floats.emplace_back(HandEpsilon(i));
  }
  for (DeviceState& device : devices_) {
    for (std::size_t slot = 0; slot < kSlotCount; ++slot) device.slots.emplace_back(kSlotChangeEpsilon);
  }
}

int Sampler::Pass(const Window& image, const Window* devices, std::uint64_t nowMs, LineSink sink) {
  RawHand hands[kHands];
  for (std::size_t h = 0; h < kHands; ++h) ReadRawHand(image, h, &hands[h]);  // an unreadable hand is marked, and PassRaw skips it
  return PassRaw(hands, devices, nowMs, sink);
}

int Sampler::PassRaw(const RawHand (&hands)[kHands], const Window* devices, std::uint64_t nowMs, LineSink sink) {
  int written = 0;
  for (std::size_t h = 0; h < kHands; ++h) {
    const RawHand& raw = hands[h];
    if (!raw.readable) continue;
    if (!TornReadStable(raw)) {
      if (torn_ == 0) tornSinceMs_ = nowMs;
      ++torn_;
      continue;
    }
    const HandSample s = DecodeHand(raw);
    HandState& state = hands_[h];
    // The decision on a trial copy of the filters: the last logged values advance only when the line is written.
    bool changed = !state.logged || s.tracked != state.tracked || s.connected != state.connected || s.valid != state.valid ||
                   s.deviceId != state.deviceId || s.status != state.status || s.buttons != state.buttons;
    float values[kHandFloats] = {s.pos[kIdxX], s.pos[kIdxY], s.pos[kIdxZ], s.quat[kIdxX], s.quat[kIdxY],
                                 s.quat[kIdxZ], s.quat[kIdxW], s.index, s.grip, s.stickX, s.stickY};
    for (std::size_t i = 0; i < kHandFloats; ++i) {
      observe_log::ChangeFilter trial = state.floats[i];
      if (trial.Changed(values[i])) changed = true;  // every float is evaluated (no skip after the first change)
    }
    if (!changed) continue;
    const observe_log::RateCap::Verdict verdict = handCap_.Admit(nowMs);
    if (verdict.suppressed > 0) {
      sink(observe_log::Dump(SuppressedLine("hand", verdict.suppressed)), nevr_quest::LogLevel::kInfo);
      ++written;
    }
    if (!verdict.write) continue;
    for (std::size_t i = 0; i < kHandFloats; ++i) state.floats[i].Changed(values[i]);
    state.logged = true;
    state.tracked = s.tracked;
    state.connected = s.connected;
    state.valid = s.valid;
    state.deviceId = s.deviceId;
    state.status = s.status;
    state.buttons = s.buttons;
    sink(observe_log::Dump(HandLine(h, nowMs, s)), nevr_quest::LogLevel::kInfo);
    ++written;
  }
  if (devices == nullptr) return written;
  for (std::size_t k = 0; k < kDeviceCount; ++k) {
    const std::uint64_t at = kDeviceBase + kDeviceStride * static_cast<std::uint64_t>(k);
    std::int64_t key = kUnboundKey;
    if (!ReadI64(*devices, at + kDeviceKeyOffset, &key)) continue;
    if (key == kUnboundKey) continue;  // unbound: nothing is logged, and the last values are kept
    DeviceState& device = devices_[k];
    std::vector<SlotChange> changed;
    for (std::size_t slot = 0; slot < kSlotCount; ++slot) {
      if (slot == kUnusedSlot) continue;
      float value = 0.0f;
      if (!ReadF32(*devices, at + kDeviceSlotBase + kWordBytes * static_cast<std::uint64_t>(slot), &value)) continue;
      observe_log::ChangeFilter trial = device.slots[slot];
      if (trial.Changed(value)) changed.push_back(SlotChange{slot, value});
    }
    const bool keyChanged = !device.logged || key != device.key;
    if (!keyChanged && changed.empty()) continue;
    const observe_log::RateCap::Verdict verdict = mcCap_.Admit(nowMs);
    if (verdict.suppressed > 0) {
      sink(observe_log::Dump(SuppressedLine("mc", verdict.suppressed)), nevr_quest::LogLevel::kInfo);
      ++written;
    }
    if (!verdict.write) continue;
    for (const SlotChange& change : changed) device.slots[change.slot].Changed(change.value);
    device.logged = true;
    device.key = key;
    sink(observe_log::Dump(McLine(nowMs, k, key, changed)), nevr_quest::LogLevel::kInfo);
    ++written;
  }
  return written;
}

int Sampler::Flush(std::uint64_t nowMs, LineSink sink) {
  int written = 0;
  const std::uint64_t handSuppressed = handCap_.Flush(nowMs);
  if (handSuppressed > 0) {
    sink(observe_log::Dump(SuppressedLine("hand", handSuppressed)), nevr_quest::LogLevel::kInfo);
    ++written;
  }
  const std::uint64_t mcSuppressed = mcCap_.Flush(nowMs);
  if (mcSuppressed > 0) {
    sink(observe_log::Dump(SuppressedLine("mc", mcSuppressed)), nevr_quest::LogLevel::kInfo);
    ++written;
  }
  if (torn_ > 0 && nowMs >= tornSinceMs_ && nowMs - tornSinceMs_ >= kLineWindowMs) {
    sink(observe_log::Dump(TornLine(torn_)), nevr_quest::LogLevel::kInfo);
    torn_ = 0;
    ++written;
  }
  return written;
}

std::uint64_t Sampler::TornSamplesForTest() const noexcept { return torn_; }

// ---- the install -------------------------------------------------------------------------------------------------------------------------------

std::string StartLineText(build_variant::Variant variant, const char* version, const char* commit) {
  Json caps = Json::object();
  caps["hands"] = kHands;
  caps["pose_record_bytes"] = kPoseStride;
  caps["input_block_bytes"] = kBlockStride;
  caps["devices"] = kDeviceCount;
  caps["device_slots"] = kSlotCount;
  const std::string identity = std::string("NEVR-BUILD ") + version + " " + commit;
  Json line = observe_log::StartLine<Json>(build_variant::VariantName(variant), identity.c_str(), caps);
  line["sample_interval_ms"] = kSampleIntervalMs;
  line["missed_short_press_limit_ms"] = kMissedShortPressLimitMs;
  line["status"] = "inferred";
  Json offsets = Json::object();
  offsets["buttons"] = HexOffset(kBlockButtonsOffset);
  offsets["index_trigger"] = HexOffset(kBlockIndexOffset);
  offsets["grip_trigger"] = HexOffset(kBlockGripOffset);
  offsets["stick_x"] = HexOffset(kBlockStickXOffset);
  offsets["stick_y"] = HexOffset(kBlockStickYOffset);
  line["source_offsets"] = offsets;
  return observe_log::Dump(line);
}

void EmitLine(const std::string& line, nevr_quest::LogLevel level) { sentinel::Emit(level, line); }

std::size_t ReportFingerprints(const FingerprintRead (&rows)[kFingerprintCount], LineSink sink) {
  std::size_t failed = 0;
  for (const FingerprintRead& row : rows) {
    if (row.ok) continue;
    ++failed;
    Json line = observe_log::Line<Json>("observe_sampler", {observe_log::Text("result", "refused"), observe_log::Text("reason", "fingerprint"),
                                                            observe_log::Text("name", row.name)});
    const std::string va = HexU64(row.vaddr);
    const std::string want = HexU64(row.expected);
    const std::string got = row.readable ? HexU64(row.actual) : "unreadable";
    line["va"] = va;
    line["expected"] = want;
    line["actual"] = got;
    sink(observe_log::Dump(line), nevr_quest::LogLevel::kWarn);
  }
  return failed;
}

int PollOnceForTest() {
  if (g_sampler == nullptr) return 0;
  return Tick();
}

bool InstallAt(sentinel::ImageLookup lookup, build_variant::Variant variant, const char* version, const char* commit, LineSink sink,
               bool startThread) noexcept {
  if (variant != build_variant::Variant::kObserve) return false;
  try {
    sink(StartLineText(variant, version, commit), nevr_quest::LogLevel::kInfo);
    const char* expected = sentinel::pinned::LibR15PatchedBuildId();
    sentinel::ElfImage image;
    if (!lookup(kLibR15Module, &image)) {
      WriteSampler(sink, "refused", "module_not_loaded", "", "", nevr_quest::LogLevel::kWarn);
      return false;
    }
    char id[kBuildIdBytes] = {};
    if (!sentinel::ReadBuildId(image, id, sizeof id)) {
      WriteSampler(sink, "refused", "build_id_unreadable", expected, "", nevr_quest::LogLevel::kWarn);
      return false;
    }
    if (std::strcmp(id, expected) != 0) {
      WriteSampler(sink, "refused", "build_id_mismatch", expected, id, nevr_quest::LogLevel::kWarn);
      return false;
    }
    const std::uintptr_t base = image.base;
    if (!MakeWindows(base)) {
      WriteSampler(sink, "refused", "not_readable", "", "", nevr_quest::LogLevel::kWarn);
      return false;
    }
    FingerprintRead rows[kFingerprintCount];
    ReadFingerprints(g_codeA, g_codeB, g_table, static_cast<std::uint64_t>(base), rows);
    if (ReportFingerprints(rows, sink) > 0) return false;
    g_sink = sink;
    delete g_sampler;
    g_sampler = new Sampler();
    g_deviceSet = kNoAddress;
    g_devicesOk = false;
    if (startThread) {
      pthread_t thread;
      const int rc = pthread_create(&thread, nullptr, &PollerMain, nullptr);
      if (rc != 0) {
        WriteSampler(sink, "refused", "poller_not_started", "", std::to_string(rc), nevr_quest::LogLevel::kError);
        return false;
      }
      pthread_setname_np(thread, "nevr-observe");
    }
    sink(observe_log::Dump(observe_log::Line<Json>("observe_sampler", {observe_log::Text("result", "started")})),
         nevr_quest::LogLevel::kInfo);
    return true;
  } catch (const std::exception&) {
    sentinel::EmitFixed(nevr_quest::LogLevel::kError, "observe_sampler: the install threw and the sampler is not started");
    return false;
  }
}

bool Install(build_variant::Variant variant, const char* version, const char* commit) noexcept {
  return InstallAt(&sentinel::FindLoadedImage, variant, version, commit, &EmitLine, true);
}

}  // namespace nevr_quest::observe_sampler
