// NRadEngine::NRadGame::CR15NetCustomizationCS::LoadAndApplyItem
// Quest libr15.so VA 0x222f3c4; ReVault binary 576. PC echovr.exe VA 0x140d0d170 (semantics only).
// Verdict: REVIEW (not proven). check-source masked 0.853, strict 0.813; 843 original vs 835 ours instructions.
// The only finding is soft: "loop: not proven: path limit reached in the segments from L1" (the binary search in the
// inlined CTable::Find heads a body too long for the loop prover). The forward tier then stops at "the segments from
// L7 do not line up": in the archive == -1 path the original tail-duplicates the texture-count test into the
// LoadResource(baseMaterial) edge, so it has no join there; clang here joins both edges at that test (a cut point), so
// ours has 4 segments from L7 where the original runs on into the texture loop.
// Every remaining listdiff hunk is register choice, block placement or that duplication (with its mul/add vs madd).
// Techniques: hidden-visibility DAT_ globals (slot symbols DAT_038af8e8, settings DAT_0386ce18, the 16-byte
// &CComponentSystem::DisableComponent constant DAT_02d376c0); tagged symbol literals read as *(int64*)(addr & ~7);
// __builtin_debugtrap() for the memory-context assert (brk #1 with fall-through, as the original).
#include <cstddef>
#include "nevr/printf_format.h"
#include <cstdint>
#include <cstring>
#include <new>

namespace NRadEngine {

class CAllocator;

struct CSymbol64 {
  std::int64_t value;
  const char* String() const;
  static CSymbol64 Append(CSymbol64 base, const char* suffix, unsigned int separator, unsigned int lower);
  bool operator==(const CSymbol64& other) const { return value == other.value; }
  bool operator!=(const CSymbol64& other) const { return value != other.value; }
};

struct SCompactPoolHandle {
  std::uint32_t value;
  std::size_t Index() const { return value & 0xffff; }
};

struct SActorGUID {
  std::uint64_t id;
  std::uint64_t generation;
};

struct SActor {
  std::uint64_t value;
};

// What ComponentID returns: the owning actor and the component's name.
struct SComponentID {
  SActor actor;
  CSymbol64 name;
};

enum EComponentEnableCategory : std::uint16_t {};

template <typename A, typename B>
struct CPair {
  A first;
  B second;
};

namespace NWriteLog {
enum ELogLevel : std::int32_t {};
void WriteLog(ELogLevel level, unsigned long long channel, const char* format, ...) NEVR_PRINTF_CHANNEL;
}  // namespace NWriteLog

int OutputError(int error, NWriteLog::ELogLevel level);

class CMemoryContext {
 public:
  static CAllocator** context;
  static CAllocator* CurrentPtr();
  static void SetCurrent(CAllocator* allocator);
};

class CDeferredMethodQueue {
 public:
  template <typename R, typename C, typename A1, typename A2>
  struct SFunctor2 {
    C* object;
    R (C::*method)(A1, A2);
    A1 arg1;
    A2 arg2;
    static void InvokeMethod(CDeferredMethodQueue& queue, char* data);
  };

  template <typename R, typename C, typename A1, typename A2, typename A3, typename A4>
  struct SFunctor4 {
    C* object;
    R (C::*method)(A1, A2, A3, A4);
    A1 arg1;
    A2 arg2;
    A3 arg3;
    A4 arg4;
    static void InvokeMethod(CDeferredMethodQueue& queue, char* data);
  };

  template <typename F>
  F* QueueFunctor(void (*invoke)(CDeferredMethodQueue&, char*));
};

struct SClock {
  std::uint8_t pad00[0x28];
  std::uint64_t microseconds;  // +0x28
};

class CncaGameSpace {
 public:
  const SClock* GlobalClock() const;
  void SendComponentEventGlobal(CSymbol64 event, SActor actor, CSymbol64 component, unsigned int global);

  const SClock* Clock() const { return m_clock != nullptr ? m_clock : GlobalClock(); }

