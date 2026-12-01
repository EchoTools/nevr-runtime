// The holiday season verdict, the language add's decision and the hook that makes it (season.h). Ported from KotovR's afk_season.cpp at cae98284
// (KotovR's afkxr sources): the table and the md5 (:64-270), the row checks (:316-380), the verdict (:548-645), the language add (:659-695), the wrapper
// (:697-706) and the install (:722-742, here through the sentinel's hook manager), the md5 thread (:525-537) and the device's reads (:416-472).
// Upstream's AFK_LOG lines are the `combat_season_*` records of season.h.
#include "quest/combat/season.h"

#include <fcntl.h>
#include <pthread.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include <atomic>
#include <cerrno>
#include <cstdio>
#include <cstring>

#include "quest/combat/legacy_switch.h"
#include "quest/combat/safe_read.h"
#include "quest/combat/season_targets.h"
#include "quest/sentinel/hook_install.h"
#include "quest/sentinel/hook_log.h"

namespace nevr_quest::combat::season {

namespace {

using sentinel::LogLevel;
namespace at = targets;

constexpr const char* kWords[kSeasons] = {"xmas", "hall", "summ"};  // the marker files season.<word>
constexpr const char* kDataDir = "files/_data/5932408047/rad15/android";  // under /sdcard/Android/media/<package>/
constexpr const char* kMediaRoot = "/sdcard/Android/media/";
constexpr const char* kDataRoot = "/data/data/";
constexpr const char* kAfkDir = "/files/afk";  // the marker and word folder under each root
constexpr const char* kLibDirPrefix = "/data/app/";
constexpr const char* kLibFile = "/libafkseason.so";
constexpr const char* kTableHeader = "AFKSEASON 1";
constexpr const char* kSectionNone = "none";
constexpr std::size_t kMaxPackageName = 160;  // the package name the marker and data folders are built from
constexpr std::size_t kMaxPath = 640;         // a path of a package file (the engine's strings are 512 bytes)
constexpr std::size_t kPathBytes = 512;       // the engine's own path strings
constexpr std::size_t kEngineDirBytes = 3 * kPathBytes;  // out dir, project and root, each up to kPathBytes
constexpr int kFxWords = 7;  // the season fx words afk_particle_renderer reads (kFx below)
constexpr std::size_t kLibFileRoom = 32;  // the file name the table is found by, with its slash and the NUL
// A table row's fields: word, name, manifest md5, manifest size, package count, then md5 and size for each package.
constexpr std::size_t kFieldWord = 0;
constexpr std::size_t kFieldName = 1;
constexpr std::size_t kFieldManMd5 = 2;
constexpr std::size_t kFieldManSize = 3;
constexpr std::size_t kFieldCount = 4;
constexpr std::size_t kFieldPackages = 5;
constexpr std::size_t kFieldsPerPackage = 2;
constexpr std::size_t kMaxFields = kFieldPackages + kFieldsPerPackage * kMaxPkgs + 1;  // one more than a full row: a longer line is malformed
constexpr unsigned char kFirstPrintable = 0x20;  // the table is ASCII text: these and LF
constexpr unsigned char kLastPrintable = 0x7e;
constexpr std::size_t kMd5Digits = 32;
constexpr std::size_t kNameHexDigits = 16;    // a row's CSymbol64, as 16 lower-case hex digits
constexpr std::size_t kMaxSizeDigits = 13;    // 2^40 has 13 decimal digits
constexpr std::uint64_t kMaxSize = 1ULL << 40;
constexpr std::uint64_t kMinSize = 1;
constexpr int kDecimalBase = 10;
constexpr int kNibbleBits = 4;
constexpr unsigned kNibbleMask = 0xfU;
constexpr int kByteBits = 8;
constexpr std::size_t kWordBytes = 4;
constexpr std::size_t kHexPerByte = 2;
constexpr std::size_t kDigestBytes = 16;
constexpr unsigned kLanguageWaitS = 30;      // the cap on the md5 wait the caller makes (season.h: LanguageAdd logs it)
constexpr std::size_t kPackageFieldMin = kFieldPackages + kFieldsPerPackage;  // the fields of a row with one package

constexpr int kNone = -1;
constexpr int kMany = -2;

// -- the marker and the fx words ----------------------------------------------------------------------------------------------
// every season fx word afk_particle_renderer reads today, per season (XMAS-SEASONPKG-1 + planner 38). Not here: the plain test files xmassnowdiag.on and
// xmassnowen.on (the latter acts only when xmassnow is on).
struct FxWord {
  const char* file;
  int season;
};
constexpr FxWord kFx[kFxWords] = {
    {"xmassnow.on", 0}, {"xmasfx.on", 0}, {"xmasfx29.on", 0}, {"xmasfx29c.on", 0}, {"hallfx.on", 1}, {"hallfx2.on", 1}, {"summfx.on", 2},
};

int PickSeason(const bool present[kSeasons]) noexcept {
  int s = kNone;
  for (int i = 0; i < kSeasons; ++i)
    if (present[i]) s = s == kNone ? i : kMany;
  return s;
}

// Appends " <item>" (no leading space for the first) to out, within n bytes.
void Append(char* out, std::size_t n, const char* item) noexcept {
  const std::size_t l = std::strlen(out);
  std::snprintf(out + l, n - l, "%s%s", l != 0 ? " " : "", item);
}

// -- the table ----------------------------------------------------------------------------------------------------------------
bool LcHex(const char* s, std::size_t n) noexcept {
  if (std::strlen(s) != n) return false;
  for (std::size_t i = 0; i < n; ++i)
    if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f'))) return false;
  return true;
}

// 1 .. kMaxSize, no sign, no leading zero
bool Dec(const char* s, std::uint64_t* v) noexcept {
  const std::size_t n = std::strlen(s);
  if (n == 0 || n > kMaxSizeDigits || s[0] == '0') return false;
  std::uint64_t x = 0;
  for (std::size_t i = 0; i < n; ++i) {
    if (s[i] < '0' || s[i] > '9') return false;
    x = x * kDecimalBase + static_cast<std::uint64_t>(s[i] - '0');
  }
  if (x > kMaxSize || x < kMinSize) return false;
  *v = x;
  return true;
}

bool SameRow(const Row& a, const Row& b) noexcept {
  if (std::strcmp(a.word, b.word) != 0 || a.name != b.name || std::strcmp(a.manMd5, b.manMd5) != 0 || a.manSize != b.manSize || a.n != b.n)
    return false;
  for (std::uint32_t i = 0; i < a.n; ++i)
    if (std::strcmp(a.pkgMd5[i], b.pkgMd5[i]) != 0 || a.pkgSize[i] != b.pkgSize[i]) return false;
  return true;
}

// The table's first defect (why says it), or true. Parses text[0, len) in place: the rows point into the text.
bool ParseTable(char* text, std::size_t len, Table* table, char* why, std::size_t whyN) noexcept {
  table->count = 0;
  if (len == 0) {
    std::snprintf(why, whyN, "empty");
    return false;
  }
  if (len > kMaxTable) {
    std::snprintf(why, whyN, "%zu B, over %zu B", len, kMaxTable);
    return false;
  }
  for (std::size_t i = 0; i < len; ++i) {
    const auto c = static_cast<unsigned char>(text[i]);
    if (c != '\n' && (c < kFirstPrintable || c > kLastPrintable)) {
      std::snprintf(why, whyN, "byte 0x%02x at %zu (ASCII + LF only)", static_cast<unsigned>(c), i);
      return false;
    }
  }
  if (text[len - 1] != '\n') {
    std::snprintf(why, whyN, "no final LF");
    return false;
  }
  text[len] = 0;
  char* line = text;
  int ln = 0;
  int n = 0;
  while (*line) {
    char* nl = std::strchr(line, '\n');
    *nl = 0;
    ++ln;
    if (ln == 1) {
      if (std::strcmp(line, kTableHeader) != 0) {
        std::snprintf(why, whyN, "line 1 is not '%s'", kTableHeader);
        return false;
      }
      line = nl + 1;
      continue;
    }
    if (n == kMaxRows) {
      std::snprintf(why, whyN, "more than %d rows", kMaxRows);
      return false;
    }
    // split on single spaces: no empty field anywhere
    char* f[kMaxFields];
    int nf = 0;
    bool bad = false;
    for (char* p = line;;) {
      char* sp = std::strchr(p, ' ');
      if (sp != nullptr) *sp = 0;
      if (*p == 0 || nf == static_cast<int>(kMaxFields)) {
        bad = true;
        break;
      }
      f[nf++] = p;
      if (sp == nullptr) break;
      p = sp + 1;
    }
    if (bad || nf < static_cast<int>(kPackageFieldMin)) {
      std::snprintf(why, whyN, "line %d: malformed fields", ln);
      return false;
    }
    Row& r = table->rows[n];
    r = Row{};
    int w = -1;
    for (int k = 0; k < kSeasons; ++k)
      if (std::strcmp(f[kFieldWord], kWords[k]) == 0) w = k;
    if (w < 0) {
      std::snprintf(why, whyN, "line %d: unknown word", ln);
      return false;
    }
    r.word = kWords[w];
    if (!LcHex(f[kFieldName], kNameHexDigits)) {
      std::snprintf(why, whyN, "line %d: name is not %zu lowercase hex", ln, kNameHexDigits);
      return false;
    }
    std::uint64_t name = 0;
    for (std::size_t i = 0; i < kNameHexDigits; ++i) {
      const char c = f[kFieldName][i];
      const auto digit = static_cast<std::uint64_t>(c <= '9' ? c - '0' : c - 'a' + kDecimalBase);
      name = (name << kNibbleBits) | digit;
    }
    r.name = name;
    if (!LcHex(f[kFieldManMd5], kMd5Digits) || !Dec(f[kFieldManSize], &r.manSize)) {
      std::snprintf(why, whyN, "line %d: bad manifest md5 / size", ln);
      return false;
    }
    r.manMd5 = f[kFieldManMd5];
    if (std::strlen(f[kFieldCount]) != 1 || f[kFieldCount][0] < '1' || f[kFieldCount][0] > static_cast<char>('0' + kMaxPkgs)) {
      std::snprintf(why, whyN, "line %d: n not 1..%zu", ln, kMaxPkgs);
      return false;
    }
    r.n = static_cast<std::uint32_t>(f[kFieldCount][0] - '0');
    if (nf != static_cast<int>(kFieldPackages + kFieldsPerPackage * r.n)) {
      std::snprintf(why, whyN, "line %d: %d fields for n %u", ln, nf, r.n);
      return false;
    }
    for (std::uint32_t i = 0; i < r.n; ++i) {
      const std::size_t first = kFieldPackages + kFieldsPerPackage * i;
      if (!LcHex(f[first], kMd5Digits) || !Dec(f[first + 1], &r.pkgSize[i])) {
        std::snprintf(why, whyN, "line %d: bad package %u md5 / size", ln, i);
        return false;
      }
      r.pkgMd5[i] = f[first];
    }
    for (int k = 0; k < n; ++k)
      if (table->rows[k].name == r.name && !SameRow(table->rows[k], r)) {
        std::snprintf(why, whyN, "line %d: name %s repeated with other content", ln, f[kFieldName]);
        return false;
      }
    ++n;
    line = nl + 1;
  }
  if (ln == 0) {
    std::snprintf(why, whyN, "empty");
    return false;
  }
  table->count = n;
  return true;
}

// The table's dir: only an EXTRACTED lib dir under /data/app/ (the package manager writes it from the signed APK; the app cannot write it).
bool LibDir(const char* fname, char* dir, std::size_t n, char* why, std::size_t whyN) noexcept {
  if (fname == nullptr || std::strncmp(fname, kLibDirPrefix, std::strlen(kLibDirPrefix)) != 0) {
    std::snprintf(why, whyN, "the library is not under /data/app/ (%s)", fname != nullptr ? fname : "-");
    return false;
  }
  if (std::strstr(fname, "!/") != nullptr) {
    std::snprintf(why, whyN, "the library is mapped from the APK (libs not extracted)");
    return false;
  }
  if (std::strstr(fname, "/../") != nullptr || std::strstr(fname, "/./") != nullptr || std::strstr(fname, "//") != nullptr) {
    std::snprintf(why, whyN, "the library path is not canonical");
    return false;
  }
  const char* slash = std::strrchr(fname, '/');
  const auto l = static_cast<std::size_t>(slash - fname);
  if (l + 1 > n || l < std::strlen(kLibDirPrefix) + 1) {
    std::snprintf(why, whyN, "lib dir path empty or too long");
    return false;
  }
  std::memcpy(dir, fname, l);
  dir[l] = 0;
  return true;
}

// -- md5 (RFC 1321, streaming) ---------------------------------------------------------------------------------------------------
constexpr std::size_t kMd5BlockBytes = 64;
constexpr std::size_t kMd5LenBytes = 8;
constexpr std::size_t kMd5PadTo = kMd5BlockBytes - kMd5LenBytes;  // the length goes in the last 8 bytes of the block
constexpr std::size_t kMd5Rounds = 64;
constexpr std::size_t kMd5Group = 16;   // the message words, and the rounds of the first group
constexpr std::size_t kMd5Group2 = 32;
constexpr std::size_t kMd5Group3 = 48;
constexpr std::size_t kMd5IndexMask = kMd5Group - 1;
constexpr std::size_t kG2Mul = 5, kG2Add = 1, kG3Mul = 3, kG3Add = 5, kG4Mul = 7;
constexpr unsigned kMd5Pad = 0x80U;
constexpr int kWordBits = 32;
constexpr std::uint32_t kMd5Init[4] = {0x67452301U, 0xefcdab89U, 0x98badcfeU, 0x10325476U};
constexpr std::uint32_t kMd5K[kMd5Rounds] = {
    0xd76aa478U, 0xe8c7b756U, 0x242070dbU, 0xc1bdceeeU, 0xf57c0fafU, 0x4787c62aU, 0xa8304613U, 0xfd469501U, 0x698098d8U, 0x8b44f7afU, 0xffff5bb1U,
    0x895cd7beU, 0x6b901122U, 0xfd987193U, 0xa679438eU, 0x49b40821U, 0xf61e2562U, 0xc040b340U, 0x265e5a51U, 0xe9b6c7aaU, 0xd62f105dU, 0x02441453U,
    0xd8a1e681U, 0xe7d3fbc8U, 0x21e1cde6U, 0xc33707d6U, 0xf4d50d87U, 0x455a14edU, 0xa9e3e905U, 0xfcefa3f8U, 0x676f02d9U, 0x8d2a4c8aU, 0xfffa3942U,
    0x8771f681U, 0x6d9d6122U, 0xfde5380cU, 0xa4beea44U, 0x4bdecfa9U, 0xf6bb4b60U, 0xbebfbc70U, 0x289b7ec6U, 0xeaa127faU, 0xd4ef3085U, 0x04881d05U,
    0xd9d4d039U, 0xe6db99e5U, 0x1fa27cf8U, 0xc4ac5665U, 0xf4292244U, 0x432aff97U, 0xab9423a7U, 0xfc93a039U, 0x655b59c3U, 0x8f0ccc92U, 0xffeff47dU,
    0x85845dd1U, 0x6fa87e4fU, 0xfe2ce6e0U, 0xa3014314U, 0x4e0811a1U, 0xf7537e82U, 0xbd3af235U, 0x2ad7d2bbU, 0xeb86d391U};
constexpr int kMd5Shift[kMd5Rounds] = {7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 5, 9,  14, 20, 5, 9,
                                        14, 20, 5, 9,  14, 20, 5, 9,  14, 20, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23,
                                        4, 11, 16, 23, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21};

constexpr std::size_t kMd5StateWords = 4;
constexpr std::size_t kIdxA = 0, kIdxB = 1, kIdxC = 2, kIdxD = 3;

struct Md5 {
  std::uint32_t s[kMd5StateWords] = {kMd5Init[kIdxA], kMd5Init[kIdxB], kMd5Init[kIdxC], kMd5Init[kIdxD]};
  unsigned char buf[kMd5BlockBytes] = {};
  std::uint64_t len = 0;

