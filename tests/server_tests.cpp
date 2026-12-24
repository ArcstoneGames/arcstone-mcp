// Copyright 2026 Arcstone Games
// SPDX-License-Identifier: Apache-2.0
#include "arcstone/mcp.h"
#include "progress.h"
#include "protocol.h"

#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>

#include <chrono>
#include <cstdint>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>

namespace mcp = arcstone::mcp;
using Json = nlohmann::json;

static_assert(mcp::protocol::supports_initialize("2025-11-25"));
static_assert(mcp::protocol::supports_initialize("2025-06-18"));
static_assert(!mcp::protocol::supports_initialize("2025-03-26"));
static_assert(mcp::protocol::schema_type(mcp::EType::StringList) == "array");
static_assert(!mcp::text("yes").is_error);
static_assert(mcp::error("no").is_error);

// The first report of progress is sent, then those that are further and not too
// soon after the last one sent.
static_assert([] {
    using std::chrono::milliseconds;
    constexpr mcp::ProgressLimit::Clock::time_point start{};
    mcp::ProgressLimit limit;
    return limit.take(0, start) && !limit.take(1, start + milliseconds(99)) &&
           limit.take(2, start + milliseconds(100)) && !limit.take(2, start + milliseconds(500)) &&
           !limit.take(1, start + milliseconds(500)) && !limit.take(3, start + milliseconds(199)) &&
           limit.take(3, start + milliseconds(200));
}());

namespace {

mcp::Server make_server() {
    mcp::Server server({.name = "test", .version = "1.2"});
    server.add_tool({.name = "describe",
                     .description = "Repeats its arguments",
                     .is_read_only = true,
                     .parameters = {{.name = "name", .description = "A name"},
                                    {.name = "count", .type = mcp::EType::Integer, .is_required = false},
                                    {.name = "ratio", .type = mcp::EType::Number, .is_required = false},
                                    {.name = "loud", .type = mcp::EType::Boolean, .is_required = false},
                                    {.name = "steps", .type = mcp::EType::StringList, .is_required = false},
                                    {.name = "tone", .allowed_values = {"warm", "cold"}, .is_required = false}},
                     .handler = [](const mcp::Arguments& arguments) -> mcp::ToolResult {
                         std::string answer = arguments.string("name") + " " +
                                              std::to_string(arguments.integer("count")) + " " +
                                              std::to_string(static_cast<int>(arguments.number("ratio") * 10)) +
                                              (arguments.boolean("loud") ? " loud" : " quiet");
                         for (const std::string& step : arguments.string_list("steps")) {
                             answer += " " + step;
                         }
                         if (arguments.has("tone")) {
                             answer += " " + arguments.string("tone");
                         }
                         if (arguments.has("count")) {
                             answer += " counted";
                         }
                         return mcp::text(answer);
                     }});
    server.add_tool(
        {.name = "fail", .description = "Always fails", .parameters = {}, .handler = [](const mcp::Arguments&) {
             return mcp::error("nothing to do");
         }});
    server.add_tool(
        {.name = "throw",
         .description = "Always throws",
         .parameters = {},
         .handler = [](const mcp::Arguments&) -> mcp::ToolResult { throw std::runtime_error("disk gone"); }});
    return server;
}

Json send(mcp::Server& server, const Json& message) {
    const auto reply = server.handle(message.dump());
    REQUIRE(reply.has_value());
    CHECK(reply->find('\n') == std::string::npos);
    return Json::parse(*reply);
}

Json send_text(mcp::Server& server, const std::string& message) {
    const auto reply = server.handle(message);
    REQUIRE(reply.has_value());
    return Json::parse(*reply);
}

Json request(const std::string& method, Json parameters = Json::object()) {
    return {{"jsonrpc", "2.0"}, {"id", 7}, {"method", method}, {"params", std::move(parameters)}};
}

Json stateless(const std::string& method, Json parameters = Json::object()) {
    parameters["_meta"] = {{"io.modelcontextprotocol/protocolVersion", "2026-07-28"},
                           {"io.modelcontextprotocol/clientCapabilities", Json::object()}};
    return request(method, std::move(parameters));
}

Json initialize(const std::string& version) {
    return request("initialize", {{"protocolVersion", version},
                                  {"capabilities", Json::object()},
                                  {"clientInfo", {{"name", "client"}, {"version", "1"}}}});
}

std::string text_of(const Json& reply) { return reply.at("result").at("content").at(0).at("text").get<std::string>(); }

int code_of(const Json& reply) { return reply.at("error").at("code").get<int>(); }

} // namespace

