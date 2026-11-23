// Host test of the season verdict and the language add (src/quest/combat/season.cpp, ported from KotovR's afk_season.cpp at cae98284). Fake
// files and fake engine memory; the sentinel's line sink is captured. The test pins: the marker's three outcomes (legacy, two markers, one valid),
// the table's defects, the engine's words, slot and early-check refusals, the fx answers and liveness, the hash decision, the language add's
// order (the language add first, then the hash, the engine's paths and the add itself) and the md5 of a known table.
//
// The hook (C1): the real wrapper through the thunk's entry into the AddPackage JUMP_SLOT of a libr15 image built in memory (combat_libr15_image.h), against
// a fake AddPackage called from two call sites (the language add's and another), and the device's file and memory reads on real files and memory.
//
// Built and run by `just test-quest-combat season`.
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "quest/combat/season.h"
#include "quest/combat/season_targets.h"
#include "quest/sentinel/hook_log.h"
#include "quest/tests/combat_libr15_image.h"
#include "quest/tests/run_scratch.h"
#include "quest/tests/test_check.h"

namespace {

namespace season = nevr_quest::combat::season;
namespace at = nevr_quest::combat::season::targets;

constexpr std::uintptr_t kBase = 0x7000000000ULL;      // libr15's base in the fake engine
constexpr std::uintptr_t kFtAddr = 0x2000000ULL;       // CFileTypes, a fake heap object
constexpr std::uintptr_t kRmAddr = 0x3000000ULL;       // CResourceManager
constexpr std::uintptr_t kManAddr = 0x4000000ULL;      // CPackageManifest
constexpr std::uintptr_t kRootAddr = 0x5000000ULL;     // the manifest's root string
constexpr std::uintptr_t kProjAddr = 0x6000000ULL;     // the project string
constexpr std::uintptr_t kOutAddr = 0x7000000ULL;      // the output dir string
constexpr std::uint64_t kRowName = 0x0123456789abcdefULL;
constexpr const char* kRowNameHex = "0123456789abcdef";
constexpr const char* kManMd5 = "00112233445566778899aabbccddeeff";
constexpr const char* kPkgMd5 = "ffeeddccbbaa99887766554433221100";
constexpr std::uint64_t kManSize = 10;
constexpr std::uint64_t kPkgSize = 20;
constexpr const char* kPkg = "com.example.quest";
constexpr const char* kLibrary = "/data/app/com.example.quest-1/lib/arm64/libr15.so";  // libr15's image name: the table is beside it
constexpr const char* kTablePath = "/data/app/com.example.quest-1/lib/arm64/libafkseason.so";
constexpr const char* kWrongLibrary = "/sdcard/not-the-loader.so";  // a Setup's library path, which the install does not read
constexpr const char* kDataDirRel = "files/_data/5932408047/rad15/android";
constexpr const char* kOutDir = "/sdcard/Android/media/com.example.quest/files/_data/5932408047";
constexpr const char* kProjName = "rad15";
constexpr const char* kRootName = "android";
// md5 of the table text below (md5sum): one row, and the header alone (see the known-answer test)
constexpr const char* kTableMd5 = "6887c74c66927fd97f4cfb5dcc99e30d";
constexpr const char* kHeaderMd5 = "16b56081281d5fcaa86ecff72c0ae64e";
constexpr const char* kValidTable = "AFKSEASON 1\nxmas 0123456789abcdef 00112233445566778899aabbccddeeff 10 1 ffeeddccbbaa99887766554433221100 20\n";
constexpr const char* kFxSeason0 = "xmassnow.on xmasfx.on xmasfx29.on xmasfx29c.on";
constexpr std::uint64_t kDev = 1, kIno = 2, kIno2 = 3;
constexpr std::int64_t kMtime = 4, kMtimeNs = 5;
constexpr std::uint64_t kAddOkReturn = 0, kAddBadReturn = 7;
constexpr int kLangOk = 0, kLangBad = 2;
constexpr int kTwoRows = 2;  // rows of a table that names one row twice

std::vector<std::string> g_lines;
void Capture(sentinel::LogLevel, const char* line) { g_lines.push_back(line); }

// Whether any captured line has the event and the key:value pair.
bool Logged(const char* event, const char* key, const char* value) {
  const std::string ev = std::string("\"event\":\"") + event + "\"";
  const std::string kv = std::string("\"") + key + "\":\"" + value + "\"";
  for (const std::string& l : g_lines)
    if (l.find(ev) != std::string::npos && l.find(kv) != std::string::npos) return true;
  return false;
}

// A line of the event whose text holds `needle`.
bool AnyLine(const char* event, const char* needle) {
  const std::string ev = std::string("\"event\":\"") + event + "\"";
  for (const std::string& l : g_lines)
    if (l.find(ev) != std::string::npos && l.find(needle) != std::string::npos) return true;
  return false;
}
std::size_t CountOf(const char* event) {
  std::size_t n = 0;
  const std::string ev = std::string("\"event\":\"") + event + "\"";
  for (const std::string& l : g_lines)
    if (l.find(ev) != std::string::npos) ++n;
  return n;
}
std::string LineOf(const char* event) {
  const std::string ev = std::string("\"event\":\"") + event + "\"";
  for (const std::string& l : g_lines)
    if (l.find(ev) != std::string::npos) return l.substr(l.find("\"event\""));
  return "";
}

// -- fake files --------------------------------------------------------------------------------------------------------------
struct FakeFiles : season::Files {
  std::vector<std::string> exists;
  std::vector<std::pair<std::string, season::FileId>> stats;
  std::vector<std::pair<std::string, std::string>> md5s;
  std::vector<std::string> writable;
  std::string tableText;
  season::TableStatus tableStatus = season::TableStatus::kOk;  // what ReadTable answers, for any path
  int tableErr = 0;
  std::size_t tableReads = 0;
  std::string lastTablePath;  // the path the verdict asked ReadTable for
  useconds_t md5DelayUs = 0;  // a slow disk: each Md5 sleeps this long

  bool Has(const std::string& p) const {
    for (const auto& e : exists)
      if (e == p) return true;
    return false;
  }
  const season::FileId* Find(const char* p) const {
    for (const auto& e : stats)
      if (e.first == p) return &e.second;
    return nullptr;
  }
  bool Exists(const char* path) override { return Has(path) || Find(path) != nullptr; }
  bool Stat(const char* path, season::FileId* id) override {
    const season::FileId* f = Find(path);
    if (f == nullptr) return false;
    *id = *f;
    return true;
  }
  bool Md5(const char* path, char out[season::kMd5HexBytes]) override {
    if (md5DelayUs != 0) usleep(md5DelayUs);
    for (const auto& e : md5s)
      if (e.first == path) {
        std::snprintf(out, season::kMd5HexBytes, "%s", e.second.c_str());
        return true;
      }
    return false;
  }
  bool Writable(const char* path) override {
    for (const auto& w : writable)
      if (w == path) return true;
    return false;
  }
  // Accepts any path (the verdict's guards, not this fake, decide which paths are read) and records it.
  season::TableRead ReadTable(const char* path, char* buf, std::size_t cap) override {
    ++tableReads;
    lastTablePath = path;
    season::TableRead r;
    r.status = tableStatus;
    r.err = tableErr;
    r.size = static_cast<std::int64_t>(tableText.size());
    if (tableStatus != season::TableStatus::kOk) return r;
    if (tableText.size() > cap) {
      r.status = season::TableStatus::kBadSize;
      return r;
    }
    std::memcpy(buf, tableText.data(), tableText.size());
    r.got = tableText.size();
    return r;
  }
};

// -- fake engine memory: segments of bytes at addresses -----------------------------------------------------------------------
struct Segment {
  std::uintptr_t addr;
  std::string bytes;
};
struct FakeEngine : season::Engine {
  std::vector<Segment> segs;
  std::uintptr_t base = kBase;

  void Put(std::uintptr_t addr, const void* p, std::size_t n) {
    segs.push_back({addr, std::string(static_cast<const char*>(p), n)});
  }
  void PutWord(std::uintptr_t addr, std::uint32_t w) { Put(addr, &w, sizeof w); }
  void PutPtr(std::uintptr_t addr, std::uintptr_t v) { Put(addr, &v, sizeof v); }
  void PutStr(std::uintptr_t addr, const char* s) { Put(addr, s, std::strlen(s) + 1); }

