// Copyright 2026 Arcstone Games
// SPDX-License-Identifier: Apache-2.0
// The server behind the proxy in proxy_tests.cpp. It is built several times,
// each with its own FAKE_SERVER_BUILD, to stand for successive builds of one
// program: "broken" ends at once and "silent" never answers.
#include "arcstone/mcp.h"

#include <chrono>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <string>
#include <string_view>
#include <thread>

#include <fcntl.h>
#include <io.h>
#include <process.h>

namespace mcp = arcstone::mcp;

int main(int argument_count, char** arguments) {
    constexpr std::string_view build = FAKE_SERVER_BUILD;
    if (build == "broken") {
        return 1;
    }
    if (build == "silent") {
        std::this_thread::sleep_for(std::chrono::minutes(5));
        return 1;
    }

    bool is_initialized = false; // whether notifications/initialized came
    mcp::Server server({.name = "fake", .version = std::string(build)});
    server.add_tool({.name = "build", .description = "", .parameters = {}, .handler = [&](const mcp::Arguments&) {
                         return mcp::text(std::string(build));
                     }});
    server.add_tool(
        {.name = "is_initialized", .description = "", .parameters = {}, .handler = [&](const mcp::Arguments&) {
             return mcp::text(is_initialized ? "yes" : "no");
         }});
    server.add_tool({.name = "arguments", .description = "", .parameters = {}, .handler = [&](const mcp::Arguments&) {
                         std::string text;
                         for (int index = 1; index < argument_count; ++index) {
                             text += std::string("[") + arguments[index] + "]";
                         }
                         return mcp::text(text);
                     }});
    server.add_tool({.name = "process_id", .description = "", .parameters = {}, .handler = [](const mcp::Arguments&) {
                         return mcp::text(std::to_string(_getpid()));
                     }});
    server.add_tool({.name = "large", .description = "", .parameters = {}, .handler = [](const mcp::Arguments&) {
                         return mcp::text(std::string(1'000'000, 'x'));
                     }});
    server.add_tool({.name = "hang", .description = "", .parameters = {}, .handler = [](const mcp::Arguments&) {
                         std::this_thread::sleep_for(std::chrono::minutes(5));
                         return mcp::text("");
                     }});
    // Leaves a trace in the file, then ends without a reply.
    server.add_tool({.name = "crash",
                     .description = "",
                     .parameters = {{.name = "file"}},
                     .handler = [](const mcp::Arguments& given) -> mcp::ToolResult {
                         std::ofstream(given.string("file"), std::ios::app | std::ios::binary) << "ran\n";
                         std::_Exit(3);
                     }});

    server.add_tool({.name = "wait_for_cancellation",
                     .description = "",
                     .parameters = {},
                     .handler = [](const mcp::Arguments& given) {
                         for (int count = 0; count < 1000; ++count) {
                             if (given.is_cancelled()) {
                                 return mcp::text("cancelled");
                             }
                             std::this_thread::sleep_for(std::chrono::milliseconds(10));
                         }
                         return mcp::text("not cancelled");
                     }});
    server.add_tool({.name = "work", .description = "", .parameters = {}, .handler = [](const mcp::Arguments& given) {
                         given.report_progress(1, 2);
                         return mcp::text("worked");
                     }});
    if (argument_count == 2 && arguments[1] == std::string_view("run_stdio")) {
        return server.run_stdio();
    }

    // run() with a look at the notifications, which the library ignores.
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
    std::string line;
    while (std::getline(std::cin, line)) {
        is_initialized = is_initialized || line.find("notifications/initialized") != std::string::npos;
        if (const auto reply = server.handle(line)) {
            std::cout << *reply << '\n' << std::flush;
        }
    }
    return 0;
}
