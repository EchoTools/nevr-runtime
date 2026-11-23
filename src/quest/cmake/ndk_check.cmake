# The NDK check of the Quest build (src/quest/CMakeLists.txt includes this file after project(), before any target).
#
# The NDK the Quest build compiles with is the one tools/ndk.pin pins (`just toolchain-ndk` installs it). Three checks, each refusing
# with the consequence it prevents:
#   1. the NDK the toolchain loaded (CMAKE_ANDROID_NDK) reports the pinned Pkg.Revision in its source.properties;
#   2. that NDK is the one ANDROID_NDK_HOME names;
#   3. the build tree holds no tool of another NDK. CMake keeps the archiver, linker and the other binutils it found at a tree's first
#      configure in CMakeCache.txt and does not look again, so a tree configured with another NDK keeps linking with that NDK's tools
#      under this NDK's compiler. Every tree carries those entries, including a tree configured before this check existed, so a tree
#      with a tool outside the NDK is refused whatever it recorded.
# The game's r21b (tools/game_ndk.pin) is not this build's NDK: combat_libs names its own toolchain file.
#
# Also callable as a script, for tools/tests/test_android_workflow.py:
#   ANDROID_NDK_HOME=<ndk> cmake -DCMAKE_ANDROID_NDK=<ndk> [-DCMAKE_AR=<tool> ...] -P src/quest/cmake/ndk_check.cmake

