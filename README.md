# arcstone-mcp

Small C++ library for [Model Context Protocol](https://modelcontextprotocol.io) (MCP) servers.

## Use

```cpp
#include <arcstone/mcp.h>

arcstone::mcp::Server server({.name = "my_project_mcp", .version = "0.1.0"});
server.add_tool({
    .name = "query",
    .description = "Show where an ID is defined and what uses it",
    .is_read_only = true,
    .parameters = {{.name = "project", .description = "Project folder"},
                   {.name = "id", .is_required = false}},
    .handler = [](const arcstone::mcp::Arguments& arguments) -> arcstone::mcp::ToolResult {
        const std::string project = arguments.string("project");
        return arcstone::mcp::text(answer); // or arcstone::mcp::error("no such ID")
    }});
return server.run_stdio();
```

Parameter types are `String` (the default), `Integer`, `Number`, `Boolean` and `StringList`.
A `String` can list its `allowed_values`, such as `{"debug", "info", "error"}`.
The server checks the arguments of a call against all this before the handler runs.

What a model should know about the whole server, such as when to look for its tools, goes in
`.instructions`, next to the name and the version. Keep it short: Claude Code, for one, cuts a long
text.

Set `is_read_only` on a tool that changes nothing: a client may then allow it where it refuses
others, as Claude Code does in plan mode. Calls still run one at a time.

A tool that takes long can stop when the client cancels its call, as when the user interrupts it:

```cpp
.handler = [](const arcstone::mcp::Arguments& arguments) {
    while (is_waiting()) {
        if (arguments.is_cancelled()) {
            return arcstone::mcp::error("cancelled: nothing was changed");
        }
        // wait a little, or do a part of the work
    }
    return arcstone::mcp::text(answer);
}
```

Asking costs little. Do it on the thread that the handler was called on, and only during the call. A
tool that never asks runs to its end. A cancelled call still gets its answer, which the protocol tells
clients to ignore. This works with `run_stdio()` only: elsewhere `is_cancelled()` is always false.

Such a tool can also say how far it is, in any unit, which Claude Code, for one, shows as a bar:

```cpp
arguments.report_progress(written_bytes, total_bytes);
```

Report as often as you like, on the handler's thread as well. The client gets at most ten reports a
second, each further than the last, and none if it did not ask for them.

In CMake:

```cmake
add_subdirectory(external/arcstone-mcp)
target_link_libraries(my_tool PRIVATE arcstone::mcp)
```

## What it does

Tools only, over stdio, one call at a time. It serves clients that open with `initialize`
(revisions 2025-06-18 and 2025-11-25) and clients of revision 2026-07-28 (`server/discover`,
the revision on every request). Not offered: resources, prompts, pagination, message batches,
HTTP.

While `run_stdio()` runs, only messages to the client reach stdout: anything else printed there goes
to stderr.

## Rebuild a server while a client is connected

A client keeps its server running, and Windows does not let a running program be overwritten.
The proxy sits between the two, runs a copy of the server, switches to a new build and tells the
client that the tools may have changed:

```
client  <-- stdio -->  my_tool_mcp_proxy.exe  <-- stdio -->  copy of my_tool.exe
```

In CMake, under a name of your own, which is also the name of its messages and of its folder of
copies:

```cmake
arcstone_mcp_add_proxy(my_tool_mcp_proxy)
```

Give the client the proxy as its command, and the server's whole command as the arguments:

```json
{"command": "my_tool_mcp_proxy.exe", "args": ["my_tool.exe", "mcp"]}
```

- Messages pass through unchanged, except that the proxy adds `listChanged` to what a server with
  tools says it can do. It answers `subscriptions/listen` and messages that are not valid JSON-RPC
  itself.
- Before each request, and every second while there is none, it compares the date and size of the
  server program with those of its copy.
  A new build is started and has to answer before the old one is stopped; until it does, the old
  one answers and the proxy says why on stderr.
- After a switch it sends `notifications/tools/list_changed`, whether or not the tools differ. A client
  that supports it asks for the list again, and so sees new tools without reconnecting.
- A client reads the `instructions` only when it connects. It gets changed ones once it reconnects.
- A new server gets the `initialize` message of the client again, if there was one.
- If the client cancels the call that is under way, the server is told at once. Whatever else the
  client sends during a call waits until it is over.
- If the server ends during a call, the client gets an error. The call is not made again.
- The copies are in `<temporary folder>/<proxy name>`. They are deleted when the client leaves, or
  by the next proxy of that name if this one was killed. The server ends with the proxy.
- The proxy can be rebuilt while it runs. Clients use the new one once they reconnect.

Limits: Windows only for now. Only the `.exe` is copied, not DLLs beside it. The server must not
send messages on its own: between two requests they wait for the next one, and a request of the
server to the client is never answered while a call is under way.

## Build and test

Needs CMake 3.28 and [vcpkg](https://github.com/microsoft/vcpkg), named by the `VCPKG_ROOT`
environment variable. On Windows, also Visual Studio 2026 (MSVC or clang); on Linux, clang and Ninja.

```sh
cmake --workflow --preset windows-msvc
cmake --workflow --preset windows-clang
cmake --workflow --preset linux-clang   # the server, without the proxy
```

The library's one dependency is [nlohmann-json](https://github.com/nlohmann/json) (MIT),
private to it. The tests also use Catch2 (BSL-1.0).

## License

Apache-2.0: see [LICENSE](LICENSE). Every commit is signed off under the
[Developer Certificate of Origin](https://developercertificate.org).
