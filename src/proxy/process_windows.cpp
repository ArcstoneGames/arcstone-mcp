// Copyright 2026 Arcstone Games
// SPDX-License-Identifier: Apache-2.0
#include "process.h"
#include "windows_handle.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <format>
#include <limits>

namespace arcstone::mcp::proxy {

namespace {

// How long a program may take to leave once its stdin is closed.
constexpr std::chrono::milliseconds leave_time{3000};
// How often a read with a time limit looks for data.
constexpr std::chrono::milliseconds poll_interval{2};

constexpr DWORD wait_time(std::chrono::milliseconds time) { return static_cast<DWORD>(time.count()); }

// Adds an argument to a command line, quoted the way the C runtime and
// CommandLineToArgvW split it: backslashes count only before a quote.
void append_argument(std::wstring& command_line, std::wstring_view argument) {
    if (!command_line.empty()) {
        command_line += L' ';
    }
    if (!argument.empty() && argument.find_first_of(L" \t\n\v\"") == std::wstring_view::npos) {
        command_line += argument;
        return;
    }
    command_line += L'"';
    std::size_t backslashes = 0;
    for (const wchar_t character : argument) {
        if (character == L'\\') {
            ++backslashes;
            continue;
        }
        if (character == L'"') {
            command_line.append(backslashes * 2 + 1, L'\\');
        } else {
            command_line.append(backslashes, L'\\');
        }
        backslashes = 0;
        command_line += character;
    }
    command_line.append(backslashes * 2, L'\\');
    command_line += L'"';
}

// A pipe to the program that is run, which inherits only its own end.
struct Pipe {
    Handle ours;
    Handle theirs;
};

bool open_pipe(Pipe& pipe, bool they_read) {
    HANDLE read = nullptr;
    HANDLE write = nullptr;
    if (!CreatePipe(&read, &write, nullptr, 0)) {
        return false;
    }
    pipe.ours = Handle(they_read ? write : read);
    pipe.theirs = Handle(they_read ? read : write);
    return SetHandleInformation(pipe.theirs.get(), HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT) != 0;
}

// Our stderr, in a form that can be inherited; nowhere if we have none.
Handle inheritable_stderr() {
    const HANDLE own = GetStdHandle(STD_ERROR_HANDLE);
    HANDLE copy = nullptr;
    if (own != nullptr && own != INVALID_HANDLE_VALUE &&
        DuplicateHandle(GetCurrentProcess(), own, GetCurrentProcess(), &copy, 0, TRUE, DUPLICATE_SAME_ACCESS)) {
        return Handle(copy);
    }
    SECURITY_ATTRIBUTES inheritable{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
    return Handle(CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &inheritable, OPEN_EXISTING,
                              0, nullptr));
}

// The attributes of a process to create.
class Attributes {
public:
    explicit Attributes(DWORD count) {
        SIZE_T size = 0;
        InitializeProcThreadAttributeList(nullptr, count, 0, &size);
        storage_.resize(size);
        is_valid_ = InitializeProcThreadAttributeList(get(), count, 0, &size) != 0;
    }
    ~Attributes() {
        if (is_valid_) {
            DeleteProcThreadAttributeList(get());
        }
    }
    Attributes(const Attributes&) = delete;
    Attributes& operator=(const Attributes&) = delete;

    // The values must outlive this object.
    bool set(DWORD_PTR attribute, void* values, std::size_t size) {
        return is_valid_ && UpdateProcThreadAttribute(get(), 0, attribute, values, size, nullptr, nullptr);
    }
    LPPROC_THREAD_ATTRIBUTE_LIST get() { return reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage_.data()); }

private:
    std::vector<std::byte> storage_;
    bool is_valid_ = false;
};

} // namespace

struct Process::Handles {
    Handle job; // Windows ends what is in it when its last handle closes
    Handle process;
    Handle input;  // their stdin
    Handle output; // their stdout
};

Process::Process(std::unique_ptr<Handles> handles) : handles_(std::move(handles)) {}

Process::~Process() { stop(); }

