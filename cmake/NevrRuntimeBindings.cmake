# The PC bindings of the combat core's imported bodies (docs/adr/0050-combat-message-schema.md section 10), picked up from one
# directory so that a new binding touches no shared CMake file.
#
# A binding is two files in src/runtime/combat/bindings/, with the same stem:
#
#   <stem>.cpp    the translation unit that includes one body inside its own namespace
#   <stem>.cmake  its fragment: one call, nevr_runtime_binding("${CMAKE_CURRENT_LIST_DIR}/<stem>.cpp" [COMPILE_OPTIONS <opt>...])
#
# nevr_runtime_binding adds the source to the target nevr_runtime and sets, on that source only, SKIP_PRECOMPILE_HEADERS (the body
# sits in a namespace of its own, so no runtime header that brings windows.h into its scope may reach it), src/combat on its include
# path (the body's quoted include of combat/pipeline_prelude.h; the target's own include list gains no directory) and the fragment's
# COMPILE_OPTIONS. It appends the source to the global property NEVR_RUNTIME_BINDINGS.
#
# nevr_runtime_collect_bindings(<directory>) globs the directory's *.cmake and *.cpp (CONFIGURE_DEPENDS: a binding added later is
# picked up by the next build without a manual configure), includes each fragment and stops the configure, naming the file, when
#   - a fragment appends no source to NEVR_RUNTIME_BINDINGS,
#   - a fragment registers a source outside the directory, or
#   - a *.cpp in the directory is registered by no fragment (it would never be built).
# A binding's source is listed nowhere else: not in PATCHES_SOURCES of src/runtime/CMakeLists.txt, and not in a
# set_source_files_properties() line there.
#
# The module is its own file so a test can configure it against a stand-in target (tools/internal/runtimebindings).

# The one target a binding is built into.
set(NEVR_RUNTIME_BINDINGS_TARGET nevr_runtime)
# What a binding's quoted include of the combat prelude resolves against (ADR 0050 section 10).
set(NEVR_RUNTIME_BINDINGS_INCLUDE "${CMAKE_SOURCE_DIR}/src/combat")

function(nevr_runtime_binding source)
  cmake_parse_arguments(PARSE_ARGV 1 NEVR_BINDING "" "" "COMPILE_OPTIONS")
  if(NEVR_BINDING_UNPARSED_ARGUMENTS OR NEVR_BINDING_KEYWORDS_MISSING_VALUES)
    message(FATAL_ERROR "nevr_runtime_binding(${source} ...): the only keyword is COMPILE_OPTIONS <option>...; got '${NEVR_BINDING_UNPARSED_ARGUMENTS}'")
  endif()
  file(REAL_PATH "${source}" binding_source)
  target_sources(${NEVR_RUNTIME_BINDINGS_TARGET} PRIVATE "${binding_source}")
  set_source_files_properties("${binding_source}" PROPERTIES
    SKIP_PRECOMPILE_HEADERS ON
    INCLUDE_DIRECTORIES "${NEVR_RUNTIME_BINDINGS_INCLUDE}")
  if(NEVR_BINDING_COMPILE_OPTIONS)
    set_source_files_properties("${binding_source}" PROPERTIES COMPILE_OPTIONS "${NEVR_BINDING_COMPILE_OPTIONS}")
  endif()
  set_property(GLOBAL APPEND PROPERTY NEVR_RUNTIME_BINDINGS "${binding_source}")
endfunction()

function(nevr_runtime_collect_bindings directory)
  file(REAL_PATH "${directory}" bindings_dir)
  file(GLOB bindings_fragments CONFIGURE_DEPENDS "${bindings_dir}/*.cmake")
  file(GLOB bindings_sources CONFIGURE_DEPENDS "${bindings_dir}/*.cpp")
  foreach(bindings_fragment IN LISTS bindings_fragments)
    get_property(bindings_before GLOBAL PROPERTY NEVR_RUNTIME_BINDINGS)
    include("${bindings_fragment}")
    get_property(bindings_after GLOBAL PROPERTY NEVR_RUNTIME_BINDINGS)
    set(bindings_added ${bindings_after})
    list(REMOVE_ITEM bindings_added ${bindings_before})
    if(NOT bindings_added)
      message(FATAL_ERROR "${bindings_fragment} appended no source to NEVR_RUNTIME_BINDINGS: call nevr_runtime_binding() with the binding's .cpp, or the binding is never built")
    endif()
    foreach(bindings_source IN LISTS bindings_added)
      get_filename_component(bindings_source_dir "${bindings_source}" DIRECTORY)
      if(NOT bindings_source_dir STREQUAL bindings_dir)
        message(FATAL_ERROR "${bindings_fragment} registered ${bindings_source}, which is outside ${bindings_dir}: a fragment registers only the bindings beside it")
      endif()
    endforeach()
  endforeach()
  get_property(bindings_all GLOBAL PROPERTY NEVR_RUNTIME_BINDINGS)
  foreach(bindings_source IN LISTS bindings_sources)
    file(REAL_PATH "${bindings_source}" bindings_source)
    if(NOT bindings_source IN_LIST bindings_all)
      get_filename_component(bindings_stem "${bindings_source}" NAME_WE)
      message(FATAL_ERROR "${bindings_source} is registered by no fragment: add ${bindings_dir}/${bindings_stem}.cmake that calls nevr_runtime_binding(), or the binding is never built")
    endif()
  endforeach()
  list(LENGTH bindings_all bindings_count)
  message(STATUS "nevr_runtime bindings: ${bindings_count} from ${bindings_dir}")
endfunction()