  static std::uint32_t Rol(std::uint32_t x, int c) noexcept { return (x << c) | (x >> (kWordBits - c)); }

  void Block(const unsigned char* p) noexcept {
    std::uint32_t m[kMd5Group];
    for (std::size_t i = 0; i < kMd5Group; ++i) {
      std::uint32_t word = 0;
      for (std::size_t j = 0; j < kWordBytes; ++j) word |= static_cast<std::uint32_t>(p[kWordBytes * i + j]) << (kByteBits * j);
      m[i] = word;
    }
    std::uint32_t a = s[kIdxA], b = s[kIdxB], c = s[kIdxC], d = s[kIdxD];
    for (std::size_t i = 0; i < kMd5Rounds; ++i) {
      std::uint32_t f;
      std::size_t g;
      if (i < kMd5Group) {
        f = (b & c) | (~b & d);
        g = i;
      } else if (i < kMd5Group2) {
        f = (d & b) | (~d & c);
        g = (kG2Mul * i + kG2Add) & kMd5IndexMask;
      } else if (i < kMd5Group3) {
        f = b ^ c ^ d;
        g = (kG3Mul * i + kG3Add) & kMd5IndexMask;
      } else {
        f = c ^ (b | ~d);
        g = (kG4Mul * i) & kMd5IndexMask;
      }
      const std::uint32_t t = d;
      d = c, c = b, b = b + Rol(a + f + kMd5K[i] + m[g], kMd5Shift[i]), a = t;
    }
    s[kIdxA] += a, s[kIdxB] += b, s[kIdxC] += c, s[kIdxD] += d;
  }

