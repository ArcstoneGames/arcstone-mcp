// Copyright 2026 Arcstone Games
// SPDX-License-Identifier: Apache-2.0
#pragma once

// Where a proxy keeps its copies of the server program:
//
//   <temporary folder>/<proxy name>/<process id>.lock
//   <temporary folder>/<proxy name>/<process id>/<copy number>/<program>
//
// A proxy holds its lock file open for as long as it runs. Windows closes it
// even when the proxy is killed, so a folder whose lock can be opened is a
// leftover, and the next proxy to start deletes it.

#include "windows_handle.h"

#include <filesystem>
#include <string>

namespace arcstone::mcp::proxy {

class Copies {
public:
    // Deletes the leftovers of proxies of that name and makes a folder for this
    // one. Throws std::filesystem::filesystem_error if it cannot.
    explicit Copies(const std::filesystem::path& proxy_name);
    ~Copies();
    Copies(const Copies&) = delete;
    Copies& operator=(const Copies&) = delete;

    // Copies the program. Returns an empty path and says why if it cannot, as
    // when the program is being written.
    std::filesystem::path add(const std::filesystem::path& program, std::string& reason);

    // Deletes a copy that add() returned and that no longer runs.
    void remove(const std::filesystem::path& copy);

private:
    std::filesystem::path folder_;
    Handle lock_;
    int copy_count_ = 0;
};

} // namespace arcstone::mcp::proxy
