# The test suites. Every product behaviour is described by a first-failing
# case before the code exists (docs/06 §6.2.1); the ids match the plan, so the
# report can be read beside it.

add_library(yamd_test_framework STATIC test_framework.c)
target_include_directories(yamd_test_framework PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
yamd_set_warnings(yamd_test_framework)
target_link_libraries(yamd_test_framework PUBLIC yamd_core)

add_executable(yamd_tests
    test_main.c
    suite_infra.c
    suite_text.c
    suite_file.c
    suite_cli.c
    suite_shell.c
    suite_tools.c
    suite_md.c
    suite_inc.c
    suite_vis.c
    suite_layout.c
    suite_image.c
    suite_settings.c
    suite_render.c
    suite_view.c
    suite_perf.c
    suite_wys.c
    suite_table.c
    suite_code.c
    suite_imgm6.c
    suite_io.c
    suite_update.c
    suite_m11_edit.c
    suite_m11_md.c
    suite_m11_math.c
    suite_m11_diag.c
    suite_m11_clip.c
    suite_m11_pagebreak.c
    suite_m11_log.c
    suite_m11_sys.c
    suite_m11_recent.c
    suite_m11_theme.c
    suite_m11_app.c
    suite_enlarge_an.c
    suite_caret.c
    suite_links.c
    suite_backlinks.c
    suite_slash.c
    suite_palette.c
    png_fixture.c
    font_fixture.c
    fixtures/memfs.c
    fixtures/fixture_clock.c
    fixtures/process.c
    fixtures/doc.c
    fixtures/metrics.c
    fixtures/window.c
    fixtures/random.c
)
target_link_libraries(yamd_tests PRIVATE yamd_test_framework yamd_shell yamd_tool_gate yamd_wys_fuzz_core)
yamd_set_warnings(yamd_tests)
if(MSVC)
    target_link_options(yamd_tests PRIVATE /STACK:16777216)
endif()
target_compile_definitions(yamd_tests PRIVATE
    YAMD_TEST_DATA_DIR="${CMAKE_SOURCE_DIR}/tests/data"
    YAMD_TEST_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
    YAMD_DATASET_PATH="$<TARGET_FILE:yamd_dataset>"
    YAMD_SAVE_CRASH_PATH="$<TARGET_FILE:yamd_save_crash>"
    YAMD_RECOVERY_CRASH_PATH="$<TARGET_FILE:yamd_recovery_crash>"
    YAMD_UPLOAD_TREE_PATH="$<TARGET_FILE:yamd_upload_tree>"
    YAMD_EXTERNAL_TOOL_PATH="$<TARGET_FILE:yamd_external_tool>"
    YAMD_TEST_CPACK_COMMAND="${CMAKE_CPACK_COMMAND}"
    YAMD_TEST_CPACK_CONFIG="${CMAKE_BINARY_DIR}/CPackConfig.cmake"
        YAMD_TEST_BIN_DIR="${CMAKE_BINARY_DIR}/bin")
add_dependencies(yamd_tests yamd_dataset)

# TC-FILE-003: a child process that dies during a save at a chosen point, so
# the parent can prove the original file is intact after a forced kill.
add_executable(yamd_save_crash fixtures/save_crash.c)
target_link_libraries(yamd_save_crash PRIVATE yamd_core)
yamd_set_warnings(yamd_save_crash)
add_dependencies(yamd_tests yamd_save_crash)

# TC-FILE-008: a child process that edits and is force-killed, so the parent can
# prove a fresh start recovers the unsaved edit from the recovery snapshot.
add_executable(yamd_recovery_crash fixtures/recovery_crash.c)
target_link_libraries(yamd_recovery_crash PRIVATE yamd_shell)
yamd_set_warnings(yamd_recovery_crash)
add_dependencies(yamd_tests yamd_recovery_crash)

# TC-IMG-111: a parent/child process tree that the upload cancel path must
# terminate through the Windows Job Object.
add_executable(yamd_upload_tree fixtures/upload_tree.c)
yamd_set_warnings(yamd_upload_tree)
add_dependencies(yamd_tests yamd_upload_tree)

# TC-IO-012: an external command stand-in whose argv/output prove the template
# placeholders expanded to the right quoted paths.
add_executable(yamd_external_tool fixtures/external_tool.c)
yamd_set_warnings(yamd_external_tool)
add_dependencies(yamd_tests yamd_external_tool)

add_test(NAME yamd_tests COMMAND yamd_tests)
set_tests_properties(yamd_tests PROPERTIES TIMEOUT 300)

# The version case needs the real program, as loop 1 of docs/06 §6.5.1 asks.
add_test(NAME yamd_version COMMAND yamd --version)
set_tests_properties(yamd_version PROPERTIES
    PASS_REGULAR_EXPRESSION "YaMD [0-9]+\\.[0-9]+\\.[0-9]+"
    TIMEOUT 60)

# The text kernel fuzzer: ten million random edits, checked against a naive
# array and invariants I1/I8 after every operation (TC-TXT-010).
add_test(NAME yamd_text_fuzz
    COMMAND yamd_text_fuzz --iterations 10000000 --seed 20261211)
set_tests_properties(yamd_text_fuzz PROPERTIES TIMEOUT 900)

# A deterministic parser smoke: random documents, invariant I2 after each
# parse (TC-MD-011). The full nightly run passes --iterations 100000000.
add_test(NAME yamd_md_fuzz
    COMMAND yamd_md_fuzz --iterations 100000 --seed 20261211)
set_tests_properties(yamd_md_fuzz PROPERTIES TIMEOUT 300)

# The formula and diagram fuzz smoke (TC-MATH-013 / TC-DIA-005). Half the
# iterations are random TeX, half are random Mermaid-shaped sources.
add_test(NAME yamd_vis_fuzz
    COMMAND yamd_vis_fuzz --iterations 100000 --seed 20261211)
set_tests_properties(yamd_vis_fuzz PROPERTIES TIMEOUT 300)

# TC-WYS-019: one million random keys/commands over the editing model, checking
# invariants I1, I3, I5 and I8 after every operation (docs/06 §6.5.5 loop 20).
add_test(NAME yamd_wys_fuzz
    COMMAND yamd_wys_fuzz --iterations 1000000 --seed 20261216)
set_tests_properties(yamd_wys_fuzz PROPERTIES TIMEOUT 900)

# The dataset generator must be reproducible from its seed (TC-INFRA-006).
add_test(NAME yamd_dataset_repeat
    COMMAND ${CMAKE_COMMAND}
        -DGEN=$<TARGET_FILE:yamd_dataset>
        -DWORK=${CMAKE_CURRENT_BINARY_DIR}/dataset
        -P ${CMAKE_CURRENT_SOURCE_DIR}/check_dataset.cmake)
set_tests_properties(yamd_dataset_repeat PROPERTIES TIMEOUT 120)

# The benchmark gate must fail a build that got 25% slower (TC-INFRA-005). The
# 25% verdict is checked on every machine with an impossible baseline; the
# comparison against the recorded baseline runs where such a baseline exists.
# Timings are only comparable within one platform and machine class, so the
# baseline file is chosen by platform (docs/05 §5.11).
#
# Registration is controlled by YAMD_BENCH_GATE (default ON):
#
#   * OFF: the gate is not registered, for a machine whose clock state or
#     thermal behaviour swings more than the 25% threshold. The development
#     laptop used for M0 is such a machine: tests/data/bench-baseline-windows.tsv
#     records three sessions of `insert_1m` spanning 51 to 69 us with no code
#     change, against a 25% gate. A red gate there is noise, and a test that
#     cries wolf is worse than no test.
#
#   * ON: registered, for the reference machine of docs/05 §5.2.1 and for CI.
#
# A platform with no reviewed baseline does not get a free pass: the test runs
# as yamd_bench_gate_logic, which still proves a 25%-slower build fails, and
# its name says the baseline comparison did not run. The CI `bench` job records
# the missing baseline for Linux and Windows and uploads it for review; on any
# other platform, record one with `yamd_bench --write-baseline`. Committing a
# number taken on another machine would gate this one against the wrong
# hardware.
#
# It is never registered on a sanitized or unoptimized build: those are several
# times slower than the release build the baseline came from, and docs/06 §6.7
# runs the performance task as its own job.
if(YAMD_BENCH_GATE AND NOT YAMD_SANITIZE AND NOT (CMAKE_BUILD_TYPE STREQUAL "Debug"))
    if(WIN32)
        set(YAMD_BENCH_BASELINE "${CMAKE_SOURCE_DIR}/tests/data/bench-baseline-windows.tsv")
    elseif(APPLE)
        set(YAMD_BENCH_BASELINE "${CMAKE_SOURCE_DIR}/tests/data/bench-baseline-macos.tsv")
    else()
        set(YAMD_BENCH_BASELINE "${CMAKE_SOURCE_DIR}/tests/data/bench-baseline-linux.tsv")
    endif()
    if(EXISTS "${YAMD_BENCH_BASELINE}")
        set(YAMD_BENCH_GATE_CASE yamd_bench_gate)
    else()
        set(YAMD_BENCH_GATE_CASE yamd_bench_gate_logic)
        message(STATUS
            "no reviewed benchmark baseline for this platform (${YAMD_BENCH_BASELINE}): "
            "yamd_bench_gate_logic checks the 25% verdict only")
    endif()

    add_test(NAME ${YAMD_BENCH_GATE_CASE}
        COMMAND ${CMAKE_COMMAND}
            -DBENCH=$<TARGET_FILE:yamd_bench>
            -DBASELINE=${YAMD_BENCH_BASELINE}
            -DWORK=${CMAKE_CURRENT_BINARY_DIR}/bench
            -P ${CMAKE_CURRENT_SOURCE_DIR}/check_bench_gate.cmake)
    set_tests_properties(${YAMD_BENCH_GATE_CASE} PROPERTIES TIMEOUT 180)
endif()

# AC-M9-3: export one representative document to all formats and inspect it
# with independent Python parsers and any installed reference applications.
find_package(Python3 COMPONENTS Interpreter QUIET)
if (Python3_Interpreter_FOUND AND TARGET yamd_export_samples)
    add_test(NAME yamd_ac_m9_3
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/verify/ac_m9_3.py
            --samples $<TARGET_FILE:yamd_export_samples>
            --out ${CMAKE_CURRENT_BINARY_DIR}/ac-m9-3)
    set_tests_properties(yamd_ac_m9_3 PROPERTIES TIMEOUT 180)
endif()