  std::uint8_t m_pad00[0x10];
  const SClock* m_clock;              // +0x10
  std::uint8_t m_pad18[0x158];
  CDeferredMethodQueue m_queue;       // +0x170
  std::uint8_t m_pad171[0x1f7];
  std::int32_t m_executeImmediately;  // +0x368
  std::uint8_t m_pad36c[0x8d4];
  std::uint8_t m_flagsC40;            // +0xc40 (bit 0: no fade-in delay)
};

struct SHandleSlot {
  std::uint16_t slot;
  std::uint16_t generation;
};

class CComponentSystem {
 public:
  virtual ~CComponentSystem();
  virtual void V02(); virtual void V03(); virtual void V04(); virtual void V05(); virtual void V06(); virtual void V07();
  virtual void V08(); virtual void V09(); virtual void V10(); virtual void V11(); virtual void V12(); virtual void V13();
  virtual void V14(); virtual void V15(); virtual void V16(); virtual void V17(); virtual void V18(); virtual void V19();
  virtual void V20(); virtual void V21(); virtual void V22(); virtual void V23(); virtual void V24(); virtual void V25();
  virtual void V26(); virtual void V27(); virtual void V28(); virtual void V29(); virtual void V30(); virtual void V31();
  virtual void V32(); virtual void V33(); virtual void V34(); virtual void V35(); virtual void V36(); virtual void V37();
  virtual void V38(); virtual void V39(); virtual void V40(); virtual void V41(); virtual void V42(); virtual void V43();
  virtual void V44(); virtual void V45(); virtual void V46(); virtual void V47(); virtual void V48(); virtual void V49();
  virtual void V50(); virtual void V51(); virtual void V52(); virtual void V53(); virtual void V54(); virtual void V55();
  virtual void V56(); virtual void V57();
  virtual std::uint32_t IsComponentValid(SCompactPoolHandle handle) const;          // +0x1d0
  virtual void V59();
  virtual SComponentID ComponentID(SCompactPoolHandle handle) const;                // +0x1e0
  virtual void V61();
  virtual SActorGUID ComponentOwnerGUID(SCompactPoolHandle handle) const;           // +0x1f0
  virtual void V63(); virtual void V64(); virtual void V65();
  virtual void DisableComponent(SCompactPoolHandle handle, EComponentEnableCategory category);  // +0x210

  std::uint8_t m_pad08[0x78];
  CncaGameSpace* m_space;             // +0x80
  std::uint8_t m_pad88[0x30];
  void* m_ownerB8;                    // +0xb8 (CR15NetComponentSystem: the net game)
  void* const* m_resource;            // +0xc0
  std::uint8_t m_padc8[0x08];
  SHandleSlot* m_handles;             // +0xd0
  std::uint8_t m_padd8[0x28];
  std::uint8_t* m_pool;               // +0x100
};

typedef CDeferredMethodQueue::SFunctor2<void, CComponentSystem, SCompactPoolHandle, EComponentEnableCategory>
    TDisableFunctor;

class CModelCS : public CComponentSystem {
 public:
  std::uint32_t Visible(SCompactPoolHandle handle) const;
};

class CResourceLoaderCS {
 public:
  void LoadArchive(CSymbol64 archive, CSymbol64 type, unsigned int& loaded, unsigned int flags);
  void LoadResource(const CPair<CSymbol64, CSymbol64>& resource, CSymbol64 type, unsigned int& loaded, void* user,
                    unsigned int flags);
};

template <typename T, typename K>
struct CSimpleKey {
  K key;
  T value;
};

template <unsigned long long N, typename It, typename Cmp, typename Swap>
void Sort(It data, unsigned long long count, const Cmp& compare, const Swap& swap);

template <unsigned long long N, typename It, typename Cmp>
inline void Sort(It data, unsigned long long count, const Cmp& compare) {
  Sort<N>(data, count, compare, [](It items, unsigned long long a, unsigned long long b) {
    auto tmp = items[a];
    items[a] = items[b];
    items[b] = tmp;
  });
}

template <typename T>
class CTable {
 public:
  template <typename U>
  void Sort() {
    NRadEngine::Sort<512>(m_data, m_count, [](const U& a, const U& b) { return a.key.value < b.key.value; });
    m_flags &= ~1u;
  }

