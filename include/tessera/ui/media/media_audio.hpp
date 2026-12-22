// SPDX-License-Identifier: MIT
//
// Decoded audio delivery and the media clock (issue #1303, ADR-138 section 6).
//
// `AudioTrack` sits between a provider's decode thread and the device stream of
// `hal/audio_output.hpp`. It maps the device's frame counter back to source time, which is what
// makes the audio device the master clock: the listener hears a position, and the picture follows.
//
// `MediaClock` turns that into one position. While the track has sound to play, the position is the
// device's. Without sound (no audio track, no device, the audio ended before the video) it runs on
// the pacer clock from wherever it was, so playback never stops because the sound did.
//
// When the endpoint goes away the track is silent: it takes blocks at the pace of the position and
// drops them, so the provider stays where the picture is. When there is one again, the device first
// plays silence while the pacer clock still counts. As soon as its own clock runs, the two are
// matched and the next blocks are placed at their time, so the position neither stops nor jumps and
// nobody has to seek.

#pragma once

#include "tessera/hal/audio_output.hpp"
#include "tessera/ui/media/media_frame.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <span>

namespace tessera::ui::media {

struct AudioBlock {
    double pts = 0.0; // source time of the first frame
    MediaEpoch epoch = 0;
    std::span<const float> interleaved; // whole frames in the track's format
};

struct AudioWriteResult {
    enum class Status : std::uint8_t {
        Ok,     // `frames` were taken; when fewer than offered, the provider writes the rest later
        Stale,  // an older epoch; drop the block
        Closed, // the player is gone; stop decoding
    };
    Status status = Status::Ok;
    std::size_t frames = 0;
};

// Thread-safe. The provider writes from its decode thread; the player owns everything else.
class AudioTrack {
public:
    AudioTrack() = default;
    AudioTrack(const AudioTrack&) = delete;
    AudioTrack& operator=(const AudioTrack&) = delete;

    // --- provider side (one thread at a time) --------------------------------------------------
    // Never blocks. Before the player opens the device it takes nothing, so a preloaded player
    // decodes one block ahead and waits.
    [[nodiscard]] AudioWriteResult write(const AudioBlock& block);
    [[nodiscard]] std::size_t writable_frames() const;
    void end_of_stream(MediaEpoch epoch);
    // Called (from the UI thread, outside the lock) when writing may work again after the track
    // opened, was flushed, started or closed. It must only signal the decode thread. While
    // `playing()`, the provider paces itself: half of `kAudioBufferSeconds` is a good retry
    // interval. While it is not, the provider waits for the call without a timer.
    void set_producer_notify(std::function<void()> notify);
    [[nodiscard]] bool playing() const;
    // Nobody is ever going to hear this source: the provider may skip its audio altogether. A track
    // that waits for an endpoint is not discarding; its provider goes on writing.
    [[nodiscard]] bool discarding() const;

    // --- player side (UI thread) ---------------------------------------------------------------
    // Of a silent track: replaces the stream, and the sound joins at the position. An error then
    // leaves the track silent.
    [[nodiscard]] std::expected<void, hal::AudioOutputError> open(hal::AudioOutput& output,
                                                                  const hal::AudioFormat& format);
    // No device will play this track: take and drop every block, so the decoder keeps running.
    void discard_all(const hal::AudioFormat& format);
    void set_playing(bool playing);
    void set_gain(float gain);
    void begin_epoch(MediaEpoch epoch);
    void close();
    // Notices that the endpoint is gone and makes the track silent. Returns true once per loss.
    [[nodiscard]] bool take_lost();
    // Each tick of a playing track, with the position the clock has now: lets the sound of a silent
    // one join again. `ahead` is how far past the position it takes blocks, in seconds; it has to
    // cover the time to the next call. Does nothing for a track that sounds.
    void follow(double position, double ahead);
    // The endpoint is gone and has not been replaced yet.
    [[nodiscard]] bool silent() const;
    // There is an endpoint again, and `follow` is needed soon to match the clocks.
    [[nodiscard]] bool joining() const;

    [[nodiscard]] bool opened() const;
    // True while the device is the clock: a live stream whose epoch still has sound to play.
    [[nodiscard]] bool masters_clock() const;
    // The source time the listener hears now; empty until the epoch's first block was written.
    [[nodiscard]] std::optional<double> position() const;
    // Everything written has been played and more is expected.
    [[nodiscard]] bool starved() const;

private:
    // Where a run of contiguous blocks starts: the stream frame index and its source time.
    struct Anchor {
        std::uint64_t frame = 0;
        double pts = 0.0;
    };
    // Gaps inside one buffered span. A stream with more keeps the newest anchors.
    static constexpr std::size_t kMaxAnchors = 8;

    enum class Sound : std::uint8_t {
        Attached, // the stream plays what is written and is the clock
        Silent,   // the endpoint is gone; blocks are dropped
        Joining,  // the stream plays silence until its clock runs; blocks are dropped
    };

    void notify_producer() const;
    void add_anchor(double pts);
    void start_joining();
    // Writes up to `frames` of silence and returns how many the stream took.
    std::size_t write_silence(std::size_t frames);
    [[nodiscard]] std::size_t write_silent(const AudioBlock& block, std::size_t offered) const;
    // Brings the stream to the block's time after a join. Returns the frames of the block that are
    // late, or nothing while the stream has no room for the silence before it.
    [[nodiscard]] std::optional<std::size_t> align(const AudioBlock& block, std::size_t offered);

    mutable std::mutex mutex_;
    std::unique_ptr<hal::AudioStream> stream_;
    hal::AudioFormat format_;
    std::array<Anchor, kMaxAnchors> anchors_{};
    std::size_t anchor_count_ = 0;
    std::uint64_t written_frames_ = 0;
    MediaEpoch epoch_ = 0;
    float gain_ = 1.0f;
    Sound sound_ = Sound::Attached;
    double silent_until_ = 0.0; // the source time up to which a silent track takes blocks
    bool aligning_ = false;     // the stream's next frame is not at the next block's time yet
    bool playing_ = false;
    bool discarding_ = false;
    bool end_of_stream_ = false;
    bool closed_ = false;
    std::function<void()> producer_notify_;
};

// The audio buffered ahead of the device.
inline constexpr double kAudioBufferSeconds = 0.2;

class MediaClock {
public:
    void set_position(double position, double now) noexcept;
    void start(double now) noexcept;
    void stop() noexcept {
        running_ = false;
        waiting_since_.reset();
    }
    // The position at `now`. Never goes back between two `set_position` calls.
    double advance(double now, const AudioTrack& audio);

    [[nodiscard]] double position() const noexcept {
        return position_;
    }
    [[nodiscard]] bool running() const noexcept {
        return running_;
    }
    // How long the clock has stood still for sound that has not arrived; 0 when it runs.
    [[nodiscard]] double waited(double now) const noexcept {
        return waiting_since_ ? now - *waiting_since_ : 0.0;
    }
    [[nodiscard]] bool waiting() const noexcept {
        return waiting_since_.has_value();
    }

private:
    double position_ = 0.0;
    double last_now_ = 0.0;
    std::optional<double> waiting_since_;
    bool running_ = false;
};

} // namespace tessera::ui::media
