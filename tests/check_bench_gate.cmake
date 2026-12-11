# The performance gate must fail a build that got more than 25% slower
# (docs/06 TC-INFRA-005, docs/05 §5.11). Run by CTest against the real
# benchmark program, with a baseline that is deliberately too fast.
if(NOT BENCH OR NOT WORK)
    message(FATAL_ERROR "check_bench_gate.cmake needs -DBENCH and -DWORK")
endif()

file(MAKE_DIRECTORY "${WORK}")

# When this platform has a reviewed baseline, a build that moved by more than
# the limit is a regression and must be reviewed. Without one there is nothing
# to compare against: the verdict itself is still checked below, and the CI
# `bench` job records the missing baseline for review (docs/05 §5.11). A
# comparison is never invented from another machine's numbers.
if(BASELINE AND EXISTS "${BASELINE}")
    execute_process(COMMAND "${BENCH}" --baseline "${BASELINE}" --max-regression 25
                    RESULT_VARIABLE rc
                    OUTPUT_VARIABLE out
                    ERROR_VARIABLE err)
    if(NOT rc EQUAL 0)
        message(FATAL_ERROR "the benchmark regressed against this platform's baseline (${rc}):\n${err}\n${out}")
    endif()
else()
    message(STATUS "no reviewed baseline for this platform (${BASELINE}): the comparison is skipped; the verdict is still checked")
endif()

# Now a baseline ten times faster than the machine can go: every case is more
# than 25% "slower", and the run must fail.
file(WRITE "${WORK}/impossible.tsv"
     "# case<TAB>microseconds: impossible values\n"
     "utf8_valid_10k\t0.001\n"
     "line_count_10k\t0.001\n"
     "edit_random_1m\t0.001\n"
     "line_lookup_10m\t0.001\n")

execute_process(COMMAND "${BENCH}" --baseline "${WORK}/impossible.tsv"
                RESULT_VARIABLE rc
                OUTPUT_VARIABLE out
                ERROR_VARIABLE err)
if(rc EQUAL 0)
    message(FATAL_ERROR "the gate passed a build that is far slower than its baseline")
endif()
if(NOT err MATCHES "slower than its baseline")
    message(FATAL_ERROR "the failure did not say which case regressed:\n${err}")
endif()

message(STATUS "benchmark gate rejects a regression")
