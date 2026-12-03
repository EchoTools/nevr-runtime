#!/usr/bin/env bash
# The headset gates' arm64 checks (docs/adr/0046 rule 2; src/quest/combat/headset_gates.h). Run by `just test-quest-combat headset_gates` after the host
# tests. Needs ANDROID_NDK_HOME (NDK r30, for llvm-objdump), qemu-aarch64 and the check inputs `just build-quest-combat-checks` builds (the preset
# combat-checks-arm64, src/quest/combat/check/CMakeLists.txt: this script compiles nothing, ADR 0041 rule 4). Run alone, run
# `just build-quest-combat-checks headset_gates` first, or the script reads the objects of an earlier build. Each stops with its own message
# when what it needs is missing, and NEVR_SKIP_QEMU=1 skips the run (and says so).
#   1. the two entries (src/quest/combat/headset_gates_entry.inc) compiled for arm64 are exactly the expected instructions, in this order;
#   2. each continuation, compiled for arm64 (-O2, as the sentinel is), loads the word the manager publishes with ldar or ldapr (a relaxed load fails);
#   3. the freestanding program src/quest/tests/headset_gates_qemu.cpp, which includes that very text, runs under qemu-aarch64.
# This script reads instructions and relocations; it reads no CFI. The frame sensor (tests/quest, on the built sentinel) is what checks the entries' frame description.
set -euo pipefail
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../../.." && pwd)"
: "${ANDROID_NDK_HOME:?headset_gates.sh: ANDROID_NDK_HOME must name the NDK r30 directory}"
bin="$ANDROID_NDK_HOME/toolchains/llvm/prebuilt/linux-x86_64/bin"
objdump="$bin/llvm-objdump"
[ -x "$objdump" ] || { echo "headset_gates.sh: no NDK tool at $objdump" >&2; exit 1; }
checks="$root/build/combat-checks-arm64"
program="$checks/bin/headset_gates_qemu"
[ -f "$checks/objects/headset_gates_module.path" ] && [ -x "$program" ] || { echo "headset_gates.sh: the check inputs are not built in $checks (just build-quest-combat-checks)" >&2; exit 1; }
object="$(cat "$checks/objects/headset_gates_module.path")"
[ -f "$object" ] || { echo "headset_gates.sh: no object at $object (just build-quest-combat-checks)" >&2; exit 1; }
# Scratch lives under the run root (ORDER.md item 2): the recipe's NEVR_TEST_TMP, or, run alone, a run root this script makes and
# removes at exit (run-root remove, the one sanctioned removal). Nothing else is removed.
rr="$root/build/go-tools/run-root"
own=""
if [ -n "${NEVR_TEST_TMP:-}" ]; then
  scratch="$NEVR_TEST_TMP/headset_gates"
else
  [ -x "$rr" ] || { echo "headset_gates.sh: $rr is not built (just _run-root-tool)" >&2; exit 1; }
  own="$("$rr" make headset-gates)"
  scratch="$own/scratch"
fi
trap 'exit 130' INT
trap 'exit 143' TERM
trap 'if [ -n "$own" ]; then "$rr" remove "$own"; fi' EXIT
mkdir -p "$scratch"
got="$scratch/got"
for entry in nevr_combat_headset_tramp nevr_combat_party_tramp; do
  echo "$entry:" >> "$got"
  "$objdump" -d --disassemble-symbols="$entry" "$program" | sed -n -E 's/^ *[0-9a-f]+: +[0-9a-f]{8} +\t//p' | tr -s ' \t' ' ' >> "$got"
done
want="$scratch/want"
cat > "$want" <<'WANT'
nevr_combat_headset_tramp:
bti c
mov x0, sp
mov x1, x30
b 0x
nevr_combat_party_tramp:
bti c
mov x2, x30
b 0x
WANT
# a branch target is an address: keep the mnemonic and the destination's kind
sed -i -E 's/^(b) 0x[0-9a-f]+.*$/\1 0x/; s/^(b) 0x[0-9a-f]+ <(.*)>$/\1 0x/' "$got"
if ! diff -u "$want" "$got"; then
  echo "FAIL: the compiled entries differ from the expected instruction sequence"
  exit 1
fi
echo "headset_gates: the two entries are exactly the expected instructions"

# The continuations (headset_gates.cpp) read the published next word with __atomic_load_n(..., __ATOMIC_ACQUIRE), and rule 7 of callback_thunk.h
# requires an acquire load of it at every call. Each continuation is checked on its own: the register its first `blr` calls through must have
# been loaded by ldar (or ldapr), not by a plain ldr (the shape #2216 found in an entry that read its word plainly). A relaxed load in either one fails.
for fn in nevr_combat_party_dispatch nevr_combat_headset_dispatch; do
  "$objdump" -d --no-show-raw-insn --disassemble-symbols="$fn" "$object" | python3 -I -c '
import re, sys
fn = sys.argv[1]
lines = [l.split("\t", 1)[1].strip() for l in sys.stdin if re.match(r"^\s+[0-9a-f]+:\s", l)]
for n, ins in enumerate(lines):
    m = re.match(r"blr\s+(x\d+)$", ins)
    if not m:
        continue
    reg = m.group(1)
    for prev in reversed(lines[:n]):
        if re.match(r"(ldar|ldapr)\s+" + reg + r",", prev):
            print(fn + ": the next word reaches " + reg + " by " + prev.split()[0])
            sys.exit(0)
        if re.match(r"(?!cbn?z|tbn?z|cmp|cmn|tst|str|stp|stlr)[a-z0-9.]+\s+" + reg + r",", prev) or re.match(r"ldp\s+(\w+, )?" + reg + r",", prev):
            print("FAIL: " + fn + ": the register the first blr calls through (" + reg + ") was last set by `" + prev + "`, not by ldar/ldapr")
            sys.exit(1)
    print("FAIL: " + fn + ": no instruction sets " + reg + " before its blr")
    sys.exit(1)
print("FAIL: " + fn + " has no blr to follow")
sys.exit(1)
' "$fn" || exit 1
done

if command -v qemu-aarch64 >/dev/null 2>&1; then
  qemu-aarch64 "$program" || { echo "FAIL: headset_gates_qemu"; exit 1; }
elif [ "${NEVR_SKIP_QEMU:-0}" = 1 ]; then
  echo "SKIPPED (NEVR_SKIP_QEMU=1): qemu-aarch64 not found, the entries were not run"
else
  echo "FAIL: qemu-aarch64 not found (NEVR_SKIP_QEMU=1 to skip explicitly)"
  exit 1
fi
