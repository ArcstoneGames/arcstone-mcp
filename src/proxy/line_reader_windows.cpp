// Copyright 2026 Arcstone Games
// SPDX-License-Identifier: Apache-2.0
#include "line_reader.h"
#include "windows_handle.h"

#include <algorithm>
#include <cstddef>
#include <vector>

namespace arcstone::mcp::proxy {

namespace {

// How often a read with a time limit looks for data: often at first, as a reply
// may be about to come, then less and less, as a client may be idle for hours.
constexpr std::chrono::milliseconds shortest_poll_interval{2};
constexpr std::chrono::milliseconds longest_poll_interval{32};

} // namespace

LineReader::LineReader(void* pipe) : pipe_(pipe), is_pipe_(GetFileType(pipe) == FILE_TYPE_PIPE) {}

ERead LineReader::read_line(std::string& line, std::optional<std::chrono::milliseconds> time_limit) {
    const auto start_time = std::chrono::steady_clock::now();
    auto poll_interval = shortest_poll_interval;
    std::vector<char> block(64 * 1024);
    std::size_t searched = 0;
    for (;;) {
        const std::size_t end = received_.find('\n', searched);
        if (end != std::string::npos) {
            line.assign(received_, 0, end);
            received_.erase(0, end + 1);
            return ERead::Line;
        }
        searched = received_.size();
        if (time_limit && is_pipe_) {
            DWORD available = 0;
            if (!PeekNamedPipe(pipe_, nullptr, 0, nullptr, &available, nullptr)) {
                return ERead::Closed;
            }
            if (available == 0) {
                if (std::chrono::steady_clock::now() - start_time >= *time_limit) {
                    return ERead::TimedOut;
                }
                Sleep(static_cast<DWORD>(poll_interval.count()));
                poll_interval = std::min(poll_interval * 2, longest_poll_interval);
                continue;
            }
        }
        DWORD size = 0;
        const bool is_read = ReadFile(pipe_, block.data(), static_cast<DWORD>(block.size()), &size, nullptr) != 0;
        if (!is_read || (size == 0 && !is_pipe_)) { // the end of a file reads as nothing
            return ERead::Closed;
        }
        received_.append(block.data(), size);
    }
}

} // namespace arcstone::mcp::proxy
