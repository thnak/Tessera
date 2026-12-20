// SPDX-License-Identifier: MIT
//
// The platform half of the file-system HAL (ADR-020; ADR-050 AF7, issue #179).
//
// `filesystem.cpp` implements everything that is portable; these three functions are the part that
// is not, and each platform TU (`src/platform/windows/filesystem_win32.cpp`,
// `src/platform/linux/filesystem_posix.cpp`) implements them:
//
//   * `platform_replace` - the atomic rename. Windows `MoveFileEx(MOVEFILE_REPLACE_EXISTING)` (and
//     `MOVEFILE_WRITE_THROUGH` for the durable case); POSIX `rename(2)`;
//   * `platform_flush` - `FlushFileBuffers` / `fsync` on the file itself;
//   * `platform_flush_directory` - `fsync` on the directory on POSIX; a successful no-op on
//   Windows,
//     where the exclusive/write-through replace already made the directory entry durable.

#pragma once

#include "tessera/hal/filesystem.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace tessera::hal::detail {

// The bounded transfer size shared by the POSIX chunk loop, the io_uring arm and the Windows
// overlapped arm, so a cancellation check lands at the same granularity on every platform.
inline constexpr std::size_t kIoChunkBytes = 1U << 20;

enum class WriteMode : std::uint8_t {
    Truncate, // create or truncate `path`, then write from offset 0
    NoFollow, // like Truncate, but refuse a symbolic link at the final component
    Append,   // create when absent, then write at the current end
    Patch,    // write existing bytes at `offset` (the portable caller checks bounds)
};

// Read exactly `max_bytes` starting at `offset` (the caller has already checked `path`'s size), or
// stop with `FileErrorCode::Cancelled` when `cancellation` fires. A short read is an `Io` error.
[[nodiscard]] FileReadResult platform_read_file(std::string_view path, std::uint64_t offset,
                                                std::size_t max_bytes, std::string_view step,
                                                FileCancellation* cancellation);

// Write `data` in `mode`, observing cancellation before the open and between bounded chunks. On
// Windows the I/O is overlapped and `CancelIoEx` interrupts a pending chunk; on POSIX the bounded
// chunk loop is the fallback where io_uring is unavailable (issue #1859, ADR-147 decision 2).
[[nodiscard]] FileResult platform_write_file(std::string_view path, std::string_view data,
                                             WriteMode mode, std::uint64_t offset,
                                             std::string_view step, FileCancellation* cancellation);

// Replace `to` with `from` atomically. Must be a *same-file-system* rename: the caller guarantees
// it by placing `from` in `to`'s directory.
[[nodiscard]] FileResult platform_replace(std::string_view from, std::string_view to);

// Flush the file's data and metadata to stable storage.
[[nodiscard]] FileResult platform_flush(std::string_view path);

// Make the directory's entries durable. Succeeds on platforms where the replace already did.
[[nodiscard]] FileResult platform_flush_directory(std::string_view path);

} // namespace tessera::hal::detail
