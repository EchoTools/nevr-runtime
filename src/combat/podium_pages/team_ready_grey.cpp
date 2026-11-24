// TEAM READY grey (#2242, brief 13 S3): the body of the six functions Cat patched at the DisableButton store of the podium terminal
// script d4653fc2065e8184.dll.
//
// Origin and grade: an UNPROVEN reconstruction (no equivalence checker; no x86 checker and no VS2012 toolchain exist here). Its
// logic is the reconstruction of the six functions at RVAs 0x25510, 0x11F20, 0x149E0, 0x193F0, 0x1B1A0 and 0x1F520 of script
// sha256 89559724aeb56629c723de1c1c41287d4616313e9d4c5df1d382715dd1a91680, image base 0x180000000 (PE, MSVC VS2012 U3). The six
// bodies are instruction-identical except the displacement of their one call to follow_node_chain (RVA 0xA020); this is one body
// entered from six parent node ids (the reconstruction's notes, section 1). The reconstruction is the work of nevr-giveyouup (its
// seat has no GitHub account; credited in the commit body). Its callers (the script's node dispatcher) are not in this tree.
//
// Owner's approval (J543, recorded by nevr-pm; Andrew, 2026-11-24): these six bodies are used unproven. This is a named exception to
// ADR 0050 section 10 for these six bodies only.
//
// THE ONE CHANGE from the reconstruction (ADR 0038 decision 1; ADR 0039 rule 2 for the input): the store of the child's start node
// (the reconstruction's `child->0x10 = 0xD7552910`) takes its value from `pause_allowed` through StartNodeFor. While the PAUSE-allowed
// byte (mailbox +35h) is nonzero the child starts EnableButton (0x9252F6F0), otherwise DisableButton (0xD7552910), as Cat's cave at the
// same store does (fix_rules_pages.py, the six-site cave; read as text at 82ad7ba, he_is_the_cat). Everything else is the
// reconstruction's logic; its literals are named constants (the no-magic-numbers rule), which changes no behaviour.
//
// Equivalent differences from the reconstruction, named (none changes behaviour): the reconstruction's dead `if (idx != -1)` is dropped;
// `ctx+0x58` is read once, not three times (nothing stores to ctx in between); the index is uint32_t, not int (the loop bound is 0x41).
//
// Credit: the greyed-button design and the six sites are he_is_the_cat's (fix_rules_pages.py). The reconstruction is nevr-giveyouup's.
//
// Index row (ADR 0035 rule 3; the tracked index does not exist in this tree, so the row is here):
//   binary: script d4653fc2065e8184.dll, sha256 89559724aeb56629c723de1c1c41287d4616313e9d4c5df1d382715dd1a91680
//   functions: RVAs 0x25510, 0x11F20, 0x149E0, 0x193F0, 0x1B1A0, 0x1F520; their dispatch sites 0x25570 .. 0x1F580 (imm 0xD7552910)
//   origin: our reconstruction from the disassembly (not a PDB); the one change is J543 above
//   people credited: he_is_the_cat (the cave, the sites); nevr-giveyouup by name (the reconstruction)
//   source: this file; the host test that pins it: src/combat/podium_pages/tests/podium_pages_rules_test.cpp (TeamReadyGrey.*)
//
// Included by a binding translation unit inside its own namespace (ADR 0050 section 10): src/runtime/combat/podium_pages.cpp (the
// PC binding) and the host test. Neither the standard headers nor a prelude are included here; the including file includes
// <cstdint> and <cstring> at global scope before the namespace opens. The including file defines the two externs below.

// Defined by the binding: a call to the script module's own follow_node_chain at RVA 0xA020 (the reconstruction's extern "C" callee).
extern "C" std::int64_t follow_node_chain(std::uint8_t* node_entry);
// Defined by the binding: the PAUSE-allowed byte (mailbox +35h), or nullptr for "not allowed". Read at the store only.
extern const volatile std::uint8_t* pause_allowed;

