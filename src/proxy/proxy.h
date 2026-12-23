// Copyright 2026 Arcstone Games
// SPDX-License-Identifier: Apache-2.0
#pragma once

// Sits between an MCP client and a server on stdio. It runs a copy of the
// server program, so that the program can be rebuilt while a client is
// connected. It switches to the new build at the next request, or soon after the
// build when there is none, and tells the client that the tools may have changed.

#include <string>
#include <vector>

namespace arcstone::mcp::proxy {

// command is the server program and its arguments. Returns when the client
// closes stdin, with the exit code.
int run(const std::vector<std::wstring>& command);

} // namespace arcstone::mcp::proxy
