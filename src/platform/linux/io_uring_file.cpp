// SPDX-License-Identifier: MIT
//
// The raw-syscall io_uring wrapper (issue #1859, ADR-147 decision 2). Deliberately no liburing
// dependency: the project links third-party libraries statically and this kernel UAPI is stable, so
// the few ring operations needed here are implemented against `linux/io_uring.h` directly.
//
// One ring is opened per read or write. Each bounded chunk is one `IORING_OP_READ`/`WRITE`. The
// cancellation callback runs on the cancelling thread but only enqueues an
// `IORING_OP_ASYNC_CANCEL` for the submitted SQE's `user_data`; SQ access is serialised by the ring
// mutex, while the worker waits in `io_uring_enter(GETEVENTS)`. The kernel wakes that wait and
// posts `-ECANCELED` for the in-flight request, so cancellation interrupts the call rather than
// waiting for the next chunk boundary. No callback may run after `clear_cancel_callback()` returns,
// which is the contract the HAL documents.

#include "io_uring_file.hpp"

#ifdef TESSERA_HAS_IO_URING

#include "filesystem_internal.hpp"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstring>
#include <linux/io_uring.h>
#include <mutex>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace tessera::hal::detail {
namespace {

constexpr unsigned kRingEntries = 8;
constexpr std::uint64_t kCancelUserData = 0;
constexpr std::uint64_t kFirstTransferUserData = 1;
constexpr std::uint64_t kSequentialOffset = static_cast<std::uint64_t>(-1);

std::atomic<int> g_probe_override{-1};
std::atomic<int> g_probe_state{0}; // 0 unknown, 1 available, 2 unavailable
std::atomic<std::uint64_t> g_used{0};
std::atomic<std::uint64_t> g_fallbacks{0};

[[nodiscard]] int ring_setup(unsigned entries, io_uring_params& params) noexcept {
    return static_cast<int>(::syscall(__NR_io_uring_setup, entries, &params));
}

[[nodiscard]] int ring_enter(int descriptor, unsigned to_submit, unsigned min_complete,
                             unsigned flags) noexcept {
    return static_cast<int>(
        ::syscall(__NR_io_uring_enter, descriptor, to_submit, min_complete, flags, nullptr, 0));
}

[[nodiscard]] bool setup_is_permanent_failure(int error) noexcept {
    return error == ENOSYS || error == EPERM || error == EACCES;
}

// `io_uring_params` and the mapped ring pointers live only in this translation unit; the public
// wrapper API above stays a trivially copyable result.
class Ring {
public:
    Ring() = default;
    ~Ring() {
        close();
    }
    Ring(const Ring&) = delete;
    auto operator=(const Ring&) -> Ring& = delete;

    [[nodiscard]] bool open() noexcept {
        io_uring_params params{};
        const int descriptor = ring_setup(kRingEntries, params);
        if (descriptor < 0) {
            last_error_ = errno;
            return false;
        }
        descriptor_ = descriptor;
        params_ = params;

        sq_size_ = params_.sq_off.array + (params_.sq_entries * sizeof(std::uint32_t));
        cq_size_ = params_.cq_off.cqes + (params_.cq_entries * sizeof(struct io_uring_cqe));
        if ((params_.features & IORING_FEAT_SINGLE_MMAP) != 0) {
            const std::size_t size = std::max(sq_size_, cq_size_);
            sq_size_ = size;
            cq_size_ = size;
            sq_ring_ = ::mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_POPULATE,
                              descriptor_, IORING_OFF_SQ_RING);
            if (sq_ring_ == MAP_FAILED) {
                sq_ring_ = nullptr;
                last_error_ = errno;
                close();
                return false;
            }
            cq_ring_ = sq_ring_;
        } else {
            sq_ring_ = ::mmap(nullptr, sq_size_, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_POPULATE,
                              descriptor_, IORING_OFF_SQ_RING);
            if (sq_ring_ == MAP_FAILED) {
                sq_ring_ = nullptr;
                last_error_ = errno;
                close();
                return false;
            }
            cq_ring_ = ::mmap(nullptr, cq_size_, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_POPULATE,
                              descriptor_, IORING_OFF_CQ_RING);
            if (cq_ring_ == MAP_FAILED) {
                cq_ring_ = nullptr;
                last_error_ = errno;
                close();
                return false;
            }
        }

