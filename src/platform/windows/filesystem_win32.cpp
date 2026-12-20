// SPDX-License-Identifier: MIT
//
// The Windows half of the file-system HAL (ADR-050 AF7, issue #179).
//
// **Why this file exists.** Windows is the lane where "just call rename" is wrong, twice over:
//
//   * `std::rename` (the C runtime, and what `std::filesystem::rename` bottoms out in on MSVC)
//   fails
//     with EEXIST when the destination already exists. That is exactly the case an atomic replace
//     is for, so it cannot be used.
//   * `std::filesystem::rename` is specified as "rename"; the replace-over-existing behaviour is
//   not
//     part of the standard. Relying on it makes the write work on one lane and fail on the other.
//
// The primitive that *is* specified for this is `MoveFileExW` with `MOVEFILE_REPLACE_EXISTING`, and
// that is what `platform_replace` calls. `MOVEFILE_WRITE_THROUGH` is added for the durable case,
// which is also why `platform_flush_directory` has nothing left to do here: the write-through flag
// flushes the rename itself.
//
// Everything in this file is a blocking Win32 call. It is only ever reached from an
// `IoTaskExecutor` worker (`Storage`'s work body), never from the UI thread (ADR-021).
//
// **Claimed, not assumed.** The semantics that matter - replace-over-existing, and the target
// surviving an aborted write - are asserted by `appfw_storage`'s real-file test
// (`tests/unit/appfw_storage_atomic_tests.cpp`, the `native_file_system` case) rather than trusted
// from this comment.

#include "filesystem_internal.hpp"
#include "tessera/hal/filesystem.hpp"
#include "tessera/hal/io_priority.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// `windows.h` defines `min`/`max` macros unless this guard comes first; they break `std::min`
// below. The other Windows TUs do the same (window.cpp, window_display_win.cpp).
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace tessera::hal::detail {
namespace {

[[nodiscard]] std::wstring widen(std::string_view text) {
    if (text.empty()) {
        return {};
    }
    const int length =
        MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    if (length <= 0) {
        return {};
    }
    std::wstring wide(static_cast<std::size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), wide.data(),
                        length);
    return wide;
}

[[nodiscard]] FileError last_error(std::string_view step) {
    return FileError{FileErrorCode::Io, step, static_cast<std::int64_t>(GetLastError())};
}

[[nodiscard]] FileError mapped_error(std::string_view step, DWORD code) {
    if (code == ERROR_FILE_NOT_FOUND || code == ERROR_PATH_NOT_FOUND) {
        return FileError{FileErrorCode::NotFound, step, static_cast<std::int64_t>(code)};
    }
    if (code == ERROR_ACCESS_DENIED) {
        return FileError{FileErrorCode::AccessDenied, step, static_cast<std::int64_t>(code)};
    }
    if (code == ERROR_DIRECTORY) {
        return FileError{FileErrorCode::NotADirectory, step, static_cast<std::int64_t>(code)};
    }
    return FileError{FileErrorCode::Io, step, static_cast<std::int64_t>(code)};
}

[[nodiscard]] FileError cancelled_error(std::string_view step) {
    return FileError{FileErrorCode::Cancelled, step, 0};
}

constexpr std::size_t kIoChunkBytes = 1u << 20;

struct OverlappedCancel {
    HANDLE handle = INVALID_HANDLE_VALUE;
    OVERLAPPED* overlapped = nullptr;
};

void cancel_overlapped(void* context) {
    auto* state = static_cast<OverlappedCancel*>(context);
    (void)::CancelIoEx(state->handle, state->overlapped);
}

// Performs one overlapped chunk on a handle opened with FILE_FLAG_OVERLAPPED. Returns true when
// `moved` bytes transferred. On failure `cancelled` distinguishes cancellation from an OS error.
[[nodiscard]] bool overlapped_chunk(HANDLE handle, void* buffer, DWORD bytes, std::uint64_t offset,
                                    bool write, FileCancellation* cancellation, std::size_t& moved,
                                    bool& cancelled, DWORD& error) {
    moved = 0;
    cancelled = false;
    error = 0;
    if (cancellation != nullptr && cancellation->cancelled()) {
        cancelled = true;
        return false;
    }
    HANDLE event = ::CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (event == nullptr) {
        error = ::GetLastError();
        return false;
    }
    OVERLAPPED overlapped{};
    overlapped.Offset = static_cast<DWORD>(offset & 0xFFFFFFFFu);
    overlapped.OffsetHigh = static_cast<DWORD>((offset >> 32) & 0xFFFFFFFFu);
    overlapped.hEvent = event;
    DWORD sync_bytes = 0;
    const BOOL started = write ? ::WriteFile(handle, buffer, bytes, &sync_bytes, &overlapped)
                               : ::ReadFile(handle, buffer, bytes, &sync_bytes, &overlapped);
    if (started != 0) {
        moved = sync_bytes;
        ::CloseHandle(event);
        return true;
    }
    const DWORD start_error = ::GetLastError();
    if (start_error != ERROR_IO_PENDING) {
        error = start_error;
        ::CloseHandle(event);
        return false;
    }
    OverlappedCancel cancel_state{handle, &overlapped};
    bool armed = false;
    if (cancellation != nullptr) {
        if (!cancellation->cancelled() &&
            cancellation->set_cancel_callback(&cancel_state, &cancel_overlapped)) {
            armed = true;
        }
        if (cancellation->cancelled()) {
            (void)::CancelIoEx(handle, &overlapped);
        }
    }
    const DWORD wait = ::WaitForSingleObject(event, INFINITE);
    if (armed) {
        cancellation->clear_cancel_callback();
    }
    DWORD done = 0;
    const BOOL result = ::GetOverlappedResult(handle, &overlapped, &done, FALSE);
    const DWORD result_error = result != 0 ? 0 : ::GetLastError();
    ::CloseHandle(event);
    if ((cancellation != nullptr && cancellation->cancelled()) ||
        result_error == ERROR_OPERATION_ABORTED) {
        cancelled = true;
        return false;
    }
    if (wait != WAIT_OBJECT_0 || result == 0) {
        error = result_error != 0 ? result_error : ERROR_IO_DEVICE;
        return false;
    }
    moved = done;
    return true;
}

// Opens `path` for reading and writing without truncating, which is what a flush needs: the file's
// bytes are already written, and only the buffers need pushing to the volume.
[[nodiscard]] bool open_for_flush(const std::wstring& path, HANDLE& handle) {
    handle = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE,
                         FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                         OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        return false;
    }
    // A background worker's handle inherits the very-low I/O hint (issue #1859). Best effort: the
    // flush is still correct if the hint is refused.
    (void)tessera::hal::apply_file_io_priority(reinterpret_cast<std::intptr_t>(handle));
    return true;
}

} // namespace