TEST_CASE("a session that opens with initialize") {
    mcp::Server server = make_server();

    const Json opened = send(server, initialize("2025-06-18"));
    CHECK(opened["id"] == 7);
    CHECK(opened["result"]["protocolVersion"] == "2025-06-18");
    CHECK(opened["result"]["capabilities"] == Json{{"tools", Json::object()}});
    CHECK(opened["result"]["serverInfo"] == Json{{"name", "test"}, {"version", "1.2"}});

    CHECK_FALSE(server.handle(R"({"jsonrpc":"2.0","method":"notifications/initialized"})"));
    CHECK(send(server, request("ping"))["result"] == Json::object());

    const Json listed = send(server, request("tools/list"));
    REQUIRE(listed["result"]["tools"].size() == 3);
    CHECK_FALSE(listed["result"].contains("resultType"));
    const Json& schema = listed["result"]["tools"][0]["inputSchema"];
    CHECK(schema["type"] == "object");
    CHECK(schema["required"] == Json::array({"name"}));
    CHECK(schema["additionalProperties"] == false);
    CHECK(schema["properties"]["name"] == Json{{"type", "string"}, {"description", "A name"}});
    CHECK(schema["properties"]["count"]["type"] == "integer");
    CHECK(schema["properties"]["steps"]["items"]["type"] == "string");
    CHECK(schema["properties"]["tone"] == Json{{"type", "string"}, {"enum", Json::array({"warm", "cold"})}});
    CHECK_FALSE(listed["result"]["tools"][1]["inputSchema"].contains("required"));
    CHECK(listed["result"]["tools"][0]["annotations"] == Json{{"readOnlyHint", true}});
    CHECK_FALSE(listed["result"]["tools"][1].contains("annotations"));

    const Json arguments = {{"name", "ada"}, {"count", 3}, {"ratio", 0.5}, {"loud", true}, {"steps", {"a", "b"}}};
    const Json called = send(server, request("tools/call", {{"name", "describe"}, {"arguments", arguments}}));
    CHECK(called["result"]["isError"] == false);
    CHECK(text_of(called) == "ada 3 5 loud a b counted");

    const Json toned = {{"name", "ada"}, {"tone", "cold"}};
    CHECK(text_of(send(server, request("tools/call", {{"name", "describe"}, {"arguments", toned}}))) ==
          "ada 0 0 quiet cold");
}

TEST_CASE("initialize offers the latest revision to a client asking for another") {
    mcp::Server server = make_server();
    CHECK(send(server, initialize("2024-11-05"))["result"]["protocolVersion"] == "2025-11-25");
    CHECK(code_of(send(server, request("initialize"))) == -32602);
}

TEST_CASE("a session of revision 2026-07-28") {
    mcp::Server server = make_server();

    const Json found = send(server, stateless("server/discover"));
    CHECK(found["result"]["resultType"] == "complete");
    CHECK(found["result"]["supportedVersions"] == Json::array({"2026-07-28"}));
    CHECK(found["result"]["capabilities"] == Json{{"tools", Json::object()}});
    CHECK(found["result"]["ttlMs"] == 0);
    CHECK(found["result"]["cacheScope"] == "private");
    CHECK(found["result"]["_meta"]["io.modelcontextprotocol/serverInfo"]["name"] == "test");

    const Json listed = send(server, stateless("tools/list"));
    CHECK(listed["result"]["tools"].size() == 3);
    CHECK(listed["result"]["tools"][0]["annotations"] == Json{{"readOnlyHint", true}});
    CHECK(listed["result"]["resultType"] == "complete");
    CHECK(listed["result"]["ttlMs"] == 0);
    CHECK(listed["result"]["cacheScope"] == "private");

    const Json called = send(server, stateless("tools/call", {{"name", "describe"}, {"arguments", {{"name", "bo"}}}}));
    CHECK(called["result"]["resultType"] == "complete");
    CHECK_FALSE(called["result"].contains("ttlMs"));
    CHECK(text_of(called) == "bo 0 0 quiet");

    CHECK(code_of(send(server, stateless("ping"))) == -32601);
}

