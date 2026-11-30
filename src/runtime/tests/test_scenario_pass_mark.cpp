// The scenario control op pass_mark (#2875, brief 20, B1 harness): its JSON parses to an edge and a pass index, a bad edge or
// index is refused, and its line is the text the harness reads ("pass start n=<k>" / "pass end n=<k>").

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "runtime/scenario/local_equip_read.h"
#include "runtime/scenario/local_setter_probe.h"
#include "runtime/scenario/scenario_protocol.h"

namespace proto = nevr_scenario_protocol;

namespace {

constexpr std::uint32_t kPassIndex = 3;
constexpr std::uint32_t kFirstPass = 0;
constexpr std::uint64_t kOverTheBound = proto::kMaxPassIndex + 1;

}  // namespace

TEST(PassMark, ParsesAStartAndAnEndWithItsIndex) {
  proto::Command cmd;
  std::string error;
  ASSERT_TRUE(proto::ParseCommand(R"({"op":"pass_mark","edge":"start","n":3})", &cmd, &error)) << error;
  EXPECT_EQ(cmd.op, proto::Op::kPassMark);
  EXPECT_EQ(cmd.passEdge, "start");
  EXPECT_EQ(cmd.passIndex, kPassIndex);

  ASSERT_TRUE(proto::ParseCommand(R"({"op":"pass_mark","edge":"end","n":0})", &cmd, &error)) << error;
  EXPECT_EQ(cmd.passEdge, "end");
  EXPECT_EQ(cmd.passIndex, kFirstPass);
}

TEST(PassMark, RefusesAnEdgeThatIsNeitherStartNorEnd) {
  proto::Command cmd;
  std::string error;
  EXPECT_FALSE(proto::ParseCommand(R"({"op":"pass_mark","edge":"middle","n":3})", &cmd, &error));
  EXPECT_NE(error.find("edge"), std::string::npos) << error;
  EXPECT_FALSE(proto::ParseCommand(R"({"op":"pass_mark","n":3})", &cmd, &error));
}

TEST(PassMark, RefusesAnIndexThatIsMissingNegativeTextOrOverTheBound) {
  proto::Command cmd;
  std::string error;
  EXPECT_FALSE(proto::ParseCommand(R"({"op":"pass_mark","edge":"start"})", &cmd, &error));
  EXPECT_NE(error.find("\"n\""), std::string::npos) << error;
  EXPECT_FALSE(proto::ParseCommand(R"({"op":"pass_mark","edge":"start","n":-1})", &cmd, &error));
  EXPECT_FALSE(proto::ParseCommand(R"({"op":"pass_mark","edge":"start","n":"3"})", &cmd, &error));
  const std::string over = R"({"op":"pass_mark","edge":"start","n":)" + std::to_string(kOverTheBound) + "}";
  EXPECT_FALSE(proto::ParseCommand(over, &cmd, &error));
}

TEST(PassMark, AcceptsTheBoundItself) {
  proto::Command cmd;
  std::string error;
  const std::string atBound = R"({"op":"pass_mark","edge":"end","n":)" + std::to_string(proto::kMaxPassIndex) + "}";
  ASSERT_TRUE(proto::ParseCommand(atBound, &cmd, &error)) << error;
  EXPECT_EQ(cmd.passIndex, proto::kMaxPassIndex);
}

TEST(PassMark, ItsLineIsTheTextTheHarnessReads) {
  EXPECT_EQ(proto::PassMarkerText("start", kPassIndex), "pass start n=3");
  EXPECT_EQ(proto::PassMarkerText("end", kFirstPass), "pass end n=0");
}

// The local tac-mod read (#2875, U5): the record read through fake memory, the refusals, the line and the phase label.
namespace {

namespace er = nevr_equipment_refire;
namespace local = nevr_scenario_local_equip;

// Blocks of bytes at fixed addresses. A read succeeds only when the whole range lies in one block.
class FakeMemory {
 public:
  void Put(std::uintptr_t at, const void* data, std::size_t size) {
    const auto* bytes = static_cast<const std::uint8_t*>(data);
    blocks_[at].assign(bytes, bytes + size);
  }
  template <typename T>
  void PutValue(std::uintptr_t at, T value) {
    Put(at, &value, sizeof value);
  }
  bool operator()(std::uintptr_t address, void* out, std::size_t size) const {
    for (const auto& [base, bytes] : blocks_) {
      if (address >= base && address + size <= base + bytes.size()) {
        std::memcpy(out, bytes.data() + (address - base), size);
        return true;
      }
    }
    return false;
  }