  void Update(const unsigned char* p, std::size_t n) noexcept {
    std::size_t have = static_cast<std::size_t>(len % kMd5BlockBytes);
    len += n;
    if (have != 0) {
      const std::size_t take = n < kMd5BlockBytes - have ? n : kMd5BlockBytes - have;
      std::memcpy(buf + have, p, take);
      p += take, n -= take, have += take;
      if (have < kMd5BlockBytes) return;
      Block(buf);
    }
    for (; n >= kMd5BlockBytes; p += kMd5BlockBytes, n -= kMd5BlockBytes) Block(p);
    std::memcpy(buf, p, n);
  }

  void Final(char out[kMd5HexBytes]) noexcept {
    const std::uint64_t bits = len * kByteBits;
    const auto pad = static_cast<unsigned char>(kMd5Pad);
    const unsigned char zero = 0;
    Update(&pad, 1);
    while (len % kMd5BlockBytes != kMd5PadTo) Update(&zero, 1);
    unsigned char l[kMd5LenBytes];
    for (std::size_t k = 0; k < kMd5LenBytes; ++k) l[k] = static_cast<unsigned char>(bits >> (k * kByteBits));
    Update(l, kMd5LenBytes);
    static const char* const kHex = "0123456789abcdef";
    for (std::size_t k = 0; k < kDigestBytes; ++k) {
      const auto v = static_cast<unsigned char>(s[k / kWordBytes] >> (kByteBits * (k % kWordBytes)));
      out[kHexPerByte * k] = kHex[v >> kNibbleBits];
      out[kHexPerByte * k + 1] = kHex[v & kNibbleMask];
    }
    out[kMd5Digits] = 0;
  }
};

// -- the rows' checks over the files -----------------------------------------------------------------------------------------
bool ManifestPath(char* out, std::size_t n, const char* dir, std::uint64_t name) noexcept {
  const int w = std::snprintf(out, n, "%s/manifests/%016llx", dir, static_cast<unsigned long long>(name));
  return w > 0 && static_cast<std::size_t>(w) < n && static_cast<std::size_t>(w) < kPathBytes;
}

bool PackagePath(char* out, std::size_t n, const char* dir, std::uint64_t name, std::uint32_t i) noexcept {
  const int w = std::snprintf(out, n, "%s/packages/%016llx_%u", dir, static_cast<unsigned long long>(name), i);
  return w > 0 && static_cast<std::size_t>(w) < n && static_cast<std::size_t>(w) < kPathBytes;
}

// EARLY check of one row: the manifest (present, the table's size and md5), packages 0..n-1 present with the table's sizes, package n absent.
// ids[0] = the manifest, ids[1 + i] = package i.
bool EarlyRow(const Row& r, const char* dir, Files& files, FileId ids[1 + kMaxPkgs], char* why, std::size_t whyN) noexcept {
  char p[kMaxPath], md5[kMd5HexBytes];
  if (r.n == 0 || r.n > kMaxPkgs) {
    std::snprintf(why, whyN, "table row %016llx has %u packages", static_cast<unsigned long long>(r.name), r.n);
    return false;
  }
  if (!ManifestPath(p, sizeof p, dir, r.name)) {
    std::snprintf(why, whyN, "path too long under %s", dir);
    return false;
  }
  if (!files.Stat(p, &ids[0])) {
    std::snprintf(why, whyN, "manifest %s missing", p);
    return false;
  }
  if (ids[0].size != r.manSize) {
    std::snprintf(why, whyN, "manifest %s is %llu B, table %llu B", p, static_cast<unsigned long long>(ids[0].size),
                  static_cast<unsigned long long>(r.manSize));
    return false;
  }
  if (!files.Md5(p, md5)) {
    std::snprintf(why, whyN, "manifest %s unreadable", p);
    return false;
  }
  if (std::strcmp(md5, r.manMd5) != 0) {
    std::snprintf(why, whyN, "manifest %s md5 %.8s not in the table (%.8s)", p, md5, r.manMd5);
    return false;
  }
  for (std::uint32_t i = 0; i <= r.n; ++i) {
    if (!PackagePath(p, sizeof p, dir, r.name, i)) {
      std::snprintf(why, whyN, "path too long under %s", dir);
      return false;
    }
    FileId id{};
    const bool there = files.Stat(p, &id);
    if (i == r.n) {
      if (there) {
        std::snprintf(why, whyN, "extra package file %s", p);
        return false;
      }
      break;
    }
    if (!there) {
      std::snprintf(why, whyN, "package %s missing", p);
      return false;
    }
    if (id.size != r.pkgSize[i]) {
      std::snprintf(why, whyN, "package %s is %llu B, table %llu B", p, static_cast<unsigned long long>(id.size),
                    static_cast<unsigned long long>(r.pkgSize[i]));
      return false;
    }
    ids[1 + i] = id;
  }
  return true;
}

// The row's packages in full (the hash): every package's md5 is the table's, and each file is still the one the early check saw.
bool PackagesMatch(const Row& r, const char* dir, Files& files, const FileId ids[1 + kMaxPkgs], char* why, std::size_t whyN) noexcept {
  char p[kMaxPath], md5[kMd5HexBytes];
  for (std::uint32_t i = 0; i < r.n; ++i) {
    if (!PackagePath(p, sizeof p, dir, r.name, i)) {
      std::snprintf(why, whyN, "path too long under %s", dir);
      return false;
    }
    if (!files.Md5(p, md5)) {
      std::snprintf(why, whyN, "package %s unreadable", p);
      return false;
    }
    FileId now{};
    if (!files.Stat(p, &now) || !SameFile(now, ids[1 + i])) {
      std::snprintf(why, whyN, "package %s changed while hashed", p);
      return false;
    }
    if (std::strcmp(md5, r.pkgMd5[i]) != 0) {
      std::snprintf(why, whyN, "package %s md5 %.8s not in the table (%.8s)", p, md5, r.pkgMd5[i]);
      return false;
    }
  }
  return true;
}

// The engine's paths name the very files the early check saw.
bool EnginePathsSame(const Row& r, const char* dir, Files& files, const FileId ids[1 + kMaxPkgs], char* why, std::size_t whyN) noexcept {
  char p[kMaxPath];
  for (std::uint32_t i = 0; i <= r.n; ++i) {
    const bool ok = i == 0 ? ManifestPath(p, sizeof p, dir, r.name) : PackagePath(p, sizeof p, dir, r.name, i - 1);
    if (!ok) {
      std::snprintf(why, whyN, "engine path too long under %s", dir);
      return false;
    }
    FileId id{};
    if (!files.Stat(p, &id) || !SameFile(id, ids[i])) {
      std::snprintf(why, whyN, "engine path %s is not the checked file", p);
      return false;
    }
  }
  return true;
}

// -- the engine's words and globals ---------------------------------------------------------------------------------------------
// false: why says which word differs
bool CodeMatches(Engine& engine, std::uintptr_t base, char* why, std::size_t whyN) noexcept {
  for (const at::Word& w : at::kWords) {
    std::uint32_t have = 0;
    if (!engine.Read(base + w.vaddr, &have, sizeof have) || have != w.word) {
      std::snprintf(why, whyN, "r15+%llx holds %08x, not %08x (%s)", static_cast<unsigned long long>(w.vaddr), have, w.word, w.what);
      return false;
    }
  }
  for (const at::Str& s : at::kStrings) {
    char have[kPathBytes] = {};
    const std::size_t n = std::strlen(s.text) + 1;
    if (!engine.Read(base + s.vaddr, have, n) || std::memcmp(have, s.text, n) != 0) {
      std::snprintf(why, whyN, "r15+%llx is not the string '%s' (%s)", static_cast<unsigned long long>(s.vaddr), s.text, s.what);
      return false;
    }
  }
  return true;
}

// true: InitGlobals has added packages already (the RM global exists and its manifest has packages).
bool PastAdds(Engine& engine, std::uintptr_t base) noexcept {
  std::uintptr_t rm = 0, man = 0;
  std::uint64_t a = 0, b = 0;
  if (!engine.Read(base + at::kRmGlobalVaddr, &rm, sizeof rm) || rm == 0) return false;
  if (!engine.Read(rm + at::kRmManifest, &man, sizeof man) || man == 0) return false;
  engine.Read(man + at::kManPkgsA, &a, sizeof a);
  engine.Read(man + at::kManPkgsB, &b, sizeof b);
  return a != 0 || b != 0;
}

// A NUL-terminated engine string, byte by byte: false = unreadable, or not ended within n - 1 bytes.
bool ReadStr(Engine& engine, std::uintptr_t a, char* out, std::size_t n) noexcept {
  for (std::size_t i = 0; i < n; ++i) {
    if (!engine.Read(a + i, &out[i], 1)) return false;
    if (out[i] == 0) return true;
  }
  out[n - 1] = 0;
  return false;
}

// -- the marker and the table ----------------------------------------------------------------------------------------------------
// the marker or the word file <name> under the media or the data folder of the package: true = there
bool WordFile(Files& files, const char* pkg, const char* name) noexcept {
  char path[kPathBytes];
  std::snprintf(path, sizeof path, "%s%s%s/%s", kMediaRoot, pkg, kAfkDir, name);
  if (files.Exists(path)) return true;
  std::snprintf(path, sizeof path, "%s%s%s/%s", kDataRoot, pkg, kAfkDir, name);
  return files.Exists(path);
}

// The table is read from the lib dir of the APK's library: a regular file the app cannot write, <= kMaxTable bytes, md5 over its bytes, then ParseTable.
bool ReadSeasonTable(const Inputs& in, Files& files, Table& table, char md5[kMd5HexBytes], char* why, std::size_t whyN) noexcept {
  if (in.libraryPath == nullptr) {
    sentinel::LogFields(LogLevel::kWarn, "combat_season_input",
                        {{"reason", "library_absent"},
                         {"msg", "the library path the season table is found by is not known: no season is chosen this run"}});
    std::snprintf(why, whyN, "season table library path absent");
    return false;
  }
  char dir[kDirBytes];
  char tw[kRefusalBytes] = "";
  if (!LibDir(in.libraryPath, dir, sizeof dir, tw, sizeof tw)) {
    std::snprintf(why, whyN, "season table %s", tw);
    return false;
  }
  char path[kDirBytes + kLibFileRoom];
  if (std::snprintf(path, sizeof path, "%s%s", dir, kLibFile) < 0) {
    std::snprintf(why, whyN, "season table path too long");
    return false;
  }
  const TableRead read = files.ReadTable(path, table.text, kMaxTable);
  switch (read.status) {
    case TableStatus::kOk:
      break;
    case TableStatus::kMissingOrLink:
      std::snprintf(why, whyN, "season table %s missing or a link (errno %d)", path, read.err);
      return false;
    case TableStatus::kNotRegular:
      std::snprintf(why, whyN, "season table %s is not a regular file", path);
      return false;
    case TableStatus::kBadSize:
      std::snprintf(why, whyN, "season table %s is %lld B (1 .. %zu)", path, static_cast<long long>(read.size), kMaxTable);
      return false;
    case TableStatus::kUnreadable:
      std::snprintf(why, whyN, "season table %s unreadable (errno %d)", path, read.err);
      return false;
  }
  const std::size_t got = read.got;
  if (files.Writable(path)) {
    std::snprintf(why, whyN, "season table %s is writable by the app", path);
    return false;
  }
  Md5 m;
  m.Update(reinterpret_cast<const unsigned char*>(table.text), got);
  m.Final(md5);
  if (!ParseTable(table.text, got, &table, tw, sizeof tw)) {
    std::snprintf(why, whyN, "season table %s", tw);
    return false;
  }
  return true;
}

// -- the verdict's lines ------------------------------------------------------------------------------------------------------
// A refused verdict turns every season effect word off (FxAnswer), as upstream's `fx words none (from marker)` line says.
void Refuse(Verdict* verdict, const char* why, const char* markers) noexcept {
  verdict->mode = Mode::kRefused;
  verdict->season = -1;
  verdict->row = nullptr;
  sentinel::LogFields(LogLevel::kWarn, "combat_season_refused",
                      {{"reason", "verdict"}, {"detail", why},
                       {"consequence", "no season effect is created and the season's word files are read as off"},
                       {"msg", "the season marker is refused: the season's effects stay off this run"}});
  sentinel::LogFields(LogLevel::kInfo, "combat_season_verdict",
                      {{"result", "refused"}, {"markers", markers}, {"fx", kSectionNone},
                       {"msg", "the season marker is refused: every season effect word is off"}});
}

}  // namespace

bool SameFile(const FileId& a, const FileId& b) noexcept {
  return a.dev == b.dev && a.ino == b.ino && a.size == b.size && a.mtimeS == b.mtimeS && a.mtimeNs == b.mtimeNs;
}

Verdict Decide(const Inputs& in, Files& files, Engine& engine, Table& table) noexcept {
  Verdict v;
  table.count = 0;
  const bool named = in.packageName != nullptr && in.packageName[0] != 0 && std::strlen(in.packageName) <= kMaxPackageName;
  if (!named) {
    sentinel::LogFields(LogLevel::kWarn, "combat_season_input",
                        {{"reason", "package_absent"},
                         {"consequence", "no season marker can be read: the season's word files decide as before"},
                         {"msg", "the app's package name is not known, so no season marker is read"}});
    sentinel::LogFields(LogLevel::kInfo, "combat_season_verdict",
                        {{"result", "legacy"}, {"markers", kSectionNone}, {"fx", kSectionNone},
                         {"msg", "no season marker: the season's word files decide as before"}});
    return v;
  }
  bool present[kSeasons] = {};
  for (int i = 0; i < kSeasons; ++i) {
    char name[kPathBytes];
    std::snprintf(name, sizeof name, "season.%s", kWords[i]);
    present[i] = WordFile(files, in.packageName, name);
  }
  const int s = PickSeason(present);
  char markers[kPathBytes] = {};
  for (int i = 0; i < kSeasons; ++i) {
    if (!present[i]) continue;
    char name[kPathBytes];
    std::snprintf(name, sizeof name, "season.%s", kWords[i]);
    Append(markers, sizeof markers, name);
  }
  if (s == kNone) {  // legacy: nothing here changes anything
    char fx[kRefusalBytes] = {};
    for (const FxWord& f : kFx)
      if (WordFile(files, in.packageName, f.file)) Append(fx, sizeof fx, f.file);
    sentinel::LogFields(LogLevel::kInfo, "combat_season_verdict",
                        {{"result", "legacy"}, {"markers", kSectionNone}, {"fx", fx[0] != 0 ? fx : kSectionNone},
                         {"msg", "no season marker: the season's word files decide as before"}});
    return v;
  }
  if (s == kMany) {
    char why[kRefusalBytes];
    std::snprintf(why, sizeof why, "two or more markers (%s)", markers);
    Refuse(&v, why, markers);
    return v;
  }
  v.season = s;
  // the table, then the engine: libr15 loaded, its words, the add's slot still the stock function, InitGlobals' adds not yet run
  char why[kRefusalBytes] = "";
  char md5[kMd5HexBytes] = "";
  if (!ReadSeasonTable(in, files, table, md5, why, sizeof why)) {
    sentinel::LogFields(LogLevel::kWarn, "combat_season_table",
                        {{"result", "refused"}, {"detail", why}, {"msg", "the season table is refused: no season is chosen this run"}});
    Refuse(&v, why, markers);
    return v;
  }
  sentinel::LogFields(LogLevel::kInfo, "combat_season_table",
                      {{"result", "ok"}, {"md5", md5}, {"rows", table.count}, {"msg", "the season table is read and parsed"}});
  const std::uintptr_t base = engine.LibR15Base();
  if (base == 0) {
    Refuse(&v, "libr15.so not loaded", markers);
    return v;
  }
  if (!CodeMatches(engine, base, why, sizeof why)) {
    Refuse(&v, why, markers);
    return v;
  }
  std::uintptr_t have = 0;
  if (!engine.Read(base + at::kSlotAddVaddr, &have, sizeof have)) {
    Refuse(&v, "the AddPackage slot is unreadable", markers);
    return v;
  }
  if (have != base + at::kAddFnVaddr) {
    char text[kRefusalBytes];
    std::snprintf(text, sizeof text, "the AddPackage slot holds %llx, not the stock function (another hook?)",
                  static_cast<unsigned long long>(have));
    Refuse(&v, text, markers);
    return v;
  }
  if (PastAdds(engine, base)) {
    Refuse(&v, "too late: InitGlobals has added its packages already", markers);
    return v;
  }
  // the packages' dir and the table's row for this season, checked early (the hash is the caller's, later)
  char pkgDir[kDirBytes];
  std::snprintf(pkgDir, sizeof pkgDir, "%s%s/%s", kMediaRoot, in.packageName, kDataDir);
  std::snprintf(v.dir, sizeof v.dir, "%s", pkgDir);
  int rows = 0;
  bool found = false;
  for (int i = 0; i < table.count && !found; ++i) {
    const Row& r = table.rows[i];
    if (std::strcmp(r.word, kWords[s]) != 0) continue;
    ++rows;
    if (EarlyRow(r, v.dir, files, v.ids, why, sizeof why)) {
      v.row = &table.rows[i];
      found = true;
    }
  }
  if (rows == 0) {
    std::snprintf(why, sizeof why, "no table row for season.%s", kWords[s]);
    Refuse(&v, why, markers);
    return v;
  }
  if (!found) {
    if (rows > 1) {  // with one row the reason is that row's alone (upstream :624)
      const std::size_t l = std::strlen(why);
      std::snprintf(why + l, sizeof why - l, " (last of %d rows)", rows);
    }
    Refuse(&v, why, markers);
    return v;
  }
  v.mode = Mode::kValid;
  char fx[kRefusalBytes] = {};
  FxList(s, fx, sizeof fx);
  sentinel::LogFields(LogLevel::kInfo, "combat_season_verdict",
                      {{"result", "valid"}, {"markers", markers}, {"season", kWords[s]}, {"fx", fx},
                       {"msg", "the season's marker is valid: the season's word files are on or off as the season says"}});
  return v;
}

int FxAnswer(const Verdict& verdict, const char* word) noexcept {
  for (const FxWord& f : kFx) {
    if (std::strcmp(f.file, word) != 0) continue;
    if (verdict.mode == Mode::kLegacy) return -1;
    return verdict.mode == Mode::kValid && f.season == verdict.season ? 1 : 0;
  }
  return -1;  // not a season fx word: never decided here
}

void FxList(int season, char* out, std::size_t n) noexcept {
  out[0] = 0;
  for (const FxWord& f : kFx)
    if (f.season == season) Append(out, n, f.file);
  if (out[0] == 0) std::snprintf(out, n, "%s", kSectionNone);
}

bool Live(const Verdict& verdict, bool added) noexcept {
  if (verdict.mode == Mode::kLegacy) return true;
  return verdict.mode == Mode::kValid && added;
}

void HashPackages(const Verdict& verdict, Files& files, Hashing* out) noexcept {
  out->bytes = 0;
  if (verdict.mode != Mode::kValid || verdict.row == nullptr) {
    out->state = -1;
    std::snprintf(out->why, sizeof out->why, "no valid row to hash");
    return;
  }
  for (std::uint32_t i = 0; i < verdict.row->n; ++i) out->bytes += verdict.ids[1 + i].size;
  if (PackagesMatch(*verdict.row, verdict.dir, files, verdict.ids, out->why, sizeof out->why)) {
    out->state = 1;
  } else {
    out->state = -1;
  }
}

AddResult LanguageAdd(const Verdict& verdict, const Hashing& hashing, int langReturn, std::uint64_t waitedMs, void* resourceManager,
                      Engine& engine, Files& files, AddFn add) noexcept {
  if (verdict.mode != Mode::kValid || verdict.row == nullptr) {
    sentinel::LogFields(LogLevel::kWarn, "combat_season_add",
                        {{"result", "refused"}, {"reason", "not_valid"}, {"msg", "no valid season: no season package is added"}});
    return AddResult::kNotValid;
  }
  if (langReturn != 0) {
    sentinel::LogFields(LogLevel::kWarn, "combat_season_add",
                        {{"result", "refused"}, {"reason", "language_failed"}, {"returned", langReturn},
                         {"msg", "the language package add failed: the season package is not added"}});
    return AddResult::kLanguageFailed;
  }
  sentinel::LogFields(LogLevel::kInfo, "combat_season_hash",
                      {{"bytes", static_cast<long long>(hashing.bytes)}, {"waited_ms", static_cast<long long>(waitedMs)},
                       {"hash_ms", static_cast<long long>(hashing.ms)}, {"cap_s", static_cast<int>(kLanguageWaitS)},
                       {"msg", "the packages' md5s were waited for before the add"}});
  if (hashing.state == 0) {
    sentinel::LogFields(LogLevel::kWarn, "combat_season_add",
                        {{"result", "refused"}, {"reason", "hash_not_done"}, {"cap_s", static_cast<int>(kLanguageWaitS)},
                         {"msg", "the packages' md5s were not done in time: the season package is not added"}});
    return AddResult::kHashNotDone;
  }
  if (hashing.state < 0) {
    sentinel::LogFields(LogLevel::kWarn, "combat_season_add",
                        {{"result", "refused"}, {"reason", "hash_mismatch"}, {"detail", hashing.why},
                         {"msg", "a package does not match the table: the season package is not added"}});
    return AddResult::kHashMismatch;
  }
  // the engine's own dir: <CFileTypes output dir>/<project>/<root of [rm+8]>
  std::uintptr_t base = engine.LibR15Base();
  std::uintptr_t ft = 0, man = 0, rootP = 0;
  char out[kPathBytes], proj[kPathBytes], root[kPathBytes];
  const auto rm = reinterpret_cast<std::uintptr_t>(resourceManager);
  const bool readable = base != 0 && engine.Read(base + at::kFtGlobalVaddr, &ft, sizeof ft) && ft != 0 &&
                        engine.Read(rm + at::kRmManifest, &man, sizeof man) && man != 0 &&
                        engine.Read(man + at::kManRoot, &rootP, sizeof rootP) && rootP != 0 &&
                        ReadStr(engine, ft + at::kFtOut, out, sizeof out) && ReadStr(engine, ft + at::kFtProject, proj, sizeof proj) &&
                        ReadStr(engine, rootP, root, sizeof root);
  if (!readable) {
    sentinel::LogFields(LogLevel::kWarn, "combat_season_add",
                        {{"result", "refused"}, {"reason", "data_dir_unreadable"},
                         {"msg", "the engine's data dir is unreadable: the season package is not added"}});
    return AddResult::kDataDirUnreadable;
  }
  char dir[kEngineDirBytes];
  std::snprintf(dir, sizeof dir, "%s/%s/%s", out, proj, root);
  char why[kRefusalBytes];
  if (!EnginePathsSame(*verdict.row, dir, files, verdict.ids, why, sizeof why)) {
    sentinel::LogFields(LogLevel::kWarn, "combat_season_add",
                        {{"result", "refused"}, {"reason", "paths_differ"}, {"detail", why}, {"checked_under", verdict.dir},
                         {"msg", "the engine would load other files than the ones checked: the season package is not added"}});
    return AddResult::kPathsDiffer;
  }
  const int r2 = add(resourceManager, verdict.row->name, nullptr);
  char name[sentinel::kHexStringSize];
  if (r2 != 0) {
    sentinel::LogFields(LogLevel::kWarn, "combat_season_add",
                        {{"result", "refused"}, {"reason", "add_failed"}, {"name", sentinel::HexString(name, verdict.row->name)},
                         {"returned", r2}, {"msg", "the season package add returned non-zero: the season's effects stay off"}});
    return AddResult::kAddFailed;
  }
  sentinel::LogFields(LogLevel::kInfo, "combat_season_add",
                      {{"result", "added"}, {"season", verdict.row->word}, {"name", sentinel::HexString(name, verdict.row->name)},
                       {"msg", "the season package is added: the season's effects may be created from now on"}});
  return AddResult::kAdded;
}


const char* AddResultName(AddResult result) noexcept {
  switch (result) {
    case AddResult::kAdded: return "added";
    case AddResult::kLanguageFailed: return "language_failed";
    case AddResult::kHashNotDone: return "hash_not_done";
    case AddResult::kHashMismatch: return "hash_mismatch";
    case AddResult::kDataDirUnreadable: return "data_dir_unreadable";
    case AddResult::kPathsDiffer: return "paths_differ";
    case AddResult::kAddFailed: return "add_failed";
    case AddResult::kNotValid: return "not_valid";
  }
  return "unknown";
}

// ---- the device -----------------------------------------------------------------------------------------------------------------
namespace {

constexpr std::size_t kMd5ReadBytes = 1U << 17;  // the chunk a package is hashed in (on the thread's stack)
constexpr std::size_t kPackageRoom = 200;        // the package name's buffer (legacy::PackageName takes at most 160 characters)
constexpr std::size_t kPinsRoom = 64;
constexpr std::size_t kBuildIdRoom = 64;  // a GNU build ID as lower-case hex (40 characters) and its NUL
constexpr long kMsPerSecond = 1000;
constexpr long kNsPerMs = 1000000;
constexpr long kNsPerSecond = 1000000000;
constexpr const char* kThreadName = "nevr-season";  // at most 15 characters

std::uint64_t NowMs() noexcept {
  timespec ts{};
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return static_cast<std::uint64_t>(ts.tv_sec) * kMsPerSecond + static_cast<std::uint64_t>(ts.tv_nsec) / kNsPerMs;
}

class DeviceFilesImpl final : public Files {
 public:
  bool Exists(const char* path) override { return access(path, F_OK) == 0; }
  bool Stat(const char* path, FileId* id) override {
    struct stat st{};
    if (stat(path, &st) != 0 || !S_ISREG(st.st_mode)) return false;
    *id = FileId{static_cast<std::uint64_t>(st.st_dev), static_cast<std::uint64_t>(st.st_ino), static_cast<std::uint64_t>(st.st_size),
                 static_cast<std::int64_t>(st.st_mtim.tv_sec), static_cast<std::int64_t>(st.st_mtim.tv_nsec)};
    return true;
  }
  bool Md5(const char* path, char out[kMd5HexBytes]) override {
    const int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    unsigned char chunk[kMd5ReadBytes];
    ::nevr_quest::combat::season::Md5 m;
    bool ok = true;
    for (;;) {
      const ssize_t n = read(fd, chunk, sizeof chunk);
      if (n == 0) break;
      if (n < 0) {
        ok = false;
        break;
      }
      m.Update(chunk, static_cast<std::size_t>(n));
    }
    close(fd);
    if (ok) m.Final(out);
    return ok;
  }
  bool Writable(const char* path) override { return access(path, W_OK) == 0; }
  TableRead ReadTable(const char* path, char* buf, std::size_t cap) override {
    TableRead result;
    const int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);  // a link is refused
    if (fd < 0) {
      result.status = TableStatus::kMissingOrLink;
      result.err = errno;
      return result;
    }
    struct stat st{};
    if (fstat(fd, &st) != 0) {
      result.status = TableStatus::kUnreadable;
      result.err = errno;
      close(fd);
      return result;
    }
    if (!S_ISREG(st.st_mode)) {
      result.status = TableStatus::kNotRegular;
      close(fd);
      return result;
    }
    result.size = static_cast<std::int64_t>(st.st_size);
    if (st.st_size <= 0 || static_cast<std::uint64_t>(st.st_size) > cap) {
      result.status = TableStatus::kBadSize;
      close(fd);
      return result;
    }
    const auto size = static_cast<std::size_t>(st.st_size);
    std::size_t total = 0;
    while (total < size) {
      const ssize_t n = read(fd, buf + total, size - total);
      if (n <= 0) {
        result.status = TableStatus::kUnreadable;
        result.err = n < 0 ? errno : 0;  // 0: the file ended before its size
        close(fd);
        return result;
      }
      total += static_cast<std::size_t>(n);
    }
    close(fd);
    result.got = total;
    return result;
  }
};

class DeviceEngineImpl final : public Engine {
 public:
  std::uintptr_t base = 0;
  std::uintptr_t LibR15Base() override { return base; }
  bool Read(std::uintptr_t address, void* out, std::size_t length) override { return SafeRead(address, out, length); }
};

DeviceFilesImpl g_deviceFiles;
DeviceEngineImpl g_deviceEngine;
char g_package[kPackageRoom];

// ---- the install's state: one process, one install ------------------------------------------------------------------------------
using at::AddThunk;

sentinel::GotHook g_hook;
std::atomic<bool> g_ran{false};
std::atomic<std::uintptr_t> g_base{0};
std::atomic<std::uintptr_t> g_siteOverride{0};
std::atomic<bool> g_acted{false};
std::atomic<bool> g_added{false};
Table g_table;      // the verdict's row points into its text
Verdict g_verdict;  // written before the slot is taken, read-only after
Files* g_files = nullptr;
Engine* g_engine = nullptr;

// The md5 thread: joinable, started after the slot is in, waited for by the language add (at most kLanguageWaitS seconds) on a monotonic clock
// (frozen_frame_exit.cpp, hook_report.cpp: a step of the wall clock cannot shorten the wait). Joined when its work is done, detached when it is not
// waited for or the wait ran out (season.h, "The md5 thread's end").
pthread_mutex_t g_hashMutex = PTHREAD_MUTEX_INITIALIZER;
pthread_cond_t g_hashCond;  // initialised with the monotonic clock by StartHashing (g_condReady)
bool g_condReady = false;       // guarded by g_hashMutex
bool g_hashDone = false;        // guarded by g_hashMutex
bool g_threadStarted = false;   // guarded by g_hashMutex: created and neither joined nor detached
bool g_threadDetached = false;  // guarded by g_hashMutex: detached, and g_hashDone says whether it has finished
pthread_t g_thread;
Hashing g_hashing;  // guarded by g_hashMutex, valid when g_hashDone
std::atomic<unsigned long> g_waitMs{kLanguageWaitS * static_cast<unsigned long>(kMsPerSecond)};

void* HashMain(void*) {
  pthread_setname_np(pthread_self(), kThreadName);
  Hashing local;
  const std::uint64_t t0 = NowMs();
  HashPackages(g_verdict, *g_files, &local);
  local.ms = NowMs() - t0;
  pthread_mutex_lock(&g_hashMutex);
  g_hashing = local;
  g_hashDone = true;
  pthread_cond_broadcast(&g_hashCond);
  pthread_mutex_unlock(&g_hashMutex);
  return nullptr;
}

// Starts the md5 thread; a thread that cannot start is a finished hash that failed (upstream :641-643).
void StartHashing() noexcept {
  pthread_mutex_lock(&g_hashMutex);
  if (!g_condReady) {
    pthread_condattr_t attr;
    pthread_condattr_init(&attr);
    pthread_condattr_setclock(&attr, CLOCK_MONOTONIC);
    pthread_cond_init(&g_hashCond, &attr);
    pthread_condattr_destroy(&attr);
    g_condReady = true;
  }
  g_hashDone = false;
  g_threadDetached = false;
  g_threadStarted = pthread_create(&g_thread, nullptr, &HashMain, nullptr) == 0;
  if (!g_threadStarted) {
    g_hashing = Hashing{};
    g_hashing.state = -1;
    std::snprintf(g_hashing.why, sizeof g_hashing.why, "no md5 thread");
    g_hashDone = true;
  }
  pthread_mutex_unlock(&g_hashMutex);
}

// Waits for the md5 thread, at most kLanguageWaitS seconds (monotonic); state 0 when it is not done. A finished thread is joined; one that is still
// hashing is detached, so it frees itself when its work ends.
Hashing WaitForHashing() noexcept {
  const unsigned long capMs = g_waitMs.load(std::memory_order_relaxed);
  timespec deadline{};
  clock_gettime(CLOCK_MONOTONIC, &deadline);
  deadline.tv_sec += static_cast<time_t>(capMs / kMsPerSecond);
  deadline.tv_nsec += static_cast<long>(capMs % kMsPerSecond) * kNsPerMs;
  if (deadline.tv_nsec >= kNsPerSecond) {
    ++deadline.tv_sec;
    deadline.tv_nsec -= kNsPerSecond;
  }
  Hashing out;
  bool join = false;
  bool detach = false;
  pthread_mutex_lock(&g_hashMutex);
  int rc = 0;
  while (!g_hashDone && rc == 0) rc = pthread_cond_timedwait(&g_hashCond, &g_hashMutex, &deadline);
  if (g_hashDone) {
    out = g_hashing;
    join = g_threadStarted;
  } else {
    detach = g_threadStarted;
    g_threadDetached = detach;
  }
  g_threadStarted = false;
  pthread_mutex_unlock(&g_hashMutex);
  if (join) pthread_join(g_thread, nullptr);
  if (detach) {
    pthread_detach(g_thread);
    sentinel::LogFields(LogLevel::kWarn, "combat_season_hash_wait",
                        {{"result", "timed_out"}, {"cap_ms", static_cast<long long>(capMs)},
                         {"consequence", "the md5 thread is detached and ends with its work; no season package is added"}});
  }
  return out;
}

// The language add failed, so nothing waits for the md5 thread: it is detached and ends with its work.
void DetachHashing() noexcept {
  pthread_mutex_lock(&g_hashMutex);
  const bool detach = g_threadStarted;
  g_threadStarted = false;
  g_threadDetached = g_threadDetached || detach;
  pthread_mutex_unlock(&g_hashMutex);
  if (detach) pthread_detach(g_thread);
}

std::uintptr_t LanguageSite() noexcept {
  const std::uintptr_t site = g_siteOverride.load(std::memory_order_acquire);
  return site != 0 ? site : g_base.load(std::memory_order_acquire) + at::kLangReturnVaddr;
}

// The language add (InitGlobals' second AddPackage, on the game thread): once. The game's own add has run and returned `languageResult`.
void ActOnLanguageAdd(AddThunk::Fn original, void* resourceManager, int languageResult) noexcept {
  const std::uint64_t t0 = NowMs();
  Hashing hashing;
  if (languageResult == 0) {
    hashing = WaitForHashing();
  } else {
    DetachHashing();  // a failed language add adds nothing, so nothing is waited for
  }
  const AddResult outcome = LanguageAdd(g_verdict, hashing, languageResult, NowMs() - t0, resourceManager, *g_engine, *g_files, original);
  if (outcome == AddResult::kAdded) g_added.store(true, std::memory_order_release);
  sentinel::LogFields(outcome == AddResult::kAdded ? sentinel::LogLevel::kInfo : sentinel::LogLevel::kWarn, "combat_season_language_add",
                      {{"outcome", AddResultName(outcome)}, {"language_returned", languageResult}, {"season", g_verdict.row != nullptr ? g_verdict.row->word : kSectionNone},
                       {"msg", outcome == AddResult::kAdded ? "the language package was added and the season package after it"
                                                            : "the language package was added and the season package was not"}});
}

// The game's function runs first for every call, with the call's own arguments, and its result is the call's result. Only the call that returns to
// the language add, once, goes on to the decision (README rule 9, fourth exception).
int AddHandler(AddThunk::Fn original, const void* caller, void* resourceManager, std::uint64_t name, const char* path) noexcept {
  const int result = original(resourceManager, name, path);
  if (reinterpret_cast<std::uintptr_t>(caller) == LanguageSite() && !g_acted.exchange(true, std::memory_order_acq_rel))
    ActOnLanguageAdd(original, resourceManager, result);
  return result;
}

NEVR_HOOK_RECORD(kAddRecord, AddThunk, &AddHandler);

ModuleResult Refused(const char* token) noexcept {
  sentinel::LogFields(sentinel::LogLevel::kError, "combat_season_install",
                      {{"result", "refused"}, {"reason", token}, {"hook", "not_tried"},
                       {"consequence", "no season package is added: the game adds its own packages"}});
  return {false, token};
}

// The package name; the library path is InstallAt's (libr15's own image name).
Inputs DeviceInputs() noexcept {
  Inputs in;
  if (legacy::PackageName(g_package, sizeof g_package)) in.packageName = g_package;
  return in;
}

}  // namespace

