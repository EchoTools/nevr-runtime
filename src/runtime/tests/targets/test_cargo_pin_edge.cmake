    # PLAN-v7 5.5 R11: the PC edge of the cargo pin (content/cargo_pin.cpp) over the CDN core it drives (cdn_run.cpp and the objects it
    # links, as the host data group does) and the shared fake Env (quest/tests/cdn_fake_env.h). No PC Env, no Win32, no hook.
    set(_cargo_pin_edge_cdn
      "${CMAKE_SOURCE_DIR}/src/cdn/cdn_limits.cpp" "${CMAKE_SOURCE_DIR}/src/cdn/cdn_validate.cpp"
      "${CMAKE_SOURCE_DIR}/src/cdn/cdn_manifest.cpp" "${CMAKE_SOURCE_DIR}/src/cdn/cdn_plan.cpp"
      "${CMAKE_SOURCE_DIR}/src/cdn/cdn_script_gate.cpp" "${CMAKE_SOURCE_DIR}/src/cdn/cdn_scripts.cpp"
      "${CMAKE_SOURCE_DIR}/src/cdn/cdn_store.cpp" "${CMAKE_SOURCE_DIR}/src/cdn/cdn_run.cpp" "${CMAKE_SOURCE_DIR}/src/cdn/cdn_pallet.cpp"
      "${CMAKE_SOURCE_DIR}/src/cdn/cdn_prefetch.cpp" "${CMAKE_SOURCE_DIR}/src/cdn/cdn_boot_fetch.cpp"
      "${CMAKE_SOURCE_DIR}/src/cdn/cdn_demand.cpp" "${CMAKE_SOURCE_DIR}/src/cdn/cdn_resolver.cpp"
      "${CMAKE_SOURCE_DIR}/src/cdn/cdn_service.cpp"
      "${CMAKE_SOURCE_DIR}/src/core/device_memory.cpp" "${CMAKE_SOURCE_DIR}/src/core/resource_shadow.cpp"
      "${CMAKE_SOURCE_DIR}/src/quest/data/sha256.cpp")

    set(_cargo_pin_edge_sources tests/test_cargo_pin_edge.cpp content/cargo_pin.cpp ${_cargo_pin_edge_cdn})

    add_executable(test_cargo_pin_edge ${_cargo_pin_edge_sources})

    set_target_properties(test_cargo_pin_edge PROPERTIES DISABLE_PRECOMPILE_HEADERS ON)


    target_include_directories(test_cargo_pin_edge PRIVATE ${CMAKE_SOURCE_DIR}/src)

    target_link_libraries(test_cargo_pin_edge PRIVATE GTest::gtest GTest::gtest_main nevr_core nevr::plugin_sdk zstd::libzstd
      nlohmann_json::nlohmann_json)

    gtest_discover_tests(test_cargo_pin_edge DISCOVERY_MODE PRE_TEST)
