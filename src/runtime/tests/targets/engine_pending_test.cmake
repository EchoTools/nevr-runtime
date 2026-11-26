    # The start's decision over pending.json (ADR 0024, section 6, R2) as the engine states it: the cases of F10 to F12 and
    # the start beside a running one, over a fake UpdateFs and no Windows header, so it builds and runs on the Linux host too.
    add_executable(engine_pending_test
      tests/engine_pending_test.cpp
      ${CMAKE_SOURCE_DIR}/src/core/update/engine_start.cpp
      ${CMAKE_SOURCE_DIR}/src/core/update/names.cpp)
    set_source_files_properties(tests/engine_pending_test.cpp ${CMAKE_SOURCE_DIR}/src/core/update/engine_start.cpp
      ${CMAKE_SOURCE_DIR}/src/core/update/names.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_compile_options(engine_pending_test PRIVATE -Werror)
    target_include_directories(engine_pending_test PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(engine_pending_test PRIVATE GTest::gtest GTest::gtest_main nlohmann_json::nlohmann_json)
    gtest_discover_tests(engine_pending_test DISCOVERY_MODE PRE_TEST)
