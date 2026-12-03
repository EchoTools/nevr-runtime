# The toolchain of the combat modules' arm64 checks (CMakePresets.json beside this file, ADR 0041 rule 2): the pinned NDK's
# (tools/ndk.pin, ANDROID_NDK_HOME) clang++ for aarch64-linux-android26, with no flag of the NDK's android.toolchain.cmake. The checks
# pin exact instruction sequences, so each target in CMakeLists.txt names every flag it is compiled with, as the sentinel compiles the
# module (-O2) or as the freestanding qemu programs need (-O1, -static -nostdlib). The NDK's revision is checked by
# src/quest/cmake/ndk_check.cmake, which CMakeLists.txt includes.
set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR aarch64)

if("$ENV{ANDROID_NDK_HOME}" STREQUAL "")
  message(FATAL_ERROR "combat-checks-arm64: ANDROID_NDK_HOME is not set; it must name the NDK r30 directory (`just toolchain-ndk` installs it)")
endif()
set(CMAKE_ANDROID_NDK "$ENV{ANDROID_NDK_HOME}")
set(NEVR_NDK_BIN "${CMAKE_ANDROID_NDK}/toolchains/llvm/prebuilt/linux-x86_64/bin")

set(CMAKE_CXX_COMPILER "${NEVR_NDK_BIN}/aarch64-linux-android26-clang++")
set(CMAKE_AR "${NEVR_NDK_BIN}/llvm-ar" CACHE FILEPATH "the NDK's archiver")
set(CMAKE_RANLIB "${NEVR_NDK_BIN}/llvm-ranlib" CACHE FILEPATH "the NDK's ranlib")
set(CMAKE_NM "${NEVR_NDK_BIN}/llvm-nm" CACHE FILEPATH "the NDK's nm")
set(CMAKE_OBJCOPY "${NEVR_NDK_BIN}/llvm-objcopy" CACHE FILEPATH "the NDK's objcopy")
set(CMAKE_OBJDUMP "${NEVR_NDK_BIN}/llvm-objdump" CACHE FILEPATH "the NDK's objdump")
set(CMAKE_STRIP "${NEVR_NDK_BIN}/llvm-strip" CACHE FILEPATH "the NDK's strip")
set(CMAKE_LINKER "${NEVR_NDK_BIN}/ld.lld" CACHE FILEPATH "the NDK's linker")
