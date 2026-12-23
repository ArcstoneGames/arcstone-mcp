// Copyright 2026 Arcstone Games
// SPDX-License-Identifier: Apache-2.0
#pragma once

// Windows only for now (line_reader_windows.cpp).

#include <chrono>
#include <optional>
#include <string>

namespace arcstone::mcp::proxy {

enum class ERead {
    Line,
    Closed, // whoever writes to it ended, or closed its end
    TimedOut
};

// Reads lines from a pipe.
class LineReader {
public:
    // pipe is a Windows HANDLE, which has to stay open for as long as this reads.
    explicit LineReader(void* pipe);

    // The next line, without its '\n'. Waits for as long as it takes when there
    // is no time limit, or when what it reads is not a pipe but a console or a
    // file.
    ERead read_line(std::string& line, std::optional<std::chrono::milliseconds> time_limit = std::nullopt);

private:
    void* pipe_;
    bool is_pipe_;
    std::string received_; // read and not returned yet
};

} // namespace arcstone::mcp::proxy
