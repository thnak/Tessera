// SPDX-License-Identifier: MIT

#include "tessera/frames/frame_source.hpp"

#include <algorithm>

namespace tessera::frames {

void FrameMailbox::offer(ImageHandle frame) noexcept {
    if (!frame) {
        return;
    }
    offered_.fetch_add(1, std::memory_order_relaxed);
    detail::ImageSlot* const next = frame.detach();
    if (policy_ == DropPolicy::KeepOldest) {
        detail::ImageSlot* expected = nullptr;
        if (!pending_.compare_exchange_strong(expected, next, std::memory_order_acq_rel)) {
            dropped_.fetch_add(1, std::memory_order_relaxed);
            detail::drop_ref(next);
            return;
        }
    } else if (detail::ImageSlot* const old = pending_.exchange(next, std::memory_order_acq_rel)) {
        dropped_.fetch_add(1, std::memory_order_relaxed);
        detail::drop_ref(old);
        return; // the reader was already woken for the replaced frame
    }
    if (wake_ != nullptr) {
        wake_(wake_context_);
    }
}

bool FrameSource::subscribe(FrameMailbox& sink) {
    const std::lock_guard lock(mutex_);
    if (std::ranges::find(sinks_, &sink) != sinks_.end()) {
        return false;
    }
    const auto free = std::ranges::find(sinks_, nullptr);
    if (free == sinks_.end()) {
        return false;
    }
    *free = &sink;
    return true;
}

void FrameSource::unsubscribe(FrameMailbox& sink) {
    const std::lock_guard lock(mutex_);
    std::ranges::replace(sinks_, &sink, static_cast<FrameMailbox*>(nullptr));
}

void FrameSource::publish(const ImageHandle& frame) {
    if (paused()) {
        discarded_.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    const std::lock_guard lock(mutex_);
    for (FrameMailbox* sink : sinks_) {
        if (sink != nullptr) {
            sink->offer(frame);
        }
    }
}

} // namespace tessera::frames
