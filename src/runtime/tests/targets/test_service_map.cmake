    # service_map behaviour-equivalence tests (N133 S3) — the PURE resolution core
    # of the config.cpp cutover (flat->path map, service-host fallback, scheme
    # redirect). Compiles service_map.cpp and service_redirect.cpp directly (the
    # same TUs nevr_runtime links)
    # + nevr_core (nevr_config) + yaml-cpp. No game stubs: service_map.cpp has no
    # windows/Log/extern dependencies. The impure half (service_config.cpp) is NOT
    # linked here — it is exercised by the differential server run.
    add_executable(test_service_map
      tests/test_service_map.cpp
      tests/test_bridge_policy.cpp
      lifecycle/service_map.cpp
      lifecycle/service_redirect.cpp)

    set_source_files_properties(
      tests/test_service_map.cpp
      tests/test_bridge_policy.cpp
      lifecycle/service_map.cpp
      lifecycle/service_redirect.cpp
      PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_include_directories(test_service_map PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_service_map PRIVATE
      GTest::gtest GTest::gtest_main nevr_core yaml-cpp::yaml-cpp nlohmann_json::nlohmann_json)

    gtest_discover_tests(test_service_map DISCOVERY_MODE PRE_TEST)
