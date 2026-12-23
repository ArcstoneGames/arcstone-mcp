// Copyright 2026 Arcstone Games
// SPDX-License-Identifier: Apache-2.0
#pragma once

// What a client sends, one message per line. The server and the proxy both read
// it with this, on one thread: while a call runs, they look ahead for the
// message that cancels it.

#include "line_reader.h"

#include <chrono>
#include <deque>
#include <optional>
#include <string>
#include <string_view>

namespace arcstone::mcp {

class ClientInput {
public:
    explicit ClientInput(FileHandle file) : reader_(file) {}

    // The next line, in the order they came. A last one without a '\n' counts.
    ERead read_line(std::string& line, std::optional<std::chrono::milliseconds> time_limit = std::nullopt);

    // Takes out the message that cancels the request, if it has come. Does not
    // wait. The other messages stay for read_line(). The ID is as in JSON: "7"
    // with its quotes is not 7.
    std::optional<std::string> take_cancellation(std::string_view request_id);

private:
    struct Line {
        std::string text{};
        std::string cancelled_request_id{}; // empty when it cancels nothing
    };

    void read_what_has_come();

    LineReader reader_;
    std::deque<Line> waiting_; // read and not returned yet
};

} // namespace arcstone::mcp
