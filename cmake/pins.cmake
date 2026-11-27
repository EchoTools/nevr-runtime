# Pinned inputs of the Quest APK construction tool (tools/cmd/quest-apk, package tools/internal/questpins).
#
# The file is read by the tool, not by CMake. Each pin is one line, set(NEVR_PIN_<NAME>_SHA256 "<64 lowercase hex>"), and
# the tool refuses any other line: a comment or a blank line is the only other thing allowed here.
#
# A construction input is checked against its pin before anything is written, and the tool names the pin and both
# sha256 values when it refuses. The inputs are supplied by the user as paths; nothing here is fetched.
#
# REFERENCE_10_30_APK: the 10-30 reference combat APK, Echo_Combat_port_4987566.apk, the base the composition reads.
set(NEVR_PIN_REFERENCE_10_30_APK_SHA256 "d0b51a014647643a30469ed318968b17374f39286b7d9ded5723f39299eedb48")
# WAVE2_BASE: the wave-2 base, wave2-base-unsigned.apk; the composition starts from it, META-INF dropped.
set(NEVR_PIN_WAVE2_BASE_SHA256 "be30121cd6d45d62b26058d04b94941ebb143d80d5f92df81517b57a4d4287e1")
# RELEASE_DELTA_C32EC08C5D: the release APK delta, apk_delta_c32ec08c5d.zip: 188 entries, 145 present in the wave-2 base
# (139 byte-identical), 43 added.
set(NEVR_PIN_RELEASE_DELTA_C32EC08C5D_SHA256 "4d499b127f6fb2fc02ba8109f3e676714356c06f2fa875fca4c939721b218031")
# LIBVRAPI_WAVE2: the wave-2 runtime libvrapi.so (the 13-module runtime the base keeps), lib/arm64-v8a/libvrapi.so.
set(NEVR_PIN_LIBVRAPI_WAVE2_SHA256 "1212fcea7837111d7ae8ea835f64399f479a50cde89a0f44a003caedae12466a")
# REFERENCE_CONSTRUCTION: the output of `quest-apk compose` on WAVE2_BASE and RELEASE_DELTA_C32EC08C5D (stored entries, the fixed
# time, META-INF dropped): 717 entries, equal in every entry CRC to the composed base of the observe build, and after the repo's
# rename equal to final1116/base-prepared.apk in 712 of 717 entries. The other five (assets/afk_default_on.txt and four script
# libraries) are outputs of an earlier build, not of these inputs; this pin does not claim them.
set(NEVR_PIN_REFERENCE_CONSTRUCTION_SHA256 "e4bb91559ec447f2b29e0d0e87a9bec1ed6bff20074844893badb903efeea9fd")
