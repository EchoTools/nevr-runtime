# nevr_core — NEVR's own primitives.
#
# Membership test: "we wrote this". Logging, the CLI-flag globals, base64, the
# hooking abstraction, the auth-token model, the precompiled header.
#
# Depends on nevr_abi (PUBLIC): EchoVR::LogLevel is the game's enum, so logging
# genuinely sits on top of the ABI layer. The reverse dependency is forbidden.

set(CORE_SOURCES "logging.cpp" "globals.cpp" "base64.cpp" "system_info.cpp" "nevr_config.cpp" "nevr_config_policy.cpp" "build_identity.cpp" "mic_dsp.cpp" "mic_lifecycle.cpp" "mic_capture_drain.cpp" "mic_owner_thread.cpp"
  "device_poll_response.cpp" "auth_refresh.cpp" "device_auth_flow.cpp" "crash_report.cpp" "update/names.cpp"
  "owned_remove_win32.cpp")
set(CORE_HEADERS
  "logging.h" "globals.h" "base64.h" "system_info.h" "build_identity.h"
  "hooking.h" "auth_token.h" "auth_token_model.h" "auth_types.h" "auth_refresh.h" "device_auth_flow.h" "device_poll_response.h" "pch.h" "nevr_config.h" "nevr_config_testing.h" "mic_dsp.h" "mic_lifecycle.h" "mic_capture_drain.h" "mic_owner_thread.h"
  "auth_token_refresh.h" "nevr_curl.h" "crash_report.h" "crash_first.h" "update/names.h"
  "owned_remove.h" "owned_remove_rules.h"
  # Header-only published C ABI for the static modules. Listed here so it appears
  # in IDE/target views; it has no compiled sources of its own. The plugin ABI is in sdk/.
  "${CMAKE_SOURCE_DIR}/src/extension/module_interface.h")

add_library(nevr_core STATIC ${CORE_SOURCES} ${CORE_HEADERS})

target_precompile_headers(nevr_core PRIVATE "pch.h")

# build_identity.cpp is the one place the version and the commit are read in this library (cmake/nevr_build_identity.cmake).
nevr_build_identity_define(TARGET nevr_core READS VERSION COMMIT_HASH COMMIT_FULL DESCRIBE BUILD_TYPE
  SOURCES "${CMAKE_SOURCE_DIR}/src/core/build_identity.cpp")

target_include_directories(nevr_core PUBLIC ${CMAKE_SOURCE_DIR}/src)

find_package(nlohmann_json CONFIG REQUIRED)
target_link_libraries(nevr_core PUBLIC nevr_abi PRIVATE nlohmann_json::nlohmann_json yaml-cpp::yaml-cpp)

# nevr_config.cpp is compiled into this archive and uses yaml-cpp, so nevr_core links yaml-cpp (PRIVATE on a static
# library is a link-only dependency of every consumer, placed after libnevr_core.a). The archive is lazy, so a consumer
# that never needs nevr_config.o carries no yaml code, until the linker is asked for a symbol nevr_config.o defines.
# nevr_config.o also defines weak copies of standard library members (std::string::append(const char*) and others: C++20
# and later make them inline, so each translation unit that uses one emits it), and libgtest.a leaves
# std::string::append undefined. A test that links gtest and nevr_core therefore pulls nevr_config.o and, with it, every
# yaml symbol. The PRIVATE yaml-cpp link of nevr_core above puts yaml-cpp after libnevr_core.a for every consumer, so those
# symbols resolve, and test_config_alias_hook and test_stock_source link at C++23 on that basis.
# SYSTEM include keeps -Wall/-Wextra off yaml-cpp's own headers.
target_include_directories(nevr_core SYSTEM PRIVATE
  $<TARGET_PROPERTY:yaml-cpp::yaml-cpp,INTERFACE_INCLUDE_DIRECTORIES>)
# nevr_config.cpp includes no <windows.h> and defines NOMINMAX before its headers; the core PCH includes
# windows.h WITHOUT NOMINMAX, whose min/max macros break yaml-cpp/<limits>. Compile this one file without the PCH.
set_source_files_properties(nevr_config.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
# nevr_config_policy.cpp is the PC-only half (the N4 fail-loud wrapper and the unset-variable warning): it logs, so
# the Quest, which builds nevr_config.cpp without the PC logger, does not build it. Same PCH reason as above.
set_source_files_properties(nevr_config_policy.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
# mic_dsp.cpp is deliberately platform-independent (no windows.h) so a GTest
# target can compile it directly without the Windows PCH — see
# tests/test_mic_dsp.cpp.
set_source_files_properties(mic_dsp.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
# The platform-neutral auth core (shared with the Quest shim) includes no Windows
# header, so it builds without the Windows PCH.
set_source_files_properties(device_poll_response.cpp auth_refresh.cpp device_auth_flow.cpp
  PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
# crash_report.cpp is platform-independent (no windows.h): the Quest sentinel compiles the same file, and a fault handler
# runs it, so it takes no PCH.
set_source_files_properties(crash_report.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
# update/names.cpp is the self-update vocabulary: pure, no windows.h, and the host compiles it too (NEVR_HOST_UNITS), so
# it takes no PCH.
set_source_files_properties(update/names.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
# owned_remove_win32.cpp: the owned-removal guard (owned_remove.h). Its Win32 file has no PCH need; the POSIX file is not
# listed here (Quest and the host tests compile it).
set_source_files_properties(owned_remove_win32.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
set_source_files_properties(mic_lifecycle.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
set_source_files_properties(mic_capture_drain.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
set_source_files_properties(mic_owner_thread.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

if(MSVC)
  target_compile_options(nevr_core PRIVATE /wd4251)
endif()

# The custom-map channel (docs/adr/0048).
include("${CMAKE_CURRENT_LIST_DIR}/maps.cmake")
