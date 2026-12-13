// Copyright 2026 Arcstone Games
// SPDX-License-Identifier: Apache-2.0
#include "arcstone/mcp.h"

#include <cstdio>
#include <iostream>

int main() {
    arcstone::mcp::Server server({.name = "noisy", .version = "1"});
    server.add_tool({.name = "shout",
                     .description = "Prints on stdout while it works",
                     .parameters = {},
                     .handler = [](const arcstone::mcp::Arguments&) -> arcstone::mcp::ToolResult {
                         std::fputs("printed by the C library\n", stdout);
                         std::cout << "printed by the C++ library\n" << std::flush;
                         return arcstone::mcp::text("done");
                     }});
    return server.run_stdio();
}