Files& DeviceFiles() noexcept { return g_deviceFiles; }

Engine& DeviceEngine(std::uintptr_t libr15Base) noexcept {
  g_deviceEngine.base = libr15Base;
  return g_deviceEngine;
}

ModuleResult InstallAt(sentinel::ImageLookup lookup, const Setup& setup, bool on) noexcept {
  if (!on) {
    sentinel::LogFields(sentinel::LogLevel::kInfo, "combat_season_install",
                        {{"result", "off"}, {"reason", "combat.season"}, {"hook", "not_tried"},
                         {"consequence", "combat.season is false: no season marker is read and the game adds its own packages"}});
    return {false, "off", true};
  }
  sentinel::ElfImage image;
  if (lookup == nullptr || !lookup(sentinel::pinned::kLibR15, &image)) return Refused("module_not_loaded");
  char id[kBuildIdRoom] = {};
  if (!sentinel::ReadBuildId(image, id, sizeof(id))) return Refused("no_build_id");
  if (std::strcmp(id, sentinel::pinned::LibR15PatchedBuildId()) != 0) return Refused("build_id_mismatch");
  // Only a step that found the pinned libr15 is the one install of the process (a refusal for want of the library changes nothing and may be asked again).
  if (g_ran.exchange(true, std::memory_order_acq_rel)) {
    sentinel::LogFields(sentinel::LogLevel::kWarn, "combat_season_install",
                        {{"result", "refused"}, {"reason", "already_ran"}, {"hook", "not_tried"}, {"consequence", "a second step installs nothing"}});
    return {false, "already_ran"};
  }

  g_files = setup.files != nullptr ? setup.files : &DeviceFiles();
  g_engine = setup.engine != nullptr ? setup.engine : &DeviceEngine(image.base);
  g_base.store(image.base, std::memory_order_release);
  // The table is in the folder libr15 was loaded from: the system loader maps libr15 by path from the APK's extracted lib dir, where this library (mapped
  // by the shim by descriptor, under a bare name) is no guide.
  Inputs inputs = setup.inputs;
  inputs.libraryPath = image.name[0] != 0 ? image.name : nullptr;
  g_verdict = Decide(inputs, *g_files, *g_engine, g_table);  // the markers, the table, the code words, the slot, the early check
  if (g_verdict.mode == Mode::kLegacy) {
    sentinel::LogFields(sentinel::LogLevel::kInfo, "combat_season_install",
                        {{"result", "idle"}, {"reason", "no_marker"}, {"hook", "not_tried"},
                         {"consequence", "no season marker: nothing is hooked and the game adds its own packages"}});
    return {false, "no_marker", true};
  }
  if (g_verdict.mode != Mode::kValid) {
    sentinel::LogFields(sentinel::LogLevel::kError, "combat_season_install",
                        {{"result", "refused"}, {"reason", "verdict"}, {"hook", "not_tried"},
                         {"consequence", "the season marker is refused: nothing is hooked and the game adds its own packages"}});
    return {false, "refused"};
  }
  // The verdict read every pinned word, string and the slot (Decide): the slot goes to the thunk, which the manager checks again against the
  // game's function. The handler runs only from the game's call, so the state it reads is complete before the slot is taken.
  AddThunk::Arm(kAddRecord);
  const sentinel::GotStatus got = sentinel::InstallThunk<AddThunk>(g_hook, at::AddTarget(image.base), lookup);
  char pins[kPinsRoom];
  std::snprintf(pins, sizeof pins, "%zu words and %zu strings held", at::kWordCount, at::kStringCount);
  const bool hooked = got == sentinel::GotStatus::kOk;
  sentinel::LogFields(hooked ? sentinel::LogLevel::kInfo : sentinel::LogLevel::kError, "combat_season_hook",
                      {{"symbol", at::kAddSymbol}, {"status", sentinel::GotStatusName(got)}, {"pins", pins},
                       {"consequence", hooked ? "the language add will be followed by the season package's add"
                                              : "the slot is not taken: no season package is added and the game adds its own packages"}});
  if (!hooked) {
    AddThunk::Disarm();
    sentinel::LogFields(sentinel::LogLevel::kError, "combat_season_install",
                        {{"result", "refused"}, {"reason", "hook_failed"}, {"season", kWords[g_verdict.season]}, {"hook", sentinel::GotStatusName(got)},
                         {"consequence", "no season package is added: the game adds its own packages"}});
    return {false, "hook_failed"};
  }
  StartHashing();
  sentinel::LogFields(sentinel::LogLevel::kInfo, "combat_season_install",
                      {{"result", "installed"}, {"reason", "ok"}, {"season", kWords[g_verdict.season]}, {"hook", sentinel::GotStatusName(got)},
                       {"consequence", "the season package is added after the language package"}});
  return {true, "installed"};
}

