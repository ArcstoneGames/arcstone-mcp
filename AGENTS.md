# arcstone-mcp

A small C++20 library for Model Context Protocol (MCP) servers that offer tools over stdio, and a proxy that lets a server be rebuilt while a client is connected. [`README.md`](README.md) says how to use it, what it does and does not do, and its limits. Read it before starting work, and keep it true when you change the behavior or the API.

It is open source under the Apache License 2.0 (see [`LICENSE`](LICENSE)). Every dependency and every file in the repo must be compatible with it and redistributable. Contributions are accepted under the Developer Certificate of Origin (DCO): every commit carries a `Signed-off-by` line.

## Where things are

* `include/arcstone/mcp.h`: the whole public API.
* `src/`: the server. `src/proxy/`: the proxy, Windows only for now.
* `cmake/`: `arcstone_mcp_add_proxy`, for the projects that use the proxy.
* `.github/workflows/`: GitHub builds and tests every preset, Linux included, for pull requests and pushes to `main`.
* `tests/`: Catch2 tests of the server and of the proxy, and a stdio test run by CMake.

## Rules for agents

* Sign off every commit (`git commit -s`).
* Push only when the owner asks.
* The full check is both Windows workflows, which build and test Debug and Release: `cmake --workflow --preset windows-msvc` and `cmake --workflow --preset windows-clang`. Never commit before it has passed on the code to commit, even if the review is already approved. A change to `.md` files only needs no check.
* Do not make the owner wait for the tests to see a review. Start the full check as a background process, then create the review right away with the check marked as started. Give the owner the review's link in your reply and end your turn. When the check ends, report its result in the review and in a short reply.
* Do not change the code while the check runs: its result would be for other code. If it fails, fix the problem, run it again and push a new round.
* Every C++ file you write or change is formatted with clang-format before you start the full check. The Layout section of [`.claude/rules/cpp.md`](.claude/rules/cpp.md) says how, and what the hook in Claude Code does for you.
* Check a dependency's license is compatible with Apache-2.0 before adding it.
* The library serves any project: no name, type or rule of one project that uses it goes into the code, the examples or the docs.
* When priorities conflict, ask instead of deciding.
* Before building a part, say what it replaces, in lines, and what uses it today. A part that only serves a later step waits for that step, unless the owner asks for it now.

## Coding conventions

The rules for code are in [`.claude/rules/coding-style.md`](.claude/rules/coding-style.md) and [`.claude/rules/cpp.md`](.claude/rules/cpp.md). Claude Code loads these files when it opens a C++ file. Read them yourself before writing or reviewing C++ in any other way, such as reading a diff, or with another tool.

## API design

* The API stays clean for its users: one obvious include, a short call site, no namespaces to open, `using` lines or objects to pass around.
* Show the user's side first (include, declaration, call site), get it agreed, then implement exactly that.
* nlohmann-json stays private: no public header includes it or names its types.
* No extra layers or build targets until something needs them.
* While an API is still changing, build one preset; start the full check when you create the review.