 private:
  std::map<std::uintptr_t, std::vector<std::uint8_t>> blocks_;
};

// The local-entry read's index table layout (runtime/combat/tac_pick.cpp): the entry for index i is at table + i * 4. The test pins that layout itself,
// not the header's constant, so a changed stride in the header is caught.
constexpr std::size_t kTableStride = 4;
constexpr std::uintptr_t kComponent = 0x10000;
constexpr std::uintptr_t kTable = 0x20000;
constexpr std::uintptr_t kRecords = 0x30000;
constexpr std::uint32_t kLocalIndex = 3;
constexpr std::uint16_t kDense = 2;
constexpr std::uint64_t kUmbralVeil = 0xe32dc7c9d4804fb5ULL;
constexpr std::uint64_t kWeaponValue = 0x1111111111111111ULL;

// A component whose table maps the local index to record kDense, and whose record holds the tac mod at its value offset (and a
// different weapon value at the weapon's offset, so a read of the wrong field gives a different answer).
FakeMemory LocalComponent() {
  FakeMemory mem;
  std::vector<std::uint8_t> component(0x200, 0);
  const std::uintptr_t table = kTable;
  const std::uintptr_t records = kRecords;
  std::memcpy(component.data() + er::kIndexTableOffset, &table, sizeof table);
  std::memcpy(component.data() + er::kRecordsOffset, &records, sizeof records);
  mem.Put(kComponent, component.data(), component.size());

  std::vector<std::uint8_t> index(static_cast<std::size_t>(kLocalIndex + 1) * kTableStride, 0);
  std::memcpy(index.data() + kLocalIndex * kTableStride, &kDense, sizeof kDense);
  mem.Put(kTable, index.data(), index.size());

  std::vector<std::uint8_t> recs(static_cast<std::size_t>(kDense + 1) * er::kRecordStride, 0);
  std::memcpy(recs.data() + kDense * er::kRecordStride + er::kRecordValueOffset[0], &kWeaponValue, sizeof kWeaponValue);
  std::memcpy(recs.data() + kDense * er::kRecordStride + er::kRecordValueOffset[1], &kUmbralVeil, sizeof kUmbralVeil);
  mem.Put(kRecords, recs.data(), recs.size());
  return mem;
}

}  // namespace

TEST(LocalEquipRead, ReadsTheTacModOfTheLocalRecordNotItsWeapon) {
  const FakeMemory mem = LocalComponent();
  std::uint64_t tac = 0;
  std::string why;
  ASSERT_TRUE(local::LocalTacMod(mem, kComponent, kLocalIndex, &tac, &why)) << why;
  EXPECT_EQ(tac, kUmbralVeil);
  EXPECT_NE(tac, kWeaponValue);
}

TEST(LocalEquipRead, NoLocalPlayerIsRefused) {
  const FakeMemory mem = LocalComponent();
  std::uint64_t tac = 0;
  std::string why;
  EXPECT_FALSE(local::LocalTacMod(mem, kComponent, 0xffffU, &tac, &why));
  EXPECT_NE(why.find("no local record"), std::string::npos) << why;
}

TEST(LocalEquipRead, AnAbsentComponentIsRefused) {
  const FakeMemory mem = LocalComponent();
  std::uint64_t tac = 0;
  std::string why;
  EXPECT_FALSE(local::LocalTacMod(mem, 0, kLocalIndex, &tac, &why));
  EXPECT_NE(why.find("no local record"), std::string::npos) << why;
}