ModuleResult Install(bool on) noexcept {
  Setup setup;
  if (on) setup.inputs = DeviceInputs();
  return InstallAt(&sentinel::FindLoadedImage, setup, on);
}

bool Added() noexcept { return g_added.load(std::memory_order_acquire); }

void SetLanguageSiteForTest(std::uintptr_t site) noexcept { g_siteOverride.store(site, std::memory_order_release); }

void SetHashWaitMsForTest(unsigned long ms) noexcept { g_waitMs.store(ms, std::memory_order_relaxed); }

bool HashThreadDetachedForTest() noexcept {
  pthread_attr_t attr;
  int state = PTHREAD_CREATE_JOINABLE;
  if (pthread_getattr_np(g_thread, &attr) != 0) return false;
  pthread_attr_getdetachstate(&attr, &state);
  pthread_attr_destroy(&attr);
  return state == PTHREAD_CREATE_DETACHED;
}

bool HashThreadJoinableForTest() noexcept {
  pthread_mutex_lock(&g_hashMutex);
  const bool joinable = g_threadStarted;
  pthread_mutex_unlock(&g_hashMutex);
  return joinable;
}

std::uintptr_t LanguageSiteForTest() noexcept { return LanguageSite(); }

void ResetForTest() noexcept {
  pthread_mutex_lock(&g_hashMutex);
  const bool join = g_threadStarted;
  g_threadStarted = false;
  while (g_threadDetached && !g_hashDone) pthread_cond_wait(&g_hashCond, &g_hashMutex);  // a detached thread reads the test's fakes until it ends
  g_threadDetached = false;
  pthread_mutex_unlock(&g_hashMutex);
  if (join) pthread_join(g_thread, nullptr);
  g_waitMs.store(kLanguageWaitS * static_cast<unsigned long>(kMsPerSecond), std::memory_order_relaxed);
  g_hook.Forget();
  AddThunk::Reset();
  g_ran.store(false);
  g_base.store(0);
  g_siteOverride.store(0);
  g_acted.store(false);
  g_added.store(false);
  g_verdict = Verdict{};
  g_files = nullptr;
  g_engine = nullptr;
  g_hashDone = false;
  g_hashing = Hashing{};
}

}  // namespace nevr_quest::combat::season
