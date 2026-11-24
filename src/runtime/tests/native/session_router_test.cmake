# Session router (compat/session_router.cpp, #708 S0): the source the Quest target compiles, with its host
# test (plain main, no framework: the Quest NDK build shares the file), run under Wine here.
# Class A in docs/audits/2026-11-23-native-unit-test-inventory.md: nothing it compiles includes a Windows header or calls
# Windows.
# src/runtime/tests/native/CMakeLists.txt includes this fragment in two configures: the MinGW build (from
# src/runtime/CMakeLists.txt; `just test-auth-unit` runs it under Wine) and the host build (the root CMakeLists.txt's
# NEVR_HOST_UNIT_TESTS block; `just test-native-unit` runs it natively, from the NEVR_NATIVE_UNIT_TESTS line below).
add_executable(test_session_router
  ${CMAKE_SOURCE_DIR}/src/runtime/../quest/tests/session_router_test.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/compat/session_router.cpp
  ${CMAKE_SOURCE_DIR}/src/runtime/compat/evr_codec.cpp)
set_source_files_properties(${CMAKE_SOURCE_DIR}/src/runtime/../quest/tests/session_router_test.cpp ${CMAKE_SOURCE_DIR}/src/runtime/compat/session_router.cpp ${CMAKE_SOURCE_DIR}/src/runtime/compat/evr_codec.cpp
  PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_include_directories(test_session_router PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_session_router PRIVATE nevr::plugin_sdk nlohmann_json::nlohmann_json)
set_property(GLOBAL APPEND PROPERTY NEVR_NATIVE_UNIT_TESTS test_session_router)
