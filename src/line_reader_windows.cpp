// Copyright 2026 Arcstone Games
// SPDX-License-Identifier: Apache-2.0
#include "line_reader.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <vector>

namespace arcstone::mcp {

namespace {

// How long a read with a time limit looks for data without a pause. A quick
// reply comes within it, while the shortest sleep may take 15 ms.
constexpr std::chrono::milliseconds eager_time{1};

// How often it looks after that: less and less, as a client may be idle for
// hours.
constexpr std::chrono::milliseconds shortest_poll_interval{2};
constexpr std::chrono::milliseconds longest_poll_interval{32};

} // namespace

bool LineReader::has_time_limits() const {
    const DWORD type = GetFileType(file_);
    return type == FILE_TYPE_PIPE || type == FILE_TYPE_DISK; // a file is never waited for
}

std::optional<ERead> LineReader::receive(std::optional<Clock::time_point> deadline) {
    const bool is_pipe = GetFileType(file_) == FILE_TYPE_PIPE;
    const auto eager_end = Clock::now() + eager_time;
    auto poll_interval = shortest_poll_interval;
    while (deadline && is_pipe) {
        DWORD available = 0;
        if (!PeekNamedPipe(file_, nullptr, 0, nullptr, &available, nullptr)) {
            return ERead::Closed;
        }
        if (available > 0) {
            break;
        }
        const auto now = Clock::now();
        if (now >= *deadline) {
            return ERead::TimedOut;
        }
        if (now < eager_end) {
            SwitchToThread(); // so that whoever writes can run
            continue;
        }
        Sleep(static_cast<DWORD>(poll_interval.count()));
        poll_interval = std::min(poll_interval * 2, longest_poll_interval);
    }
    std::vector<char> block(64 * 1024);
    DWORD size = 0;
    const bool is_read = ReadFile(file_, block.data(), static_cast<DWORD>(block.size()), &size, nullptr) != 0;
    if (!is_read || (size == 0 && !is_pipe)) { // the end of a file reads as nothing
        return ERead::Closed;
    }
    received_.append(block.data(), size);
    return std::nullopt;
}

} // namespace arcstone::mcp
