# lifecycle: the directory's own sources and headers, all nevr_runtime sources, by glob. CONFIGURE_DEPENDS asks CMake to rerun the glob at
# build time, so a file added here needs no edit to any CMakeLists.txt (see the departure comment). The target is the parent's; this file only
# adds to it. Excluded (each is compiled by another target, not nevr_runtime; the list names the target):
#   system_module_loader.cpp: compiled into nevr_host (add_library nevr_host) and test_system_module_loader, not nevr_runtime
# A departure from cmake --help-command file, which does not recommend GLOB for a source list: the glob discovers the directory's
# files (#2882). CONFIGURE_DEPENDS asks CMake to rerun the glob at build time; CMake says that flag may not work reliably on all
# generators and costs a check on every build. That is not verified for Ninja, the generator this tree uses. The registration rule
# (tools/internal/cmakeglob, tools/tests/test_runtime_lifecycle_invariants.py) checks the wiring text of the files its tests name.
file(GLOB NEVR_RUNTIME_LIFECYCLE_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp")
file(GLOB NEVR_RUNTIME_LIFECYCLE_HEADERS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.h")
list(REMOVE_ITEM NEVR_RUNTIME_LIFECYCLE_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/system_module_loader.cpp")  # compiled into nevr_host (add_library nevr_host) and test_system_module_loader, not nevr_runtime
target_sources(nevr_runtime PRIVATE ${NEVR_RUNTIME_LIFECYCLE_SOURCES} ${NEVR_RUNTIME_LIFECYCLE_HEADERS})
