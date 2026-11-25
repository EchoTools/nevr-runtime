# The runtime's patch sources and headers are the files of this directory, all of them nevr_runtime sources. The target is
# defined by the parent (src/runtime/CMakeLists.txt); this file only adds to it. CONFIGURE_DEPENDS asks CMake to rerun the glob at build time,
# so a file added here needs no edit to any CMakeLists.txt (see the departure comment). Excluded: none (a test that compiles one of these files
# lists it in its own target, in the parent). The headers are listed for the IDE; no compile reads a header through this list.
# A departure from cmake --help-command file, which does not recommend GLOB for a source list: the glob discovers the directory's
# files (#2882). CONFIGURE_DEPENDS asks CMake to rerun the glob at build time; CMake says that flag may not work reliably on all
# generators and costs a check on every build. That is not verified for Ninja, the generator this tree uses. The registration rule
# (tools/internal/cmakeglob, tools/tests/test_runtime_lifecycle_invariants.py) checks the wiring text of the files its tests name.
file(GLOB NEVR_RUNTIME_PATCH_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp")
file(GLOB NEVR_RUNTIME_PATCH_HEADERS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.h")
target_sources(nevr_runtime PRIVATE ${NEVR_RUNTIME_PATCH_SOURCES} ${NEVR_RUNTIME_PATCH_HEADERS})
