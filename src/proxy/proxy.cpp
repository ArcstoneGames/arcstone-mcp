// Copyright 2026 Arcstone Games
// SPDX-License-Identifier: Apache-2.0
#include "proxy.h"

#include "../client_input.h"
#include "../protocol.h"
#include "copies.h"
#include "process.h"
#include "tool_list.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <format>
#include <iostream>
#include <memory>
#include <optional>
#include <string_view>
#include <utility>

#include <fcntl.h>
#include <io.h>

namespace arcstone::mcp::proxy {

namespace {

namespace fs = std::filesystem;

// How long a server that was just started may take to answer.
constexpr std::chrono::seconds answer_time{10};

// How often the proxy looks for a new build while the client sends nothing.
constexpr std::chrono::seconds check_interval{1};

// How often it looks, during a call, whether the client cancelled it.
constexpr std::chrono::milliseconds cancellation_interval{100};

// The id of the proxy's own request, which no client sees.
constexpr std::string_view check_id = "arcstone-mcp-proxy";

std::string utf8(const fs::path& path) {
    const std::u8string text = path.u8string();
    return {text.begin(), text.end()};
}

fs::path own_name() {
    std::wstring file(32768, L'\0'); // the longest path Windows has
    file.resize(GetModuleFileNameW(nullptr, file.data(), static_cast<DWORD>(file.size())));
    return fs::path(file).stem();
}

enum class EMessage { Request, Notification, Response, Invalid };

struct Message {
    EMessage kind = EMessage::Invalid;
    Json id{}; // null when there is none
    std::string method{};
    Json parameters{}; // null when there are none
    bool has_result = false;
    int error_code = protocol::invalid_request; // of an invalid message
};

Message read_message(std::string_view line) {
    Message message;
    Json json = Json::parse(line, nullptr, false);
    if (json.is_discarded()) {
        message.error_code = protocol::parse_error;
        return message;
    }
    if (!json.is_object()) {
        return message;
    }
    const auto id = json.find("id");
    const bool has_id = id != json.end();
    if (has_id && (id->is_string() || id->is_number_integer())) {
        message.id = *id;
    }
    message.has_result = json.contains("result");
    if (const auto method = json.find("method"); method != json.end()) {
        if (method->is_string() && (!has_id || !message.id.is_null())) {
            message.method = method->get<std::string>();
            message.kind = has_id ? EMessage::Request : EMessage::Notification;
            if (const auto parameters = json.find("params"); parameters != json.end()) {
                message.parameters = std::move(*parameters);
            }
        }
    } else if (message.has_result || json.contains("error")) {
        message.kind = EMessage::Response;
    }
    return message;
}

std::string error_reply(const Json& id, int code, std::string_view text) {
    Json reply = {{"jsonrpc", "2.0"}, {"error", {{"code", code}, {"message", text}}}};
    if (!id.is_null()) {
        reply["id"] = id;
    }
    return reply.dump();
}

// Whether a message of the server answers the request with that id. An error
// without an id answers a request that the server could not read.
bool is_reply_to(const Json& id, const Message& message) {
    return message.kind == EMessage::Response && (message.id == id || message.id.is_null());
}

// Tells one build of the server program from another.
struct Stamp {
    fs::file_time_type time;
    std::uintmax_t size = 0;

    bool operator==(const Stamp&) const = default;
};

std::optional<Stamp> stamp_of(const fs::path& file) {
    std::error_code error;
    Stamp stamp;
    stamp.time = fs::last_write_time(file, error);
    if (!error) {
        stamp.size = fs::file_size(file, error);
    }
    return error ? std::nullopt : std::optional(stamp);
}

class Proxy {
public:
    Proxy(const fs::path& name, const std::vector<std::wstring>& command)
        : name_(utf8(name)), program_(fs::absolute(command.front())), arguments_(command.begin() + 1, command.end()),
          copies_(name) {}

    int run() {
        if (!stamp_of(program_)) {
            say(std::format("there is no server program {}", utf8(program_)));
            return 1;
        }
        if (const std::string reason = start_new_build(); !reason.empty()) {
            say(std::format("cannot start the server {}: {}", utf8(program_), reason));
            return 1;
        }
        std::string line;
        while (std::cout) {
            switch (input_.read_line(line, check_interval)) {
            case ERead::Line:
                if (line.find_first_not_of(" \t\r") != std::string::npos) {
                    forward(line);
                }
                break;
            case ERead::TimedOut:
                look_for_new_build();
                break;
            case ERead::Closed:
                return 0;
            }
        }
        return 1;
    }

private:
    void say(std::string_view text) const { std::cerr << std::format("{}: {}\n", name_, text) << std::flush; }

