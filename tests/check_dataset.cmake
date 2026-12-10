# The dataset generator must give the same bytes for the same seed
# (docs/06 TC-INFRA-006). Run by CTest.
if(NOT GEN OR NOT WORK)
    message(FATAL_ERROR "check_dataset.cmake needs -DGEN and -DWORK")
endif()

file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")

execute_process(COMMAND "${GEN}" --kind D-S --seed 42 --out "${WORK}/a.md"
                RESULT_VARIABLE rc)
if(NOT rc EQUAL 0)
    message(FATAL_ERROR "first generation failed: ${rc}")
endif()
execute_process(COMMAND "${GEN}" --kind D-S --seed 42 --out "${WORK}/b.md"
                RESULT_VARIABLE rc)
if(NOT rc EQUAL 0)
    message(FATAL_ERROR "second generation failed: ${rc}")
endif()

file(SHA256 "${WORK}/a.md" hash_a)
file(SHA256 "${WORK}/b.md" hash_b)
if(NOT hash_a STREQUAL hash_b)
    message(FATAL_ERROR "same seed gave different bytes: ${hash_a} != ${hash_b}")
endif()

# A different seed must give a different document, or the seed means nothing.
execute_process(COMMAND "${GEN}" --kind D-S --seed 43 --out "${WORK}/c.md"
                RESULT_VARIABLE rc)
if(NOT rc EQUAL 0)
    message(FATAL_ERROR "third generation failed: ${rc}")
endif()
file(SHA256 "${WORK}/c.md" hash_c)
if(hash_a STREQUAL hash_c)
    message(FATAL_ERROR "different seeds gave the same bytes")
endif()

file(SIZE "${WORK}/a.md" size_a)
if(size_a LESS 9000)
    message(FATAL_ERROR "D-S is ${size_a} bytes, expected about 10 KB")
endif()

message(STATUS "dataset reproducible: ${hash_a} (${size_a} bytes)")
