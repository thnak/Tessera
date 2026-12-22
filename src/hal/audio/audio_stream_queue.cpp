// SPDX-License-Identifier: MIT

#include "audio_stream_queue.hpp"

#include <algorithm>

namespace tessera::hal {
namespace {

// A full-scale gain change takes this long, which is short enough to feel immediate.
constexpr double kGainRampSeconds = 0.01;

} // namespace

AudioStreamQueue::AudioStreamQueue(const AudioStreamConfig& config)
    : format_(config.format),
      capacity_(std::max<std::size_t>(
          1, static_cast<std::size_t>(config.buffer_seconds *
                                      static_cast<double>(config.format.sample_rate)))),
      ramp_step_(static_cast<float>(
          1.0 / (kGainRampSeconds * static_cast<double>(config.format.sample_rate)))) {
    samples_.resize(capacity_ * format_.channels);
}

std::size_t AudioStreamQueue::write(std::span<const float> interleaved) {
    const std::lock_guard lock(mutex_);
    if (lost_ || closed_) {
        return 0;
    }
    const std::size_t channels = format_.channels;
    const std::size_t frames = std::min(interleaved.size() / channels, capacity_ - queued_);
    const std::size_t tail = (head_ + queued_) % capacity_;
    const std::size_t first = std::min(frames, capacity_ - tail);
    const auto at = [&](std::size_t frame) {
        return samples_.begin() + static_cast<std::ptrdiff_t>(frame * channels);
    };
    std::copy_n(interleaved.begin(), first * channels, at(tail));
    std::copy_n(interleaved.begin() + static_cast<std::ptrdiff_t>(first * channels),
                (frames - first) * channels, at(0));
    queued_ += frames;
    return frames;
}

std::size_t AudioStreamQueue::writable_frames() const {
    const std::lock_guard lock(mutex_);
    return lost_ || closed_ ? 0 : capacity_ - queued_;
}

void AudioStreamQueue::start() {
    const std::lock_guard lock(mutex_);
    running_ = true;
}

void AudioStreamQueue::stop(double now) {
    const std::lock_guard lock(mutex_);
    // Freeze where the listener is; the device stops a few milliseconds later on its own thread.
    heard_ = clock_locked(now);
    advancing_ = false;
    running_ = false;
}

void AudioStreamQueue::flush() {
    const std::lock_guard lock(mutex_);
    flush_locked();
}

void AudioStreamQueue::flush_locked() {
    ++generation_;
    head_ = 0;
    queued_ = 0;
    submitted_ = 0;
    heard_ = 0;
    reported_ = 0;
    advancing_ = false;
    // Nothing is audible at the start of a generation, so there is nothing to ramp from.
    ramp_gain_ = gain_;
}

void AudioStreamQueue::set_gain(float gain) {
    const std::lock_guard lock(mutex_);
    gain_ = std::clamp(gain, 0.0f, 1.0f);
    if (submitted_ == 0) {
        ramp_gain_ = gain_;
    }
}

void AudioStreamQueue::close() {
    const std::lock_guard lock(mutex_);
    closed_ = true;
    running_ = false;
}

AudioClock AudioStreamQueue::clock(double now) const {
    const std::lock_guard lock(mutex_);
    return AudioClock{clock_locked(now)};
}

std::uint64_t AudioStreamQueue::clock_locked(double now) const {
    std::uint64_t heard = heard_;
    if (advancing_ && !lost_) {
        const double since = std::max(0.0, now - heard_at_);
        heard += static_cast<std::uint64_t>(since * static_cast<double>(format_.sample_rate));
    }
    reported_ = std::max(reported_, std::min(heard, submitted_));
    return reported_;
}

bool AudioStreamQueue::lost() const {
    const std::lock_guard lock(mutex_);
    return lost_;
}

bool AudioStreamQueue::recover() {
    const std::lock_guard lock(mutex_);
    if (lost_ && offered_) {
        flush_locked();
        lost_ = false;
        offered_ = false;
    }
    return !lost_;
}

AudioStreamQueue::Command AudioStreamQueue::command() const {
    const std::lock_guard lock(mutex_);
    return Command{generation_, queued_, running_, closed_};
}

std::size_t AudioStreamQueue::pull(std::uint64_t generation, std::span<float> out) {
    const std::lock_guard lock(mutex_);
    if (generation != generation_) {
        return 0;
    }
    const std::size_t channels = format_.channels;
    const std::size_t frames = std::min(out.size() / channels, queued_);
    for (std::size_t frame = 0; frame < frames; ++frame) {
        if (ramp_gain_ < gain_) {
            ramp_gain_ = std::min(gain_, ramp_gain_ + ramp_step_);
        } else if (ramp_gain_ > gain_) {
            ramp_gain_ = std::max(gain_, ramp_gain_ - ramp_step_);
        }
        const std::size_t source = (head_ + frame) % capacity_;
        for (std::size_t channel = 0; channel < channels; ++channel) {
            out[frame * channels + channel] = samples_[source * channels + channel] * ramp_gain_;
        }
    }
    head_ = (head_ + frames) % capacity_;
    queued_ -= frames;
    submitted_ += frames;
    return frames;
}

void AudioStreamQueue::report(std::uint64_t generation, std::uint64_t heard_frames, double now) {
    const std::lock_guard lock(mutex_);
    // A report that crosses a `stop` would move the frozen clock.
    if (generation != generation_ || !running_) {
        return;
    }
    heard_ = std::min(heard_frames, submitted_);
    heard_at_ = now;
    advancing_ = true;
}

void AudioStreamQueue::skip_submitted(std::uint64_t generation) {
    const std::lock_guard lock(mutex_);
    if (generation == generation_) {
        heard_ = submitted_;
        advancing_ = false;
    }
}

std::uint64_t AudioStreamQueue::submitted_frames() const {
    const std::lock_guard lock(mutex_);
    return submitted_;
}

void AudioStreamQueue::mark_lost() {
    const std::lock_guard lock(mutex_);
    lost_ = true;
    offered_ = false;
    advancing_ = false;
    queued_ = 0;
}

void AudioStreamQueue::offer_endpoint() {
    const std::lock_guard lock(mutex_);
    offered_ = lost_;
}

} // namespace tessera::hal
