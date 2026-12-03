# The host syntax check of the Quest config test (`just quest-config-syntax`, preset quest-config-syntax beside this file; ADR 0041
# rule 1: a program whose only job is a compile check is a CMake target). src/quest/tests/quest_config_test.cpp is compiled by the
# test-quest-shared host group and by the Android build; this target compiles it with -fsyntax-only on the host g++, which needs no NDK
# and no vcpkg tree. -fsyntax-only writes no object, so ninja runs the check every time the target is built.
cmake_minimum_required(VERSION 3.23)
project(nevr_quest_config_syntax LANGUAGES CXX)

get_filename_component(NEVR_SYNTAX_REPO_ROOT "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)

add_library(quest_config_syntax OBJECT "${NEVR_SYNTAX_REPO_ROOT}/src/quest/tests/quest_config_test.cpp")
target_include_directories(quest_config_syntax PRIVATE "${NEVR_SYNTAX_REPO_ROOT}/src")
target_compile_options(quest_config_syntax PRIVATE -std=c++17 -fsyntax-only)
