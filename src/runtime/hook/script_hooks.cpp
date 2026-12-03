#include "runtime/hook/script_hooks.h"

#include <winsock2.h>
#include <windows.h>

#include <map>
#include <utility>
#include <mutex>
#include <string>
#include <vector>

#include <MinHook.h>

#include "core/logging.h"
#include "runtime/hook/patching.h"
#include "runtime/hook/process_memory.h"
#include "runtime/patch/checked_patch.h"
#include "nevr/pc/nevr_common.h"

namespace nevr_script_hooks {
namespace {

struct Swapped {
  void** at;        // the slot in the script's data
  void* original;   // what the engine had put there
  const Slot* row;
};

struct Module {
  std::uint64_t script = 0;
  std::size_t refs = 0;
  std::vector<void*> targets;    // the hooks installed in this module, removed when the last reference goes
  std::vector<Swapped> swapped;  // the slots replaced in this module, put back before it is freed
  std::size_t patched = 0;       // the patches applied to this module's image (not put back: the image is freed with it)
};

std::mutex g_mu;
std::vector<Hook> g_rows;
std::vector<Slot> g_slots;
std::vector<Patch> g_patches;
std::map<void*, Module> g_modules;
std::vector<std::pair<std::uint64_t, FreeListener>> g_free_listeners;

// The production writer of a patch: PatchBytes writes only over the bytes Apply matched (`expected`), and records the range.
// A script DLL that unloads and loads again maps a fresh image at the same address, so the record of the earlier write
// is forgotten first, as PatchBytesRewrite does for the same owner (#1774).
bool WritePatch(void* dest, const void* expected, const void* src, std::size_t n) {
  return PatchBytesRewrite(dest, expected, src, n, "script patch") != FALSE;
}

// Whether `p` lies in the game executable's image: where the engine callbacks a script calls through are.
bool InGameImage(const void* p) {
  const auto* base = reinterpret_cast<const std::uint8_t*>(GetModuleHandleW(nullptr));
  if (base == nullptr) return false;
  const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
  const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
  const auto* at = static_cast<const std::uint8_t*>(p);
  return at >= base && at < base + nt->OptionalHeader.SizeOfImage;
}

// Puts each slot this table replaced back through the manager (ADR 0034 rule 1): PatchSlotRetire forgets HookGuard's
// record, then restores the engine's value only over our own, and a slot something else rewrote keeps what it holds. The
// one Warning for that case is the manager's, in PatchSlotRetire; this table writes no line of its own for it.
void PutBack(Module& m) {
  for (const Swapped& s : m.swapped) {
    PatchSlotRetire(s.at, s.original, s.row->replacement, s.row->name);
    s.row->module->store(nullptr);
  }
  m.swapped.clear();
}

std::string Hex(const std::uint8_t* p, std::size_t n) {
  static const char kDigits[] = "0123456789abcdef";
  std::string out;
  out.reserve(n * 2);
  for (std::size_t i = 0; i < n; ++i) {
    out += kDigits[p[i] >> 4];
    out += kDigits[p[i] & 0xf];
  }
  return out;
}

// Whether [p, p+n) is committed memory this process can read, so a row whose RVA lies past the module's image is a
// refusal and not a fault.
bool Readable(const void* p, std::size_t n) {
  const auto* at = static_cast<const std::uint8_t*>(p);
  const auto* end = at + n;
  while (at < end) {
    MEMORY_BASIC_INFORMATION mbi{};
    if (VirtualQuery(at, &mbi, sizeof mbi) != sizeof mbi || mbi.State != MEM_COMMIT) return false;
    const DWORD prot = mbi.Protect & 0xff;
    if ((mbi.Protect & PAGE_GUARD) != 0 || prot == PAGE_NOACCESS || prot == PAGE_EXECUTE) return false;
    at = static_cast<const std::uint8_t*>(mbi.BaseAddress) + mbi.RegionSize;
  }
  return true;
}

void Remove(const std::vector<void*>& targets, std::uint64_t script) {
  for (void* t : targets) {
    const MH_STATUS st = PatchRetire(t);
    if (st != MH_OK && st != MH_ERROR_NOT_CREATED) {
      Log(EchoVR::LogLevel::Warning,
          "[NEVR.SCRIPT] hook not removed script=%016llx va=%p status=%s (it stays in place in a module the game is "
          "freeing, and is no longer guarded)",
          static_cast<unsigned long long>(script), t, MH_StatusToString(st));
    }
  }
}

void LogRefusedRow(std::uint64_t script, std::uint32_t rva, const char* name, const char* owner) {
  Log(EchoVR::LogLevel::Warning,
      "[NEVR.SCRIPT] hook row refused script=%016llx rva=0x%x name=\"%s\" owner=\"%s\" (one owner per hooked function, "
      "ADR 0039: the first owner's row stays and this row is not installed, so this module's change to the function does "
      "not apply)",
      static_cast<unsigned long long>(script), rva, name, owner);
}

// A detour or a slot of this load was refused: take back what the load installed (the slots written so far, then the
// detours) so the script runs stock, and keep the module as loaded with no hooks. `g_mu` is held by the caller.
void RefuseLoad(Module& m, std::uint64_t script, void* base, std::size_t rows, const char* failed) {
  PutBack(m);
  Remove(m.targets, script);
  m.targets.clear();
  g_modules.emplace(base, m);
  Log(EchoVR::LogLevel::Warning,
      "[NEVR.SCRIPT] script hooks refused script=%016llx base=%p rows=%zu failed=\"%s\" (the hooks and slots this load had "
      "installed are removed; the script runs stock)",
      static_cast<unsigned long long>(script), base, rows, failed);
}

}  // namespace

// ADR 0039: one owner per hooked function. A second detour at one address is refused by MinHook (PatchDetour) and would
// take the whole script back to stock, so the second row is refused here, at registration, and the first owner keeps
// the function. `name` is the first owner's row name.
void Register(const Hook* rows, std::size_t count) {
  std::lock_guard<std::mutex> lock(g_mu);
  for (std::size_t i = 0; i < count; ++i) {
    const Hook* owner = nullptr;
    for (const Hook& h : g_rows) {
      if (h.script == rows[i].script && h.rva == rows[i].rva) {
        owner = &h;
        break;
      }
    }
    if (owner != nullptr) {
      LogRefusedRow(rows[i].script, rows[i].rva, rows[i].name, owner->name);
      continue;
    }
    g_rows.push_back(rows[i]);
  }
}

void Register(const Slot* slots, std::size_t count) {
  std::lock_guard<std::mutex> lock(g_mu);
  for (std::size_t i = 0; i < count; ++i) {
    const Slot* owner = nullptr;
    for (const Slot& s : g_slots) {
      if (s.script == slots[i].script && s.rva == slots[i].rva) {
        owner = &s;
        break;
      }
    }
    if (owner != nullptr) {
      LogRefusedRow(slots[i].script, slots[i].rva, slots[i].name, owner->name);
      continue;
    }
    g_slots.push_back(slots[i]);
  }
}

void Register(const Patch* patches, std::size_t count) {
  std::lock_guard<std::mutex> lock(g_mu);
  for (std::size_t i = 0; i < count; ++i) {
    const char* owner = nullptr;
    for (const Hook& h : g_rows) {
      if (h.script == patches[i].script && h.rva == patches[i].rva) owner = h.name;
    }
    for (const Patch& p : g_patches) {
      if (p.script == patches[i].script && p.rva == patches[i].rva) owner = p.name;
    }
    if (owner != nullptr) {
      LogRefusedRow(patches[i].script, patches[i].rva, patches[i].name, owner);
      continue;
    }
    g_patches.push_back(patches[i]);
  }
}

void OnLoaded(std::uint64_t script, void* base) {
  if (base == nullptr) return;
  std::lock_guard<std::mutex> lock(g_mu);
  auto known = g_modules.find(base);
  if (known != g_modules.end()) {
    ++known->second.refs;
    Log(EchoVR::LogLevel::Debug, "[NEVR.SCRIPT] script loaded again script=%016llx base=%p refs=%zu hooks=%zu",
        static_cast<unsigned long long>(script), base, known->second.refs, known->second.targets.size());
    return;
  }
  Module m;
  m.script = script;
  m.refs = 1;

  std::vector<const Hook*> rows;
  for (const Hook& h : g_rows) {
    if (h.script == script) rows.push_back(&h);
  }
  std::vector<const Slot*> slots;
  for (const Slot& s : g_slots) {
    if (s.script == script) slots.push_back(&s);
  }
  std::vector<const Patch*> patches;
  for (const Patch& p : g_patches) {
    if (p.script == script) patches.push_back(&p);
  }
  if (rows.empty() && slots.empty() && patches.empty()) {
    g_modules.emplace(base, m);
    Log(EchoVR::LogLevel::Debug, "[NEVR.SCRIPT] script loaded script=%016llx base=%p hooks=0",
        static_cast<unsigned long long>(script), base);
    return;
  }

  // Every row is checked before any is installed: a script is hooked as written or runs stock.
  std::size_t mismatched = 0;
  for (const Hook* h : rows) {
    auto* target = static_cast<std::uint8_t*>(base) + h->rva;
    const bool readable = Readable(target, h->expected_len);
    if (readable && nevr::ValidatePrologue(target, h->expected, h->expected_len)) continue;
    ++mismatched;
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.SCRIPT] hook not installed script=%016llx name=\"%s\" rva=0x%x va=%p expected=%s actual=%s (this "
        "script's bytes are not the ones the hook was written against)",
        static_cast<unsigned long long>(script), h->name, h->rva, static_cast<void*>(target),
        Hex(h->expected, h->expected_len).c_str(), readable ? Hex(target, h->expected_len).c_str() : "unreadable");
  }
  for (const Slot* s : slots) {
    auto* at = reinterpret_cast<void**>(static_cast<std::uint8_t*>(base) + s->rva);
    const bool readable = Readable(at, sizeof(void*));
    void* value = readable ? *at : nullptr;
    if (readable && value != nullptr && InGameImage(value)) continue;
    ++mismatched;
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.SCRIPT] slot not replaced script=%016llx name=\"%s\" rva=0x%x va=%p value=%p (the slot does not hold an "
        "engine function from the game executable, so this script is not the one the hook was written against)",
        static_cast<unsigned long long>(script), s->name, s->rva, static_cast<void*>(at), readable ? value : nullptr);
  }
  for (const Patch* p : patches) {
    auto* target = static_cast<std::uint8_t*>(base) + p->rva;
    const bool readable = Readable(target, p->len);
    if (readable && nevr::ValidatePrologue(target, p->expected, p->len)) continue;
    ++mismatched;
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.SCRIPT] patch not installed script=%016llx name=\"%s\" rva=0x%x va=%p expected=%s actual=%s (this "
        "script's bytes are not the ones the patch was written against: nothing is written to it)",
        static_cast<unsigned long long>(script), p->name, p->rva, static_cast<void*>(target), Hex(p->expected, p->len).c_str(),
        readable ? Hex(target, p->len).c_str() : "unreadable");
  }
  if (mismatched > 0) {
    g_modules.emplace(base, m);
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.SCRIPT] script hooks refused script=%016llx base=%p rows=%zu mismatched=%zu (none of this script's hooks "
        "or patches is installed; the script runs stock)",
        static_cast<unsigned long long>(script), base, rows.size() + slots.size() + patches.size(), mismatched);
    return;
  }

  std::size_t pins = 0;
  for (const Hook* h : rows) {
    if (h->detour == nullptr) {  // a pin: its bytes were checked above; nothing is installed there
      ++pins;
      continue;
    }
    void* target = static_cast<std::uint8_t*>(base) + h->rva;
    *h->original = target;
    if (!PatchDetour(h->original, h->detour, h->name)) {
      // PatchDetour logged the cause. Take back what this load installed, so the script runs stock.
      RefuseLoad(m, script, base, rows.size() + slots.size(), h->name);
      return;
    }
    m.targets.push_back(target);
  }
  for (const Slot* s : slots) {
    auto* at = reinterpret_cast<void**>(static_cast<std::uint8_t*>(base) + s->rva);
    void* engine = *at;
    *s->original = engine;
    s->module->store(base);
    // The manager writes the slot with one compare-and-swap of the value just read (so a slot that changed since is
    // never written), records its word with HookGuard and logs a refusal (cause and owner) itself. Every Slot row is
    // named: PatchSlot refuses a null name, and that refusal is kept (stricter than PatchDetour's "(unnamed)", N84).
    if (!PatchSlot(at, engine, s->replacement, s->name)) {
      s->module->store(nullptr);
      RefuseLoad(m, script, base, rows.size() + slots.size(), s->name);
      return;
    }
    m.swapped.push_back(Swapped{at, engine, s});
  }
  // The patches go last, after every detour and slot is in: a load that refuses one of them is never left with the
  // others written. Each site was checked above; Apply checks it again on the bytes it writes.
  for (const Patch* p : patches) {
    auto* target = static_cast<std::uint8_t*>(base) + p->rva;
    const nevr_checked_patch::Site site{p->expected, p->patched, p->len};
    const nevr_checked_patch::Result result = nevr_checked_patch::Apply(target, site, &WritePatch);
    if (result == nevr_checked_patch::Result::Applied || result == nevr_checked_patch::Result::AlreadyApplied) {
      ++m.patched;
      continue;
    }
    Log(EchoVR::LogLevel::Warning,
        "[NEVR.SCRIPT] patch not applied script=%016llx name=\"%s\" rva=0x%x va=%p result=%s (the write did not hold the "
        "patch; the script's other rows are installed, so this one site runs as stock)",
        static_cast<unsigned long long>(script), p->name, p->rva, static_cast<void*>(target),
        nevr_checked_patch::ResultName(result));
  }
  const std::size_t n = m.targets.size();
  const std::size_t k = m.swapped.size();
  const std::size_t q = m.patched;
  g_modules.emplace(base, m);
  Log(EchoVR::LogLevel::Info,
      "[NEVR.SCRIPT] script hooks installed script=%016llx base=%p hooks=%zu slots=%zu pins=%zu patches=%zu",
      static_cast<unsigned long long>(script), base, n, k, pins, q);
}

