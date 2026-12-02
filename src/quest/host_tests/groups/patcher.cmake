# The libr15 build-time patcher's tests (docs/adr/0021) and the pinned programs that read the real store files.

# ── test-quest-patcher ──────────────────────────────────────────────────────────────────────────────────────────────────
# The stub codec against binutils-checked vectors, the patch table and the build ID derived from it, and the tool on a synthetic
# ELF built in memory (the byte diff, every refusal with its row id, the extra-rows file, the command line). The tool is the
# nevr_quest_patch_libr15 target of the host tools (src/quest/host), built in this tree. _GLIBCXX_ASSERTIONS: an out-of-bounds operator[] or an empty optional
# dereference in the patcher aborts the test that reached it, instead of reading past the buffer and passing.
nevr_ht_group(patcher)
set(_pf HOST PTHREAD DEFS _GLIBCXX_ASSERTIONS)
# The scratch lives under NEVR_TEST_TMP, the recipe's run root (read at configure time, as data.cmake does); unset, the build
# tree's test-scratch/. The fixture makes it new and refuses an existing one; no fixture removes it (the recipe removes the root).
if(DEFINED ENV{NEVR_TEST_TMP})
  set(_patcher_scratch "$ENV{NEVR_TEST_TMP}/patcher-scratch")
else()
  string(TIMESTAMP _nevr_ht_stamp "%Y%m%dT%H%M%S" UTC)
  string(RANDOM LENGTH 6 _nevr_ht_rand)
  set(_patcher_scratch "${CMAKE_BINARY_DIR}/test-scratch-${_nevr_ht_stamp}-${_nevr_ht_rand}")
  file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}")
endif()
add_test(NAME patcher_scratch_fresh COMMAND ${CMAKE_COMMAND} -DDIR=${_patcher_scratch} -P ${NEVR_HT_DIR}/scripts/fresh_dir.cmake)
set_tests_properties(patcher_scratch_fresh PROPERTIES FIXTURES_SETUP patcher_scratch LABELS patcher TIMEOUT ${NEVR_TEST_CEILING_S})
add_dependencies(host-tests-patcher nevr_quest_patch_libr15)
nevr_ht_test(stub_codec_test GROUP patcher ${_pf} SRC src/quest/tests/stub_codec_test.cpp)
nevr_ht_test(libr15_patch_table_test GROUP patcher ${_pf}
  SRC src/quest/tests/libr15_patch_table_test.cpp src/quest/patch/libr15_patch_identity.cpp src/quest/data/sha256.cpp)
nevr_ht_test(libr15_patcher_test GROUP patcher ${_pf} FIXTURE_REQUIRED patcher_scratch
  DEPENDS nevr_quest_patch_libr15
  ARGS "${_patcher_scratch}" src/quest/tests/fixtures "$<TARGET_FILE:nevr_quest_patch_libr15>"
  SRC src/quest/tests/libr15_patcher_test.cpp src/quest/patch/libr15_patcher.cpp src/quest/patch/libr15_extra_rows.cpp
      src/quest/patch/libr15_patcher_cli.cpp src/quest/patch/libr15_patch_identity.cpp src/quest/data/sha256.cpp
      src/quest/sentinel/arm64_reloc.cpp)

# ── test-quest-patcher-pinned ───────────────────────────────────────────────────────────────────────────────────────────
# The shipped patcher on the real store libr15.so (docs/adr/0021 test 2, pinned). The recipe runs the program by name, with the
# store file, the tool and the scratch directory it names, so it is built here and is not a ctest test.
nevr_ht_group(patcher-pinned)
nevr_ht_test(libr15_patcher_pinned_test GROUP patcher-pinned PTHREAD NO_TEST COPTS -O1
  SRC src/quest/tests/libr15_patcher_pinned_test.cpp src/quest/patch/libr15_patch_identity.cpp src/quest/data/sha256.cpp
      src/quest/plugin/plugin_image.cpp)
