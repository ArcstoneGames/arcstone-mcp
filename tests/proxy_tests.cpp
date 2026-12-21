// Copyright 2026 Arcstone Games
// SPDX-License-Identifier: Apache-2.0
// Drives the proxy program as a client does, with a server program that the
// tests replace. Each test has a folder of its own, which is also the temporary
// folder of its proxies.
#include "proxy/process.h"
#include "proxy/windows_handle.h"

#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace {

namespace fs = std::filesystem;
namespace proxy = arcstone::mcp::proxy;
using Json = nlohmann::json;
using proxy::ERead;
using proxy::Process;

// Longer than the proxy waits for a server that does not answer.
constexpr std::chrono::seconds reply_time{30};

constexpr std::string_view initialize =
    R"({"jsonrpc":"2.0","id":"first","method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"test","version":"1"}}})";
constexpr std::string_view initialized = R"({"jsonrpc":"2.0","method":"notifications/initialized"})";

// What a client of revision 2026-07-28 sends with every request.
const Json stateless_meta = {{"io.modelcontextprotocol/protocolVersion", "2026-07-28"},
                             {"io.modelcontextprotocol/clientCapabilities", Json::object()}};

enum class EClient { Initialize, Stateless };

class Folder {
public:
    Folder() : path_(fs::path(PROXY_TESTS_FOLDER) / std::to_string(GetCurrentProcessId())) {
        fs::remove_all(path_);
        fs::create_directories(path_ / "temporary");
        SetEnvironmentVariableW(L"TMP", (path_ / "temporary").c_str());
        SetEnvironmentVariableW(L"TEMP", (path_ / "temporary").c_str());
    }
    ~Folder() {
        std::error_code ignored;
        fs::remove_all(path_, ignored);
    }
    Folder(const Folder&) = delete;
    Folder& operator=(const Folder&) = delete;

    // A space and a letter that is not ASCII, as in some folders of users.
    fs::path server() const { return path_ / L"the server \u00e9.exe"; }
    fs::path file(std::string_view name) const { return path_ / name; }
    fs::path copies() const { return path_ / "temporary" / fs::path(PROXY).stem(); }

    // As a build does: the file is written again, with a new date.
    void build(const char* program) const {
        fs::copy_file(program, server(), fs::copy_options::overwrite_existing);
        fs::last_write_time(server(), fs::file_time_type::clock::now());
    }

private:
    fs::path path_;
};

class Client {
public:
    Client(const Folder& folder, EClient kind, const std::vector<std::wstring>& arguments = {}) : kind_(kind) {
        std::vector<std::wstring> command{folder.server().native()};
        command.insert(command.end(), arguments.begin(), arguments.end());
        std::string reason;
        process_ = Process::start(PROXY, command, reason);
        INFO(reason);
        REQUIRE(process_);
        if (kind == EClient::Initialize) {
            send(initialize);
            CHECK(Json::parse(receive())["result"]["protocolVersion"] == "2025-11-25");
            send(initialized);
        } else { // wait until the proxy has made its copy
            call("build");
        }
    }

    void send(std::string_view line) { REQUIRE(process_->write_line(line)); }

    std::string receive() {
        std::string line;
        REQUIRE(process_->read_line(line, reply_time) == ERead::Line);
        return line;
    }

    std::string call_message(std::string_view tool, const Json& arguments = Json::object()) {
        Json parameters = {{"name", tool}, {"arguments", arguments}};
        if (kind_ == EClient::Stateless) {
            parameters["_meta"] = stateless_meta;
        }
        return Json{{"jsonrpc", "2.0"}, {"id", ++last_id_}, {"method", "tools/call"}, {"params", parameters}}.dump();
    }

    // The whole reply, which has to be the one to this call.
    Json call(std::string_view tool, const Json& arguments = Json::object()) {
        send(call_message(tool, arguments));
        const Json reply = Json::parse(receive());
        INFO(reply.dump());
        REQUIRE(reply["id"] == last_id_);
        return reply;
    }

