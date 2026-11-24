# The combat core (docs/adr/0050-combat-message-schema.md section 10; docs/quest/combat/combat_host.md). Its code is header-only or
# built into the target that uses it, except the PC edge of its port, which is the library below; this file also picks up the core's
# tests, so a new combat test touches no shared CMake file.
#
# nevr_combat: the PC edge of the port (combat_host_windows.cpp). It uses the plugin ABI's broadcast calls and the SDK, and calls
# Log() (core/logging.h) without linking nevr_core: the final link supplies it (nevr_runtime links nevr_core, and lists nevr_combat
# before it, because a static library resolves its undefined symbols from libraries that come after it; a test defines Log() itself).
# It includes no runtime header: nevr_runtime links it, never the reverse. Nothing calls it yet (the cutover seams do).
add_library(nevr_combat STATIC combat_host_windows.cpp)
target_include_directories(nevr_combat PUBLIC "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(nevr_combat PUBLIC nevr::plugin_sdk)

#
# A test is a fragment, `<stem>_test.cmake`, in `src/combat/tests/` or in `src/combat/<component>/tests/`. It defines its target and
# appends the target's name to the global property NEVR_COMBAT_TESTS. The configure writes the names to
# `<build dir>/combat_tests.list`, one per line, and `just test-auth-unit` builds and runs each binary the list names.
if(BUILD_TESTING)
  find_package(GTest QUIET)
  if(GTest_FOUND)
    include(GoogleTest)
    file(GLOB _combat_fragments CONFIGURE_DEPENDS
      "${CMAKE_CURRENT_SOURCE_DIR}/*/tests/*.cmake"
      "${CMAKE_CURRENT_SOURCE_DIR}/tests/*.cmake")
    # The host build's exclusion list is read by the root CMakeLists.txt, not a fragment: it appends no target.
    list(FILTER _combat_fragments EXCLUDE REGEX "/native_unit_exclusions\\.cmake$")
    foreach(_combat_fragment IN LISTS _combat_fragments)
      get_property(_combat_before GLOBAL PROPERTY NEVR_COMBAT_TESTS)
      include("${_combat_fragment}")
      get_property(_combat_after GLOBAL PROPERTY NEVR_COMBAT_TESTS)
      if("${_combat_after}" STREQUAL "${_combat_before}")
        message(FATAL_ERROR "${_combat_fragment} appended no target to NEVR_COMBAT_TESTS: the run of every combat test would not know it")
      endif()
    endforeach()
    get_property(_combat_tests GLOBAL PROPERTY NEVR_COMBAT_TESTS)
    set(_combat_list "")
    foreach(_combat_test IN LISTS _combat_tests)
      string(APPEND _combat_list "$<TARGET_FILE_BASE_NAME:${_combat_test}>\n")
    endforeach()
    file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/combat_tests.list" CONTENT "${_combat_list}")
  endif()
endif()
