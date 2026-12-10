# The performance gate must fail a build that got more than 25% slower
# (docs/06 TC-INFRA-005, docs/05 §5.11). Run by CTest against the real
# benchmark program, with a baseline that is deliberately too fast.
if(NOT BENCH OR NOT WORK)
    message(FATAL_ERROR "check_bench_gate.cmake needs -DBENCH and -DWORK")
endif()

file(MAKE_DIRECTORY "${WORK}")

# The platform's recorded baseline must exist: a case without one is a failure,
# not a pass (docs/05 §5.11).
if(NOT BASELINE OR NOT EXISTS "${BASELINE}")
    message(FATAL_ERROR "no baseline for this platform: ${BASELINE}")
endif()

# Against the recorded baseline the program must pass its own gate. A case that
# moved by more than the limit is a regression and must be reviewed.
execute_process(COMMAND "${BENCH}" --baseline "${BASELINE}" --max-regression 25
                RESULT_VARIABLE rc
                OUTPUT_VARIABLE out
                ERROR_VARIABLE err)
if(NOT rc EQUAL 0)
    message(FATAL_ERROR "the benchmark regressed against this platform's baseline (${rc}):\n${err}\n${out}")
endif()

# Now a baseline ten times faster than the machine can go: every case is more
# than 25% "slower", and the run must fail.
file(WRITE "${WORK}/impossible.tsv"
     "# case<TAB>microseconds: impossible values\n"
     "utf8_valid_10k\t0.001\n"
     "line_count_10k\t0.001\n")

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