TEST_CASE("the instructions are sent when a client connects, if there are any") {
    mcp::Server server({.name = "test", .version = "1", .instructions = "Look here first."});
    const Json opened = send(server, initialize("2025-11-25"));
    CHECK(opened["result"]["instructions"] == "Look here first.");
    CHECK(opened["result"]["serverInfo"] == Json{{"name", "test"}, {"version", "1"}});
    CHECK(send(server, stateless("server/discover"))["result"]["instructions"] == "Look here first.");
    CHECK_FALSE(send(server, stateless("tools/list"))["result"].contains("instructions"));

    mcp::Server without = make_server();
    CHECK_FALSE(send(without, initialize("2025-11-25"))["result"].contains("instructions"));
    CHECK_FALSE(send(without, stateless("server/discover"))["result"].contains("instructions"));
}

TEST_CASE("requests that name a revision badly are refused") {
    mcp::Server server = make_server();

    Json other = stateless("tools/list");
    other["params"]["_meta"]["io.modelcontextprotocol/protocolVersion"] = "2030-01-01";
    const Json refused = send(server, other);
    CHECK(code_of(refused) == -32022);
    CHECK(refused["error"]["data"] == Json{{"supported", Json::array({"2026-07-28"})}, {"requested", "2030-01-01"}});

    other["params"]["_meta"].erase("io.modelcontextprotocol/clientCapabilities");
    CHECK(code_of(send(server, other)) == -32022);

    Json incomplete = stateless("tools/list");
    incomplete["params"]["_meta"].erase("io.modelcontextprotocol/clientCapabilities");
    CHECK(code_of(send(server, incomplete)) == -32602);

    // Neither initialize nor _meta.
    const Json unopened = send(server, request("tools/list"));
    CHECK(code_of(unopened) == -32602);
    CHECK(unopened["error"]["message"].get<std::string>().find("2026-07-28") != std::string::npos);
    CHECK(code_of(send(server, request("server/discover"))) == -32602);
}

TEST_CASE("a call that cannot be done is a failed result, with what to change") {
    mcp::Server server = make_server();
    send(server, initialize("2025-11-25"));
    const auto failure = [&](const std::string& tool, const Json& arguments) {
        const Json reply = send(server, request("tools/call", {{"name", tool}, {"arguments", arguments}}));
        CHECK(reply["result"]["isError"] == true);
        return text_of(reply);
    };

    CHECK(failure("describe", Json::object()) == "describe needs the argument 'name'");
    CHECK(failure("describe", {{"name", nullptr}}) == "describe needs the argument 'name'");
    CHECK(failure("describe", {{"name", 1}}) == "argument 'name' of describe must be a string");
    CHECK(failure("describe", {{"name", "a"}, {"count", 1.5}}) == "argument 'count' of describe must be an integer");
    CHECK(failure("describe", {{"name", "a"}, {"count", 18446744073709551615ull}}) ==
          "argument 'count' of describe must be an integer");
    CHECK(failure("describe", {{"name", "a"}, {"steps", {"a", 2}}}) ==
          "argument 'steps' of describe must be a list of strings");
    for (const std::string wrong : {"loud", "Warm", ""}) {
        CHECK(failure("describe", {{"name", "a"}, {"tone", wrong}}) ==
              "argument 'tone' of describe must be one of: warm, cold");
    }
    CHECK(failure("describe", {{"name", "a"}, {"tone", 1}}) == "argument 'tone' of describe must be a string");
    CHECK(failure("describe", {{"name", "a"}, {"nmae", "b"}}) == "describe has no argument 'nmae'");
    CHECK(failure("fail", Json::object()) == "nothing to do");
    CHECK(failure("throw", Json::object()) == "throw failed: disk gone");
    CHECK(failure("fail", nullptr) == "nothing to do");
}

TEST_CASE("allowed values on another type than String fail the calls that give the argument") {
    mcp::Server server({.name = "test", .version = "1"});
    server.add_tool(
        {.name = "count",
         .parameters =
             {{.name = "from", .type = mcp::EType::Integer, .allowed_values = {"1", "2"}, .is_required = false}},
         .handler = [](const mcp::Arguments&) { return mcp::text("counted"); }});
    send(server, initialize("2025-11-25"));

    const Json listed = send(server, request("tools/list"));
    CHECK(listed["result"]["tools"][0]["inputSchema"]["properties"]["from"] == Json{{"type", "integer"}});

    const Json refused = send(server, request("tools/call", {{"name", "count"}, {"arguments", {{"from", 1}}}}));
    CHECK(refused["result"]["isError"] == true);
    CHECK(text_of(refused) ==
          "argument 'from' of count is declared wrongly in the server: only a string can have allowed values");
    CHECK(text_of(send(server, request("tools/call", {{"name", "count"}}))) == "counted");
}

