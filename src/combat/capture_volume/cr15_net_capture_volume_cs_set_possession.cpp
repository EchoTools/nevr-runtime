// Provenance: nevr-giveyouup at d848f7b71d (merge 76a23d4b8c), src/reconstruction/r15/cr15_net_capture_volume_cs_set_possession.cpp.
// Grade: PROVEN per the body's own header (check-source -reference libr15.so: ACCEPT, masked 0.975, strict 0.925). Import authorised by nevr-pm J420 standing ruling.
// The text below is the source's, unedited.
// NRadEngine::NRadGame::CR15NetCaptureVolumeCS::SetPossession
// Quest libr15.so VA 0x2227a00 (ELF vaddr 0x2127a00); PC echovr.exe VA 0x140d47c10 (RVA 0xd47c10).
// Proven by bulkworker 1+62b7fddbe041 check-source -reference libr15.so on 2026-11-23: equivalence check ACCEPT (masked 0.975, strict 0.925; 40 vs 40 instructions).
// Carries the possession-changed event raise: CR15NetCaptureVolumeCS::EmitOnPossessionChanged
// (PC echovr.exe 0x140ccfb20, its own function there; r15.pdb public ?EmitOnPossessionChanged@...)
// is inlined into SetPossession, NetUpdateCB and Update on Quest, where no standalone copy exists.
// The event symbol (delegate_OnPossessionChanged, 0xea580f491680c6e0) is read from DAT_02cb195a & ~7.
#include "pipeline_prelude.h"
#include <cstdint>
#include <cstddef>

namespace NRadEngine {

struct SCompactPoolHandle { std::uint32_t value; };
struct CSymbol64 { std::uint64_t value; };
struct SActor { std::uint64_t value; };

// What the component system's vtable slot +0x1e0 returns for a handle: the
// component's actor and its id, 16 bytes in x0:x1.
struct SComponentLink { std::uint64_t actor; std::uint64_t id; };

class CncaGameSpace {
public:
  void SendComponentEventGlobal(CSymbol64 event, SActor actor, CSymbol64 param, unsigned int flags);
};

namespace NRadGame {

enum ECapturePossessionStatus : std::int16_t {};

// One capture volume's record in the dense pool, 0x50 bytes.
struct SCaptureVolumeData {
  unsigned char pad0_[0x40];
  std::uint16_t flags;        // +0x40; bit 2 = replicate
  std::uint16_t pad42_;
  std::int16_t possession;    // +0x44 ECapturePossessionStatus
  unsigned char pad46_[0x50 - 0x46];
};

class CR15NetCaptureVolumeCS {
public:
  void SetPossession(SCompactPoolHandle handle, ECapturePossessionStatus status);
  void EmitOnPossessionChanged(SCompactPoolHandle handle) const;

  void *const *vtbl_;
  unsigned char pad08_[0x80 - 0x08];
  CncaGameSpace *space_;              // +0x80
  unsigned char pad88_[0xd0 - 0x88];
  std::uint32_t *sparse_;             // +0xd0: sparse slot -> {dense u16, generation u16}
  unsigned char padd8_[0x100 - 0xd8];
  SCaptureVolumeData *data_;          // +0x100
};

}  // namespace NRadGame
}  // namespace NRadEngine

#pragma GCC visibility push(hidden)
extern unsigned char DAT_02cb195a[];  // nevt delegate_OnPossessionChanged (0xea580f491680c6e0)
#pragma GCC visibility pop

namespace NRadEngine {
namespace NRadGame {

// PC echovr.exe 0x140ccfb20; inlined into its three callers on Quest.
inline void CR15NetCaptureVolumeCS::EmitOnPossessionChanged(SCompactPoolHandle handle) const {
  using ComponentLinkFn = SComponentLink (*)(const CR15NetCaptureVolumeCS *, SCompactPoolHandle);
  CncaGameSpace *space = space_;
  std::uint64_t event = *reinterpret_cast<const std::uint64_t *>(
      reinterpret_cast<std::uintptr_t>(DAT_02cb195a) & ~std::uintptr_t(7));
  SComponentLink actor = reinterpret_cast<ComponentLinkFn>(vtbl_[0x1e0 / sizeof(void *)])(this, handle);
  SComponentLink param = reinterpret_cast<ComponentLinkFn>(vtbl_[0x1e0 / sizeof(void *)])(this, handle);
  space->SendComponentEventGlobal(CSymbol64{event}, SActor{actor.actor}, CSymbol64{param.id}, 1u);
}

void CR15NetCaptureVolumeCS::SetPossession(SCompactPoolHandle handle, ECapturePossessionStatus status) {
  std::uint16_t dense = *reinterpret_cast<const std::uint16_t *>(&sparse_[handle.value & 0xffff]);
  SCaptureVolumeData &data = data_[dense];
  data.possession = status;
  data.flags |= 4;
  EmitOnPossessionChanged(handle);
}

}  // namespace NRadGame
}  // namespace NRadEngine
