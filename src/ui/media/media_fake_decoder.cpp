// SPDX-License-Identifier: MIT
//
// The decoding half of `FakeMediaProvider`: what a real provider does on its decode thread, run
// step by step by the test. Pictures are descriptors with made-up handles (a null device imports
// them); the sound is silence with correct timestamps.

#include "tessera/ui/media/media_fake.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace tessera::ui::media {
namespace {

constexpr std::size_t kAudioBlockFrames = 1024;

struct FakePicture final : VideoPixels {
    std::vector<std::uint8_t> bytes;
};

[[nodiscard]] std::shared_ptr<const VideoPixels> fake_picture(const FakeSourceSpec& spec,
                                                              std::uint32_t slot) {
    auto picture = std::make_shared<FakePicture>();
    picture->width = static_cast<std::uint32_t>(spec.width);
    picture->height = static_cast<std::uint32_t>(spec.height);
    picture->row_pitch = std::size_t{picture->width} * 4;
    picture->bytes.assign(picture->row_pitch * picture->height,
                          static_cast<std::uint8_t>(16 * (slot + 1)));
    picture->data = picture->bytes.data();
    return picture;
}

} // namespace

void FakeMediaProvider::create_decoder(HandleState& state) {
    const FakeSourceSpec& spec = sources_[state.spec_index];
    state.decoder_created = true;
    state.first_frame_decoded = true;
    ++counters_.decoders_created;
    if (spec.stream != MediaStreamKind::Progressive && !state.media_segment_fetched) {
        state.media_segment_fetched = true;
        ++counters_.media_segments_fetched;
    }
}

void FakeMediaProvider::set_wake(std::function<void()> wake) {
    wake_ = std::move(wake);
}

std::optional<std::expected<MediaOpenOutcome, MediaError>>
FakeMediaProvider::poll_open(MediaHandle handle) {
    HandleState* const state = find_handle(handle);
    if (state == nullptr) {
        return std::unexpected(
            MediaError{MediaErrorCode::SourceNotFound, "poll on a closed handle"});
    }
    if (!state->open_done) {
        return std::nullopt;
    }
    state->open_done = false;
    if (const std::optional<MediaError> error = sources_[state->spec_index].open_error) {
        std::erase_if(handles_, [handle](const HandleState& s) { return s.handle == handle; });
        return std::unexpected(*error);
    }
    return finish_open(*state);
}

void FakeMediaProvider::attach_outputs(MediaHandle handle, const MediaOutputs& outputs) {
    if (HandleState* const state = find_handle(handle)) {
        state->outputs = outputs;
    }
}

void FakeMediaProvider::pump(double now_seconds) {
    bool wake = false;
    for (HandleState& state : handles_) {
        const FakeSourceSpec& spec = sources_[state.spec_index];
        if (state.pending_open &&
            now_seconds - state.opened_at_seconds + 1e-9 >= spec.open_delay_seconds) {
            state.pending_open = false;
            state.open_done = true;
            wake = true;
        }
        if (!state.decoder_created || state.failed) {
            continue;
        }
        pump_video(state, spec);
        pump_audio(state, spec);
        wake = wake || state.failed;
    }
    if (wake && wake_) {
        wake_();
    }
}

void FakeMediaProvider::pump_video(HandleState& state, const FakeSourceSpec& spec) {
    VideoFrameQueue* const queue = state.outputs.video.get();
    if (queue == nullptr || !(spec.frame_rate > 0.0) || state.video_ended) {
        return;
    }
    while (const std::optional<ReleasedFrame> released = queue->take_released()) {
        state.slot_values[released->slot] = released->fence_value + 1;
        ++counters_.slots_reused;
    }
    for (;;) {
        const double pts = static_cast<double>(state.next_frame) / spec.frame_rate;
        if (spec.fail_at_seconds >= 0.0 && pts >= spec.fail_at_seconds) {
            state.failed = true;
            return;
        }
        if (pts >= spec.duration - 1e-9) {
            state.video_ended = true;
            queue->end_of_stream(state.epoch);
            return;
        }
        const auto slot = std::find_if(state.slot_values.begin(), state.slot_values.end(),
                                       [](std::uint64_t value) { return value != 0; });
        if (slot == state.slot_values.end()) {
            return; // every texture is lent; wait for one to come back
        }
        VideoFrame frame;
        frame.pts = pts;
        frame.duration = 1.0 / spec.frame_rate;
        frame.epoch = state.epoch;
        frame.pool = state.handle;
        frame.slot = static_cast<std::uint32_t>(slot - state.slot_values.begin());
        frame.texture.handle_type = rendering::rhi::ExternalHandleType::D3D11Texture;
        frame.texture.handle = 0x1000 + frame.pool * 0x100 + frame.slot;
        frame.texture.fence_type = rendering::rhi::ExternalFenceType::D3D12Fence;
        frame.texture.fence_handle = 0x8000 + frame.pool * 0x100 + frame.slot;
        frame.texture.extent = {static_cast<std::uint32_t>(spec.width),
                                static_cast<std::uint32_t>(spec.height)};
        frame.texture.format = spec.frame_format;
        frame.turn = spec.turn;
        frame.ready_value = *slot;
        if (spec.cpu_pictures) {
            frame.texture = {};
            frame.pixels = fake_picture(spec, frame.slot);
        }
        if (queue->push(frame) != VideoPushResult::Queued) {
            return;
        }
        *slot = 0;
        ++state.next_frame;
        ++counters_.frames_pushed;
    }
}

void FakeMediaProvider::pump_audio(HandleState& state, const FakeSourceSpec& spec) {
    AudioTrack* const track = state.outputs.audio.get();
    if (track == nullptr || !spec.audio || state.audio_ended) {
        return;
    }
    const double end = spec.audio_duration >= 0.0 ? spec.audio_duration : spec.duration;
    const double rate = spec.audio->sample_rate;
    const std::vector<float> silence(kAudioBlockFrames * spec.audio->channels, 0.0f);
    for (;;) {
        const auto left =
            static_cast<std::size_t>(std::max(0.0, std::round((end - state.next_audio) * rate)));
        if (left == 0) {
            state.audio_ended = true;
            track->end_of_stream(state.epoch);
            return;
        }
        const std::size_t frames = std::min(left, kAudioBlockFrames);
        const AudioWriteResult written = track->write(
            AudioBlock{state.next_audio, state.epoch,
                       std::span<const float>(silence).first(frames * spec.audio->channels)});
        if (written.status != AudioWriteResult::Status::Ok || written.frames == 0) {
            return;
        }
        state.next_audio += static_cast<double>(written.frames) / rate;
    }
}

} // namespace tessera::ui::media
