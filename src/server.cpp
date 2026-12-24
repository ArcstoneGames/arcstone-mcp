// Copyright 2026 Arcstone Games
// SPDX-License-Identifier: Apache-2.0
#include "arcstone/mcp.h"
#include "progress.h"
#include "protocol.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdint>
#include <exception>
#include <format>
#include <functional>
#include <iostream>
#include <istream>
#include <limits>
#include <ostream>

namespace arcstone::mcp {

namespace {

using Json = nlohmann::ordered_json;

// Why a request gets a JSON-RPC error instead of a result.
struct ProtocolError {
    int code = 0;
    std::string message;
    Json data; // null when there is none
};

// What a method answers with: a result or an error.
struct Reply {
    Json result;
    std::optional<ProtocolError> error;
};

// What a running call can ask and tell the client that made it.
struct Caller {
    Arguments::IsCancelled is_cancelled{};
    Arguments::ReportProgress report_progress{};
};

Reply succeed(Json result) { return {.result = std::move(result), .error = std::nullopt}; }

Reply refuse(int code, std::string message, Json data = nullptr) {
    return {.result = nullptr, .error = ProtocolError{code, std::move(message), std::move(data)}};
}

// A message as one line. Text that is not UTF-8 must not stop the server.
std::string serialize(const Json& message) { return message.dump(-1, ' ', false, Json::error_handler_t::replace); }

// id is nullptr when the request's could not be read.
std::string response(const Json* id, Reply reply) {
    Json message = {{"jsonrpc", "2.0"}};
    if (id != nullptr) {
        message["id"] = *id;
    }
    if (reply.error) {
        Json error = {{"code", reply.error->code}, {"message", reply.error->message}};
        if (!reply.error->data.is_null()) {
            error["data"] = std::move(reply.error->data);
        }
        message["error"] = std::move(error);
    } else {
        message["result"] = std::move(reply.result);
    }
    return serialize(message);
}

std::string progress_notification(const Json& token, std::uint64_t done, std::uint64_t total) {
    return serialize({{"jsonrpc", "2.0"},
                      {"method", "notifications/progress"},
                      {"params", {{"progressToken", token}, {"progress", done}, {"total", total}}}});
}

// The value of an object's field, or nullptr.
const Json* find(const Json& object, std::string_view key) {
    if (!object.is_object()) {
        return nullptr;
    }
    const auto found = object.find(key);
    return found == object.end() ? nullptr : &*found;
}

const std::string* find_string(const Json& object, std::string_view key) {
    const Json* value = find(object, key);
    return value != nullptr && value->is_string() ? &value->get_ref<const std::string&>() : nullptr;
}

std::optional<Arguments::Value> read_value(const Json& value, EType type) {
    switch (type) {
    case EType::String:
        if (value.is_string()) {
            return value.get<std::string>();
        }
        break;
    case EType::Integer:
        if (value.is_number_unsigned() &&
            value.get<std::uint64_t>() > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) {
            break;
        }
        if (value.is_number_integer()) {
            return value.get<std::int64_t>();
        }
        break;
    case EType::Number:
        if (value.is_number()) {
            return value.get<double>();
        }
        break;
    case EType::Boolean:
        if (value.is_boolean()) {
            return value.get<bool>();
        }
        break;
    case EType::StringList: {
        if (!value.is_array()) {
            break;
        }
        std::vector<std::string> items;
        for (const Json& item : value) {
            if (!item.is_string()) {
                return std::nullopt;
            }
            items.push_back(item.get<std::string>());
        }
        return items;
    }
    }
    return std::nullopt;
}

// The allowed values are those of a String.
bool is_allowed(const Arguments::Value& value, const Parameter& parameter) {
    const std::vector<std::string>& allowed = parameter.allowed_values;
    return allowed.empty() || std::ranges::find(allowed, std::get<std::string>(value)) != allowed.end();
}

// The allowed values as a message names them: "debug, info, error".
std::string list_values(const std::vector<std::string>& values) {
    std::string text;
    for (const std::string& value : values) {
        text += (text.empty() ? "" : ", ") + value;
    }
    return text;
}

// Checks the arguments of a call against the tool's parameters and runs it.
// What is wrong with them is a failed call, not a protocol error, so that the
// model that made the call reads it and tries again.
ToolResult call(const Tool& tool, const Json& given, const Caller& caller) {
    for (const auto& [name, value] : given.items()) {
        bool is_known = false;
        for (const Parameter& parameter : tool.parameters) {
            is_known = is_known || parameter.name == name;
        }
        if (!is_known) {
            return error(std::format("{} has no argument '{}'", tool.name, name));
        }
    }
    Arguments::Values values;
    for (const Parameter& parameter : tool.parameters) {
        const Json* value = find(given, parameter.name);
        if (value == nullptr || value->is_null()) {
            if (parameter.is_required) {
                return error(std::format("{} needs the argument '{}'", tool.name, parameter.name));
            }
            continue;
        }
        if (parameter.type != EType::String && !parameter.allowed_values.empty()) {
            return error(std::format("argument '{}' of {} is declared wrongly in the server: only a string can have "
                                     "allowed values",
                                     parameter.name, tool.name));
        }
        auto read = read_value(*value, parameter.type);
        if (!read) {
            return error(std::format("argument '{}' of {} must be {}", parameter.name, tool.name,
                                     protocol::describe(parameter.type)));
        }
        if (!is_allowed(*read, parameter)) {
            return error(std::format("argument '{}' of {} must be one of: {}", parameter.name, tool.name,
                                     list_values(parameter.allowed_values)));
        }
        values.emplace(parameter.name, std::move(*read));
    }
    try {
        return tool.handler(Arguments(std::move(values), caller.is_cancelled, caller.report_progress));
    } catch (const std::exception& exception) {
        return error(std::format("{} failed: {}", tool.name, exception.what()));
    } catch (...) {
        return error(std::format("{} failed", tool.name));
    }
}

// Says why a tool cannot be added to the others, if it cannot.
std::optional<std::string> find_mistake(const std::vector<Tool>& tools, const Tool& tool) {
    if (tool.name.empty()) {
        return "a tool was not added: it has no name";
    }
    if (!tool.handler) {
        return std::format("tool '{}' was not added: it has no handler", tool.name);
    }
    if (std::ranges::find(tools, tool.name, &Tool::name) != tools.end()) {
        return std::format("tool '{}' was not added: another tool has this name", tool.name);
    }
    return std::nullopt;
}

Json input_schema(const Tool& tool) {
    Json properties = Json::object();
    Json required = Json::array();
    for (const Parameter& parameter : tool.parameters) {
        Json property = {{"type", protocol::schema_type(parameter.type)}};
        if (parameter.type == EType::StringList) {
            property["items"] = {{"type", "string"}};
        }
        if (parameter.type == EType::String && !parameter.allowed_values.empty()) {
            property["enum"] = parameter.allowed_values;
        }
        if (!parameter.description.empty()) {
            property["description"] = parameter.description;
        }
        properties[parameter.name] = std::move(property);
        if (parameter.is_required) {
            required.push_back(parameter.name);
        }
    }
    Json schema = {{"type", "object"}, {"properties", std::move(properties)}};
    if (!required.empty()) {
        schema["required"] = std::move(required);
    }
    schema["additionalProperties"] = false;
    return schema;
}

Reply list_tools(const std::vector<Tool>& tools, const Json& parameters) {
    if (find(parameters, "cursor") != nullptr) {
        return refuse(protocol::invalid_parameters, "Invalid cursor: the list of tools has one page");
    }
    Json list = Json::array();
    for (const Tool& tool : tools) {
        Json entry = {{"name", tool.name}, {"description", tool.description}, {"inputSchema", input_schema(tool)}};
        if (tool.is_read_only) { // the protocol takes a tool that does not say so for one that changes things
            entry["annotations"] = {{"readOnlyHint", true}};
        }
        list.push_back(std::move(entry));
    }
    return succeed({{"tools", std::move(list)}});
}

Reply call_tool(const std::vector<Tool>& tools, const Json& parameters, const Caller& caller) {
    const std::string* name = find_string(parameters, "name");
    if (name == nullptr) {
        return refuse(protocol::invalid_parameters, "tools/call needs the name of a tool");
    }
    const Json* given = find(parameters, "arguments");
    if (given != nullptr && !given->is_object() && !given->is_null()) {
        return refuse(protocol::invalid_parameters, "the arguments of tools/call must be an object");
    }
    for (const Tool& tool : tools) {
        if (tool.name == *name) {
            const ToolResult result =
                call(tool, given != nullptr && given->is_object() ? *given : Json::object(), caller);
            const Json content = {{"type", "text"}, {"text", result.text}};
            return succeed({{"content", Json::array({content})}, {"isError", result.is_error}});
        }
    }
    return refuse(protocol::invalid_parameters, std::format("Unknown tool: {}", *name));
}

Reply unknown_method(std::string_view method) {
    return refuse(protocol::method_not_found, std::format("Method not found: {}", method));
}

Json capabilities() { return {{"tools", Json::object()}}; }

Json identity(const ServerInfo& info) { return {{"name", info.name}, {"version", info.version}}; }

// Adds the instructions, if there are any, to what a client gets when it connects.
void add_instructions(Json& result, const ServerInfo& info) {
    if (!info.instructions.empty()) {
        result["instructions"] = info.instructions;
    }
}

// A request that names its revision: it stands on its own.
Reply answer_stateless(const ServerInfo& info, const std::vector<Tool>& tools, std::string_view method,
                       const Json& parameters, const Json& meta, const Caller& caller) {
    const std::string* version = find_string(meta, protocol::meta_protocol_version);
    const Json* client = find(meta, protocol::meta_client_capabilities);
    // The version is looked at first: another revision may require other fields.
    if (version != nullptr && *version != protocol::stateless_version) {
        return refuse(protocol::unsupported_protocol_version, "Unsupported protocol version",
                      {{"supported", Json::array({protocol::stateless_version})}, {"requested", *version}});
    }
    if (version == nullptr || client == nullptr || !client->is_object()) {
        return refuse(
            protocol::invalid_parameters,
            std::format("_meta needs {} and {}", protocol::meta_protocol_version, protocol::meta_client_capabilities));
    }

    Reply reply;
    bool is_cacheable = false;
    if (method == "server/discover") {
        reply = succeed(
            {{"supportedVersions", Json::array({protocol::stateless_version})}, {"capabilities", capabilities()}});
        add_instructions(reply.result, info);
        is_cacheable = true;
    } else if (method == "tools/list") {
        reply = list_tools(tools, parameters);
        is_cacheable = true;
    } else if (method == "tools/call") {
        reply = call_tool(tools, parameters, caller);
    } else {
        return unknown_method(method);
    }
    if (!reply.error) {
        reply.result["resultType"] = "complete";
        if (is_cacheable) {
            reply.result["ttlMs"] = protocol::tool_list_lifetime.count();
            reply.result["cacheScope"] = "private";
        }
        reply.result["_meta"] = {{protocol::meta_server_info, identity(info)}};
    }
    return reply;
}

Reply initialize(const ServerInfo& info, const Json& parameters) {
    const std::string* requested = find_string(parameters, "protocolVersion");
    if (requested == nullptr) {
        return refuse(protocol::invalid_parameters, "initialize needs a protocolVersion");
    }
    const std::string_view version =
        protocol::supports_initialize(*requested) ? std::string_view(*requested) : protocol::latest_initialize_version;
    Json result = {{"protocolVersion", version}, {"capabilities", capabilities()}, {"serverInfo", identity(info)}};
    add_instructions(result, info);
    return succeed(std::move(result));
}

} // namespace

void Server::add_tool(Tool tool) {
    if (const auto mistake = find_mistake(tools_, tool)) {
        std::cerr << std::format("arcstone-mcp: {}\n", *mistake) << std::flush;
        return;
    }
    tools_.push_back(std::move(tool));
}

std::optional<std::string> Server::handle(std::string_view message_text) {
    const Json message = Json::parse(message_text, nullptr, false);
    if (message.is_discarded()) {
        return response(nullptr, refuse(protocol::parse_error, "Parse error: not JSON"));
    }
    const Json* id = find(message, "id");
    if (id != nullptr && !id->is_string() && !id->is_number_integer()) {
        return response(nullptr,
                        refuse(protocol::invalid_request, "Invalid request: the id must be a string or an integer"));
    }
    const std::string* method = find_string(message, "method");
    if (method == nullptr) {
        // A response: the server asks nothing, so it expects none.
        if (find(message, "result") != nullptr || find(message, "error") != nullptr) {
            return std::nullopt;
        }
        return response(id, refuse(protocol::invalid_request, "Invalid request: no method"));
    }
    const std::string* json_rpc = find_string(message, "jsonrpc");
    if (json_rpc == nullptr || *json_rpc != "2.0") {
        return response(id, refuse(protocol::invalid_request, "Invalid request: jsonrpc must be \"2.0\""));
    }
    // A notification takes no reply. None needs anything done: a cancellation
    // that gets here came too late, or for a call that did not ask.
    if (id == nullptr) {
        return std::nullopt;
    }

    const Json no_parameters = Json::object();
    const Json* given = find(message, "params");
    const Json& parameters = given != nullptr ? *given : no_parameters;
    const Json* meta = find(parameters, "_meta");
    // The cancellation comes once, but a tool may ask again.
    bool was_cancelled = false;
    ProgressLimit progress_limit;
    Caller caller;
    caller.is_cancelled = [this, id, &was_cancelled] {
        was_cancelled = was_cancelled || (take_cancellation_ && take_cancellation_(id->dump()));
        return was_cancelled;
    };
    // A client that wants to hear of the progress says under which token.
    const Json* token = meta != nullptr ? find(*meta, "progressToken") : nullptr;
    if (send_ && token != nullptr && (token->is_string() || token->is_number_integer())) {
        caller.report_progress = [this, token, &progress_limit](std::uint64_t done, std::uint64_t total) {
            if (progress_limit.take(done, ProgressLimit::Clock::now())) {
                send_(progress_notification(*token, done, total));
            }
        };
    }

    if (*method == "initialize") {
        Reply reply = initialize(info_, parameters);
        is_initialized_ = is_initialized_ || !reply.error;
        return response(id, std::move(reply));
    }
    if (meta != nullptr && find(*meta, protocol::meta_protocol_version) != nullptr) {
        return response(id, answer_stateless(info_, tools_, *method, parameters, *meta, caller));
    }
    if (*method == "ping") {
        return response(id, succeed(Json::object()));
    }
    if (!is_initialized_) {
        return response(id, refuse(protocol::invalid_parameters,
                                   std::format("Send initialize first, or name the protocol version in _meta "
                                               "({})",
                                               protocol::stateless_version)));
    }
    if (*method == "tools/list") {
        return response(id, list_tools(tools_, parameters));
    }
    if (*method == "tools/call") {
        return response(id, call_tool(tools_, parameters, caller));
    }
    return response(id, unknown_method(*method));
}

int Server::run(std::istream& input, std::ostream& output) {
    return answer_lines([&input](std::string& line) { return static_cast<bool>(std::getline(input, line)); }, output);
}

int Server::answer_lines(const std::function<bool(std::string&)>& read_line, std::ostream& output) {
    std::string line;
    while (read_line(line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty()) {
            continue;
        }
        if (const auto reply = handle(line)) {
            output << *reply << '\n' << std::flush;
            if (!output) {
                return 1;
            }
        }
    }
    return 0;
}

} // namespace arcstone::mcp
