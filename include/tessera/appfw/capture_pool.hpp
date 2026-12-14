// SPDX-License-Identifier: MIT
//
// `FramePool` / `FrameLease`: the simplified CPU-frame version of the lease discipline in
// docs/design/compute-dataflow.md section 4.5. A frame is a lease on a bounded pool slot, not a
// copy: destroying the lease returns the slot. The pool owns fixed storage sized at construction
// (capacity slots x max_frame_bytes), so the steady state allocates nothing - acquire/release is
// index bookkeeping under a mutex, because the capture thread, the compute thread and the UI
// thread all touch the pool.
//
// Lifetime rule (design 4.5): the pool core is shared (`shared_ptr`) so the pool outlives every
// lease. A lease that survives its pool's owner still writes into live storage and returns its
// slot safely. That is what makes a late completion after stop/close harmless instead of a
// use-after-free - the same trade-off TaskScope documents for a child that ignores its token.
//
// `outstanding()` is the leak assertion the contract tests use: after device loss, stop or close
// it must reach zero once the pipeline has drained.

#pragma once

#include "tessera/appfw/capture_types.hpp"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <mutex>
#include <span>
#include <vector>

namespace tessera::appfw {

class FrameLease;

namespace detail {

struct FramePoolCore {
    FramePoolCore(std::size_t capacity_in, std::size_t max_frame_bytes_in);

    [[nodiscard]] std::expected<std::size_t, CaptureError> acquire();
    void release(std::size_t index) noexcept;

    std::vector<std::uint8_t> storage; // capacity * max_frame_bytes, allocated once
    std::vector<bool> in_use;          // per-slot flag; guarded by mutex
    std::vector<std::size_t> frame_bytes;
    std::size_t capacity = 0;
    std::size_t max_frame_bytes = 0;
    mutable std::mutex mutex;
    std::atomic<std::size_t> outstanding_count{0};
};

} // namespace detail

// A non-owning view of one pool slot: what a stage reads/writes (design 4.5, `process(in, out)`).
// Empty (`slot() == kEmptySlot`) when the lease holds nothing.
struct FrameLeaseView {
    static constexpr std::size_t kEmptySlot = static_cast<std::size_t>(-1);

    std::span<std::uint8_t> pixels;
    FrameMeta meta;

    [[nodiscard]] bool empty() const noexcept {
        return pixels.empty();
    }
};

// Move-only RAII lease. Destruction (or `release()`) returns the slot to the pool exactly once.
class FrameLease {
public:
    FrameLease() noexcept = default;
    FrameLease(std::shared_ptr<detail::FramePoolCore> core, std::size_t slot) noexcept
        : core_(std::move(core)),
          slot_(slot) {}

    FrameLease(const FrameLease&) = delete;
    FrameLease& operator=(const FrameLease&) = delete;

    FrameLease(FrameLease&& other) noexcept
        : core_(std::move(other.core_)),
          slot_(other.slot_),
          meta_(other.meta_) {
        other.slot_ = FrameLeaseView::kEmptySlot;
    }

    FrameLease& operator=(FrameLease&& other) noexcept {
        if (this != &other) {
            release();
            core_ = std::move(other.core_);
            slot_ = other.slot_;
            meta_ = other.meta_;
            other.slot_ = FrameLeaseView::kEmptySlot;
        }
        return *this;
    }

    ~FrameLease() {
        release();
    }

    [[nodiscard]] bool valid() const noexcept {
        return core_ != nullptr && slot_ != FrameLeaseView::kEmptySlot;
    }
    [[nodiscard]] explicit operator bool() const noexcept {
        return valid();
    }
    [[nodiscard]] std::size_t slot() const noexcept {
        return slot_;
    }
    [[nodiscard]] const FrameMeta& meta() const noexcept {
        return meta_;
    }
    void set_meta(const FrameMeta& meta) noexcept {
        meta_ = meta;
    }

    // The slot's writable pixels. `bytes` is clamped to the pool's slot size by `FramePool`.
    [[nodiscard]] std::span<std::uint8_t> pixels() noexcept;
    [[nodiscard]] std::span<const std::uint8_t> pixels() const noexcept;

    // Hands a view of this slot to a stage without surrendering ownership.
    [[nodiscard]] FrameLeaseView view() noexcept;
    [[nodiscard]] FrameLeaseView view() const noexcept;

    // Returns the slot now; idempotent.
    void release() noexcept;

private:
    std::shared_ptr<detail::FramePoolCore> core_;
    std::size_t slot_ = FrameLeaseView::kEmptySlot;
    FrameMeta meta_;
};

// The bounded pool. `capacity` slots of `max_frame_bytes` each, allocated at construction and
// never again. Acquire fails with `queue_full` (the pool is exhausted) rather than blocking the
// producer - the design's DropNewest/DropOldest decision lives in the ring, not here.
class FramePool {
public:
    FramePool(std::size_t capacity, std::size_t max_frame_bytes);

    FramePool(const FramePool&) = delete;
    FramePool& operator=(const FramePool&) = delete;

    [[nodiscard]] std::expected<FrameLease, CaptureError> acquire(std::size_t bytes,
                                                                  const FrameMeta& meta);

    [[nodiscard]] std::size_t outstanding() const noexcept {
        return core_->outstanding_count.load(std::memory_order_acquire);
    }
    [[nodiscard]] std::size_t capacity() const noexcept {
        return core_->capacity;
    }
    [[nodiscard]] std::size_t max_frame_bytes() const noexcept {
        return core_->max_frame_bytes;
    }
    [[nodiscard]] bool empty() const noexcept {
        return outstanding() == 0;
    }

private:
    std::shared_ptr<detail::FramePoolCore> core_;
};

} // namespace tessera::appfw
