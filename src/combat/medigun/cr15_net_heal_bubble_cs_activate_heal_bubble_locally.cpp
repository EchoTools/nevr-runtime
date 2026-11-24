// Provenance: nevr-giveyouup at 321a9e7d23, src/reconstruction/r15/cr15_net_heal_bubble_cs_activate_heal_bubble_locally.cpp (Quest 0x225973c, PC twin 0x140ca5930).
// Grade: ACCEPT, proven (check-source masked 0.987, strict 0.961; see the source header below). Ruling: nevr-pm J420 standing ruling.
// The text below is the source's, unedited.
// NRadEngine::NRadGame::CR15NetHealBubbleCS::ActivateHealBubbleLocally
// Quest libr15.so VA 0x225973c (file vaddr 0x215973c, exported as
// _ZN10NRadEngine8NRadGame19CR15NetHealBubbleCS25ActivateHealBubbleLocallyENS_18SCompactPoolHandleE); ReVault binary 576.
// Proven by bulkworker 1+6fb7f50f65fd check-source on 2026-11-23: equivalence check ACCEPT (masked 0.987, strict 0.961; 76 vs 76 instructions).
// PC twin: echovr.exe 0x140ca5930 (fcn.140ca5930, 444 B). Twin confidence: high. The Quest symbol is the exact exported
// name, and the PC function has the same shape (0x6c0-byte CI record, words at +0x50/+0x54 set to 0 / 1, event
// DAT_032aaec4 = 0x7bc73b1ce0f910b6 sent with ComponentID(handle), transform position copied to +0x668/+0x670).
// Names from the later PC PDB (r15-symbols.txt S_GPROC32 ActivateHealBubbleLocally): this, hhealbubble, hxf, ci.
// Field names from the 2018 PDB: SR15NetHealBubbleCI::status (EEffectStatus, eActive = 1; IsBubbleActive 0x2258924 reads
// it at +0x54) and CLocalComponentHandle<T> {compsys, comp, SPad<4> pad_}. +0x50 is a float timer: UpdateActiveHealBubble
// (0x22572cc) loads it with ldr s0 and compares it with the float at +0x4c; named currenttimer after the 2018 field.
// Typing it float keeps the two stores scalar (mov x9, #0x100000000; str x9): as uint32 clang SLP-vectorises them into a
// constant-pool <2 x i32> load. The handle constructor zeroes pad_ byte-wise in its own body (SPad's definition is not in
// any PDB); LoopIdiom turns that into a memset that MemCpyOpt extends over comp.generation, giving the original's
// strh 0xffff / stur wzr [+0xa] / strh wzr [+0xe]. The PC writes the same bytes (0xffff dword, then u8/u16/u8 zeroes).
#include <cstdint>
#include <cstddef>
#include <cstring>

