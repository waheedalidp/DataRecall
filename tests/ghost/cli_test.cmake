file(MAKE_DIRECTORY "${FIXTURE_DIR}/first" "${FIXTURE_DIR}/second")
file(WRITE "${FIXTURE_DIR}/reference.txt" "abc")
file(WRITE "${FIXTURE_DIR}/first/known.txt" "abc")
file(WRITE "${FIXTURE_DIR}/second/new.txt" "abc")
execute_process(
    COMMAND "${DATARECALL_EXECUTABLE}" find-copies "${FIXTURE_DIR}/reference.txt"
        "${FIXTURE_DIR}/first" "${FIXTURE_DIR}/second" "${FIXTURE_DIR}/first/."
        "${FIXTURE_DIR}/missing"
        --known "${FIXTURE_DIR}/first/known.txt" --threshold 8
    RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 15
)
if(NOT status EQUAL 2 OR NOT error STREQUAL "")
    message(FATAL_ERROR "Unexpected find-copies exit (${status}): ${error}")
endif()
string(REGEX MATCHALL "EXACT_MATCH" matches "${output}")
list(LENGTH matches match_count)
if(NOT match_count EQUAL 2)
    message(FATAL_ERROR "Expected two distinct exact matches, got ${match_count}")
endif()
foreach(expected IN ITEMS "known location" "newly discovered location"
    "Possible visual matches" "Authorized locations checked: 4/4" "UNKNOWN"
    "Scan status: INCOMPLETE" "Elapsed:")
    string(FIND "${output}" "${expected}" position)
    if(position EQUAL -1)
        message(FATAL_ERROR "Missing find-copies output: ${expected}")
    endif()
endforeach()
execute_process(
    COMMAND "${DATARECALL_EXECUTABLE}" find-copies "${FIXTURE_DIR}/reference.txt"
        "${FIXTURE_DIR}/first" --threshold 65
    RESULT_VARIABLE status OUTPUT_QUIET ERROR_VARIABLE error TIMEOUT 15
)
if(NOT status EQUAL 1 OR NOT error MATCHES "Usage:")
    message(FATAL_ERROR "Invalid threshold was accepted")
endif()
