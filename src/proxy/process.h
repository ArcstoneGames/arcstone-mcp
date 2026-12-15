// Copyright 2026 Arcstone Games
// SPDX-License-Identifier: Apache-2.0
#pragma once

// A program run by this one, which talks to it in lines on its stdin and
// stdout. Windows only for now (process_windows.cpp).

#include <chrono>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace arcstone::mcp::proxy {

enum class ERead {
    Line,
    Closed, // the program ended, or closed its stdout
    TimedOut
};

class Process {
public:
    // Runs the program with the working folder, the environment and the stderr
    // of this one. If this one ends, however it does, the program is ended too.
    // Returns nullptr and says why if it cannot be run.
    static std::unique_ptr<Process> start(const std::filesystem::path& program,
                                          const std::vector<std::wstring>& arguments, std::string& reason);

    // Stops it: see stop().
    ~Process();
    Process(const Process&) = delete;
    Process& operator=(const Process&) = delete;

    // Adds the end of the line. False if the program no longer reads.
    bool write_line(std::string_view line);

    // The next line, without its '\n'. Waits for as long as it takes when there
    // is no time limit.
    ERead read_line(std::string& line, std::optional<std::chrono::milliseconds> time_limit = std::nullopt);

    bool is_running() const;

    // Closes its stdin, which tells a server to leave, and ends it if it has not
    // left after a while. Returns its exit code.
    int stop();

    // Ends it at once.
    void kill();

private:
    struct Handles;
    explicit Process(std::unique_ptr<Handles> handles);

    std::unique_ptr<Handles> handles_;
    std::string received_; // read from the program and not returned yet
};

} // namespace arcstone::mcp::proxy
