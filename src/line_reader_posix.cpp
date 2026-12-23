// Copyright 2026 Arcstone Games
// SPDX-License-Identifier: Apache-2.0
#include "line_reader.h"

#include <algorithm>
#include <cerrno>
#include <cstddef>
#include <limits>
#include <vector>

#include <poll.h>
#include <unistd.h>

namespace arcstone::mcp {

bool LineReader::has_time_limits() const { return true; }

std::optional<ERead> LineReader::receive(std::optional<Clock::time_point> deadline) {
    if (deadline) {
        const auto left = std::chrono::ceil<std::chrono::milliseconds>(*deadline - Clock::now()).count();
        pollfd waited{.fd = file_, .events = POLLIN, .revents = 0};
        const int ready =
            poll(&waited, 1, static_cast<int>(std::clamp<long long>(left, 0, std::numeric_limits<int>::max())));
        if (ready == 0) {
            return ERead::TimedOut;
        }
        if (ready < 0) { // a signal, which is no reason to stop
            return errno == EINTR ? std::nullopt : std::optional(ERead::Closed);
        }
    }
    std::vector<char> block(64 * 1024);
    const ssize_t size = read(file_, block.data(), block.size());
    if (size < 0 && errno == EINTR) {
        return std::nullopt;
    }
    if (size <= 0) {
        return ERead::Closed;
    }
    received_.append(block.data(), static_cast<std::size_t>(size));
    return std::nullopt;
}

} // namespace arcstone::mcp
