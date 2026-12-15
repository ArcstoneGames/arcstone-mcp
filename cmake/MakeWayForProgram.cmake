# Makes way for the linker to write PROGRAM, which may be running: Windows
# refuses to overwrite or delete a running program but lets it be renamed.
# Earlier ones that no longer run are deleted.
cmake_minimum_required(VERSION 3.28)

if(EXISTS "${PROGRAM}")
    string(TIMESTAMP now "%Y%m%d%H%M%S%f" UTC)
    file(RENAME "${PROGRAM}" "${PROGRAM}.${now}.old")
endif()
file(GLOB old_programs LIST_DIRECTORIES false "${PROGRAM}.*.old")
foreach(old_program IN LISTS old_programs)
    # Fails, without stopping the build, for one that still runs.
    execute_process(COMMAND "${CMAKE_COMMAND}" -E rm -f "${old_program}" OUTPUT_QUIET ERROR_QUIET)
endforeach()
