# token_auth — Device code authentication, JWT refresh. Linked statically
# into BugSplat64.dll (2026-08-02: folded from separate DLL per owner
# decision — separate deployable DLLs are a failure mode when they must
# always ship together).

find_package(CURL REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)

add_library(nevr_token_auth STATIC
    src/token_auth.cpp
    src/token_auth.h
    src/auth_snapshot.cpp
    src/auth_snapshot.h
    src/device_poll_response.h  # forwarder to core/device_poll_response.h
    src/off_thread_wait.cpp
    src/off_thread_wait.h
)

target_compile_definitions(nevr_token_auth PRIVATE NEVR_MODULE_EXPORTS)

target_include_directories(nevr_token_auth PRIVATE
    ${CMAKE_BINARY_DIR}  # generated/nevr_build_info.h (debt 7da)
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/runtime
)

target_link_libraries(nevr_token_auth PRIVATE nevr_core CURL::libcurl nlohmann_json::nlohmann_json ole32)

# The production target deliberately has no NEVR_TEST_HOOKS.  Build a separate
# copy only for test_token_auth so its in-memory DeviceAuth state can be driven
# without cache, refresh-thread, or HTTP side effects.
if(BUILD_TESTING)
    add_library(nevr_token_auth_test_hooks STATIC
        src/token_auth.cpp
        src/auth_snapshot.cpp
        src/off_thread_wait.cpp
        "${CMAKE_SOURCE_DIR}/src/runtime/log/url_diagnostics.cpp"
    )

    target_compile_definitions(nevr_token_auth_test_hooks PRIVATE
        NEVR_MODULE_EXPORTS
        NEVR_TEST_HOOKS
    )

    target_include_directories(nevr_token_auth_test_hooks PRIVATE
        ${CMAKE_BINARY_DIR}  # generated/nevr_build_info.h (debt 7da)
        ${CMAKE_SOURCE_DIR}/src
        ${CMAKE_SOURCE_DIR}/src/runtime
    )

    set_source_files_properties("${CMAKE_SOURCE_DIR}/src/runtime/log/url_diagnostics.cpp"
        PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    target_link_libraries(nevr_token_auth_test_hooks PRIVATE
        nevr_core CURL::libcurl nlohmann_json::nlohmann_json ole32
    )
endif()
