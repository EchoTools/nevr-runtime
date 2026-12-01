// Resolves the pinned Quest targets (src/quest/sentinel/pinned_targets.h and the login
// prerequisites' src/quest/login/login_prerequisite_targets.h) against the real libr15.so,
// libpnsradmatchmaking.so, libpnsovr.so and the login-failed page's script library, on any host.
//
// The ELF is laid out in memory the way a loader would (PT_LOAD segments copied to
// their vaddrs inside one anonymous mapping), so the production ResolveSlot walks
// the real dynamic section, 100k-entry relocation tables and string table with
// link-time-relative pointers, exactly as on Bionic. Nothing is executed or
// patched, and relocation numbers are passed as AArch64's, so an x86_64 host can
// check an AArch64 image.
//
// Run: got_pinned_test <libr15.so> <libpnsradmatchmaking.so> <libpnsovr.so> <lib7f2363b8976491aa.so>

#include <elf.h>
#include <sys/mman.h>

#include <cstdint>
#include <cstdio>
#include <algorithm>
#include <cstring>
#include <fstream>
#include <string>
#include <iterator>
#include <vector>

#include "got_hook.h"
#include "hook_log.h"
#include "login_title_hook.h"
#include "quest/combat/boosterpool_targets.h"
#include "quest/combat/bvh_targets.h"
#include "quest/combat/combat_level_targets.h"
#include "quest/combat/aibots_targets.h"
#include "quest/combat/combat_tick_targets.h"
#include "quest/combat/cosmetic_guards_targets.h"
#include "quest/combat/decals_targets.h"
#include "quest/combat/droneguard_targets.h"
#include "quest/combat/fxtrail_targets.h"
#include "quest/combat/dronekill_targets.h"
#include "quest/combat/dronemuzzle_targets.h"
#include "quest/combat/ec_targets.h"
#include "quest/combat/gamespace_targets.h"
#include "quest/combat/gunconnect_targets.h"
#include "quest/combat/headset_gates_targets.h"
#include "quest/combat/music_targets.h"
#include "quest/combat/peerclamp_targets.h"
#include "quest/combat/stuck_scanner_targets.h"
#include "quest/combat/heaps_targets.h"
#include "quest/combat/hudmeter_targets.h"
#include "quest/combat/impact_sound_targets.h"
#include "quest/combat/instmodel_targets.h"
#include "quest/combat/levelname_targets.h"
#include "quest/combat/memsys_targets.h"
#include "quest/combat/voipdrop_targets.h"
#include "quest/combat/wallfire_targets.h"
#include "quest/combat/meshstep_targets.h"
#include "quest/combat/shaderstep_targets.h"
#include "quest/combat/shieldgamma_targets.h"
#include "quest/combat/tablestep_targets.h"
#include "quest/combat/netgame_targets.h"
#include "quest/combat/powerboost_targets.h"
#include "quest/combat/weapon_arm_targets.h"
#include "pinned_targets.h"
#include "quest/login/login_prerequisite_targets.h"
#include "quest/combat/send_guard_targets.h"
#include "quest/game_login_failures.h"
#include "quest/login/login_rewrite.h"
#include "quest/tests/test_check.h"