        sqes_ = static_cast<struct io_uring_sqe*>(::mmap(
            nullptr, params_.sq_entries * sizeof(struct io_uring_sqe), PROT_READ | PROT_WRITE,
            MAP_SHARED | MAP_POPULATE, descriptor_, IORING_OFF_SQES));
        if (sqes_ == MAP_FAILED) {
            sqes_ = nullptr;
            last_error_ = errno;
            close();
            return false;
        }

        auto* sq = static_cast<std::byte*>(sq_ring_);
        auto* cq = static_cast<std::byte*>(cq_ring_);
        sq_head_ = reinterpret_cast<std::uint32_t*>(sq + params_.sq_off.head);
        sq_tail_ = reinterpret_cast<std::uint32_t*>(sq + params_.sq_off.tail);
        sq_mask_ = reinterpret_cast<std::uint32_t*>(sq + params_.sq_off.ring_mask);
        sq_entries_ = reinterpret_cast<std::uint32_t*>(sq + params_.sq_off.ring_entries);
        sq_array_ = reinterpret_cast<std::uint32_t*>(sq + params_.sq_off.array);
        cq_head_ = reinterpret_cast<std::uint32_t*>(cq + params_.cq_off.head);
        cq_tail_ = reinterpret_cast<std::uint32_t*>(cq + params_.cq_off.tail);
        cq_mask_ = reinterpret_cast<std::uint32_t*>(cq + params_.cq_off.ring_mask);
        cqes_ = reinterpret_cast<struct io_uring_cqe*>(cq + params_.cq_off.cqes);
        return true;
    }

    void close() noexcept {
        if (sqes_ != nullptr) {
            ::munmap(sqes_, params_.sq_entries * sizeof(struct io_uring_sqe));
            sqes_ = nullptr;
        }
        if (cq_ring_ != nullptr && cq_ring_ != sq_ring_) {
            ::munmap(cq_ring_, cq_size_);
        }
        cq_ring_ = nullptr;
        if (sq_ring_ != nullptr) {
            ::munmap(sq_ring_, sq_size_);
            sq_ring_ = nullptr;
        }
        if (descriptor_ >= 0) {
            ::close(descriptor_);
            descriptor_ = -1;
        }
    }

    [[nodiscard]] int last_error() const noexcept {
        return last_error_;
    }

    [[nodiscard]] int submit_transfer(std::uint8_t opcode, int descriptor, const void* buffer,
                                      unsigned length, std::uint64_t offset,
                                      std::uint64_t user_data) noexcept {
        return enqueue(opcode, descriptor, reinterpret_cast<std::uintptr_t>(buffer), length, offset,
                       user_data);
    }

    // Called from the cancelling thread. The target SQE has already been submitted; the cancel
    // request wakes the worker's `io_uring_enter(GETEVENTS)` and the kernel posts `-ECANCELED` for
    // it. A best-effort operation: `-ENOENT` means the target already completed, which the worker
    // observes through the token regardless.
    void request_cancel(std::uint64_t user_data) noexcept {
        const std::uintptr_t cancel_key = user_data;
        (void)enqueue(IORING_OP_ASYNC_CANCEL, -1, cancel_key, 0, 0, kCancelUserData);
    }

    [[nodiscard]] int wait(std::uint64_t user_data) noexcept {
        for (;;) {
            std::uint32_t head = __atomic_load_n(cq_head_, __ATOMIC_ACQUIRE);
            const std::uint32_t tail = __atomic_load_n(cq_tail_, __ATOMIC_ACQUIRE);
            bool found = false;
            int result = 0;
            while (head != tail) {
                const struct io_uring_cqe& cqe = cqes_[head & *cq_mask_];
                if (cqe.user_data == user_data) {
                    result = cqe.res;
                    found = true;
                }
                ++head;
            }
            __atomic_store_n(cq_head_, head, __ATOMIC_RELEASE);
            if (found) {
                return result;
            }
            const int entered = ring_enter(descriptor_, 0, 1, IORING_ENTER_GETEVENTS);
            if (entered < 0 && errno != EINTR) {
                return -errno;
            }
        }
    }

