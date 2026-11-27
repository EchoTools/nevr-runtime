<!-- moved from ADR 0019, lines 291-303 (Q3): SwapWord operation spec: preconditions, failure, unhook, thread safety -->
**(ii) Data-word swap (new).** Operation: `SwapWord(module, slot_vaddr, expected_word, new_word, &original)`. For a
pointer-sized word no relocation names: a vtable entry, or a function pointer in `.data.rel.ro`.

- *Preconditions.* Build ID pin. The slot lies in a writable segment, RELRO included (the same protection rule as the GOT
  writer, `got_hook.h:36-38`). Aligned to pointer size. The current value equals `expected_word` under the lock.
  `new_word` is an address in an executable mapping (the existing plausibility rule, `OriginalImplausible`). No other
  owner of the address.
- *Failure policy.* Loud, one line per outcome. If the store landed and the protection restore failed, the slot is
  marked poisoned in the registry, as `kSlotPoisoned` does for the GOT backend (`got_hook.h:43-48`, `:107`).
- *Unhook.* Compare-and-swap back to `original`.
- *Thread safety.* The word is pointer-sized and aligned, so a reader sees the old or the new value, never a mix. The
  handler is published before the store. Readers take no lock; the host's lock serialises writers only.


<!-- moved from ADR 0019, lines 304-313 (Q3): CheckedWrite operation spec: scope, preconditions, sequence, failure -->
**(iii) Checked data write (new).** Operation: `CheckedWrite(addr, expected_bytes, new_bytes, len)`.

- *Scope.* Data only. The operation refuses any range in an executable mapping. Code patching is a different operation
  with its own prologue rule (AGENTS.md:984: binary patches require prologue validation), and is not in v1.
- *Preconditions.* Build ID pin; the range inside one writable mapping; `len` at most 64 bytes (a proposal, to be
  tuned in slice 3); the current bytes equal `expected_bytes` under the lock.
- *Sequence.* Compare, change protection (from `/proc/self/maps`, RELRO fallback, as the GOT writer does), write, read back
  and compare, restore protection. A read-back mismatch restores the original bytes and logs.
- *Failure policy.* Loud. If the write landed and the restore failed, poisoned, as in (ii).
