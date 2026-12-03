# The combat modules' arm64 check inputs (docs/adr/0046 rule 2; ADR 0041 rule 1): the module objects and the freestanding qemu programs
# that src/quest/combat/check/<module>.sh disassembles and runs. Configured and built by `just build-quest-combat-checks` with the
# preset combat-checks-arm64 (CMakePresets.json beside this file), never by the Quest preset: the checks pin exact instruction
# sequences, so every flag is named here and the NDK's android.toolchain.cmake adds none (ndk-aarch64.toolchain.cmake).
#
# Outputs in the build directory (build/combat-checks-arm64):
#   bin/<name>_qemu            the freestanding programs (src/quest/tests/<name>_qemu.cpp), -O1 -static -nostdlib, run under qemu-aarch64;
#   objects/<target>.path      the path of the one object each check object library compiles (file(GENERATE), so a script reads
#                              no CMake-internal layout).
cmake_minimum_required(VERSION 3.23)
project(nevr_combat_arm64_checks LANGUAGES CXX)

get_filename_component(NEVR_CHECK_REPO_ROOT "${CMAKE_CURRENT_LIST_DIR}/../../../.." ABSOLUTE)
include("${NEVR_CHECK_REPO_ROOT}/src/quest/cmake/ndk_check.cmake")

set(NEVR_CHECK_WARNINGS -Wall -Wextra -Werror)
# The freestanding programs and the entry object: no exceptions, no RTTI, no stack protector (no libc to provide its guard).
set(NEVR_CHECK_FREESTANDING -O1 -fno-exceptions -fno-rtti -fno-stack-protector ${NEVR_CHECK_WARNINGS})
# A module as the sentinel compiles it: -O2, no exceptions, hidden visibility.
set(NEVR_CHECK_MODULE -std=c++23 -O2 -fno-exceptions -fvisibility=hidden ${NEVR_CHECK_WARNINGS})

# One object library holding one source; objects/<name>.path names its object.
function(nevr_check_object name source)
  add_library(${name} OBJECT "${source}")
  target_compile_options(${name} PRIVATE ${ARGN})
  file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/objects/${name}.path" CONTENT "$<TARGET_OBJECTS:${name}>\n")
endfunction()

# A module object: the module's translation unit, as the sentinel compiles it.
function(nevr_check_module name)
  nevr_check_object(${name}_module "${NEVR_CHECK_REPO_ROOT}/src/quest/combat/${name}.cpp" ${NEVR_CHECK_MODULE})
  target_include_directories(${name}_module PRIVATE "${NEVR_CHECK_REPO_ROOT}/src" "${NEVR_CHECK_REPO_ROOT}/src/quest/sentinel"
    "${NEVR_CHECK_REPO_ROOT}/sdk/include")
endfunction()

# A freestanding program run under qemu-aarch64 (no libc: the NDK's static bionic does not start under qemu-user).
function(nevr_check_qemu name)
  add_executable(${name} "${NEVR_CHECK_REPO_ROOT}/src/quest/tests/${name}.cpp")
  target_compile_options(${name} PRIVATE ${NEVR_CHECK_FREESTANDING})
  target_include_directories(${name} PRIVATE "${NEVR_CHECK_REPO_ROOT}/src")
  target_link_options(${name} PRIVATE -static -nostdlib -fuse-ld=lld)
  set_target_properties(${name} PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
endfunction()

nevr_check_module(dronemuzzle)
nevr_check_module(headset_gates)
nevr_check_module(powerboost)
nevr_check_qemu(dronemuzzle_qemu)
nevr_check_qemu(headset_gates_qemu)
nevr_check_qemu(pb_thunk_qemu)
# POWER BOOST's entry as an object, relocations unresolved, so its listing names the words it reads (check/powerboost.sh, step 1).
nevr_check_object(pb_thunk_entry "${NEVR_CHECK_REPO_ROOT}/src/quest/tests/pb_thunk_qemu.cpp" ${NEVR_CHECK_FREESTANDING})
target_include_directories(pb_thunk_entry PRIVATE "${NEVR_CHECK_REPO_ROOT}/src")