FileReadResult platform_read_file(std::string_view path, std::uint64_t offset,
                                  std::size_t max_bytes, std::string_view step,
                                  FileCancellation* cancellation) {
    if (path.empty()) {
        return std::unexpected(FileError{FileErrorCode::Io, step, 0});
    }
    if (cancellation != nullptr && cancellation->cancelled()) {
        return std::unexpected(cancelled_error(step));
    }
    const std::wstring target = widen(path);
    if (target.empty()) {
        return std::unexpected(FileError{FileErrorCode::Io, step, 0});
    }
    HANDLE handle = ::CreateFileW(
        target.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OVERLAPPED, nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        return std::unexpected(mapped_error(step, ::GetLastError()));
    }
    (void)tessera::hal::apply_file_io_priority(reinterpret_cast<std::intptr_t>(handle));
    std::string bytes;
    bytes.resize(max_bytes);
    std::size_t received = 0;
    while (received < max_bytes) {
        if (cancellation != nullptr && cancellation->cancelled()) {
            ::CloseHandle(handle);
            return std::unexpected(cancelled_error(step));
        }
        const std::size_t chunk = (std::min)(kIoChunkBytes, max_bytes - received);
        std::size_t moved = 0;
        bool cancelled = false;
        DWORD error = 0;
        if (!overlapped_chunk(handle, bytes.data() + received, static_cast<DWORD>(chunk),
                              offset + received, false, cancellation, moved, cancelled, error)) {
            ::CloseHandle(handle);
            if (cancelled) {
                return std::unexpected(cancelled_error(step));
            }
            return std::unexpected(mapped_error(step, error));
        }
        if (moved == 0) {
            ::CloseHandle(handle);
            return std::unexpected(FileError{FileErrorCode::Io, step, 0});
        }
        received += moved;
    }
    ::CloseHandle(handle);
    if (cancellation != nullptr && cancellation->cancelled()) {
        return std::unexpected(cancelled_error(step));
    }
    return bytes;
}