    static void send_to_client(std::string_view line) { std::cout << line << '\n' << std::flush; }

    void forward(const std::string& line) {
        const Message message = read_message(line);
        switch (message.kind) {
        case EMessage::Invalid:
            // Not forwarded: not every server answers such a message, and the
            // proxy would wait for the reply.
            send_to_client(
                error_reply(message.id, message.error_code,
                            message.error_code == protocol::parse_error ? "Parse error: not JSON" : "Invalid request"));
            break;
        case EMessage::Request:
            // Not forwarded: it gets no reply for as long as the client listens,
            // and it is the proxy that knows when the tools change.
            if (Subscriptions::is_opened_by(message.method, message.parameters)) {
                send_to_client(subscriptions_.open(message.id, message.parameters));
            } else {
                forward_request(line, message);
            }
            break;
        case EMessage::Notification:
            if (message.method == "notifications/initialized") {
                initialized_ = line;
            } else if (message.method == "notifications/cancelled" && subscriptions_.close(message.parameters)) {
                break;
            }
            [[fallthrough]];
        case EMessage::Response:
            // Nothing to do if it fails: the next request starts a server.
            server_->write_line(line);
            break;
        }
    }

    void forward_request(const std::string& line, const Message& request) {
        const bool is_initialize = request.method == "initialize";
        if (is_initialize) { // a new session: the earlier one is not to be replayed
            initialize_.reset();
            initialized_.reset();
        }
        if (const std::string reason = prepare_server(); !reason.empty()) {
            say(std::format("cannot start the server: {}", reason));
            send_to_client(error_reply(request.id, protocol::internal_error,
                                       std::format("The server cannot be started: {}", reason)));
            return;
        }
        bool is_connected = server_->write_line(line);
        std::string reply_line;
        while (is_connected && read_reply_line(reply_line, request.id)) {
            const Message reply = read_message(reply_line);
            if (!is_reply_to(request.id, reply)) {
                send_to_client(reply_line);
                continue;
            }
            const bool has_capabilities = is_initialize || request.method == "server/discover";
            send_to_client(has_capabilities ? declare_list_changes(reply_line) : reply_line);
            if (is_initialize && reply.has_result) {
                initialize_ = line;
            }
            return;
        }
        // The call may have done part of its work, so it is not made again.
        server_->kill();
        say("the server ended during a call");
        send_to_client(error_reply(request.id, protocol::internal_error,
                                   "The server ended during this call, which may have done part of its work. "
                                   "It was not made again. The next call starts the server again."));
    }

    // The next line of the server while it answers a request. If the client
    // cancels the request, the server is told at once; whatever else the client
    // sends waits for the reply. Returns false if the server ended.
    bool read_reply_line(std::string& line, const Json& request_id) {
        for (;;) {
            if (const auto cancellation = input_.take_cancellation(request_id.dump())) {
                server_->write_line(*cancellation);
            }
            const ERead read = server_->read_line(line, cancellation_interval);
            if (read != ERead::TimedOut) {
                return read == ERead::Line;
            }
        }
    }

    // Sees to it that a server runs, of the newest build that works. Returns why
    // there is none, or nothing.
    std::string prepare_server() {
        const std::optional<Stamp> stamp = stamp_of(program_);
        std::string reason;
        if (!stamp) {
            reason = "it is missing";
        } else if (stamp == rejected_) {
            reason = "it did not start";
        } else if (stamp != current_) {
            reason = switch_to_new_build();
            if (reason.empty()) {
                return {};
            }
        }
        if (!reason.empty()) {
            say(std::format("an old build of the server answers, not {}: {}", utf8(program_), reason));
        }
        if (server_->is_running()) {
            return {};
        }
        reason.clear();
        if (auto server = start(copy_, reason)) {
            server_ = std::move(server);
        }
        return reason;
    }

    // Called while the client sends nothing, so that it hears of a new tool
    // without having to call another one first.
    void look_for_new_build() {
        const std::optional<Stamp> stamp = stamp_of(program_);
        // A build may write the program several times: wait until it is left alone.
        const bool is_settled = stamp == last_seen_;
        last_seen_ = stamp;
        if (!stamp || !is_settled || stamp == current_ || stamp == rejected_) {
            return;
        }
        const std::string reason = switch_to_new_build();
        // Anything else, such as a file in use, may be over at the next look.
        if (stamp == rejected_) {
            say(std::format("the new build of the server is not used: {}", reason));
        }
    }

