// Copyright 2026 Arcstone Games
// SPDX-License-Identifier: Apache-2.0
#include "tool_list.h"

#include "../protocol.h"

namespace arcstone::mcp::proxy {

namespace {

constexpr std::string_view list_changed_method = "notifications/tools/list_changed";

// The value of an object's field, or nullptr.
const Json* find(const Json& object, std::string_view key) {
    if (!object.is_object()) {
        return nullptr;
    }
    const auto found = object.find(key);
    return found == object.end() ? nullptr : &*found;
}

// The _meta of a message on the stream that a request opened.
Json stream_meta(const Json& request_id) { return {{protocol::meta_subscription_id, request_id}}; }

} // namespace

std::string declare_list_changes(const std::string& reply) {
    using OrderedJson = nlohmann::ordered_json; // the rest stays in the server's order
    OrderedJson message = OrderedJson::parse(reply, nullptr, false);
    const OrderedJson::json_pointer tools("/result/capabilities/tools");
    if (!message.contains(tools) || !message[tools].is_object()) {
        return reply;
    }
    message[tools]["listChanged"] = true;
    return message.dump();
}

std::string list_changed_notification() { return Json{{"jsonrpc", "2.0"}, {"method", list_changed_method}}.dump(); }

bool Subscriptions::is_opened_by(std::string_view method, const Json& parameters) {
    if (method != "subscriptions/listen") {
        return false;
    }
    const Json* meta = find(parameters, "_meta");
    const Json* version = meta != nullptr ? find(*meta, protocol::meta_protocol_version) : nullptr;
    return version != nullptr && version->is_string() &&
           version->get_ref<const std::string&>() == protocol::stateless_version;
}

std::string Subscriptions::open(const Json& request_id, const Json& parameters) {
    const Json* wanted = find(parameters, "notifications");
    const Json* wants_tools = wanted != nullptr ? find(*wanted, "toolsListChanged") : nullptr;
    // The client is told which of the notifications it asked for will come.
    Json granted = Json::object();
    if (wants_tools != nullptr && wants_tools->is_boolean() && wants_tools->get<bool>()) {
        granted["toolsListChanged"] = true;
        request_ids_.push_back(request_id);
    }
    return Json{{"jsonrpc", "2.0"},
                {"method", "notifications/subscriptions/acknowledged"},
                {"params", {{"notifications", granted}, {"_meta", stream_meta(request_id)}}}}
        .dump();
}

bool Subscriptions::close(const Json& parameters) {
    const Json* request_id = find(parameters, "requestId");
    return request_id != nullptr && std::erase(request_ids_, *request_id) > 0;
}

std::vector<std::string> Subscriptions::list_changed_notifications() const {
    std::vector<std::string> notifications;
    for (const Json& request_id : request_ids_) {
        notifications.push_back(
            Json{{"jsonrpc", "2.0"}, {"method", list_changed_method}, {"params", {{"_meta", stream_meta(request_id)}}}}
                .dump());
    }
    return notifications;
}

} // namespace arcstone::mcp::proxy