  // Binary search over the key-sorted rows; sorts first when the table is marked unsorted.
  template <typename K>
  bool Find(const K& key, std::uint64_t* index) {
    if (m_count == 0) {
      return false;
    }
    if (m_flags & 1) {
      Sort<T>();
      if (m_count == 0) {
        return false;
      }
    }
    const T* items = m_data;
    std::uint64_t lo = 0;
    std::uint64_t hi = m_count;
    while (hi > lo) {
      const std::uint64_t mid = lo + ((hi - lo) >> 1);
      if (items[mid].key.value > key.value) {
        hi = mid;
      } else if (items[mid].key.value < key.value) {
        lo = mid + 1;
      } else {
        *index = mid;
        return true;
      }
    }
    return false;
  }

  T* m_data;                    // +0x00
  std::uint8_t m_pad08[0x28];
  std::uint64_t m_count;        // +0x30
  std::uint32_t m_flags;        // +0x38 (bit 0: unsorted)
  std::uint32_t m_pad3c;
};

namespace NRadGame {

class CR15NetGameMT {};

struct SR15NetUserId {
  std::uint16_t index;
  std::uint16_t generation;
};

class CR15NetGame : public CR15NetGameMT {
 public:
  SR15NetUserId UserId(SActorGUID actor) const;
  const char* UserName(SR15NetUserId user) const;

  // True when the user is valid and one of this machine's local peers.
  bool IsLocalUser(SR15NetUserId user) const {
    if ((user.index & 0xfff0) != 0 || user.generation == 0xffff ||
        user.generation != m_userSlots[user.index].generation) {
      return false;
    }
    const std::uint16_t peer = m_userSlots[user.index].peer;
    return peer != 0xffff && m_localPeers > peer;
  }

  std::uint8_t m_pad00[0xde];
  std::uint16_t m_localPeers;   // +0xde
  std::uint8_t m_padE0[0x58];
  struct SUserSlot { std::uint16_t peer; std::uint16_t generation; } m_userSlots[16];  // +0x138
};

class CR15NetVarCS {
 public:
  static std::uint32_t Flag(const CR15NetGameMT& game, CSymbol64 name);
};

class CR15NetRewardItemCS;

struct SRewardItemRef {
  CR15NetRewardItemCS* system;
  SCompactPoolHandle handle;
};

struct SR15NetRewardItemEntry {
  std::uint8_t pad000[0x68];
  CSymbol64 type;                 // +0x68
  std::uint8_t pad070[0xd0];
  CSymbol64 baseMaterial;         // +0x140
  std::uint8_t pad148[0x68];
  CSymbol64* textures;            // +0x1b0
  std::uint8_t pad1b8[0x28];
  std::uint64_t textureCount;     // +0x1e0
  std::uint8_t pad1e8[0x50];
  std::int64_t fpArchive[3];      // +0x238 default, +0x240 alternate, +0x248 override
  std::uint8_t pad250[0x08];
  std::int64_t fpSecondary[2];    // +0x258 alternate, +0x260 override
  std::int64_t archive[3];        // +0x268 default, +0x270 alternate, +0x278 override
  std::uint8_t pad280[0x08];
  std::int64_t secondary[2];      // +0x288 alternate, +0x290 override
};

}  // namespace NRadGame
}  // namespace NRadEngine

#pragma GCC visibility push(hidden)
// The customization slot symbols: [0] chassis, [1] bracer, [2] booster, [12] goal FX; [13..15] the standard
// chassis, booster and bracer items.
extern const NRadEngine::CSymbol64 DAT_038af8e8[16];
extern std::uint8_t* DAT_0386ce18;
// Tagged string literals: the symbol hash sits in the aligned eight bytes the "OlPrEfIx" prefix occupies.
extern const char DAT_032c8ed3[];  // "net_standard_chassis"
extern const char DAT_02d4a15b[];  // "CGTextureResource"
extern const char DAT_032cf44d[];  // "delegate_OnChassisLoadBegin"
extern const char DAT_032cf479[];  // "delegate_OnBracerLoadBegin"
extern const char DAT_032cf4a4[];  // "delegate_OnBoosterLoadBegin"
extern const char DAT_032cf4d0[];  // "delegate_OnGoalFXLoadBegin"
typedef std::uint64_t SPackedPair __attribute__((vector_size(16)));
extern const SPackedPair DAT_02d376c0;  // &CComponentSystem::DisableComponent
#pragma GCC visibility pop