namespace {

// Node ids. DisableButton is the reconstruction's own start node; EnableButton is the one the PAUSE choice picks (Cat's cave).
constexpr std::uint64_t kDisableButtonNode = 0xD7552910ULL;
constexpr std::uint64_t kEnableButtonNode = 0x9252F6F0ULL;
// The wait block's tag, written on every entry, before any branch (meaning unknown in the reconstruction; copied faithfully).
constexpr std::uint64_t kWaitBlockTag = 0x7B363F6A0DA42070ULL;
// follow_node_chain is at RVA 0xA020 of the script module (used by the binding).
constexpr std::uintptr_t kFollowNodeChainRva = 0xA020;

// The entry table of the script context: 0x41 entries of 0xE0 bytes, a free entry has node -1.
constexpr std::uint32_t kEntryCount = 0x41;
constexpr std::uint32_t kEntryStride = 0xE0;
constexpr std::uint32_t kSlotSize = 8;
constexpr std::int64_t kNoChild = -1;        // entry+0x48 before a child is spawned
constexpr std::int64_t kChildFinished = -2;  // entry+0x48 after the child's chain ended
constexpr std::int64_t kFreeEntry = -1;      // entry+0x10 of a free slot
constexpr std::int64_t kUnset = -1;          // the -1 the claim stores in several fields
constexpr std::int32_t kPendingOnSpawn = 1;  // wait+0x00 when the child is spawned
constexpr std::int64_t kSuspend = -1;        // the body's return: suspend (run me again later)
constexpr std::int64_t kContinue = 0;        // the body's return: continue on output 0
// The first 105 bytes of each of the six functions, through the DisableButton store at +0x60 (the six agree; read from the
// script DLL). This 105-byte pin occurs 20 times in the script (a scan of the script DLL): a wrong RVA would land on another node
// that carries the same DisableButton store, not on an unrelated function.
// script DLL). The binding pins its six rows with these bytes, so the pin names the store Cat patched.
constexpr std::uint8_t kPin[] = {
    0x48, 0x89, 0x5c, 0x24, 0x08, 0x57, 0x48, 0x83, 0xec, 0x20, 0x4c, 0x8b,
    0x81, 0xb0, 0x00, 0x00, 0x00, 0x48, 0xb8, 0x70, 0x20, 0xa4, 0x0d, 0x6a,
    0x3f, 0x36, 0x7b, 0x48, 0x8b, 0xf9, 0x49, 0x89, 0x40, 0x08, 0x48, 0x83,
    0x79, 0x48, 0xff, 0x4d, 0x8d, 0x58, 0x10, 0x0f, 0x85, 0xba, 0x00, 0x00,
    0x00, 0x4c, 0x8b, 0x09, 0x33, 0xdb, 0x4d, 0x8b, 0x51, 0x70, 0x8b, 0xd3,
    0x8b, 0xcb, 0x49, 0x8d, 0x42, 0x10, 0x48, 0x83, 0x38, 0xff, 0x0f, 0x84,
    0xf7, 0x00, 0x00, 0x00, 0x48, 0xff, 0xc1, 0xff, 0xc2, 0x48, 0x05, 0xe0,
    0x00, 0x00, 0x00, 0x48, 0x83, 0xf9, 0x41, 0x7c, 0xe5, 0x48, 0x8b, 0xcb,
    0xb8, 0x10, 0x29, 0x55, 0xd7, 0x48, 0x89, 0x41, 0x10,
};

// Offsets of the script context (self+0x00 is the context).
constexpr std::uintptr_t kSelfContext = 0x00;
constexpr std::uintptr_t kCtxGeneration = 0x58;  // the int64 stamp copied into a claimed entry
constexpr std::uintptr_t kCtxData = 0x68;        // pointer to the script's data
constexpr std::uintptr_t kCtxTable = 0x70;       // base of the entry table
constexpr std::uintptr_t kDataArgument = 0x478;  // the argument the wait block is given ([[ctx+0x68]+0x478])

// Offsets of a node entry (0xE0 bytes).
constexpr std::uintptr_t kEntryOwner = 0x08;     // the owner object
constexpr std::uintptr_t kOwnerRefCount = 0x08;  // the owner's int refcount (owner+0x08)
constexpr std::uintptr_t kEntryNode = 0x10;      // the current node id; the DisableButton store site
constexpr std::uintptr_t kEntryScratch = 0x18;
constexpr std::uintptr_t kEntryStamp = 0x20;     // 0x20, 0x28 and 0x30 hold the context's stamp
constexpr std::uintptr_t kEntryStampCopy = 0x28;
constexpr std::uintptr_t kEntryStampOwn = 0x30;
constexpr std::uintptr_t kEntryField38 = 0x38;
constexpr std::uintptr_t kEntryField40 = 0x40;
constexpr std::uintptr_t kEntryChild = 0x48;     // the child index: -1 none, -2 finished
constexpr std::uintptr_t kEntryZeroFirst = 0x68; // 0x68..0xA8 are zeroed when a slot is claimed
constexpr std::uintptr_t kEntryZeroLast = 0xA8;
constexpr std::uintptr_t kEntryWait = 0x78;      // the parent's wait block the child signals
constexpr std::uintptr_t kEntryWaitBlock = 0xB0; // this node's wait block
constexpr std::uintptr_t kEntryInherit = 0xB8;
constexpr std::uintptr_t kEntryC0 = 0xC0;
constexpr std::uintptr_t kEntryArgPointer = 0xC8;
constexpr std::uintptr_t kEntryInheritD0 = 0xD0;
constexpr std::uintptr_t kEntryFlag = 0xD8;      // int32 flag (the spawn writes its low byte as 1)
constexpr std::uintptr_t kEntryIndex = 0xDC;     // the entry's own table index

// Offsets of the wait block.
constexpr std::uintptr_t kWaitPending = 0x00;    // int32 pending count; the parent suspends while it is > 0
constexpr std::uintptr_t kWaitTag = 0x08;
constexpr std::uintptr_t kWaitArgument = 0x10;

// Raw reads and writes of the node records (the reconstruction's field accesses). memcpy, so no aliasing assumption.
template <class T>
inline T Load(const void* base, std::uintptr_t off) {
  T value{};
  std::memcpy(&value, reinterpret_cast<const std::uint8_t*>(reinterpret_cast<std::uintptr_t>(base) + off), sizeof value);
  return value;
}

template <class T>
inline void Store(void* base, std::uintptr_t off, T value) {
  std::memcpy(reinterpret_cast<std::uint8_t*>(reinterpret_cast<std::uintptr_t>(base) + off), &value, sizeof value);
}

// THE CHANGE (see the header): the child's start node. A null byte pointer reads as not allowed, so the stock node runs.
inline std::uint64_t StartNodeFor(const volatile std::uint8_t* allowedByte) {
  const std::uint8_t allowed = allowedByte != nullptr ? *allowedByte : 0;
  return allowed != 0 ? kEnableButtonNode : kDisableButtonNode;
}

}  // namespace