TEST_CASE("a tool that is declared wrongly is left out, and stderr says why") {
    const auto says = [](const std::string& answer) {
        return [answer](const mcp::Arguments&) { return mcp::text(answer); };
    };
    mcp::Server server({.name = "test", .version = "1"});
    std::ostringstream errors;
    std::streambuf* const real_errors = std::cerr.rdbuf(errors.rdbuf());
    server.add_tool({.name = "same", .handler = says("first")});
    server.add_tool({.name = "same", .handler = says("second")});
    server.add_tool({.name = "empty"});
    server.add_tool({.handler = says("nameless")});
    server.add_tool({.name = "good", .handler = says("good")});
    std::cerr.rdbuf(real_errors);
    CHECK(errors.str() == "arcstone-mcp: tool 'same' was not added: another tool has this name\n"
                          "arcstone-mcp: tool 'empty' was not added: it has no handler\n"
                          "arcstone-mcp: a tool was not added: it has no name\n");

    send(server, initialize("2025-11-25"));
    const Json listed = send(server, request("tools/list"));
    REQUIRE(listed["result"]["tools"].size() == 2);
    CHECK(listed["result"]["tools"][0]["name"] == "same");
    CHECK(listed["result"]["tools"][1]["name"] == "good");
    CHECK(text_of(send(server, request("tools/call", {{"name", "same"}}))) == "first");
    CHECK(text_of(send(server, request("tools/call", {{"name", "good"}}))) == "good");
    CHECK(code_of(send(server, request("tools/call", {{"name", "empty"}}))) == -32602);
}

TEST_CASE("malformed messages and unknown names are protocol errors") {
    mcp::Server server = make_server();
    send(server, initialize("2025-11-25"));

    CHECK(code_of(send(server, request("tools/call", {{"name", "absent"}}))) == -32602);
    CHECK(code_of(send(server, request("tools/call"))) == -32602);
    CHECK(code_of(send(server, request("tools/call", {{"name", "fail"}, {"arguments", 1}}))) == -32602);
    CHECK(code_of(send(server, request("tools/list", {{"cursor", "2"}}))) == -32602);
    CHECK(code_of(send(server, request("resources/list"))) == -32601);

    const Json garbled = send_text(server, "{nonsense");
    CHECK(code_of(garbled) == -32700);
    CHECK_FALSE(garbled.contains("id"));
    CHECK(code_of(send_text(server, "[]")) == -32600);
    CHECK(code_of(send_text(server, R"({"jsonrpc":"2.0","id":null,"method":"ping"})")) == -32600);
    CHECK(code_of(send_text(server, R"({"id":1,"method":"ping"})")) == -32600);

    // Responses and notifications take no reply.
    CHECK_FALSE(server.handle(R"({"jsonrpc":"2.0","id":1,"result":{}})"));
    CHECK_FALSE(server.handle(R"({"jsonrpc":"2.0","method":"notifications/cancelled","params":{"requestId":7}})"));
}

TEST_CASE("run answers one line per request and skips empty lines") {
    mcp::Server server = make_server();
    std::istringstream input(initialize("2025-11-25").dump() + "\r\n\n" + request("ping").dump() + "\n");
    std::ostringstream output;
    CHECK(server.run(input, output) == 0);

    std::istringstream replies(output.str());
    std::string line;
    int count = 0;
    while (std::getline(replies, line)) {
        CHECK(Json::parse(line)["id"] == 7);
        ++count;
    }
    CHECK(count == 2);
}

TEST_CASE("without a client that asks for it, progress goes nowhere") {
    mcp::Arguments().report_progress(1, 2);
    std::uint64_t reported = 0;
    mcp::Arguments({}, {}, [&reported](std::uint64_t done, std::uint64_t) { reported = done; }).report_progress(1, 2);
    CHECK(reported == 1);
}

TEST_CASE("a call is not cancelled unless whoever makes it says so") {
    CHECK_FALSE(mcp::Arguments().is_cancelled());
    CHECK(mcp::Arguments({}, [] { return true; }).is_cancelled());

    mcp::Server server({.name = "test", .version = "1"});
    server.add_tool({.name = "ask", .handler = [](const mcp::Arguments& arguments) {
                         return mcp::text(arguments.is_cancelled() ? "cancelled" : "not cancelled");
                     }});
    send(server, initialize("2025-11-25"));
    CHECK(text_of(send(server, request("tools/call", {{"name", "ask"}}))) == "not cancelled");
}
