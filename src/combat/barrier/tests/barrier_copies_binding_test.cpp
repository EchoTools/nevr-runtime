// Tests for the PC binding of the barrier copies (src/runtime/combat/bindings/barrier_copies.cpp): the four detour rows (two
// copies, two priming ShowModel nodes each), their pins against the stock file, the pins' match and mismatch on a fake image,
// and the four detours run on a fake image. The binding is included whole, so the detours are compiled from the source the PC
// build compiles; its edges (Log, the script hook table's Register and LoadedBase) are doubles defined below. Native: no
// Windows header and no Wine. The table's own check and install under MinHook are test_script_hooks (Wine).
//
// The stock bytes are tied to the file, not to the binding: kFileHashA and kFileHashB are the 64-bit FNV-1a of the 240 bytes at
// VA 0x1800065F0 and 0x180007480 of b87ba2039b049d5e.dll (sha256
// c24170ec292ae30d8d8923348b2dbbf9bd4db4bf79d3f922623bb0d2e1129a2b, the stock barrier the copies are made of), computed from
// the bytes revault_read_memory returned for those VAs.
#include "runtime/combat/bindings/barrier_copies.cpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace {

// The edges the binding reaches. Each double keeps its own record.
std::vector<std::string> g_logged;
std::vector<nevr_script_hooks::Hook> g_rows;
std::size_t g_register_calls = 0;
void* g_loaded_base = nullptr;
std::vector<std::uint64_t> g_base_asked;

}  // namespace

void Log(EchoVR::LogLevel level, const char* format, ...) {
  (void)level;
  g_logged.emplace_back(format);
}

namespace nevr_script_hooks {
void Register(const Hook* rows, std::size_t count) {
  ++g_register_calls;
  for (std::size_t i = 0; i < count; ++i) g_rows.push_back(rows[i]);
}
void* LoadedBase(std::uint64_t script) {
  g_base_asked.push_back(script);
  return g_loaded_base;
}
}  // namespace nevr_script_hooks

namespace {

namespace binding = nevr_combat::binding_barrier_copies;
namespace rules = nevr_combat::barrier_copies_rules;

// The values the binding must carry, pinned as literals (the stock file's; see the header comment).
constexpr std::uint64_t kSmoke = 0x94ba7ca09dcf7b0bULL;  // mp_combat_ability_smoke, UMBRAL VEIL's copy
constexpr std::uint64_t kPoint = 0x94ba7ca39fc97e1aULL;  // mp_combat_ability_point, NEUTRON's copy
constexpr std::uint32_t kRvaA = 0x65F0;
constexpr std::uint32_t kRvaB = 0x7480;
constexpr std::size_t kBodyLen = 240;
constexpr std::uint64_t kFileHashA = 0x41ca5434bdc2bbffULL;
constexpr std::uint64_t kFileHashB = 0x393056a2f0407cdcULL;
constexpr std::uint64_t kFnvOffset = 0xcbf29ce484222325ULL;
constexpr std::uint64_t kFnvPrime = 0x100000001b3ULL;
constexpr std::size_t kRowCount = 4;
constexpr std::size_t kBlockWords = 3;
// The stock show store inside each body: `c6 44 24 48 01` at +0x78 (0x180006668 - 0x1800065F0).
constexpr std::size_t kShowImmOffset = 0x7C;
constexpr std::uint8_t kStockShowImm = 0x01;
constexpr std::uint8_t kCatShowImm = 0x00;
constexpr std::uint64_t kModelA = 0x4aa624c591ce1ddaULL;
constexpr std::uint64_t kModelB = 0x24fc2eb812572ff7ULL;
constexpr std::size_t kImageSize = 0x10000;
constexpr std::int64_t kPullResult = 9;
constexpr std::int64_t kOriginalResult = 77;
constexpr std::int64_t kOtherOriginalResult = 78;
constexpr std::uint32_t kPullSlot = 0xE0B8;
constexpr std::uint32_t kShowSlot = 0xE3E0;
constexpr std::uint32_t kBlockSlot = 0xE0A0;
constexpr std::uint32_t kModelSlot = 0xE4C8;

std::uint64_t Fnv(const std::uint8_t* p, std::size_t n) {
  std::uint64_t h = kFnvOffset;
  for (std::size_t i = 0; i < n; ++i) h = (h ^ p[i]) * kFnvPrime;
  return h;
}

void ResetAll() {
  g_logged.clear();
  g_rows.clear();
  g_register_calls = 0;
  g_loaded_base = nullptr;
  g_base_asked.clear();
  binding::ResetForTest();
}

// The fake slots a detour calls through the fake image.
std::vector<std::uint64_t> g_models;
std::vector<std::uint8_t> g_shows;
std::int64_t FakePull(rules::NodeThread*, std::int32_t) { return kPullResult; }
void FakeSet(void*, std::uint32_t, const void*) {}
void FakeModel(void*, std::uint32_t, const void* v) {
  std::uint64_t m = 0;
  std::memcpy(&m, v, sizeof m);
  g_models.push_back(m);
}
void FakeShow(void*, std::uint32_t, const void* v) { g_shows.push_back(*static_cast<const std::uint8_t*>(v)); }
std::int64_t FakeOriginal(rules::NodeThread*) { return kOriginalResult; }
std::int64_t FakeOtherOriginal(rules::NodeThread*) { return kOtherOriginalResult; }

struct FakeImage {
  std::vector<std::uint8_t> bytes = std::vector<std::uint8_t>(kImageSize, 0);
  FakeImage() {
    const rules::PullFn pull = &FakePull;
    const rules::SetParamFn set = &FakeSet;
    const rules::SetParamFn model = &FakeModel;
    const rules::SetParamFn show = &FakeShow;
    std::memcpy(bytes.data() + kPullSlot, &pull, sizeof pull);
    std::memcpy(bytes.data() + kBlockSlot, &set, sizeof set);
    std::memcpy(bytes.data() + kModelSlot, &model, sizeof model);
    std::memcpy(bytes.data() + kShowSlot, &show, sizeof show);
  }
};

// A thread with a pending count, so a detour takes the send path.
struct FakeThread {
  alignas(std::uint64_t) std::uint8_t config[nevr_combat::barrier_copies_targets::kConfigBlockOffset + sizeof(std::uint64_t) * kBlockWords] = {};
  alignas(std::uint64_t) std::uint8_t graph[nevr_combat::barrier_copies_targets::kGraphConfigOffset + sizeof(void*)] = {};
  rules::NodeThread thread{};
  FakeThread() {
    const std::uint8_t* c = config;
    std::memcpy(graph + nevr_combat::barrier_copies_targets::kGraphConfigOffset, &c, sizeof c);
    thread.graph = graph;
    thread.pending = 1;
  }
};

const nevr_script_hooks::Hook* RowAt(std::uint64_t script, std::uint32_t rva) {
  for (const auto& r : g_rows) {
    if (r.script == script && r.rva == rva) return &r;
  }
  return nullptr;
}

}  // namespace

