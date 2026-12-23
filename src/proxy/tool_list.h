// Copyright 2026 Arcstone Games
// SPDX-License-Identifier: Apache-2.0
#pragma once

// How the proxy tells a client that the tools of the server may have changed,
// which they do when the server is rebuilt. The server knows nothing of it.

#include <nlohmann/json.hpp>

#include <string>
#include <string_view>
#include <vector>

namespace arcstone::mcp::proxy {

using Json = nlohmann::json;

// The reply of a server to initialize or server/discover, saying as well that
// its list of tools can change. Unchanged if the server offers no tools.
std::string declare_list_changes(const std::string& reply);

// What a client that opened with initialize is told.
std::string list_changed_notification();

// The streams on which a client of revision 2026-07-28 is told: it hears of
// nothing that it did not ask for with subscriptions/listen.
class Subscriptions {
public:
    // Whether a request opens a stream. One that names another revision does
    // not: the server is to refuse it.
    static bool is_opened_by(std::string_view method, const Json& parameters);

    // Returns the acknowledgement to send to the client.
    std::string open(const Json& request_id, const Json& parameters);

    // Handles a notifications/cancelled. False if it is not about a stream.
    bool close(const Json& parameters);

    // What the client is told, one message per stream.
    std::vector<std::string> list_changed_notifications() const;

private:
    std::vector<Json> request_ids_; // of the requests that opened the streams
};

} // namespace arcstone::mcp::proxy