    std::string text(std::string_view tool) {
        const Json reply = call(tool);
        INFO(reply.dump());
        REQUIRE(reply.contains("result"));
        return reply["result"]["content"][0]["text"];
    }

    int leave() { return process_->stop(); }

private:
    EClient kind_;
    std::unique_ptr<Process> process_;
    int last_id_ = 0;
};

proxy::Handle open_process(DWORD access, const std::string& process_id) {
    proxy::Handle process(OpenProcess(access, FALSE, std::stoul(process_id)));
    REQUIRE(process.is_open());
    return process;
}

bool has_ended(const proxy::Handle& process) { return WaitForSingleObject(process.get(), 5000) == WAIT_OBJECT_0; }

std::string read_file(const fs::path& file) {
    std::ifstream stream(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(stream), {}};
}

int count_files(const fs::path& folder, std::string_view extension) {
    int count = 0;
    for (const auto& entry : fs::directory_iterator(folder)) {
        count += entry.path().extension() == extension ? 1 : 0;
    }
    return count;
}

} // namespace

TEST_CASE("messages pass through the proxy unchanged") {
    const Folder folder;
    folder.build(FIRST_SERVER);

    // The same session with and without the proxy.
    const std::string meta = stateless_meta.dump();
    const std::vector<std::vector<std::string>> sessions = {
        {std::string(initialize), std::string(initialized), R"({"jsonrpc":"2.0","id":2,"method":"tools/list"})",
         R"({ "id":3, "params":{"name":"build"},"method":"tools/call", "jsonrpc":"2.0"})"
         "\r",
         R"({"jsonrpc":"2.0","id":4,"method":"tools/call","params":{"name":"large"}})",
         R"({"jsonrpc":"2.0","id":"é","method":"no/such/method"})"},
        {std::format(R"({{"jsonrpc":"2.0","id":1,"method":"server/discover","params":{{"_meta":{}}}}})", meta),
         std::format(R"({{"jsonrpc":"2.0","id":2,"method":"tools/list","params":{{"_meta":{}}}}})", meta),
         std::format(R"({{"jsonrpc":"2.0","id":3,"method":"tools/call","params":{{"name":"build","_meta":{}}}}})",
                     meta)}};
    for (const std::vector<std::string>& session : sessions) {
        std::string reason;
        const auto direct = Process::start(folder.server(), {}, reason);
        const auto proxied = Process::start(PROXY, {folder.server().native()}, reason);
        REQUIRE(direct);
        REQUIRE(proxied);
        for (const std::string& line : session) {
            INFO(line);
            REQUIRE(direct->write_line(line));
            REQUIRE(proxied->write_line(line));
            if (line == initialized) {
                continue;
            }
            std::string expected;
            std::string received;
            REQUIRE(direct->read_line(expected, reply_time) == ERead::Line);
            REQUIRE(proxied->read_line(received, reply_time) == ERead::Line);
            CHECK(received == expected);
        }
        CHECK(proxied->stop() == 0);
    }
}

TEST_CASE("the server gets the arguments given to the proxy") {
    const Folder folder;
    folder.build(FIRST_SERVER);
    Client client(folder, EClient::Stateless, {L"mcp", L"", L"two words", L"a\"b", L"c:\\d e\\", L"\\\\\"f"});
    CHECK(client.text("arguments") == R"([mcp][][two words][a"b][c:\d e\][\\"f])");
}

TEST_CASE("the proxy answers messages that cannot be forwarded") {
    const Folder folder;
    folder.build(FIRST_SERVER);
    Client client(folder, EClient::Stateless);
    client.send("not JSON");
    CHECK(Json::parse(client.receive())["error"]["code"] == -32700);
    client.send(R"([{"jsonrpc":"2.0","id":1,"method":"ping"}])");
    CHECK(Json::parse(client.receive())["error"]["code"] == -32600);
    client.send(R"({"jsonrpc":"2.0","id":7})");
    CHECK(Json::parse(client.receive())["id"] == 7);
    CHECK(client.text("build") == "first");
}

