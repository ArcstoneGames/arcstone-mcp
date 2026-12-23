// Copyright 2026 Arcstone Games
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <chrono>
#include <optional>
#include <string>

namespace arcstone::mcp {

enum class ERead {
    Line,
    Closed, // whoever writes to it ended, or closed its end
    TimedOut
};

#ifdef _WIN32
using FileHandle = void*; // a Windows HANDLE
#else
using FileHandle = int; // a file descriptor
#endif

// Reads lines from a pipe, or from a file or a console.
class LineReader {
public:
    // The file has to stay open for as long as this reads.
    explicit LineReader(FileHandle file) : file_(file) {}

    // The next line, without its '\n'. Waits for as long as it takes when there
    // is no time limit. When it says Closed, line is what came after the last
    // '\n': nothing, as a rule.
    ERead read_line(std::string& line, std::optional<std::chrono::milliseconds> time_limit = std::nullopt);

    // Whether a time limit is kept. Not on a Windows console, where a read waits
    // until somebody types.
    bool has_time_limits() const;

private:
    using Clock = std::chrono::steady_clock;

    // Adds what there is to received_. Returns why there is nothing, if so.
    std::optional<ERead> receive(std::optional<Clock::time_point> deadline);

    FileHandle file_;
    std::string received_; // read and not returned yet
};

} // namespace arcstone::mcp
