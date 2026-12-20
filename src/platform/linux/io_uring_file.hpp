// SPDX-License-Identifier: MIT
//
// The io_uring arm of the cancellable file I/O HAL (issue #1859, ADR-147 decision 2).
//
// This is an internal platform header: `filesystem_posix.cpp` uses it on Linux and only when the
// build defined `TESSERA_HAS_IO_URING`; no public HAL header sees `linux/io_uring.h`. The wrapper
// owns one ring for one whole read or write, so a short operation pays a single setup, and the
// caller falls back to the portable `pread`/`pwrite` chunk loop whenever a ring cannot be created.
//
// The probe is deliberately lazy. On a kernel without io_uring, or under a seccomp filter that
// returns `ENOSYS`/`EPERM` from the setup syscall, the first attempt fails without mapping anything
// and the result is cached, so every later call is one atomic load and the counted chunk fallback.

#pragma once

#ifdef TESSERA_HAS_IO_URING

#include "tessera/hal/filesystem.hpp"

#include <cstddef>
#include <cstdint>

namespace tessera::hal::detail {

enum class IoUringStatus : std::uint8_t {
    Unavailable, // no usable ring (or an unsupported opcode): use the bounded-chunk fallback
    Completed,   // the whole requested range transferred
    Cancelled,   // the token cancelled the operation, including one already submitted
    Error,       // a syscall/kernel error; `error` is the positive errno (0 means short I/O)
};

struct IoUringTransfer {
    IoUringStatus status = IoUringStatus::Unavailable;
    std::size_t bytes = 0; // transferred before the result; meaningful for every status
    int error = 0;         // positive errno for Error; 0 for a short read/write
};

struct IoUringStats {
    std::uint64_t used = 0;      // read/write operations handled by a ring
    std::uint64_t fallbacks = 0; // operations that fell back to the bounded-chunk loop
    bool available = false;
};

// Cached runtime probe (ring setup + close once). Cheap and side-effect free after the first call,
// and on a system where the syscall is unavailable it maps nothing.
[[nodiscard]] bool io_uring_available() noexcept;
[[nodiscard]] IoUringStats io_uring_stats() noexcept;

// Test seam: -1 restores the automatic probe, 0 forces the bounded-chunk fallback without touching
// the syscall, and 1 forces the ring path. A forced-on path still falls back if setup fails.
void set_io_uring_probe_override_for_testing(int state) noexcept;

// Read/write `bytes` bytes at `offset`. `append` asks for a sequential write at the descriptor's
// current position (the caller opened it `O_APPEND`). A result of `Unavailable` may still carry
// `bytes` transferred so the caller can continue the fallback loop from there.
[[nodiscard]] IoUringTransfer io_uring_read(int descriptor, void* destination, std::size_t bytes,
                                            std::uint64_t offset,
                                            FileCancellation* cancellation) noexcept;
[[nodiscard]] IoUringTransfer io_uring_write(int descriptor, const void* source, std::size_t bytes,
                                             std::uint64_t offset, bool append,
                                             FileCancellation* cancellation) noexcept;

} // namespace tessera::hal::detail

#endif // TESSERA_HAS_IO_URING
