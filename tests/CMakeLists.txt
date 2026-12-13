find_package(Catch2 3 CONFIG REQUIRED)
include(Catch)

add_executable(arcstone_mcp_tests server_tests.cpp)
target_include_directories(arcstone_mcp_tests PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(arcstone_mcp_tests PRIVATE arcstone::mcp Catch2::Catch2WithMain nlohmann_json::nlohmann_json)
arcstone_mcp_set_warnings(arcstone_mcp_tests)
catch_discover_tests(arcstone_mcp_tests)

# A server on the real stdin and stdout, with a tool that prints to stdout.
add_executable(noisy_server noisy_server.cpp)
target_link_libraries(noisy_server PRIVATE arcstone::mcp)
arcstone_mcp_set_warnings(noisy_server)
add_test(NAME stdio.only_replies_reach_stdout
    COMMAND "${CMAKE_COMMAND}" "-DSERVER=$<TARGET_FILE:noisy_server>"
        "-DSESSION=${CMAKE_CURRENT_SOURCE_DIR}/noisy_session.jsonl"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/stdio_test.cmake")
