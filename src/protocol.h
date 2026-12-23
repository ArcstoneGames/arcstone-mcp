// Copyright 2026 Arcstone Games
// SPDX-License-Identifier: Apache-2.0
#pragma once

// The constants of the protocol.

#include "arcstone/mcp.h"

#include <chrono>
#include <string_view>

namespace arcstone::mcp::protocol {

// The revision in which every request names its revision.
inline constexpr std::string_view stateless_version = "2026-07-28";

// The revision offered to a client that opens with "initialize" and asks for
// one the server does not know. 2025-03-26 and older are left out: they
// require message batches.
inline constexpr std::string_view latest_initialize_version = "2025-11-25";

constexpr bool supports_initialize(std::string_view version) {
    return version == latest_initialize_version || version == "2025-06-18";
}

inline constexpr std::string_view meta_protocol_version = "io.modelcontextprotocol/protocolVersion";
inline constexpr std::string_view meta_client_capabilities = "io.modelcontextprotocol/clientCapabilities";
inline constexpr std::string_view meta_server_info = "io.modelcontextprotocol/serverInfo";
inline constexpr std::string_view meta_subscription_id = "io.modelcontextprotocol/subscriptionId";

// How long a client may keep the list of tools: not at all, since a restarted
// server may offer other tools.
inline constexpr std::chrono::milliseconds tool_list_lifetime{0};

inline constexpr int parse_error = -32700;
inline constexpr int invalid_request = -32600;
inline constexpr int method_not_found = -32601;
inline constexpr int invalid_parameters = -32602;
inline constexpr int internal_error = -32603;
inline constexpr int unsupported_protocol_version = -32022;

// The JSON Schema type of a parameter.
constexpr std::string_view schema_type(EType type) {
    switch (type) {
    case EType::String:
        return "string";
    case EType::Integer:
        return "integer";
    case EType::Number:
        return "number";
    case EType::Boolean:
        return "boolean";
    case EType::StringList:
        return "array";
    }
    return "string";
}

// The type in words, for messages.
constexpr std::string_view describe(EType type) {
    switch (type) {
    case EType::String:
        return "a string";
    case EType::Integer:
        return "an integer";
    case EType::Number:
        return "a number";
    case EType::Boolean:
        return "true or false";
    case EType::StringList:
        return "a list of strings";
    }
    return "a value";
}

} // namespace arcstone::mcp::protocol
