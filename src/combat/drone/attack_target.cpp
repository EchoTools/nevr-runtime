// AttackTarget  (echovr.exe, VA 0x140CAF9B0 = image base 0x140000000 + RVA 0xCAF9B0, 1806 bytes)
// sha256 of the file read: b6d08277e5846900c81004b64b298df6acba834b69700a640b758bda94a52043
// Status: unproven, J543/J608. Not checked against the original by any checker or emulator.
// Names are inferred from the code; no PDB exists for this module. "AttackTarget" is the name
// from the nevr-pm brief; revault has this function only as fcn.140caf9b0 / FUN_140caf9b0.
// Callee names in comments are revault's labels where they exist (several look mislabelled,
// e.g. CMemBlock_GetSize returning an actor space); the C++ names here are inferred.
// Confidence: medium. Biggest open question: the semantics and exact signatures of the
//   callees (0x140198c40, 0x14011c8a0 "CNodeRef::Lock", vtable slots 0x1a8/0x1c8/0x1e0), and
//   whether the NodeRef local below really is one 0x58-byte object, as the shared stack use suggests.
//
// Source of the read: revault_disassemble (415 instructions) and revault_function (Ghidra
// 12.1.3 raw) for 0x140CAF9B0, saved as AttackTarget.asm / AttackTarget.decomp beside this file.
// Where the listing and the decompile disagree, this body follows the listing (see NOTES.md,
// "Listing over decompile").
//
// Calling convention: Microsoft x64 (rcx = self, edx = index), returns void.

#include <cstdint>
#include <cstddef>
#include <cmath>     // std::sqrt(float) -> sqrtss
#include <intrin.h>   // _InterlockedCompareExchange, MSVC

// ---------------------------------------------------------------------------------------------
// Raw field access. The layouts of the engine objects are not known, so the body addresses
// fields by the byte offset the listing uses. Every offset below appears in the listing.
template <class T> static inline T& at(void* base, std::ptrdiff_t off) {
    return *reinterpret_cast<T*>(static_cast<char*>(base) + off);
}
template <class F> static inline F vfn(void* obj, std::ptrdiff_t slotOff) {
    return *reinterpret_cast<F*>(*reinterpret_cast<char**>(obj) + slotOff);
}

struct Vec3  { float x, y, z; };
struct Quat  { float x, y, z, w; };
// 0x20-byte transform written by 0x140d5fe40 and 0x1403c4470; position read at +0x10.
struct XForm { float rot[4]; float pos[3]; float pad; };
struct Key16 { uint64_t lo, hi; };

// Stack object at rsp+0x50..rsp+0xa8. Callees get its address (rsp+0x50), and the inlined
// resolve block at 0x140cafb75..0x140cafd2b writes its tail (rbp-0x80..rbp-0x60), so it is
// modelled as one object. Offsets checked below.
#pragma pack(push, 1)
struct NodeRef {
    void*             space;      // +0x00 rsp+0x50
    uint64_t          key0;       // +0x08 rsp+0x58
    int64_t           typeKey;    // +0x10 rsp+0x60  (bsearch key)
    uint16_t          idLo;       // +0x18 rsp+0x68
    uint32_t          idMid;      // +0x1a rsp+0x6a  (unaligned)
    uint16_t          idHi;       // +0x1e rsp+0x6e
    uint16_t          slotA;      // +0x20 rsp+0x70
    uint16_t          slotB;      // +0x22 rsp+0x72
    uint32_t          flags;      // +0x24 rsp+0x74
    int64_t           x28;        // +0x28 rsp+0x78
    uint64_t          c30;        // +0x30 rbp-0x80
    int64_t           generation; // +0x38 rbp-0x78
    void*             comp;       // +0x40 rbp-0x70
    uint32_t          slotCache;  // +0x48 rbp-0x68  (low word = slot)
    volatile uint32_t lock;       // +0x4c rbp-0x64
    volatile uint32_t* lockPtr;   // +0x50 rbp-0x60
};
#pragma pack(pop)
static_assert(offsetof(NodeRef, idMid) == 0x1a, "layout");
static_assert(offsetof(NodeRef, slotA) == 0x20, "layout");
static_assert(offsetof(NodeRef, flags) == 0x24, "layout");
static_assert(offsetof(NodeRef, generation) == 0x38, "layout");
static_assert(offsetof(NodeRef, lock) == 0x4c, "layout");
static_assert(sizeof(NodeRef) == 0x58, "layout");

