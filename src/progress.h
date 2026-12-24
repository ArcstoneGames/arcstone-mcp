// Copyright 2026 Arcstone Games
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <chrono>
#include <cstdint>
#include <optional>

namespace arcstone::mcp {

// Picks the reports of a call's progress that are sent: a tool may report as
// often as it likes, but the protocol wants few, each further than the last.
class ProgressLimit {
public:
    using Clock = std::chrono::steady_clock;

    static constexpr std::chrono::milliseconds interval{100};

    // Whether to send this report, which then counts as the last one.
    constexpr bool take(std::uint64_t done, Clock::time_point now) {
        if (last_ && (done <= last_->done || now - last_->time < interval)) {
            return false;
        }
        last_ = Report{.done = done, .time = now};
        return true;
    }

private:
    struct Report {
        std::uint64_t done = 0;
        Clock::time_point time{};
    };

    std::optional<Report> last_;
};

} // namespace arcstone::mcp
