<!-- moved from ADR 0004, lines 84-104 (Q3): assertion lists of callback tests 1 to 5; looked up when writing those tests -->
1. **Compile-time signature checks:** function pointer type, calling convention, return type,
   pointer constness and parameter width; size, alignment and offsets of any game-owned
   structure the callback touches; the shared source compiles for PCVR and arm64 Android.
2. **Fixture-to-declaration checks:** the pinned call-site, relocation and prologue fixture still
   matches the binary identity and expected bytes. Each register mapping and return assertion
   ties to the decoded caller and callee instructions; comparing a declaration with a second
   hand-entered signature does not establish agreement with the binary.
3. **Production-callback harness:** invoke the production callback through the declared Quest
   function-pointer type with bounded synthetic objects and a recorded original-call stub. Assert
   argument values and pointer identity, allowed mutations, call-through count and order, the
   returned value, the error path, ownership rules and that no pointer is retained past its
   proven lifetime.
4. **Lifecycle tests** through the production install and remove interfaces: wrong build ID,
   absent module or import, invalid relocation or prologue, duplicate install, protection
   failure, partial-install rollback, original pointer published before enable, concurrent
   callback entry, unhook and unload order, with code, data and page protections restored.
5. **Frequency and thread checks:** classify call sites and thread assumptions from binary
   evidence first, recording the limits of indirect calls and incomplete graph coverage. A
   deterministic event driver then checks the callback's work and original-call count per
   invocation and exercises interleavings. Its rate is not the game's rate, and an unresolved
   timing assumption that affects safety blocks promotion.