// The reconstruction's function, with its name and its one call. Win64 ABI: self in rcx, result in rax.
// Return: kSuspend (-1) = suspend (run me again later), kContinue (0) = continue on output 0.
std::int64_t script_node_0b1a2557_run_disable_button(std::uint8_t* self) {
  auto* wait = Load<std::uint8_t*>(self, kEntryWaitBlock);  // this node's wait block
  Store<std::uint64_t>(wait, kWaitTag, kWaitBlockTag);      // written on every entry, before any branch

  if (Load<std::int64_t>(self, kEntryChild) == kNoChild) {
    // The inlined allocate_node_slot(ctx, -1): the first free entry of the context's table.
    auto* ctx = Load<std::uint8_t*>(self, kSelfContext);
    auto* table = Load<std::uint8_t*>(ctx, kCtxTable);
    auto* child = static_cast<std::uint8_t*>(nullptr);  // stays null when the table is full (kept hazard, see the commit)
    std::uint32_t idx = 0;
    for (std::uint32_t n = 0; n < kEntryCount; ++n, ++idx) {
      const std::uintptr_t at = static_cast<std::uintptr_t>(n) * kEntryStride;
      if (Load<std::int64_t>(table, at + kEntryNode) == kFreeEntry) {
        child = table + static_cast<std::uintptr_t>(idx) * kEntryStride;
        const auto generation = Load<std::int64_t>(ctx, kCtxGeneration);
        Store<std::int64_t>(child, kEntryStamp, generation);
        Store<std::int64_t>(child, kEntryStampCopy, generation);
        Store<std::int64_t>(child, kEntryField38, 0);
        Store<std::int64_t>(child, kEntryField40, kUnset);
        Store<std::int64_t>(child, kEntryScratch, 0);
        Store<std::int64_t>(child, kEntryChild, kNoChild);
        Store<std::int64_t>(child, kEntryStampOwn, generation);
        for (std::uintptr_t off = kEntryZeroFirst; off <= kEntryZeroLast; off += kSlotSize) {
          Store<std::int64_t>(child, off, 0);
        }
        Store<std::int64_t>(child, kEntryInherit, kUnset);
        Store<std::int64_t>(child, kEntryC0, kUnset);
        Store<std::int64_t>(child, kEntryArgPointer, 0);
        Store<std::int32_t>(child, kEntryFlag, 0);
        Store<std::int64_t>(child, kEntryInheritD0, kUnset);
        Store<std::int32_t>(child, kEntryIndex, static_cast<std::int32_t>(idx));
        break;
      }
    }

    // The DisableButton store of the reconstruction (function+0x60), with THE CHANGE: the start node is chosen by PAUSE. No null check:
    // with a full table this writes to address 0x10, as the original does.
    Store<std::uint64_t>(child, kEntryNode, StartNodeFor(pause_allowed));

    auto* owner = Load<std::uint8_t*>(self, kEntryOwner);
    Store<std::uint8_t*>(child, kEntryOwner, owner);
    Store<std::int32_t>(owner, kOwnerRefCount, Load<std::int32_t>(owner, kOwnerRefCount) + 1);  // owner reference count
    Store<std::uint8_t*>(child, kEntryWait, wait);                                              // the child signals this wait block
    Store<std::int32_t>(wait, kWaitPending, kPendingOnSpawn);
    auto* data = Load<std::uint8_t*>(Load<std::uint8_t*>(self, kSelfContext), kCtxData);
    Store<std::uint64_t>(wait, kWaitArgument, Load<std::uint64_t>(data, kDataArgument));
    Store<std::uint8_t*>(child, kEntryArgPointer, wait + kWaitArgument);
    Store<std::uint8_t>(child, kEntryFlag, 1);  // the low byte only
    Store<std::int64_t>(child, kEntryInheritD0, Load<std::int64_t>(self, kEntryInheritD0));
    Store<std::int64_t>(child, kEntryC0, kUnset);
    Store<std::int64_t>(child, kEntryInherit, Load<std::int64_t>(self, kEntryInherit));

    // The child's index: the signed division of the entry's address by the stride, from the table base (reloaded from self).
    const auto base = static_cast<std::intptr_t>(reinterpret_cast<std::uintptr_t>(
        Load<std::uint8_t*>(Load<std::uint8_t*>(self, kSelfContext), kCtxTable)));
    const auto childAddress = static_cast<std::intptr_t>(reinterpret_cast<std::uintptr_t>(child));
    Store<std::int64_t>(self, kEntryChild, static_cast<std::int64_t>((childAddress - base) / kEntryStride));
  }

  const auto childIdx = Load<std::int64_t>(self, kEntryChild);
  if (childIdx == kNoChild) return kContinue;

  if (childIdx != kChildFinished) {
    auto* child = Load<std::uint8_t*>(Load<std::uint8_t*>(self, kSelfContext), kCtxTable) +
                  static_cast<std::uintptr_t>(childIdx) * kEntryStride;
    follow_node_chain(child);  // the result is ignored, as the original ignores it. Per-call globals (pause_allowed, the follow target)
    // are set by the binding on the game thread, where every node of the graph runs; a re-entry writes the same values.
    if (Load<std::int64_t>(child, kEntryNode) == kFreeEntry) {
      Store<std::int64_t>(self, kEntryChild, kChildFinished);
    }
  }

  // The wait block is reloaded from self after the call, as the original reloads it.
  if (Load<std::int32_t>(Load<std::uint8_t*>(self, kEntryWaitBlock), kWaitPending) > 0) return kSuspend;
  return kContinue;
}