// ---------------------------------------------------------------------------------------------
// Callees (addresses from the listing; signatures inferred from the argument registers).
extern "C" {
void      Fn_140198c40(void* a, void* owner, void* callback, uint32_t id, Vec3* io);   // 0x140198c40
void      Fn_140467be0();                                                              // 0x140467be0, passed as a pointer only
void      GetTargetTransform_140d5fe40(void* sys, XForm* out, uint32_t id);            // 0x140d5fe40
void      GetTransform_1403c4470(void* xformSys, XForm* out, uint32_t handle);         // 0x1403c4470 "get"
void*     ResolveSpace_1400da1c0(void* holder);                                        // 0x1400da1c0 "CMemBlock_GetSize"
void      FindComponentWithRef_140169e30(NodeRef* ref, void* holder, uint64_t id, int64_t m1); // 0x140169e30
void      RefInitialize_14011c680(NodeRef* ref);                                       // 0x14011c680 "CReplicatedVariable::Initialize"
Key16*    ActorSpaceGetTransform_1404eb4c0(void* space, void* scratch, Key16* key);    // 0x1404eb4c0 "CActorSpace::GetTransform"
void*     ActorSpaceFindActor_1404f3570(void* space, uint64_t keyLo);                  // 0x1404f3570 "CActorSpace::FindActor"
void      SortedArraySort_1400d1660(void* arr, uint64_t n, uint8_t* a, uint8_t* b);    // 0x1400d1660 "CSortedArray::Sort"
int       NextActor_140363600(void** actorInOut, uint64_t* keyHi);                     // 0x140363600 "get" (decompile: thunk_FUN_140363420)
void      NodeRefLock_14011c8a0(NodeRef* ref);                                         // 0x14011c8a0 "CNodeRef::Lock"
void      MatrixToQuat_1401e6500(Quat* out, const float* m3x3);                        // 0x1401e6500
void      SetRotation_1402f00a0(void* xformSys, uint32_t handle, const Quat* q);       // 0x1402f00a0
void*     GetClock_1404f3950();                                                        // 0x1404f3950 "get"
void      FireProjectile_140ce2550(void* self, uint32_t index, const Vec3* vel, uint32_t zero); // 0x140ce2550
}

extern Vec3 g_vec_1420a27c0;   // 0x1420a27c0, 12 bytes in unmapped (bss) data: a runtime global

typedef void      (*VGetRef_1e0)(void* sys, uint64_t out[2], uint32_t id);              // vtbl+0x1e0
typedef uint32_t* (*VSlot_1a8)(void* comp, void* out, uint64_t keyHi, uint64_t c30);    // vtbl+0x1a8
typedef int       (*VIsValid_1c8)(void* comp, uint32_t slot);                           // vtbl+0x1c8

