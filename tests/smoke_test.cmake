execute_process(
    COMMAND "${DATARECALL_EXECUTABLE}"
    RESULT_VARIABLE exit_status
    OUTPUT_VARIABLE output
    ERROR_VARIABLE error_output
    TIMEOUT 5
)

if(NOT "${exit_status}" STREQUAL "0")
    message(FATAL_ERROR "DataRecall failed to run successfully (${exit_status}).\n${error_output}")
endif()

if(NOT "${error_output}" STREQUAL "")
    message(FATAL_ERROR "DataRecall wrote to standard error:\n${error_output}")
endif()

string(REPLACE "\r\n" "\n" output "${output}")
set(expected_output "DataRecall\nDeleted Doesn't Always Mean Gone.\n\nWelcome to DataRecall.\n")
if(NOT "${output}" STREQUAL "${expected_output}")
    message(FATAL_ERROR "Unexpected welcome output.\nExpected:\n${expected_output}\nActual:\n${output}")
endif()