// Register, called twice, hands the table four detour rows in one call (the second call adds nothing) and logs one Info line.
TEST(BarrierCopiesBinding, RegistersFourDetourRowsOnceAndLogsIt) {
  ResetAll();
  binding::Register();
  binding::Register();
  EXPECT_EQ(g_register_calls, 1U);
  ASSERT_EQ(g_rows.size(), kRowCount);
  for (const std::uint64_t script : {kSmoke, kPoint}) {
    for (const std::uint32_t rva : {kRvaA, kRvaB}) {
      SCOPED_TRACE(::testing::Message() << std::hex << script << " rva " << rva);
      const nevr_script_hooks::Hook* r = RowAt(script, rva);
      ASSERT_NE(r, nullptr);
      EXPECT_NE(r->detour, nullptr);
      EXPECT_NE(r->original, nullptr);
      EXPECT_NE(r->name, nullptr);
      ASSERT_EQ(r->expected_len, kBodyLen);
      EXPECT_EQ(Fnv(r->expected, r->expected_len), rva == kRvaA ? kFileHashA : kFileHashB);
    }
  }
  ASSERT_EQ(g_logged.size(), 1U);
  EXPECT_NE(g_logged[0].find("[NEVR.COMBAT] barrier copies"), std::string::npos);
}

// Each row's pin is checked byte for byte (nevr::ValidatePrologue in the table): the stock body in a fake image matches, and
// the same image with Cat's show byte (0 at the store's immediate) does not, so a copy already patched in its file is refused.
TEST(BarrierCopiesBinding, ThePinMatchesTheStockBodyAndRefusesAChangedByte) {
  ResetAll();
  binding::Register();
  for (const auto& r : g_rows) {
    std::vector<std::uint8_t> image(kImageSize, 0);
    std::memcpy(image.data() + r.rva, r.expected, r.expected_len);
    EXPECT_EQ(std::memcmp(image.data() + r.rva, r.expected, r.expected_len), 0) << r.name;
    ASSERT_EQ(image[r.rva + kShowImmOffset], kStockShowImm) << r.name;
    image[r.rva + kShowImmOffset] = kCatShowImm;
    EXPECT_NE(std::memcmp(image.data() + r.rva, r.expected, r.expected_len), 0) << r.name;
  }
}

// Each detour runs the node on the slots of its own copy's loaded image, with its node's model and show = 0, and returns Pull.
TEST(BarrierCopiesBinding, EachDetourRunsTheNodeOnItsCopysImageWithShowZero) {
  ResetAll();
  binding::Register();
  FakeImage image;
  g_loaded_base = image.bytes.data();
  for (const std::uint64_t script : {kSmoke, kPoint}) {
    for (const std::uint32_t rva : {kRvaA, kRvaB}) {
      SCOPED_TRACE(::testing::Message() << std::hex << script << " rva " << rva);
      g_models.clear();
      g_shows.clear();
      g_base_asked.clear();
      const nevr_script_hooks::Hook* r = RowAt(script, rva);
      ASSERT_NE(r, nullptr);
      FakeThread t;
      const auto detour = reinterpret_cast<rules::NodeFn>(r->detour);
      EXPECT_EQ(detour(&t.thread), kPullResult);
      ASSERT_EQ(g_base_asked.size(), 1U);
      EXPECT_EQ(g_base_asked[0], script);
      ASSERT_EQ(g_models.size(), 1U);
      EXPECT_EQ(g_models[0], rva == kRvaA ? kModelA : kModelB);
      ASSERT_EQ(g_shows.size(), 1U);
      EXPECT_EQ(g_shows[0], kCatShowImm);
    }
  }
}

// A detour that finds no loaded image for its copy runs the stock node through the table's trampoline and returns its result.
TEST(BarrierCopiesBinding, ADetourWithNoLoadedImageRunsTheStockNode) {
  ResetAll();
  binding::Register();
  g_loaded_base = nullptr;
  // Every row's trampoline is another function, except the row under test: a detour that calls another row's trampoline fails.
  for (const auto& r : g_rows) *r.original = reinterpret_cast<void*>(&FakeOtherOriginal);
  for (const auto& r : g_rows) {
    *r.original = reinterpret_cast<void*>(&FakeOriginal);
    FakeThread t;
    const auto detour = reinterpret_cast<rules::NodeFn>(r.detour);
    EXPECT_EQ(detour(&t.thread), kOriginalResult) << r.name;
    *r.original = reinterpret_cast<void*>(&FakeOtherOriginal);
  }
}
