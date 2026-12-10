# The performance gate must fail a build that got more than 25% slower
# (docs/06 TC-INFRA-005, docs/05 §5.11). Run by CTest against the real
# benchmark program, with a baseline that is deliberately too fast.
if(NOT BENCH OR NOT WORK)
    message(FATAL_ERROR "check_bench_gate.cmake needs -DBENCH and -DWORK")
endif()

file(MAKE_DIRECTORY "${WORK}")

# A real baseline first: the program must be able to write one and pass its
# own gate against it.
execute_process(COMMAND "${BENCH}" --write-baseline "${WORK}/baseline.tsv"
                RESULT_VARIABLE rc
                OUTPUT_VARIABLE out)
if(NOT rc EQUAL 0)
    message(FATAL_ERROR "writing a baseline failed: ${rc}\n${out}")
endif()
if(NOT EXISTS "${WORK}/baseline.tsv")
    message(FATAL_ERROR "no baseline was written")
endif()

execute_process(COMMAND "${BENCH}" --baseline "${WORK}/baseline.tsv" --max-regression 1000000
                RESULT_VARIABLE rc)
if(NOT rc EQUAL 0)
    message(FATAL_ERROR "the program failed against its own baseline: ${rc}")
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
