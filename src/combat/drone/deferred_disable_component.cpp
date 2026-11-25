// Component_Disable  (echovr.exe, VA 0x1409cb780 (RVA 0x9CB780), 93 bytes)
// sha256 of the file read: b6d08277e5846900c81004b64b298df6acba834b69700a640b758bda94a52043
// Status: unproven, J543/J608. Not checked against the original by any checker or emulator.
// Names are inferred from the code; no PDB exists for this module.
// Confidence: high. Biggest open question: the uninitialised high dword of the 24-byte PMF copy (+0x14) reaches the queue entry; does any consumer read it?
//
// What it does: defers a call of this->vfunc[0x208/8](a, b) through
// CDeferredMethodQueue::Add (0x140198b20) on the queue at *(this+0x80)+0x170.
// Same queue and record layout as Component_Enable (0x140160070), which inlines Add.
// The target 0x1402b1e0c is a vcall thunk (MOV RAX,[RCX]; JMP [RAX+0x208]);
// revault names it "deallocation", which the code does not support.

#include <cstdint>

struct RadMemberFnPtr {
    void*   fn;     // +0x00
    int32_t mdisp;  // +0x08
    int32_t pdisp;  // +0x0c
    int32_t vdisp;  // +0x10
    int32_t pad;    // +0x14, never written
};

extern "C" void VCall_0x208(void* self, uint32_t a, uint16_t b); // 0x1402b1e0c
extern "C" void CDeferredMethodQueue_Add(void* queue, void* target, const RadMemberFnPtr* method,
                                         uint32_t a, uint16_t b); // 0x140198b20

void Component_Disable(char* self, uint32_t a, uint16_t b)
{
    // 0x1409cb784-0x1409cb7b0: PMF {fn=0x1402b1e0c, mdisp=0, pdisp=0, vdisp=0} built at [RSP+0x30].
    RadMemberFnPtr tmp;
    tmp.fn = reinterpret_cast<void*>(&VCall_0x208);
    tmp.mdisp = 0;
    tmp.pdisp = 0;
    tmp.vdisp = 0;
    // 0x1409cb7ab-0x1409cb7cd: copied whole (24 bytes, pad included) to the aligned [RSP+0x50].
    RadMemberFnPtr method = tmp;

    // 0x1409cb7b4-0x1409cb7d3: Add(*(self+0x80)+0x170, self, &method, a, b); arg5 b goes on the stack as a word.
    CDeferredMethodQueue_Add(*reinterpret_cast<char**>(self + 0x80) + 0x170, self, &method, a, b);
    // 0x1409cb7d8-0x1409cb7dc: epilogue.
}
