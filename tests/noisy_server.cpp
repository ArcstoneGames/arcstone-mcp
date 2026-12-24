// Copyright 2026 Arcstone Games
// SPDX-License-Identifier: Apache-2.0
// A server on the real stdin and stdout, for the tests run by CMake.
#include "arcstone/mcp.h"

#include <chrono>
#include <cstdio>
#include <iostream>
#include <thread>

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
    server.add_tool({.name = "wait",
                     .description = "Waits until it is cancelled, or for the time given",
                     .parameters = {{.name = "milliseconds", .type = arcstone::mcp::EType::Integer}},
                     .handler = [](const arcstone::mcp::Arguments& arguments) -> arcstone::mcp::ToolResult {
                         const auto end_time = std::chrono::steady_clock::now() +
                                               std::chrono::milliseconds(arguments.integer("milliseconds"));
                         const arcstone::mcp::Arguments copy = arguments;
                         while (!copy.is_cancelled()) {
                             if (std::chrono::steady_clock::now() >= end_time) {
                                 return arcstone::mcp::text("waited");
                             }
                             std::this_thread::sleep_for(std::chrono::milliseconds(1));
                         }
                         // Whoever asks again gets the same answer.
                         return arcstone::mcp::text(arguments.is_cancelled() ? "cancelled" : "forgotten");
                     }});
    server.add_tool({.name = "work",
                     .description = "Reports its progress",
                     .parameters = {},
                     .handler = [](const arcstone::mcp::Arguments& arguments) -> arcstone::mcp::ToolResult {
                         arguments.report_progress(2, 4);
                         std::this_thread::sleep_for(std::chrono::milliseconds(150)); // the next may be sent
                         arguments.report_progress(2, 4);
                         arguments.report_progress(1, 4);
                         arguments.report_progress(4, 4);
                         return arcstone::mcp::text("worked");
                     }});
    return server.run_stdio();
}