// ---------------------------------------------------------------------------------------------
void AttackTarget(void* self, uint32_t index)
{
    // 0x140caf9e2..0x140cafa09: entry = dense[handles[(u16)index].u16] (stride 0x90); inactive -> return
    char* entry = static_cast<char*>(at<void*>(self, 0xf8)) +
                  static_cast<uint64_t>(*reinterpret_cast<uint16_t*>(
                      static_cast<char*>(at<void*>(self, 0xc8)) +
                      static_cast<uint64_t>(index & 0xffff) * 4)) * 0x90;
    if (at<char>(entry, 0x63) == 0)
        return;                                                                // -> 0x140cb0092

    // 0x140cafa0f..0x140cafa51: default vec from the global, then the 0x140198c40 call
    Vec3 dflt;                                                                 // rbp-0x40
    *reinterpret_cast<uint64_t*>(&dflt.x) = *reinterpret_cast<uint64_t*>(&g_vec_1420a27c0.x);
    dflt.z = g_vec_1420a27c0.z;
    void* owner = at<void*>(self, 0x138);
    Fn_140198c40(static_cast<char*>(at<void*>(owner, 0x80)) + 0x170, owner,
                 reinterpret_cast<void*>(&Fn_140467be0), at<uint32_t>(entry, 0x84), &dflt);

    // 0x140cafa56..0x140cafa7c: target transform, then own transform
    XForm targetXf;                                                            // rbp+0x50
    GetTargetTransform_140d5fe40(at<void*>(entry, 0x88), &targetXf, at<uint32_t>(entry, 0x80));
    XForm selfXf;                                                              // rbp+0x30
    GetTransform_1403c4470(at<void*>(self, 0x130), &selfXf, at<uint32_t>(entry, 0x7c));

    // 0x140cafa81..0x140cafaa1: copy own position (first), then target position
    float selfPos[3];                                                          // rsp+0x30
    float aimBase[3];                                                          // rsp+0x40
    selfPos[0] = selfXf.pos[0]; selfPos[1] = selfXf.pos[1]; selfPos[2] = selfXf.pos[2];
    aimBase[0] = targetXf.pos[0]; aimBase[1] = targetXf.pos[1]; aimBase[2] = targetXf.pos[2];

    // 0x140cafaa5..0x140cafac1: holder = sys->+0x80, then sys->vtbl[0x1e0](sys, &id, entry->+0x80)
    void* sys    = at<void*>(entry, 0x88);
    void* holder = at<void*>(sys, 0x80);
    uint64_t refId[2];                                                         // rbp+0x18
    vfn<VGetRef_1e0>(sys, 0x1e0)(sys, refId, at<uint32_t>(entry, 0x80));

    // 0x140cafac7..0x140cafb0b: initialise the NodeRef (comp and lockPtr are left unwritten)
    NodeRef ref;
    ref.typeKey = -1;                                                          // rsp+0x60
    ref.idMid   = 0xffffffffu;                                                 // rsp+0x6a
    ref.idHi    = 0x0000; ref.slotA = 0xffff;                                  // rsp+0x6e dword 0xffff0000
    ref.slotB   = 0;                                                           // rsp+0x72
    ref.x28     = -1;                                                          // rsp+0x78
    ref.c30 = 0xffffffffffffffffull; ref.generation = -1;                      // rbp-0x80 <- [0x1416cd9f0] (all ones)
    ref.slotCache = 0xffff; ref.lock = 0;                                      // rbp-0x68 qword 0xffff
    ref.flags   = 0;                                                           // rsp+0x74

    if (holder == nullptr) {
        // 0x140cafb15..0x140cafb34
        ref.space = nullptr;
        ref.key0 = 0xffffffffffffffffull;
        ref.typeKey = -1;
        ref.idMid = 0xffffffffu;
        ref.idLo = 0xffff;
        goto null_space;                                                       // -> 0x140cafd97
    }

    // 0x140cafb39..0x140cafb62
    ref.space = ResolveSpace_1400da1c0(holder);
    ref.key0  = at<uint64_t>(holder, 0x58);
    *reinterpret_cast<uint64_t*>(&ref.idLo) = refId[0];                        // rsp+0x68 qword
    FindComponentWithRef_140169e30(&ref, holder, refId[0], -1);

    if (ref.space == nullptr)                                                  // 0x140cafb6c
        goto null_space;                                                       // -> 0x140cafd92/0x140cafd97

    if (at<int64_t>(ref.space, 0x2138) == ref.generation)                      // 0x140cafb7e
        goto resolved;                                                         // -> 0x140cafd8c (comp as cached)

    // 0x140cafb8b..0x140cafba3: take the ref's spinlock
    ref.lockPtr = nullptr;
    ref.lockPtr = &ref.lock;
    // Retry not tested (B008 7af): a race residual: the retry runs only when another thread stores the lock between the spin's last read and this compare-exchange, and the host model has no point between those two where a holder can store, so no fake can interleave it.
    do {
        while (ref.lock != 0) { }                                              // 0x140cafb97..0x140cafb9c
    } while (_InterlockedCompareExchange(reinterpret_cast<volatile long*>(&ref.lock),
                                         static_cast<long>(0xffffffff), 0) != 0); // 0x140cafb9e

    // Decision 7, not tested (B008 7af): cannot be reached from the host model: no call sits between the paired checks, so no fake can change the value.
    if (at<int64_t>(ref.space, 0x2138) != ref.generation) {                    // 0x140cafbae
        // 0x140cafbbb..0x140cafbdb
        if (ref.slotA == 0xffff || ref.slotB == 0xffff)
            RefInitialize_14011c680(&ref);

        // 0x140cafbe0..0x140cafc12: build the 16-byte key, optionally through the space transform
        Key16 key;                                                             // rbp-0x50
        key.lo = ref.key0;
        key.hi = *reinterpret_cast<uint64_t*>(&ref.idLo);
        if (ref.flags & 1) {
            unsigned char scratch[88];                                         // rbp+0x70
            Key16* k = ActorSpaceGetTransform_1404eb4c0(ref.space, scratch, &key);
            key = *k;
        }

        // 0x140cafc16..0x140cafc28
        void* actor = ActorSpaceFindActor_1404f3570(ref.space, key.lo);        // [rbp+0x128] = actor
        if (actor == nullptr) {
            ref.comp = nullptr; ref.slotCache = (ref.slotCache & 0xffff0000u) | 0xffff;  // 0x140cafd01
            goto save_generation;
        }

        for (;;) {
            // 0x140cafc30..0x140cafc3f
            int64_t  want = ref.typeKey;
            uint64_t n    = at<uint64_t>(actor, 0x450);
            int      vresult;
            if (n == 0) goto not_found;

            // 0x140cafc45..0x140cafc87: re-sort a dirty array
            if (at<uint8_t>(actor, 0x458) & 1) {
                uint8_t b1 = 0;                                                // rbp+0x110
                uint8_t b2 = 0;                                                // rbp+0x118
                SortedArraySort_1400d1660(at<void*>(actor, 0x420), n, &b1, &b2);
                at<uint32_t>(actor, 0x458) &= 0xfffffffeu;
                n = at<uint64_t>(actor, 0x450);
                if (n == 0) goto not_found;
            }

            // 0x140cafc89..0x140cafcc6: binary search {int64 key; void* value}[n] for want
            {
                char*    arr = static_cast<char*>(at<void*>(actor, 0x420));
                uint64_t lo  = 0;
                uint64_t hi  = n;
                // Decision 15, not tested (B008 7af): cannot be reached from the host model: no call sits between the paired checks, so no fake can change the value.
                if (hi == 0) goto not_found;                                   // 0x140cafc93
                do {
                    uint64_t mid = ((hi - lo) >> 1) + lo;
                    int64_t  k   = *reinterpret_cast<int64_t*>(arr + mid * 16);
                    if (k < want) {
                        lo = mid + 1;                                          // 0x140cafcb8
                    } else if (k <= want) {
                        // 0x140cafd2d..0x140cafd38: found
                        void* comp = *reinterpret_cast<void**>(arr + mid * 16 + 8);
                        if (comp == nullptr) goto not_found;
                        // 0x140cafd3a..0x140cafd4b
                        ref.comp = comp;
                        ref.slotCache = *reinterpret_cast<uint32_t*>(&ref.slotA);   // rsp+0x70 dword
                        if (ref.flags & 3) {
                            // 0x140cafd4d..0x140cafd6d
                            unsigned char out1a8[8];                           // rbp+0x120
                            uint32_t* s = vfn<VSlot_1a8>(comp, 0x1a8)(comp, out1a8, key.hi, ref.c30);
                            ref.slotCache = *s;
                        }
                        if ((~(ref.flags >> 1) & 1) != 0)                      // 0x140cafd71..0x140cafd77
                            goto save_generation;
                        // 0x140cafd79..0x140cafd87: edx still holds slotCache at this call
                        vresult = vfn<VIsValid_1c8>(comp, 0x1c8)(comp, ref.slotCache);
                        goto test_result;                                      // -> 0x140cafcdb
                    } else {
                        hi = mid;                                              // 0x140cafcc0
                    }
                } while (lo < hi);                                             // 0x140cafcc3 (unsigned)
            }

        not_found:
            // 0x140cafcc8..0x140cafcd9
            ref.comp = nullptr;
            ref.slotCache = (ref.slotCache & 0xffff0000u) | 0xffff;
            vresult = static_cast<int>(~(ref.flags >> 1) & 1);
        test_result:
            // 0x140cafcdb..0x140cafcfb
            if (vresult != 0) goto save_generation;
            if (NextActor_140363600(&actor, &key.hi) == 0) goto save_generation;
            if (actor == nullptr) {
                ref.comp = nullptr; ref.slotCache = (ref.slotCache & 0xffff0000u) | 0xffff;  // 0x140cafd01
                goto save_generation;
            }
        }

    save_generation:
        ref.generation = at<int64_t>(ref.space, 0x2138);                       // 0x140cafd0a..0x140cafd16
    }
    // 0x140cafd1a..0x140cafd2b: release the spinlock
    ref.lock = 0;
    ref.lockPtr = nullptr;
    goto resolved;

null_space:
    // 0x140cafd92..0x140cafda2
    ref.generation = -1;
    ref.comp = nullptr;
    ref.slotCache = (ref.slotCache & 0xffff0000u) | 0xffff;

resolved:
    // 0x140cafda6..0x140cafec0: lead the target by half its unit velocity when |v|^2 > 1
    {
        float ax = aimBase[0], ay = aimBase[1], az = aimBase[2];               // 0x140cafeb4 default
        void* comp = ref.comp;                                                 // rdi
        if (ref.space != nullptr && comp != nullptr) {
            VIsValid_1c8 isValid = vfn<VIsValid_1c8>(comp, 0x1c8);             // loaded before Lock
            NodeRefLock_14011c8a0(&ref);
            if (isValid(comp, ref.slotCache) != 0) {
                // 0x140cafde5..0x140cafe5d
                NodeRefLock_14011c8a0(&ref);
                void* c = ref.comp;
                NodeRefLock_14011c8a0(&ref);
                uint16_t row = *reinterpret_cast<uint16_t*>(
                    static_cast<char*>(at<void*>(c, 0xc8)) +
                    static_cast<uint64_t>(static_cast<uint16_t>(ref.slotCache)) * 4);
                char* rec = static_cast<char*>(at<void*>(c, 0xf8)) + static_cast<uint64_t>(row) * 0x1f8;
                Vec3 vel;                                                      // rbp-0x60 (reuses the lockPtr slot)
                *reinterpret_cast<uint64_t*>(&vel.x) = *reinterpret_cast<uint64_t*>(rec + 0x1c4);
                vel.z = *reinterpret_cast<float*>(rec + 0x1cc);
                float lenSq = vel.x * vel.x + vel.y * vel.y;
                lenSq = lenSq + vel.z * vel.z;
                if (lenSq > 1.0f) {
                    // 0x140cafe5f..0x140cafeb2
                    float inv = 1.0f / std::sqrt(lenSq);
                    ax = aimBase[0] + (inv * vel.x) * 0.5f;
                    ay = aimBase[1] + (inv * vel.y) * 0.5f;
                    az = aimBase[2] + (inv * vel.z) * 0.5f;
                }
            }
        }

        // 0x140cafec6..0x140caffaa: forward = normalize(aim - self); right = (fz, 0, -fx);
        //   up = normalize(fy*-fx, fz*fz - (-fx)*fx, -(fz*fy))
        float dx = ax - selfPos[0];
        float dy = ay - selfPos[1];
        float dz = az - selfPos[2];
        float tmpZ = dz;                                                       // rbp-0x38
        selfPos[0] = dx; selfPos[1] = dy; selfPos[2] = tmpZ;                   // rsp+0x30 overwritten
        float lsq = dy * dy + dx * dx;
        lsq = lsq + dz * dz;
        float invF = 1.0f / std::sqrt(lsq);
        float fx = invF * dx;                                                  // xmm9
        float fy = invF * selfPos[1];                                          // xmm7
        float fz = invF * selfPos[2];                                          // xmm6
        float nfx = -fx;                                                       // xorps 0x1416cdf30
        float upx = fy * nfx;
        float upy = fz * fz - nfx * fx;
        float upz = -(fz * fy);                                                // rbp+0x28
        selfPos[0] = upx; selfPos[1] = upy; selfPos[2] = upz;                  // rsp+0x30 overwritten
        float usq = (fy * nfx) * (fy * nfx);
        usq = usq + upy * upy;
        usq = usq + upz * upz;
        float invU = 1.0f / std::sqrt(usq);
        float ux = upx * invU;
        float uy = selfPos[1] * invU;
        float uz = selfPos[2] * invU;

        // 0x140caffc2..0x140cb0022: identity quat, 3x3 basis, matrix -> quat, set own rotation
        Quat q = { 0.0f, 0.0f, 0.0f, 1.0f };                                   // rbp-0x30 <- [0x1416d5a70]
        float m[9];                                                            // rbp-0x10
        m[0] = fz;  m[1] = 0.0f; m[2] = nfx;
        m[3] = ux;  m[4] = uy;   m[5] = uz;
        m[6] = fx;  m[7] = fy;   m[8] = fz;
        MatrixToQuat_1401e6500(&q, m);
        Quat qa = q;                                                           // rbp-0x20
        SetRotation_1402f00a0(at<void*>(self, 0x130), at<uint32_t>(entry, 0x7c), &qa);

        // 0x140cb0027..0x140cb003c: clock = self->+0x80->+0x10, or the global one
        void* clock = at<void*>(at<void*>(self, 0x80), 0x10);
        if (clock == nullptr)
            clock = GetClock_1404f3950();

        // 0x140cb003c..0x140cb0052: accumulate dt into entry->+0x78
        float timer = at<float>(clock, 0x3c) + at<float>(entry, 0x78);
        at<float>(entry, 0x78) = timer;
        if (timer >= at<float>(entry, 0x6c)) {                                 // jc skips on < and on NaN
            // 0x140cb0054..0x140cb008e: fire along forward at entry->+0x74, then reset the timer
            float speed = at<float>(entry, 0x74);
            aimBase[0] = speed * fx;
            aimBase[1] = fy * speed;
            aimBase[2] = fz * speed;
            FireProjectile_140ce2550(self, index, reinterpret_cast<Vec3*>(aimBase), 0);
            at<uint32_t>(entry, 0x78) = 0;
        }
    }
    // 0x140cb0092..0x140cb00bd: epilogue
}