  std::uintptr_t LibR15Base() override { return base; }
  bool Read(std::uintptr_t address, void* out, std::size_t length) override {
    for (auto it = segs.rbegin(); it != segs.rend(); ++it) {
      const Segment& s = *it;
      if (address >= s.addr && address + length <= s.addr + s.bytes.size()) {
        std::memcpy(out, s.bytes.data() + (address - s.addr), length);
        return true;
      }
    }
    return false;
  }
};

// Every libr15 word and string of the pinned list, at the fake base, as the real libr15 would hold them.
void PutCode(FakeEngine& e) {
  for (const at::Word& w : at::kWords) e.PutWord(e.base + w.vaddr, w.word);
  for (const at::Str& s : at::kStrings) e.PutStr(e.base + s.vaddr, s.text);
}

// The stock slot (AddPackage's JUMP_SLOT holds the stock function), no packages added, the engine's path globals set.
void PutEngineState(FakeEngine& e, std::uintptr_t slotValue, std::uintptr_t rmValue) {
  PutCode(e);
  e.PutPtr(e.base + at::kSlotAddVaddr, slotValue);
  e.PutPtr(e.base + at::kRmGlobalVaddr, rmValue);
  e.PutPtr(e.base + at::kFtGlobalVaddr, kFtAddr);
}

// The data-dir strings the language add reads: the out dir "<..>/5932408047", project "rad15", the manifest root "android".
void PutAddPaths(FakeEngine& e, const char* out, const char* proj, const char* root) {
  e.PutStr(kFtAddr + at::kFtOut, out);
  e.PutStr(kFtAddr + at::kFtProject, proj);
  e.PutPtr(kRmAddr + at::kRmManifest, kManAddr);
  e.PutPtr(kManAddr + at::kManRoot, kRootAddr);
  e.PutStr(kRootAddr, root);
}

// -- the valid world: marker, table, one row, the packages' files -------------------------------------------------------------
std::string Dir() { return std::string("/sdcard/Android/media/") + kPkg + "/" + kDataDirRel; }
std::string ManPath() { return Dir() + "/manifests/" + kRowNameHex; }
std::string PkgPath(unsigned i) { return Dir() + "/packages/" + kRowNameHex + "_" + std::to_string(i); }

void SeedWorld(FakeFiles& f, const char* table) {
  f.exists.push_back(std::string("/sdcard/Android/media/") + kPkg + "/files/afk/season.xmas");
  f.tableText = table;
  const season::FileId man{kDev, kIno, kManSize, kMtime, kMtimeNs};
  const season::FileId pkg{kDev, kIno2, kPkgSize, kMtime, kMtimeNs};
  f.stats.push_back({ManPath(), man});
  f.stats.push_back({PkgPath(0), pkg});
  f.md5s.push_back({ManPath(), kManMd5});
  f.md5s.push_back({PkgPath(0), kPkgMd5});
}

// the verdict's inputs: the package and the library path
season::Inputs Ins() {
  season::Inputs in;
  in.packageName = kPkg;
  in.libraryPath = kLibrary;
  return in;
}

// the valid engine: the stock slot, no packages added, the paths of the valid row
void SeedEngineValid(FakeEngine& e) {
  PutEngineState(e, e.base + at::kAddFnVaddr, 0);
  PutAddPaths(e, kOutDir, kProjName, kRootName);
}

// -- sections -------------------------------------------------------------------------------------------------------------------
void TheKnownTableMd5() {
  // the table's md5 is the one of its bytes (md5sum): the header alone, and one row
  FakeFiles f;
  FakeEngine e;
  f.tableText = "AFKSEASON 1\n";
  season::Table t;
  season::Decide(Ins(), f, e, t);  // no marker: the table is not read at all
  QCHECK(f.tableReads == 0);
  f.exists.push_back(std::string("/sdcard/Android/media/") + kPkg + "/files/afk/season.xmas");
  season::Decide(Ins(), f, e, t);  // the table is read: refused (the engine is empty), but its md5 is logged
  QCHECK(Logged("combat_season_table", "md5", kHeaderMd5));
  f.tableText = kValidTable;
  g_lines.clear();
  f.stats.clear();
  season::Decide(Ins(), f, e, t);
  QCHECK(Logged("combat_season_table", "md5", kTableMd5));
  QCHECK(Logged("combat_season_table", "result", "ok"));
}

void TheLegacyVerdict() {
  FakeFiles f;
  FakeEngine e;
  season::Table t;
  f.exists.push_back(std::string("/sdcard/Android/media/") + kPkg + "/files/afk/xmasfx.on");
  g_lines.clear();
  const season::Verdict v = season::Decide(Ins(), f, e, t);
  QCHECK(v.mode == season::Mode::kLegacy);
  QCHECK(Logged("combat_season_verdict", "result", "legacy"));
  QCHECK(Logged("combat_season_verdict", "fx", "xmasfx.on"));
  // legacy: the season fx words are not decided here, and the season effects are live (no marker)
  QCHECK(season::FxAnswer(v, "xmasfx.on") == -1);
  QCHECK(season::Live(v, false));
  QCHECK(f.tableReads == 0);
}

void TheMarkerInputsAbsent() {
  FakeFiles f;
  FakeEngine e;
  season::Table t;
  season::Inputs none;  // no package name: no marker can be read
  g_lines.clear();
  const season::Verdict v = season::Decide(none, f, e, t);
  QCHECK(v.mode == season::Mode::kLegacy);
  QCHECK(Logged("combat_season_input", "reason", "package_absent"));
  // the package is known, the library path is not: a marker is refused, not read
  FakeFiles g;
  SeedWorld(g, kValidTable);
  season::Inputs noLib;
  noLib.packageName = kPkg;
  g_lines.clear();
  const season::Verdict w = season::Decide(noLib, g, e, t);
  QCHECK(w.mode == season::Mode::kRefused);
  QCHECK(Logged("combat_season_input", "reason", "library_absent"));
}

void TwoMarkersRefuse() {
  FakeFiles f;
  FakeEngine e;
  season::Table t;
  f.exists.push_back(std::string("/sdcard/Android/media/") + kPkg + "/files/afk/season.xmas");
  f.exists.push_back(std::string("/sdcard/Android/media/") + kPkg + "/files/afk/season.hall");
  g_lines.clear();
  const season::Verdict v = season::Decide(Ins(), f, e, t);
  QCHECK(v.mode == season::Mode::kRefused);
  QCHECK(Logged("combat_season_refused", "detail", "two or more markers (season.xmas season.hall)"));
  QCHECK(f.tableReads == 0);
  // a refused verdict is a verdict line of its own, names the markers and turns every season effect word off
  QCHECK(AnyLine("combat_season_verdict", "\"result\":\"refused\",\"markers\":\"season.xmas season.hall\",\"fx\":\"none\""));
  QCHECK(season::FxAnswer(v, "xmassnow.on") == 0 && season::FxAnswer(v, "hallfx.on") == 0 && season::FxAnswer(v, "summfx.on") == 0);
  QCHECK(season::FxAnswer(v, "xmassnowdiag.on") == -1);  // not a season effect word: never decided here
  // a refused verdict is never live, whether or not anything was added
  QCHECK(!season::Live(v, false) && !season::Live(v, true));
  // and nothing is hashed for it
  season::Hashing h;
  season::HashPackages(v, f, &h);
  QCHECK(h.state == -1 && h.bytes == 0);
}

// ---- the table's text ------------------------------------------------------------------------------------------------------------
constexpr const char* kHeaderLine = "AFKSEASON 1\n";
constexpr const char* kUpperName = "0123456789ABCDEF";
constexpr const char* kUpperMd5 = "00112233445566778899AABBCCDDEEFF";
constexpr const char* kOtherMd5 = "99999999999999999999999999999999";
constexpr const char* kSizeLeadingZero = "010";
constexpr const char* kSizeOverCap = "1099511627777";  // 2^40 + 1: one over what a size may be
constexpr const char* kSizeZero = "0";
constexpr const char* kCountOverCap = "9";   // one over the packages a row may name
constexpr const char* kCountTwoDigits = "10";  // two characters: not a count even though its first is 1
constexpr const char* kCountTwo = "2";
constexpr const char* kCountFull = "8";
constexpr std::size_t kFullRowPackages = 8;  // the packages a full row names
constexpr std::size_t kRowsOverCap = 33;  // one more than the table holds
constexpr std::size_t kRowNameDigits = 16;
constexpr unsigned char kControlByte = 0x01;
constexpr unsigned char kDeleteByte = 0x7f;
constexpr unsigned char kHighByte = 0xe9;
constexpr const char* kOtherRowName = "fedcba9876543210";

std::string Pair() { return std::string(kPkgMd5) + " " + std::to_string(kPkgSize); }
std::string Line(const std::string& word, const std::string& name, const std::string& manMd5, const std::string& manSize, const std::string& n,
                 const std::string& pkgs) {
  return word + " " + name + " " + manMd5 + " " + manSize + " " + n + " " + pkgs + "\n";
}
std::string GoodLine() { return Line("xmas", kRowNameHex, kManMd5, std::to_string(kManSize), "1", Pair()); }
std::string NamedLine(std::size_t i) {
  char name[kRowNameDigits + 1];
  std::snprintf(name, sizeof name, "%016zx", i);
  return Line("xmas", name, kManMd5, std::to_string(kManSize), "1", Pair());
}
std::string Rows(std::size_t count) {
  std::string t = kHeaderLine;
  for (std::size_t i = 0; i < count; ++i) t += NamedLine(i);
  return t;
}

// A table with this defect: the verdict is refused, the table record says refused and names the defect.
void ExpectTableRefused(const std::string& text, const char* why) {
  FakeFiles f;
  FakeEngine e;
  SeedEngineValid(e);
  SeedWorld(f, text.c_str());
  season::Table t;
  g_lines.clear();
  const season::Verdict v = season::Decide(Ins(), f, e, t);
  if (v.mode != season::Mode::kRefused || !AnyLine("combat_season_table", why)) std::fprintf(stderr, "table defect '%s' not reported\n", why);
  QCHECK(v.mode == season::Mode::kRefused);
  QCHECK(Logged("combat_season_table", "result", "refused"));
  QCHECK(AnyLine("combat_season_table", why));
}

void TheTableDefectsRefuse() {
  const std::string good = GoodLine();
  const std::string head = kHeaderLine;
  // the header, the word, the name, the sizes and the md5s
  ExpectTableRefused("AFKSEASON 2\n" + good, "line 1 is not");
  ExpectTableRefused(head + Line("bogus", kRowNameHex, kManMd5, std::to_string(kManSize), "1", Pair()), "line 2: unknown word");
  ExpectTableRefused(head + Line("xmas", kUpperName, kManMd5, std::to_string(kManSize), "1", Pair()), "name is not");
  ExpectTableRefused(head + Line("xmas", kRowNameHex, kUpperMd5, std::to_string(kManSize), "1", Pair()), "bad manifest md5 / size");
  ExpectTableRefused(head + Line("xmas", kRowNameHex, kManMd5, kSizeLeadingZero, "1", Pair()), "bad manifest md5 / size");
  ExpectTableRefused(head + Line("xmas", kRowNameHex, kManMd5, kSizeZero, "1", Pair()), "bad manifest md5 / size");
  ExpectTableRefused(head + Line("xmas", kRowNameHex, kManMd5, kSizeOverCap, "1", Pair()), "bad manifest md5 / size");
  ExpectTableRefused(head + Line("xmas", kRowNameHex, kManMd5, std::to_string(kManSize), "1", std::string(kUpperMd5) + " " + std::to_string(kPkgSize)),
                     "bad package 0 md5 / size");
  ExpectTableRefused(head + Line("xmas", kRowNameHex, kManMd5, std::to_string(kManSize), "1", std::string(kPkgMd5) + " " + kSizeOverCap),
                     "bad package 0 md5 / size");
  // the package count and the number of fields it implies
  ExpectTableRefused(head + Line("xmas", kRowNameHex, kManMd5, std::to_string(kManSize), kCountOverCap, Pair()), "n not 1..8");
  ExpectTableRefused(head + Line("xmas", kRowNameHex, kManMd5, std::to_string(kManSize), kCountTwoDigits, Pair()), "n not 1..8");
  ExpectTableRefused(head + Line("xmas", kRowNameHex, kManMd5, std::to_string(kManSize), kCountTwo, Pair()), "7 fields for n 2");
  ExpectTableRefused(head + Line("xmas", kRowNameHex, kManMd5, std::to_string(kManSize), "1", Pair() + " " + Pair()), "9 fields for n 1");
  // the line's shape: an empty field, too few fields, one field more than a full row, no final LF
  ExpectTableRefused(head + Line("xmas", kRowNameHex, kManMd5, std::to_string(kManSize), "1", " " + Pair()), "line 2: malformed fields");
  ExpectTableRefused(head + "xmas " + kRowNameHex + "\n", "line 2: malformed fields");
  std::string full;
  for (std::size_t i = 0; i < kFullRowPackages; ++i) full += (i != 0 ? " " : "") + Pair();
  ExpectTableRefused(head + Line("xmas", kRowNameHex, kManMd5, std::to_string(kManSize), kCountFull, full + " x"), "22 fields for n 8");
  ExpectTableRefused(head + Line("xmas", kRowNameHex, kManMd5, std::to_string(kManSize), kCountFull, full + " x x"), "line 2: malformed fields");
  ExpectTableRefused(head + good.substr(0, good.size() - 1), "no final LF");
  ExpectTableRefused("", "empty");
  // a name given twice with other content; the same content twice is fine (below)
  ExpectTableRefused(head + good + Line("xmas", kRowNameHex, kManMd5, std::to_string(kManSize + 1), "1", Pair()), "repeated with other content");
  ExpectTableRefused(head + good + Line("hall", kRowNameHex, kManMd5, std::to_string(kManSize), "1", Pair()), "repeated with other content");
  ExpectTableRefused(head + good + Line("xmas", kRowNameHex, kOtherMd5, std::to_string(kManSize), "1", Pair()), "repeated with other content");
  ExpectTableRefused(head + good + Line("xmas", kRowNameHex, kManMd5, std::to_string(kManSize), "1", std::string(kOtherMd5) + " " + std::to_string(kPkgSize)),
                     "repeated with other content");
  ExpectTableRefused(head + good + Line("xmas", kRowNameHex, kManMd5, std::to_string(kManSize), "1", std::string(kPkgMd5) + " " + std::to_string(kPkgSize + 1)),
                     "repeated with other content");
  ExpectTableRefused(head + good + Line("xmas", kRowNameHex, kManMd5, std::to_string(kManSize), kCountTwo, Pair() + " " + Pair()),
                     "repeated with other content");
  // the row cap: 33 rows are too many, 32 are read (the verdict then says it found no valid one among them)
  ExpectTableRefused(Rows(kRowsOverCap), "more than 32 rows");
  {
    FakeFiles f;
    FakeEngine e;
    SeedEngineValid(e);
    SeedWorld(f, Rows(kRowsOverCap - 1).c_str());
    season::Table t;
    g_lines.clear();
    QCHECK(season::Decide(Ins(), f, e, t).mode == season::Mode::kRefused && t.count == season::kMaxRows);
    QCHECK(AnyLine("combat_season_refused", "(last of 32 rows)"));
  }
  // bytes that are not ASCII text: a control byte, DEL and a high byte are each refused, wherever they stand
  for (const unsigned char bad : {kControlByte, kDeleteByte, kHighByte}) {
    ExpectTableRefused(head + good.substr(0, good.size() - 1) + std::string(1, static_cast<char>(bad)) + "\n", "(ASCII + LF only)");
  }
}

void TheSameRowTwiceIsOneRow() {
  FakeFiles f;
  FakeEngine e;
  SeedEngineValid(e);
  SeedWorld(f, (std::string(kHeaderLine) + GoodLine() + GoodLine()).c_str());
  season::Table t;
  const season::Verdict v = season::Decide(Ins(), f, e, t);
  QCHECK(v.mode == season::Mode::kValid && t.count == kTwoRows);
}

// A table whose first row names files that are not there and whose second row is the valid one: the verdict takes the second.
void TheVerdictTakesTheFirstRowThatChecksOut() {
  FakeFiles f;
  FakeEngine e;
  SeedEngineValid(e);
  SeedWorld(f, (std::string(kHeaderLine) + Line("xmas", kOtherRowName, kManMd5, std::to_string(kManSize), "1", Pair()) + GoodLine()).c_str());
  season::Table t;
  const season::Verdict v = season::Decide(Ins(), f, e, t);
  QCHECK(v.mode == season::Mode::kValid && v.row != nullptr && v.row->name == kRowName);
}

// No row for the marker's season, and one row of it that fails: the reason, with the count only when there is more than one row.
void TheRowReasonsAreReported() {
  {
    FakeFiles f;
    FakeEngine e;
    SeedEngineValid(e);
    SeedWorld(f, (std::string(kHeaderLine) + Line("hall", kRowNameHex, kManMd5, std::to_string(kManSize), "1", Pair())).c_str());
    season::Table t;
    g_lines.clear();
    QCHECK(season::Decide(Ins(), f, e, t).mode == season::Mode::kRefused);
    QCHECK(AnyLine("combat_season_refused", "no table row for season.xmas"));
  }
  {
    FakeFiles f;
    FakeEngine e;
    SeedEngineValid(e);
    SeedWorld(f, kValidTable);
    f.stats.clear();  // the one row names files that are not there
    season::Table t;
    g_lines.clear();
    QCHECK(season::Decide(Ins(), f, e, t).mode == season::Mode::kRefused);
    QCHECK(AnyLine("combat_season_refused", "missing") && !AnyLine("combat_season_refused", "last of"));
  }
}

// A marker in the app's data folder (not the media folder) is a marker.
void TheMarkerInTheDataFolderCounts() {
  FakeFiles f;
  FakeEngine e;
  SeedEngineValid(e);
  SeedWorld(f, kValidTable);
  f.exists.clear();
  f.exists.push_back(std::string("/data/data/") + kPkg + "/files/afk/season.xmas");
  season::Table t;
  const season::Verdict v = season::Decide(Ins(), f, e, t);
  QCHECK(v.mode == season::Mode::kValid && v.season == 0);
}

constexpr std::uintptr_t kForeignOffset = 0x1234;      // another function's offset: what a hook left in the slot
constexpr std::uint32_t kWrongWord = 0x11111111U;
constexpr std::uint64_t kWrongManSize = kManSize + 1;
constexpr std::uint64_t kWrongPkgSize = kPkgSize + 1;
constexpr std::size_t kLibDirRoom = 512;  // the buffer the library's folder is copied to (season.cpp kDirBytes)

// A verdict over `world` (the engine of SeedEngineValid unless the test changed it) is refused, and says why.
void ExpectRefused(FakeFiles& f, FakeEngine& e, const char* why) {
  season::Table t;
  g_lines.clear();
  const season::Verdict v = season::Decide(Ins(), f, e, t);
  if (v.mode != season::Mode::kRefused || !AnyLine("combat_season_refused", why)) std::fprintf(stderr, "verdict not refused for '%s'\n", why);
  QCHECK(v.mode == season::Mode::kRefused);
  QCHECK(Logged("combat_season_refused", "reason", "verdict"));
  QCHECK(AnyLine("combat_season_refused", why));
  // a refused verdict is a line of its own: every season effect word is off
  QCHECK(AnyLine("combat_season_verdict", "\"result\":\"refused\""));
  QCHECK(AnyLine("combat_season_verdict", "\"fx\":\"none\""));
}

void TheEngineRefusals() {
  // the slot holds another function
  {
    FakeFiles f;
    FakeEngine e;
    PutEngineState(e, e.base + kForeignOffset, 0);
    PutAddPaths(e, kOutDir, kProjName, kRootName);
    SeedWorld(f, kValidTable);
    ExpectRefused(f, e, "the AddPackage slot holds");
  }
  // the slot cannot be read
  {
    FakeFiles f;
    FakeEngine e;
    PutCode(e);
    SeedWorld(f, kValidTable);
    ExpectRefused(f, e, "the AddPackage slot is unreadable");
  }
  // a word differs (the libr15 is not the table's)
  {
    FakeFiles f;
    FakeEngine e;
    PutEngineState(e, e.base + at::kAddFnVaddr, 0);
    e.PutWord(e.base + at::kWords[0].vaddr, kWrongWord);  // overwrite the first word's segment: the later one wins in Read
    PutAddPaths(e, kOutDir, kProjName, kRootName);
    SeedWorld(f, kValidTable);
    ExpectRefused(f, e, "holds 11111111");
  }
  // past the adds: InitGlobals has added packages already
  {
    FakeFiles f;
    FakeEngine e;
    PutEngineState(e, e.base + at::kAddFnVaddr, kRmAddr);
    e.PutPtr(kRmAddr + at::kRmManifest, kManAddr);
    e.PutPtr(kManAddr + at::kManPkgsA, 1);
    e.PutPtr(kManAddr + at::kManPkgsB, 0);
    SeedWorld(f, kValidTable);
    ExpectRefused(f, e, "too late: InitGlobals has added its packages already");
  }
  // libr15 not loaded
  {
    FakeFiles f;
    FakeEngine e;
    SeedEngineValid(e);
    e.base = 0;
    SeedWorld(f, kValidTable);
    ExpectRefused(f, e, "libr15.so not loaded");
  }
}

void TheRowRefusals() {
  // an extra package file beside the table's packages
  {
    FakeFiles f;
    FakeEngine e;
    SeedEngineValid(e);
    SeedWorld(f, kValidTable);
    f.stats.push_back({PkgPath(1), season::FileId{kDev, kIno2, kPkgSize, kMtime, kMtimeNs}});
    ExpectRefused(f, e, "extra package file");
  }
  // the manifest's md5 is not the table's
  {
    FakeFiles f;
    FakeEngine e;
    SeedEngineValid(e);
    SeedWorld(f, kValidTable);
    f.md5s[0].second = kOtherMd5;
    ExpectRefused(f, e, "md5 99999999 not in the table");
  }
  // the manifest cannot be hashed
  {
    FakeFiles f;
    FakeEngine e;
    SeedEngineValid(e);
    SeedWorld(f, kValidTable);
    f.md5s.erase(f.md5s.begin());
    ExpectRefused(f, e, "unreadable");
  }
  // the manifest is missing, or another size than the table's
  {
    FakeFiles f;
    FakeEngine e;
    SeedEngineValid(e);
    SeedWorld(f, kValidTable);
    f.stats.erase(f.stats.begin());
    ExpectRefused(f, e, ("manifest " + ManPath() + " missing").c_str());
  }
  {
    FakeFiles f;
    FakeEngine e;
    SeedEngineValid(e);
    SeedWorld(f, kValidTable);
    f.stats[0].second.size = kWrongManSize;
    ExpectRefused(f, e, "is 11 B, table 10 B");
  }
  // the package is missing, or another size than the table's
  {
    FakeFiles f;
    FakeEngine e;
    SeedEngineValid(e);
    SeedWorld(f, kValidTable);
    f.stats.erase(f.stats.begin() + 1);
    ExpectRefused(f, e, ("package " + PkgPath(0) + " missing").c_str());
  }
  {
    FakeFiles f;
    FakeEngine e;
    SeedEngineValid(e);
    SeedWorld(f, kValidTable);
    f.stats[1].second.size = kWrongPkgSize;
    ExpectRefused(f, e, "is 21 B, table 20 B");
  }
}

// ---- where the table is read from ------------------------------------------------------------------------------------------------
// A library path the table cannot be found by: refused before any read, and the table record says why.
void ExpectLibraryRefused(const std::string& library, const char* why) {
  FakeFiles f;
  FakeEngine e;
  SeedEngineValid(e);
  SeedWorld(f, kValidTable);
  season::Inputs in = Ins();
  in.libraryPath = library.c_str();
  season::Table t;
  g_lines.clear();
  const season::Verdict v = season::Decide(in, f, e, t);
  if (v.mode != season::Mode::kRefused || f.tableReads != 0 || !AnyLine("combat_season_table", why)) std::fprintf(stderr, "library '%s' not refused for '%s'\n", library.c_str(), why);
  QCHECK(v.mode == season::Mode::kRefused);
  QCHECK(f.tableReads == 0);
  QCHECK(Logged("combat_season_table", "result", "refused"));
  QCHECK(AnyLine("combat_season_table", why));
}

// A library path whose folder holds the table: valid, and the table asked for is that folder's libafkseason.so.
void ExpectLibraryRead(const std::string& library, const std::string& table) {
  FakeFiles f;
  FakeEngine e;
  SeedEngineValid(e);
  SeedWorld(f, kValidTable);
  season::Inputs in = Ins();
  in.libraryPath = library.c_str();
  season::Table t;
  QCHECK(season::Decide(in, f, e, t).mode == season::Mode::kValid);
  QCHECK(f.tableReads == 1 && f.lastTablePath == table);
}

void TheTableIsReadOnlyFromAnExtractedLibFolder() {
  ExpectLibraryRead(kLibrary, kTablePath);
  ExpectLibraryRead("/data/app/~~abc==/com.example.quest-xyz==/lib/arm64/libr15.so", "/data/app/~~abc==/com.example.quest-xyz==/lib/arm64/libafkseason.so");
  const std::string prefix = "/data/app/";
  const std::size_t fills = kLibDirRoom - 1 - prefix.size();  // a folder of kLibDirRoom - 1 characters is the longest that fits
  ExpectLibraryRead(prefix + std::string(fills, 'a') + "/libr15.so", prefix + std::string(fills, 'a') + "/libafkseason.so");
  ExpectLibraryRefused(prefix + std::string(fills + 1, 'a') + "/libr15.so", "lib dir path empty or too long");
  ExpectLibraryRefused("/data/app/libr15.so", "lib dir path empty or too long");
  ExpectLibraryRefused("libr15.so", "the library is not under /data/app/");  // a bare name: no folder to read from
  ExpectLibraryRefused("/sdcard/libr15.so", "the library is not under /data/app/");
  ExpectLibraryRefused("/data/data/com.example.quest/lib/libr15.so", "the library is not under /data/app/");
  ExpectLibraryRefused("/data/app/x-1/base.apk!/lib/arm64/libr15.so", "mapped from the APK");
  ExpectLibraryRefused("/data/app/x-1/lib/../lib/arm64/libr15.so", "the library path is not canonical");
  ExpectLibraryRefused("/data/app/x-1/./lib/libr15.so", "the library path is not canonical");
  ExpectLibraryRefused("/data/app/x-1//lib/libr15.so", "the library path is not canonical");
}

void TheTableReadsSayWhyTheyFailed() {
  struct Case {
    season::TableStatus status;
    int err;
    std::string why;
  };
  const Case cases[] = {
      {season::TableStatus::kMissingOrLink, ENOENT, std::string(kTablePath) + " missing or a link (errno " + std::to_string(ENOENT) + ")"},
      {season::TableStatus::kNotRegular, 0, std::string(kTablePath) + " is not a regular file"},
      {season::TableStatus::kBadSize, 0, std::string(kTablePath) + " is 0 B (1 .. 65536)"},
      {season::TableStatus::kUnreadable, EIO, std::string(kTablePath) + " unreadable (errno " + std::to_string(EIO) + ")"},
  };
  for (const Case& c : cases) {
    FakeFiles f;
    FakeEngine e;
    SeedEngineValid(e);
    SeedWorld(f, "");
    f.tableStatus = c.status;
    f.tableErr = c.err;
    season::Table t;
    g_lines.clear();
    const season::Verdict v = season::Decide(Ins(), f, e, t);
    QCHECK(v.mode == season::Mode::kRefused);
    QCHECK(AnyLine("combat_season_table", ("season table " + c.why).c_str()));
  }
  // a table over what the file may hold is reported with its size
  FakeFiles f;
  FakeEngine e;
  SeedEngineValid(e);
  SeedWorld(f, std::string(season::kMaxTable + 1, 'a').c_str());
  season::Table t;
  g_lines.clear();
  QCHECK(season::Decide(Ins(), f, e, t).mode == season::Mode::kRefused);
  QCHECK(AnyLine("combat_season_table", "is 65537 B (1 .. 65536)"));
}

void ATableTheAppCanWriteIsRefused() {
  FakeFiles f;
  FakeEngine e;
  SeedEngineValid(e);
  SeedWorld(f, kValidTable);
  f.writable.push_back(kTablePath);
  season::Table t;
  g_lines.clear();
  QCHECK(season::Decide(Ins(), f, e, t).mode == season::Mode::kRefused);
  QCHECK(f.tableReads == 1);
  QCHECK(AnyLine("combat_season_table", std::string(std::string("season table ") + kTablePath + " is writable by the app").c_str()));
}

void TheValidVerdictAndItsAnswers() {
  FakeFiles f;
  FakeEngine e;
  SeedEngineValid(e);
  SeedWorld(f, kValidTable);
  season::Table t;
  g_lines.clear();
  const season::Verdict v = season::Decide(Ins(), f, e, t);
  QCHECK(v.mode == season::Mode::kValid);
  QCHECK(v.season == 0);
  QCHECK(v.row != nullptr && v.row->name == kRowName);
  QCHECK(Logged("combat_season_verdict", "result", "valid"));
  QCHECK(Logged("combat_season_verdict", "fx", kFxSeason0));
  // the fx answers: the season's own words on, the others off, a word that is not a season fx word undecided
  QCHECK(season::FxAnswer(v, "xmassnow.on") == 1);
  QCHECK(season::FxAnswer(v, "hallfx.on") == 0);
  QCHECK(season::FxAnswer(v, "xmassnowdiag.on") == -1);
  // live only once the package is added
  QCHECK(!season::Live(v, false));
  QCHECK(season::Live(v, true));
  // the hash and the add
  season::Hashing h;
  season::HashPackages(v, f, &h);
  QCHECK(h.state == 1);
  QCHECK(h.bytes == kPkgSize);
  // the same, over a refused verdict and over the legacy one: no season word is on, and only the legacy one is live
  season::Verdict legacy;
  QCHECK(season::Live(legacy, false) && season::FxAnswer(legacy, "xmassnow.on") == -1);
}

void TheHashDecisions() {
  FakeFiles f;
  FakeEngine e;
  SeedEngineValid(e);
  SeedWorld(f, kValidTable);
  season::Table t;
  season::Verdict v = season::Decide(Ins(), f, e, t);
  QCHECK(v.mode == season::Mode::kValid);
  // a package whose md5 is not the table's
  f.md5s[1].second = "00000000000000000000000000000000";
  season::Hashing bad;
  season::HashPackages(v, f, &bad);
  QCHECK(bad.state == -1);
  QCHECK(std::strstr(bad.why, "not in the table") != nullptr);
  // a package that changed since the early check
  f.md5s[1].second = kPkgMd5;
  f.stats[1].second.ino = kIno2 + 1;
  season::Hashing changed;
  season::HashPackages(v, f, &changed);
  QCHECK(changed.state == -1);
  QCHECK(std::strstr(changed.why, "changed while hashed") != nullptr);
}

// A valid verdict, its hash, and the engine's paths for the language add.
struct AddWorld {
  FakeFiles f;
  FakeEngine e;
  season::Table t;
  season::Verdict v;
  season::Hashing h;
};

std::uintptr_t gAddedName = 0;
int gAddCalls = 0;
int FakeAdd(void*, std::uint64_t name, const char* path) {
  ++gAddCalls;
  gAddedName = static_cast<std::uintptr_t>(name);
  return path == nullptr ? static_cast<int>(kAddOkReturn) : 1;
}
int FakeAddFails(void*, std::uint64_t, const char*) {
  ++gAddCalls;
  return static_cast<int>(kAddBadReturn);
}

void SetupAdd(AddWorld& w) {
  SeedEngineValid(w.e);
  SeedWorld(w.f, kValidTable);
  w.v = season::Decide(Ins(), w.f, w.e, w.t);
  season::HashPackages(w.v, w.f, &w.h);
  gAddCalls = 0;
  gAddedName = 0;
}

void TheLanguageAddDecisions() {
  // the language add returned non-zero: the add is never called
  {
    AddWorld w;
    SetupAdd(w);
    g_lines.clear();
    const auto r = season::LanguageAdd(w.v, w.h, kLangBad, 0, reinterpret_cast<void*>(kRmAddr), w.e, w.f, &FakeAdd);
    QCHECK(r == season::AddResult::kLanguageFailed);
    QCHECK(gAddCalls == 0);
  }
  // the hash is not done in time
  {
    AddWorld w;
    SetupAdd(w);
    w.h.state = 0;
    const auto r = season::LanguageAdd(w.v, w.h, kLangOk, 0, reinterpret_cast<void*>(kRmAddr), w.e, w.f, &FakeAdd);
    QCHECK(r == season::AddResult::kHashNotDone);
    QCHECK(gAddCalls == 0);
  }
  // the hash mismatched
  {
    AddWorld w;
    SetupAdd(w);
    w.h.state = -1;
    std::snprintf(w.h.why, sizeof w.h.why, "package x md5 mismatch");
    const auto r = season::LanguageAdd(w.v, w.h, kLangOk, 0, reinterpret_cast<void*>(kRmAddr), w.e, w.f, &FakeAdd);
    QCHECK(r == season::AddResult::kHashMismatch);
    QCHECK(gAddCalls == 0);
  }
  // the engine's paths are other files than the checked ones: the add is refused before it runs
  {
    AddWorld w;
    SetupAdd(w);
    PutAddPaths(w.e, "/sdcard/other", kProjName, kRootName);
    const auto r = season::LanguageAdd(w.v, w.h, kLangOk, 0, reinterpret_cast<void*>(kRmAddr), w.e, w.f, &FakeAdd);
    QCHECK(r == season::AddResult::kPathsDiffer);
    QCHECK(gAddCalls == 0);
  }
  // the add returns non-zero: refused, and nothing is marked added
  {
    AddWorld w;
    SetupAdd(w);
    const auto r = season::LanguageAdd(w.v, w.h, kLangOk, 0, reinterpret_cast<void*>(kRmAddr), w.e, w.f, &FakeAddFails);
    QCHECK(r == season::AddResult::kAddFailed);
    QCHECK(gAddCalls == 1);
    QCHECK(!season::Live(w.v, false));
  }
  // every check passes: the add is called once with the row's name and returns added
  {
    AddWorld w;
    SetupAdd(w);
    g_lines.clear();
    const auto r = season::LanguageAdd(w.v, w.h, kLangOk, 12, reinterpret_cast<void*>(kRmAddr), w.e, w.f, &FakeAdd);
    QCHECK(r == season::AddResult::kAdded);
    QCHECK(gAddCalls == 1);
    QCHECK(gAddedName == kRowName);
    QCHECK(season::Live(w.v, true));
    QCHECK(Logged("combat_season_add", "result", "added"));
  }
  // no valid verdict: the add is never called
  {
    AddWorld w;
    w.v.mode = season::Mode::kLegacy;
    gAddCalls = 0;
    const auto r = season::LanguageAdd(w.v, w.h, kLangOk, 0, reinterpret_cast<void*>(kRmAddr), w.e, w.f, &FakeAdd);
    QCHECK(r == season::AddResult::kNotValid);
    QCHECK(gAddCalls == 0);
  }
}

constexpr const char* kOtherOut = "/sdcard/other";  // an output dir that is not the checked one
constexpr std::uint64_t kHashMs = 1234;
constexpr std::uint64_t kWaitedMs = 12;
constexpr std::size_t kTooLongString = 600;  // longer than the 512 bytes the engine's strings are read in
constexpr std::size_t kLongPathPart = 480;   // an out dir that fits a string and makes the manifest's path too long
constexpr std::size_t kLongProjectPart = 100;

// The files the engine's own dir names, as the file system sees them: the checked ones' identities, or another inode's.
void AddFilesUnder(AddWorld& w, const std::string& dir, bool sameManifest, bool samePackage) {
  const season::FileId man{kDev, sameManifest ? kIno : kIno2, kManSize, kMtime, kMtimeNs};
  const season::FileId pkg{kDev, samePackage ? kIno2 : kIno, kPkgSize, kMtime, kMtimeNs};
  w.f.stats.push_back({dir + "/manifests/" + kRowNameHex, man});
  w.f.stats.push_back({dir + "/packages/" + kRowNameHex + "_0", pkg});
}

void TheEnginePathsMustBeTheCheckedFiles() {
  const std::string other = std::string(kOtherOut) + "/" + kProjName + "/" + kRootName;
  // the engine's dir holds a file of the manifest's name that is another file (another inode): refused before the add
  {
    AddWorld w;
    SetupAdd(w);
    AddFilesUnder(w, other, /*sameManifest=*/false, /*samePackage=*/true);
    PutAddPaths(w.e, kOtherOut, kProjName, kRootName);
    g_lines.clear();
    QCHECK(season::LanguageAdd(w.v, w.h, kLangOk, 0, reinterpret_cast<void*>(kRmAddr), w.e, w.f, &FakeAdd) == season::AddResult::kPathsDiffer);
    QCHECK(gAddCalls == 0);
    QCHECK(AnyLine("combat_season_add", ("engine path " + other + "/manifests/" + kRowNameHex + " is not the checked file").c_str()));
  }
  // the manifest is the checked file and the package is another file
  {
    AddWorld w;
    SetupAdd(w);
    AddFilesUnder(w, other, /*sameManifest=*/true, /*samePackage=*/false);
    PutAddPaths(w.e, kOtherOut, kProjName, kRootName);
    g_lines.clear();
    QCHECK(season::LanguageAdd(w.v, w.h, kLangOk, 0, reinterpret_cast<void*>(kRmAddr), w.e, w.f, &FakeAdd) == season::AddResult::kPathsDiffer);
    QCHECK(gAddCalls == 0);
    QCHECK(AnyLine("combat_season_add", ("engine path " + other + "/packages/" + kRowNameHex + "_0 is not the checked file").c_str()));
  }
  // another spelling of the same files (the identity is the file's, not the name's): added
  {
    AddWorld w;
    SetupAdd(w);
    AddFilesUnder(w, other, /*sameManifest=*/true, /*samePackage=*/true);
    PutAddPaths(w.e, kOtherOut, kProjName, kRootName);
    QCHECK(season::LanguageAdd(w.v, w.h, kLangOk, 0, reinterpret_cast<void*>(kRmAddr), w.e, w.f, &FakeAdd) == season::AddResult::kAdded);
    QCHECK(gAddCalls == 1);
  }
  // an engine path that is too long to name a file
  {
    AddWorld w;
    SetupAdd(w);
    PutAddPaths(w.e, ("/" + std::string(kLongPathPart, 'a')).c_str(), std::string(kLongProjectPart, 'b').c_str(), kRootName);
    g_lines.clear();
    QCHECK(season::LanguageAdd(w.v, w.h, kLangOk, 0, reinterpret_cast<void*>(kRmAddr), w.e, w.f, &FakeAdd) == season::AddResult::kPathsDiffer);
    QCHECK(AnyLine("combat_season_add", "engine path too long under"));
  }
  // one identity field differs at a time: each is another file
  const season::FileId base{kDev, kIno, kManSize, kMtime, kMtimeNs};
  QCHECK(season::SameFile(base, base));
  season::FileId other_id = base;
  other_id.dev = kDev + 1;
  QCHECK(!season::SameFile(base, other_id));
  other_id = base;
  other_id.ino = kIno + 1;
  QCHECK(!season::SameFile(base, other_id));
  other_id = base;
  other_id.size = kManSize + 1;
  QCHECK(!season::SameFile(base, other_id));
  other_id = base;
  other_id.mtimeS = kMtime + 1;
  QCHECK(!season::SameFile(base, other_id));
  other_id = base;
  other_id.mtimeNs = kMtimeNs + 1;
  QCHECK(!season::SameFile(base, other_id));
}

void TheEnginesDataDirMustBeReadable() {
  // none of the engine's globals are readable
  {
    AddWorld w;
    SetupAdd(w);
    w.e.segs.clear();
    g_lines.clear();
    QCHECK(season::LanguageAdd(w.v, w.h, kLangOk, 0, reinterpret_cast<void*>(kRmAddr), w.e, w.f, &FakeAdd) == season::AddResult::kDataDirUnreadable);
    QCHECK(gAddCalls == 0 && AnyLine("combat_season_add", "\"reason\":\"data_dir_unreadable\""));
  }
  // a string that does not end within the 512 bytes it is read in is not a path
  {
    AddWorld w;
    SetupAdd(w);
    PutAddPaths(w.e, std::string(kTooLongString, 'a').c_str(), kProjName, kRootName);
    QCHECK(season::LanguageAdd(w.v, w.h, kLangOk, 0, reinterpret_cast<void*>(kRmAddr), w.e, w.f, &FakeAdd) == season::AddResult::kDataDirUnreadable);
    QCHECK(gAddCalls == 0);
  }
}

// The hash record carries the packages' bytes, the wait, the thread's own time and the cap that time sizes.
void TheHashRecordCarriesItsFigures() {
  AddWorld w;
  SetupAdd(w);
  w.h.ms = kHashMs;
  g_lines.clear();
  QCHECK(season::LanguageAdd(w.v, w.h, kLangOk, kWaitedMs, reinterpret_cast<void*>(kRmAddr), w.e, w.f, &FakeAdd) == season::AddResult::kAdded);
  QCHECK(CountOf("combat_season_hash") == 1);
  QCHECK(AnyLine("combat_season_hash", ("\"bytes\":" + std::to_string(kPkgSize) + ",\"waited_ms\":" + std::to_string(kWaitedMs) + ",\"hash_ms\":" +
                                        std::to_string(kHashMs) + ",\"cap_s\":30").c_str()));
}

// The file-level test of the table's bytes: the header alone is not a table (no rows), so the verdict refuses it.
void TheHeaderAloneIsNotATable() {
  FakeFiles f;
  FakeEngine e;
  SeedEngineValid(e);
  SeedWorld(f, "AFKSEASON 1\n");
  season::Table t;
  QCHECK(season::Decide(Ins(), f, e, t).mode == season::Mode::kRefused);
}


// ---- the hook --------------------------------------------------------------------------------------------------------------------

using AddFn = season::AddFn;
using SiteFn = int (*)(AddFn, void*, std::uint64_t, const char*);

constexpr std::uint64_t kBaseName = 0x48037dc70b0ecab2ULL;      // the base package InitGlobals adds first
constexpr std::uint64_t kLanguageName = 0x2b47aab238f60515ULL;  // the language package it adds second
constexpr int kSeasonAddFails = 7;
constexpr useconds_t kSlowMd5Us = 40000;    // a slow disk: each md5 takes this long
constexpr std::uint64_t kMinSlowMd5Ms = 30;  // the thread's own time is at least most of that (the clock reads whole milliseconds)
constexpr useconds_t kSlowerMd5Us = 300000;  // slower than the short wait below
constexpr unsigned long kShortWaitMs = 20;
constexpr std::uint64_t kNoNumber = ~0ULL;
constexpr int kDecimal = 10;
constexpr int kOtherResult = 5;  // a result of the game's function that is neither success nor the season's
constexpr std::uintptr_t kForeignSlot = 0x4242420;  // what another hook left in the slot
constexpr std::uintptr_t kProbeBase = 0x1000;
constexpr std::uint64_t kInstructionBytes = 4;
constexpr std::size_t kWantWords = 17;
constexpr std::size_t kLangAndSeasonCalls = 2;  // the language add and the season package's add after it
constexpr std::size_t kAtTextRoom = 24;
// the store libr15's own figures (season_targets.h says where each was read)
constexpr std::uint64_t kWantSlotVaddr = 0x36c1d30ULL;
constexpr std::uint64_t kWantFnVaddr = 0x2543238ULL;
constexpr std::uint64_t kWantLangReturnVaddr = 0x2aa9040ULL;
constexpr std::uint64_t kWantRmGlobal = 0x376ed60ULL;
constexpr std::uint64_t kWantFtGlobal = 0x37628c0ULL;
constexpr std::uintptr_t kWantFtOut = 0xc80;
constexpr std::uintptr_t kWantFtProject = 0x1c88;
constexpr std::uintptr_t kWantRmManifest = 0x8;
constexpr std::uintptr_t kWantManRoot = 0x160;
constexpr std::uint32_t kWantFnWord = 0xa9be53f5U;          // AddPackage: stp x21, x20, [sp, #-0x20]!
constexpr std::uint32_t kWantLangCallWord = 0x9790af15U;    // bl AddPackage@plt (the language add)
constexpr std::uint32_t kWantLangReturnWord = 0x2a0003f4U;  // mov w20, w0 (the return address the wrapper acts on)
constexpr std::uint32_t kWantLangBranchWord = 0x35000f60U;  // cbnz w0, <fail>
constexpr std::size_t kWantStrings = 3;

struct Call {
  void* rm;
  std::uint64_t name;
  const char* path;
};
std::vector<Call> g_calls;
int g_languageResult = 0;  // what the fake AddPackage answers for any name but the season's
int g_seasonResult = 0;    // what it answers for the season package's name

// The game's function: records the call, answers by name.
extern "C" __attribute__((noinline)) int HookFakeAdd(void* rm, std::uint64_t name, const char* path) {
  g_calls.push_back({rm, name, path});
  return name == kRowName ? g_seasonResult : g_languageResult;
}

// Two call sites in two functions: the return address tells them apart. The language add's is whichever one the test names.
__attribute__((noinline)) int LangSite(AddFn f, void* rm, std::uint64_t name, const char* path) {
  const int r = f(rm, name, path);
  asm volatile("" ::: "memory");
  return r;
}
__attribute__((noinline)) int OtherSite(AddFn f, void* rm, std::uint64_t name, const char* path) {
  int r = f(rm, name, path);
  asm volatile("" : "+r"(r)::"memory");
  return r;
}

// A site's return address, as a thunk sees it: a probe thunk of the same shape is called from the site in place of the slot.
struct ProbeTag {};
using ProbeThunk = sentinel::CallbackThunk<ProbeTag, at::AddSig, /*kCaller=*/true>;
std::uintptr_t g_probeCaller = 0;
int ProbeHandler(ProbeThunk::Fn, const void* caller, void*, std::uint64_t, const char*) noexcept {
  g_probeCaller = reinterpret_cast<std::uintptr_t>(caller);
  return 0;
}
NEVR_HOOK_RECORD(kProbeRecord, ProbeThunk, &ProbeHandler);
std::uintptr_t LearnSite(SiteFn site) {
  ProbeThunk::Reset();
  ProbeThunk::Arm(kProbeRecord);
  *ProbeThunk::OriginalOut() = reinterpret_cast<void*>(&HookFakeAdd);
  g_probeCaller = 0;
  site(reinterpret_cast<AddFn>(ProbeThunk::EntryAddress()), nullptr, 0, nullptr);
  const std::uintptr_t caller = g_probeCaller;
  ProbeThunk::Reset();
  return caller;
}

combat_test::Image g_image;
bool Lookup(const char* module, sentinel::ElfImage* out) {
  if (!g_image.Present() || std::strcmp(module, sentinel::pinned::kLibR15) != 0) return false;
  *out = g_image.Elf();
  return true;
}
// A libr15 whose AddPackage slot holds the game's function (a trampoline to the fake), or `foreignSlot` something else.
// `name` is the image's own name, as the loader gave it: the folder the table is found in.
void BuildImage(bool foreignSlot = false, const char* buildId = nullptr, bool note = true, const char* name = kLibrary) {
  g_image.Build({{at::kAddSymbol, at::kSlotAddVaddr, false, false, at::kAddFnVaddr}}, buildId, note, name);
  g_image.Real(at::kAddFnVaddr, reinterpret_cast<void*>(&HookFakeAdd));
  *g_image.Slot(at::kSlotAddVaddr) = foreignSlot ? reinterpret_cast<void*>(kForeignSlot) : reinterpret_cast<void*>(g_image.Base() + at::kAddFnVaddr);
}
void* SlotValue() { return *g_image.Slot(at::kSlotAddVaddr); }
bool SlotStock() { return SlotValue() == reinterpret_cast<void*>(g_image.Base() + at::kAddFnVaddr); }
bool SlotHooked() { return SlotValue() == at::AddThunk::EntryAddress(); }
AddFn SlotFn() { return reinterpret_cast<AddFn>(SlotValue()); }

void Begin() {
  season::ResetForTest();
  g_lines.clear();
  g_calls.clear();
  g_languageResult = 0;
  g_seasonResult = 0;
}
void End() {
  season::ResetForTest();
  g_image.Drop();
}

// The valid world over the image: the engine reads at the image's base, the marker, the table and the package files as SeedWorld has them.
void SeedHookWorld(FakeFiles& f, FakeEngine& e) {
  e.base = g_image.Base();
  SeedEngineValid(e);
  SeedWorld(f, kValidTable);
}
season::Setup MakeSetup(FakeFiles& f, FakeEngine& e) {
  season::Setup setup;
  setup.inputs = Ins();
  setup.inputs.libraryPath = kWrongLibrary;  // not read: the install names the table's folder by the libr15 image
  setup.files = &f;
  setup.engine = &e;
  return setup;
}
void* const kRm = reinterpret_cast<void*>(kRmAddr);

void ThePinnedTargetsAreTheStoreLibr15sOwn() {
  QCHECK(std::strcmp(at::kAddSymbol, "_ZN10NRadEngine16CResourceManager10AddPackageENS_9CSymbol64EPKc") == 0);
  QCHECK(at::kSlotAddVaddr == kWantSlotVaddr && at::kAddFnVaddr == kWantFnVaddr && at::kLangReturnVaddr == kWantLangReturnVaddr);
  QCHECK(at::kRmGlobalVaddr == kWantRmGlobal && at::kFtGlobalVaddr == kWantFtGlobal);
  QCHECK(at::kFtOut == kWantFtOut && at::kFtProject == kWantFtProject && at::kRmManifest == kWantRmManifest && at::kManRoot == kWantManRoot);
  QCHECK(at::kWordCount == kWantWords && at::kStringCount == kWantStrings && at::kPins.wordCount == at::kWordCount);
  // the function's first word and the language add's call and return words are among the pins
  const auto word = [](std::uint64_t vaddr, std::uint32_t want) {
    for (const at::Word& w : at::kWords)
      if (w.vaddr == vaddr) return w.word == want;
    return false;
  };
  QCHECK(word(at::kAddFnVaddr, kWantFnWord));                // AddPackage: stp x21, x20, [sp, #-0x20]!
  QCHECK(word(at::kLangReturnVaddr - kInstructionBytes, kWantLangCallWord));       // bl AddPackage@plt (the language add)
  QCHECK(word(at::kLangReturnVaddr, kWantLangReturnWord));           // mov w20, w0 (the return address the wrapper acts on)
  QCHECK(word(at::kLangReturnVaddr + kInstructionBytes, kWantLangBranchWord));       // cbnz w0, <fail>
  // the target: the slot, the symbol, the kind, the build id, the pinned original and the owner
  const sentinel::GotTarget t = at::AddTarget(kProbeBase);
  QCHECK(t.slotVaddr.has_value() && *t.slotVaddr == at::kSlotAddVaddr);
  QCHECK(std::strcmp(t.symbol, at::kAddSymbol) == 0 && t.kind == sentinel::RelocKind::kJumpSlot);
  QCHECK(t.buildId != nullptr && std::strcmp(t.buildId, sentinel::pinned::LibR15PatchedBuildId()) == 0);
  QCHECK(t.expectedOriginal == reinterpret_cast<const void*>(kProbeBase + at::kAddFnVaddr));
  QCHECK(t.owner != nullptr && std::strcmp(t.owner, "combat_season") == 0);
}

void TheSlotTakesTheThunkAndTheLinesSayWhich() {
  Begin();
  BuildImage();
  FakeFiles f;
  FakeEngine e;
  SeedHookWorld(f, e);
  const nevr_quest::combat::ModuleResult r = season::InstallAt(&Lookup, MakeSetup(f, e), true);
  QCHECK(r.installed && !r.off && std::strcmp(r.status, "installed") == 0);
  QCHECK(SlotHooked());
  QCHECK(season::HashThreadJoinableForTest());  // started with the slot, ended by the language add
  QCHECK(f.lastTablePath == kTablePath);
  QCHECK(season::LanguageSiteForTest() == g_image.Base() + at::kLangReturnVaddr);  // the site the handler acts on is InitGlobals' language add
  QCHECK(CountOf("combat_season_hook") == 1 && CountOf("combat_season_install") == 1);
  QCHECK(LineOf("combat_season_hook") ==
         std::string("\"event\":\"combat_season_hook\",\"symbol\":\"") + at::kAddSymbol +
             "\",\"status\":\"ok\",\"pins\":\"17 words and 3 strings held\",\"consequence\":\"the language add will be followed by the season package's add\"}");
  QCHECK(LineOf("combat_season_install") ==
         "\"event\":\"combat_season_install\",\"result\":\"installed\",\"reason\":\"ok\",\"season\":\"xmas\",\"hook\":\"ok\","
         "\"consequence\":\"the season package is added after the language package\"}");
  // a second step in the same process installs nothing and says so
  g_lines.clear();
  const nevr_quest::combat::ModuleResult again = season::InstallAt(&Lookup, MakeSetup(f, e), true);
  QCHECK(!again.installed && std::strcmp(again.status, "already_ran") == 0);
  QCHECK(Logged("combat_season_install", "reason", "already_ran"));
  End();
}

void TheLanguageAddIsActedOnOnceAndEveryOtherCallPassesThrough() {
  Begin();
  BuildImage();
  FakeFiles f;
  FakeEngine e;
  SeedHookWorld(f, e);
  QCHECK(season::InstallAt(&Lookup, MakeSetup(f, e), true).installed);
  const std::uintptr_t langSite = LearnSite(&LangSite);
  QCHECK(langSite != 0 && langSite != LearnSite(&OtherSite));
  season::SetLanguageSiteForTest(langSite);

  // another call site, the base package's add among them: the game's function only, with the call's own arguments, no line
  g_lines.clear();
  const char* const path = "some/path";
  QCHECK(OtherSite(SlotFn(), kRm, kBaseName, path) == 0);
  QCHECK(g_calls.size() == 1 && g_calls[0].rm == kRm && g_calls[0].name == kBaseName && g_calls[0].path == path);
  QCHECK(g_lines.empty() && !season::Added());
  g_languageResult = kOtherResult;
  QCHECK(OtherSite(SlotFn(), kRm, kLanguageName, nullptr) == kOtherResult);  // a result passes through, whatever it is
  QCHECK(g_calls.size() == kLangAndSeasonCalls && g_lines.empty() && !season::Added());
  g_languageResult = 0;
  g_calls.clear();

  // the language add: the game's function first, its result is the call's result, then the season package once, by name, with no path
  g_lines.clear();
  g_seasonResult = kSeasonAddFails;  // the season add's own answer must not become the call's
  QCHECK(LangSite(SlotFn(), kRm, kLanguageName, nullptr) == 0);
  QCHECK(g_calls.size() == kLangAndSeasonCalls);
  QCHECK(g_calls.size() == kLangAndSeasonCalls && g_calls[0].name == kLanguageName && g_calls[0].rm == kRm && g_calls[0].path == nullptr);
  QCHECK(g_calls.size() == kLangAndSeasonCalls && g_calls[1].name == kRowName && g_calls[1].rm == kRm && g_calls[1].path == nullptr);
  QCHECK(!season::Added() && AnyLine("combat_season_add", "\"reason\":\"add_failed\""));
  QCHECK(CountOf("combat_season_language_add") == 1 && AnyLine("combat_season_language_add", "\"outcome\":\"add_failed\",\"language_returned\":0"));
  // once: the same site again is only the game's function
  g_calls.clear();
  g_lines.clear();
  QCHECK(LangSite(SlotFn(), kRm, kLanguageName, nullptr) == 0);
  QCHECK(g_calls.size() == 1 && g_calls[0].name == kLanguageName && g_lines.empty());
  End();
}

void TheSeasonPackageIsAddedAfterAGoodLanguageAdd() {
  Begin();
  BuildImage();
  FakeFiles f;
  FakeEngine e;
  SeedHookWorld(f, e);
  QCHECK(season::InstallAt(&Lookup, MakeSetup(f, e), true).installed);
  season::SetLanguageSiteForTest(LearnSite(&LangSite));
  g_lines.clear();
  QCHECK(LangSite(SlotFn(), kRm, kLanguageName, nullptr) == 0);
  QCHECK(g_calls.size() == kLangAndSeasonCalls && g_calls[1].name == kRowName);
  QCHECK(season::Added());
  QCHECK(LineOf("combat_season_language_add") ==
         "\"event\":\"combat_season_language_add\",\"outcome\":\"added\",\"language_returned\":0,\"season\":\"xmas\","
         "\"msg\":\"the language package was added and the season package after it\"}");
  QCHECK(Logged("combat_season_add", "result", "added") && CountOf("combat_season_hash") == 1);
  End();
}

void ALanguageAddThatFailedOrAHashThatDoesNotMatchAddsNothing() {
  // the language add fails: its result passes through, the season is not added
  {
    Begin();
    BuildImage();
    FakeFiles f;
    FakeEngine e;
    SeedHookWorld(f, e);
    f.md5DelayUs = kSlowerMd5Us;  // still hashing when the language add fails
    QCHECK(season::InstallAt(&Lookup, MakeSetup(f, e), true).installed);
    season::SetLanguageSiteForTest(LearnSite(&LangSite));
    g_languageResult = kLangBad;
    g_lines.clear();
    QCHECK(LangSite(SlotFn(), kRm, kLanguageName, nullptr) == kLangBad);
    QCHECK(g_calls.size() == 1 && !season::Added());
    QCHECK(!season::HashThreadJoinableForTest() && season::HashThreadDetachedForTest());  // nothing waits for it: it ends with its work
    QCHECK(AnyLine("combat_season_language_add", "\"outcome\":\"language_failed\",\"language_returned\":2"));
    End();
  }
  // a package whose md5 is not the table's: the md5 thread says so, and the season is not added
  {
    Begin();
    BuildImage();
    FakeFiles f;
    FakeEngine e;
    SeedHookWorld(f, e);
    for (auto& m : f.md5s)
      if (m.first == PkgPath(0)) m.second = "00000000000000000000000000000000";
    QCHECK(season::InstallAt(&Lookup, MakeSetup(f, e), true).installed);
    season::SetLanguageSiteForTest(LearnSite(&LangSite));
    g_lines.clear();
    QCHECK(LangSite(SlotFn(), kRm, kLanguageName, nullptr) == 0);
    QCHECK(g_calls.size() == 1 && !season::Added());
    QCHECK(AnyLine("combat_season_add", "\"reason\":\"hash_mismatch\""));
    End();
  }
}

// The table is in the folder libr15 was loaded from: the image's own name decides it, whatever library path a Setup carries, and a libr15 the
// loader did not map from an extracted lib folder finds no table.
void TheTableIsFoundByLibr15sOwnFolder() {
  {
    Begin();
    BuildImage();
    FakeFiles f;
    FakeEngine e;
    SeedHookWorld(f, e);
    QCHECK(season::InstallAt(&Lookup, MakeSetup(f, e), true).installed);
    QCHECK(f.tableReads == 1 && f.lastTablePath == kTablePath);
    End();
  }
  struct Case {
    const char* name;
    const char* why;
  };
  const Case cases[] = {
      {"/data/app/x-1/base.apk!/lib/arm64/libr15.so", "mapped from the APK"},
      {"libr15.so", "the library is not under /data/app/"},
      {"/sdcard/libr15.so", "the library is not under /data/app/"},
  };
  for (const Case& c : cases) {
    Begin();
    BuildImage(false, nullptr, true, c.name);
    FakeFiles f;
    FakeEngine e;
    SeedHookWorld(f, e);
    const nevr_quest::combat::ModuleResult r = season::InstallAt(&Lookup, MakeSetup(f, e), true);
    QCHECK(!r.installed && std::strcmp(r.status, "refused") == 0);
    QCHECK(SlotStock() && f.tableReads == 0 && CountOf("combat_season_hook") == 0);
    QCHECK(AnyLine("combat_season_table", c.why));
    End();
  }
  {  // an image with no name at all: the verdict says it has no library to look in
    Begin();
    BuildImage(false, nullptr, true, "");
    FakeFiles f;
    FakeEngine e;
    SeedHookWorld(f, e);
    const nevr_quest::combat::ModuleResult r = season::InstallAt(&Lookup, MakeSetup(f, e), true);
    QCHECK(!r.installed && std::strcmp(r.status, "refused") == 0 && SlotStock() && f.tableReads == 0);
    QCHECK(Logged("combat_season_input", "reason", "library_absent"));
    End();
  }
}

// The number after `key` in a line, or the failure value when the key is not in it.
std::uint64_t NumberAfter(const std::string& line, const char* key) {
  const std::size_t at_key = line.find(key);
  if (at_key == std::string::npos) return kNoNumber;
  return std::strtoull(line.c_str() + at_key + std::strlen(key), nullptr, kDecimal);
}

// The wait for the md5 thread is made on a monotonic clock: a thread that takes a while (a slow disk) is waited for, not timed out at once. The
// record carries the thread's own time.
void TheWaitForTheMd5ThreadIsMonotonicAndLogsTheThreadsTime() {
  Begin();
  BuildImage();
  FakeFiles f;
  FakeEngine e;
  SeedHookWorld(f, e);
  f.md5DelayUs = kSlowMd5Us;
  QCHECK(season::InstallAt(&Lookup, MakeSetup(f, e), true).installed);
  season::SetLanguageSiteForTest(LearnSite(&LangSite));
  g_lines.clear();
  QCHECK(LangSite(SlotFn(), kRm, kLanguageName, nullptr) == 0);
  QCHECK(season::Added() && CountOf("combat_season_hash_wait") == 0);
  QCHECK(!season::HashThreadJoinableForTest());  // joined
  const std::string line = LineOf("combat_season_hash");
  QCHECK(NumberAfter(line, "\"hash_ms\":") >= kMinSlowMd5Ms);
  QCHECK(NumberAfter(line, "\"bytes\":") == kPkgSize);
  End();
}

// A wait that runs out refuses the add, says so once, and leaves the thread to end with its work (detached): nothing is joined that is still reading.
void AWaitThatRunsOutDetachesTheThread() {
  Begin();
  BuildImage();
  FakeFiles f;
  FakeEngine e;
  SeedHookWorld(f, e);
  f.md5DelayUs = kSlowerMd5Us;
  QCHECK(season::InstallAt(&Lookup, MakeSetup(f, e), true).installed);
  season::SetLanguageSiteForTest(LearnSite(&LangSite));
  season::SetHashWaitMsForTest(kShortWaitMs);
  g_lines.clear();
  QCHECK(LangSite(SlotFn(), kRm, kLanguageName, nullptr) == 0);
  QCHECK(g_calls.size() == 1 && !season::Added());
  QCHECK(CountOf("combat_season_hash_wait") == 1 && AnyLine("combat_season_hash_wait", "\"result\":\"timed_out\",\"cap_ms\":20"));
  QCHECK(AnyLine("combat_season_add", "\"reason\":\"hash_not_done\"") && AnyLine("combat_season_language_add", "\"outcome\":\"hash_not_done\""));
  QCHECK(!season::HashThreadJoinableForTest() && season::HashThreadDetachedForTest());  // detached, and still hashing
  QCHECK(NumberAfter(LineOf("combat_season_hash"), "\"waited_ms\":") >= kShortWaitMs - 1);
  End();  // waits for the detached thread, which reads this test's fakes until it ends
}

void EachPinnedWordAndStringRefusesTheInstallBeforeTheSlotIsTouched() {
  for (std::size_t i = 0; i < at::kWordCount + at::kStringCount; ++i) {
    Begin();
    BuildImage();
    FakeFiles f;
    FakeEngine e;
    SeedHookWorld(f, e);
    char at_text[kAtTextRoom];
    if (i < at::kWordCount) {
      e.PutWord(e.base + at::kWords[i].vaddr, at::kWords[i].word ^ 1U);
      std::snprintf(at_text, sizeof at_text, "r15+%llx ", static_cast<unsigned long long>(at::kWords[i].vaddr));
    } else {
      const at::Str& str = at::kStrings[i - at::kWordCount];
      std::string bad = str.text;
      bad[0] = '#';
      e.PutStr(e.base + str.vaddr, bad.c_str());
      std::snprintf(at_text, sizeof at_text, "r15+%llx ", static_cast<unsigned long long>(str.vaddr));
    }
    const nevr_quest::combat::ModuleResult r = season::InstallAt(&Lookup, MakeSetup(f, e), true);
    if (r.installed || std::strcmp(r.status, "refused") != 0) std::fprintf(stderr, "pin %zu: %s\n", i, r.status);
    QCHECK(!r.installed && std::strcmp(r.status, "refused") == 0);
    QCHECK(SlotStock());
    QCHECK(AnyLine("combat_season_refused", at_text));
    QCHECK(CountOf("combat_season_hook") == 0 && !season::Added());
    End();
  }
}

void ASlotAnotherHookTookIsLeftAlone() {
  // the engine's read says the slot is stock but the manager finds another value there: refused by the manager, slot untouched
  {
    Begin();
    BuildImage(/*foreignSlot=*/true);
    FakeFiles f;
    FakeEngine e;
    SeedHookWorld(f, e);
    const nevr_quest::combat::ModuleResult r = season::InstallAt(&Lookup, MakeSetup(f, e), true);
    QCHECK(!r.installed && std::strcmp(r.status, "hook_failed") == 0);
    QCHECK(SlotValue() == reinterpret_cast<void*>(kForeignSlot));
    QCHECK(CountOf("combat_season_hook") == 1 && !AnyLine("combat_season_hook", "\"status\":\"ok\""));
    QCHECK(Logged("combat_season_install", "reason", "hook_failed"));
    End();
  }
  // the verdict sees a slot that is not the game's function: refused before the manager is asked
  {
    Begin();
    BuildImage(/*foreignSlot=*/true);
    FakeFiles f;
    FakeEngine e;
    SeedHookWorld(f, e);
    e.PutPtr(e.base + at::kSlotAddVaddr, kForeignSlot);
    const nevr_quest::combat::ModuleResult r = season::InstallAt(&Lookup, MakeSetup(f, e), true);
    QCHECK(!r.installed && std::strcmp(r.status, "refused") == 0);
    QCHECK(SlotValue() == reinterpret_cast<void*>(kForeignSlot) && CountOf("combat_season_hook") == 0);
    End();
  }
}

void ANoMarkerOrATwoMarkerVerdictHooksNothing() {
  {  // no marker: the module is idle, counted off, nothing hooked
    Begin();
    BuildImage();
    FakeFiles f;
    FakeEngine e;
    SeedHookWorld(f, e);
    f.exists.clear();
    const nevr_quest::combat::ModuleResult r = season::InstallAt(&Lookup, MakeSetup(f, e), true);
    QCHECK(!r.installed && r.off && std::strcmp(r.status, "no_marker") == 0);
    QCHECK(SlotStock() && CountOf("combat_season_hook") == 0);
    QCHECK(Logged("combat_season_install", "result", "idle") && Logged("combat_season_verdict", "result", "legacy"));
    End();
  }
  {  // two markers: refused, failed (not off), nothing hooked
    Begin();
    BuildImage();
    FakeFiles f;
    FakeEngine e;
    SeedHookWorld(f, e);
    f.exists.push_back(std::string("/sdcard/Android/media/") + kPkg + "/files/afk/season.hall");
    const nevr_quest::combat::ModuleResult r = season::InstallAt(&Lookup, MakeSetup(f, e), true);
    QCHECK(!r.installed && !r.off && std::strcmp(r.status, "refused") == 0);
    QCHECK(SlotStock() && CountOf("combat_season_hook") == 0);
    End();
  }
}

void TheSwitchAndTheLibraryChecksComeFirst() {
  {  // combat.season false: off, no marker is read (no file asked), nothing hooked
    Begin();
    BuildImage();
    FakeFiles f;
    FakeEngine e;
    SeedHookWorld(f, e);
    const nevr_quest::combat::ModuleResult r = season::InstallAt(&Lookup, MakeSetup(f, e), false);
    QCHECK(!r.installed && r.off && std::strcmp(r.status, "off") == 0);
    QCHECK(SlotStock() && f.tableReads == 0);
    QCHECK(LineOf("combat_season_install") ==
           "\"event\":\"combat_season_install\",\"result\":\"off\",\"reason\":\"combat.season\",\"hook\":\"not_tried\","
           "\"consequence\":\"combat.season is false: no season marker is read and the game adds its own packages\"}");
    End();
  }
  {  // no libr15 loaded
    Begin();
    FakeFiles f;
    FakeEngine e;
    const nevr_quest::combat::ModuleResult r = season::InstallAt(&Lookup, MakeSetup(f, e), true);
    QCHECK(!r.installed && !r.off && std::strcmp(r.status, "module_not_loaded") == 0);
    QCHECK(Logged("combat_season_install", "reason", "module_not_loaded") && f.tableReads == 0);
    // a refusal for want of the library is not the one install: the step may be asked again
    BuildImage();
    SeedHookWorld(f, e);
    QCHECK(season::InstallAt(&Lookup, MakeSetup(f, e), true).installed);
    End();
  }
  {  // a libr15 with no build id, and one with another build id: refused, and the slot untouched
    Begin();
    BuildImage(false, nullptr, /*note=*/false);
    FakeFiles f;
    FakeEngine e;
    SeedHookWorld(f, e);
    QCHECK(std::strcmp(season::InstallAt(&Lookup, MakeSetup(f, e), true).status, "no_build_id") == 0 && SlotStock());
    End();
    Begin();
    BuildImage(false, "0123456789012345678901234567890123456789");
    SeedHookWorld(f, e);
    QCHECK(std::strcmp(season::InstallAt(&Lookup, MakeSetup(f, e), true).status, "build_id_mismatch") == 0 && SlotStock());
    End();
  }
}

// ---- the device ----------------------------------------------------------------------------------------------------------------

constexpr const char* kAbcMd5 = "900150983cd24fb0d6963f7d28e17f72";
constexpr const char* kEmptyMd5 = "d41d8cd98f00b204e9800998ecf8427e";
constexpr const char* kLongMd5 = "92712d77c46f3ee77d7ac6caba4fe2ba";  // 300000 x 'a': more than one read chunk
constexpr std::size_t kLongBytes = 300000;
constexpr std::size_t kSmallCap = 2;
constexpr std::size_t kBigCap = 64;
constexpr const char* kAbc = "abc";
constexpr std::size_t kAbcLen = 3;
constexpr mode_t kDirMode = 0700;

bool WriteFile(const std::string& path, const std::string& bytes) {
  std::FILE* f = std::fopen(path.c_str(), "wb");
  if (f == nullptr) return false;
  const bool ok = std::fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size();
  std::fclose(f);
  return ok;
}

void TheDeviceFilesReadRealFiles() {
  const std::string dir = nevr_test_scratch::NewFolder("/tmp", "season-files");
  QCHECK(!dir.empty());
  const std::string abc = dir + "/abc", empty = dir + "/empty", longFile = dir + "/long", link = dir + "/link", sub = dir + "/sub", missing = dir + "/missing";
  QCHECK(WriteFile(abc, kAbc) && WriteFile(empty, "") && WriteFile(longFile, std::string(kLongBytes, 'a')));
  QCHECK(symlink(abc.c_str(), link.c_str()) == 0 && mkdir(sub.c_str(), kDirMode) == 0);
  season::Files& files = season::DeviceFiles();
  QCHECK(files.Exists(abc.c_str()) && files.Exists(sub.c_str()) && !files.Exists(missing.c_str()));
  // Stat: a regular file's identity; a folder and a missing path are not files
  season::FileId a{}, again{}, other{};
  QCHECK(files.Stat(abc.c_str(), &a) && a.size == kAbcLen && a.ino != 0 && files.Stat(abc.c_str(), &again) && season::SameFile(a, again));
  QCHECK(files.Stat(longFile.c_str(), &other) && other.size == kLongBytes && !season::SameFile(a, other));
  QCHECK(!files.Stat(sub.c_str(), &other) && !files.Stat(missing.c_str(), &other));
  // Md5: known answers, one chunk and several, a file that is not there
  char md5[season::kMd5HexBytes] = {};
  QCHECK(files.Md5(abc.c_str(), md5) && std::strcmp(md5, kAbcMd5) == 0);
  QCHECK(files.Md5(empty.c_str(), md5) && std::strcmp(md5, kEmptyMd5) == 0);
  QCHECK(files.Md5(longFile.c_str(), md5) && std::strcmp(md5, kLongMd5) == 0);
  QCHECK(!files.Md5(missing.c_str(), md5));
  QCHECK(files.Writable(abc.c_str()) && !files.Writable(missing.c_str()));
  // ReadTable: a regular file within the cap; never a link, an empty file, a folder or a file over the cap, and each failure says which
  char buf[kBigCap + 1] = {};
  season::TableRead r = files.ReadTable(abc.c_str(), buf, kBigCap);
  QCHECK(r.status == season::TableStatus::kOk && r.got == kAbcLen && std::memcmp(buf, kAbc, kAbcLen) == 0 && r.err == 0);
  r = files.ReadTable(link.c_str(), buf, kBigCap);
  QCHECK(r.status == season::TableStatus::kMissingOrLink && r.got == 0 && r.err == ELOOP);
  r = files.ReadTable(empty.c_str(), buf, kBigCap);
  QCHECK(r.status == season::TableStatus::kBadSize && r.size == 0);
  r = files.ReadTable(sub.c_str(), buf, kBigCap);
  QCHECK(r.status == season::TableStatus::kNotRegular);
  r = files.ReadTable(abc.c_str(), buf, kSmallCap);
  QCHECK(r.status == season::TableStatus::kBadSize && r.size == static_cast<std::int64_t>(kAbcLen));
  r = files.ReadTable(missing.c_str(), buf, kBigCap);
  QCHECK(r.status == season::TableStatus::kMissingOrLink && r.err == ENOENT);
  unlink(abc.c_str());
  unlink(empty.c_str());
  unlink(longFile.c_str());
  unlink(link.c_str());
  rmdir(sub.c_str());
}

void TheDeviceEngineReadsThroughTheSafeReader() {
  constexpr std::uintptr_t kBaseAddress = 0x1234;
  constexpr std::uintptr_t kUnmapped = 0x10;
  const std::uint32_t value = 0xdeadbeefU;
  season::Engine& engine = season::DeviceEngine(kBaseAddress);
  QCHECK(engine.LibR15Base() == kBaseAddress);
  std::uint32_t got = 0;
  QCHECK(engine.Read(reinterpret_cast<std::uintptr_t>(&value), &got, sizeof got) && got == value);
  QCHECK(!engine.Read(kUnmapped, &got, sizeof got));  // an address nobody mapped is a refusal, never a fault
  QCHECK(season::DeviceEngine(0).LibR15Base() == 0);
}

}  // namespace