namespace NRadEngine {

static inline CSymbol64 TaggedSymbol(const char* literal) {
  CSymbol64 symbol;
  symbol.value = *reinterpret_cast<const std::int64_t*>(reinterpret_cast<std::uintptr_t>(literal) & ~std::uintptr_t{7});
  return symbol;
}

namespace NRadGame {

// One record of the reward-item component pool: the data-table row the component reads.
struct SR15NetRewardItemComponent {
  std::uint16_t dataRow;
  std::uint8_t pad02[0x5e];
};

class CR15NetRewardItemCS : public CComponentSystem {
 public:
  static SRewardItemRef FindItem(CSymbol64 item);

  const SR15NetRewardItemEntry* Entry(SCompactPoolHandle handle) const {
    const std::uint16_t slot = m_handles[handle.Index()].slot;
    const std::uint16_t index = reinterpret_cast<const SR15NetRewardItemComponent*>(m_pool)[slot].dataRow;
    const std::uintptr_t entries = reinterpret_cast<std::uintptr_t>(*m_resource);
    return reinterpret_cast<const SR15NetRewardItemEntry*>(entries + index * sizeof(SR15NetRewardItemEntry));
  }
  CSymbol64 BaseMaterial(SCompactPoolHandle handle) const {
    const std::uint16_t slot = m_handles[handle.Index()].slot;
    const std::uint16_t index = reinterpret_cast<const SR15NetRewardItemComponent*>(m_pool)[slot].dataRow;
    return static_cast<const SR15NetRewardItemEntry*>(*m_resource)[index].baseMaterial;
  }
  static bool AlternateArchives() { return *reinterpret_cast<const std::int32_t*>(DAT_0386ce18 + 0x7ad8) < 0; }

  std::int64_t RewardArchive(SCompactPoolHandle handle) const {
    const SR15NetRewardItemEntry* e = Entry(handle);
    if (AlternateArchives() && e->archive[1] != -1) {
      return e->archive[1];
    }
    std::int64_t archive = e->archive[2];
    if (archive == -1) {
      archive = e->archive[0];
    }
    return archive;
  }
  std::int64_t RewardArchiveSecondary(SCompactPoolHandle handle) const {
    const SR15NetRewardItemEntry* e = Entry(handle);
    const std::int64_t* field;
    if (AlternateArchives() && e->archive[1] != -1) {
      field = &e->secondary[0];
    } else if (e->archive[2] != -1) {
      field = &e->secondary[1];
    } else {
      field = &e->archive[0];
    }
    return *field;
  }
  std::int64_t RewardFirstPersonArchive(SCompactPoolHandle handle) const {
    const SR15NetRewardItemEntry* e = Entry(handle);
    if (AlternateArchives() && e->fpArchive[1] != -1) {
      return e->fpArchive[1];
    }
    std::int64_t archive = e->fpArchive[2];
    if (archive == -1) {
      archive = e->fpArchive[0];
    }
    return archive;
  }
  std::int64_t RewardFirstPersonArchiveSecondary(SCompactPoolHandle handle) const {
    const SR15NetRewardItemEntry* e = Entry(handle);
    const std::int64_t* field;
    if (AlternateArchives() && e->fpArchive[1] != -1) {
      field = &e->fpSecondary[0];
    } else if (e->fpArchive[2] != -1) {
      field = &e->fpSecondary[1];
    } else {
      field = &e->fpArchive[0];
    }
    return *field;
  }
};

struct SR15NetCustomizationSlot {
  std::uint32_t flags;      // +0x08: bit 0 loading, bit 1 waiting, bit 2..3 instant
  std::uint16_t bodyType;   // +0x0c: 0xffff any
  std::uint16_t pad0e;
  CSymbol64 current;        // +0x10
  CSymbol64 previous;       // +0x18
  CSymbol64 pending;        // +0x20
  float delay;              // +0x28
  float startTime;          // +0x2c
};

typedef CSimpleKey<SR15NetCustomizationSlot, CSymbol64> TSlotRow;

template <typename T>
struct SComponentRef {
  T* system;
  SCompactPoolHandle handle;
  std::uint32_t pad;
};

struct SR15NetCustomizationRecord {
  std::uint8_t pad000[0x40];
  std::uint16_t dataRow;                    // +0x40
  std::uint16_t bodyType;                   // +0x42
  std::uint8_t pad044[0x2c];
  SComponentRef<CModelCS> bracerA;          // +0x70
  SComponentRef<CModelCS> bracerB;          // +0x80
  std::uint8_t pad090[0x58];
  CResourceLoaderCS* loader;                // +0xe8
  std::uint8_t pad0f0[0x08];
  SComponentRef<CComponentSystem> body;     // +0xf8
  std::uint8_t pad108[0x68];
  CTable<TSlotRow> slots;                   // +0x170
  std::uint8_t pad1b0[0x10];
};

struct SR15NetCustomizationData {
  std::uint8_t pad00[0x44];
  float delay;                              // +0x44
  std::uint8_t pad48[0x38];
};

static inline void QueueDisableComponent(CComponentSystem* system, SCompactPoolHandle handle,
                                         EComponentEnableCategory category) {
  CncaGameSpace* space = system->m_space;
  if (space->m_executeImmediately != 0) {
    system->DisableComponent(handle, category);
    return;
  }
  TDisableFunctor* f = space->m_queue.QueueFunctor<TDisableFunctor>(&TDisableFunctor::InvokeMethod);
  f->object = system;
  f->arg1 = handle;
  *reinterpret_cast<SPackedPair*>(reinterpret_cast<char*>(f) + 8) = DAT_02d376c0;
  f->arg2 = category;
}

class CR15NetCustomizationCS : public CComponentSystem {
 public:
  void LoadAndApplyItem(SCompactPoolHandle handle, CSymbol64 item, CSymbol64 slot, unsigned int instant);
  void ApplyItem(SCompactPoolHandle handle, CSymbol64 item, CSymbol64 slot, unsigned int instant);
  std::uint32_t ItemLoaded(SCompactPoolHandle handle, CSymbol64 item) const;
  int AddTexture(CSymbol64 texture);