std::unique_ptr<Process> Process::start(const std::filesystem::path& program,
                                        const std::vector<std::wstring>& arguments, std::string& reason) {
    const auto fail = [&reason](std::string_view action) {
        reason = std::format("cannot {} (Windows error {})", action, GetLastError());
        return nullptr;
    };

    auto handles = std::make_unique<Handles>();
    handles->job = Handle(CreateJobObjectW(nullptr, nullptr));
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!handles->job.is_open() ||
        !SetInformationJobObject(handles->job.get(), JobObjectExtendedLimitInformation, &limits, sizeof(limits))) {
        return fail("create a job");
    }

    Pipe input;
    Pipe output;
    const Handle errors = inheritable_stderr();
    if (!open_pipe(input, true) || !open_pipe(output, false) || !errors.is_open()) {
        return fail("open the pipes");
    }

    // It inherits these three handles and no other, and is in the job from its
    // first instruction.
    std::array<HANDLE, 3> inherited{input.theirs.get(), output.theirs.get(), errors.get()};
    HANDLE job = handles->job.get();
    Attributes attributes(2);
    if (!attributes.set(PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherited.data(), sizeof(inherited)) ||
        !attributes.set(PROC_THREAD_ATTRIBUTE_JOB_LIST, &job, sizeof(job))) {
        return fail("prepare the process");
    }
    STARTUPINFOEXW startup{};
    startup.StartupInfo.cb = sizeof(startup);
    startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    startup.StartupInfo.hStdInput = inherited[0];
    startup.StartupInfo.hStdOutput = inherited[1];
    startup.StartupInfo.hStdError = inherited[2];
    startup.lpAttributeList = attributes.get();

    std::wstring command_line;
    append_argument(command_line, program.native());
    for (const std::wstring& argument : arguments) {
        append_argument(command_line, argument);
    }
    PROCESS_INFORMATION information{};
    if (!CreateProcessW(program.c_str(), command_line.data(), nullptr, nullptr, TRUE,
                        EXTENDED_STARTUPINFO_PRESENT | CREATE_NO_WINDOW, nullptr, nullptr, &startup.StartupInfo,
                        &information)) {
        return fail("run it");
    }
    CloseHandle(information.hThread);
    handles->process = Handle(information.hProcess);
    handles->input = std::move(input.ours);
    handles->output = std::move(output.ours);
    return std::unique_ptr<Process>(new Process(std::move(handles)));
}

bool Process::write_line(std::string_view line) {
    std::string data(line);
    data += '\n';
    std::string_view left = data;
    while (!left.empty()) {
        const auto size = static_cast<DWORD>(std::min<std::size_t>(left.size(), std::numeric_limits<int>::max()));
        DWORD written = 0;
        if (!handles_->input.is_open() || !WriteFile(handles_->input.get(), left.data(), size, &written, nullptr)) {
            return false;
        }
        left.remove_prefix(written);
    }
    return true;
}

ERead Process::read_line(std::string& line, std::optional<std::chrono::milliseconds> time_limit) {
    const auto start_time = std::chrono::steady_clock::now();
    std::vector<char> block(64 * 1024);
    std::size_t searched = 0;
    for (;;) {
        const std::size_t end = received_.find('\n', searched);
        if (end != std::string::npos) {
            line.assign(received_, 0, end);
            received_.erase(0, end + 1);
            return ERead::Line;
        }
        searched = received_.size();
        if (!handles_->output.is_open()) {
            return ERead::Closed;
        }
        if (time_limit) {
            DWORD available = 0;
            if (!PeekNamedPipe(handles_->output.get(), nullptr, 0, nullptr, &available, nullptr)) {
                return ERead::Closed;
            }
            if (available == 0) {
                if (std::chrono::steady_clock::now() - start_time >= *time_limit) {
                    return ERead::TimedOut;
                }
                Sleep(wait_time(poll_interval));
                continue;
            }
        }
        DWORD size = 0;
        if (!ReadFile(handles_->output.get(), block.data(), static_cast<DWORD>(block.size()), &size, nullptr)) {
            return ERead::Closed;
        }
        received_.append(block.data(), size);
    }
}

bool Process::is_running() const {
    return WaitForSingleObject(handles_->process.get(), 0) == WAIT_TIMEOUT;
}

int Process::stop() {
    handles_->input.close();
    handles_->output.close();
    if (WaitForSingleObject(handles_->process.get(), wait_time(leave_time)) != WAIT_OBJECT_0) {
        kill();
    }
    DWORD exit_code = 1;
    GetExitCodeProcess(handles_->process.get(), &exit_code);
    return static_cast<int>(exit_code);
}

void Process::kill() {
    TerminateJobObject(handles_->job.get(), 1);
    WaitForSingleObject(handles_->process.get(), wait_time(leave_time));
}

} // namespace arcstone::mcp::proxy
