// SPDX-License-Identifier: MIT
//
// Decoded video delivery (issues #1302 and #1303, ADR-138 section 6): the bounded queue between a
// provider's decode thread and the player on the UI thread, and the scheduler that picks the frame
// for a clock position.
//
// Ownership of a texture slot. The provider owns a small pool of shared textures. A frame it pushes
// lends one slot to the framework; the slot comes back through `take_released` with the fence value
// the provider's GPU must wait on before it writes the texture again. A provider therefore never
// rewrites a texture the renderer may still sample, and the framework never copies a frame.
//
// Epochs. Every seek starts a new epoch. A frame of an older epoch is refused (`Stale`), so a
// decode thread that has not noticed the seek yet cannot show an old picture. The numbers are the
// framework's; the provider stamps what `MediaProvider::seek` handed it (0 until the first seek).

#pragma once

#include "tessera/rendering/gpu/quarter_turn.hpp"
#include "tessera/rendering/rhi/external_texture.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>

namespace tessera::ui::media {

using MediaEpoch = std::uint64_t;

// A picture in system memory, for a provider whose decoder cannot lend a texture (Linux,
// GStreamer). RGBA8, upright (`VideoFrame::turn` is not applied to it), alpha 255. The bytes stay
// valid for as long as the object lives; the surface uploads them into a texture of its own.
struct VideoPixels {
    const std::uint8_t* data = nullptr;
    std::size_t row_pitch = 0;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
};

struct VideoFrame {
    double pts = 0.0;      // seconds on the source timeline
    double duration = 0.0; // seconds, 0 when unknown
    MediaEpoch epoch = 0;
    // The texture's identity: the renderer imports a (pool, slot) pair once and keeps the import.
    // The provider changes `pool` when it recreates its textures (a resolution change, a lost
    // device), which is what retires the old imports. One shared fence per slot.
    std::uint64_t pool = 0;
    std::uint32_t slot = 0;
    // Either `pixels` or `texture` is the picture.
    std::shared_ptr<const VideoPixels> pixels;
    rendering::rhi::ExternalTextureDesc texture;
    // The value of the slot's fence that marks this picture complete; 0 with no fence.
    std::uint64_t ready_value = 0;
    // The visible top-left part of the texture, in texels (a 1080p H.264 frame is coded 1920x1088).
    // 0 means the whole texture.
    std::uint32_t visible_width = 0;
    std::uint32_t visible_height = 0;
    // The turn that brings the picture upright (a phone held upright records it lying on its side).
    // Everything above describes the texture as it is; the renderer turns the quad, not the texels.
    rendering::gpu::QuarterTurn turn = rendering::gpu::QuarterTurn::None;
};

struct ReleasedFrame {
    std::uint64_t pool = 0;
    std::uint32_t slot = 0;
    std::uint64_t fence_value = 0;
};

enum class VideoPushResult : std::uint8_t {
    Queued, // the slot is lent until `take_released` returns it
    Full,   // the provider keeps the frame and pushes again after its notify
    Stale,  // an older epoch; the provider keeps the slot and drops the picture
    Closed, // the player is gone; stop decoding
};

// Thread-safe. The lock covers a fixed, constant-time critical section, so neither the UI thread
// nor the decode thread ever waits on the other's work.
class VideoFrameQueue {
public:
    // Frames decoded ahead of the clock. Small on purpose: each one is a full-size GPU texture.
    static constexpr std::size_t kCapacity = 4;
    // Slots a pool may have: the queue, the picture on screen and what the decoder writes.
    static constexpr std::size_t kMaxSlots = 16;

    VideoFrameQueue() = default;
    VideoFrameQueue(const VideoFrameQueue&) = delete;
    VideoFrameQueue& operator=(const VideoFrameQueue&) = delete;

    // --- provider side (any thread) ------------------------------------------------------------
    [[nodiscard]] VideoPushResult push(const VideoFrame& frame);
    // The epoch has no more frames.
    void end_of_stream(MediaEpoch epoch);
    // A slot the framework no longer samples, oldest first.
    [[nodiscard]] std::optional<ReleasedFrame> take_released();
    // Called (from the UI thread, outside the lock) when a slot came back, room appeared or the
    // queue closed. It must only signal the decode thread. Set before the first push.
    void set_producer_notify(std::function<void()> notify);

    // --- player side (UI thread) ---------------------------------------------------------------
    // Called (from the decode thread, outside the lock) when a frame lands in an empty queue or the
    // stream ends: a player that ran out of pictures needs a tick. It must only wake the loop.
    void set_consumer_notify(std::function<void()> notify);
    // Returns every queued frame to the provider and refuses older epochs from now on.
    void begin_epoch(MediaEpoch epoch);
    [[nodiscard]] std::optional<double> front_pts() const;
    [[nodiscard]] std::optional<VideoFrame> pop();
    void release(const ReleasedFrame& frame);
    void close();

    [[nodiscard]] std::size_t size() const;
    [[nodiscard]] bool ended() const; // end of stream seen and every frame taken
    [[nodiscard]] bool closed() const;

private:
    void notify_producer() const;

    mutable std::mutex mutex_;
    std::array<VideoFrame, kCapacity> frames_{};
    std::size_t head_ = 0;
    std::size_t count_ = 0;
    std::array<ReleasedFrame, kMaxSlots> released_{};
    std::size_t released_count_ = 0;
    MediaEpoch epoch_ = 0;
    bool end_of_stream_ = false;
    bool closed_ = false;
    std::function<void()> producer_notify_;
    std::function<void()> consumer_notify_;
};

struct VideoSchedulerStats {
    std::uint64_t presented = 0;    // frames that became the current picture
    std::uint64_t dropped_late = 0; // frames skipped because a later one was already due
};

// Picks the picture for a clock position: the newest frame whose time has come. Early frames wait
// in the queue, late ones go straight back to the provider. UI thread.
class VideoFrameScheduler {
public:
    // Returns true when the current picture changed. The first frame of an epoch is taken even when
    // it is early, so a paused player shows the picture it was seeked to.
    bool update(VideoFrameQueue& queue, double position);
    // The next epoch's first frame replaces the current picture as soon as it arrives; until then
    // the old one stays, so a seek does not flash.
    void begin_epoch() noexcept {
        awaiting_first_ = true;
    }
    // Hands the current picture back (stop, trim, unmount, device loss).
    void clear(VideoFrameQueue& queue);

    [[nodiscard]] const VideoFrame* current() const noexcept {
        return current_ ? &*current_ : nullptr;
    }
    // The fence value the provider will wait on before it reuses the current slot. The renderer
    // raises it each time a submission samples the picture.
    [[nodiscard]] std::uint64_t sync_value() const noexcept {
        return sync_value_;
    }
    void note_sampled(std::uint64_t release_value) noexcept {
        if (release_value > sync_value_) {
            sync_value_ = release_value;
        }
    }
    [[nodiscard]] const VideoSchedulerStats& stats() const noexcept {
        return stats_;
    }

private:
    void retire(VideoFrameQueue& queue);

    std::optional<VideoFrame> current_;
    std::uint64_t sync_value_ = 0;
    bool awaiting_first_ = true;
    VideoSchedulerStats stats_;
};

} // namespace tessera::ui::media
