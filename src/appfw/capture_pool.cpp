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
}

std::expected<std::size_t, CaptureError> FramePoolCore::acquire() {
    std::lock_guard lock(mutex);
    for (std::size_t index = 0; index < capacity; ++index) {
        if (!in_use[index]) {
            in_use[index] = true;
            outstanding_count.fetch_add(1, std::memory_order_release);
            return index;
        }
    }
    return std::unexpected(CaptureError{CaptureErrorKind::QueueFull, "frame pool exhausted"});
}

void FramePoolCore::release(std::size_t index) noexcept {
    if (index >= capacity) {
        return;
    }
    {
        std::lock_guard lock(mutex);
        if (!in_use[index]) {
            return;
        }
        in_use[index] = false;
        frame_bytes[index] = 0;
    }
    outstanding_count.fetch_sub(1, std::memory_order_release);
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
    {
        std::lock_guard lock(core_->mutex);
        core_->frame_bytes[index] = wanted;
    }
    FrameLease lease(core_, index);
    lease.set_meta(meta);
    return lease;
}

} // namespace tessera::appfw
