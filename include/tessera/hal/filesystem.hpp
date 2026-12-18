// SPDX-License-Identifier: MIT

#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::hal {

// One entry in a directory listing. Only the name is exposed: the storage module composes paths
// itself, and a full `path` type here would drag `std::filesystem` into the public seam.
struct DirEntry {
    std::string name;
    std::uint64_t size = 0;
    bool is_file = false;
};

enum class FileErrorCode : std::uint8_t {
    None = 0,
    NotFound,      // the path does not exist
    NotADirectory, // a path component is not a directory
    AccessDenied,
    Io,          // read/write/flush/rename failed at the OS boundary
    TooLarge,    // a read exceeded the caller's cap
    Unsupported, // the platform cannot provide the requested guarantee
    Cancelled,   // the operation stopped because cancellation was requested
};

// How a blocking file operation observes cancellation without depending on the runtime's
// `CancellationToken` type (the HAL file-system library is a leaf, ADR-020). A caller implements
// `cancelled()` over its token; an implementation that can interrupt a syscall in flight also
// arms the optional callback. The callback runs on the cancelling thread; `clear_cancel_callback`
// waits for a running callback before returning, so the caller's callback context stays valid
// until then. Only one callback is armed at a time.
class FileCancellation {
public:
    virtual ~FileCancellation() = default;
    FileCancellation(const FileCancellation&) = delete;
    FileCancellation& operator=(const FileCancellation&) = delete;

    [[nodiscard]] virtual bool cancelled() const noexcept = 0;

    // Arms `callback(context)`; false means cancellation could not be subscribed (already
    // cancelled, unsupported, or another callback armed). The caller checks `cancelled()` after a
    // refusal; no clear is needed for an unarmed callback.
    virtual bool set_cancel_callback(void* context, void (*callback)(void*)) noexcept {
        (void)context;
        (void)callback;
        return false;
    }
    virtual void clear_cancel_callback() noexcept {}

protected:
    FileCancellation() = default;
};

struct FileError {
    FileErrorCode code = FileErrorCode::Io;
    // The step that failed ("read", "write", "flush", "replace", ...). Stable strings so tests and
    // diagnostics can assert on them; 0 native value means it does not apply.
    std::string_view step;
    std::int64_t native = 0;

    [[nodiscard]] bool operator==(const FileError&) const = default;
};

using FileResult = std::expected<void, FileError>;
using FileReadResult = std::expected<std::string, FileError>;

// The durability policy a write asks for (docs/design/services/storage.md section 4:
// "fsync policy documented per platform").
//
// Both policies flush the *temp file* before the rename, so a reader never observes a half-written
// document and a crash cannot leave a target whose bytes are still in the page cache while the
// rename is already durable. `Durable` additionally flushes the *directory* after the rename: on
// POSIX the new directory entry is the part that is not on disk yet, so `fsync(dir)` is what makes
// the rename itself survive a power loss. On Windows `MoveFileEx` with `MOVEFILE_WRITE_THROUGH`
// covers the rename and there is nothing further to flush.
//
// `BestEffort` is the default because a directory flush per write is a real cost for a UI-facing
// store, and its failure mode is narrow: a crash may lose the *last* write, but the file is either
// the complete old content or the complete new content, never a mixture.
enum class Durability : std::uint8_t {
    BestEffort = 0,
    Durable = 1,
};

// The OS-specific half of the storage module. Every method is a blocking syscall (or a short
// sequence of them) and is called only from an `IoTaskExecutor` worker, never from the UI thread
// (ADR-021).
//
// A conforming implementation must provide:
//
//   * `replace(from, to)` is **atomic**: afterwards `to` holds the complete old content or the
//     complete new content, is never missing and is never a mixture. `from` and `to` are always in
//     the same directory (the storage module creates its temp file beside the target so a
//     cross-device rename - which is not atomic - cannot happen). On Windows this is
//     `MoveFileEx(MOVEFILE_REPLACE_EXISTING)`, on POSIX `rename(2)`. A plain `std::rename` is *not*
//     a legal implementation: on Windows it fails when the target exists.
//   * `flush(path)` gets the file's bytes to stable storage and *reports* the failure instead of
//     swallowing it (`fsync` / `FlushFileBuffers`).
//   * `flush_directory(path)` makes the directory entry durable (`fsync` on the directory on POSIX;
//     a successful no-op on Windows, where the exclusive replace already covers it).
//
// Cancellable variants (issue #1859, ADR-147 decision 2): the read/write/flush overloads taking a
// `FileCancellation*` let a worker interrupt an operation in flight. Implementations that can only
// observe cancellation between bounded chunks still honour the contract at chunk boundaries; the
// base implementations check before and after delegating to the non-cancellable overload so an
// in-memory fake keeps working unchanged.
class FileSystem {
public:
    virtual ~FileSystem() = default;

    FileSystem(const FileSystem&) = delete;
    FileSystem& operator=(const FileSystem&) = delete;