 private:
  typedef CDeferredMethodQueue::SFunctor4<void, CR15NetCustomizationCS, SCompactPoolHandle, CSymbol64, CSymbol64,
                                          unsigned int>
      TApplyFunctor;

  SR15NetCustomizationRecord& Record(SCompactPoolHandle handle) {
    const std::uint16_t slot = m_handles[handle.Index()].slot;
    return reinterpret_cast<SR15NetCustomizationRecord*>(m_pool)[slot];
  }

  // The body type the slot's items must match: the record's own, else the body component's flags.
  std::uint16_t BodyType(SCompactPoolHandle handle) {
    const SR15NetCustomizationRecord& rec = Record(handle);
    const std::uint16_t own = rec.bodyType;
    if (own != 0xffff) {
      return own < 2 ? own : 0xffff;
    }
    if (rec.body.system != nullptr && rec.body.system->IsComponentValid(rec.body.handle)) {
      const CComponentSystem* body = rec.body.system;
      const std::uint16_t slot = body->m_handles[rec.body.handle.Index()].slot;
      const std::uint32_t flags = *reinterpret_cast<const std::uint32_t*>(body->m_pool + slot * 0xcu + 4);
      if (flags != 0xffffffff) {
        if (flags & 1) {
          return 0;
        }
        if (flags & 2) {
          return 1;
        }
      }
    }
    return 0xffff;
  }

  void QueueApplyItem(SCompactPoolHandle handle, CSymbol64 item, CSymbol64 slot, unsigned int instant) {
    CncaGameSpace* space = m_space;
    if (space->m_executeImmediately != 0) {
      ApplyItem(handle, item, slot, instant);
      return;
    }
    TApplyFunctor* f = space->m_queue.QueueFunctor<TApplyFunctor>(&TApplyFunctor::InvokeMethod);
    f->object = this;
    f->method = &CR15NetCustomizationCS::ApplyItem;
    f->arg1 = handle;
    f->arg2 = item;
    f->arg3 = slot;
    f->arg4 = instant;
  }

  void SendLoadBegin(SCompactPoolHandle handle, const char* event) {
    m_space->SendComponentEventGlobal(TaggedSymbol(event), ComponentID(handle).actor, ComponentID(handle).name, 1);
  }

  static bool IsBodyPart(CSymbol64 type) {
    return type == DAT_038af8e8[0] || type == DAT_038af8e8[1] || type == DAT_038af8e8[2];
  }

