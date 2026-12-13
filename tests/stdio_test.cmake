# Runs SERVER with SESSION as its input: stdout holds the two replies and
# nothing else, and what the tool printed is on stderr.
execute_process(COMMAND "${SERVER}"
    INPUT_FILE "${SESSION}"
    OUTPUT_VARIABLE output
    ERROR_VARIABLE errors
    RESULT_VARIABLE result)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "the server exited with ${result}:\n${errors}")
endif()
if(NOT output MATCHES "^{[^\n]*\"id\":1[^\n]*}\r?\n{[^\n]*\"id\":2[^\n]*\"done\"[^\n]*}\r?\n$")
    message(FATAL_ERROR "unexpected stdout:\n${output}")
endif()
foreach(printed IN ITEMS "printed by the C library" "printed by the C\\+\\+ library")
    if(NOT errors MATCHES "${printed}")
        message(FATAL_ERROR "'${printed}' is not on stderr:\n${errors}")
    endif()
endforeach()
