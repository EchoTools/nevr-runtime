    add_library(test_stable_string_pool_fixture SHARED
      tests/stable_string_pool_fixture.cpp
      lifecycle/stable_string_pool.cpp)

    target_include_directories(test_stable_string_pool_fixture PRIVATE ${CMAKE_SOURCE_DIR}/src)

    set_source_files_properties(
      tests/stable_string_pool_fixture.cpp
      lifecycle/stable_string_pool.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    set_target_properties(test_stable_string_pool_fixture PROPERTIES
      PREFIX ""
      OUTPUT_NAME "test_stable_string_pool_fixture"
      RUNTIME_OUTPUT_DIRECTORY "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}")