FileResult platform_write_file(std::string_view path, std::string_view data, WriteMode mode,
                               std::uint64_t offset, std::string_view step,
                               FileCancellation* cancellation) {
    if (path.empty()) {
        return std::unexpected(FileError{FileErrorCode::Io, step, 0});
    }
    if (cancellation != nullptr && cancellation->cancelled()) {
        return std::unexpected(cancelled_error(step));
    }
    const std::wstring target = widen(path);
    if (target.empty()) {
        return std::unexpected(FileError{FileErrorCode::Io, step, 0});
    }
    DWORD access = GENERIC_WRITE;
    DWORD disposition = CREATE_ALWAYS;
    DWORD flags = FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OVERLAPPED;
    switch (mode) {
    case WriteMode::Truncate:
        break;
    case WriteMode::NoFollow:
        disposition = OPEN_ALWAYS;
        flags |= FILE_FLAG_OPEN_REPARSE_POINT;
        break;
    case WriteMode::Append:
        disposition = OPEN_ALWAYS;
        break;
    case WriteMode::Patch:
        access = GENERIC_READ | GENERIC_WRITE;
        disposition = OPEN_EXISTING;
        break;
    }
    HANDLE handle = ::CreateFileW(target.c_str(), access,
                                  FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                  disposition, flags, nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        return std::unexpected(mapped_error(step, ::GetLastError()));
    }
    (void)tessera::hal::apply_file_io_priority(reinterpret_cast<std::intptr_t>(handle));
    if (mode == WriteMode::NoFollow) {
        FILE_ATTRIBUTE_TAG_INFO tag{};
        if (::GetFileInformationByHandleEx(handle, FileAttributeTagInfo, &tag, sizeof(tag)) != 0 &&
            (tag.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
            ::CloseHandle(handle);
            return std::unexpected(
                FileError{FileErrorCode::AccessDenied, step, ERROR_REPARSE_POINT_ENCOUNTERED});
        }
        LARGE_INTEGER start{};
        if (::SetFilePointerEx(handle, start, nullptr, FILE_BEGIN) == 0 ||
            ::SetEndOfFile(handle) == 0) {
            const DWORD truncate_error = ::GetLastError();
            ::CloseHandle(handle);
            return std::unexpected(mapped_error(step, truncate_error));
        }
    } else if (mode == WriteMode::Append) {
        LARGE_INTEGER size{};
        if (::GetFileSizeEx(handle, &size) == 0) {
            const DWORD size_error = ::GetLastError();
            ::CloseHandle(handle);
            return std::unexpected(mapped_error(step, size_error));
        }
        offset = static_cast<std::uint64_t>(size.QuadPart);
    }
    std::size_t written = 0;
    while (written < data.size()) {
        if (cancellation != nullptr && cancellation->cancelled()) {
            ::CloseHandle(handle);
            return std::unexpected(cancelled_error(step));
        }
        const std::size_t chunk = (std::min)(kIoChunkBytes, data.size() - written);
        std::size_t moved = 0;
        bool cancelled = false;
        DWORD error = 0;
        if (!overlapped_chunk(handle, const_cast<char*>(data.data() + written),
                              static_cast<DWORD>(chunk), offset + written, true, cancellation,
                              moved, cancelled, error)) {
            ::CloseHandle(handle);
            if (cancelled) {
                return std::unexpected(cancelled_error(step));
            }
            return std::unexpected(mapped_error(step, error));
        }
        if (moved == 0) {
            ::CloseHandle(handle);
            return std::unexpected(FileError{FileErrorCode::Io, step, 0});
        }
        written += moved;
    }
    ::CloseHandle(handle);
    if (cancellation != nullptr && cancellation->cancelled()) {
        return std::unexpected(cancelled_error(step));
    }
    return {};
}

FileResult platform_replace(std::string_view from, std::string_view to) {
    const std::wstring source = widen(from);
    const std::wstring target = widen(to);
    if (source.empty() || target.empty()) {
        return std::unexpected(FileError{FileErrorCode::Io, "replace", 0});
    }
    // MOVEFILE_REPLACE_EXISTING is the whole point: the destination is replaced atomically.
    // MOVEFILE_WRITE_THROUGH makes the rename itself durable before it returns.
    const DWORD flags = MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH;
    if (MoveFileExW(source.c_str(), target.c_str(), flags) == 0) {
        return std::unexpected(last_error("replace"));
    }
    return {};
}

FileResult platform_flush(std::string_view path) {
    const std::wstring wide = widen(path);
    if (wide.empty()) {
        return std::unexpected(FileError{FileErrorCode::Io, "flush", 0});
    }
    HANDLE handle = INVALID_HANDLE_VALUE;
    if (!open_for_flush(wide, handle)) {
        return std::unexpected(last_error("flush"));
    }
    const BOOL flushed = FlushFileBuffers(handle);
    const DWORD flush_error = flushed == 0 ? GetLastError() : 0;
    CloseHandle(handle);
    if (flushed == 0) {
        return std::unexpected(
            FileError{FileErrorCode::Io, "flush", static_cast<std::int64_t>(flush_error)});
    }
    return {};
}

FileResult platform_flush_directory(std::string_view) {
    // `MoveFileExW(..., MOVEFILE_WRITE_THROUGH)` in `platform_replace` already flushed the
    // directory entry, and Win32 offers no supported way to fsync a directory handle (opening one
    // needs FILE_FLAG_BACKUP_SEMANTICS and FlushFileBuffers on it is not documented to do
    // anything). A successful no-op is the honest answer; reporting Unsupported would make every
    // `Durable` write fail on this platform for no benefit.
    return {};
}

} // namespace tessera::hal::detail