    // Returns why the current server stays, or nothing.
    std::string switch_to_new_build() {
        const std::string reason = start_new_build();
        if (reason.empty()) {
            say("switched to the new build of the server");
            if (initialized_) {
                send_to_client(list_changed_notification());
            }
            for (const std::string& notification : subscriptions_.list_changed_notifications()) {
                send_to_client(notification);
            }
        }
        return reason;
    }

    // Puts a server of the program as it is now in place of the current one, if
    // any. Returns why it could not, or nothing.
    std::string start_new_build() {
        const std::optional<Stamp> stamp = stamp_of(program_);
        std::string reason;
        const fs::path copy = copies_.add(program_, reason);
        if (copy.empty()) {
            return reason;
        }
        if (!stamp || stamp_of(program_) != stamp) {
            copies_.remove(copy);
            return "it is being written";
        }
        auto server = start(copy, reason);
        if (!server) {
            rejected_ = stamp;
            copies_.remove(copy);
            return reason;
        }
        server_ = std::move(server); // stops the old one
        if (!copy_.empty()) {
            copies_.remove(copy_);
        }
        copy_ = copy;
        current_ = stamp;
        rejected_.reset();
        return {};
    }

    // Starts a server, checks that it answers and brings it to where the client
    // is. Returns nullptr and says why if it does not answer.
    std::unique_ptr<Process> start(const fs::path& copy, std::string& reason) const {
        auto server = Process::start(copy, arguments_, reason);
        if (!server) {
            return nullptr;
        }
        // Any reply to the ping will do, even an error: it shows that the server
        // reads and answers.
        const std::string check =
            initialize_ ? *initialize_ : Json{{"jsonrpc", "2.0"}, {"id", check_id}, {"method", "ping"}}.dump();
        const Json id = read_message(check).id;
        const auto deadline = std::chrono::steady_clock::now() + answer_time;
        std::string line;
        Message reply;
        ERead read = server->write_line(check) ? ERead::Line : ERead::Closed;
        while (read == ERead::Line && !is_reply_to(id, reply)) {
            const auto left =
                std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now());
            read = server->read_line(line, std::max(left, std::chrono::milliseconds{0}));
            if (read == ERead::Line) {
                reply = read_message(line);
            }
        }
        if (read == ERead::TimedOut) {
            server->kill();
            reason = std::format("it did not answer within {}", answer_time);
            return nullptr;
        }
        if (read == ERead::Closed) {
            reason = "it ended without answering";
            return nullptr;
        }
        if (initialize_ && !reply.has_result) {
            reason = "it refused the client's initialize message";
            return nullptr;
        }
        if (initialized_) {
            server->write_line(*initialized_);
        }
        return server;
    }

    std::string name_;
    fs::path program_;
    std::vector<std::wstring> arguments_;
    ClientInput input_{GetStdHandle(STD_INPUT_HANDLE)};

    // Destroyed after the server, whose program is one of the copies.
    Copies copies_;
    fs::path copy_; // the one that server_ runs
    std::optional<Stamp> current_;
    std::optional<Stamp> rejected_;   // a build that did not start
    std::optional<Stamp> last_seen_;  // by look_for_new_build()
    std::unique_ptr<Process> server_; // set once run() has started the first one

    // What a client that opens with initialize sent, for the servers to come.
    std::optional<std::string> initialize_;
    std::optional<std::string> initialized_;

    // Where a client that does not is told that the tools changed.
    Subscriptions subscriptions_;
};

} // namespace

int run(const std::vector<std::wstring>& command) {
    const std::string name = utf8(own_name());
    if (command.empty()) {
        std::cerr << std::format("usage: {} <server program> [<argument>...]\n", name);
        return 2;
    }
    // Messages pass through unchanged, line ends included.
    _setmode(_fileno(stdout), _O_BINARY);
    // A build that lacks a DLL must fail, not open a message box and wait. The
    // server inherits this.
    SetErrorMode(SEM_FAILCRITICALERRORS);
    try {
        return Proxy(own_name(), command).run();
    } catch (const std::exception& exception) {
        std::cerr << std::format("{}: {}\n", name, exception.what());
        return 1;
    }
}

} // namespace arcstone::mcp::proxy
