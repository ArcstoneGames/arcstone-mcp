// Copyright 2026 Arcstone Games
// SPDX-License-Identifier: Apache-2.0
// What does not depend on the system: see line_reader_windows.cpp and
// line_reader_posix.cpp for the rest.
#include "line_reader.h"

#include <cstddef>
#include <utility>

namespace arcstone::mcp {

ERead LineReader::read_line(std::string& line, std::optional<std::chrono::milliseconds> time_limit) {
    const auto deadline = time_limit ? std::optional(Clock::now() + *time_limit) : std::nullopt;
    std::size_t searched = 0;
    for (;;) {
        const std::size_t end = received_.find('\n', searched);
        if (end != std::string::npos) {
            line.assign(received_, 0, end);
            received_.erase(0, end + 1);
            return ERead::Line;
        }
        searched = received_.size();
        if (const auto nothing = receive(deadline)) {
            if (*nothing == ERead::Closed) {
                line = std::exchange(received_, {});
            }
            return *nothing;
        }
    }
}

} // namespace arcstone::mcp
