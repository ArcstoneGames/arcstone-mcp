# A project that has a proxy, for the test that rebuilds one while it runs.
cmake_minimum_required(VERSION 3.28)
project(proxy_project LANGUAGES CXX)

add_subdirectory(../.. arcstone-mcp)
arcstone_mcp_add_proxy(rebuilt_proxy)
# One folder whatever the configuration.
set_target_properties(rebuilt_proxy PROPERTIES RUNTIME_OUTPUT_DIRECTORY "$<1:${CMAKE_BINARY_DIR}/bin>")
# Another NUMBER makes the program out of date.
target_compile_definitions(rebuilt_proxy PRIVATE "NUMBER=${NUMBER}")