namespace NRadEngine {

struct CSymbol64 {
    int64_t value;
};

struct SActor {
    int16_t index;
    uint16_t generation;
    uint32_t uid;
};

struct SCompactPoolHandle {
    uint16_t index;
    uint16_t generation;
};

struct SComponentID {
    SActor actor;
    CSymbol64 type;
};

struct C3Vector {
    float x, y, z;
};

struct CTransformQ {
    float rotation[4];
    C3Vector position;
    float pad;
};

template <unsigned long long N>
struct SPad {
    uint8_t bytes[N];
};

class CncaGameSpaceMT {
};

class CncaGameSpace : public CncaGameSpaceMT {
public:
    void SendComponentEventGlobal(CSymbol64 event, SActor actor, CSymbol64 component, unsigned int flags);
};

class CComponentSystem {
public:
    virtual void v00(); virtual void v01(); virtual void v02(); virtual void v03();
    virtual void v04(); virtual void v05(); virtual void v06(); virtual void v07();
    virtual void v08(); virtual void v09(); virtual void v10(); virtual void v11();
    virtual void v12(); virtual void v13(); virtual void v14(); virtual void v15();
    virtual void v16(); virtual void v17(); virtual void v18(); virtual void v19();
    virtual void v20(); virtual void v21(); virtual void v22(); virtual void v23();
    virtual void v24(); virtual void v25(); virtual void v26(); virtual void v27();
    virtual void v28(); virtual void v29(); virtual void v30(); virtual void v31();
    virtual void v32(); virtual void v33(); virtual void v34(); virtual void v35();
    virtual void v36(); virtual void v37(); virtual void v38(); virtual void v39();
    virtual void v40(); virtual void v41(); virtual void v42(); virtual void v43();
    virtual void v44(); virtual void v45(); virtual void v46(); virtual void v47();
    virtual void v48(); virtual void v49(); virtual void v50(); virtual void v51();
    virtual void v52(); virtual void v53(); virtual void v54(); virtual void v55();
    virtual void v56(); virtual void v57();
    virtual int IsComponentValid(SCompactPoolHandle handle) const;
    virtual void ComponentGUID();
    virtual SComponentID ComponentID(SCompactPoolHandle handle) const;
    virtual SActor ComponentOwner(SCompactPoolHandle handle) const;
};

class CTransformCS : public CComponentSystem {
public:
    CTransformQ ComputeLocalToWorldTransfQ(SCompactPoolHandle handle) const;
};

template <typename T>
class CLocalComponentHandle {
public:
    CLocalComponentHandle() : compsys(nullptr), comp{0xffff, 0} { for (unsigned i = 0; i < sizeof(pad_.bytes); ++i) pad_.bytes[i] = 0; }

    void Find(CncaGameSpaceMT* gs, SActor actor, CSymbol64 name);

    T* Component() const { return compsys; }
    bool Valid() const { return compsys != nullptr && compsys->IsComponentValid(comp); }

    T* compsys;
    SCompactPoolHandle comp;
    SPad<4> pad_;
};

namespace NRadGame {

struct SR15NetHealBubbleCI {
    uint8_t pad000[0x50];
    float currenttimer;
    int32_t status;
    uint8_t pad058[0x668 - 0x58];
    C3Vector position;
    uint8_t pad674[0x6c0 - 0x674];
};

struct SHandleSlot {
    uint16_t index;
    uint16_t pad;
};

class CR15NetHealBubbleCS : public CComponentSystem {
public:
    enum { eInactive = 0, eActive = 1 };

    void ActivateHealBubbleLocally(SCompactPoolHandle hhealbubble);

    uint8_t pad008[0x80 - 0x08];
    CncaGameSpace* m_gameSpace;
    uint8_t pad088[0xc8 - 0x88];
    SHandleSlot* m_handleMap;
    uint8_t pad0d0[0xf8 - 0xd0];
    SR15NetHealBubbleCI* m_components;
};

}  // namespace NRadGame
}  // namespace NRadEngine

#pragma GCC visibility push(hidden)
extern const char DAT_032aaec4[];
#pragma GCC visibility pop

namespace NRadEngine {
namespace NRadGame {

static inline CSymbol64 Symbol(const char* p)
{
    return *reinterpret_cast<const CSymbol64*>(reinterpret_cast<uintptr_t>(p) & ~static_cast<uintptr_t>(7));
}

void CR15NetHealBubbleCS::ActivateHealBubbleLocally(SCompactPoolHandle hhealbubble)
{
    SR15NetHealBubbleCI& ci = m_components[m_handleMap[hhealbubble.index].index];
    ci.currenttimer = 0.0f;
    ci.status = eActive;
    m_gameSpace->SendComponentEventGlobal(Symbol(DAT_032aaec4), ComponentID(hhealbubble).actor,
                                          ComponentID(hhealbubble).type, 1);

    CLocalComponentHandle<CTransformCS> hxf;
    hxf.Find(m_gameSpace, ComponentOwner(hhealbubble), CSymbol64{-1});
    if (hxf.Valid()) {
        ci.position = hxf.Component()->ComputeLocalToWorldTransfQ(hxf.comp).position;
    }
}

}  // namespace NRadGame
}  // namespace NRadEngine
