# arcstone_mcp_add_proxy(<name>)
#
# Adds the program <name>, which sits between an MCP client and a server so that
# the server can be rebuilt while the client is connected (see README.md).
# Windows only for now.
function(arcstone_mcp_add_proxy name)
    if(NOT WIN32)
        message(FATAL_ERROR "arcstone_mcp_add_proxy: Windows only for now")
    endif()
    add_executable(${name} "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../src/proxy/main.cpp")
    target_link_libraries(${name} PRIVATE arcstone_mcp_proxy)
    arcstone_mcp_set_warnings(${name})
    # A client may be running the program, which then cannot be overwritten.
    add_custom_command(TARGET ${name} PRE_LINK
        COMMAND "${CMAKE_COMMAND}" "-DPROGRAM=$<TARGET_FILE:${name}>"
            -P "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/MakeWayForProgram.cmake"
        VERBATIM)
endfunction()