TEST(LocalEquipRead, AComponentWithoutItsIndexTableIsRefused) {
  FakeMemory mem;
  std::vector<std::uint8_t> component(0x200, 0);  // the table and the records are both null
  mem.Put(kComponent, component.data(), component.size());
  std::uint64_t tac = 0;
  std::string why;
  EXPECT_FALSE(local::LocalTacMod(mem, kComponent, kLocalIndex, &tac, &why));
  EXPECT_NE(why.find("no index table"), std::string::npos) << why;
}

TEST(LocalEquipRead, AnUnreadableRecordIsRefused) {
  // The local record lies past the block the test wrote: the read fails and nothing is returned.
  FakeMemory without_records;
  std::vector<std::uint8_t> component(0x200, 0);
  const std::uintptr_t table = kTable;
  const std::uintptr_t records = kRecords + 0x100000;  // a block nobody wrote
  std::memcpy(component.data() + er::kIndexTableOffset, &table, sizeof table);
  std::memcpy(component.data() + er::kRecordsOffset, &records, sizeof records);
  without_records.Put(kComponent, component.data(), component.size());
  std::vector<std::uint8_t> index(static_cast<std::size_t>(kLocalIndex + 1) * kTableStride, 0);
  std::memcpy(index.data() + kLocalIndex * kTableStride, &kDense, sizeof kDense);
  without_records.Put(kTable, index.data(), index.size());
  std::uint64_t tac = 0;
  std::string why;
  EXPECT_FALSE(local::LocalTacMod(without_records, kComponent, kLocalIndex, &tac, &why));
  EXPECT_NE(why.find("unreadable"), std::string::npos) << why;
}

TEST(LocalEquipRead, TheLogLineIsTheFixedText) {
  EXPECT_EQ(local::LocalEquipLine("client", "before", "UMBRAL VEIL (smoke)"),
            "[NEVR.SCENARIO] local equipment record: role=client phase=before tac_mod=UMBRAL VEIL (smoke) source=local record");
  EXPECT_EQ(local::LocalEquipLine("client", "after", "0xe32dc7c9d4804fb5"),
            "[NEVR.SCENARIO] local equipment record: role=client phase=after tac_mod=0xe32dc7c9d4804fb5 source=local record");
}

TEST(LocalEquipRead, APhaseLabelIsOneToThirtyTwoLetterDigitOrUnderscore) {
  EXPECT_TRUE(nevr_scenario_protocol::IsPhaseLabel("before"));
  EXPECT_TRUE(nevr_scenario_protocol::IsPhaseLabel("after_select_2"));
  EXPECT_TRUE(nevr_scenario_protocol::IsPhaseLabel(std::string(32, 'a')));
  EXPECT_FALSE(nevr_scenario_protocol::IsPhaseLabel(""));
  EXPECT_FALSE(nevr_scenario_protocol::IsPhaseLabel(std::string(33, 'a')));
  EXPECT_FALSE(nevr_scenario_protocol::IsPhaseLabel("a b"));
  EXPECT_FALSE(nevr_scenario_protocol::IsPhaseLabel("x-y"));
  EXPECT_FALSE(nevr_scenario_protocol::IsPhaseLabel("x=y"));
}

TEST(LocalEquipRead, TheReadOpParsesItsPhaseAndRefusesAMissingOne) {
  nevr_scenario_protocol::Command cmd;
  std::string error;
  ASSERT_TRUE(nevr_scenario_protocol::ParseCommand(R"({"op":"read_local_equip","phase":"before"})", &cmd, &error)) << error;
  EXPECT_EQ(cmd.op, nevr_scenario_protocol::Op::kReadLocalEquip);
  EXPECT_EQ(cmd.localPhase, "before");
  EXPECT_FALSE(nevr_scenario_protocol::ParseCommand(R"({"op":"read_local_equip"})", &cmd, &error));
  EXPECT_NE(error.find("phase"), std::string::npos) << error;
  EXPECT_FALSE(nevr_scenario_protocol::ParseCommand(R"({"op":"read_local_equip","phase":"a b"})", &cmd, &error));
}