int main() {
  sentinel::SetLogSink(&Capture);
  TheKnownTableMd5();
  TheLegacyVerdict();
  TheMarkerInputsAbsent();
  TwoMarkersRefuse();
  TheTableDefectsRefuse();
  TheSameRowTwiceIsOneRow();
  TheVerdictTakesTheFirstRowThatChecksOut();
  TheRowReasonsAreReported();
  TheMarkerInTheDataFolderCounts();
  TheEngineRefusals();
  TheRowRefusals();
  TheTableIsReadOnlyFromAnExtractedLibFolder();
  TheTableReadsSayWhyTheyFailed();
  ATableTheAppCanWriteIsRefused();
  TheValidVerdictAndItsAnswers();
  TheHashDecisions();
  TheLanguageAddDecisions();
  TheEnginePathsMustBeTheCheckedFiles();
  TheEnginesDataDirMustBeReadable();
  TheHashRecordCarriesItsFigures();
  TheHeaderAloneIsNotATable();
  ThePinnedTargetsAreTheStoreLibr15sOwn();
  TheTableIsFoundByLibr15sOwnFolder();
  TheSlotTakesTheThunkAndTheLinesSayWhich();
  TheLanguageAddIsActedOnOnceAndEveryOtherCallPassesThrough();
  TheSeasonPackageIsAddedAfterAGoodLanguageAdd();
  ALanguageAddThatFailedOrAHashThatDoesNotMatchAddsNothing();
  TheWaitForTheMd5ThreadIsMonotonicAndLogsTheThreadsTime();
  AWaitThatRunsOutDetachesTheThread();
  EachPinnedWordAndStringRefusesTheInstallBeforeTheSlotIsTouched();
  ASlotAnotherHookTookIsLeftAlone();
  ANoMarkerOrATwoMarkerVerdictHooksNothing();
  TheSwitchAndTheLibraryChecksComeFirst();
  TheDeviceFilesReadRealFiles();
  TheDeviceEngineReadsThroughTheSafeReader();
  (void)kOutDir;
  if (quest_test::Failures() != 0) {
    std::fprintf(stderr, "season_test: %d failure(s)\n", quest_test::Failures());
    return 1;
  }
  std::printf("season_test: OK\n");
  return 0;
}