get_filename_component(NEVR_NDK_REPO_ROOT "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
set(NEVR_NDK_PIN_FILE "${NEVR_NDK_REPO_ROOT}/tools/ndk.pin")
if(NOT EXISTS "${NEVR_NDK_PIN_FILE}")
  message(FATAL_ERROR "nevr_quest: ${NEVR_NDK_PIN_FILE} is missing, so the Quest build cannot tell which Android NDK it must use. "
    "Restore tools/ndk.pin from the repository: without it no NDK is checked and the build would not match a release.")
endif()
file(READ "${NEVR_NDK_PIN_FILE}" NEVR_NDK_PIN_TEXT)
string(PREPEND NEVR_NDK_PIN_TEXT "\n")
foreach(NEVR_NDK_PIN_KEY IN ITEMS NDK_RELEASE NDK_REVISION)
  if(NOT NEVR_NDK_PIN_TEXT MATCHES "\n${NEVR_NDK_PIN_KEY}=([^\r\n]+)")
    message(FATAL_ERROR "nevr_quest: ${NEVR_NDK_PIN_FILE} names no ${NEVR_NDK_PIN_KEY}, so the Quest build cannot check its NDK. "
      "Restore the key in tools/ndk.pin; without it the build would not be checked against the pinned NDK.")
  endif()
  set(NEVR_NDK_PIN_${NEVR_NDK_PIN_KEY} "${CMAKE_MATCH_1}")
endforeach()

set(NEVR_NDK_PROPERTIES "${CMAKE_ANDROID_NDK}/source.properties")
if(NOT EXISTS "${NEVR_NDK_PROPERTIES}")
  message(FATAL_ERROR "nevr_quest: the NDK ${CMAKE_ANDROID_NDK} has no source.properties, so its revision is unknown and "
    "the build would not be checked against the pinned ${NEVR_NDK_PIN_NDK_RELEASE} (${NEVR_NDK_PIN_NDK_REVISION} in tools/ndk.pin). "
    "Set ANDROID_NDK_HOME to the ${NEVR_NDK_PIN_NDK_RELEASE} directory (`just toolchain-ndk` installs it).")
endif()
file(READ "${NEVR_NDK_PROPERTIES}" NEVR_NDK_PROPERTIES_TEXT)
string(PREPEND NEVR_NDK_PROPERTIES_TEXT "\n")
if(NOT NEVR_NDK_PROPERTIES_TEXT MATCHES "\nPkg\\.Revision[ \t]*=[ \t]*([^ \t\r\n]+)")
  message(FATAL_ERROR "nevr_quest: ${NEVR_NDK_PROPERTIES} has no Pkg.Revision, so the NDK is not the pinned ${NEVR_NDK_PIN_NDK_REVISION} "
    "(tools/ndk.pin). Set ANDROID_NDK_HOME to the ${NEVR_NDK_PIN_NDK_RELEASE} directory (`just toolchain-ndk` installs it).")
endif()
set(NEVR_NDK_REVISION "${CMAKE_MATCH_1}")
if(NOT NEVR_NDK_REVISION STREQUAL NEVR_NDK_PIN_NDK_REVISION)
  message(FATAL_ERROR "nevr_quest: the NDK ${CMAKE_ANDROID_NDK} is ${NEVR_NDK_REVISION}, but tools/ndk.pin pins "
    "${NEVR_NDK_PIN_NDK_RELEASE} (${NEVR_NDK_PIN_NDK_REVISION}). The build would compile with a compiler the release is not verified "
    "with. Set ANDROID_NDK_HOME to the ${NEVR_NDK_PIN_NDK_RELEASE} directory (`just toolchain-ndk` installs it).")
endif()

if("$ENV{ANDROID_NDK_HOME}" STREQUAL "")
  message(FATAL_ERROR "nevr_quest: ANDROID_NDK_HOME is not set, so the NDK this build uses cannot be compared with the one it names. "
    "Set ANDROID_NDK_HOME to the ${NEVR_NDK_PIN_NDK_RELEASE} directory (`just toolchain-ndk` installs it).")
endif()
file(REAL_PATH "${CMAKE_ANDROID_NDK}" NEVR_NDK_TOOLCHAIN_PATH)
file(REAL_PATH "$ENV{ANDROID_NDK_HOME}" NEVR_NDK_ENV_PATH)
if(NOT NEVR_NDK_TOOLCHAIN_PATH STREQUAL NEVR_NDK_ENV_PATH)
  message(FATAL_ERROR "nevr_quest: the toolchain loaded NDK ${NEVR_NDK_TOOLCHAIN_PATH}, not ANDROID_NDK_HOME (${NEVR_NDK_ENV_PATH}). "
    "The build would not use the NDK it names. Set ANDROID_NDK_HOME to the ${NEVR_NDK_PIN_NDK_RELEASE} directory, and delete the build tree.")
endif()

# A tool this tree holds that is not under the NDK in use: the tree was configured with another NDK.
foreach(NEVR_NDK_TOOL_VAR IN ITEMS CMAKE_AR CMAKE_C_COMPILER_AR CMAKE_CXX_COMPILER_AR CMAKE_RANLIB CMAKE_LINKER CMAKE_STRIP
    CMAKE_NM CMAKE_OBJCOPY CMAKE_C_COMPILER CMAKE_CXX_COMPILER)
  set(NEVR_NDK_TOOL "${${NEVR_NDK_TOOL_VAR}}")
  if(NEVR_NDK_TOOL STREQUAL "" OR NEVR_NDK_TOOL MATCHES "-NOTFOUND$")
    continue()
  endif()
  set(NEVR_NDK_TOOL_REAL "${NEVR_NDK_TOOL}")
  if(EXISTS "${NEVR_NDK_TOOL}")
    file(REAL_PATH "${NEVR_NDK_TOOL}" NEVR_NDK_TOOL_REAL)
  endif()
  set(NEVR_NDK_TOOL_IN_NDK FALSE)
  foreach(NEVR_NDK_ROOT IN ITEMS "${CMAKE_ANDROID_NDK}" "${NEVR_NDK_TOOLCHAIN_PATH}")
    foreach(NEVR_NDK_CANDIDATE IN ITEMS "${NEVR_NDK_TOOL}" "${NEVR_NDK_TOOL_REAL}")
      string(FIND "${NEVR_NDK_CANDIDATE}" "${NEVR_NDK_ROOT}/" NEVR_NDK_AT)
      if(NEVR_NDK_AT EQUAL 0)
        set(NEVR_NDK_TOOL_IN_NDK TRUE)
      endif()
    endforeach()
  endforeach()
  if(NOT NEVR_NDK_TOOL_IN_NDK)
    # The other NDK is the part of the tool's path before its toolchains/ directory; a tool outside any NDK names its own path.
    string(REGEX REPLACE "/toolchains/.*$" "" NEVR_NDK_OTHER "${NEVR_NDK_TOOL}")
    message(FATAL_ERROR "nevr_quest: this build tree (${CMAKE_BINARY_DIR}) was configured with another NDK: ${NEVR_NDK_TOOL_VAR} is "
      "${NEVR_NDK_TOOL}, which is not under the NDK this configure uses (${CMAKE_ANDROID_NDK}). Its link and archive steps would run "
      "${NEVR_NDK_OTHER}'s tools under ${CMAKE_ANDROID_NDK}'s compiler, and the build would fail deep in clang or link a mixed library. "
      "Delete this build tree (build/android-arm64 or build/android-dev), or set ANDROID_NDK_HOME back to ${NEVR_NDK_OTHER}.")
  endif()
endforeach()

message(STATUS "nevr_quest: NDK ${NEVR_NDK_REVISION} (${NEVR_NDK_PIN_NDK_RELEASE}, pinned by tools/ndk.pin) at ${CMAKE_ANDROID_NDK}")
