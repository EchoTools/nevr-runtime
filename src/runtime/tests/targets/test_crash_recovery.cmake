    # test_plugin_logger.cpp (#34, header-only sdk/include/nevr/plugin_logger.h) and
    # test_plugin_log.cpp (#598, header-only ext/plugin_log.h) and
    # test_rate_limiter.cpp (#894, header-only log/rate_limiter.h) ride in this
    # executable so the existing `just test-auth-unit` loop runs it.
    add_executable(test_crash_recovery
      tests/test_crash_recovery.cpp tests/test_game_line_format.cpp tests/test_bridge_line.cpp tests/test_broadcaster_pointer_guard.cpp tests/test_process_memory.cpp tests/test_patch_bytes.cpp hook/hook_guard.cpp tests/test_pnsrad_diag_queue.cpp tests/test_pnsrad_load_queue.cpp tests/test_json_escape.cpp tests/test_plugin_logger.cpp tests/test_level_gate.cpp tests/test_plugin_log.cpp tests/test_resource_registry.cpp tests/test_bounded_thread.cpp tests/test_reader_gate.cpp tests/test_checked_patch.cpp tests/test_credits_text.cpp tests/test_menu_page.cpp tests/test_netgun_bullets.cpp tests/test_netgun_bullet_ids.cpp tests/test_rate_limiter.cpp tests/log_filter_config_test.cpp log/log_filter_config.cpp tests/passthrough_forward_rules_test.cpp tests/log_retention_test.cpp tests/test_run_log_record.cpp tests/test_error_dialog_depth.cpp tests/test_clock_skew.cpp lifecycle/crash_dump_format.cpp tests/test_crash_report_pe.cpp lifecycle/crash_report_pe.cpp tests/test_crash_first.cpp lifecycle/crash_first_filter.cpp tests/test_owned_remove.cpp ../core/owned_remove_win32.cpp ${NEVR_CREDITS_BLOCK_CPP})
    set_target_properties(test_crash_recovery PROPERTIES DISABLE_PRECOMPILE_HEADERS ON)


    target_include_directories(test_crash_recovery PRIVATE ${CMAKE_SOURCE_DIR}/src)
    # test_patch_bytes.cpp includes runtime/hook/patching.h, which includes core/hooking.h: build it on minhook, as test_hooking does,
    # with hook/hook_guard.cpp and nevr_core (Log, SetBootLogSink), as test_script_guard does.
    target_compile_definitions(test_crash_recovery PRIVATE NEVR_USE_MINHOOK NEVR_TEST_HOOKS)

    target_link_libraries(test_crash_recovery PRIVATE GTest::gtest GTest::gtest_main nevr::plugin_sdk nlohmann_json::nlohmann_json minhook nevr_core)

    gtest_discover_tests(test_crash_recovery DISCOVERY_MODE PRE_TEST)
