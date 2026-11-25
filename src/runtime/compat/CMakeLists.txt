# compat: the directory's own sources and headers, all nevr_runtime sources, by glob. CONFIGURE_DEPENDS asks CMake to rerun the glob at
# build time, so a file added here needs no edit to any CMakeLists.txt (see the departure comment). The target is the parent's; this file only
# adds to it. Excluded (each is compiled by another target, not nevr_runtime; the list names the target):
#   legacy_codec.cpp: compiled only by test_legacy_codec
#   legacy_session.cpp: compiled only by test_legacy_session
# A departure from cmake --help-command file, which does not recommend GLOB for a source list: the glob discovers the directory's
# files (#2882). CONFIGURE_DEPENDS asks CMake to rerun the glob at build time; CMake says that flag may not work reliably on all
# generators and costs a check on every build. That is not verified for Ninja, the generator this tree uses. The registration rule
# (tools/internal/cmakeglob, tools/tests/test_runtime_lifecycle_invariants.py) checks the wiring text of the files its tests name.
file(GLOB NEVR_RUNTIME_COMPAT_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp")
file(GLOB NEVR_RUNTIME_COMPAT_HEADERS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.h")
list(REMOVE_ITEM NEVR_RUNTIME_COMPAT_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/legacy_codec.cpp")  # compiled only by test_legacy_codec
list(REMOVE_ITEM NEVR_RUNTIME_COMPAT_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/legacy_session.cpp")  # compiled only by test_legacy_session
target_sources(nevr_runtime PRIVATE ${NEVR_RUNTIME_COMPAT_SOURCES} ${NEVR_RUNTIME_COMPAT_HEADERS})
