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
    fixtures/memfs.c
    fixtures/fixture_clock.c
    fixtures/process.c
    fixtures/doc.c
    fixtures/metrics.c
    fixtures/window.c
    fixtures/random.c
)
target_link_libraries(yamd_tests PRIVATE yamd_test_framework yamd_shell yamd_tool_gate)
yamd_set_warnings(yamd_tests)
target_compile_definitions(yamd_tests PRIVATE
    YAMD_TEST_DATA_DIR="${CMAKE_SOURCE_DIR}/tests/data"
    YAMD_TEST_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
    YAMD_DATASET_PATH="$<TARGET_FILE:yamd_dataset>")
add_dependencies(yamd_tests yamd_dataset)

add_test(NAME yamd_tests COMMAND yamd_tests)
set_tests_properties(yamd_tests PROPERTIES TIMEOUT 300)

# The version case needs the real program, as loop 1 of docs/06 §6.5.1 asks.
add_test(NAME yamd_version COMMAND yamd --version)
set_tests_properties(yamd_version PROPERTIES
    PASS_REGULAR_EXPRESSION "YaMD [0-9]+\\.[0-9]+\\.[0-9]+"
    TIMEOUT 60)

# The dataset generator must be reproducible from its seed (TC-INFRA-006).
add_test(NAME yamd_dataset_repeat
    COMMAND ${CMAKE_COMMAND}
        -DGEN=$<TARGET_FILE:yamd_dataset>
        -DWORK=${CMAKE_CURRENT_BINARY_DIR}/dataset
        -P ${CMAKE_CURRENT_SOURCE_DIR}/check_dataset.cmake)
set_tests_properties(yamd_dataset_repeat PROPERTIES TIMEOUT 120)

# The benchmark gate must fail a build that got 25% slower (TC-INFRA-005), and
# must pass against the baseline recorded for this platform. Timings are only
# comparable within one platform, so the baseline file is chosen by platform
# (docs/05 §5.11).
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
# It is never registered on a sanitized or unoptimized build: those are several
# times slower than the release build the baseline came from, and docs/06 §6.7
# runs the performance task as its own job.
if(YAMD_BENCH_GATE AND NOT YAMD_SANITIZE AND NOT (CMAKE_BUILD_TYPE STREQUAL "Debug"))
    if(WIN32)
        set(YAMD_BENCH_BASELINE "${CMAKE_SOURCE_DIR}/tests/data/bench-baseline-windows.tsv")
    else()
        set(YAMD_BENCH_BASELINE "${CMAKE_SOURCE_DIR}/tests/data/bench-baseline-linux.tsv")
    endif()

    add_test(NAME yamd_bench_gate
        COMMAND ${CMAKE_COMMAND}
            -DBENCH=$<TARGET_FILE:yamd_bench>
            -DBASELINE=${YAMD_BENCH_BASELINE}
            -DWORK=${CMAKE_CURRENT_BINARY_DIR}/bench
            -P ${CMAKE_CURRENT_SOURCE_DIR}/check_bench_gate.cmake)
    set_tests_properties(yamd_bench_gate PROPERTIES TIMEOUT 180)
endif()
