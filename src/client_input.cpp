// Copyright 2026 Arcstone Games
// SPDX-License-Identifier: Apache-2.0
#include "client_input.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <utility>

namespace arcstone::mcp {

namespace {

// The ID of the request that a message cancels, as JSON, or nothing.
std::string find_cancelled_request_id(std::string_view line) {
    const auto message = nlohmann::json::parse(line, nullptr, false);
    if (!message.is_object() || message.contains("id") || !message.contains("method") ||
        message["method"] != "notifications/cancelled") {
        return {};
    }
    const nlohmann::json::json_pointer request_id("/params/requestId");
    return message.contains(request_id) ? message[request_id].dump() : std::string();
}

} // namespace

ERead ClientInput::read_line(std::string& line, std::optional<std::chrono::milliseconds> time_limit) {
    if (!waiting_.empty()) {
        line = std::move(waiting_.front().text);
        waiting_.pop_front();
        return ERead::Line;
    }
    const ERead read = reader_.read_line(line, time_limit);
    return read == ERead::Closed && !line.empty() ? ERead::Line : read;
}

std::optional<std::string> ClientInput::take_cancellation(std::string_view request_id) {
    read_what_has_come();
    const auto found = std::ranges::find(waiting_, request_id, &Line::cancelled_request_id);
    if (found == waiting_.end()) {
        return std::nullopt;
    }
    std::string text = std::move(found->text);
    waiting_.erase(found);
    return text;
}

void ClientInput::read_what_has_come() {
    if (!reader_.has_time_limits()) {
        return;
    }
    std::string line;
    // The end of the input cancels nothing: whoever wrote the last request may
    // still read the reply.
    while (reader_.read_line(line, std::chrono::milliseconds{0}) == ERead::Line || !line.empty()) {
        std::string cancelled_request_id = find_cancelled_request_id(line);
        waiting_.push_back({.text = std::exchange(line, {}), .cancelled_request_id = std::move(cancelled_request_id)});
    }
}

} // namespace arcstone::mcp