void OnUnloading(std::uint64_t script, void* base) {
  if (base == nullptr) return;
  std::lock_guard<std::mutex> lock(g_mu);
  auto it = g_modules.find(base);
  if (it == g_modules.end()) {
    Log(EchoVR::LogLevel::Debug,
        "[NEVR.SCRIPT] script freed script=%016llx base=%p (the table did not see it loaded: it loaded before the script hooks "
        "were in place, or its Load failed after the DLL loaded; it holds no hooks)",
        static_cast<unsigned long long>(script), base);
    return;
  }
  if (--it->second.refs > 0) {
    Log(EchoVR::LogLevel::Debug, "[NEVR.SCRIPT] script reference freed script=%016llx base=%p refs=%zu",
        static_cast<unsigned long long>(script), base, it->second.refs);
    return;
  }
  for (const auto& [listened, listener] : g_free_listeners) {
    if (listened == script) listener(script);
  }
  const std::size_t n = it->second.targets.size();
  const std::size_t k = it->second.swapped.size();
  const std::size_t q = it->second.patched;
  PutBack(it->second);
  Remove(it->second.targets, it->second.script);
  g_modules.erase(it);
  if (n + k + q > 0) {
    Log(EchoVR::LogLevel::Info,
        "[NEVR.SCRIPT] script hooks removed script=%016llx base=%p hooks=%zu slots=%zu patches=%zu (the game frees it)",
        static_cast<unsigned long long>(script), base, n, k, q);
  } else {
    Log(EchoVR::LogLevel::Debug, "[NEVR.SCRIPT] script freed script=%016llx base=%p hooks=0",
        static_cast<unsigned long long>(script), base);
  }
}

void AddFreeListener(std::uint64_t script, FreeListener listener) {
  std::lock_guard<std::mutex> lock(g_mu);
  g_free_listeners.emplace_back(script, listener);
}

void* LoadedBase(std::uint64_t script) {
  std::lock_guard<std::mutex> lock(g_mu);
  for (const auto& [base, m] : g_modules) {
    if (m.script == script) return base;
  }
  return nullptr;
}

std::size_t LoadedModules() {
  std::lock_guard<std::mutex> lock(g_mu);
  return g_modules.size();
}

std::size_t HookedModules() {
  std::lock_guard<std::mutex> lock(g_mu);
  std::size_t n = 0;
  for (const auto& [base, m] : g_modules) n += (m.targets.empty() && m.swapped.empty() && m.patched == 0) ? 0 : 1;
  return n;
}

void ResetForTest() {
  std::lock_guard<std::mutex> lock(g_mu);
  g_rows.clear();
  g_slots.clear();
  g_patches.clear();
  g_modules.clear();
  g_free_listeners.clear();
}

}  // namespace nevr_script_hooks