namespace {

using namespace sentinel;

struct LoadedElf {
  std::vector<char> bytes;  // the file, for the section headers
  void* mem = nullptr;
  std::size_t span = 0;
  std::vector<Elf64_Phdr> phdrs;
  ElfImage image;
  ~LoadedElf() {
    if (mem != nullptr) munmap(mem, span);
  }
};

bool Load(const char* path, LoadedElf* out) {
  std::ifstream file(path, std::ios::binary);
  std::vector<char> bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
  if (bytes.size() < sizeof(Elf64_Ehdr)) return false;
  out->bytes = bytes;
  Elf64_Ehdr eh;
  std::memcpy(&eh, bytes.data(), sizeof(eh));
  if (std::memcmp(eh.e_ident, ELFMAG, SELFMAG) != 0 || eh.e_machine != EM_AARCH64 ||
      eh.e_ident[EI_CLASS] != ELFCLASS64) {
    return false;
  }
  out->phdrs.resize(eh.e_phnum);
  std::memcpy(out->phdrs.data(), bytes.data() + eh.e_phoff, eh.e_phnum * sizeof(Elf64_Phdr));
  for (const Elf64_Phdr& ph : out->phdrs) {
    if (ph.p_type == PT_LOAD && ph.p_vaddr + ph.p_memsz > out->span) out->span = ph.p_vaddr + ph.p_memsz;
  }
  out->span = (out->span + 0xFFF) & ~static_cast<std::size_t>(0xFFF);
  out->mem = mmap(nullptr, out->span, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  if (out->mem == MAP_FAILED) {
    out->mem = nullptr;
    return false;
  }
  for (const Elf64_Phdr& ph : out->phdrs) {
    if (ph.p_type != PT_LOAD) continue;
    if (ph.p_offset + ph.p_filesz > bytes.size()) return false;
    std::memcpy(static_cast<char*>(out->mem) + ph.p_vaddr, bytes.data() + ph.p_offset, ph.p_filesz);
  }
  out->image.base = reinterpret_cast<std::uintptr_t>(out->mem);
  out->image.phdr = out->phdrs.data();
  out->image.phnum = out->phdrs.size();
  std::strncpy(out->image.name, path, sizeof(out->image.name) - 1);
  return true;
}

void CheckTarget(const LoadedElf& elf, const GotTarget& pinnedTarget, const char* what) {
  const SlotResolution pinned = ResolveSlot(elf.image, pinnedTarget, kAarch64Relocs);
  if (pinned.status != GotStatus::kOk) std::fprintf(stderr, "target: %s\n", what);
  QCHECK_STATUS(pinned.status, GotStatus::kOk);
  QCHECK(pinned.slotVaddr == *pinnedTarget.slotVaddr);
  QCHECK(pinned.restoreReadOnly);  // every pinned slot is inside PT_GNU_RELRO

  // The symbol and relocation type alone name exactly one slot: no pin needed.
  GotTarget unpinned = pinnedTarget;
  unpinned.slotVaddr = std::nullopt;
  const SlotResolution alone = ResolveSlot(elf.image, unpinned, kAarch64Relocs);
  QCHECK_STATUS(alone.status, GotStatus::kOk);
  QCHECK(alone.slotVaddr == pinned.slotVaddr);

  // The other relocation type for the same symbol does not exist.
  GotTarget otherKind = unpinned;
  otherKind.kind = unpinned.kind == RelocKind::kJumpSlot ? RelocKind::kGlobDat : RelocKind::kJumpSlot;
  QCHECK_STATUS(ResolveSlot(elf.image, otherKind, kAarch64Relocs).status, GotStatus::kWrongRelocationType);

  // A pin off by one slot is refused.
  GotTarget shifted = pinnedTarget;
  shifted.slotVaddr = *pinnedTarget.slotVaddr + 8;
  QCHECK_STATUS(ResolveSlot(elf.image, shifted, kAarch64Relocs).status, GotStatus::kSlotOffsetMismatch);
}

// The vtable and factory words the folded combat modules hook (docs/adr/0046 rule 2) are R_AARCH64_ABS64 relocations that name a
// symbol, and a symbol a vtable lists has a word in every vtable that lists it: a target pins its word. `words` is how many ABS64
// words name the symbol in the file (`readelf -rW`); it decides whether the symbol alone is ambiguous (several) or just unpinned (one).
struct RealAbs64Word {
  const char* symbol;
  std::uint64_t vaddr;
  std::size_t words;
};
constexpr RealAbs64Word kRealAbs64Words[] = {
    {"_ZNK10NRadEngine8NRadGame8CR15Game13LoadLevelNameENS_9CSymbol64E", 0x362ef90, 4},
    {"_ZNK10NRadEngine8NRadGame8CR15Game13LoadLevelNameENS_9CSymbol64E", 0x3630e58, 4},
    {"_ZNK10NRadEngine8NRadGame8CR15Game13LoadLevelNameENS_9CSymbol64E", 0x3631278, 4},
    {"_ZNK10NRadEngine8NRadGame8CR15Game13LoadLevelNameENS_9CSymbol64E", 0x36316f8, 4},
    {"_ZN10NRadEngine8CModelCS18OnComponentEnabledENS_18SCompactPoolHandleE", nevr_quest::combat::stuck_scanner::targets::kPins.enabledSlot, 2},
    {"_ZN10NRadEngine8CModelCS19OnComponentDisabledENS_18SCompactPoolHandleE", nevr_quest::combat::stuck_scanner::targets::kPins.disabledSlot, 2},
    {"_ZN10NRadEngine8CFactoryINS_19CGShaderSetResourceEE17ConstructInstanceEPvPNS_13CPresenceInitE", 0x365ddc8, 1},
    {"_ZN10NRadEngine8CFactoryINS_19CGShaderSetResourceEE14CreateInstanceEPNS_13CPresenceInitE", 0x365ddd0, 1},
    {"_ZN10NRadEngine8NRadGame15CR15NetBulletCS8ShutdownEv", 0x36933e8, 1},
};

// The data pointers heaps points at its own values (docs/adr/0046): GLOB_DAT slots, one per symbol, no addend.
struct RealDataSlot {
  const char* symbol;
  std::uint64_t vaddr;
};
constexpr RealDataSlot kRealDataSlots[] = {
    {"_ZN10NRadEngine22kResourceMemoryAndroidE", 0x370b720},
    {"_ZN10NRadEngine20kSystemMemoryAndroidE", 0x371d020},
    {"_ZN10NRadEngine17kGpuMemoryAndroidE", 0x3710188},
    {"_ZN10NRadEngine24kR15GameSpaceMemoryQuestE", 0x3715198},
};

// The .dynsym entry of `symbol`, or false when absent.
bool DynamicSymbol(const LoadedElf& elf, const char* symbol, Elf64_Sym* out) {
  const std::vector<char>& b = elf.bytes;
  Elf64_Ehdr eh;
  std::memcpy(&eh, b.data(), sizeof(eh));
  if (eh.e_shoff == 0 || eh.e_shoff + eh.e_shnum * sizeof(Elf64_Shdr) > b.size()) return false;
  std::vector<Elf64_Shdr> sh(eh.e_shnum);
  std::memcpy(sh.data(), b.data() + eh.e_shoff, eh.e_shnum * sizeof(Elf64_Shdr));
  for (const Elf64_Shdr& s : sh) {
    if (s.sh_type != SHT_DYNSYM || s.sh_link >= sh.size()) continue;
    const Elf64_Shdr& str = sh[s.sh_link];
    for (std::uint64_t off = 0; off + sizeof(Elf64_Sym) <= s.sh_size; off += sizeof(Elf64_Sym)) {
      Elf64_Sym sym;
      std::memcpy(&sym, b.data() + s.sh_offset + off, sizeof(sym));
      if (sym.st_name < str.sh_size && std::strcmp(b.data() + str.sh_offset + sym.st_name, symbol) == 0) {
        *out = sym;
        return true;
      }
    }
  }
  return false;
}

// The value .dynsym gives `symbol` (its link-time address), or 0 when absent.
std::uint64_t DynamicSymbolValue(const LoadedElf& elf, const char* symbol) {
  Elf64_Sym sym;
  return DynamicSymbol(elf, symbol, &sym) ? sym.st_value : 0;
}

const LoadedElf* g_dataSlotElf = nullptr;
bool DataSlotLookup(const char*, ElfImage* out) {
  *out = g_dataSlotElf->image;
  return true;
}
void QuietSink(LogLevel, const char*) {}
std::uint64_t g_ourHeapValue = 0;

// The heap descriptors the first data-slot user writes over are DATA objects, and the file puts them inside its executable
// PT_LOAD (.rodata is in the first segment, which is R E): an address cannot tell them from code, the symbol the relocation names
// can. The slot's value is the symbol's address, as the loader's GLOB_DAT relocation stores it. The write runs on the private copy
// this test laid out in memory (nothing is written to the host file): the whole of GotDataSlot::Write against the real layout, its
// build-ID check, the symbol type, the segment, the registry and the compare-and-swap, then Restore.
void CheckRealDataSlotWrite(const LoadedElf& elf, const RealDataSlot& d) {
  Elf64_Sym sym;
  if (!DynamicSymbol(elf, d.symbol, &sym)) {
    std::fprintf(stderr, "libr15 %s: not in .dynsym\n", d.symbol);
    QCHECK(false);
    return;
  }
  QCHECK(ELF64_ST_TYPE(sym.st_info) == STT_OBJECT);
  bool inExecutableLoad = false;
  for (const Elf64_Phdr& ph : elf.phdrs) {
    if (ph.p_type == PT_LOAD && (ph.p_flags & PF_X) != 0 && sym.st_value >= ph.p_vaddr && sym.st_value - ph.p_vaddr < ph.p_memsz) {
      inExecutableLoad = true;
    }
  }
  QCHECK(inExecutableLoad);
  const GotTarget target{pinned::kLibR15, d.symbol, RelocKind::kGlobDat, pinned::kLibR15StockBuildId, d.vaddr};
  const SlotResolution at = ResolveSlot(elf.image, target, kAarch64Relocs);
  QCHECK_STATUS(at.status, GotStatus::kOk);
  QCHECK(at.symbolType == STT_OBJECT && !at.inExecutableSegment);

  void* const gameValue = reinterpret_cast<void*>(elf.image.base + sym.st_value);
  void** const slot = reinterpret_cast<void**>(elf.image.base + d.vaddr);
  *slot = gameValue;  // what the loader stores for a GLOB_DAT relocation
  g_dataSlotElf = &elf;
  const RelocNumbers* const previousRelocs = SetRelocNumbers(&kAarch64Relocs);  // the image is AArch64, the host is not
  const LogSink previous = SetLogSink(&QuietSink);
  GotDataSlot data;
  QCHECK_STATUS(data.Write(target, gameValue, &g_ourHeapValue, &DataSlotLookup), GotStatus::kOk);
  QCHECK(*slot == &g_ourHeapValue);
  QCHECK_STATUS(data.Restore(), GotStatus::kOk);
  QCHECK(*slot == gameValue);
  SetLogSink(previous);
  SetRelocNumbers(previousRelocs);
}

// libr15's one GLOB_DAT that names a NOTYPE symbol is `getentropy` (a weak reference nothing defines at link time): the loader fills
// its slot with libc's function, so it holds a code pointer although its symbol has no type. Write refuses it: only an OBJECT is
// data. (libpnsrad, libpnsradmatchmaking and libpnsovr each have the same one.)
void CheckRealNotypeSlotIsRefused(const LoadedElf& elf) {
  constexpr std::uint64_t kGetentropySlot = 0x370abf0;
  Elf64_Sym sym;
  QCHECK(DynamicSymbol(elf, "getentropy", &sym));
  QCHECK(ELF64_ST_TYPE(sym.st_info) == STT_NOTYPE && sym.st_shndx == SHN_UNDEF);
  const GotTarget target{pinned::kLibR15, "getentropy", RelocKind::kGlobDat, pinned::kLibR15StockBuildId, kGetentropySlot};
  const SlotResolution at = ResolveSlot(elf.image, target, kAarch64Relocs);
  QCHECK_STATUS(at.status, GotStatus::kOk);
  QCHECK(at.symbolType == STT_NOTYPE);
  void** const slot = reinterpret_cast<void**>(elf.image.base + kGetentropySlot);
  void* const libcFunction = reinterpret_cast<void*>(0x7f0000001230ULL);  // what the loader stores: an address in libc
  *slot = libcFunction;
  g_dataSlotElf = &elf;
  const RelocNumbers* const previousRelocs = SetRelocNumbers(&kAarch64Relocs);
  const LogSink previous = SetLogSink(&QuietSink);
  GotDataSlot data;
  QCHECK_STATUS(data.Write(target, libcFunction, &g_ourHeapValue, &DataSlotLookup), GotStatus::kExecutableMapping);
  QCHECK(!data.written() && *slot == libcFunction);
  SetLogSink(previous);
  SetRelocNumbers(previousRelocs);
}

void CheckRealAbs64Words(const LoadedElf& elf) {
  for (const RealAbs64Word& w : kRealAbs64Words) {
    const GotTarget pinned{pinned::kLibR15, w.symbol, RelocKind::kAbs64, pinned::kLibR15StockBuildId, w.vaddr};
    const SlotResolution at = ResolveSlot(elf.image, pinned, kAarch64Relocs);
    if (at.status != GotStatus::kOk) std::fprintf(stderr, "target: libr15 ABS64 word %#llx of %s\n", static_cast<unsigned long long>(w.vaddr), w.symbol);
    QCHECK_STATUS(at.status, GotStatus::kOk);
    QCHECK(at.slotVaddr == w.vaddr);
    QCHECK(at.restoreReadOnly);  // vtables and factory tables are in PT_GNU_RELRO

    // The symbol alone does not name a word: several are ambiguous, one still needs the pin.
    GotTarget unpinned = pinned;
    unpinned.slotVaddr = std::nullopt;
    QCHECK_STATUS(ResolveSlot(elf.image, unpinned, kAarch64Relocs).status,
                  w.words > 1 ? GotStatus::kAmbiguousRelocation : GotStatus::kPinRequired);

    // A pin one slot over, and a pin on each other symbol's word, are refused: neither is a relocation that names this symbol.
    GotTarget shifted = pinned;
    shifted.slotVaddr = w.vaddr + 8;
    QCHECK_STATUS(ResolveSlot(elf.image, shifted, kAarch64Relocs).status, GotStatus::kSlotOffsetMismatch);
    for (const RealAbs64Word& other : kRealAbs64Words) {
      if (std::strcmp(other.symbol, w.symbol) == 0) continue;
      GotTarget onOther = pinned;
      onOther.slotVaddr = other.vaddr;
      QCHECK_STATUS(ResolveSlot(elf.image, onOther, kAarch64Relocs).status, GotStatus::kSlotOffsetMismatch);
    }
  }
  for (const RealDataSlot& d : kRealDataSlots) {
    CheckTarget(elf, GotTarget{pinned::kLibR15, d.symbol, RelocKind::kGlobDat, pinned::kLibR15StockBuildId, d.vaddr}, d.symbol);
    CheckRealDataSlotWrite(elf, d);
  }
}

// True when a NOBITS section (.bss) of the file holds [vaddr, vaddr + size).
bool NobitsHolds(const LoadedElf& elf, std::uint64_t vaddr, std::uint64_t size) {
  const std::vector<char>& b = elf.bytes;
  Elf64_Ehdr eh;
  std::memcpy(&eh, b.data(), sizeof(eh));
  if (eh.e_shoff == 0 || eh.e_shoff + eh.e_shnum * sizeof(Elf64_Shdr) > b.size()) return false;
  std::vector<Elf64_Shdr> sh(eh.e_shnum);
  std::memcpy(sh.data(), b.data() + eh.e_shoff, eh.e_shnum * sizeof(Elf64_Shdr));
  for (const Elf64_Shdr& s : sh) {
    if (s.sh_type == SHT_NOBITS && s.sh_addr <= vaddr && vaddr + size <= s.sh_addr + s.sh_size) return true;
  }
  return false;
}

// `text` is a whole NUL-terminated string in the file (a NUL before and after it).
bool HoldsString(const std::vector<char>& file, const char* text) {
  std::string needle(1, '\0');
  needle += text;
  needle += '\0';
  return std::search(file.begin(), file.end(), needle.begin(), needle.end()) != file.end();
}

std::vector<char> ReadAll(const char* path) {
  std::ifstream file(path, std::ios::binary);
  return std::vector<char>((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
}

// `stubVaddr` is a PLT stub that loads `slot` (adrp x16, <page>; ldr x17, [x16, #<offset>]; add x16, x16, #<offset>;
// br x17), and returns every `b`/`bl` in the executable segments that reaches the stub.
std::vector<std::uint64_t> StubCallers(const LoadedElf& elf, std::uint64_t stubVaddr, std::uint64_t slot, const char* what) {
  std::uint32_t stub[4] = {};
  std::memcpy(stub, static_cast<const unsigned char*>(elf.mem) + stubVaddr, sizeof(stub));
  const std::uint64_t immlo = (stub[0] >> 29) & 0x3U;
  const std::uint64_t immhi = (stub[0] >> 5) & 0x7FFFFU;
  const std::uint64_t adrpPage = (stubVaddr & ~0xFFFULL) + (((immhi << 2) | immlo) << 12);
  const std::uint64_t ldrOffset = ((stub[1] >> 10) & 0xFFFU) * 8;
  if ((stub[0] & 0x9F00001FU) != 0x90000010U || adrpPage != (slot & ~0xFFFULL) || (stub[1] & 0xFFC003FFU) != 0xF9400211U ||
      ldrOffset != (slot & 0xFFFU) || stub[3] != 0xD61F0220U) {
    std::fprintf(stderr, "%s: PLT stub at %#llx does not load the slot %#llx\n", what,
                 static_cast<unsigned long long>(stubVaddr), static_cast<unsigned long long>(slot));
    QCHECK(false);
  }
  std::vector<std::uint64_t> callers;
  for (const Elf64_Phdr& ph : elf.phdrs) {
    if (ph.p_type != PT_LOAD || (ph.p_flags & PF_X) == 0) continue;
    for (std::uint64_t at = ph.p_vaddr; at + 4 <= ph.p_vaddr + ph.p_filesz; at += 4) {
      std::uint32_t word = 0;
      std::memcpy(&word, static_cast<const unsigned char*>(elf.mem) + at, sizeof(word));
      if ((word & 0x7c000000U) != 0x14000000U) continue;  // b or bl
      std::int64_t imm = static_cast<std::int64_t>(word & 0x03ffffffU);
      if ((imm & 0x02000000) != 0) imm -= 0x04000000;
      if (at + static_cast<std::uint64_t>(imm * 4) == stubVaddr) callers.push_back(at);
    }
  }
  return callers;
}

// The symbol is defined at `vaddr` in .dynsym.
void CheckDefinedAt(const LoadedElf& elf, const char* symbol, std::uint64_t vaddr) {
  if (DynamicSymbolValue(elf, symbol) != vaddr) {
    std::fprintf(stderr, "%s: .dynsym value is not %#llx\n", symbol, static_cast<unsigned long long>(vaddr));
    QCHECK(false);
  }
}

// The heap-size and render-target-pool modules' pins (src/quest/combat/heaps_targets.h, memsys_targets.h) against the real libr15: each heap
// row's GLOB_DAT slot resolves at its pin and names a data object defined at the row's .rodata address, the .rodata word is the stock size
// and the reader word is the stock load; the pool's and Init's JUMP_SLOTs resolve at their pins, name the functions at the pinned addresses,
// and every pinned code word (the return-address sites among them) is the one in the file.
void CheckRealHeapsAndMemsys(const LoadedElf& elf) {
  namespace heaps = nevr_quest::combat::heaps;
  namespace memsys = nevr_quest::combat::memsys;
  const unsigned char* const mem = static_cast<const unsigned char*>(elf.mem);
  for (const heaps::RowPin& row : heaps::kRows) {
    Elf64_Sym sym;
    if (!DynamicSymbol(elf, row.symbol, &sym)) {
      std::fprintf(stderr, "libr15 %s: not in .dynsym\n", row.symbol);
      QCHECK(false);
      continue;
    }
    QCHECK(ELF64_ST_TYPE(sym.st_info) == STT_OBJECT && sym.st_value == row.ro);
    const GotTarget target{pinned::kLibR15, row.symbol, RelocKind::kGlobDat, pinned::kLibR15StockBuildId, row.slot};
    const SlotResolution at = ResolveSlot(elf.image, target, kAarch64Relocs);
    QCHECK_STATUS(at.status, GotStatus::kOk);
    QCHECK(at.slotVaddr == row.slot && at.symbolType == STT_OBJECT);
    std::uint64_t stock = 0;
    std::memcpy(&stock, mem + row.ro, sizeof(stock));
    std::uint32_t reader = 0;
    std::memcpy(&reader, mem + row.reader, sizeof(reader));
    if (stock != row.stock || reader != row.readerWord) {
      std::fprintf(stderr, "libr15 heap row %s: .rodata word %#llx (want %#llx), reader word %#x (want %#x)\n", row.id,
                   static_cast<unsigned long long>(stock), static_cast<unsigned long long>(row.stock), reader, row.readerWord);
      QCHECK(false);
    }
  }
  CheckTarget(elf, GotTarget{pinned::kLibR15, memsys::kAllocSymbol, RelocKind::kJumpSlot, pinned::kLibR15StockBuildId, memsys::kPins.allocSlot},
              "libr15 CSimplePool<SGRenderTargetLayout>::Alloc JUMP_SLOT");
  CheckTarget(elf, GotTarget{pinned::kLibR15, memsys::kInitSymbol, RelocKind::kJumpSlot, pinned::kLibR15StockBuildId, memsys::kPins.initSlot},
              "libr15 CSysJava::Init JUMP_SLOT");
  CheckDefinedAt(elf, memsys::kAllocSymbol, memsys::kPins.allocFn);
  CheckDefinedAt(elf, memsys::kInitSymbol, memsys::kPins.initFn);
  QCHECK(memsys::kPins.systemSlot == heaps::kRows[heaps::kSystemRow].slot);
  bool allocSiteIsPinned = false;
  bool initSiteIsPinned = false;
  for (const memsys::Word& w : memsys::kWords) {
    std::uint32_t have = 0;
    std::memcpy(&have, mem + w.vaddr, sizeof(have));
    if (have != w.word) {
      std::fprintf(stderr, "libr15 memsys word at %#llx is %#x, pinned %#x\n", static_cast<unsigned long long>(w.vaddr), have, w.word);
      QCHECK(false);
    }
    allocSiteIsPinned = allocSiteIsPinned || w.vaddr == memsys::kPins.allocSite;
    initSiteIsPinned = initSiteIsPinned || w.vaddr == memsys::kPins.initSite;
  }
  QCHECK(allocSiteIsPinned && initSiteIsPinned);  // the instruction at each return address is among the pinned words
}

// The crash and timing guards' pins (#2178, src/quest/combat/{fxtrail,voipdrop,cosmetic_guards,droneguard,peerclamp}_targets.h) against the real libr15: each
// JUMP_SLOT resolves at its pin and alone, names a function defined at the pinned address, and every pinned code word is the one in the file (the modules'
// own check, `pinned::FirstFailure`, run over the mapped file).
void CheckGuardWords(const LoadedElf& elf, const char* what, const nevr_quest::combat::pinned::Pins& pins) {
  nevr_quest::combat::pinned::Failure failure;
  if (nevr_quest::combat::pinned::FirstFailure(reinterpret_cast<std::uintptr_t>(elf.mem), &pins, 1, &failure)) {
    std::fprintf(stderr, "libr15 %s word '%s' at %#llx is %#llx, pinned %#llx\n", what, failure.what, static_cast<unsigned long long>(failure.vaddr),
                 static_cast<unsigned long long>(failure.have), static_cast<unsigned long long>(failure.want));
    QCHECK(false);
  }
}

void CheckGuardSlot(const LoadedElf& elf, const char* symbol, std::uint64_t slot, std::uint64_t fn, const char* what) {
  CheckTarget(elf, GotTarget{pinned::kLibR15, symbol, RelocKind::kJumpSlot, pinned::kLibR15StockBuildId, slot}, what);
  CheckDefinedAt(elf, symbol, fn);
}

void CheckRealCrashGuards(const LoadedElf& elf) {
  namespace fx = nevr_quest::combat::fxtrail;
  namespace vd = nevr_quest::combat::voipdrop;
  namespace cc = nevr_quest::combat::cosmetic_guards;
  namespace dg = nevr_quest::combat::droneguard;
  namespace pc = nevr_quest::combat::peerclamp;
  CheckGuardSlot(elf, fx::kEffectTimeSymbol, fx::kEffectTimeSlotVaddr, fx::kEffectTimeVaddr, "libr15 CParticleEffectCS::EffectTime JUMP_SLOT");
  CheckGuardWords(elf, "fxtrail", fx::kWordPins);
  CheckGuardSlot(elf, vd::kReceiveVoipSymbol, vd::kReceiveVoipSlotVaddr, vd::kReceiveVoipVaddr, "libr15 CR15NetVoipReceiverCS::ReceiveVoip JUMP_SLOT");
  CheckGuardWords(elf, "voipdrop", vd::kWordPins);
  CheckGuardSlot(elf, cc::kLoadSymbol, cc::kPins.slotLoad, cc::kPins.fnLoad, "libr15 CR15NetCustomizationRenderer::LoadMeshData JUMP_SLOT");
  CheckGuardSlot(elf, cc::kDestroySymbol, cc::kPins.slotDestroy, cc::kPins.fnDestroy, "libr15 CR15NetCustomizationRenderer::DestroyContext JUMP_SLOT");
  CheckGuardSlot(elf, cc::kGrowSymbol, cc::kPins.slotGrow, cc::kPins.fnGrow, "libr15 CTableXT<SR15NetCustomDrawData>::Grow JUMP_SLOT");
  CheckDefinedAt(elf, cc::kResizeSymbol, cc::kPins.fnResize);
  CheckGuardWords(elf, "cosmetic_guards", cc::kWordPins);
  CheckGuardSlot(elf, dg::kFollowSymbol, dg::kFollowSlotVaddr, dg::kFollowVaddr, "libr15 CR15NetFollowPlayerCS::Follow JUMP_SLOT");
  CheckDefinedAt(elf, dg::kRefreshCacheSymbol, dg::kRefreshCacheVaddr);
  CheckDefinedAt(elf, dg::kIsValidSymbol, dg::kIsValidVaddr);
  CheckGuardWords(elf, "droneguard", dg::kWordPins);
  CheckGuardWords(elf, "droneguard stage 1", dg::kIdxWordPins);
  CheckGuardSlot(elf, pc::kCleanupSymbol, pc::kCleanupSlotVaddr, pc::kCleanupVaddr, "libr15 SBroadcasterData::CleanupPeers JUMP_SLOT");
  CheckGuardWords(elf, "peerclamp", pc::kWordPins);
}

// The wrist HUD and shield colour modules' pins (src/quest/combat/hudmeter_targets.h, shieldgamma_targets.h, #2186) against the real libr15: each
// JUMP_SLOT resolves at its pin and names the function defined at the pinned address, and every pinned code word (Enter's and Update's first
// instruction, and the instructions that load the data layout the handlers read) is the one in the file.
void CheckRealWristHudAndShieldColour(const LoadedElf& elf) {
  namespace hud = nevr_quest::combat::hudmeter;
  namespace sg = nevr_quest::combat::shieldgamma;
  const unsigned char* const mem = static_cast<const unsigned char*>(elf.mem);
  CheckTarget(elf, GotTarget{pinned::kLibR15, hud::kSymbol, RelocKind::kJumpSlot, pinned::kLibR15StockBuildId, hud::kSlotVaddr},
              "libr15 CSetCanvasElementAttributesNode::Enter JUMP_SLOT");
  CheckDefinedAt(elf, hud::kSymbol, hud::kFnVaddr);
  CheckTarget(elf, GotTarget{pinned::kLibR15, sg::kSymbol, RelocKind::kJumpSlot, pinned::kLibR15StockBuildId, sg::kSlotVaddr},
              "libr15 CSetMaterialPropertyNode::Update JUMP_SLOT");
  CheckDefinedAt(elf, sg::kSymbol, sg::kFnVaddr);
  const auto check = [mem](const char* what, std::uint64_t vaddr, std::uint32_t pinnedWord) {
    std::uint32_t have = 0;
    std::memcpy(&have, mem + vaddr, sizeof(have));
    if (have != pinnedWord) {
      std::fprintf(stderr, "libr15 %s: the word at %#llx is %#x, not the pinned %#x\n", what, static_cast<unsigned long long>(vaddr), have, pinnedWord);
      QCHECK(false);
    }
  };
  for (const auto& w : hud::kWords) check(w.what, w.vaddr, w.word);
  for (const auto& w : sg::kWords) check(w.what, w.vaddr, w.word);
  QCHECK(hud::kWords[0].vaddr == hud::kFnVaddr && sg::kWords[0].vaddr == sg::kFnVaddr);  // the first word of each is the function's own first instruction
}

// The four resource table-step modules' pins (src/quest/combat/{meshstep,instmodel,shaderstep,tablestep}_targets.h, #2177) against the real libr15:
// the two JUMP_SLOTs resolve at their pins and name the constructors defined at the pinned addresses, the two factory words (ABS64, checked in
// CheckRealAbs64Words) name the two factory functions defined at the pinned addresses, and every pinned code word is the one in the file.
void CheckRealTableSteps(const LoadedElf& elf) {
  namespace ms = nevr_quest::combat::meshstep;
  namespace im = nevr_quest::combat::instmodel;
  namespace ss = nevr_quest::combat::shaderstep;
  namespace tbs = nevr_quest::combat::tablestep;
  const unsigned char* const mem = static_cast<const unsigned char*>(elf.mem);
  CheckTarget(elf, GotTarget{pinned::kLibR15, ms::kSymbol, RelocKind::kJumpSlot, pinned::kLibR15StockBuildId, ms::kPins.slot},
              "libr15 CGMeshListResource constructor JUMP_SLOT");
  CheckTarget(elf, GotTarget{pinned::kLibR15, im::kSymbol, RelocKind::kJumpSlot, pinned::kLibR15StockBuildId, im::kPins.slot},
              "libr15 CGInstancedModelResource constructor JUMP_SLOT");
  CheckDefinedAt(elf, ms::kSymbol, ms::kPins.ctor);
  CheckDefinedAt(elf, im::kSymbol, im::kPins.ctor);
  CheckDefinedAt(elf, ss::kSymbol, ss::kPins.fn);
  CheckDefinedAt(elf, tbs::kSymbol, tbs::kPins.fn);
  // The factory words are the two the ABS64 table pins, and the slots the targets name.
  bool shaderWord = false;
  bool tableWord = false;
  for (const RealAbs64Word& w : kRealAbs64Words) {
    shaderWord = shaderWord || (std::strcmp(w.symbol, ss::kSymbol) == 0 && w.vaddr == ss::kPins.slot);
    tableWord = tableWord || (std::strcmp(w.symbol, tbs::kSymbol) == 0 && w.vaddr == tbs::kPins.slot);
  }
  QCHECK(shaderWord && tableWord);
  const auto checkWords = [&mem](const char* module, const nevr_quest::combat::table_step::PinWord* words, std::size_t count) {
    for (std::size_t i = 0; i < count; ++i) {
      std::uint32_t have = 0;
      std::memcpy(&have, mem + words[i].vaddr, sizeof(have));
      if (have != words[i].word) {
        std::fprintf(stderr, "libr15 %s word at %#llx is %#x, pinned %#x\n", module, static_cast<unsigned long long>(words[i].vaddr), have,
                     words[i].word);
        QCHECK(false);
      }
    }
  };
  checkWords("meshstep", ms::kWords, ms::kWordCount);
  checkWords("instmodel", im::kWords, im::kWordCount);
  checkWords("tablestep", tbs::kWords, tbs::kWordCount);
  // The two data words the reconstruction reads its vtables from are the GLOB_DAT words of the two vtable symbols (a pin on any other word reads
  // another object's address: 0x36fc7d8 is a JUMP_SLOT of an unrelated function).
  CheckTarget(elf, GotTarget{pinned::kLibR15, ms::kVtblPresenceSymbol, RelocKind::kGlobDat, pinned::kLibR15StockBuildId, ms::kPins.vtblPresence},
              "libr15 CPresence vtable GLOB_DAT");
  CheckTarget(elf, GotTarget{pinned::kLibR15, ms::kVtblMeshSymbol, RelocKind::kGlobDat, pinned::kLibR15StockBuildId, ms::kPins.vtblMesh},
              "libr15 CGMeshListResource vtable GLOB_DAT");
}

// dronekill's and dronemuzzle's pins (src/quest/combat/dronekill_targets.h, dronemuzzle_targets.h) against the real libr15: the six JUMP_SLOTs resolve
// at their pins, each symbol is defined at the function the pin calls real, the comparator's slot is the BinarySearch lambda's, and FireBulletLocal's
// two calls are the `bl`s whose return addresses the entries compare x30 with (0x97b7910e bl WorldTeleport's stub at 0x210c228, 0x97b8b260 bl
// FireBullet's at 0x210c2a0; the words after them, 0x9105e3e0 and 0xf9400268, are the call sites).
void CheckRealDrones(const LoadedElf& elf) {
  namespace dk = nevr_quest::combat::dronekill;
  namespace dm = nevr_quest::combat::dronemuzzle;
  const unsigned char* const mem = static_cast<const unsigned char*>(elf.mem);
  const struct {
    const char* symbol;
    std::uint64_t slot, fn;
    const char* what;
  } slots[] = {{dk::kActorSymbol, dk::kPins.actorSlot, dk::kPins.actorFn, "libr15 SComponentNodeUtils::Actor JUMP_SLOT"},
               {dk::kEnterSymbol, dk::kPins.enterSlot, dk::kPins.enterFn, "libr15 CEnableComponentNode::Enter JUMP_SLOT"},
               {dk::kFireSymbol, dk::kPins.fireSlot, dk::kPins.fireFn, "libr15 CR15NetAutoTargetCS::FireBulletLocal JUMP_SLOT"},
               {dk::kAttackSymbol, dk::kPins.attackSlot, dk::kPins.attackFn, "libr15 CR15NetAutoTargetCS::AttackTarget JUMP_SLOT"},
               {dm::kFireSymbol, dm::kPins.fireSlot, dm::kPins.fireFn, "libr15 CR15NetBulletCS::FireBullet JUMP_SLOT"}};
  for (const auto& s : slots) {
    CheckTarget(elf, GotTarget{pinned::kLibR15, s.symbol, RelocKind::kJumpSlot, pinned::kLibR15StockBuildId, s.slot}, s.what);
    CheckDefinedAt(elf, s.symbol, s.fn);
  }
  // WorldTeleport also has a GLOB_DAT word (0x370bcc0, its address taken for 15 reads elsewhere; the module does not touch it), so CheckTarget's
  // "no relocation of the other type" does not hold for it: the JUMP_SLOT is checked at its pin, alone, and the GLOB_DAT is where it is.
  {
    const GotTarget jump{pinned::kLibR15, dm::kTeleportSymbol, RelocKind::kJumpSlot, pinned::kLibR15StockBuildId, dm::kPins.teleportSlot};
    const SlotResolution at = ResolveSlot(elf.image, jump, kAarch64Relocs);
    QCHECK_STATUS(at.status, GotStatus::kOk);
    QCHECK(at.slotVaddr == dm::kPins.teleportSlot && at.restoreReadOnly);
    GotTarget alone = jump;
    alone.slotVaddr = std::nullopt;
    const SlotResolution unpinned = ResolveSlot(elf.image, alone, kAarch64Relocs);
    QCHECK_STATUS(unpinned.status, GotStatus::kOk);
    QCHECK(unpinned.slotVaddr == dm::kPins.teleportSlot);
    alone.kind = RelocKind::kGlobDat;
    const SlotResolution glob = ResolveSlot(elf.image, alone, kAarch64Relocs);
    QCHECK_STATUS(glob.status, GotStatus::kOk);
    QCHECK(glob.slotVaddr == 0x370bcc0ULL);
    CheckDefinedAt(elf, dm::kTeleportSymbol, dm::kPins.teleportFn);
  }
  CheckTarget(elf,
              GotTarget{pinned::kLibR15, "_ZZN10NRadEngine12BinarySearchINS_10CSimpleKeyItNS_12SComponentIDEEEPS3_S2_EEjRKT0_yRKT1_RyENKUlRS3_RKS2_E_clESC_SE_",
                        RelocKind::kJumpSlot, pinned::kLibR15StockBuildId, dk::kPins.cmpSlot},
              "libr15 BinarySearch comparator JUMP_SLOT");
  const struct {
    std::uint64_t vaddr;
    std::uint32_t word;
  } words[] = {{dm::kPins.teleportRet - 4, 0x97b7910e}, {dm::kPins.teleportRet, 0x9105e3e0}, {dm::kPins.fireRet - 4, 0x97b8b260}, {dm::kPins.fireRet, 0xf9400268}};
  for (const auto& w : words) {
    std::uint32_t have = 0;
    std::memcpy(&have, mem + w.vaddr, sizeof(have));
    if (have != w.word) {
      std::fprintf(stderr, "libr15 dronemuzzle call-site word at %#llx is %#x, pinned %#x\n", static_cast<unsigned long long>(w.vaddr), have, w.word);
      QCHECK(false);
    }
  }
}

// The headset gates' pins (src/quest/combat/headset_gates_targets.h) against the real libr15: both JUMP_SLOTs resolve at their pins, the symbols are the
// functions the pins call real (defined at the pinned addresses), each caller range's return-address site is inside its range and among the pinned
// words, and every pinned word is the one in the file.
void CheckRealHeadsetGates(const LoadedElf& elf) {
  namespace hg = nevr_quest::combat::headset_gates;
  const unsigned char* const mem = static_cast<const unsigned char*>(elf.mem);
  CheckTarget(elf, GotTarget{pinned::kLibR15, hg::kPartySymbol, RelocKind::kJumpSlot, pinned::kLibR15StockBuildId, hg::kPins.partySlot},
              "libr15 CR15NetGame::PartyMemberHeadsetType JUMP_SLOT");
  CheckTarget(elf, GotTarget{pinned::kLibR15, hg::kHeadsetSymbol, RelocKind::kJumpSlot, pinned::kLibR15StockBuildId, hg::kPins.headsetSlot},
              "libr15 CVR::HeadsetType JUMP_SLOT");
  CheckDefinedAt(elf, hg::kPartySymbol, hg::kPins.partyFn);
  CheckDefinedAt(elf, hg::kHeadsetSymbol, hg::kPins.headsetFn);
  for (const hg::Word& w : hg::kWords) {
    std::uint32_t have = 0;
    std::memcpy(&have, mem + w.vaddr, sizeof(have));
    if (have != w.word) {
      std::fprintf(stderr, "libr15 headset gate word at %#llx is %#x, pinned %#x\n", static_cast<unsigned long long>(w.vaddr), have, w.word);
      QCHECK(false);
    }
  }
  // The bot gate's condition: the LoadLevelName vtable word is the slot levelname's own table pins as an ABS64 relocation of CR15Game::LoadLevelName, and
  // the stock function is levelname's kFnVaddr. kRealAbs64Words above is what checks the slot; these are its values, and the symbol is defined at the stock address.
  QCHECK(hg::kPins.levelNameSlot == 0x362ef90 && hg::kPins.levelNameStock == 0x1202ecc);
  CheckDefinedAt(elf, "_ZNK10NRadEngine8NRadGame8CR15Game13LoadLevelNameENS_9CSymbol64E", hg::kPins.levelNameStock);  // the stock function the slot holds
  // The call sites: the return address of each gate's call is in its range, and the instruction there is pinned.
  const struct {
    std::uint64_t site, lo, hi;
  } sites[] = {{0x232c814, hg::kPins.permLo, hg::kPins.permHi}, {0x124dd44, hg::kPins.botsLo, hg::kPins.botsHi}, {0x202baa4, hg::kPins.linkLo, hg::kPins.linkHi}};
  for (const auto& site : sites) {
    QCHECK(site.site >= site.lo && site.site < site.hi);
    bool pinnedWord = false;
    for (const hg::Word& w : hg::kWords) pinnedWord = pinnedWord || w.vaddr == site.site;
    QCHECK(pinnedWord);
  }
  // The Bind's frame: `stp x19, x30, [sp, #0x10]` after `sub sp, sp, #0x20` puts the caller's address at sp + 0x18.
  QCHECK(hg::kBindSavedLrOffset == 0x10 + sizeof(std::uint64_t));
}

// The slot a PLT stub jumps through, decoded from the stub's own three words (`adrp x16, page; ldr x17, [x16, #off]; add ...; br x17`): the page the adrp
// names plus the ldr's scaled offset. 0 when the first two words are not that shape.
std::uint64_t PltStubSlot(const LoadedElf& elf, std::uint64_t stub) {
  std::uint32_t adrp = 0, ldr = 0;
  std::memcpy(&adrp, static_cast<const unsigned char*>(elf.mem) + stub, sizeof(adrp));
  std::memcpy(&ldr, static_cast<const unsigned char*>(elf.mem) + stub + 4, sizeof(ldr));
  if ((adrp & 0x9f00001fU) != 0x90000010U || (ldr & 0xffc003ffU) != 0xf9400211U) return 0;  // adrp x16 / ldr x17, [x16, #imm]
  std::int64_t imm = static_cast<std::int64_t>(((adrp >> 5) & 0x7ffffU) << 2 | ((adrp >> 29) & 3U));
  if ((imm & 0x100000) != 0) imm -= 0x200000;  // sign-extend the 21-bit page offset
  return ((stub & ~0xfffULL) + static_cast<std::uint64_t>(imm << 12)) + static_cast<std::uint64_t>(((ldr >> 10) & 0xfffU) * 8);
}

// `adrp xN` at `adrpAt` followed by `ldr xM, [xN, #imm]` at `adrpAt + 4`: the address the pair loads from. 0 when it is not that shape.
std::uint64_t AdrpLdrAddress(const LoadedElf& elf, std::uint64_t adrpAt) {
  std::uint32_t adrp = 0, ldr = 0;
  std::memcpy(&adrp, static_cast<const unsigned char*>(elf.mem) + adrpAt, sizeof(adrp));
  std::memcpy(&ldr, static_cast<const unsigned char*>(elf.mem) + adrpAt + 4, sizeof(ldr));
  if ((adrp & 0x9f000000U) != 0x90000000U || (ldr & 0xffc00000U) != 0xf9400000U || ((ldr >> 5) & 0x1fU) != (adrp & 0x1fU)) return 0;
  std::int64_t imm = static_cast<std::int64_t>(((adrp >> 5) & 0x7ffffU) << 2 | ((adrp >> 29) & 3U));
  if ((imm & 0x100000) != 0) imm -= 0x200000;
  return ((adrpAt & ~0xfffULL) + static_cast<std::uint64_t>(imm << 12)) + static_cast<std::uint64_t>(((ldr >> 10) & 0xfffU) * 8);
}

// True when [vaddr, vaddr + size) lies in a writable PT_LOAD of the file (the game's data: mapped for the life of the process).
bool InWritableLoad(const LoadedElf& elf, std::uint64_t vaddr, std::uint64_t size) {
  for (const Elf64_Phdr& ph : elf.phdrs) {
    if (ph.p_type == PT_LOAD && (ph.p_flags & PF_W) != 0 && vaddr >= ph.p_vaddr && vaddr + size <= ph.p_vaddr + ph.p_memsz) return true;
  }
  return false;
}

// The global_mp level-name and booster-pool modules' pins (src/quest/combat/levelname_targets.h, boosterpool_targets.h) against the real libr15: the
// four vtable words are ABS64 relocations naming CR15Game::LoadLevelName (CheckRealAbs64Words checks them one by one), the symbol is defined at the
// address the words hold, the plain function's stub jumps through the JUMP_SLOT of the symbol defined at the pinned address, every pinned code word
// is the one in the file, and the booster's slot, Append's stub and the plain name's address are where AllocateExclusive's own code reads them.
void CheckRealLevelNameAndBoosterPool(const LoadedElf& elf) {
  namespace ln = nevr_quest::combat::levelname::targets;
  namespace bp = nevr_quest::combat::boosterpool::targets;
  const unsigned char* const mem = static_cast<const unsigned char*>(elf.mem);
  CheckDefinedAt(elf, ln::kSymbol, ln::kFnVaddr);
  for (std::size_t i = 0; i < ln::kSlotCount; ++i) {
    const GotTarget word{pinned::kLibR15, ln::kSymbol, RelocKind::kAbs64, pinned::kLibR15StockBuildId, ln::kSlots[i]};
    const SlotResolution at = ResolveSlot(elf.image, word, kAarch64Relocs);
    QCHECK_STATUS(at.status, GotStatus::kOk);
    QCHECK(at.slotVaddr == ln::kSlots[i] && at.restoreReadOnly);
    std::uint64_t value = 0;  // the word holds the function's own address in the file (the loader adds the base)
    std::memcpy(&value, mem + ln::kSlots[i], sizeof(value));
    QCHECK(value == 0 || value == ln::kFnVaddr);
  }
  CheckTarget(elf, GotTarget{pinned::kLibR15, ln::kPlainSymbol, RelocKind::kJumpSlot, pinned::kLibR15StockBuildId, ln::kPlainSlotVaddr},
              "libr15 CncaGame::LoadLevelName JUMP_SLOT");
  CheckDefinedAt(elf, ln::kPlainSymbol, ln::kPlainFnVaddr);
  QCHECK(PltStubSlot(elf, ln::kPlainStubVaddr) == ln::kPlainSlotVaddr);  // the stub the module calls is the PLT stub of that slot
  for (const ln::PinnedWord& w : ln::kCodeWords) {
    std::uint32_t have = 0;
    std::memcpy(&have, mem + w.vaddr, sizeof(have));
    if (have != w.word) {
      std::fprintf(stderr, "libr15 levelname %s: the word at %#llx is %#x, not the pinned %#x\n", w.what, static_cast<unsigned long long>(w.vaddr), have, w.word);
      QCHECK(false);
    }
  }

  CheckTarget(elf, GotTarget{pinned::kLibR15, bp::kSymbol, RelocKind::kJumpSlot, pinned::kLibR15StockBuildId, bp::kSlotVaddr},
              "libr15 CncaGameSpace::AllocatePooledActor JUMP_SLOT");
  CheckDefinedAt(elf, bp::kSymbol, bp::kFnVaddr);
  CheckTarget(elf, GotTarget{pinned::kLibR15, bp::kAppendSymbol, RelocKind::kJumpSlot, pinned::kLibR15StockBuildId, bp::kAppendSlotVaddr},
              "libr15 CSymbol64::Append JUMP_SLOT");
  QCHECK(PltStubSlot(elf, bp::kStubVaddr) == bp::kSlotVaddr);
  QCHECK(PltStubSlot(elf, bp::kAppendStubVaddr) == bp::kAppendSlotVaddr);
  QCHECK(AdrpLdrAddress(elf, 0x2110f38) == bp::kPlainNameVaddr);  // AllocateExclusive loads the plain name from there
  QCHECK(InWritableLoad(elf, bp::kPlainNameVaddr, sizeof(std::uint64_t)));
  QCHECK(bp::kAllocateExclusiveVaddr == DynamicSymbolValue(elf, "_ZN10NRadEngine8NRadGame16CR15NetBoosterCS17AllocateExclusiveEv"));
  for (const bp::PinnedWord& w : bp::kCodeWords) {
    std::uint32_t have = 0;
    std::memcpy(&have, mem + w.vaddr, sizeof(have));
    if (have != w.word) {
      std::fprintf(stderr, "libr15 boosterpool %s: the word at %#llx is %#x, not the pinned %#x\n", w.what, static_cast<unsigned long long>(w.vaddr), have, w.word);
      QCHECK(false);
    }
  }
}

// The pins of gun connect, practice AI bots and the gun hand default (#2185: gunconnect_targets.h, aibots_targets.h, weapon_arm_targets.h and the
// net game step they share, netgame_targets.h) against the real libr15: every function and object the modules call or read is defined at its pinned
// address (the vtables the gun and equipment systems carry as their first word included), and every pinned code word is the one in the file.
void CheckRealGunsAndBots(const LoadedElf& elf) {
  namespace gt = nevr_quest::combat::gunconnect::targets;
  namespace at = nevr_quest::combat::aibots::targets;
  namespace wt = nevr_quest::combat::weapon_arm::targets;
  namespace ng = nevr_quest::combat::netgame;
  const unsigned char* const mem = static_cast<const unsigned char*>(elf.mem);
  CheckDefinedAt(elf, gt::kConnectSymbol, gt::kConnectVaddr);
  CheckDefinedAt(elf, gt::kHasTagSymbol, gt::kHasTagVaddr);
  CheckDefinedAt(elf, gt::kTagCombatSymbol, gt::kTagCombatVaddr);
  CheckDefinedAt(elf, gt::kGunCsVtableSymbol, gt::kGunCsVtableVaddr);
  CheckDefinedAt(elf, ng::kNetGameMTSymbol, ng::kNetGameMTVaddr);
  CheckDefinedAt(elf, ng::kUserActorSymbol, ng::kUserActorVaddr);
  CheckDefinedAt(elf, at::kEnableSymbol, at::kEnableVaddr);
  CheckDefinedAt(elf, at::kScenariosSymbol, at::kScenariosVaddr);
  CheckDefinedAt(elf, at::kConnectBotSymbol, at::kConnectBotVaddr);
  CheckDefinedAt(elf, at::kUpdateExpressionSymbol, at::kUpdateExpressionVaddr);
  for (const auto* pin : {&wt::kClientProfile, &wt::kTString, &wt::kJsonInt, &wt::kIsValid, &wt::kGetArm, &wt::kSetArm, &wt::kInvoke, &wt::kQueue}) {
    CheckDefinedAt(elf, pin->symbol, pin->vaddr);
  }
  CheckDefinedAt(elf, wt::kEquipCsVtableSymbol, wt::kEquipCsVtableVaddr);
  QCHECK(gt::kGunCsVptrVaddr == 0x3696050 && wt::kEquipCsVptrVaddr == 0x3698200);  // the values an object's first word carries in the reference build
  const struct {
    const char* what;
    nevr_quest::combat::pinned::Pins pins;
  } lists[] = {{"gunconnect", gt::kPins},
               {"gunconnect (ExclusiveUpdateConnect)", gt::kConnectPins},
               {"aibots", at::kPins},
               {"weapon_arm", wt::kPins},
               {"netgame", ng::kPins},
               {"gamespace", nevr_quest::combat::gamespace::targets::kPins}};
  for (const auto& list : lists) {
    for (std::size_t i = 0; i < list.pins.wordCount; ++i) {
      std::uint32_t have = 0;
      std::memcpy(&have, mem + list.pins.words[i].vaddr, sizeof(have));
      if (have != list.pins.words[i].word) {
        std::fprintf(stderr, "libr15 %s: %s at %#llx is %#x, pinned %#x\n", list.what, list.pins.words[i].what, static_cast<unsigned long long>(list.pins.words[i].vaddr), have,
                     list.pins.words[i].word);
        QCHECK(false);
      }
    }
    for (std::size_t i = 0; i < list.pins.quadCount; ++i) {
      std::uint64_t have = 0;
      std::memcpy(&have, mem + list.pins.quads[i].vaddr, sizeof(have));
      if (have != list.pins.quads[i].value) {
        std::fprintf(stderr, "libr15 %s: %s at %#llx is %#llx, pinned %#llx\n", list.what, list.pins.quads[i].what, static_cast<unsigned long long>(list.pins.quads[i].vaddr),
                     static_cast<unsigned long long>(have), static_cast<unsigned long long>(list.pins.quads[i].value));
        QCHECK(false);
      }
    }
  }
  QCHECK(at::kEnableFirstWord == at::kWords[0].word);
}

// The EC client's pins (src/quest/combat/ec_targets.h, #2187) against the real files: libr15's five JUMP_SLOTs resolve at their pins and the four
// libr15 functions are defined where the pins say; in each of the three log libraries the WriteLogV JUMP_SLOT resolves at its pin, WriteLog and
// WriteLogV are defined at the pinned addresses, WriteLog's 25 words are the pinned body with that library's own `bl`, the `bl` reaches the pinned
// stub, and the stub's four words load the pinned slot.
void CheckRealEc(const LoadedElf& r15, const LoadedElf& ovr, const LoadedElf& rad) {
  namespace ec = nevr_quest::combat::ec;
  CheckTarget(r15, GotTarget{pinned::kLibR15, ec::kRecvfromSymbol, RelocKind::kJumpSlot, pinned::kLibR15StockBuildId, ec::kPins.recvfromSlot},
              "libr15 recvfrom JUMP_SLOT");
  CheckTarget(r15, GotTarget{pinned::kLibR15, ec::kSendtoSymbol, RelocKind::kJumpSlot, pinned::kLibR15StockBuildId, ec::kPins.sendtoSlot},
              "libr15 sendto JUMP_SLOT");
  CheckTarget(r15, GotTarget{pinned::kLibR15, ec::kReloadSymbol, RelocKind::kJumpSlot, pinned::kLibR15StockBuildId, ec::kPins.reloadSlot},
              "libr15 NR15::ReloadEquipmentConfig JUMP_SLOT");
  CheckTarget(r15, GotTarget{pinned::kLibR15, ec::kUnloadSymbol, RelocKind::kJumpSlot, pinned::kLibR15StockBuildId, ec::kPins.unloadSlot},
              "libr15 NR15::UnloadEquipmentConfig JUMP_SLOT");
  CheckDefinedAt(r15, ec::kReloadSymbol, ec::kPins.reloadFn);
  CheckDefinedAt(r15, ec::kUnloadSymbol, ec::kPins.unloadFn);
  // #2333: the GLOB_DAT word BeginMultiplayer registers CR15NetGame::LobbySettingsCB(SMsg) from, and the function it holds
  CheckTarget(r15, GotTarget{pinned::kLibR15, ec::kLobbySettingsSymbol, RelocKind::kGlobDat, pinned::kLibR15StockBuildId, ec::kPins.lobbySettingsSlot},
              "libr15 ec lobby settings callback");
  CheckDefinedAt(r15, ec::kLobbySettingsSymbol, ec::kPins.lobbySettingsFn);
  const LoadedElf* const elfs[ec::kLogLibs] = {&r15, &ovr, &rad};
  const char* const stockIds[ec::kLogLibs] = {pinned::kLibR15StockBuildId, pinned::kPnsovrBuildId, pinned::kPnsradBuildId};
  for (std::size_t i = 0; i < ec::kLogLibs; ++i) {
    const ec::LogLib& lib = ec::kLogLib[i];
    const LoadedElf& elf = *elfs[i];
    CheckTarget(elf, GotTarget{lib.module, ec::kWriteLogVSymbol, RelocKind::kJumpSlot, stockIds[i], lib.slot}, lib.module);
    CheckDefinedAt(elf, ec::kWriteLogVSymbol, lib.fn);
    CheckDefinedAt(elf, ec::kWriteLogSymbol, lib.writeLogFn);
    const unsigned char* const mem = static_cast<const unsigned char*>(elf.mem);
    for (std::size_t w = 0; w < ec::kWriteLogWords; ++w) {
      std::uint32_t have = 0;
      std::memcpy(&have, mem + lib.writeLogFn + 4 * w, sizeof(have));
      const std::uint32_t want = w == ec::kWriteLogBlIndex ? static_cast<std::uint32_t>(lib.blWord) : ec::kWriteLogBody[w];
      if (have != want) {
        std::fprintf(stderr, "%s WriteLog word %zu is %#x, pinned %#x\n", lib.module, w, have, want);
        QCHECK(false);
      }
    }
    // the `bl` (imm26, words) reaches the stub
    const std::int64_t imm = static_cast<std::int64_t>(static_cast<std::int32_t>(static_cast<std::uint32_t>(lib.blWord) << 6) >> 6);
    QCHECK(lib.writeLogFn + 4 * ec::kWriteLogBlIndex + static_cast<std::uint64_t>(imm * 4) == lib.stubAt);
    for (std::size_t w = 0; w < 4; ++w) {
      std::uint32_t have = 0;
      std::memcpy(&have, mem + lib.stubAt + 4 * w, sizeof(have));
      if (have != lib.stub[w]) {
        std::fprintf(stderr, "%s WriteLogV stub word %zu is %#x, pinned %#x\n", lib.module, w, have, lib.stub[w]);
        QCHECK(false);
      }
    }
    // adrp x16 (immlo bits 29-30, immhi bits 5-23) + the ldr's imm12 * 8 is the slot
    const std::uint32_t adrp = lib.stub[0], ldr = lib.stub[1];
    const std::uint64_t page = ((static_cast<std::uint64_t>((adrp >> 5) & 0x7ffff) << 2) | ((adrp >> 29) & 3)) << 12;
    const std::uint64_t slot = ((lib.stubAt & ~0xfffULL) + page) + (((ldr >> 10) & 0xfff) * 8);
    if (slot != lib.slot) {
      std::fprintf(stderr, "%s WriteLogV stub loads %#llx, the pinned slot is %#llx\n", lib.module, static_cast<unsigned long long>(slot),
                   static_cast<unsigned long long>(lib.slot));
      QCHECK(false);
    }
  }
}

// The combat music's pins (src/quest/combat/music_targets.h) against the real libr15: the JUMP_SLOT resolves at its pin, PostSoundEvent is defined at the pinned
// address, and the 29 code words are the file's.
void CheckRealMusic(const LoadedElf& elf) {
  namespace mu = nevr_quest::combat::music::targets;
  const unsigned char* const mem = static_cast<const unsigned char*>(elf.mem);
  CheckTarget(elf, GotTarget{pinned::kLibR15, mu::kSymbol, RelocKind::kJumpSlot, pinned::kLibR15StockBuildId, mu::kSlotVaddr},
              "libr15 CWwiseEngine::PostSoundEvent JUMP_SLOT");
  CheckDefinedAt(elf, mu::kSymbol, mu::kStockVaddr);
  QCHECK(mu::kWords[0].vaddr == mu::kStockVaddr);
  for (const mu::Word& w : mu::kWords) {
    std::uint32_t have = 0;
    std::memcpy(&have, mem + w.vaddr, sizeof(have));
    if (have != w.word) {
      std::fprintf(stderr, "libr15 PostSoundEvent word at %#llx is %#x, pinned %#x\n", static_cast<unsigned long long>(w.vaddr), have, w.word);
      QCHECK(false);
    }
  }
}

// The scanner-sphere watchdog's pins (src/quest/combat/stuck_scanner_targets.h) against the real libr15: the two vtable words are ABS64 relocations of the two
// CModelCS functions at their pins (kRealAbs64Words checks them: two words name each function, so a target pins its word), the event JUMP_SLOT resolves at its pin, the three functions are defined at the pinned addresses, and the 34 code words are
// the file's.
void CheckRealStuckScanner(const LoadedElf& elf) {
  namespace sd = nevr_quest::combat::stuck_scanner::targets;
  const unsigned char* const mem = static_cast<const unsigned char*>(elf.mem);
  CheckTarget(elf, GotTarget{pinned::kLibR15, sd::kEventSymbol, RelocKind::kJumpSlot, pinned::kLibR15StockBuildId, sd::kPins.eventSlot},
              "libr15 CncaGameSpace::SendComponentEventGlobal JUMP_SLOT");
  // The two ABS64 words are in CModelCS's vtable, not its sibling's (CTestModelCS lists the same two functions at the same offsets): the object symbol
  // _ZTVN10NRadEngine8CModelCSE holds both slots, and the sibling's vtable does not.
  Elf64_Sym vtable;
  if (!DynamicSymbol(elf, "_ZTVN10NRadEngine8CModelCSE", &vtable)) {
    std::fprintf(stderr, "libr15: _ZTVN10NRadEngine8CModelCSE is not in .dynsym\n");
    QCHECK(false);
  } else {
    QCHECK(ELF64_ST_TYPE(vtable.st_info) == STT_OBJECT);
    QCHECK(sd::kPins.enabledSlot >= vtable.st_value && sd::kPins.enabledSlot + 8 <= vtable.st_value + vtable.st_size);
    QCHECK(sd::kPins.disabledSlot >= vtable.st_value && sd::kPins.disabledSlot + 8 <= vtable.st_value + vtable.st_size);
    QCHECK(sd::kPins.enabledSlot - vtable.st_value == 0x68 && sd::kPins.disabledSlot - vtable.st_value == 0x70);
  }
  Elf64_Sym sibling;
  if (DynamicSymbol(elf, "_ZTVN10NRadEngine12CTestModelCSE", &sibling)) {
    QCHECK(!(sd::kPins.enabledSlot >= sibling.st_value && sd::kPins.enabledSlot < sibling.st_value + sibling.st_size));
    QCHECK(!(sd::kPins.disabledSlot >= sibling.st_value && sd::kPins.disabledSlot < sibling.st_value + sibling.st_size));
  }
  CheckDefinedAt(elf, sd::kEnabledSymbol, sd::kPins.enabledFn);
  CheckDefinedAt(elf, sd::kDisabledSymbol, sd::kPins.disabledFn);
  CheckDefinedAt(elf, sd::kEventSymbol, sd::kPins.eventFn);
  for (const sd::Word& w : sd::kWords) {
    std::uint32_t have = 0;
    std::memcpy(&have, mem + w.vaddr, sizeof(have));
    if (have != w.word) {
      std::fprintf(stderr, "libr15 stuck_scanner word at %#llx is %#x, pinned %#x\n", static_cast<unsigned long long>(w.vaddr), have, w.word);
      QCHECK(false);
    }
  }
}

// The impact sounds' and the level decals' pins (src/quest/combat/impact_sound_targets.h, decals_targets.h) against the real libr15: LoadSoundSettings' JUMP_SLOT,
// UpdateMovement's GLOB_DAT and kSoundSettings' GLOB_DAT resolve at their pins; the functions are defined at the pinned
// addresses; the four hit-code words and the seven stub words of the rebuilt loader are the ones in the file; the two modules name the same Shutdown word,
// whose ABS64 relocation kRealAbs64Words resolves.
void CheckRealImpactSoundAndDecals(const LoadedElf& elf) {
  namespace is = nevr_quest::combat::impact_sound;
  namespace dc = nevr_quest::combat::decals;
  const unsigned char* const mem = static_cast<const unsigned char*>(elf.mem);
  CheckTarget(elf, GotTarget{pinned::kLibR15, is::kLoadSymbol, RelocKind::kJumpSlot, pinned::kLibR15StockBuildId, is::kLoadSlotVa}, "libr15 LoadSoundSettings JUMP_SLOT");
  CheckTarget(elf, GotTarget{pinned::kLibR15, "_ZN10NRadEngine8NRadGame15CR15NetBulletCS14kSoundSettingsE", RelocKind::kGlobDat, pinned::kLibR15StockBuildId,
                             is::kSoundSettingsGotVa},
              "libr15 kSoundSettings GLOB_DAT");
  CheckTarget(elf, GotTarget{pinned::kLibR15, dc::kUpdateSymbol, RelocKind::kGlobDat, pinned::kLibR15StockBuildId, dc::kUpdateSlotVa},
              "libr15 CR15NetBulletCS::UpdateMovement GLOB_DAT");
  CheckDefinedAt(elf, is::kLoadSymbol, is::kLoadFnVa);
  CheckDefinedAt(elf, is::kShutdownSymbol, is::kShutdownFnVa);
  CheckDefinedAt(elf, "_ZN10NRadEngine8NRadGame15CR15NetBulletCS14kSoundSettingsE", is::kSoundSettingsVa);
  CheckDefinedAt(elf, dc::kUpdateSymbol, dc::kUpdateRealVa);
  QCHECK(std::strcmp(is::kShutdownSymbol, dc::kShutdownSymbol) == 0 && is::kShutdownSlotVa == dc::kShutdownSlotVa && is::kShutdownFnVa == dc::kShutdownRealVa);
  for (const is::CodeWord& w : is::kCode) {
    std::uint32_t have = 0;
    std::memcpy(&have, mem + w.va, sizeof(have));
    if (have != w.want) {
      std::fprintf(stderr, "libr15 impact-sound hit-code word at %#llx is %#x, pinned %#x\n", static_cast<unsigned long long>(w.va), have, w.want);
      QCHECK(false);
    }
  }
  for (const is::RebuildCallee& c : is::kRebuildCallees) {
    std::uint32_t have = 0;
    std::memcpy(&have, mem + c.elf, sizeof(have));
    if (have != c.firstWord) {
      std::fprintf(stderr, "libr15 stub %s at %#llx is %#x, pinned %#x\n", c.name, static_cast<unsigned long long>(c.elf), have, c.firstWord);
      QCHECK(false);
    }
  }
}

// The static BVH's and the wall-fire check's pins (src/quest/combat/bvh_targets.h, wallfire_targets.h) against the real libr15: the six bvh JUMP_SLOTs and the
// QueryCollision JUMP_SLOT resolve at their pins, each symbol is defined at the function the pin calls real, the StaticRaycastOccluded slot (read, not hooked)
// resolves, FireGunLocal's site word is the pinned one, and the word before each of the three allowed return addresses is a `bl` to StaticRaycast's PLT stub.
void CheckRealBvhAndWallfire(const LoadedElf& elf) {
  namespace bv = nevr_quest::combat::bvh;
  namespace wf = nevr_quest::combat::wallfire;
  const unsigned char* const mem = static_cast<const unsigned char*>(elf.mem);
  const struct {
    const char* symbol;
    const char* name;
    bv::Slot slot;
  } bvhSlots[] = {{bv::kInitSymbol, "libr15 CBVHTree::Initialize JUMP_SLOT", bv::kPins.init},
                  {bv::kShutSymbol, "libr15 CBVHTree::Shutdown JUMP_SLOT", bv::kPins.shutdown},
                  {bv::kIntersectSymbol, "libr15 CBVHTree::Intersect JUMP_SLOT", bv::kPins.intersect},
                  {bv::kOccludedSymbol, "libr15 CBVHTree::Occluded JUMP_SLOT", bv::kPins.occluded},
                  {bv::kTouchSymbol, "libr15 CR15TouchInteractQuery::RayQueryStatic JUMP_SLOT", bv::kPins.touch},
                  {bv::kGateSymbol, "libr15 CncaGameSpace::StaticRaycast JUMP_SLOT", bv::kPins.gate}};
  for (const auto& b : bvhSlots) {
    CheckTarget(elf, GotTarget{pinned::kLibR15, b.symbol, RelocKind::kJumpSlot, pinned::kLibR15StockBuildId, b.slot.slot}, b.name);
    CheckDefinedAt(elf, b.symbol, b.slot.fn);
  }
  CheckTarget(elf, GotTarget{pinned::kLibR15, wf::kQuerySymbol, RelocKind::kJumpSlot, pinned::kLibR15StockBuildId, wf::kPins.querySlot},
              "libr15 CncaGameSpace::QueryCollision JUMP_SLOT");
  CheckDefinedAt(elf, wf::kQuerySymbol, wf::kPins.queryFn);
  std::uint32_t site = 0;
  std::memcpy(&site, mem + wf::kPins.site, sizeof(site));
  if (site != wf::kPins.siteWord) {
    std::fprintf(stderr, "libr15 FireGunLocal site word at %#llx is %#x, pinned %#x\n", static_cast<unsigned long long>(wf::kPins.site), site,
                 wf::kPins.siteWord);
    QCHECK(false);
  }
  // StaticRaycastOccluded: its JUMP_SLOT (read, never hooked) resolves at the pin and the function is defined there; CncaGame's own function (the word at its
  // vtable +0x278) is defined at the pin.
  const char* const kGsOccluded = "_ZNK10NRadEngine13CncaGameSpace21StaticRaycastOccludedERKNS_8C3VectorES3_";
  CheckTarget(elf, GotTarget{pinned::kLibR15, kGsOccluded, RelocKind::kJumpSlot, pinned::kLibR15StockBuildId, wf::kPins.occludedSlot},
              "libr15 CncaGameSpace::StaticRaycastOccluded JUMP_SLOT");
  CheckDefinedAt(elf, kGsOccluded, wf::kPins.occludedFn);
  CheckDefinedAt(elf, "_ZNK10NRadEngine8CncaGame21StaticRaycastOccludedERKNS_8C3VectorES3_", wf::kPins.gameOccluded);
  // The three allowed return addresses: the word before each is a `bl` to StaticRaycast's PLT stub (ELF 0xed1740, the disassembly's 0xfd1740).
  constexpr std::int64_t kStaticRaycastStub = 0xed1740;
  QCHECK(bv::kPins.allowedCount == 3);
  for (int i = 0; i < bv::kPins.allowedCount; ++i) {
    const std::uint64_t ret = bv::kPins.allowed[i];
    std::uint32_t word = 0;
    std::memcpy(&word, mem + ret - 4, sizeof(word));
    const bool isBl = (word >> 26) == 0x25;  // BL imm26
    std::int64_t imm = static_cast<std::int64_t>(word & 0x03ffffffU);
    if ((imm & 0x02000000) != 0) imm -= 0x04000000;
    const std::int64_t target = static_cast<std::int64_t>(ret) - 4 + imm * 4;
    if (!isBl || target != kStaticRaycastStub) {
      std::fprintf(stderr, "libr15 allowed call site %#llx: word %#x is not a bl to StaticRaycast's stub (target %#llx)\n",
                   static_cast<unsigned long long>(ret), word, static_cast<unsigned long long>(target));
      QCHECK(false);
    }
  }
}

// POWER BOOST's pins (src/quest/combat/powerboost_targets.h) against the real libr15: the five hooked words (four JUMP_SLOTs and Heal's GLOB_DAT)
// and the two called functions' JUMP_SLOTs resolve at their pins, each symbol is defined at its pinned function, the cone's call site is the `bl`
// word, its return address is the next instruction, and that `bl` reaches the PLT stub that loads ResolveBody's slot (adrp x16 + ldr x17).
void CheckRealPowerboost(const LoadedElf& elf) {
  namespace pb = nevr_quest::combat::powerboost;
  const unsigned char* const mem = static_cast<const unsigned char*>(elf.mem);
  const pb::Pins& p = pb::kPins;
  const struct {
    const char* symbol;
    RelocKind kind;
    std::uint64_t slot, fn;
    const char* what;
  } rows[] = {{pb::kNodeSymbol, RelocKind::kJumpSlot, p.nodeSlot, p.nodeFn, "libr15 CR15NetDamageableHealNode::Enter JUMP_SLOT"},
              {pb::kHealSymbol, RelocKind::kJumpSlot, p.healSlot, p.healFn, "libr15 CR15NetDamageableCS::Heal JUMP_SLOT"},
              {pb::kHealSymbol, RelocKind::kGlobDat, p.healGlobDat, p.healFn, "libr15 CR15NetDamageableCS::Heal GLOB_DAT"},
              {pb::kLinkSymbol, RelocKind::kJumpSlot, p.linkSlot, p.linkFn, "libr15 CR15NetHealBubbleCS::SetTargetInsideBubble JUMP_SLOT"},
              {pb::kSendSymbol, RelocKind::kJumpSlot, p.sendSlot, p.sendFn, "libr15 CR15NetDamageableCS::DamageFromClient JUMP_SLOT"},
              {pb::kResolveSymbol, RelocKind::kJumpSlot, p.resolveSlot, p.resolveFn, "libr15 CPhTarget::ResolveBody JUMP_SLOT"},
              {pb::kPrimarySymbol, RelocKind::kJumpSlot, p.primarySlot, p.primaryFn, "libr15 CPhysicsCS::PrimaryBody JUMP_SLOT"}};
  for (const auto& row : rows) {
    const GotTarget target{pinned::kLibR15, row.symbol, row.kind, pinned::kLibR15StockBuildId, row.slot};
    // Heal and DamageFromClient are held by a JUMP_SLOT and a GLOB_DAT word each, so the symbol names a slot of each kind (CheckTarget would
    // expect the other kind to be absent): the word resolves at its pin and alone, and a pin off by one slot is refused.
    const bool bothKinds = row.symbol == pb::kHealSymbol || row.symbol == pb::kSendSymbol;
    if (!bothKinds) {
      CheckTarget(elf, target, row.what);
    } else {
      const SlotResolution at = ResolveSlot(elf.image, target, kAarch64Relocs);
      if (at.status != GotStatus::kOk) std::fprintf(stderr, "target: %s\n", row.what);
      QCHECK_STATUS(at.status, GotStatus::kOk);
      QCHECK(at.slotVaddr == row.slot && at.restoreReadOnly);
      GotTarget alone = target;
      alone.slotVaddr = std::nullopt;
      const SlotResolution only = ResolveSlot(elf.image, alone, kAarch64Relocs);
      QCHECK_STATUS(only.status, GotStatus::kOk);
      QCHECK(only.slotVaddr == at.slotVaddr);
      GotTarget shifted = target;
      shifted.slotVaddr = row.slot + 8;
      QCHECK_STATUS(ResolveSlot(elf.image, shifted, kAarch64Relocs).status, GotStatus::kSlotOffsetMismatch);
    }
    CheckDefinedAt(elf, row.symbol, row.fn);
  }
  std::uint32_t call = 0;
  std::memcpy(&call, mem + p.coneCall, sizeof(call));
  QCHECK(call == pb::kConeCallWord);
  QCHECK(p.coneRet == p.coneCall + 4);
  // the `bl`'s target: imm26 sign-extended, times 4
  const std::int64_t imm = static_cast<std::int64_t>(static_cast<std::int32_t>((call & 0x03ffffffU) << 6) >> 6) * 4;
  const std::uint64_t stub = static_cast<std::uint64_t>(static_cast<std::int64_t>(p.coneCall) + imm);
  std::uint32_t adrp = 0, ldr = 0;
  std::memcpy(&adrp, mem + stub, sizeof(adrp));
  std::memcpy(&ldr, mem + stub + 4, sizeof(ldr));
  QCHECK((adrp & 0x9f00001fU) == 0x90000010U);  // adrp x16
  QCHECK((ldr & 0xffc003ffU) == 0xf9400211U);   // ldr x17, [x16, #imm12 * 8]
  const std::uint64_t page = ((static_cast<std::uint64_t>((adrp >> 5) & 0x7ffffU) << 2) | ((adrp >> 29) & 3U)) << 12;
  const std::uint64_t slot = ((stub & ~std::uint64_t{0xfff}) + page) + ((ldr >> 10) & 0xfffU) * 8;
  if (slot != p.resolveSlot) {
    std::fprintf(stderr, "libr15 the cone's bl reaches a stub at %#llx that loads %#llx, not ResolveBody's slot\n", static_cast<unsigned long long>(stub),
                 static_cast<unsigned long long>(slot));
    QCHECK(false);
  }
}

void CheckBuildId(const LoadedElf& elf, const char* expected) {
  char actual[64] = {};
  QCHECK(ReadBuildId(elf.image, actual, sizeof(actual)));
  QCHECK(std::strcmp(actual, expected) == 0);
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 6) {
    std::fprintf(stderr,
                 "usage: got_pinned_test <libr15.so> <libpnsradmatchmaking.so> <libpnsovr.so> <lib7f2363b8976491aa.so> "
                 "<libpnsrad.so>\n");
    return 2;
  }
  LoadedElf r15, mm, ovr, script, rad;
  if (!Load(argv[1], &r15) || !Load(argv[2], &mm) || !Load(argv[3], &ovr) || !Load(argv[4], &script) || !Load(argv[5], &rad)) {
    std::fprintf(stderr, "got_pinned_test: cannot load an AArch64 ELF64 from the given paths\n");
    return 2;
  }
  CheckBuildId(r15, pinned::kLibR15StockBuildId);
  CheckBuildId(mm, pinned::kMatchmakingBuildId);
  CheckBuildId(ovr, nevr_quest_login::PrerequisiteTargets::kPnsovrBuildId);

  CheckTarget(r15, pinned::LibR15ClockGettime(), "libr15 clock_gettime JUMP_SLOT");
  CheckTarget(r15, pinned::LibR15Sigaction(), "libr15 sigaction JUMP_SLOT");
  CheckTarget(r15, pinned::LibR15Signal(), "libr15 signal JUMP_SLOT");
  // The provider libraries the crash-first hook reaches after they load (#1605): both slots of each, and each build ID.
  CheckBuildId(rad, pinned::kPnsradBuildId);
  for (const pinned::CrashLateModule& module : pinned::kCrashLateModules) {
    const LoadedElf& elf = std::strcmp(module.module, pinned::kPnsrad) == 0 ? rad : (std::strcmp(module.module, pinned::kPnsovr) == 0 ? ovr : mm);
    CheckTarget(elf, pinned::CrashLateSigaction(module), module.module);
    CheckTarget(elf, pinned::CrashLateSignal(module), module.module);
  }
  CheckTarget(r15, pinned::LibR15TString(), "libr15 CJson::TString JUMP_SLOT");
  CheckTarget(r15, pinned::LibR15CreateConnection(), "libr15 CSysHttp::CreateConnection JUMP_SLOT");
  CheckTarget(r15, pinned::LibR15ConfigRequestSend(), "libr15 SNSConfigRequestv24Send JUMP_SLOT");
  CheckTarget(r15, pinned::LibR15SetDelimitedErrorMessage(), "libr15 CR15NetGame::SetDelimitedErrorMessage JUMP_SLOT");
  CheckTarget(r15, pinned::LibR15NetGameUpdate(), "libr15 CR15NetGame::Update JUMP_SLOT");
  // The grey default irradiance texture (#2091): Initialize's slot, where the symbol is defined, that nothing reaches the function
  // but the PLT stub (no `b`/`bl` in the executable segments names it, so the slot sees every call), and the words that make
  // `this + 0x1458` the default 3D texture's destination, its texel and its format.
  CheckTarget(r15, pinned::LibR15CGEngineResourcesInitialize(), "libr15 CGEngineResources::Initialize JUMP_SLOT");
  CheckDefinedAt(r15, pinned::kCGEngineResourcesInitializeSymbol, pinned::kCGEngineResourcesInitializeVaddr);
  for (const Elf64_Phdr& ph : r15.phdrs) {
    if (ph.p_type != PT_LOAD || (ph.p_flags & PF_X) == 0) continue;
    for (std::uint64_t at = ph.p_vaddr; at + 4 <= ph.p_vaddr + ph.p_filesz; at += 4) {
      std::uint32_t word = 0;
      std::memcpy(&word, static_cast<const unsigned char*>(r15.mem) + at, sizeof(word));
      if ((word & 0x7c000000U) != 0x14000000U) continue;  // b or bl
      std::int64_t imm = static_cast<std::int64_t>(word & 0x03ffffffU);
      if ((imm & 0x02000000) != 0) imm -= 0x04000000;
      if (at + static_cast<std::uint64_t>(imm * 4) == pinned::kCGEngineResourcesInitializeVaddr) {
        std::fprintf(stderr, "libr15 CGEngineResources::Initialize: a direct branch at %#llx reaches it, past the slot\n",
                     static_cast<unsigned long long>(at));
        QCHECK(false);
      }
    }
  }
  for (const pinned::PinnedCode* block : {&pinned::kDefault3dTextureOffset, &pinned::kDefault3dTextureAddress,
                                          &pinned::kDefault3dTextureTexel, &pinned::kDefault3dTextureFormat,
                                          &pinned::kDefault3dTextureCall}) {
    if (std::memcmp(static_cast<const unsigned char*>(r15.mem) + block->vaddr, block->code, block->words * sizeof(std::uint32_t)) != 0) {
      std::fprintf(stderr, "libr15 %s: the word at %#llx differs from the pinned one\n", block->name,
                   static_cast<unsigned long long>(block->vaddr));
      QCHECK(false);
    }
  }
  CheckTarget(r15, pinned::LibR15AndroidMain(), "libr15 android_main JUMP_SLOT");
  CheckTarget(r15, pinned::LibR15EnablePageNodeEnter(), "libr15 CR15UIPage2EnablePageNode::Enter JUMP_SLOT");
  CheckTarget(r15, pinned::LibR15RequestPermissions(), "libr15 CSysInfo::RequestPermissions JUMP_SLOT");
  CheckTarget(r15, pinned::LibR15CheckPermission(), "libr15 CSysInfo::CheckPermission JUMP_SLOT");
  CheckTarget(r15, pinned::LibR15OSBuildVersion(), "libr15 CSysInfo::OSBuildVersion JUMP_SLOT");
  CheckTarget(r15, pinned::LibR15ProviderCreate(), "libr15 CNSProvider::Create JUMP_SLOT");
  CheckTarget(r15, pinned::LibR15ProviderDestroy(), "libr15 CNSProvider::Destroy JUMP_SLOT");
  CheckTarget(r15, pinned::LibR15ProviderId(), "libr15 CNSProvider::ProviderID JUMP_SLOT");
  CheckTarget(r15, pinned::LibR15UserProviderId(), "libr15 CNSProvider::UserProviderID JUMP_SLOT");
  CheckTarget(r15, pinned::LibR15ShowSystemUI(), "libr15 CVR::ShowSystemUI JUMP_SLOT");
  // The Texture Resolution control (#1012): the five hooked functions' slots, and (below) the six functions the live apply calls.
  CheckTarget(r15, pinned::LibR15JsonDecodeFromFile(), "libr15 CJson::DecodeFrom(CFileSp const&, unsigned) JUMP_SLOT");
  CheckTarget(r15, pinned::LibR15JsonDecodeFromText(), "libr15 CJson::DecodeFrom(char const*, unsigned long long) JUMP_SLOT");
  CheckTarget(r15, pinned::LibR15ValidateGfxSettings(), "libr15 NRadGame::ValidateGfxSettings JUMP_SLOT");
  CheckTarget(r15, pinned::LibR15ApplyRuntimeGfxSettings(), "libr15 NRadGame::ApplyRuntimeGfxSettings JUMP_SLOT");
  CheckTarget(r15, pinned::LibR15CheckForResize(), "libr15 CEngine::CheckForResize JUMP_SLOT");
  // The free of GPU ranges (#1759): its slot, its first words, and the words the guard's layout rests on.
  CheckTarget(r15, pinned::LibR15VkFree(), "libr15 CGRawInterfaceVK::Free(VkDeviceMemory_T*, ...) JUMP_SLOT");
  for (const pinned::PinnedCode* block :
       {&pinned::kVkFreeCountBlock, &pinned::kVkFreeAppendBlock, &pinned::kVkFreeAppendStore}) {
    if (std::memcmp(static_cast<const unsigned char*>(r15.mem) + block->vaddr, block->code, block->words * sizeof(std::uint32_t)) != 0) {
      std::fprintf(stderr, "libr15 %s: the words at %#llx differ from the pinned ones\n", block->name,
                   static_cast<unsigned long long>(block->vaddr));
      QCHECK(false);
    }
  }
  // The allocation of GPU memory (#2262): Allocate's slot, and the error word it passes to the error maker.
  CheckTarget(r15, pinned::LibR15VkAllocate(), "libr15 CGRawInterfaceVK::Allocate(VkMemoryRequirements, ...) JUMP_SLOT");
  {
    std::uint64_t code = 0;
    std::memcpy(&code, static_cast<const unsigned char*>(r15.mem) + pinned::kVkAllocErrorCodeVaddr, sizeof(code));
    if (code != pinned::kVkAllocErrorCode) {
      std::fprintf(stderr, "libr15 Allocate error symbol at %#llx is %#llx, pinned %#llx\n",
                   static_cast<unsigned long long>(pinned::kVkAllocErrorCodeVaddr), static_cast<unsigned long long>(code),
                   static_cast<unsigned long long>(pinned::kVkAllocErrorCode));
      QCHECK(false);
    }
  }
  // The two arrays Allocate appends to: the words that load their bases and append, and the block array in .bss.
  for (const pinned::PinnedCode* block :
       {&pinned::kVkAllocTableAdrp, &pinned::kVkAllocTableAdd, &pinned::kVkAllocFreeAppend, &pinned::kVkAllocBlockAppend}) {
    if (std::memcmp(static_cast<const unsigned char*>(r15.mem) + block->vaddr, block->code, block->words * sizeof(std::uint32_t)) != 0) {
      std::fprintf(stderr, "libr15 %s: the words at %#llx differ from the pinned ones\n", block->name,
                   static_cast<unsigned long long>(block->vaddr));
      QCHECK(false);
    }
  }
  QCHECK(NobitsHolds(r15, pinned::vk_block_layout::kTableVaddr,
                     pinned::vk_block_layout::kCountVaddr + sizeof(std::uint32_t) - pinned::vk_block_layout::kTableVaddr));
  // The array and its count lie in .bss, and the count follows the last of 512 entries.
  QCHECK(NobitsHolds(r15, pinned::vk_hole_layout::kTableVaddr,
                     pinned::vk_hole_layout::kCountVaddr + sizeof(std::uint32_t) - pinned::vk_hole_layout::kTableVaddr));
  for (const pinned::PinnedFunction* f :
       {&pinned::kRefreshRTSize, &pinned::kEngineResize, &pinned::kVrInitialized, &pinned::kVrGraphicsInitialized,
        &pinned::kVrDisplayLost, &pinned::kLocalAppDataDirectory, &pinned::kVkAllocate, &pinned::kErrMsgCreateAndAddError,
        &pinned::kVkFree}) {
    if (DynamicSymbolValue(r15, f->name) != f->vaddr) {
      std::fprintf(stderr, "libr15 %s: .dynsym value is not %#llx\n", f->name, static_cast<unsigned long long>(f->vaddr));
      QCHECK(false);
    }
    if (std::memcmp(static_cast<const unsigned char*>(r15.mem) + f->vaddr, f->code, f->words * sizeof(std::uint32_t)) != 0) {
      std::fprintf(stderr, "libr15 %s: first instructions differ from the pinned ones\n", f->name);
      QCHECK(false);
    }
  }
  CheckTarget(r15, pinned::LibR15CanvasSetText(), "libr15 CCanvasUICS::SetText(char const*) JUMP_SLOT");
  CheckTarget(r15, pinned::LibR15MountObb(), "libr15 AStorageManager_mountObb JUMP_SLOT");
  CheckTarget(r15, pinned::LibR15GetMountedObbPath(), "libr15 AStorageManager_getMountedObbPath JUMP_SLOT");
  CheckTarget(r15, pinned::LibR15GetDataRootDir(), "libr15 CSysInfo::GetDataRootDir JUMP_SLOT");
  CheckTarget(r15, pinned::LibR15FindMethod(), "libr15 CSysModule::FindMethod JUMP_SLOT");
  CheckTarget(r15, pinned::LibR15GetDeviceExtensionsVulkan(), "libr15 vrapi_GetDeviceExtensionsVulkan JUMP_SLOT");
  CheckTarget(r15, pinned::LibR15GetSystemPropertyInt(), "libr15 vrapi_GetSystemPropertyInt JUMP_SLOT");
  CheckTarget(r15, pinned::LibR15SetDisplayRefreshRate(), "libr15 vrapi_SetDisplayRefreshRate JUMP_SLOT");
  CheckTarget(r15, pinned::LibR15SetClockLevels(), "libr15 vrapi_SetClockLevels JUMP_SLOT");
  CheckTarget(r15, pinned::LibR15SetPropertyInt(), "libr15 vrapi_SetPropertyInt JUMP_SLOT");
  CheckTarget(r15, pinned::LibR15GetSystemPropertyFloat(), "libr15 vrapi_GetSystemPropertyFloat JUMP_SLOT");
  CheckTarget(r15, pinned::LibR15SubmitFrame2(), "libr15 vrapi_SubmitFrame2 JUMP_SLOT");
  CheckTarget(r15, pinned::LibR15GetCurrentInputState(), "libr15 vrapi_GetCurrentInputState JUMP_SLOT");
  CheckTarget(r15, pinned::LibR15GetInputDeviceCapabilities(), "libr15 vrapi_GetInputDeviceCapabilities JUMP_SLOT");
  CheckTarget(r15, pinned::LibR15EnumerateInputDevices(), "libr15 vrapi_EnumerateInputDevices JUMP_SLOT");
  CheckTarget(r15, pinned::LibR15GetInputTrackingState(), "libr15 vrapi_GetInputTrackingState JUMP_SLOT");
  CheckTarget(r15, pinned::LibR15CR15GameC1(), "libr15 CR15Game::CR15Game (C1) JUMP_SLOT");
  CheckTarget(r15, pinned::LibR15CR15GameC2(), "libr15 CR15Game::CR15Game (C2) JUMP_SLOT");
  // The balance-config lookup the ConfigAlias hook replaces (docs/adr/0048 decision 5): its JUMP_SLOT in the stock libr15.
  CheckTarget(r15,
              GotTarget{pinned::kLibR15, pinned::kBalanceLookupSymbol, RelocKind::kJumpSlot, pinned::kLibR15StockBuildId,
                        pinned::kBalanceLookupSlot},
              "libr15 CR15NetBalanceSettingsCS::Json JUMP_SLOT");
  // The equipment re-fire (#2121, combat/equip_refire.h): each of the three setters is held by both a JUMP_SLOT and a GLOB_DAT word, so
  // the symbol alone names a slot of each kind (CheckTarget would expect the other kind to be absent). Each word resolves at its pin
  // and alone, a pin off by one slot is refused, the setter is the symbol the .dynsym defines at its address, and the code the wrappers'
  // reads and the two lookups rest on (and the three change handlers' entries) is the pinned words.
  for (std::size_t slot = 0; slot < 3; ++slot) {
    for (const RelocKind kind : {RelocKind::kJumpSlot, RelocKind::kGlobDat}) {
      const GotTarget target = pinned::LibR15EquipmentSetter(slot, kind);
      const SlotResolution at = ResolveSlot(r15.image, target, kAarch64Relocs);
      if (at.status != GotStatus::kOk) std::fprintf(stderr, "target: libr15 equipment setter %zu %s\n", slot, RelocKindName(kind));
      QCHECK_STATUS(at.status, GotStatus::kOk);
      QCHECK(at.slotVaddr == *target.slotVaddr);
      GotTarget alone = target;
      alone.slotVaddr = std::nullopt;
      const SlotResolution only = ResolveSlot(r15.image, alone, kAarch64Relocs);
      QCHECK_STATUS(only.status, GotStatus::kOk);
      QCHECK(only.slotVaddr == at.slotVaddr);
      GotTarget shifted = target;
      shifted.slotVaddr = *target.slotVaddr + 8;
      QCHECK_STATUS(ResolveSlot(r15.image, shifted, kAarch64Relocs).status, GotStatus::kSlotOffsetMismatch);
    }
    CheckDefinedAt(r15, pinned::kEquipmentSetters[slot].symbol, pinned::kEquipmentSetters[slot].vaddr);
  }
  for (std::size_t i = 0; i < pinned::kEquipmentRefireCodeCount; ++i) {
    const pinned::PinnedCode& block = pinned::kEquipmentRefireCode[i];
    if (std::memcmp(static_cast<const unsigned char*>(r15.mem) + block.vaddr, block.code, block.words * sizeof(std::uint32_t)) != 0) {
      std::fprintf(stderr, "libr15 %s: the words at %#llx differ from the pinned ones\n", block.name,
                   static_cast<unsigned long long>(block.vaddr));
      QCHECK(false);
    }
  }
  // The new-unlocks clear (#2410, combat/new_unlocks_clear.h): CR15NetGame::RemoveAllNewlyUnlockedItems is held by both a JUMP_SLOT and a GLOB_DAT
  // word, so the symbol alone names a slot of each kind. Each word resolves at its pin and alone, a pin off by one slot is refused, the clear and
  // CJson::Empty are the symbols the .dynsym defines at their addresses, and the code the wrapper and the call rest on is the pinned words.
  for (const RelocKind kind : {RelocKind::kJumpSlot, RelocKind::kGlobDat}) {
    const GotTarget target = pinned::LibR15NewUnlocksClear(kind);
    const SlotResolution at = ResolveSlot(r15.image, target, kAarch64Relocs);
    if (at.status != GotStatus::kOk) std::fprintf(stderr, "target: libr15 new-unlocks clear %s\n", RelocKindName(kind));
    QCHECK_STATUS(at.status, GotStatus::kOk);
    QCHECK(at.slotVaddr == *target.slotVaddr);
    GotTarget alone = target;
    alone.slotVaddr = std::nullopt;
    const SlotResolution only = ResolveSlot(r15.image, alone, kAarch64Relocs);
    QCHECK_STATUS(only.status, GotStatus::kOk);
    QCHECK(only.slotVaddr == at.slotVaddr);
    GotTarget shifted = target;
    shifted.slotVaddr = *target.slotVaddr + 8;
    QCHECK_STATUS(ResolveSlot(r15.image, shifted, kAarch64Relocs).status, GotStatus::kSlotOffsetMismatch);
  }
  CheckDefinedAt(r15, pinned::kNewUnlocksClear.symbol, pinned::kNewUnlocksClear.vaddr);
  CheckDefinedAt(r15, "_ZNK10NRadEngine5CJson5EmptyEv", pinned::kJsonEmptyVaddr);
  for (std::size_t i = 0; i < pinned::kNewUnlocksClearCodeCount; ++i) {
    const pinned::PinnedCode& block = pinned::kNewUnlocksClearCode[i];
    if (std::memcmp(static_cast<const unsigned char*>(r15.mem) + block.vaddr, block.code, block.words * sizeof(std::uint32_t)) != 0) {
      std::fprintf(stderr, "libr15 %s: the words at %#llx differ from the pinned ones\n", block.name,
                   static_cast<unsigned long long>(block.vaddr));
      QCHECK(false);
    }
  }
  // The combat tick (#2172, combat_tick_targets.h): the JUMP_SLOT of CncaGame::ExclusiveUpdateGame at its pinned address, the symbol defined at the
  // stock address the slot holds, and CR15Game's first word's value (the vtable's first virtual).
  CheckTarget(r15, nevr_quest::combat::tick::targets::Target(), "libr15 CncaGame::ExclusiveUpdateGame JUMP_SLOT");
  CheckDefinedAt(r15, nevr_quest::combat::tick::targets::kSymbol, nevr_quest::combat::tick::targets::kStockVaddr);
  CheckDefinedAt(r15, nevr_quest::combat::level::targets::kCR15GameVtableSymbol, nevr_quest::combat::level::targets::kCR15GameVtableVaddr);
  if (nevr_quest::combat::level::targets::kCR15GameVtableVaddr + 0x10 != nevr_quest::combat::tick::targets::kGameVptrVaddr) {
    std::fprintf(stderr, "libr15 CR15Game: the vtable's first virtual is not the pinned object vptr\n");
    QCHECK(false);
  }
  // The combat level answer (#2172, combat_level_targets.h): the functions that read or store the offsets the module uses, and the words that do.
  CheckDefinedAt(r15, nevr_quest::combat::level::targets::kLoadedGameSpaceSymbol, nevr_quest::combat::level::targets::kLoadedGameSpaceVaddr);
  CheckDefinedAt(r15, nevr_quest::combat::level::targets::kInitializeSymbol, nevr_quest::combat::level::targets::kInitializeVaddr);
  CheckDefinedAt(r15, nevr_quest::combat::level::targets::kLoadLevelSymbol, nevr_quest::combat::level::targets::kLoadLevelVaddr);
  for (const auto& pin : nevr_quest::combat::level::targets::kOffsetWords) {
    std::uint32_t word = 0;
    std::memcpy(&word, static_cast<const unsigned char*>(r15.mem) + pin.vaddr, sizeof(word));
    if (word != pin.word) {
      std::fprintf(stderr, "libr15 %s: the word at %#llx is %#x, not the pinned %#x\n", pin.what, static_cast<unsigned long long>(pin.vaddr), word,
                   pin.word);
      QCHECK(false);
    }
  }
  // The send guard (#2179, combat/send_guard.h): the one JUMP_SLOT of CSendEventNode::Enter resolves at its pin and alone, the symbol is
  // defined at the address the module compares the slot with, and the ten code pins (the reads it repeats, the faulting load and the
  // GameSpaceMT stub) are the words in the file. The second word the old plugin swapped, ELF 0x356a6b0, is Enter's unwind record: its eight
  // bytes are an FDE's pc_begin and range, it is not a slot of this symbol, and the module has no target for it.
  CheckTarget(r15, nevr_quest::combat::send_guard::EnterTarget(), "libr15 CSendEventNode::Enter JUMP_SLOT");
  CheckDefinedAt(r15, nevr_quest::combat::send_guard::kEnterSymbol, nevr_quest::combat::send_guard::kEnterVaddr);
  for (std::size_t i = 0; i < nevr_quest::combat::send_guard::kCodeCount; ++i) {
    const pinned::PinnedCode& block = nevr_quest::combat::send_guard::kCode[i];
    if (std::memcmp(static_cast<const unsigned char*>(r15.mem) + block.vaddr, block.code, block.words * sizeof(std::uint32_t)) != 0) {
      std::fprintf(stderr, "libr15 %s: the words at %#llx differ from the pinned ones\n", block.name,
                   static_cast<unsigned long long>(block.vaddr));
      QCHECK(false);
    }
  }
  {
    constexpr std::uint64_t kUnwindRecord = 0x356a6b0ULL;
    const unsigned char* const record = static_cast<const unsigned char*>(r15.mem) + kUnwindRecord;
    std::int32_t pcBegin = 0;
    std::uint32_t range = 0;
    std::memcpy(&pcBegin, record, sizeof(pcBegin));
    std::memcpy(&range, record + 4, sizeof(range));
    QCHECK(kUnwindRecord + static_cast<std::int64_t>(pcBegin) == nevr_quest::combat::send_guard::kEnterVaddr);
    QCHECK(range == 476);  // Enter's size
    GotTarget notASlot = nevr_quest::combat::send_guard::EnterTarget();
    notASlot.slotVaddr = kUnwindRecord;
    QCHECK_STATUS(ResolveSlot(r15.image, notASlot, kAarch64Relocs).status, GotStatus::kSlotOffsetMismatch);
  }
  CheckRealAbs64Words(r15);
  CheckRealNotypeSlotIsRefused(r15);
  CheckRealHeapsAndMemsys(r15);
  CheckRealLevelNameAndBoosterPool(r15);
  CheckRealWristHudAndShieldColour(r15);
  CheckRealCrashGuards(r15);
  CheckRealTableSteps(r15);
  CheckRealHeadsetGates(r15);
  CheckRealGunsAndBots(r15);
  CheckRealEc(r15, ovr, rad);
  CheckRealPowerboost(r15);
  CheckRealDrones(r15);
  CheckRealMusic(r15);
  CheckRealStuckScanner(r15);
  CheckRealImpactSoundAndDecals(r15);
  CheckRealBvhAndWallfire(r15);
  CheckTarget(r15, pinned::LibR15FillResourceFileRequest(), "libr15 CResourceManager::FillResourceFileRequest JUMP_SLOT");
  CheckTarget(r15, pinned::LibR15BindNodeGlobDat(), "libr15 BindNode GLOB_DAT");
  CheckTarget(r15, pinned::LibR15LookupDataBindingGlobDat(), "libr15 LookupDataBinding GLOB_DAT");
  CheckTarget(mm, pinned::MatchmakingTString(), "libpnsradmatchmaking CJson::TString JUMP_SLOT");

  // The login-failed page's title (#1137): the script library has no build ID, so the slot is pinned by module, symbol
  // and address, the symbol is defined in the library itself (string_t::string_t(char const*), disassembly 0x10df98 = link
  // address 0xdf98), and the literal the hook replaces is in the file.
  CheckTarget(script, pinned::LoginScriptStringCtor(), "lib7f2363b8976491aa string_t::string_t(char const*) JUMP_SLOT");
  if (DynamicSymbolValue(script, pinned::kStringTCtorSymbol) != 0xdf98ULL) {
    std::fprintf(stderr, "lib7f2363b8976491aa %s: .dynsym value is not 0xdf98\n", pinned::kStringTCtorSymbol);
    QCHECK(false);
  }
  const std::vector<char> scriptFile = ReadAll(argv[4]);
  QCHECK(HoldsString(scriptFile, nevr_quest::login_title::kGameTitle));

  // The matchmaking library's slot for the other CJson::TString overload is a
  // different symbol and a different slot.
  GotTarget symbolOverload{pinned::kMatchmaking, "_ZNK10NRadEngine5CJson7TStringENS_9CSymbol64EPKc",
                           RelocKind::kJumpSlot};
  const SlotResolution overload = ResolveSlot(mm.image, symbolOverload, kAarch64Relocs);
  QCHECK_STATUS(overload.status, GotStatus::kOk);
  QCHECK(overload.slotVaddr == 0x6bb458ULL);

  // The login prerequisites (login_prerequisite_targets.h): every slot resolves at its pin, and a
  // callback slot's symbol is defined at the function the install expects the slot to hold.
  for (const nevr_quest_login::PrerequisiteTargets::PinnedSlot& slot : nevr_quest_login::PrerequisiteTargets::kAll) {
    CheckTarget(ovr, nevr_quest_login::PrerequisiteTargets::TargetFor(slot), slot.symbol);
    if (slot.function != 0 && DynamicSymbolValue(ovr, slot.symbol) != slot.function) {
      std::fprintf(stderr, "libpnsovr %s: .dynsym value is not %#llx\n", slot.symbol,
                   static_cast<unsigned long long>(slot.function));
      QCHECK(false);
    }
  }
  // The login-failure texts the sign-in prompt hook recognises are the game's own strings.
  const std::vector<char> pnsovr = ReadAll(argv[3]);
  QCHECK(pnsovr.size() > 1000000);
  for (const char* text : nevr_quest::game_login_failures::kAll) {
    if (!HoldsString(pnsovr, text)) std::fprintf(stderr, "not in libpnsovr.so: %s\n", text);
    QCHECK(HoldsString(pnsovr, text));
  }
  const std::vector<char> r15File = ReadAll(argv[1]);
  QCHECK(HoldsString(r15File, nevr_quest::game_login_failures::kServiceUnavailable));

  // The non-GOT facts the login send gate pins in the real libpnsovr.so: CNSUser::DeferredLogInFailed's
  // three instructions, GotLoggedInUserCb's two instructions that form the user-name buffer address,
  // and the exact "prerequisites are missing" bytes the gate passes to the failure (also the #239
  // prompt's recognised local text).
  // The non-GOT byte facts the login send gate pins, checked against the real libpnsovr using the
  // SAME production constants login_hook.cpp acts on (login_prerequisite_targets.h).
  namespace PT = nevr_quest_login::PrerequisiteTargets;
  const unsigned char* ovr_base = static_cast<const unsigned char*>(ovr.mem);
  auto CheckCode = [&](std::uint64_t vaddr, const std::uint32_t* code, std::size_t words, const char* what) {
    std::uint32_t got[4] = {};
    std::memcpy(got, ovr_base + vaddr, words * sizeof(std::uint32_t));
    if (std::memcmp(got, code, words * sizeof(std::uint32_t)) != 0) {
      std::fprintf(stderr, "libpnsovr %s: instruction bytes at %#llx differ\n", what,
                   static_cast<unsigned long long>(vaddr));
      QCHECK(false);
    }
  };
  CheckCode(PT::kDeferredFailedVaddr, PT::kDeferredFailedCode, 3, "CNSUser::DeferredLogInFailed");
  CheckCode(PT::kOfflineIdFnVaddr, PT::kOfflineIdFnCode, 3, "CNSOVRUser::OfflineID");
  CheckCode(PT::kUserNameCodeVaddr, PT::kUserNameCode, 2, "GotLoggedInUserCb user-name address");
  // The symbol DeferredLogInFailed resolves at the pinned vaddr (what ProveDeferredFailed requires).
  if (DynamicSymbolValue(ovr, PT::kDeferredFailedSymbol) != PT::kDeferredFailedVaddr) {
    std::fprintf(stderr, "libpnsovr %s: .dynsym value is not %#llx\n", PT::kDeferredFailedSymbol,
                 static_cast<unsigned long long>(PT::kDeferredFailedVaddr));
    QCHECK(false);
  }
  const char* msg = reinterpret_cast<const char*>(ovr_base + PT::kPrerequisitesMissingTextVaddr);
  if (std::strcmp(msg, nevr_quest_login::kPrerequisitesMissingText) != 0) {
    std::fprintf(stderr, "libpnsovr prerequisites-missing text differs from the production constant\n");
    QCHECK(false);
  }

  // CResourceManager::AsyncResourceIOCallback (#966): the GLOB_DAT slot resolves at its pin, the symbol it names is defined
  // where the hook's comments say, ResourceLoadInternal loads the slot at the two pinned sites (`ldr x4, [x4, #1464]`, the
  // GOT page's 0x5b8 offset into 0x37195b8, passed on as the read-finished callback), and the memory context the hook
  // reads to find the allocator FreeResource releases through is exported at its pin.
  CheckTarget(r15, pinned::LibR15AsyncResourceIOCallback(), "libr15 CResourceManager::AsyncResourceIOCallback GLOB_DAT");
  if (DynamicSymbolValue(r15, pinned::kAsyncResourceIOCallbackSymbol) != 0x2543448ULL) {
    std::fprintf(stderr, "libr15 %s: .dynsym value is not 0x2543448\n", pinned::kAsyncResourceIOCallbackSymbol);
    QCHECK(false);
  }
  const unsigned char* const r15_base = static_cast<const unsigned char*>(r15.mem);
  for (const std::uint64_t site : {0x254391cULL, 0x25439acULL}) {
    std::uint32_t word = 0;
    std::memcpy(&word, r15_base + site, sizeof(word));
    if (word != 0xF942DC84u) {
      std::fprintf(stderr, "libr15 ResourceLoadInternal: word at %#llx is %#x, not ldr x4,[x4,#1464]\n",
                   static_cast<unsigned long long>(site), word);
      QCHECK(false);
    }
  }
  if (DynamicSymbolValue(r15, pinned::kMemoryContextSymbol) != pinned::kMemoryContextVaddr) {
    std::fprintf(stderr, "libr15 %s: .dynsym value is not %#llx\n", pinned::kMemoryContextSymbol,
                 static_cast<unsigned long long>(pinned::kMemoryContextVaddr));
    QCHECK(false);
  }
  // CR15UIPage2EnablePageNode::Enter: the symbol the slot names is defined at the address the hook's comments give.
  if (DynamicSymbolValue(r15, pinned::kEnablePageNodeEnterSymbol) != 0x1fc210cULL) {
    std::fprintf(stderr, "libr15 %s: .dynsym value is not 0x1fc210c\n", pinned::kEnablePageNodeEnterSymbol);
    QCHECK(false);
  }
  // CR15NetGame::QuitOnError, which the login prompt hook calls (not a hook target): its symbol is defined at
  // the pinned address and its first four instructions are the ones the install proves before using it.
  if (DynamicSymbolValue(r15, pinned::kQuitOnErrorSymbol) != pinned::kQuitOnErrorVaddr) {
    std::fprintf(stderr, "libr15 %s: .dynsym value is not %#llx\n", pinned::kQuitOnErrorSymbol,
                 static_cast<unsigned long long>(pinned::kQuitOnErrorVaddr));
    QCHECK(false);
  }
  if (std::memcmp(static_cast<const unsigned char*>(r15.mem) + pinned::kQuitOnErrorVaddr, pinned::kQuitOnErrorCode,
                  sizeof(pinned::kQuitOnErrorCode)) != 0) {
    std::fprintf(stderr, "libr15 CR15NetGame::QuitOnError: first instructions differ from the pinned ones\n");
    QCHECK(false);
  }

  // CR15NetGame::BeginLogIn, which the login prompt hook calls once the device code is accepted (#672; not a hook
  // target): its symbol is defined at the pinned address and its first four instructions are the ones the install
  // proves before using it. (disassembly lists libr15 at these addresses plus 0x100000: the first headset run of the
  // restart found the pin 0x100000 too high, `prologue_mismatch`.)
  if (DynamicSymbolValue(r15, pinned::kBeginLogInSymbol) != pinned::kBeginLogInVaddr) {
    std::fprintf(stderr, "libr15 %s: .dynsym value is not %#llx\n", pinned::kBeginLogInSymbol,
                 static_cast<unsigned long long>(pinned::kBeginLogInVaddr));
    QCHECK(false);
  }
  if (std::memcmp(static_cast<const unsigned char*>(r15.mem) + pinned::kBeginLogInVaddr, pinned::kBeginLogInCode,
                  sizeof(pinned::kBeginLogInCode)) != 0) {
    std::fprintf(stderr, "libr15 CR15NetGame::BeginLogIn: first instructions differ from the pinned ones\n");
    QCHECK(false);
  }

  // CncaGameSpace::SendComponentEvent, through which the hook sends the RETRY select after BeginLogIn (#672): the
  // first four instructions are the ones the install proves before calling it.
  if (std::memcmp(static_cast<const unsigned char*>(r15.mem) + pinned::kSendComponentEventVaddr,
                  pinned::kSendComponentEventCode, sizeof(pinned::kSendComponentEventCode)) != 0) {
    std::fprintf(stderr, "libr15 CncaGameSpace::SendComponentEvent: first instructions differ from the pinned ones\n");
    QCHECK(false);
  }

  // NR15Logger::MetricLog, the wizard observer's JUMP_SLOT (ADR 0017, #966): the slot resolves at its pin, the symbol is
  // defined at the pinned address, and the first four instructions are the ones the observer proves before it installs.
  CheckTarget(r15, pinned::LibR15MetricLog(), "libr15 NR15Logger::MetricLog JUMP_SLOT");
  if (DynamicSymbolValue(r15, pinned::kMetricLogSymbol) != pinned::kMetricLogVaddr) {
    std::fprintf(stderr, "libr15 %s: .dynsym value is not %#llx\n", pinned::kMetricLogSymbol,
                 static_cast<unsigned long long>(pinned::kMetricLogVaddr));
    QCHECK(false);
  }
  if (std::memcmp(static_cast<const unsigned char*>(r15.mem) + pinned::kMetricLogVaddr, pinned::kMetricLogCode,
                  sizeof(pinned::kMetricLogCode)) != 0) {
    std::fprintf(stderr, "libr15 NR15Logger::MetricLog: first instructions differ from the pinned ones\n");
    QCHECK(false);
  }

  // The main-menu join (#966 S4): the two functions it calls, at their pinned addresses, with the prologue words the disassembly reads
  // (0x1301be4 BeginMultiplayer, 0x13005fc EnableTransitionMenu; disassembly = pinned + 0x100000). The join checks the same words.
  if (std::memcmp(static_cast<const unsigned char*>(r15.mem) + pinned::kBeginMultiplayerVaddr, pinned::kBeginMultiplayerCode,
                  sizeof(pinned::kBeginMultiplayerCode)) != 0) {
    std::fprintf(stderr, "libr15 CR15Game::BeginMultiplayer: first instructions differ from the pinned ones\n");
    QCHECK(false);
  }
  if (std::memcmp(static_cast<const unsigned char*>(r15.mem) + pinned::kEnableTransitionMenuVaddr,
                  pinned::kEnableTransitionMenuCode, sizeof(pinned::kEnableTransitionMenuCode)) != 0) {
    std::fprintf(stderr, "libr15 CR15Game::EnableTransitionMenu: first instructions differ from the pinned ones\n");
    QCHECK(false);
  }

  // The UI text writer's three game calls (runtime/patch/ui_text.h, quest/invite/ui_text_quest.cpp): each at its pinned address with
  // the words the writer checks. The Itanium-mangled name of each is the .dynsym entry at that address.
  const struct {
    const char* name;
    std::uint64_t vaddr;
    const std::uint32_t* words;
    std::size_t count;
    const char* symbol;
  } textCalls[] = {
      {"CncaGame::GameSpace", pinned::kGameSpaceVaddr, pinned::kGameSpaceCode, sizeof(pinned::kGameSpaceCode) / 4,
       "_ZN10NRadEngine8CncaGame9GameSpaceEy"},
      {"CLocalComponentHandle<CCanvasUICS>::Find", pinned::kCanvasFindVaddr, pinned::kCanvasFindCode,
       sizeof(pinned::kCanvasFindCode) / 4,
       "_ZN10NRadEngine21CLocalComponentHandleINS_11CCanvasUICSEE4FindEPNS_15CncaGameSpaceMTENS_6SActorENS_9CSymbol64E"},
      {"CCanvasUICS::SetText", pinned::kCanvasSetTextVaddr, pinned::kCanvasSetTextCode, sizeof(pinned::kCanvasSetTextCode) / 4,
       pinned::kCanvasSetTextSymbol},
  };
  for (const auto& call : textCalls) {
    if (DynamicSymbolValue(r15, call.symbol) != call.vaddr) {
      std::fprintf(stderr, "libr15 %s: .dynsym value is not %#llx\n", call.name, static_cast<unsigned long long>(call.vaddr));
      QCHECK(false);
    }
    if (std::memcmp(static_cast<const unsigned char*>(r15.mem) + call.vaddr, call.words, call.count * 4) != 0) {
      std::fprintf(stderr, "libr15 %s: first instructions differ from the pinned ones\n", call.name);
      QCHECK(false);
    }
  }

  // CGTextureResource::ForceLoadAllMips, which the UI texture hook calls through the address it proves: its first
  // four instructions are the ones ui_texture_mips.cpp checks before calling it. The inline hook rows (the widget
  // update, the lobby-full handlers, the texture attach) are not pinned here: the patcher pinned test checks every row's
  // stock words against the real file (libr15_patcher_pinned_test.cpp).
  if (std::memcmp(static_cast<const unsigned char*>(r15.mem) + pinned::kForceLoadAllMipsVaddr,
                  pinned::kForceLoadAllMipsCode, sizeof(pinned::kForceLoadAllMipsCode)) != 0) {
    std::fprintf(stderr,
                 "libr15 CGTextureResource::ForceLoadAllMips: first instructions at %#llx differ from the pinned ones\n",
                 static_cast<unsigned long long>(pinned::kForceLoadAllMipsVaddr));
    QCHECK(false);
  }

  // The permission-wait hook (#640, #758): RequestPermissions is defined where the slot's comment says, and
  // CheckPermission, which the hook calls and also hooks (its JUMP_SLOT is checked above), is defined at the pinned
  // address with the first four instructions the install proves before using it.
  if (DynamicSymbolValue(r15, pinned::kRequestPermissionsSymbol) != 0xf873ecULL) {
    std::fprintf(stderr, "libr15 %s: .dynsym value is not 0xf873ec\n", pinned::kRequestPermissionsSymbol);
    QCHECK(false);
  }
  // The first word the hook classifies (ClassifyOriginalWord, #1737 C2): the symbol is defined at the pinned address, and the
  // store file's word there is the stock word, `sub sp,sp,#0x40`.
  if (DynamicSymbolValue(r15, pinned::kRequestPermissionsSymbol) != pinned::kRequestPermissionsVaddr) {
    std::fprintf(stderr, "libr15 %s: .dynsym value is not %#llx\n", pinned::kRequestPermissionsSymbol,
                 static_cast<unsigned long long>(pinned::kRequestPermissionsVaddr));
    QCHECK(false);
  }
  {
    std::uint32_t firstWord = 0;
    std::memcpy(&firstWord, static_cast<const unsigned char*>(r15.mem) + pinned::kRequestPermissionsVaddr, sizeof(firstWord));
    if (firstWord != pinned::kRequestPermissionsStockWord) {
      std::fprintf(stderr, "libr15 CSysInfo::RequestPermissions: first word is %#x, not the store file's stock word\n", firstWord);
      QCHECK(false);
    }
  }
  if (DynamicSymbolValue(r15, pinned::kCheckPermissionSymbol) != pinned::kCheckPermissionVaddr) {
    std::fprintf(stderr, "libr15 %s: .dynsym value is not %#llx\n", pinned::kCheckPermissionSymbol,
                 static_cast<unsigned long long>(pinned::kCheckPermissionVaddr));
    QCHECK(false);
  }
  if (std::memcmp(static_cast<const unsigned char*>(r15.mem) + pinned::kCheckPermissionVaddr,
                  pinned::kCheckPermissionCode, sizeof(pinned::kCheckPermissionCode)) != 0) {
    std::fprintf(stderr, "libr15 CSysInfo::CheckPermission: first instructions differ from the pinned ones\n");
    QCHECK(false);
  }

  // The OS build floor (#945): OSBuildVersion and the floor are defined where pinned_targets.h says, the floor has the
  // value the hook's comments give, the PLT stub loads the hooked slot, and the stub has exactly one caller in the whole
  // executable segment, the `bl` in CR15NetGame::Initialize. A second caller would also be answered "no number".
  if (DynamicSymbolValue(r15, pinned::kOSBuildVersionSymbol) != pinned::kOSBuildVersionVaddr) {
    std::fprintf(stderr, "libr15 %s: .dynsym value is not %#llx\n", pinned::kOSBuildVersionSymbol,
                 static_cast<unsigned long long>(pinned::kOSBuildVersionVaddr));
    QCHECK(false);
  }
  if (DynamicSymbolValue(r15, pinned::kMinOSBuildVersionSymbol) != pinned::kMinOSBuildVersionVaddr) {
    std::fprintf(stderr, "libr15 %s: .dynsym value is not %#llx\n", pinned::kMinOSBuildVersionSymbol,
                 static_cast<unsigned long long>(pinned::kMinOSBuildVersionVaddr));
    QCHECK(false);
  }
  {
    std::uint64_t floor = 0;
    std::memcpy(&floor, static_cast<const unsigned char*>(r15.mem) + pinned::kMinOSBuildVersionVaddr, sizeof(floor));
    if (floor != pinned::kMinOSBuildVersionValue) {
      std::fprintf(stderr, "libr15 kMinOSBuildVersion is %llu, not %llu\n", static_cast<unsigned long long>(floor),
                   static_cast<unsigned long long>(pinned::kMinOSBuildVersionValue));
      QCHECK(false);
    }
    // The stub: adrp x16, <page of the slot>; ldr x17, [x16, #<slot offset>]; add x16, x16, #<slot offset>; br x17.
    std::uint32_t stub[4] = {};
    std::memcpy(stub, static_cast<const unsigned char*>(r15.mem) + pinned::kOSBuildVersionStub, sizeof(stub));
    const std::uint64_t slot = pinned::LibR15OSBuildVersion().slotVaddr.value_or(0);
    const std::uint64_t page = slot & ~0xFFFULL;
    const std::uint64_t immlo = (stub[0] >> 29) & 0x3U;
    const std::uint64_t immhi = (stub[0] >> 5) & 0x7FFFFU;
    const std::uint64_t adrpPage = (pinned::kOSBuildVersionStub & ~0xFFFULL) + (((immhi << 2) | immlo) << 12);
    const std::uint64_t ldrOffset = ((stub[1] >> 10) & 0xFFFU) * 8;
    if ((stub[0] & 0x9F00001FU) != 0x90000010U || adrpPage != page || (stub[1] & 0xFFC003FFU) != 0xF9400211U ||
        ldrOffset != (slot & 0xFFFU) || stub[3] != 0xD61F0220U) {
      std::fprintf(stderr, "libr15 OSBuildVersion PLT stub at %#llx does not load the slot %#llx\n",
                   static_cast<unsigned long long>(pinned::kOSBuildVersionStub), static_cast<unsigned long long>(slot));
      QCHECK(false);
    }
    std::vector<std::uint64_t> callers;
    for (const Elf64_Phdr& ph : r15.phdrs) {
      if (ph.p_type != PT_LOAD || (ph.p_flags & PF_X) == 0) continue;
      for (std::uint64_t at = ph.p_vaddr; at + 4 <= ph.p_vaddr + ph.p_filesz; at += 4) {
        std::uint32_t word = 0;
        std::memcpy(&word, static_cast<const unsigned char*>(r15.mem) + at, sizeof(word));
        if ((word & 0x7c000000U) != 0x14000000U) continue;  // b or bl
        std::int64_t imm = static_cast<std::int64_t>(word & 0x03ffffffU);
        if ((imm & 0x02000000) != 0) imm -= 0x04000000;
        if (at + static_cast<std::uint64_t>(imm * 4) == pinned::kOSBuildVersionStub) callers.push_back(at);
      }
    }
    if (callers.size() != 1 || callers[0] != pinned::kOSBuildVersionCallSite) {
      std::fprintf(stderr, "libr15 OSBuildVersion stub has %zu b/bl callers, not the one at %#llx\n", callers.size(),
                   static_cast<unsigned long long>(pinned::kOSBuildVersionCallSite));
      for (const std::uint64_t at : callers) std::fprintf(stderr, "  caller %#llx\n", static_cast<unsigned long long>(at));
      QCHECK(false);
    }
  }

  // The platform provider (#1220): each provider function and the two functions the hooks call are defined where
  // pinned_targets.h says; each stub loads its hooked slot; Create's and Destroy's stubs have exactly the call sites
  // pinned_targets.h names (CR15Game::Initialize, ShutdownEngine), and ProviderID's and UserProviderID's the counts it gives.
  CheckDefinedAt(r15, pinned::kProviderCreateSymbol, pinned::kProviderCreateVaddr);
  CheckDefinedAt(r15, pinned::kProviderDestroySymbol, pinned::kProviderDestroyVaddr);
  CheckDefinedAt(r15, pinned::kProviderIdSymbol, pinned::kProviderIdVaddr);
  CheckDefinedAt(r15, pinned::kUserProviderIdSymbol, pinned::kUserProviderIdVaddr);
  CheckDefinedAt(r15, pinned::kSysModuleUnloadSymbol, pinned::kSysModuleUnloadVaddr);
  CheckDefinedAt(r15, pinned::kCJsonTStringSymbol, pinned::kCJsonTStringVaddr);
  {
    struct Expected {
      const char* what;
      std::uint64_t stub;
      std::uint64_t slot;
      std::vector<std::uint64_t> sites;  // empty: only the count is pinned
      std::size_t count;
    };
    const Expected expected[] = {
        {"libr15 CNSProvider::Create", pinned::kProviderCreateStub, *pinned::LibR15ProviderCreate().slotVaddr,
         std::vector<std::uint64_t>(std::begin(pinned::kProviderCreateCallSites), std::end(pinned::kProviderCreateCallSites)),
         std::size(pinned::kProviderCreateCallSites)},
        {"libr15 CNSProvider::Destroy", pinned::kProviderDestroyStub, *pinned::LibR15ProviderDestroy().slotVaddr,
         std::vector<std::uint64_t>(std::begin(pinned::kProviderDestroyCallSites),
                                    std::end(pinned::kProviderDestroyCallSites)),
         std::size(pinned::kProviderDestroyCallSites)},
        {"libr15 CGEngineResources::Initialize", pinned::kCGEngineResourcesInitializeStub,
         *pinned::LibR15CGEngineResourcesInitialize().slotVaddr,
         std::vector<std::uint64_t>(std::begin(pinned::kCGEngineResourcesInitializeCallSites),
                                    std::end(pinned::kCGEngineResourcesInitializeCallSites)),
         std::size(pinned::kCGEngineResourcesInitializeCallSites)},
        {"libr15 CNSProvider::ProviderID", pinned::kProviderIdStub, *pinned::LibR15ProviderId().slotVaddr, {},
         pinned::kProviderIdCallers},
        {"libr15 CNSProvider::UserProviderID", pinned::kUserProviderIdStub, *pinned::LibR15UserProviderId().slotVaddr, {},
         pinned::kUserProviderIdCallers},
    };
    for (const Expected& e : expected) {
      const std::vector<std::uint64_t> callers = StubCallers(r15, e.stub, e.slot, e.what);
      if (callers.size() != e.count || (!e.sites.empty() && callers != e.sites)) {
        std::fprintf(stderr, "%s: stub has %zu b/bl callers, not the %zu pinned\n", e.what, callers.size(), e.count);
        for (const std::uint64_t at : callers) std::fprintf(stderr, "  caller %#llx\n", static_cast<unsigned long long>(at));
        QCHECK(false);
      }
    }
  }

  // The main-menu QUIT (#1276): CVR::ShowSystemUI is defined where pinned_targets.h says, its PLT stub loads the hooked
  // slot, and the stub has exactly one caller in the whole executable segment, state 0 of
  // CR15VRMenuWidgetCS::UpdateExclusive. A second caller would also finish the activity.
  if (DynamicSymbolValue(r15, pinned::kShowSystemUISymbol) != pinned::kShowSystemUIVaddr) {
    std::fprintf(stderr, "libr15 %s: .dynsym value is not %#llx\n", pinned::kShowSystemUISymbol,
                 static_cast<unsigned long long>(pinned::kShowSystemUIVaddr));
    QCHECK(false);
  }
  {
    std::uint32_t stub[4] = {};
    std::memcpy(stub, static_cast<const unsigned char*>(r15.mem) + pinned::kShowSystemUIStub, sizeof(stub));
    const std::uint64_t slot = pinned::LibR15ShowSystemUI().slotVaddr.value_or(0);
    const std::uint64_t page = slot & ~0xFFFULL;
    const std::uint64_t immlo = (stub[0] >> 29) & 0x3U;
    const std::uint64_t immhi = (stub[0] >> 5) & 0x7FFFFU;
    const std::uint64_t adrpPage = (pinned::kShowSystemUIStub & ~0xFFFULL) + (((immhi << 2) | immlo) << 12);
    const std::uint64_t ldrOffset = ((stub[1] >> 10) & 0xFFFU) * 8;
    if ((stub[0] & 0x9F00001FU) != 0x90000010U || adrpPage != page || (stub[1] & 0xFFC003FFU) != 0xF9400211U ||
        ldrOffset != (slot & 0xFFFU) || stub[3] != 0xD61F0220U) {
      std::fprintf(stderr, "libr15 ShowSystemUI PLT stub at %#llx does not load the slot %#llx\n",
                   static_cast<unsigned long long>(pinned::kShowSystemUIStub), static_cast<unsigned long long>(slot));
      QCHECK(false);
    }
    std::vector<std::uint64_t> callers;
    for (const Elf64_Phdr& ph : r15.phdrs) {
      if (ph.p_type != PT_LOAD || (ph.p_flags & PF_X) == 0) continue;
      for (std::uint64_t at = ph.p_vaddr; at + 4 <= ph.p_vaddr + ph.p_filesz; at += 4) {
        std::uint32_t word = 0;
        std::memcpy(&word, static_cast<const unsigned char*>(r15.mem) + at, sizeof(word));
        if ((word & 0x7c000000U) != 0x14000000U) continue;  // b or bl
        std::int64_t imm = static_cast<std::int64_t>(word & 0x03ffffffU);
        if ((imm & 0x02000000) != 0) imm -= 0x04000000;
        if (at + static_cast<std::uint64_t>(imm * 4) == pinned::kShowSystemUIStub) callers.push_back(at);
      }
    }
    if (callers.size() != 1 || callers[0] != pinned::kShowSystemUICallSite) {
      std::fprintf(stderr, "libr15 ShowSystemUI stub has %zu b/bl callers, not the one at %#llx\n", callers.size(),
                   static_cast<unsigned long long>(pinned::kShowSystemUICallSite));
      for (const std::uint64_t at : callers) std::fprintf(stderr, "  caller %#llx\n", static_cast<unsigned long long>(at));
      QCHECK(false);
    }
  }

  // The combat name tags default (#2090): both CR15Game constructor symbols are defined at the one address pinned_targets.h says, each
  // PLT stub loads its hooked slot and has exactly the callers it lists in the executable segments, the two literals hold the
  // stock settings, and the constructor's own code stores them at the offsets combat/match_tags.h writes (x27 = this + 0x7b08,
  // so this+0x8c04 and this+0x8ce4: the flags words at +0x8c08 and +0x8ce4).
  for (const char* symbol : {pinned::kCR15GameC1Symbol, pinned::kCR15GameC2Symbol}) {
    if (DynamicSymbolValue(r15, symbol) != pinned::kCR15GameVaddr) {
      std::fprintf(stderr, "libr15 %s: .dynsym value is not %#llx\n", symbol, static_cast<unsigned long long>(pinned::kCR15GameVaddr));
      QCHECK(false);
    }
  }
  {
    struct Constructor {
      const char* name;
      std::uint64_t stub;
      std::uint64_t slot;
      std::vector<std::uint64_t> callSites;
    };
    const Constructor constructors[] = {
        {"C1", pinned::kCR15GameC1Stub, pinned::LibR15CR15GameC1().slotVaddr.value_or(0), {pinned::kCR15GameC1CallSite}},
        {"C2", pinned::kCR15GameC2Stub, pinned::LibR15CR15GameC2().slotVaddr.value_or(0),
         std::vector<std::uint64_t>(std::begin(pinned::kCR15GameC2CallSites), std::end(pinned::kCR15GameC2CallSites))},
    };
    for (const Constructor& c : constructors) {
      std::uint32_t stub[4] = {};
      std::memcpy(stub, static_cast<const unsigned char*>(r15.mem) + c.stub, sizeof(stub));
      const std::uint64_t immlo = (stub[0] >> 29) & 0x3U;
      const std::uint64_t immhi = (stub[0] >> 5) & 0x7FFFFU;
      const std::uint64_t adrpPage = (c.stub & ~0xFFFULL) + (((immhi << 2) | immlo) << 12);
      const std::uint64_t ldrOffset = ((stub[1] >> 10) & 0xFFFU) * 8;
      if ((stub[0] & 0x9F00001FU) != 0x90000010U || adrpPage != (c.slot & ~0xFFFULL) || (stub[1] & 0xFFC003FFU) != 0xF9400211U ||
          ldrOffset != (c.slot & 0xFFFU) || stub[3] != 0xD61F0220U) {
        std::fprintf(stderr, "libr15 CR15Game %s PLT stub at %#llx does not load the slot %#llx\n", c.name,
                     static_cast<unsigned long long>(c.stub), static_cast<unsigned long long>(c.slot));
        QCHECK(false);
      }
      std::vector<std::uint64_t> callers;
      for (const Elf64_Phdr& ph : r15.phdrs) {
        if (ph.p_type != PT_LOAD || (ph.p_flags & PF_X) == 0) continue;
        for (std::uint64_t at = ph.p_vaddr; at + 4 <= ph.p_vaddr + ph.p_filesz; at += 4) {
          std::uint32_t word = 0;
          std::memcpy(&word, static_cast<const unsigned char*>(r15.mem) + at, sizeof(word));
          if ((word & 0x7c000000U) != 0x14000000U) continue;  // b or bl
          std::int64_t imm = static_cast<std::int64_t>(word & 0x03ffffffU);
          if ((imm & 0x02000000) != 0) imm -= 0x04000000;
          if (at + static_cast<std::uint64_t>(imm * 4) == c.stub) callers.push_back(at);
        }
      }
      if (callers != c.callSites) {
        std::fprintf(stderr, "libr15 CR15Game %s stub has %zu b/bl callers, not the %zu pinned\n", c.name, callers.size(),
                     c.callSites.size());
        for (const std::uint64_t at : callers) std::fprintf(stderr, "  caller %#llx\n", static_cast<unsigned long long>(at));
        QCHECK(false);
      }
    }
    std::uint32_t current[4] = {};
    std::uint32_t pending[4] = {};
    std::memcpy(current, static_cast<const unsigned char*>(r15.mem) + pinned::kCR15GameCurrentLiteral, sizeof(current));
    std::memcpy(pending, static_cast<const unsigned char*>(r15.mem) + pinned::kCR15GamePendingLiteral, sizeof(pending));
    if (std::memcmp(current, pinned::kCR15GameCurrentLiteralWords, sizeof(current)) != 0 ||
        std::memcmp(pending, pinned::kCR15GamePendingLiteralWords, sizeof(pending)) != 0) {
      std::fprintf(stderr, "libr15 CR15Game settings literals at %#llx and %#llx are not the stock {0, 0x1003, 1, 0} and {0x1003, 1, 0, 0xa}\n",
                   static_cast<unsigned long long>(pinned::kCR15GameCurrentLiteral),
                   static_cast<unsigned long long>(pinned::kCR15GamePendingLiteral));
      QCHECK(false);
    }
    for (const pinned::CR15GameWord& w : pinned::kCR15GameSettingsCode) {
      std::uint32_t word = 0;
      std::memcpy(&word, static_cast<const unsigned char*>(r15.mem) + w.vaddr, sizeof(word));
      if (word != w.word) {
        std::fprintf(stderr, "libr15 CR15Game constructor word at %#llx is %#x, not the pinned %#x\n",
                     static_cast<unsigned long long>(w.vaddr), word, w.word);
        QCHECK(false);
      }
    }
  }

  // The Quest menu version (#747): CCanvasUICS::SetText(char const*) is defined where pinned_targets.h says, the PLT stub loads
  // the hooked slot, every call in the executable segments reaches the function through that stub (kCanvasSetTextStubCallers
  // `b`/`bl` to the stub, none to the function itself), and the slot lies in a writable segment that is not executable: the
  // install writes a data page and never a code page (docs/adr/0021).
  if (DynamicSymbolValue(r15, pinned::kCanvasSetTextSymbol) != pinned::kCanvasSetTextVaddr) {
    std::fprintf(stderr, "libr15 %s: .dynsym value is not %#llx\n", pinned::kCanvasSetTextSymbol,
                 static_cast<unsigned long long>(pinned::kCanvasSetTextVaddr));
    QCHECK(false);
  }
  {
    std::uint32_t stub[4] = {};
    std::memcpy(stub, static_cast<const unsigned char*>(r15.mem) + pinned::kCanvasSetTextStub, sizeof(stub));
    const std::uint64_t slot = pinned::LibR15CanvasSetText().slotVaddr.value_or(0);
    const std::uint64_t page = slot & ~0xFFFULL;
    const std::uint64_t immlo = (stub[0] >> 29) & 0x3U;
    const std::uint64_t immhi = (stub[0] >> 5) & 0x7FFFFU;
    const std::uint64_t adrpPage = (pinned::kCanvasSetTextStub & ~0xFFFULL) + (((immhi << 2) | immlo) << 12);
    const std::uint64_t ldrOffset = ((stub[1] >> 10) & 0xFFFU) * 8;
    if ((stub[0] & 0x9F00001FU) != 0x90000010U || adrpPage != page || (stub[1] & 0xFFC003FFU) != 0xF9400211U ||
        ldrOffset != (slot & 0xFFFU) || stub[3] != 0xD61F0220U) {
      std::fprintf(stderr, "libr15 CCanvasUICS::SetText PLT stub at %#llx does not load the slot %#llx\n",
                   static_cast<unsigned long long>(pinned::kCanvasSetTextStub), static_cast<unsigned long long>(slot));
      QCHECK(false);
    }
    std::size_t viaStub = 0;
    std::size_t direct = 0;
    for (const Elf64_Phdr& ph : r15.phdrs) {
      if (ph.p_type != PT_LOAD || (ph.p_flags & PF_X) == 0) continue;
      for (std::uint64_t at = ph.p_vaddr; at + 4 <= ph.p_vaddr + ph.p_filesz; at += 4) {
        std::uint32_t word = 0;
        std::memcpy(&word, static_cast<const unsigned char*>(r15.mem) + at, sizeof(word));
        if ((word & 0x7c000000U) != 0x14000000U) continue;  // b or bl
        std::int64_t imm = static_cast<std::int64_t>(word & 0x03ffffffU);
        if ((imm & 0x02000000) != 0) imm -= 0x04000000;
        const std::uint64_t target = at + static_cast<std::uint64_t>(imm * 4);
        if (target == pinned::kCanvasSetTextStub) ++viaStub;
        if (target == pinned::kCanvasSetTextVaddr) ++direct;
      }
    }
    if (viaStub != pinned::kCanvasSetTextStubCallers || direct != 0) {
      std::fprintf(stderr, "libr15 CCanvasUICS::SetText: %zu b/bl to the stub (want %zu), %zu to the function (want 0)\n",
                   viaStub, static_cast<std::size_t>(pinned::kCanvasSetTextStubCallers), direct);
      QCHECK(false);
    }
    bool slotInDataSegment = false;
    for (const Elf64_Phdr& ph : r15.phdrs) {
      if (ph.p_type != PT_LOAD || slot < ph.p_vaddr || slot + 8 > ph.p_vaddr + ph.p_memsz) continue;
      slotInDataSegment = (ph.p_flags & PF_W) != 0 && (ph.p_flags & PF_X) == 0;
    }
    if (!slotInDataSegment) {
      std::fprintf(stderr, "libr15 CCanvasUICS::SetText slot %#llx is not in a writable, non-executable segment\n",
                   static_cast<unsigned long long>(slot));
      QCHECK(false);
    }
  }

  // CResourceManager::FillResourceFileRequest (#871): the symbol the slot names is defined at the address the hook's comments
  // give, and each of the six call sites the hook names is a `bl` to the PLT stub that loads the slot (the stub address
  // is what the call-site table is relative to).
  if (DynamicSymbolValue(r15, pinned::kFillResourceFileRequestSymbol) != 0x25439f0ULL) {
    std::fprintf(stderr, "libr15 %s: .dynsym value is not 0x25439f0\n", pinned::kFillResourceFileRequestSymbol);
    QCHECK(false);
  }
  for (const pinned::FillCallSite& site : pinned::kFillCallSites) {
    std::uint32_t word = 0;
    std::memcpy(&word, static_cast<const unsigned char*>(r15.mem) + site.bl, sizeof(word));
    std::int64_t imm = static_cast<std::int64_t>(word & 0x03ffffffU);
    if ((imm & 0x02000000) != 0) imm -= 0x04000000;  // 26-bit signed word offset
    const std::uint64_t target = site.bl + static_cast<std::uint64_t>(imm * 4);
    if ((word & 0xfc000000U) != 0x94000000U || target != pinned::kFillResourceFileRequestStub) {
      std::fprintf(stderr, "libr15 FillResourceFileRequest call site %s at %#llx is not a bl to the stub (word %#x)\n", site.name,
                   static_cast<unsigned long long>(site.bl), word);
      QCHECK(false);
    }
  }

  if (quest_test::Failures() != 0) {
    std::fprintf(stderr, "got_pinned_test: %d check(s) failed\n", quest_test::Failures());
    return 1;
  }
  std::printf("got_pinned_test: all pinned targets resolve in the real ELFs\n");
  return 0;
}