    [[nodiscard]] virtual FileReadResult read(std::string_view path, std::size_t max_bytes) = 0;

    // Creates `path` (and its parent directories) and replaces its content with `data`.
    [[nodiscard]] virtual FileResult write(std::string_view path, std::string_view data) = 0;

    // Like `write`, but refuses to follow a symbolic link at `path`: if the final component is a
    // link, the call fails and nothing is written through it (issue #1484). This closes the
    // "replace this project file" TOCTOU where a link planted between a listing and the write
    // redirects the bytes elsewhere. Deliberately non-pure so an in-memory/fake file system stays a
    // legal implementation; the default is a named `Unsupported` refusal.
    [[nodiscard]] virtual FileResult write_no_follow(std::string_view path, std::string_view data) {
        (void)path;
        (void)data;
        return std::unexpected(FileError{FileErrorCode::Unsupported, "write-no-follow", 0});
    }

    // Streaming primitives (issue #1047). They have defaults that report `Unsupported`, so a file
    // system that only does whole-buffer I/O stays a legal implementation; the storage module's
    // streaming entry points surface that as `Unsupported`.
    //
    // `append` adds `data` to the end of `path`, creating the file (and its parent directories)
    // when it is absent.
    [[nodiscard]] virtual FileResult append(std::string_view path, std::string_view data) {
        (void)path;
        (void)data;
        return std::unexpected(FileError{FileErrorCode::Unsupported, "append", 0});
    }

    // `write_at` overwrites bytes that already exist: `offset + data.size()` must not pass the
    // current end of the file, so it can patch a reserved header but never grow or sparsify a file.
    [[nodiscard]] virtual FileResult write_at(std::string_view path, std::uint64_t offset,
                                              std::string_view data) {
        (void)path;
        (void)offset;
        (void)data;
        return std::unexpected(FileError{FileErrorCode::Unsupported, "write-at", 0});
    }

    // `read_at` returns up to `max_bytes` starting at `offset`. A short result means the end of
    // the file; an offset at or past the end returns an empty string.
    [[nodiscard]] virtual FileReadResult read_at(std::string_view path, std::uint64_t offset,
                                                 std::size_t max_bytes) {
        (void)path;
        (void)offset;
        (void)max_bytes;
        return std::unexpected(FileError{FileErrorCode::Unsupported, "read-at", 0});
    }

    [[nodiscard]] virtual FileResult flush(std::string_view path) = 0;
    [[nodiscard]] virtual FileResult flush_directory(std::string_view path) = 0;

    // Cancellable variants (issue #1859): see the class comment. The default implementations check
    // before and after the non-cancellable call, so fakes that only override those keep working.
    [[nodiscard]] virtual FileReadResult read(std::string_view path, std::size_t max_bytes,
                                              FileCancellation* cancellation) {
        if (cancellation_requested(cancellation)) {
            return std::unexpected(cancelled_error("read"));
        }
        auto result = read(path, max_bytes);
        if (cancellation_requested(cancellation)) {
            return std::unexpected(cancelled_error("read"));
        }
        return result;
    }
    [[nodiscard]] virtual FileResult write(std::string_view path, std::string_view data,
                                           FileCancellation* cancellation) {
        if (cancellation_requested(cancellation)) {
            return std::unexpected(cancelled_error("write"));
        }
        auto result = write(path, data);
        if (cancellation_requested(cancellation)) {
            return std::unexpected(cancelled_error("write"));
        }
        return result;
    }
    [[nodiscard]] virtual FileResult write_no_follow(std::string_view path, std::string_view data,
                                                     FileCancellation* cancellation) {
        if (cancellation_requested(cancellation)) {
            return std::unexpected(cancelled_error("write-no-follow"));
        }
        auto result = write_no_follow(path, data);
        if (cancellation_requested(cancellation)) {
            return std::unexpected(cancelled_error("write-no-follow"));
        }
        return result;
    }
    [[nodiscard]] virtual FileResult append(std::string_view path, std::string_view data,
                                            FileCancellation* cancellation) {
        if (cancellation_requested(cancellation)) {
            return std::unexpected(cancelled_error("append"));
        }
        auto result = append(path, data);
        if (cancellation_requested(cancellation)) {
            return std::unexpected(cancelled_error("append"));
        }
        return result;
    }
    [[nodiscard]] virtual FileResult write_at(std::string_view path, std::uint64_t offset,
                                              std::string_view data,
                                              FileCancellation* cancellation) {
        if (cancellation_requested(cancellation)) {
            return std::unexpected(cancelled_error("write-at"));
        }
        auto result = write_at(path, offset, data);
        if (cancellation_requested(cancellation)) {
            return std::unexpected(cancelled_error("write-at"));
        }
        return result;
    }
    [[nodiscard]] virtual FileReadResult read_at(std::string_view path, std::uint64_t offset,
                                                 std::size_t max_bytes,
                                                 FileCancellation* cancellation) {
        if (cancellation_requested(cancellation)) {
            return std::unexpected(cancelled_error("read-at"));
        }
        auto result = read_at(path, offset, max_bytes);
        if (cancellation_requested(cancellation)) {
            return std::unexpected(cancelled_error("read-at"));
        }
        return result;
    }
    [[nodiscard]] virtual FileResult flush(std::string_view path, FileCancellation* cancellation) {
        if (cancellation_requested(cancellation)) {
            return std::unexpected(cancelled_error("flush"));
        }
        auto result = flush(path);
        if (cancellation_requested(cancellation)) {
            return std::unexpected(cancelled_error("flush"));
        }
        return result;
    }
    [[nodiscard]] virtual FileResult flush_directory(std::string_view path,
                                                     FileCancellation* cancellation) {
        if (cancellation_requested(cancellation)) {
            return std::unexpected(cancelled_error("flush-dir"));
        }
        auto result = flush_directory(path);
        if (cancellation_requested(cancellation)) {
            return std::unexpected(cancelled_error("flush-dir"));
        }
        return result;
    }

