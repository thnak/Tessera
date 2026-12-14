// SPDX-License-Identifier: MIT

#include "tessera/appfw/capture_pool.hpp"

#include <algorithm>
#include <utility>

namespace tessera::appfw {

namespace detail {

FramePoolCore::FramePoolCore(std::size_t capacity_in, std::size_t max_frame_bytes_in)
    : capacity(capacity_in),
      max_frame_bytes(max_frame_bytes_in) {
    storage.assign(capacity * max_frame_bytes, std::uint8_t{0});
    in_use.assign(capacity, false);
    frame_bytes.assign(capacity, 0);
    lease_ids.assign(capacity, 0);
}

std::expected<std::size_t, CaptureError> FramePoolCore::acquire() {
    std::size_t acquired_index = 0;
    std::uint64_t acquired_id = 0;
    {
        std::lock_guard lock(mutex);
        bool found = false;
        for (std::size_t index = 0; index < capacity; ++index) {
            if (!in_use[index]) {
                in_use[index] = true;
                // Stamp the lease id while the slot is chosen: the id belongs to this slot
                // occupancy, and `release` reads it back under the same lock, so acquire and
                // return events pair on one id even if the lease moves threads several times.
                const std::uint64_t stamped = next_lease_id.fetch_add(1, std::memory_order_relaxed);
                lease_ids[index] = stamped;
                acquired_index = index;
                acquired_id = stamped;
                found = true;
                break;
            }
        }
        if (!found) {
            return std::unexpected(
                CaptureError{CaptureErrorKind::QueueFull, "frame pool exhausted"});
        }
        outstanding_count.fetch_add(1, std::memory_order_release);
    }
    // Notification outside the lock (see the header). `frame_bytes` is set by `FramePool::acquire`
    // after this seam returns, so this event names the lease by id + slot with 0 bytes; the
    // `Returned` event carries the frame bytes the slot actually held, and the byte figure paired
    // against the tracker is the popped lease's `pixels().size()` at the charge points.
    notify_retention(RetentionEvent{RetentionKind::Acquired, acquired_id, acquired_index, 0});
    return acquired_index;
}

void FramePoolCore::release(std::size_t index) noexcept {
    if (index >= capacity) {
        return;
    }
    std::uint64_t released_id = 0;
    std::uint64_t released_bytes = 0;
    {
        std::lock_guard lock(mutex);
        if (!in_use[index]) {
            return;
        }
        released_id = lease_ids[index];
        released_bytes = static_cast<std::uint64_t>(frame_bytes[index]);
        in_use[index] = false;
        frame_bytes[index] = 0;
        lease_ids[index] = 0;
    }
    outstanding_count.fetch_sub(1, std::memory_order_release);
    notify_retention(RetentionEvent{RetentionKind::Returned, released_id, index, released_bytes});
}

} // namespace detail

std::span<std::uint8_t> FrameLease::pixels() noexcept {
    if (!valid()) {
        return {};
    }
    const std::size_t bytes = core_->frame_bytes[slot_];
    const std::size_t offset = slot_ * core_->max_frame_bytes;
    return std::span<std::uint8_t>(core_->storage.data() + offset, bytes);
}

std::span<const std::uint8_t> FrameLease::pixels() const noexcept {
    if (!valid()) {
        return {};
    }
    const std::size_t bytes = core_->frame_bytes[slot_];
    const std::size_t offset = slot_ * core_->max_frame_bytes;
    return std::span<const std::uint8_t>(core_->storage.data() + offset, bytes);
}

FrameLeaseView FrameLease::view() noexcept {
    FrameLeaseView view_value;
    view_value.meta = meta_;
    view_value.pixels = pixels();
    return view_value;
}

FrameLeaseView FrameLease::view() const noexcept {
    FrameLeaseView view_value;
    view_value.meta = meta_;
    view_value.pixels =
        std::span<std::uint8_t>(const_cast<std::uint8_t*>(pixels().data()), pixels().size());
    return view_value;
}

void FrameLease::release() noexcept {
    if (valid()) {
        core_->release(slot_);
    }
    core_.reset();
    slot_ = FrameLeaseView::kEmptySlot;
    lease_id_ = 0;
}

FramePool::FramePool(std::size_t capacity, std::size_t max_frame_bytes)
    : core_(std::make_shared<detail::FramePoolCore>(std::max<std::size_t>(capacity, 1),
                                                    std::max<std::size_t>(max_frame_bytes, 1))) {}

std::expected<FrameLease, CaptureError> FramePool::acquire(std::size_t bytes,
                                                           const FrameMeta& meta) {
    const std::size_t wanted = std::min(bytes, core_->max_frame_bytes);
    const auto acquired = core_->acquire();
    if (!acquired.has_value()) {
        return std::unexpected(acquired.error());
    }
    const std::size_t index = *acquired;
    std::uint64_t stamped_id = 0;
    {
        std::lock_guard lock(core_->mutex);
        core_->frame_bytes[index] = wanted;
        // Read back under the lock: the stamp `core_->acquire()` wrote for this occupancy. The
        // returned event reads the same slot field, so acquire and return pair on one id.
        stamped_id = core_->lease_ids[index];
    }
    FrameLease lease(core_, index, stamped_id);
    lease.set_meta(meta);
    return lease;
}

} // namespace tessera::appfw
