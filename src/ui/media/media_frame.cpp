// SPDX-License-Identifier: MIT

#include "tessera/ui/media/media_frame.hpp"

#include <utility>

namespace tessera::ui::media {

VideoPushResult VideoFrameQueue::push(const VideoFrame& frame) {
    std::function<void()> notify;
    {
        const std::lock_guard lock(mutex_);
        if (closed_) {
            return VideoPushResult::Closed;
        }
        if (frame.epoch != epoch_) {
            return VideoPushResult::Stale;
        }
        if (count_ == kCapacity) {
            return VideoPushResult::Full;
        }
        frames_[(head_ + count_) % kCapacity] = frame;
        if (count_++ == 0) {
            notify = consumer_notify_;
        }
    }
    if (notify) {
        notify();
    }
    return VideoPushResult::Queued;
}

void VideoFrameQueue::end_of_stream(MediaEpoch epoch) {
    std::function<void()> notify;
    {
        const std::lock_guard lock(mutex_);
        if (closed_ || epoch != epoch_ || end_of_stream_) {
            return;
        }
        end_of_stream_ = true;
        notify = consumer_notify_;
    }
    if (notify) {
        notify();
    }
}

std::optional<ReleasedFrame> VideoFrameQueue::take_released() {
    const std::lock_guard lock(mutex_);
    if (released_count_ == 0) {
        return std::nullopt;
    }
    const ReleasedFrame first = released_[0];
    for (std::size_t i = 1; i < released_count_; ++i) {
        released_[i - 1] = released_[i];
    }
    --released_count_;
    return first;
}

void VideoFrameQueue::set_producer_notify(std::function<void()> notify) {
    const std::lock_guard lock(mutex_);
    producer_notify_ = std::move(notify);
}

void VideoFrameQueue::set_consumer_notify(std::function<void()> notify) {
    const std::lock_guard lock(mutex_);
    consumer_notify_ = std::move(notify);
}

void VideoFrameQueue::notify_producer() const {
    std::function<void()> notify;
    {
        const std::lock_guard lock(mutex_);
        notify = producer_notify_;
    }
    if (notify) {
        notify();
    }
}

void VideoFrameQueue::begin_epoch(MediaEpoch epoch) {
    while (std::optional<VideoFrame> frame = pop()) {
        release(ReleasedFrame{frame->pool, frame->slot, frame->ready_value});
    }
    {
        const std::lock_guard lock(mutex_);
        // A frame pushed between the drain and this line is of the old epoch: return it too.
        while (count_ > 0) {
            const VideoFrame& stale = frames_[head_];
            if (released_count_ < kMaxSlots) {
                released_[released_count_++] =
                    ReleasedFrame{stale.pool, stale.slot, stale.ready_value};
            }
            frames_[head_].pixels.reset();
            head_ = (head_ + 1) % kCapacity;
            --count_;
        }
        epoch_ = epoch;
        end_of_stream_ = false;
    }
    notify_producer();
}

std::optional<double> VideoFrameQueue::front_pts() const {
    const std::lock_guard lock(mutex_);
    if (count_ == 0) {
        return std::nullopt;
    }
    return frames_[head_].pts;
}

std::optional<VideoFrame> VideoFrameQueue::pop() {
    std::optional<VideoFrame> frame;
    {
        const std::lock_guard lock(mutex_);
        if (count_ == 0) {
            return std::nullopt;
        }
        frame = std::move(frames_[head_]); // the queue must not keep a picture alive
        head_ = (head_ + 1) % kCapacity;
        --count_;
    }
    notify_producer();
    return frame;
}

void VideoFrameQueue::release(const ReleasedFrame& frame) {
    {
        const std::lock_guard lock(mutex_);
        // The bound is the pool size, so a full list means the provider lent more slots than it is
        // allowed to have; dropping the entry costs that provider one texture, never memory.
        if (released_count_ < kMaxSlots) {
            released_[released_count_++] = frame;
        }
    }
    notify_producer();
}

void VideoFrameQueue::close() {
    {
        const std::lock_guard lock(mutex_);
        closed_ = true;
        count_ = 0;
        for (VideoFrame& frame : frames_) {
            frame.pixels.reset();
        }
        consumer_notify_ = nullptr;
    }
    notify_producer();
}

std::size_t VideoFrameQueue::size() const {
    const std::lock_guard lock(mutex_);
    return count_;
}

bool VideoFrameQueue::ended() const {
    const std::lock_guard lock(mutex_);
    return end_of_stream_ && count_ == 0;
}

bool VideoFrameQueue::closed() const {
    const std::lock_guard lock(mutex_);
    return closed_;
}

// GCC 15 reports the shared pointer of an optional VideoFrame as maybe-uninitialized here, a false
// positive that no rewrite of the optional's use avoids.
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmaybe-uninitialized"
#endif
bool VideoFrameScheduler::update(VideoFrameQueue& queue, double position) {
    std::optional<VideoFrame> next;
    for (;;) {
        const std::optional<double> pts = queue.front_pts();
        // The first picture of an epoch does not wait for its time; every other one does.
        const bool first = awaiting_first_ && !next;
        if (!pts || (*pts > position && !first)) {
            break;
        }
        std::optional<VideoFrame> frame = queue.pop();
        if (!frame) {
            break;
        }
        if (next) {
            ++stats_.dropped_late;
            queue.release(ReleasedFrame{next->pool, next->slot, next->ready_value});
        }
        next = frame;
    }
    if (!next) {
        return false;
    }
    retire(queue);
    current_ = next;
    sync_value_ = next->ready_value;
    awaiting_first_ = false;
    ++stats_.presented;
    return true;
}
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic pop
#endif

void VideoFrameScheduler::clear(VideoFrameQueue& queue) {
    retire(queue);
    awaiting_first_ = true;
}

void VideoFrameScheduler::retire(VideoFrameQueue& queue) {
    if (current_) {
        queue.release(ReleasedFrame{current_->pool, current_->slot, sync_value_});
        current_.reset();
    }
}

} // namespace tessera::ui::media