file(MAKE_DIRECTORY "${FIXTURE_DIR}/nested")
file(WRITE "${FIXTURE_DIR}/example.txt" "abc")
file(WRITE "${FIXTURE_DIR}/nested/copy.bin" "abc")
execute_process(
    COMMAND "${DATARECALL_EXECUTABLE}" scan "${FIXTURE_DIR}"
    RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 10
)
if(NOT status EQUAL 0 OR NOT error STREQUAL "")
    message(FATAL_ERROR "CLI fixture scan failed (${status}): ${error}")
endif()
foreach(expected IN ITEMS
    "Authorized scan directory:" "Files discovered: 2" "Files fingerprinted: 2"
    "Unreadable or skipped files: 0" "Unreadable or skipped entries: 0"
    "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"
    "example.txt" "nested/copy.bin" "Identical fingerprint groups:"
    "Scan status: COMPLETE" "Elapsed:"
)
    string(FIND "${output}" "${expected}" position)
    if(position EQUAL -1)
        message(FATAL_ERROR "Missing expected CLI output: ${expected}")
    endif()
endforeach()
execute_process(
    COMMAND "${DATARECALL_EXECUTABLE}" scan "${FIXTURE_DIR}/missing"
    RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 10
)
if(NOT status EQUAL 2 OR NOT output MATCHES "Scan status: INCOMPLETE" OR error STREQUAL "")
    message(FATAL_ERROR "CLI failed to report a missing directory")
endif()
execute_process(
    COMMAND "${DATARECALL_EXECUTABLE}" scan
    RESULT_VARIABLE status OUTPUT_QUIET ERROR_VARIABLE error TIMEOUT 10
)
if(NOT status EQUAL 1 OR NOT error MATCHES "Usage:")
    message(FATAL_ERROR "CLI failed to reject a missing scan path")
endif()
