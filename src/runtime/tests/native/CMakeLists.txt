# Runtime GTest targets that compile no Windows header and call no Windows function (class A in
# docs/audits/2026-11-23-native-unit-test-inventory.md), one fragment per target, `<stem>_test.cmake`, the shape src/combat uses for
# its own tests. Two configures add this directory, never both in one build tree:
#
#   - src/runtime/CMakeLists.txt, inside its BUILD_TESTING / GTest_FOUND block: the MinGW build. `just test-auth-unit` builds each
#     target by name (`--target <name>`) and runs it under Wine.
#   - the root CMakeLists.txt's NEVR_HOST_UNIT_TESTS block: the host build (the linux-native-debug preset). GTest and the plugin
#     SDK are already configured there, and nothing else of src/runtime is. `just test-native-unit` builds and runs each target.
#
# Each fragment defines its target and appends the target's name to the global property NEVR_NATIVE_UNIT_TESTS. The loop stops the
# configure, naming the fragment, when one appends nothing: such a fragment's target would still build under MinGW and would be
# left out of `just test-native-unit` with no other signal, because the property stays non-empty while any other fragment appends.
file(GLOB _nevr_native_runtime_fragments CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.cmake")
if(NOT _nevr_native_runtime_fragments)
  message(FATAL_ERROR "src/runtime/tests/native has no *.cmake fragment: the glob found no runtime test to build")
endif()
foreach(_nevr_native_runtime_fragment IN LISTS _nevr_native_runtime_fragments)
  get_property(_nevr_native_runtime_before GLOBAL PROPERTY NEVR_NATIVE_UNIT_TESTS)
  include("${_nevr_native_runtime_fragment}")
  get_property(_nevr_native_runtime_after GLOBAL PROPERTY NEVR_NATIVE_UNIT_TESTS)
  if("${_nevr_native_runtime_after}" STREQUAL "${_nevr_native_runtime_before}")
    message(FATAL_ERROR "${_nevr_native_runtime_fragment} appended no target to NEVR_NATIVE_UNIT_TESTS: just test-native-unit would not build or run it")
  endif()
endforeach()
