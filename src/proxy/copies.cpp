// Copyright 2026 Arcstone Games
// SPDX-License-Identifier: Apache-2.0
#include "copies.h"

#include <chrono>
#include <format>
#include <string_view>
#include <system_error>
#include <thread>

namespace arcstone::mcp::proxy {

namespace {

namespace fs = std::filesystem;

constexpr std::wstring_view lock_extension = L".lock";

// Fails while another process has the file open.
Handle open_lock(const fs::path& file, DWORD creation) {
    return Handle(CreateFileW(file.c_str(), GENERIC_WRITE | DELETE, 0, nullptr, creation, FILE_ATTRIBUTE_NORMAL,
                              nullptr));
}

// Deletes the file once the handle closes.
void delete_on_close(const Handle& file) {
    FILE_DISPOSITION_INFO disposition{};
    disposition.DeleteFile = TRUE;
    SetFileInformationByHandle(file.get(), FileDispositionInfo, &disposition, sizeof(disposition));
}

// A program that has just ended can still be in use for a moment, by Windows
// or by an antivirus.
bool remove_folder(const fs::path& folder) {
    constexpr int attempts = 20;
    constexpr std::chrono::milliseconds pause{50};
    for (int attempt = 0; attempt < attempts; ++attempt) {
        std::error_code error;
        fs::remove_all(folder, error);
        if (!error) {
            return true;
        }
        std::this_thread::sleep_for(pause);
    }
    return false;
}

void remove_leftovers(const fs::path& root) {
    std::error_code error;
    for (fs::directory_iterator entry(root, error), end; !error && entry != end; entry.increment(error)) {
        if (entry->path().extension() != lock_extension) {
            continue;
        }
        const Handle lock = open_lock(entry->path(), OPEN_EXISTING);
        if (!lock.is_open()) {
            continue; // its proxy is running
        }
        fs::path folder = entry->path();
        folder.replace_extension();
        std::error_code remove_error;
        fs::remove_all(folder, remove_error);
        if (!remove_error) { // otherwise the lock stays, for the next proxy to try
            delete_on_close(lock);
        }
    }
}

} // namespace

Copies::Copies(const fs::path& proxy_name) {
    const fs::path root = fs::temp_directory_path() / proxy_name;
    fs::create_directories(root);
    remove_leftovers(root);
    folder_ = root / std::to_wstring(GetCurrentProcessId());
    fs::path lock_file = folder_;
    lock_file += lock_extension;
    lock_ = open_lock(lock_file, CREATE_ALWAYS);
    if (!lock_.is_open()) {
        throw fs::filesystem_error("cannot create a lock file", lock_file,
                                   std::error_code(static_cast<int>(GetLastError()), std::system_category()));
    }
}

Copies::~Copies() {
    if (remove_folder(folder_)) {
        delete_on_close(lock_);
    }
}

fs::path Copies::add(const fs::path& program, std::string& reason) {
    const fs::path folder = folder_ / std::to_wstring(++copy_count_);
    const fs::path copy = folder / program.filename();
    std::error_code error;
    fs::create_directories(folder, error);
    if (!error) {
        fs::copy_file(program, copy, error);
    }
    if (error) {
        reason = std::format("cannot copy it (Windows error {})", error.value());
        remove_folder(folder);
        return {};
    }
    return copy;
}

void Copies::remove(const fs::path& copy) {
    remove_folder(copy.parent_path());
}

} // namespace arcstone::mcp::proxy