TEST_CASE("the request after a build is answered by the new server") {
    const Folder folder;
    for (const EClient kind : {EClient::Initialize, EClient::Stateless}) {
        folder.build(FIRST_SERVER);
        Client client(folder, kind);
        CHECK(client.text("build") == "first");
        const proxy::Handle old_server = open_process(SYNCHRONIZE, client.text("process_id"));

        folder.build(SECOND_SERVER); // throws if the file is in use
        CHECK(client.text("build") == "second");
        CHECK(has_ended(old_server));
        CHECK(client.text("is_initialized") == (kind == EClient::Initialize ? "yes" : "no"));

        folder.build(FIRST_SERVER);
        CHECK(client.text("build") == "first");
        CHECK(client.leave() == 0);
    }
}

TEST_CASE("the old server answers while there is no new one that works") {
    const Folder folder;
    for (const EClient kind : {EClient::Initialize, EClient::Stateless}) {
        folder.build(FIRST_SERVER);
        Client client(folder, kind);
        const std::string process_id = client.text("process_id");

        fs::remove(folder.server());
        CHECK(client.text("process_id") == process_id);

        std::ofstream(folder.server()) << "half a program";
        CHECK(client.text("process_id") == process_id);

        folder.build(BROKEN_SERVER);
        CHECK(client.text("process_id") == process_id);
        CHECK(client.text("process_id") == process_id);

        { // as while the linker writes it
            folder.build(SECOND_SERVER);
            const proxy::Handle writer(
                CreateFileW(folder.server().c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr));
            REQUIRE(writer.is_open());
            CHECK(client.text("process_id") == process_id);
        }
        CHECK(client.text("build") == "second");
    }
}

TEST_CASE("a new server that does not answer is given up once") {
    const Folder folder;
    folder.build(FIRST_SERVER);
    Client client(folder, EClient::Stateless);
    folder.build(SILENT_SERVER);
    CHECK(client.text("build") == "first");
    const auto start_time = std::chrono::steady_clock::now();
    CHECK(client.text("build") == "first");
    CHECK(std::chrono::steady_clock::now() - start_time < std::chrono::seconds(5));
}

TEST_CASE("a call during which the server ends is not made again") {
    const Folder folder;
    for (const EClient kind : {EClient::Initialize, EClient::Stateless}) {
        folder.build(FIRST_SERVER);
        Client client(folder, kind);
        const fs::path trace = folder.file("trace.txt");
        fs::remove(trace);
        const Json reply = client.call("crash", {{"file", trace.string()}});
        CHECK(reply["error"]["code"] == -32603);
        CHECK(client.text("build") == "first");
        CHECK(read_file(trace) == "ran\n");

        // Even if the program can no longer be started from where it was built.
        fs::remove(folder.server());
        CHECK(client.call("crash", {{"file", trace.string()}}).contains("error"));
        CHECK(client.text("build") == "first");
    }
}

TEST_CASE("nothing is left once the client leaves") {
    const Folder folder;
    folder.build(FIRST_SERVER);
    Client client(folder, EClient::Initialize);
    const proxy::Handle server = open_process(SYNCHRONIZE, client.text("process_id"));
    CHECK_FALSE(fs::is_empty(folder.copies()));
    CHECK(client.leave() == 0);
    CHECK(has_ended(server));
    CHECK(fs::is_empty(folder.copies()));
}

