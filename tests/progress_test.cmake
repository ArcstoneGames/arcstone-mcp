# Runs SERVER with SESSION as its input: a call that asks for its progress gets
# it before its reply, under its own token, and only what is further than before.
# The last call asks for none and gets none.
set(progress "{\"jsonrpc\":\"2.0\",\"method\":\"notifications/progress\",\"params\":{\"progressToken\":")
set(expected
    "[^\n]*\"id\":1,[^\n]*"
    "${progress}7,\"progress\":2,\"total\":4}}"
    "${progress}7,\"progress\":4,\"total\":4}}"
    "[^\n]*\"id\":2,[^\n]*\"worked\"[^\n]*"
    "${progress}\"seven\",\"progress\":2,\"total\":4}}"
    "${progress}\"seven\",\"progress\":4,\"total\":4}}"
    "[^\n]*\"id\":3,[^\n]*\"worked\"[^\n]*"
    "[^\n]*\"id\":4,[^\n]*\"worked\"[^\n]*")
list(JOIN expected "\r?\n" expected)
execute_process(COMMAND "${SERVER}"
    INPUT_FILE "${SESSION}"
    OUTPUT_VARIABLE output
    ERROR_VARIABLE errors
    RESULT_VARIABLE result)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "the server exited with ${result}:\n${errors}")
endif()
if(NOT output MATCHES "^${expected}\r?\n$")
    message(FATAL_ERROR "unexpected output:\n${output}")
endif()
