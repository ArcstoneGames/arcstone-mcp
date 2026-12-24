cmake_minimum_required(VERSION 3.28)

project(arcstone-mcp
    VERSION 0.1.0
    DESCRIPTION "Small C++ library for Model Context Protocol (MCP) servers"
    LANGUAGES CXX)

# Off when another project adds this one as a subdirectory.
option(ARCSTONE_MCP_BUILD_TESTS "Build the arcstone-mcp tests" ${PROJECT_IS_TOP_LEVEL})

# nlohmann-json is private: users of the library do not see it.
find_package(nlohmann_json CONFIG REQUIRED)

function(arcstone_mcp_set_warnings target)
    if(MSVC)
        # MSVC and clang-cl both take the MSVC-style flags.
        target_compile_options(${target} PRIVATE /W4 /WX /permissive- /utf-8)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Werror)
    endif()
endfunction()

add_library(arcstone_mcp STATIC
    src/client_input.cpp
    src/client_input.h
    src/line_reader.cpp
    src/line_reader.h
    src/progress.h
    src/protocol.h
    src/server.cpp
    src/stdio.cpp
    include/arcstone/mcp.h)
add_library(arcstone::mcp ALIAS arcstone_mcp)
if(WIN32)
    target_sources(arcstone_mcp PRIVATE src/line_reader_windows.cpp)
else()
    target_sources(arcstone_mcp PRIVATE src/line_reader_posix.cpp)
endif()
target_include_directories(arcstone_mcp PUBLIC include)
target_compile_features(arcstone_mcp PUBLIC cxx_std_20)
target_link_libraries(arcstone_mcp PRIVATE nlohmann_json::nlohmann_json)
arcstone_mcp_set_warnings(arcstone_mcp)

# The proxy, all but its main. A project adds the program itself, under a name of
# its own, with arcstone_mcp_add_proxy; without it, none of this is built.
include(cmake/ArcstoneMcpProxy.cmake)
if(WIN32)
    add_library(arcstone_mcp_proxy STATIC EXCLUDE_FROM_ALL
        src/proxy/copies.cpp
        src/proxy/copies.h
        src/proxy/process.h
        src/proxy/process_windows.cpp
        src/proxy/proxy.cpp
        src/proxy/proxy.h
        src/proxy/tool_list.cpp
        src/proxy/tool_list.h
        src/proxy/windows_handle.h)
    target_compile_features(arcstone_mcp_proxy PUBLIC cxx_std_20)
    target_link_libraries(arcstone_mcp_proxy PRIVATE arcstone::mcp nlohmann_json::nlohmann_json)
    arcstone_mcp_set_warnings(arcstone_mcp_proxy)
endif()

if(ARCSTONE_MCP_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