    // Atomic replace: `to` ends up with `from`'s content and `from` no longer exists.
    [[nodiscard]] virtual FileResult replace(std::string_view from, std::string_view to) = 0;

    [[nodiscard]] virtual FileResult remove(std::string_view path) = 0;
    [[nodiscard]] virtual FileResult create_directory(std::string_view path) = 0;
    [[nodiscard]] virtual bool exists(std::string_view path) = 0;
    [[nodiscard]] virtual std::expected<std::uint64_t, FileError> size(std::string_view path) = 0;

    // Sorted by name and deterministic, so a test can compare it directly.
    [[nodiscard]] virtual std::expected<std::vector<DirEntry>, FileError>
    list(std::string_view directory) = 0;

protected:
    FileSystem() = default;

    [[nodiscard]] static bool
    cancellation_requested(const FileCancellation* cancellation) noexcept {
        return cancellation != nullptr && cancellation->cancelled();
    }
    [[nodiscard]] static FileError cancelled_error(std::string_view step) noexcept {
        return FileError{FileErrorCode::Cancelled, step, 0};
    }
};

// The in-tree implementation for the platform this library was built for. Callers own the returned
// object. (The storage module's tests use their own fake instead, so they never touch a real disk.)
class NativeFileSystem final : public FileSystem {
public:
    NativeFileSystem() = default;

    [[nodiscard]] FileReadResult read(std::string_view path, std::size_t max_bytes) override;
    [[nodiscard]] FileResult write(std::string_view path, std::string_view data) override;
    [[nodiscard]] FileResult write_no_follow(std::string_view path, std::string_view data) override;
    [[nodiscard]] FileResult append(std::string_view path, std::string_view data) override;
    [[nodiscard]] FileResult write_at(std::string_view path, std::uint64_t offset,
                                      std::string_view data) override;
    [[nodiscard]] FileReadResult read_at(std::string_view path, std::uint64_t offset,
                                         std::size_t max_bytes) override;
    [[nodiscard]] FileResult flush(std::string_view path) override;
    [[nodiscard]] FileResult flush_directory(std::string_view path) override;
    [[nodiscard]] FileReadResult read(std::string_view path, std::size_t max_bytes,
                                      FileCancellation* cancellation) override;
    [[nodiscard]] FileResult write(std::string_view path, std::string_view data,
                                   FileCancellation* cancellation) override;
    [[nodiscard]] FileResult write_no_follow(std::string_view path, std::string_view data,
                                             FileCancellation* cancellation) override;
    [[nodiscard]] FileResult append(std::string_view path, std::string_view data,
                                    FileCancellation* cancellation) override;
    [[nodiscard]] FileResult write_at(std::string_view path, std::uint64_t offset,
                                      std::string_view data,
                                      FileCancellation* cancellation) override;
    [[nodiscard]] FileReadResult read_at(std::string_view path, std::uint64_t offset,
                                         std::size_t max_bytes,
                                         FileCancellation* cancellation) override;
    [[nodiscard]] FileResult flush(std::string_view path, FileCancellation* cancellation) override;
    [[nodiscard]] FileResult flush_directory(std::string_view path,
                                             FileCancellation* cancellation) override;
    [[nodiscard]] FileResult replace(std::string_view from, std::string_view to) override;
    [[nodiscard]] FileResult remove(std::string_view path) override;
    [[nodiscard]] FileResult create_directory(std::string_view path) override;
    [[nodiscard]] bool exists(std::string_view path) override;
    [[nodiscard]] std::expected<std::uint64_t, FileError> size(std::string_view path) override;
    [[nodiscard]] std::expected<std::vector<DirEntry>, FileError>
    list(std::string_view directory) override;
};

std::unique_ptr<FileSystem> create_native_file_system();

} // namespace tessera::hal
