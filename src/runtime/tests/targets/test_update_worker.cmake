    # The runtime's half of PC self-update (ADR 0024, sections 3 and 6; #1200): the decisions, the check, the confirmation and
    # the worker's threads, against a fake core in a temp nevr root. Compiles no game stub, no Log and no core (Rust).
    add_executable(test_update_worker
      tests/test_update_worker.cpp
      ${CMAKE_SOURCE_DIR}/src/core/update/policy.cpp
      ${CMAKE_SOURCE_DIR}/src/core/update/engine_check.cpp
      ${CMAKE_SOURCE_DIR}/src/core/update/worker.cpp
      lifecycle/update_fs_win32.cpp
      lifecycle/update_run.cpp
      ${CMAKE_SOURCE_DIR}/src/core/update/names.cpp
      ${CMAKE_SOURCE_DIR}/src/core/update/engine_start.cpp)

    set_source_files_properties(tests/test_update_worker.cpp ${CMAKE_SOURCE_DIR}/src/core/update/policy.cpp
      ${CMAKE_SOURCE_DIR}/src/core/update/engine_check.cpp ${CMAKE_SOURCE_DIR}/src/core/update/worker.cpp
      lifecycle/update_fs_win32.cpp lifecycle/update_run.cpp ${CMAKE_SOURCE_DIR}/src/core/update/names.cpp
      ${CMAKE_SOURCE_DIR}/src/core/update/engine_start.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_compile_options(test_update_worker PRIVATE -Werror)

    target_include_directories(test_update_worker PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_update_worker PRIVATE GTest::gtest GTest::gtest_main nlohmann_json::nlohmann_json)

    gtest_discover_tests(test_update_worker DISCOVERY_MODE PRE_TEST)
