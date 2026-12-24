// Copyright 2026 Arcstone Games
// SPDX-License-Identifier: Apache-2.0
#pragma once

// A Model Context Protocol (MCP) server that offers tools.
//
//   arcstone::mcp::Server server({.name = "my_project_mcp", .version = "0.1.0"});
//   server.add_tool({
//       .name = "query",
//       .description = "Show where an ID is defined and what uses it",
//       .is_read_only = true,
//       .parameters = {{.name = "project", .description = "Project folder"},
//                      {.name = "id", .is_required = false}},
//       .handler = [](const arcstone::mcp::Arguments& arguments) -> arcstone::mcp::ToolResult {
//           const std::string project = arguments.string("project");
//           return arcstone::mcp::text(answer); // or arcstone::mcp::error("no such ID")
//       }});
//   return server.run_stdio();
//
// It serves clients that open with "initialize" (revisions 2025-06-18 and
// 2025-11-25) and clients of revision 2026-07-28, which name the revision on
// every request.

#include <cstdint>
#include <functional>
#include <iosfwd>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace arcstone::mcp {

enum class EType { String, Integer, Number, Boolean, StringList };

// Every member of these structs has a default, so that a call site can leave
// out what it does not need without a warning.
struct Parameter {
    std::string name{};
    EType type = EType::String;
    std::string description{};
    // The only values that a String may have. Any, when empty. On another type
    // they are a mistake, and a call that gives the argument fails.
    std::vector<std::string> allowed_values{};
    bool is_required = true;
};

// What a tool was called with. The server has already checked it against the
// tool's parameters: required ones are there, and every one has its type and is
// one of the allowed values, if they are listed. An optional parameter the
// caller left out reads as empty, zero or false; has() tells it apart from a
// value that was given.
class Arguments {
public:
    using Value = std::variant<std::string, std::int64_t, double, bool, std::vector<std::string>>;
    using Values = std::map<std::string, Value, std::less<>>;
    using IsCancelled = std::function<bool()>;
    using ReportProgress = std::function<void(std::uint64_t done, std::uint64_t total)>;

    Arguments() = default;
    explicit Arguments(Values values, IsCancelled is_cancelled = {}, ReportProgress report_progress = {})
        : values_(std::move(values)), is_cancelled_(std::move(is_cancelled)),
          report_progress_(std::move(report_progress)) {}

    bool has(std::string_view name) const { return values_.find(name) != values_.end(); }
    std::string string(std::string_view name) const { return get<std::string>(name); }
    std::int64_t integer(std::string_view name) const { return get<std::int64_t>(name); }
    double number(std::string_view name) const { return get<double>(name); }
    bool boolean(std::string_view name) const { return get<bool>(name); }
    std::vector<std::string> string_list(std::string_view name) const { return get<std::vector<std::string>>(name); }

    // Whether the client gave up this call. Ask only during the call, on the
    // handler's thread. Always false outside run_stdio().
    bool is_cancelled() const { return is_cancelled_ && is_cancelled_(); }

    // Tells the client how far the call is, in any unit. Call it as often as you
    // like. The rules of is_cancelled() apply.
    void report_progress(std::uint64_t done, std::uint64_t total) const {
        if (report_progress_) {
            report_progress_(done, total);
        }
    }

private:
    // Asking for another type than the parameter's throws, which the caller of
    // the tool sees as a failed call.
    template <typename Type>
    Type get(std::string_view name) const {
        const auto found = values_.find(name);
        return found == values_.end() ? Type{} : std::get<Type>(found->second);
    }

    Values values_;
    IsCancelled is_cancelled_;
    ReportProgress report_progress_;
};

struct ToolResult {
    std::string text{};
    bool is_error = false;
};

// The answer of a tool that worked.
constexpr ToolResult text(std::string answer) { return {.text = std::move(answer), .is_error = false}; }

// The answer of a tool that failed: say what to do about it.
constexpr ToolResult error(std::string message) { return {.text = std::move(message), .is_error = true}; }

struct Tool {
    std::string name{};
    std::string description{};
    // The tool changes nothing. Clients are told, and may then allow it where
    // they refuse others, or call it in parallel. Nothing checks that it is true.
    bool is_read_only = false;
    std::vector<Parameter> parameters{};
    std::function<ToolResult(const Arguments&)> handler{};
};

struct ServerInfo {
    std::string name{};
    std::string version{};
    // What a model should know to use the server well, beyond what each tool
    // says of itself. Sent once, when a client connects. Keep it short: a
    // client may cut it.
    std::string instructions{};
};

class Server {
public:
    explicit Server(ServerInfo info) : info_(std::move(info)) {}

    // Tools are listed in the order they were added. Each needs a handler and a
    // name of its own: one that lacks them is left out, and stderr says why.
    void add_tool(Tool tool);

    // Handles one message and returns the reply, without a newline, or nothing
    // when the message takes none.
    std::optional<std::string> handle(std::string_view message);

    // Handles one message per line until the input ends. Returns 0, or 1 when
    // a reply could not be written.
    int run(std::istream& input, std::ostream& output);

    // run() on stdin and stdout. Only messages to the client reach stdout:
    // whatever else is printed there while it runs, by a tool or a library, goes
    // to stderr.
    int run_stdio();

private:
    int answer_lines(const std::function<bool(std::string&)>& read_line, std::ostream& output);

    ServerInfo info_;
    std::vector<Tool> tools_;
    bool is_initialized_ = false; // the client opened with "initialize"
    // Whether the client's cancellation of a request has come: set by
    // run_stdio(). The ID is as in JSON. True only once for each cancellation.
    std::function<bool(std::string_view request_id)> take_cancellation_;
    // Sends a message during a call: set by run_stdio().
    std::function<void(std::string_view message)> send_;
};

} // namespace arcstone::mcp
