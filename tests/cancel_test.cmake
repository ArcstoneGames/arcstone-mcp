# Runs SERVER with SESSION as its input, through a pipe and as a file: the calls
# that the session cancels stop, the last one does not, and every request is
# answered in its turn. The session does not end with a new line.
set(expected
    "\"id\":1,"
    "\"id\":2,.*\"cancelled\""
    "\"id\":\"2\",.*\"cancelled\""
    "\"id\":4,"
    "\"id\":5,.*\"waited\""
    "\"id\":6,")
list(JOIN expected "[^\n]*\n[^\n]*" expected)

function(check_replies source)
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "${source}: the server exited with ${result}:\n${errors}")
    endif()
    if(NOT output MATCHES "^[^\n]*${expected}[^\n]*\n$")
        message(FATAL_ERROR "${source}: unexpected replies:\n${output}")
    endif()
endfunction()

execute_process(COMMAND "${CMAKE_COMMAND}" -E cat "${SESSION}"
    COMMAND "${SERVER}"
    OUTPUT_VARIABLE output
    ERROR_VARIABLE errors
    RESULT_VARIABLE result)
check_replies("a pipe")

execute_process(COMMAND "${SERVER}"
    INPUT_FILE "${SESSION}"
    OUTPUT_VARIABLE output
    ERROR_VARIABLE errors
    RESULT_VARIABLE result)
check_replies("a file")
