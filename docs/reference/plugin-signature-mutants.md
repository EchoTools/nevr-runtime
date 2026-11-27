<!-- moved from ADR 0010, lines 344-348 (Q3): Required mutant list for the verifier; looked up when changing the verifier -->
Mutants (AGENTS.md "What a landed commit carries"): drop the root check, drop the status test, compare the EKU by prefix, drop the digest check,
drop the imprint binding, pass `pTime = now`, drop the denylist test, restore the unrestricted fallback, let the 64-file dependency cap fail open
(a 65th dependency is then accepted), compare the late-load path as text instead of its final path (an 8.3 name, a `\\?\` prefix or a trailing dot
or space then loads unchecked), let a late load go by the caller's text after the check, rewrite in an unsigned-allowed run, rewrite a bare name; each makes its row fail.
