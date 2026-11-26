    add_library(test_stable_string_pool_destructible_control SHARED
      tests/stable_string_pool_destructible_control.cpp)

    set_target_properties(test_stable_string_pool_destructible_control PROPERTIES
      PREFIX ""
      OUTPUT_NAME "test_stable_string_pool_destructible_control"
      RUNTIME_OUTPUT_DIRECTORY "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}")
