// SPDX-License-Identifier: MIT
//
// The ReadDirectoryChangesW backend of `hal::FileWatcher` (issue #1898). One thread waits on a
// completion port and is the only one that issues or cancels I/O, so an OVERLAPPED and its buffer
// are freed only after their completion arrived.

#include "tessera/hal/file_watcher.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <array>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <windows.h>

namespace tessera::hal {
namespace {

constexpr ULONG_PTR kWakeKey = 0;
constexpr DWORD kRetryMs = 50;
constexpr DWORD kNotifyFilter = FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME |
                                FILE_NOTIFY_CHANGE_SIZE | FILE_NOTIFY_CHANGE_LAST_WRITE |
                                FILE_NOTIFY_CHANGE_ATTRIBUTES;

std::wstring widen(std::string_view text) {
    if (text.empty()) {
        return {};
    }
    const int size = static_cast<int>(text.size());
    const int length =
        ::MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), size, nullptr, 0);
    std::wstring wide(static_cast<std::size_t>(length), L'\0');
    if (length > 0) {
        ::MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), size, wide.data(),
                              length);
    }
    return wide;
}

// A network share (UNC, \\wsl.localhost included, or a mapped drive) may accept the request and
// then report nothing, so its owner polls.
bool is_remote(const std::wstring& path) {
    wchar_t volume[MAX_PATH + 1] = {};
    if (path.starts_with(L"\\\\") && !path.starts_with(L"\\\\?\\")) {
        return true;
    }
    if (::GetVolumePathNameW(path.c_str(), volume, MAX_PATH) == 0) {
        return false;
    }
    return ::GetDriveTypeW(volume) == DRIVE_REMOTE;
}

class Win32FileWatcher final : public FileWatcher {
public:
    Win32FileWatcher()
        : port_(::CreateIoCompletionPort(INVALID_HANDLE_VALUE, nullptr, 0, 1)) {}

    ~Win32FileWatcher() override {
        {
            const std::lock_guard lock(mutex_);
            stopping_ = true;
            for (auto& [id, entry] : entries_) {
                entry.sink = nullptr;
            }
        }
        if (thread_.joinable()) {
            wake();
            thread_.join();
        }
        for (auto& [id, entry] : entries_) {
            ::CloseHandle(entry.directory);
        }
        if (port_ != nullptr) {
            ::CloseHandle(port_);
        }
    }

