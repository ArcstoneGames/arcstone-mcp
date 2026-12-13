# arcstone-mcp

Small C++ library for [Model Context Protocol](https://modelcontextprotocol.io) (MCP) servers.

## Use

```cpp
#include <arcstone/mcp.h>

arcstone::mcp::Server server({.name = "mythos", .version = "0.1.0"});
server.add_tool({
    .name = "query",
    .description = "Show where an ID is defined and what uses it",
    .parameters = {{.name = "project", .description = "Project folder"},
                   {.name = "id", .is_required = false}},
    .handler = [](const arcstone::mcp::Arguments& arguments) -> arcstone::mcp::ToolResult {
        const std::string project = arguments.string("project");
        return arcstone::mcp::text(answer); // or arcstone::mcp::error("no such ID")
    }});
return server.run_stdio();
```

Parameter types are `String` (the default), `Integer`, `Number`, `Boolean` and `StringList`.
The server checks the arguments of a call against them before the handler runs.

In CMake:

```cmake
add_subdirectory(external/arcstone-mcp)
target_link_libraries(my_tool PRIVATE arcstone::mcp)
```

## What it does

Tools only, over stdio, one call at a time. It serves clients that open with `initialize`
(revisions 2025-06-18 and 2025-11-25) and clients of revision 2026-07-28 (`server/discover`,
the revision on every request). Not offered: resources, prompts, progress, pagination,
message batches, HTTP.

While `run_stdio()` runs, only replies reach stdout: anything else printed there goes to stderr.

## Build and test

Needs CMake 3.28, Visual Studio 2026 (MSVC or clang) and [vcpkg](https://github.com/microsoft/vcpkg),
named by the `VCPKG_ROOT` environment variable.

```sh
cmake --workflow --preset msvc
cmake --workflow --preset clang
```

The library's one dependency is [nlohmann-json](https://github.com/nlohmann/json) (MIT),
private to it. The tests also use Catch2 (BSL-1.0).

## License

Apache-2.0: see [LICENSE](LICENSE). Every commit is signed off under the
[Developer Certificate of Origin](https://developercertificate.org).
