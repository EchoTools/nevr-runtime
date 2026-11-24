# mic_dsp unit tests (GH#15) — the PURE ring-buffer and downmix/resample
# logic behind the WASAPI mic provider (runtime/patch/mic_provider.cpp).
# Compiles core/mic_dsp.cpp directly (the same TU nevr_core links): no
# windows.h, no capture device, no Wine needed to exercise this math.
# Class A in docs/audits/2026-11-23-native-unit-test-inventory.md: nothing it compiles includes a Windows header or calls
# Windows.
# src/runtime/tests/native/CMakeLists.txt includes this fragment in two configures: the MinGW build (from
# src/runtime/CMakeLists.txt; `just test-auth-unit` runs it under Wine) and the host build (the root CMakeLists.txt's
# NEVR_HOST_UNIT_TESTS block; `just test-native-unit` runs it natively, from the NEVR_NATIVE_UNIT_TESTS line below).
add_executable(test_mic_dsp
  ${CMAKE_SOURCE_DIR}/src/runtime/tests/test_mic_dsp.cpp
  ${CMAKE_SOURCE_DIR}/src/core/mic_dsp.cpp)
set_source_files_properties(${CMAKE_SOURCE_DIR}/src/runtime/tests/test_mic_dsp.cpp ${CMAKE_SOURCE_DIR}/src/core/mic_dsp.cpp
  PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_include_directories(test_mic_dsp PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_mic_dsp PRIVATE GTest::gtest GTest::gtest_main)
gtest_discover_tests(test_mic_dsp DISCOVERY_MODE PRE_TEST)
set_property(GLOBAL APPEND PROPERTY NEVR_NATIVE_UNIT_TESTS test_mic_dsp)