    [[nodiscard]] std::optional<FileWatchId> watch(std::string_view directory, Sink sink) override {
        const std::wstring path = widen(directory);
        if (port_ == nullptr || path.empty() || !sink || is_remote(path)) {
            return std::nullopt;
        }
        const HANDLE handle = ::CreateFileW(
            path.c_str(), FILE_LIST_DIRECTORY,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
            FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED, nullptr);
        if (handle == INVALID_HANDLE_VALUE) {
            return std::nullopt;
        }
        FILE_BASIC_INFO info{};
        if (::GetFileInformationByHandleEx(handle, FileBasicInfo, &info, sizeof(info)) == 0 ||
            (info.FileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0) {
            ::CloseHandle(handle);
            return std::nullopt;
        }
        std::unique_lock lock(mutex_);
        const FileWatchId id = ++next_;
        if (::CreateIoCompletionPort(handle, port_, static_cast<ULONG_PTR>(id), 1) == nullptr) {
            ::CloseHandle(handle);
            return std::nullopt;
        }
        Entry& entry = entries_[id];
        entry.directory = handle;
        entry.sink = std::move(sink);
        if (!thread_.joinable()) {
            thread_ = std::thread([this] { run(); });
        }
        wake();
        // Windows reports only changes made after the first read is issued, and the watcher thread
        // issues it: returning earlier would lose a write made right after this call.
        armed_.wait(lock, [&entry] { return entry.started; });
        return id;
    }

    void unwatch(FileWatchId id) override {
        const std::lock_guard lock(mutex_);
        const auto found = entries_.find(id);
        if (found != entries_.end()) {
            found->second.sink = nullptr; // the thread cancels and frees it
            wake();
        }
    }

private:
    struct Entry {
        HANDLE directory = INVALID_HANDLE_VALUE;
        Sink sink;
        OVERLAPPED overlapped{};
        alignas(DWORD) std::array<std::byte, 16 * 1024> buffer{};
        std::optional<FileWatchSignal> pending{};
        bool started = false; // the first read was issued (or failed)
        bool armed = false;
        bool cancelled = false;
        bool dead = false; // no further reads: the directory is gone
    };

    void wake() noexcept {
        ::PostQueuedCompletionStatus(port_, 0, kWakeKey, nullptr);
    }

    static void deliver(Entry& entry, FileWatchSignal signal) {
        if (!entry.sink) {
            return;
        }
        if (entry.pending == FileWatchSignal::Lost) {
            signal = FileWatchSignal::Lost;
        }
        if (entry.sink(signal)) {
            entry.pending.reset();
        } else {
            entry.pending = signal;
        }
    }

    static void arm(Entry& entry) {
        entry.overlapped = {};
        entry.armed =
            ::ReadDirectoryChangesW(entry.directory, entry.buffer.data(),
                                    static_cast<DWORD>(entry.buffer.size()), FALSE, kNotifyFilter,
                                    nullptr, &entry.overlapped, nullptr) != 0;
        if (!entry.armed) {
            entry.dead = true;
            deliver(entry, FileWatchSignal::Lost);
        }
    }

    // Arms new watches, cancels and frees removed ones and retries refused signals. Returns the
    // wait the port should use; false in `alive` once stopping and nothing is in flight.
    DWORD service(bool& alive) {
        const std::lock_guard lock(mutex_);
        DWORD timeout = INFINITE;
        bool in_flight = false;
        for (auto it = entries_.begin(); it != entries_.end();) {
            Entry& entry = it->second;
            if (!entry.sink) {
                if (entry.armed && !entry.cancelled) {
                    entry.cancelled = true;
                    ::CancelIoEx(entry.directory, &entry.overlapped);
                }
                if (!entry.armed) {
                    ::CloseHandle(entry.directory);
                    it = entries_.erase(it);
                    continue;
                }
            } else {
                if (!entry.armed && !entry.dead) {
                    arm(entry);
                    entry.started = true;
                    armed_.notify_all();
                }
                if (entry.pending) {
                    deliver(entry, *entry.pending);
                    if (entry.pending) {
                        timeout = kRetryMs;
                    }
                }
            }
            in_flight = in_flight || entry.armed;
            ++it;
        }
        alive = !stopping_ || in_flight;
        return timeout;
    }

    void run() {
        for (;;) {
            bool alive = true;
            const DWORD timeout = service(alive);
            if (!alive) {
                return;
            }
            DWORD bytes = 0;
            ULONG_PTR key = kWakeKey;
            OVERLAPPED* overlapped = nullptr;
            const BOOL ok = ::GetQueuedCompletionStatus(port_, &bytes, &key, &overlapped, timeout);
            if (overlapped == nullptr) {
                if (ok == 0 && ::GetLastError() != WAIT_TIMEOUT) {
                    return;
                }
                continue;
            }
            const DWORD error = ok != 0 ? ERROR_SUCCESS : ::GetLastError();
            const std::lock_guard lock(mutex_);
            const auto found = entries_.find(static_cast<FileWatchId>(key));
            if (found == entries_.end()) {
                continue;
            }
            Entry& entry = found->second;
            entry.armed = false;
            if (error == ERROR_OPERATION_ABORTED) {
                continue;
            }
            if (error == ERROR_NOTIFY_ENUM_DIR || (error == ERROR_SUCCESS && bytes == 0)) {
                deliver(entry, FileWatchSignal::Overflow);
            } else if (error == ERROR_SUCCESS) {
                deliver(entry, FileWatchSignal::Changed);
            } else {
                entry.dead = true;
                deliver(entry, FileWatchSignal::Lost);
            }
        }
    }

    const HANDLE port_;
    std::mutex mutex_;
    std::condition_variable armed_;
    std::map<FileWatchId, Entry> entries_;
    FileWatchId next_ = 0;
    bool stopping_ = false;
    std::thread thread_;
};

} // namespace

std::unique_ptr<FileWatcher> create_native_file_watcher() {
    return std::make_unique<Win32FileWatcher>();
}

} // namespace tessera::hal
