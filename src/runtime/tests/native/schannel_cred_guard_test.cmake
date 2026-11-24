# test_return_to_lobby_hold.cpp (#58, header-only lifecycle/return_to_lobby_hold.h) and
# test_server_bringup.cpp (#45, #592, header-only lifecycle/server_bringup.h) and
# test_return_to_lobby_queue.cpp (#730, header-only lifecycle/return_to_lobby_queue.h) and
# test_window_watch.cpp (#341, the decision half of frame/window_watch.h) ride in this executable.
# Class B in docs/audits/2026-11-23-native-unit-test-inventory.md: Windows appears only inside `#ifdef _WIN32` branches of
# headers that also build elsewhere, and the host build compiles their other branch.
# src/runtime/tests/native/CMakeLists.txt includes this fragment in two configures: the MinGW build (from
# src/runtime/CMakeLists.txt; `just test-auth-unit` runs it under Wine) and the host build (the root CMakeLists.txt's
# NEVR_HOST_UNIT_TESTS block; `just test-native-unit` runs it natively, from the NEVR_NATIVE_UNIT_TESTS line below).
add_executable(test_schannel_cred_guard ${CMAKE_SOURCE_DIR}/src/runtime/tests/test_schannel_cred_guard.cpp ${CMAKE_SOURCE_DIR}/src/runtime/tests/test_return_to_lobby_hold.cpp
               ${CMAKE_SOURCE_DIR}/src/runtime/tests/test_server_bringup.cpp ${CMAKE_SOURCE_DIR}/src/runtime/tests/test_return_to_lobby_queue.cpp ${CMAKE_SOURCE_DIR}/src/runtime/tests/test_window_watch.cpp)
target_include_directories(test_schannel_cred_guard PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_schannel_cred_guard PRIVATE GTest::gtest GTest::gtest_main nevr::plugin_sdk)
gtest_discover_tests(test_schannel_cred_guard DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_NATIVE_UNIT_TESTS test_schannel_cred_guard)
