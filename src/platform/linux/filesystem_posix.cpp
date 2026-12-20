// SPDX-License-Identifier: MIT
//
// The POSIX (Linux) half of the file-system HAL (ADR-050 AF7, issue #179).
//
// `rename(2)` is the primitive here: within one file system it is atomic and it replaces an
// existing destination, which is exactly the contract `FileSystem::replace` documents. It is *not*
// atomic across file systems (the kernel falls back to a copy), which is why the storage module
// puts its temp file in the target's own directory.
//
// `platform_flush` is `fsync(2)` on the file. `platform_flush_directory` opens the directory
// `O_RDONLY | O_DIRECTORY` and fsyncs it, which is what makes the rename's new directory entry
// durable; without it a power loss can leave the file's bytes on disk under the *old* name.
//
// Everything here is blocking and only ever runs on an `IoTaskExecutor` worker (ADR-021).

#include "filesystem_internal.hpp"
#include "tessera/hal/filesystem.hpp"

#ifdef TESSERA_HAS_IO_URING
#include "io_uring_file.hpp"
#endif

#include <algorithm>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <string>
#include <system_error>
#include <unistd.h>

namespace tessera::hal::detail {
namespace {

[[nodiscard]] FileError errno_error(std::string_view step) {
    return FileError{FileErrorCode::Io, step, static_cast<std::int64_t>(errno)};
}

[[nodiscard]] FileError mapped_errno(std::string_view step, int error) {
    if (error == ENOENT) {
        return FileError{FileErrorCode::NotFound, step, static_cast<std::int64_t>(error)};
    }
    if (error == ENOTDIR) {
        return FileError{FileErrorCode::NotADirectory, step, static_cast<std::int64_t>(error)};
    }
    if (error == EACCES || error == EPERM || error == ELOOP) {
        return FileError{FileErrorCode::AccessDenied, step, static_cast<std::int64_t>(error)};
    }
    return FileError{FileErrorCode::Io, step, static_cast<std::int64_t>(error)};
}

[[nodiscard]] FileError cancelled_error(std::string_view step) {
    return FileError{FileErrorCode::Cancelled, step, 0};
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
    const std::string target(path);
    const int descriptor = ::open(target.c_str(), O_RDONLY | O_CLOEXEC);
    if (descriptor < 0) {
        return std::unexpected(mapped_errno(step, errno));
    }
    std::string bytes;
    bytes.resize(max_bytes);
    std::size_t received = 0;
#ifdef TESSERA_HAS_IO_URING
    // The cancellable arm: one ring for the whole transfer. `Unavailable` is the counted
    // fallback; it may still report bytes already transferred, so the chunk loop resumes there.
    const IoUringTransfer ring =
        io_uring_read(descriptor, bytes.data(), max_bytes, offset, cancellation);
    if (ring.status != IoUringStatus::Unavailable) {
        const int closed = ::close(descriptor);
        if (ring.status == IoUringStatus::Cancelled ||
            (cancellation != nullptr && cancellation->cancelled())) {
            return std::unexpected(cancelled_error(step));
        }
        if (ring.status == IoUringStatus::Error) {
            return std::unexpected(ring.error == 0 ? FileError{FileErrorCode::Io, step, 0}
                                                   : mapped_errno(step, ring.error));
        }
        if (closed != 0) {
            return std::unexpected(mapped_errno(step, errno));
        }
        return bytes;
    }
    received = ring.bytes;
#endif
    while (received < max_bytes) {
        if (cancellation != nullptr && cancellation->cancelled()) {
            ::close(descriptor);
            return std::unexpected(cancelled_error(step));
        }
        const std::size_t chunk = std::min(kIoChunkBytes, max_bytes - received);
        const ssize_t count = ::pread(descriptor, bytes.data() + received, chunk,
                                      static_cast<off_t>(offset + received));
        if (count < 0) {
            if (errno == EINTR) {
                continue;
            }
            const int saved = errno;
            ::close(descriptor);
            return std::unexpected(mapped_errno(step, saved));
        }
        if (count == 0) {
            ::close(descriptor);
            return std::unexpected(FileError{FileErrorCode::Io, step, 0});
        }
        received += static_cast<std::size_t>(count);
    }
    const int closed = ::close(descriptor);
    if (cancellation != nullptr && cancellation->cancelled()) {
        return std::unexpected(cancelled_error(step));
    }
    if (closed != 0) {
        return std::unexpected(mapped_errno(step, errno));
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
    int flags = O_CLOEXEC;
    switch (mode) {
    case WriteMode::Truncate:
        flags |= O_WRONLY | O_CREAT | O_TRUNC;
        break;
    case WriteMode::NoFollow:
        flags |= O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW;
        break;
    case WriteMode::Append:
        flags |= O_WRONLY | O_CREAT | O_APPEND;
        break;
    case WriteMode::Patch:
        flags |= O_RDWR;
        break;
    }
    const std::string target(path);
    const int descriptor = ::open(target.c_str(), flags, 0644);
    if (descriptor < 0) {
        return std::unexpected(mapped_errno(step, errno));
    }
    std::size_t written = 0;
#ifdef TESSERA_HAS_IO_URING
    const IoUringTransfer ring = io_uring_write(descriptor, data.data(), data.size(), offset,
                                                mode == WriteMode::Append, cancellation);
    if (ring.status != IoUringStatus::Unavailable) {
        const int closed = ::close(descriptor);
        if (ring.status == IoUringStatus::Cancelled ||
            (cancellation != nullptr && cancellation->cancelled())) {
            return std::unexpected(cancelled_error(step));
        }
        if (ring.status == IoUringStatus::Error) {
            return std::unexpected(ring.error == 0 ? FileError{FileErrorCode::Io, step, 0}
                                                   : mapped_errno(step, ring.error));
        }
        if (closed != 0) {
            return std::unexpected(mapped_errno(step, errno));
        }
        return {};
    }
    written = ring.bytes;
#endif
    while (written < data.size()) {
        if (cancellation != nullptr && cancellation->cancelled()) {
            ::close(descriptor);
            return std::unexpected(cancelled_error(step));
        }
        const std::size_t chunk = std::min(kIoChunkBytes, data.size() - written);
        ssize_t count = 0;
        if (mode == WriteMode::Append) {
            count = ::write(descriptor, data.data() + written, chunk);
        } else {
            count = ::pwrite(descriptor, data.data() + written, chunk,
                             static_cast<off_t>(offset + written));
        }
        if (count < 0) {
            if (errno == EINTR) {
                continue;
            }
            const int saved = errno;
            ::close(descriptor);
            return std::unexpected(mapped_errno(step, saved));
        }
        if (count == 0) {
            ::close(descriptor);
            return std::unexpected(FileError{FileErrorCode::Io, step, 0});
        }
        written += static_cast<std::size_t>(count);
    }
    const int closed = ::close(descriptor);
    if (cancellation != nullptr && cancellation->cancelled()) {
        return std::unexpected(cancelled_error(step));
    }
    if (closed != 0) {
        return std::unexpected(mapped_errno(step, errno));
    }
    return {};
}

FileResult platform_replace(std::string_view from, std::string_view to) {
    if (from.empty() || to.empty()) {
        return std::unexpected(FileError{FileErrorCode::Io, "replace", 0});
    }
    const std::string source(from);
    const std::string target(to);
    if (::rename(source.c_str(), target.c_str()) != 0) {
        return std::unexpected(errno_error("replace"));
    }
    return {};
}

FileResult platform_flush(std::string_view path) {
    const std::string target(path);
    const int descriptor = ::open(target.c_str(), O_RDONLY | O_CLOEXEC);
    if (descriptor < 0) {
        return std::unexpected(errno_error("flush"));
    }
    const int flushed = ::fsync(descriptor);
    const int saved = errno;
    ::close(descriptor);
    if (flushed != 0) {
        return std::unexpected(
            FileError{FileErrorCode::Io, "flush", static_cast<std::int64_t>(saved)});
    }
    return {};
}

FileResult platform_flush_directory(std::string_view path) {
    const std::string target(path.empty() ? std::string(".") : std::string(path));
    const int descriptor = ::open(target.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (descriptor < 0) {
        return std::unexpected(errno_error("flush-dir"));
    }
    const int flushed = ::fsync(descriptor);
    const int saved = errno;
    ::close(descriptor);
    if (flushed != 0) {
        // EINVAL is what a file system that does not support directory fsync reports; treating it
        // as a failure would make `Durable` unusable there, so it is reported as Unsupported.
        if (saved == EINVAL) {
            return std::unexpected(FileError{FileErrorCode::Unsupported, "flush-dir", saved});
        }
        return std::unexpected(
            FileError{FileErrorCode::Io, "flush-dir", static_cast<std::int64_t>(saved)});
    }
    return {};
}

} // namespace tessera::hal::detail