namespace {

// Fake memory: the 32-bit words at component+0x130 for each component (absent components are unreadable).
struct FakeComponents {
  std::map<std::uint64_t, std::uint32_t> indexWord;
  bool Read(std::uint64_t address, std::uint32_t* out) const {
    for (const auto& c : indexWord) {
      if (address == c.first + 0x130) {  // the game's own offset (runtime/combat/tac_pick.cpp), pinned here, not taken from the header
        *out = c.second;
        return true;
      }
    }
    return false;
  }
};

struct Probe {
  std::vector<std::string> lines;
  bool Call(const FakeComponents& mem, std::uint64_t component, std::uint32_t handle, std::uint64_t value) {
    return nevr_scenario_setter_probe::OnTacModSet(
        [&](std::uint64_t address, std::uint32_t* out) { return mem.Read(address, out); },
        [](std::uint64_t) { return std::string("UMBRAL VEIL (smoke)"); },
        [&](const std::string& line) { lines.push_back(line); }, component, handle, value);
  }
};

constexpr std::uint64_t kComponentA = 0x1000;
constexpr std::uint64_t kComponentB = 0x2000;

}  // namespace

TEST(SetterProbe, LocalSetWritesOneLineWithTheValueName) {
  FakeComponents mem;
  mem.indexWord[kComponentA] = 0x00000003;  // local index 3
  Probe p;
  EXPECT_TRUE(p.Call(mem, kComponentA, 0x00020003, 0xe32dc7c9d4804fb5ull));
  ASSERT_EQ(p.lines.size(), 1u);
  EXPECT_EQ(p.lines[0], "[NEVR.SCENARIO] local tac mod set value=UMBRAL VEIL (smoke) component=0x0000000000001000");
}

TEST(SetterProbe, ACallForAnotherPlayerWritesNothing) {
  FakeComponents mem;
  mem.indexWord[kComponentA] = 0x00000003;
  Probe p;
  EXPECT_FALSE(p.Call(mem, kComponentA, 0x00020004, 0xe32dc7c9d4804fb5ull));  // sparse index 4, the local one is 3
  EXPECT_TRUE(p.lines.empty());
}

TEST(SetterProbe, AComponentWithNoLocalPlayerWritesNothing) {
  FakeComponents mem;
  mem.indexWord[kComponentA] = 0x0000ffff;  // FFFFh: no player in this component
  Probe p;
  EXPECT_FALSE(p.Call(mem, kComponentA, 0x0000ffff, 0xe32dc7c9d4804fb5ull));
  EXPECT_TRUE(p.lines.empty());
}

TEST(SetterProbe, AnUnreadableComponentWritesNothing) {
  FakeComponents mem;  // kComponentB is not in the map: its index word cannot be read
  Probe p;
  EXPECT_FALSE(p.Call(mem, kComponentB, 0x00000000, 0xe32dc7c9d4804fb5ull));  // handle 0: a zero word would match it if read were ignored
  EXPECT_TRUE(p.lines.empty());
}

TEST(SetterProbe, ANullComponentWritesNothing) {
  FakeComponents mem;
  mem.indexWord[0] = 0x00000003;  // even a readable word at 0x130 does not make the null component a player's
  Probe p;
  EXPECT_FALSE(p.Call(mem, 0, 0x00000003, 0xe32dc7c9d4804fb5ull));
  EXPECT_TRUE(p.lines.empty());
}

TEST(SetterProbe, EachLocalCallWritesItsOwnLine) {
  FakeComponents mem;
  mem.indexWord[kComponentA] = 0x00000003;
  Probe p;
  EXPECT_TRUE(p.Call(mem, kComponentA, 0x00020003, 1));
  EXPECT_TRUE(p.Call(mem, kComponentA, 0x00010003, 2));  // a different generation of the same sparse index is the same player
  EXPECT_EQ(p.lines.size(), 2u);
}

TEST(SetterProbe, TheHandlesGenerationIsIgnored) {
  EXPECT_TRUE(nevr_scenario_setter_probe::IsLocalSet(0x00000003, 0x7fff0003));
  EXPECT_FALSE(nevr_scenario_setter_probe::IsLocalSet(0x00000003, 0x00030004));
}
