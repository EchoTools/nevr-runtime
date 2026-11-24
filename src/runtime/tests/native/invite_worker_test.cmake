# #1156, docs/adr/0017: the request worker (patch/invite_worker.h): header only, pure, a real thread over a fake transport.
# Class A in docs/audits/2026-11-23-native-unit-test-inventory.md: nothing it compiles includes a Windows header or calls
# Windows.
# src/runtime/tests/native/CMakeLists.txt includes this fragment in two configures: the MinGW build (from
# src/runtime/CMakeLists.txt; `just test-auth-unit` runs it under Wine) and the host build (the root CMakeLists.txt's
# NEVR_HOST_UNIT_TESTS block; `just test-native-unit` runs it natively, from the NEVR_NATIVE_UNIT_TESTS line below).
add_executable(test_invite_worker ${CMAKE_SOURCE_DIR}/src/runtime/tests/test_invite_worker.cpp)
set_source_files_properties(${CMAKE_SOURCE_DIR}/src/runtime/tests/test_invite_worker.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_include_directories(test_invite_worker PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_invite_worker PRIVATE GTest::gtest GTest::gtest_main nlohmann_json::nlohmann_json)
gtest_discover_tests(test_invite_worker DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_NATIVE_UNIT_TESTS test_invite_worker)