TEST_CASE("a proxy that is killed takes its server with it, and the next one cleans up") {
    const Folder folder;
    folder.build(FIRST_SERVER);
    Client killed(folder, EClient::Stateless);
    const proxy::Handle server = open_process(SYNCHRONIZE, killed.text("process_id"));
    REQUIRE(count_files(folder.copies(), ".lock") == 1);
    const std::string proxy_id = fs::directory_iterator(folder.copies())->path().stem().string();

    // A server that is busy does not see that its stdin is closed.
    killed.send(killed.call_message("hang"));
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    TerminateProcess(open_process(PROCESS_TERMINATE, proxy_id).get(), 1);
    CHECK(has_ended(server));
    CHECK(fs::exists(folder.copies() / proxy_id));

    Client next(folder, EClient::Stateless);
    CHECK_FALSE(fs::exists(folder.copies() / proxy_id));
    CHECK(count_files(folder.copies(), ".lock") == 1);

    // Two at once leave each other alone.
    Client another(folder, EClient::Stateless);
    CHECK(count_files(folder.copies(), ".lock") == 2);
    folder.build(SECOND_SERVER);
    CHECK(next.text("build") == "second");
    CHECK(another.text("build") == "second");
    CHECK(next.leave() == 0);
    CHECK(another.text("build") == "second");
    CHECK(another.leave() == 0);
    CHECK(fs::is_empty(folder.copies()));
}

TEST_CASE("without a server that works the proxy does not start") {
    const Folder folder;
    std::string reason;
    const auto without_server = Process::start(PROXY, {folder.server().native()}, reason);
    REQUIRE(without_server);
    std::string line;
    CHECK(without_server->read_line(line, reply_time) == ERead::Closed);
    CHECK(without_server->stop() == 1);

    folder.build(BROKEN_SERVER);
    const auto with_broken_server = Process::start(PROXY, {folder.server().native()}, reason);
    REQUIRE(with_broken_server);
    CHECK(with_broken_server->read_line(line, reply_time) == ERead::Closed);
    CHECK(with_broken_server->stop() == 1);
    CHECK(fs::is_empty(folder.copies()));
}

// Builds the project in tests/proxy_project, whose proxy is then run.
TEST_CASE("the proxy can be rebuilt while it runs") {
    const Folder folder;
    folder.build(FIRST_SERVER);
    const auto run_cmake = [](const std::string& arguments) {
        // cmd drops the outer quotes.
        return std::system(std::format("\"\"{}\" {}\"", CMAKE_PROGRAM, arguments).c_str());
    };
    const std::string build_folder = PROXY_PROJECT_BUILD;
    const std::string configure =
        std::format("-S \"{}\" -B \"{}\" {}", PROXY_PROJECT, build_folder, PROXY_PROJECT_OPTIONS);
    const std::string build = std::format("--build \"{}\" --config {}", build_folder, BUILD_CONFIGURATION);
    const fs::path program = fs::path(build_folder) / "bin" / "rebuilt_proxy.exe";
    const auto is_answering = [](Process& running) {
        std::string line;
        return running.write_line(R"({"jsonrpc":"2.0","id":1,"method":"ping"})") &&
               running.read_line(line, reply_time) == ERead::Line && line.find("\"result\"") != std::string::npos;
    };

    REQUIRE(run_cmake(configure + " -DNUMBER=1") == 0);
    REQUIRE(run_cmake(build) == 0);
    std::string reason;
    const auto first = Process::start(program, {folder.server().native()}, reason);
    REQUIRE(first);
    REQUIRE(is_answering(*first));
    const auto first_time = fs::last_write_time(program);

    // Other build flags.
    REQUIRE(run_cmake(configure + " -DNUMBER=2") == 0);
    REQUIRE(run_cmake(build) == 0);
    const auto second_time = fs::last_write_time(program);
    CHECK(second_time != first_time);
    const auto second = Process::start(program, {folder.server().native()}, reason);
    REQUIRE(second);

    // From clean.
    REQUIRE(run_cmake(build + " --clean-first") == 0);
    CHECK(fs::last_write_time(program) != second_time);

    CHECK(is_answering(*first));
    CHECK(is_answering(*second));
    const auto third = Process::start(program, {folder.server().native()}, reason);
    REQUIRE(third);
    CHECK(is_answering(*third));
}