    [[nodiscard]] std::uint64_t next_user_data() noexcept {
        return next_user_data_++;
    }

private:
    [[nodiscard]] int enqueue(std::uint8_t opcode, int descriptor, std::uintptr_t address,
                              unsigned length, std::uint64_t offset,
                              std::uint64_t user_data) noexcept {
        const std::scoped_lock lock(submit_mutex_);
        const std::uint32_t tail = __atomic_load_n(sq_tail_, __ATOMIC_ACQUIRE);
        const std::uint32_t head = __atomic_load_n(sq_head_, __ATOMIC_ACQUIRE);
        if (tail - head >= *sq_entries_) {
            return -EBUSY;
        }
        const std::uint32_t index = tail & *sq_mask_;
        struct io_uring_sqe& sqe = sqes_[index];
        std::memset(&sqe, 0, sizeof(sqe));
        sqe.opcode = opcode;
        sqe.fd = descriptor;
        sqe.addr = address;
        sqe.len = length;
        sqe.off = offset;
        sqe.user_data = user_data;
        sq_array_[index] = index;
        __atomic_store_n(sq_tail_, tail + 1, __ATOMIC_RELEASE);
        for (;;) {
            const int entered = ring_enter(descriptor_, 1, 0, 0);
            if (entered >= 0) {
                return 0;
            }
            if (errno != EINTR) {
                return -errno;
            }
        }
    }

    io_uring_params params_{};
    int descriptor_ = -1;
    int last_error_ = 0;
    void* sq_ring_ = nullptr;
    void* cq_ring_ = nullptr;
    struct io_uring_sqe* sqes_ = nullptr;
    std::size_t sq_size_ = 0;
    std::size_t cq_size_ = 0;
    std::uint32_t* sq_head_ = nullptr;
    std::uint32_t* sq_tail_ = nullptr;
    std::uint32_t* sq_mask_ = nullptr;
    std::uint32_t* sq_entries_ = nullptr;
    std::uint32_t* sq_array_ = nullptr;
    std::uint32_t* cq_head_ = nullptr;
    std::uint32_t* cq_tail_ = nullptr;
    std::uint32_t* cq_mask_ = nullptr;
    struct io_uring_cqe* cqes_ = nullptr;
    std::uint64_t next_user_data_ = kFirstTransferUserData;
    std::mutex submit_mutex_;
};

struct CancelContext {
    Ring* ring = nullptr;
    std::uint64_t user_data = 0;
};

void cancel_callback(void* context) noexcept {
    auto* cancel = static_cast<CancelContext*>(context);
    cancel->ring->request_cancel(cancel->user_data);
}

// One bounded chunk through the ring, with in-flight cancellation. A callback that cannot be armed
// (the cancellation object does not support it) still honours the token between chunks.
//
// The token is observed exactly where the chunk fallback observes it: before the first chunk (the
// arming refusal check) and after each chunk. A successful arm covers the window between submission
// and completion, so cancellation interrupts a blocked SQE instead of waiting for it.
[[nodiscard]] IoUringTransfer transfer(Ring& ring, bool write, int descriptor, const void* buffer,
                                       std::size_t bytes, std::uint64_t offset, bool append,
                                       FileCancellation* cancellation) noexcept {
    IoUringTransfer result;
    std::size_t done = 0;
    while (done < bytes) {
        const std::size_t chunk = std::min(kIoChunkBytes, bytes - done);
        const std::uint64_t user_data = ring.next_user_data();
        CancelContext cancel{.ring = &ring, .user_data = user_data};
        bool armed = false;
        if (cancellation != nullptr) {
            armed = cancellation->set_cancel_callback(&cancel, &cancel_callback);
            if (!armed && cancellation->cancelled()) {
                // Refused because the token already fired: no SQE is outstanding, so this is the
                // same chunk-boundary observation as the fallback.
                result.status = IoUringStatus::Cancelled;
                return result;
            }
        }
        // `append` (and a non-seekable descriptor) writes at the current position; `off == -1`
        // asks io_uring for exactly that.
        const std::uint64_t op_offset = append ? kSequentialOffset : offset + done;
        const int submitted =
            ring.submit_transfer(write ? IORING_OP_WRITE : IORING_OP_READ, descriptor,
                                 static_cast<const char*>(buffer) + done,
                                 static_cast<unsigned>(chunk), op_offset, user_data);
        if (submitted < 0) {
            if (armed) {
                cancellation->clear_cancel_callback();
            }
            if (submitted == -ENOSYS || submitted == -EINVAL || submitted == -EOPNOTSUPP) {
                result.status = IoUringStatus::Unavailable;
                result.bytes = done;
                return result;
            }
            result.status = IoUringStatus::Error;
            result.error = -submitted;
            return result;
        }
        if (armed && cancellation->cancelled()) {
            // The token fired in the arm/submission window; the callback may have run before the
            // SQE existed, so cancel the submitted request explicitly.
            ring.request_cancel(user_data);
        }
        const int completed = ring.wait(user_data);
        if (armed) {
            cancellation->clear_cancel_callback();
        }
        if ((cancellation != nullptr && cancellation->cancelled()) || completed == -ECANCELED) {
            result.status = IoUringStatus::Cancelled;
            return result;
        }
        if (completed < 0) {
            result.status = IoUringStatus::Error;
            result.error = -completed;
            return result;
        }
        if (completed == 0) {
            result.status = IoUringStatus::Error;
            result.error = 0;
            return result;
        }
        done += static_cast<std::size_t>(completed);
        result.bytes = done;
    }
    result.status = IoUringStatus::Completed;
    return result;
}

