// Copyright 2026 Arcstone Games
// SPDX-License-Identifier: Apache-2.0
#include "arcstone/mcp.h"
#include "client_input.h"

#include <cstdio>
#include <iostream>
#include <streambuf>

#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif

namespace arcstone::mcp {

namespace {

#ifdef _WIN32
int duplicate(int descriptor) { return _dup(descriptor); }
int redirect(int from, int to) { return _dup2(from, to); }
std::FILE* open_for_writing(int descriptor) { return _fdopen(descriptor, "wb"); }
FileHandle standard_input() { return reinterpret_cast<FileHandle>(_get_osfhandle(_fileno(stdin))); }
#else
int duplicate(int descriptor) { return dup(descriptor); }
int redirect(int from, int to) { return dup2(from, to); }
std::FILE* open_for_writing(int descriptor) { return fdopen(descriptor, "wb"); }
FileHandle standard_input() { return STDIN_FILENO; }
#endif

constexpr int standard_output = 1;
constexpr int standard_error = 2;

// Writes to a C file, without buffering of its own.
class FileBuffer : public std::streambuf {
public:
    explicit FileBuffer(std::FILE* file) : file_(file) {}

protected:
    int overflow(int character) override {
        if (character == traits_type::eof()) {
            return traits_type::not_eof(character);
        }
        return std::fputc(character, file_);
    }
    std::streamsize xsputn(const char* text, std::streamsize size) override {
        return static_cast<std::streamsize>(std::fwrite(text, 1, static_cast<std::size_t>(size), file_));
    }
    int sync() override { return std::fflush(file_) == 0 ? 0 : -1; }

private:
    std::FILE* file_;
};

} // namespace

int Server::run_stdio() {
    // Keep the real stdout for the replies, and point stdout at stderr.
    std::cout.flush();
    std::fflush(stdout);
    const int saved = duplicate(standard_output);
    std::FILE* replies = saved < 0 ? nullptr : open_for_writing(saved);
    if (replies == nullptr || redirect(standard_error, standard_output) < 0) {
        std::cerr << "arcstone-mcp: cannot set stdout aside for the replies\n";
        return 1;
    }

    FileBuffer buffer(replies);
    std::ostream output(&buffer);
    // Read without std::cin, which cannot look ahead.
    ClientInput input(standard_input());
    take_cancellation_ = [&input](std::string_view request_id) {
        return input.take_cancellation(request_id).has_value();
    };
    send_ = [&output](std::string_view message) { output << message << '\n' << std::flush; };
    const int result =
        answer_lines([&input](std::string& line) { return input.read_line(line) == ERead::Line; }, output);
    take_cancellation_ = {};
    send_ = {};

    std::cout.flush();
    std::fflush(stdout);
    redirect(saved, standard_output);
    std::fclose(replies);
    return result;
}

} // namespace arcstone::mcp