  CR15NetGame* NetGame() const { return static_cast<CR15NetGame*>(m_ownerB8); }
  const SR15NetCustomizationData* DataRows() const {
    return static_cast<const SR15NetCustomizationData*>(*m_resource);
  }
};

void CR15NetCustomizationCS::LoadAndApplyItem(SCompactPoolHandle handle, CSymbol64 item, CSymbol64 slot,
                                              unsigned int instant) {
  if (CMemoryContext::context == nullptr) {
    NWriteLog::WriteLog(static_cast<NWriteLog::ELogLevel>(8), 0, "Trying to use memory context before it's initialized!");
    __builtin_debugtrap();
  }
  CAllocator* allocator = *CMemoryContext::context;
  CAllocator* previous = CMemoryContext::CurrentPtr();
  CMemoryContext::SetCurrent(allocator);
  {
    // With net_standard_chassis set, the chassis, bracer and booster slots get the standard item.
    if (CR15NetVarCS::Flag(*NetGame(), TaggedSymbol(DAT_032c8ed3))) {
      if (slot == DAT_038af8e8[2]) {
        item = DAT_038af8e8[14];
      } else if (slot == DAT_038af8e8[1]) {
        item = DAT_038af8e8[15];
      } else if (slot == DAT_038af8e8[0]) {
        item = DAT_038af8e8[13];
      }
    }

    const SRewardItemRef reward = CR15NetRewardItemCS::FindItem(item);
    if (reward.system == nullptr || !reward.system->IsComponentValid(reward.handle)) {
      NWriteLog::WriteLog(static_cast<NWriteLog::ELogLevel>(8), 0, "[NETGAME] Unknown item %s is being applied",
                          item.String());
      goto done;
    }

    SR15NetCustomizationRecord& rec = Record(handle);
    std::uint64_t found;
    if (!rec.slots.Find(slot, &found)) {
      NWriteLog::WriteLog(static_cast<NWriteLog::ELogLevel>(8), 0, "[NETGAME] Unknown item slot %s", slot.String());
      goto done;
    }
    SR15NetCustomizationSlot& state = rec.slots.m_data[found].value;
    if (state.bodyType != 0xffff && state.bodyType != BodyType(handle)) {
      goto done;
    }

    const CSymbol64 wanted = item;
    if (state.current == wanted) {
      state.pending.value = -1;
      state.flags = instant != 0 ? (state.flags | 8) : (state.flags & ~8u);
      if (ItemLoaded(handle, item)) {
        QueueApplyItem(handle, item, slot, instant);
      }
      goto done;
    }
    if (state.flags & 1) {
      state.pending = item;
      state.flags = instant != 0 ? (state.flags | 8) : (state.flags & ~8u);
      goto done;
    }
    state.previous = state.current;
    state.current = item;
    state.pending.value = -1;
    state.flags &= ~0xcu;

    {
      CR15NetRewardItemCS* rewards = reward.system;
      const CSymbol64 type = rewards->Entry(reward.handle)->type;
      if (IsBodyPart(type)) {
        CR15NetGame* game = NetGame();
        const char* user = game->UserName(game->UserId(ComponentOwnerGUID(handle)));
        NWriteLog::WriteLog(static_cast<NWriteLog::ELogLevel>(2), 0, "[NETGAME] Load and apply %s for user %s",
                            item.String(), user);
      }
      if ((m_space->m_flagsC40 & 1) == 0 && IsBodyPart(type)) {
        state.delay = DataRows()[rec.dataRow].delay;
      } else {
        state.delay = 0;
      }

      if (type == DAT_038af8e8[1]) {
        CModelCS* bracerA = rec.bracerA.system;
        if (bracerA == nullptr || !bracerA->IsComponentValid(rec.bracerA.handle)) {
          goto done;
        }
        CModelCS* bracerB = rec.bracerB.system;
        if (bracerB == nullptr || !bracerB->IsComponentValid(rec.bracerB.handle)) {
          goto done;
        }
        if (item == DAT_038af8e8[15]) {
          QueueDisableComponent(rec.bracerA.system, rec.bracerA.handle, static_cast<EComponentEnableCategory>(0x80));
          QueueDisableComponent(rec.bracerB.system, rec.bracerB.handle, static_cast<EComponentEnableCategory>(0x80));
          goto done;
        }
        if (!rec.bracerB.system->Visible(rec.bracerB.handle)) {
          state.delay = 0;
        }
      }

      state.flags |= 1;
      CR15NetGame* game = NetGame();
      const bool firstPerson = game->IsLocalUser(game->UserId(ComponentOwnerGUID(handle))) && IsBodyPart(type);
      std::int64_t archive;
      std::int64_t secondary;
      if (firstPerson) {
        archive = rewards->RewardFirstPersonArchive(reward.handle);
        secondary = rewards->RewardFirstPersonArchiveSecondary(reward.handle);
      } else {
        archive = rewards->RewardArchive(reward.handle);
        secondary = rewards->RewardArchiveSecondary(reward.handle);
      }
      unsigned int loaded = 1;
      if (archive == -1) {
        unsigned int resourceLoaded = 1;
        const CSymbol64 baseMaterial = rewards->BaseMaterial(reward.handle);
        if (baseMaterial.value != -1) {
          const CPair<CSymbol64, CSymbol64> resource = {TaggedSymbol(DAT_02d4a15b), baseMaterial};
          rec.loader->LoadResource(resource, type, resourceLoaded, nullptr, 0);
          loaded = loaded && resourceLoaded;
        }
        const SR15NetRewardItemEntry* e = rewards->Entry(reward.handle);
        if (e->textureCount != 0) {
          std::uintptr_t texture = reinterpret_cast<std::uintptr_t>(e->textures);
          const std::uintptr_t end = texture + e->textureCount * sizeof(CSymbol64);
          for (; texture != end; texture += sizeof(CSymbol64)) {
            const CSymbol64 name = *reinterpret_cast<const CSymbol64*>(texture);
            const CPair<CSymbol64, CSymbol64> resource = {TaggedSymbol(DAT_02d4a15b), name};
            rec.loader->LoadResource(resource, type, resourceLoaded,
                                     reinterpret_cast<void*>(static_cast<std::uintptr_t>(instant)), 0);
            loaded = loaded && resourceLoaded;
          }
        }
      } else {
        CSymbol64 archiveName;
        archiveName.value = archive;
        rec.loader->LoadArchive(archiveName, type, loaded, 0);
        if (secondary != -1) {
          unsigned int secondaryLoaded = 1;
          CSymbol64 secondaryName;
          secondaryName.value = secondary;
          rec.loader->LoadArchive(secondaryName, CSymbol64::Append(type, "secondary", 1, 1), secondaryLoaded, 0);
          loaded = loaded && secondaryLoaded;
        }
        if (type == DAT_038af8e8[0]) {
          SendLoadBegin(handle, DAT_032cf44d);
        } else if (type == DAT_038af8e8[1] && rec.bracerB.system->Visible(rec.bracerB.handle)) {
          SendLoadBegin(handle, DAT_032cf479);
        } else if (type == DAT_038af8e8[2]) {
          SendLoadBegin(handle, DAT_032cf4a4);
        } else if (type == DAT_038af8e8[12]) {
          SendLoadBegin(handle, DAT_032cf4d0);
        }
      }

      state.startTime = static_cast<float>(m_space->Clock()->microseconds) * 1e-06f;
      if (loaded) {
        const SR15NetRewardItemEntry* e = rewards->Entry(reward.handle);
        if (e->baseMaterial.value != -1) {
          if (OutputError(AddTexture(e->baseMaterial), static_cast<NWriteLog::ELogLevel>(8))) {
            goto done;
          }
        }
        e = rewards->Entry(reward.handle);
        if (e->textureCount != 0) {
          std::uintptr_t texture = reinterpret_cast<std::uintptr_t>(e->textures);
          const std::uintptr_t end = texture + e->textureCount * sizeof(CSymbol64);
          for (; texture != end; texture += sizeof(CSymbol64)) {
            if (OutputError(AddTexture(*reinterpret_cast<const CSymbol64*>(texture)),
                            static_cast<NWriteLog::ELogLevel>(8))) {
              goto done;
            }
          }
        }
        if (state.delay > 0.0f) {
          state.flags |= 2;
        } else {
          QueueApplyItem(handle, item, slot, instant);
          state.flags &= ~1u;
        }
      }
    }
  }
done:
  CMemoryContext::SetCurrent(previous);
}

}  // namespace NRadGame
}  // namespace NRadEngine