[[nodiscard]] bool probe_ring() noexcept {
    io_uring_params params{};
    const int descriptor = ring_setup(2, params);
    if (descriptor < 0) {
        return false;
    }
    ::close(descriptor);
    return true;
}

void note_fallback() noexcept {
    g_fallbacks.fetch_add(1, std::memory_order_relaxed);
}

} // namespace

bool io_uring_available() noexcept {
    const int override = g_probe_override.load(std::memory_order_relaxed);
    if (override >= 0) {
        return override != 0;
    }
    const int cached = g_probe_state.load(std::memory_order_acquire);
    if (cached != 0) {
        return cached == 1;
    }
    const bool available = probe_ring();
    g_probe_state.store(available ? 1 : 2, std::memory_order_release);
    return available;
}

IoUringStats io_uring_stats() noexcept {
    return IoUringStats{.used = g_used.load(std::memory_order_relaxed),
                        .fallbacks = g_fallbacks.load(std::memory_order_relaxed),
                        .available = io_uring_available()};
}

void set_io_uring_probe_override_for_testing(int state) noexcept {
    g_probe_override.store(state, std::memory_order_release);
}

IoUringTransfer io_uring_read(int descriptor, void* destination, std::size_t bytes,
                              std::uint64_t offset, FileCancellation* cancellation) noexcept {
    if (bytes == 0) {
        return IoUringTransfer{.status = IoUringStatus::Completed, .bytes = 0, .error = 0};
    }
    if (!io_uring_available()) {
        note_fallback();
        return IoUringTransfer{};
    }
    Ring ring;
    if (!ring.open()) {
        if (setup_is_permanent_failure(ring.last_error())) {
            g_probe_state.store(2, std::memory_order_release);
        }
        note_fallback();
        return IoUringTransfer{};
    }
    g_used.fetch_add(1, std::memory_order_relaxed);
    auto result =
        transfer(ring, false, descriptor, destination, bytes, offset, false, cancellation);
    if (result.status == IoUringStatus::Unavailable) {
        note_fallback();
    }
    return result;
}

IoUringTransfer io_uring_write(int descriptor, const void* source, std::size_t bytes,
                               std::uint64_t offset, bool append,
                               FileCancellation* cancellation) noexcept {
    if (bytes == 0) {
        return IoUringTransfer{.status = IoUringStatus::Completed, .bytes = 0, .error = 0};
    }
    if (!io_uring_available()) {
        note_fallback();
        return IoUringTransfer{};
    }
    Ring ring;
    if (!ring.open()) {
        if (setup_is_permanent_failure(ring.last_error())) {
            g_probe_state.store(2, std::memory_order_release);
        }
        note_fallback();
        return IoUringTransfer{};
    }
    g_used.fetch_add(1, std::memory_order_relaxed);
    auto result = transfer(ring, true, descriptor, source, bytes, offset, append, cancellation);
    if (result.status == IoUringStatus::Unavailable) {
        note_fallback();
    }
    return result;
}

} // namespace tessera::hal::detail

#endif // TESSERA_HAS_IO_URING
