find_package(Catch2 3 CONFIG REQUIRED)
include(Catch)

add_executable(arcstone_mcp_tests server_tests.cpp)
target_include_directories(arcstone_mcp_tests PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(arcstone_mcp_tests PRIVATE arcstone::mcp Catch2::Catch2WithMain nlohmann_json::nlohmann_json)
arcstone_mcp_set_warnings(arcstone_mcp_tests)
catch_discover_tests(arcstone_mcp_tests)

# A server on the real stdin and stdout, with a tool that prints to stdout, one
# that waits until it is cancelled and one that reports its progress.
add_executable(noisy_server noisy_server.cpp)
target_link_libraries(noisy_server PRIVATE arcstone::mcp)
arcstone_mcp_set_warnings(noisy_server)
add_test(NAME stdio.only_replies_reach_stdout
    COMMAND "${CMAKE_COMMAND}" "-DSERVER=$<TARGET_FILE:noisy_server>"
        "-DSESSION=${CMAKE_CURRENT_SOURCE_DIR}/noisy_session.jsonl"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/stdio_test.cmake")
add_test(NAME stdio.a_cancelled_call_can_stop
    COMMAND "${CMAKE_COMMAND}" "-DSERVER=$<TARGET_FILE:noisy_server>"
        "-DSESSION=${CMAKE_CURRENT_SOURCE_DIR}/cancelled_session.jsonl"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cancel_test.cmake")
add_test(NAME stdio.a_call_reports_its_progress
    COMMAND "${CMAKE_COMMAND}" "-DSERVER=$<TARGET_FILE:noisy_server>"
        "-DSESSION=${CMAKE_CURRENT_SOURCE_DIR}/progress_session.jsonl"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/progress_test.cmake")

# The proxy, with a server program that the tests replace.
if(WIN32)
    arcstone_mcp_add_proxy(fake_mcp_proxy)
    foreach(build IN ITEMS first second broken silent)
        add_executable(fake_server_${build} fake_server.cpp)
        target_compile_definitions(fake_server_${build} PRIVATE "FAKE_SERVER_BUILD=\"${build}\"")
        target_link_libraries(fake_server_${build} PRIVATE arcstone::mcp)
        arcstone_mcp_set_warnings(fake_server_${build})
    endforeach()

    add_executable(arcstone_mcp_proxy_tests proxy_tests.cpp)
    target_include_directories(arcstone_mcp_proxy_tests PRIVATE "${PROJECT_SOURCE_DIR}/src")
    target_link_libraries(arcstone_mcp_proxy_tests PRIVATE
        arcstone_mcp_proxy Catch2::Catch2WithMain nlohmann_json::nlohmann_json)
    # What the project built by a test is configured with: what this one is.
    set(project_options "-G \"${CMAKE_GENERATOR}\"")
    if(CMAKE_GENERATOR_PLATFORM)
        string(APPEND project_options " -A ${CMAKE_GENERATOR_PLATFORM}")
    endif()
    if(CMAKE_GENERATOR_TOOLSET)
        string(APPEND project_options " -T ${CMAKE_GENERATOR_TOOLSET}")
    endif()
    string(APPEND project_options " \"-Dnlohmann_json_DIR=${nlohmann_json_DIR}\"")
    target_compile_definitions(arcstone_mcp_proxy_tests PRIVATE
        "PROXY=\"$<TARGET_FILE:fake_mcp_proxy>\""
        "FIRST_SERVER=\"$<TARGET_FILE:fake_server_first>\""
        "SECOND_SERVER=\"$<TARGET_FILE:fake_server_second>\""
        "BROKEN_SERVER=\"$<TARGET_FILE:fake_server_broken>\""
        "SILENT_SERVER=\"$<TARGET_FILE:fake_server_silent>\""
        "PROXY_TESTS_FOLDER=\"${CMAKE_CURRENT_BINARY_DIR}/proxy/$<CONFIG>\""
        "CMAKE_PROGRAM=\"${CMAKE_COMMAND}\""
        "PROXY_PROJECT=\"${CMAKE_CURRENT_SOURCE_DIR}/proxy_project\""
        "PROXY_PROJECT_BUILD=\"${CMAKE_CURRENT_BINARY_DIR}/proxy_project/$<CONFIG>\""
        "PROXY_PROJECT_OPTIONS=R\"~(${project_options})~\""
        "BUILD_CONFIGURATION=\"$<CONFIG>\"")
    add_dependencies(arcstone_mcp_proxy_tests
        fake_mcp_proxy fake_server_first fake_server_second fake_server_broken fake_server_silent)
    arcstone_mcp_set_warnings(arcstone_mcp_proxy_tests)
    catch_discover_tests(arcstone_mcp_proxy_tests)
endif()
