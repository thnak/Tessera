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
//
// Retention observability (docs/design/appfw-vs-gpui.md section 9 item 1): every acquire stamps
// the lease with a pool-unique, monotonically increasing id (1-based; 0 = no lease), and an
// optional retention hook on the pool core reports acquire/return as values (lease id, slot,
// frame bytes - names and sizes only, never payload, heavy-memory-v1 section 8). That turns "live
// bytes did not fall" into "lease N (slot S, B bytes) is still held". The hook is a plain
// fn ptr + context invoked synchronously after the slot bookkeeping moves, outside the pool
// mutex, allocation-free on the steady path: a hook that formats a log line on the frame path
// would allocate, so the hook stages ids/sizes for a UI-thread consumer instead (the
// `HeavyBudgetTracker` refusal-hook rule).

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

    // One acquire/return movement, as the retention hook sees it. `lease_id` is the pool-unique
    // id stamped at acquire (the same id the returning lease carries, so a consumer can pair
    // acquire with return); `slot` is the pool slot index; `bytes` is the frame-byte count the
    // slot held (0 for a return of an already-empty slot, impossible by construction). Names,
    // ids and sizes only - never payload (heavy-memory-v1 section 8).
    enum class RetentionKind : std::uint8_t {
        Acquired,
        Returned,
    };
    struct RetentionEvent {
        RetentionKind kind = RetentionKind::Acquired;
        std::uint64_t lease_id = 0;
        std::size_t slot = 0;
        std::uint64_t bytes = 0;

        [[nodiscard]] friend bool operator==(const RetentionEvent&,
                                             const RetentionEvent&) = default;
    };

    [[nodiscard]] static constexpr std::string_view
    retention_kind_name(RetentionKind kind) noexcept {
        switch (kind) {
        case RetentionKind::Acquired:
            return "acquired";
        case RetentionKind::Returned:
            return "returned";
        }
        return "unknown";
    }

    std::vector<std::uint8_t> storage; // capacity * max_frame_bytes, allocated once
    std::vector<bool> in_use;          // per-slot flag; guarded by mutex
    std::vector<std::size_t> frame_bytes;
    // Per-slot lease id (guarded by mutex, like `in_use`): the id `acquire` stamped on the slot,
    // read back by `release` so the return event names the lease that is actually returning.
    std::vector<std::uint64_t> lease_ids;
    std::size_t capacity = 0;
    std::size_t max_frame_bytes = 0;
    mutable std::mutex mutex;
    std::atomic<std::size_t> outstanding_count{0};
    // Next lease id to stamp (1-based; 0 is reserved for "no lease"). Relaxed: uniqueness is the
    // only requirement, and the mutex serialises the stamps that matter anyway.
    std::atomic<std::uint64_t> next_lease_id{1};
    // The optional retention hook (see `set_retention_hook`): two atomics so a producer thread
    // and the composition root never race on a plain pair; the hook is stored second and released
    // last, so a reader that sees a hook also sees its context (the tracker rule).
    mutable std::atomic<void*> retention_hook_context{nullptr};
    using RetentionHook = void (*)(void* context, const RetentionEvent& event) noexcept;
    mutable std::atomic<RetentionHook> retention_hook{nullptr};

    void set_retention_hook(RetentionHook hook, void* context) noexcept {
        retention_hook_context.store(context, std::memory_order_release);
        retention_hook.store(hook, std::memory_order_release);
    }
    [[nodiscard]] RetentionHook retention_hook_load() const noexcept {
        return retention_hook.load(std::memory_order_acquire);
    }
    // Invokes the retention hook for one movement. Always called outside `mutex` (the hook may
    // read pool counters; holding the lock across it would invite a self-deadlock and would put a
    // consumer's work on the producer's lock hold).
    void notify_retention(const RetentionEvent& event) noexcept {
        if (const RetentionHook hook = retention_hook_load()) {
            hook(retention_hook_context.load(std::memory_order_acquire), event);
        }
    }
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

    // The pool-unique lease id stamped at acquire (0 when the lease holds nothing). Moves with
    // the lease, so an acquire/return pair shares one id even through ring moves.
    FrameLease(std::shared_ptr<detail::FramePoolCore> core, std::size_t slot,
               std::uint64_t lease_id) noexcept
        : core_(std::move(core)),
          slot_(slot),
          lease_id_(lease_id) {}

    FrameLease(const FrameLease&) = delete;
    FrameLease& operator=(const FrameLease&) = delete;

    FrameLease(FrameLease&& other) noexcept
        : core_(std::move(other.core_)),
          slot_(other.slot_),
          lease_id_(other.lease_id_),
          meta_(other.meta_) {
        other.slot_ = FrameLeaseView::kEmptySlot;
        other.lease_id_ = 0;
    }

    FrameLease& operator=(FrameLease&& other) noexcept {
        if (this != &other) {
            release();
            core_ = std::move(other.core_);
            slot_ = other.slot_;
            lease_id_ = other.lease_id_;
            meta_ = other.meta_;
            other.slot_ = FrameLeaseView::kEmptySlot;
            other.lease_id_ = 0;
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
    [[nodiscard]] std::uint64_t lease_id() const noexcept {
        return lease_id_;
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
    std::uint64_t lease_id_ = 0;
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

    // The optional retention hook (see the header): invoked synchronously on the acquiring/
    // returning thread after the slot bookkeeping moves (outside the pool mutex), only for a
    // successful acquire and an actual return. A plain fn ptr + context, never `std::function`
    // on this path: the hook must stage ids/sizes for a UI-thread consumer, never block or format
    // a log line on a producer thread. Borrowed: the context must outlive the pool, or the hook
    // must be cleared (null fn) before the owner dies. The hook lives on the shared core, so it
    // survives as long as any lease does.
    using RetentionHook = detail::FramePoolCore::RetentionHook;
    using RetentionEvent = detail::FramePoolCore::RetentionEvent;
    using RetentionKind = detail::FramePoolCore::RetentionKind;
    void set_retention_hook(RetentionHook hook, void* context) noexcept {
        core_->set_retention_hook(hook, context);
    }
    [[nodiscard]] RetentionHook retention_hook() const noexcept {
        return core_->retention_hook_load();
    }
    // The id the next acquire will stamp (diagnostics/tests). 0 only if the counter wrapped,
    // which the 1-based monotonic stamp makes unreachable in any realistic run.
    [[nodiscard]] std::uint64_t next_lease_id() const noexcept {
        return core_->next_lease_id.load(std::memory_order_acquire);
    }

private:
    std::shared_ptr<detail::FramePoolCore> core_;
};

} // namespace tessera::appfw
