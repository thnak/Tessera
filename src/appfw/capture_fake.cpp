// SPDX-License-Identifier: MIT

#include "tessera/appfw/capture_fake.hpp"

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstring>
#include <utility>

namespace tessera::appfw {

namespace {

void fill_pattern(std::span<std::uint8_t> out, int width, int height, std::uint64_t sequence,
                  double capture_t) noexcept {
    // Deterministic gradient/checker keyed by (x, y, sequence): the same inputs always produce
    // the same bytes, which is what a byte-exact contract assertion and a golden need. No RNG,
    // no wall clock, no file. Only RGBA8 is patterned; other formats get a flat ramp.
    if (width <= 0 || height <= 0 || out.empty()) {
        return;
    }
    // `seq`/`ticks` enter as wrapping uint8 offsets: red increments from `seq` and green is the
    // row offset, so the inner loop needs no per-pixel cast or add of the int coordinates.
    const auto seq = static_cast<std::uint8_t>(sequence & 0xFFU);
    const auto ticks =
        static_cast<std::uint8_t>(static_cast<std::uint32_t>(capture_t * 1000.0) & 0xFFU);
    // The pixel budget is the whole frame clamped to what `out` can hold a full RGBA8 pixel of,
    // which is exactly the old loop's stop rule: a trailing partial pixel (out.size() % 4 != 0)
    // and every byte past the frame stay untouched.
    const std::size_t row_pixels = static_cast<std::size_t>(width);
    const std::size_t frame_pixels = row_pixels * static_cast<std::size_t>(height);
    std::size_t remaining = frame_pixels < out.size() / 4 ? frame_pixels : out.size() / 4;
    std::uint8_t* row = out.data();
    for (int y = 0; y < height && remaining > 0; ++y) {
        const auto green = static_cast<std::uint8_t>(y + ticks);
        const int checker_y = (y >> 3) & 1;
        const std::size_t pixels_here = remaining < row_pixels ? remaining : row_pixels;
        std::uint8_t red = seq;
        for (std::size_t x = 0; x < pixels_here; ++x) {
            const auto blue = static_cast<std::uint8_t>(
                (((x >> 3) ^ static_cast<std::size_t>(checker_y)) & 1U) != 0 ? 0xFF : 0x00);
            // One 32-bit store per pixel instead of four byte stores. Little-endian puts red in
            // the low byte, i.e. first in memory; on a big-endian target the packed word would
            // reverse the channel order, so those write the bytes individually.
            if constexpr (std::endian::native == std::endian::little) {
                const std::uint32_t pixel = static_cast<std::uint32_t>(red) |
                                            (static_cast<std::uint32_t>(green) << 8) |
                                            (static_cast<std::uint32_t>(blue) << 16) | 0xFF000000U;
                std::memcpy(row, &pixel, sizeof(pixel));
            } else {
                row[0] = red;
                row[1] = green;
                row[2] = blue;
                row[3] = 0xFF;
            }
            ++red;
            row += 4;
        }
        remaining -= pixels_here;
    }
}

} // namespace

FakeCaptureDevice::FakeCaptureDevice(runtime::Clock& clock, runtime::CompletionQueue& completions,
                                     FakeCaptureConfig config)
    : clock_(&clock),
      completions_(&completions),
      recording_supported_(config.recording_supported) {}

std::size_t FakeCaptureDevice::count_kind(FakeCaptureCallKind kind) const noexcept {
    std::size_t count = 0;
    for (const FakeCaptureCall& call : calls_) {
        if (call.kind == kind) {
            ++count;
        }
    }
    return count;
}

void FakeCaptureDevice::set_devices(std::vector<DeviceInfo> devices) {
    devices_ = std::move(devices);
}

void FakeCaptureDevice::add_device(DeviceInfo device) {
    devices_.push_back(std::move(device));
}

void FakeCaptureDevice::remove_device(std::string_view device_id) {
    std::erase_if(devices_, [device_id](const DeviceInfo& info) { return info.id == device_id; });
}

void FakeCaptureDevice::script_devices_changed() {
    pending_events_.push_back(CaptureEvent{CaptureEventKind::DevicesChanged, {}});
}

void FakeCaptureDevice::script_resumed() {
    pending_events_.push_back(CaptureEvent{CaptureEventKind::Resumed, open_config_.device_id});
}

void FakeCaptureDevice::script_recording_stop(std::string reason) {
    pending_recording_stop_ = true;
    pending_recording_stop_reason_ = std::move(reason);
}

void FakeCaptureDevice::script_interruption_at(std::uint64_t sequence) {
    interrupt_at_ = sequence;
}

void FakeCaptureDevice::script_device_loss_at(std::uint64_t sequence) {
    loss_at_ = sequence;
}

void FakeCaptureDevice::set_mic_level(double level) noexcept {
    mic_level_ = std::clamp(level, 0.0, 1.0);
}

void FakeCaptureDevice::set_recording_supported(bool supported) noexcept {
    recording_supported_ = supported;
}

void FakeCaptureDevice::fail_next_open(CaptureError error) {
    next_open_error_ = std::move(error);
}

void FakeCaptureDevice::fail_next_recording(CaptureError error) {
    next_recording_error_ = std::move(error);
}

void FakeCaptureDevice::set_open_delay_seconds(double seconds) noexcept {
    open_delay_seconds_ = std::max(seconds, 0.0);
}

std::size_t FakeCaptureDevice::frame_bytes(const CaptureOpenConfig& config) const noexcept {
    const std::size_t w = config.width > 0 ? static_cast<std::size_t>(config.width) : 0;
    const std::size_t h = config.height > 0 ? static_cast<std::size_t>(config.height) : 0;
    const std::size_t bpp = config.format == kFormatGray8  ? 1
                            : config.format == kFormatRgb8 ? 3
                                                           : 4;
    return w * h * bpp;
}

std::optional<FrameMeta> FakeCaptureDevice::poll_frame(std::span<std::uint8_t> out) {
    return next_frame(out);
}

std::optional<FrameMeta> FakeCaptureDevice::next_frame(std::span<std::uint8_t> out) {
    if (!streaming_ || open_config_.kind == CaptureDeviceKind::Microphone) {
        return std::nullopt;
    }
    if (loss_at_.has_value() && sequence_ >= *loss_at_) {
        streaming_ = false;
        pending_events_.push_back(
            CaptureEvent{CaptureEventKind::DeviceLost, open_config_.device_id});
        return std::nullopt;
    }
    if (interrupt_at_.has_value() && sequence_ >= *interrupt_at_) {
        pending_events_.push_back(
            CaptureEvent{CaptureEventKind::Interrupted, open_config_.device_id});
        interrupt_at_.reset();
        return std::nullopt;
    }
    FrameMeta meta;
    meta.sequence = sequence_;
    meta.capture_t = clock_->now_seconds();
    meta.width = open_config_.width;
    meta.height = open_config_.height;
    meta.format = open_config_.format;
    meta.rotation = open_config_.rotation;
    fill_pattern(out, meta.width, meta.height, sequence_, meta.capture_t);
    ++sequence_;
    ++frames_delivered_;
    if (sink_) {
        (void)sink_(meta, std::span<const std::uint8_t>(out.data(), out.size()));
    }
    return meta;
}

std::expected<std::vector<DeviceInfo>, CaptureError>
FakeCaptureDevice::list_devices_filter(std::optional<CaptureDeviceKind> kind, bool with_labels) {
    calls_.push_back(FakeCaptureCall{FakeCaptureCallKind::ListDevices, {}});
    std::vector<DeviceInfo> snapshot;
    snapshot.reserve(devices_.size());
    for (DeviceInfo info : devices_) {
        if (kind.has_value() && info.kind != *kind) {
            continue;
        }
        if (!with_labels) {
            info.label.clear(); // section 3 rule 1: never fabricate a name
        }
        snapshot.push_back(std::move(info));
    }
    return snapshot;
}

std::expected<std::vector<DeviceInfo>, CaptureError>
FakeCaptureDevice::list_devices(bool with_labels) {
    return list_devices_filter(CaptureDeviceKind::Camera, with_labels);
}

std::expected<std::vector<DeviceInfo>, CaptureError>
FakeCaptureDevice::list_devices(CaptureDeviceKind kind, bool with_labels) {
    return list_devices_filter(kind, with_labels);
}

bool FakeCaptureDevice::start(const CaptureOpenConfig& config, FrameSink sink,
                              std::function<void(CaptureEvent)> on_event,
                              std::function<void(std::expected<void, CaptureError>)> on_done) {
    calls_.push_back(FakeCaptureCall{FakeCaptureCallKind::Start, config.device_id});
    open_config_ = config;
    sink_ = std::move(sink);
    event_sink_ = std::move(on_event);
    sequence_ = 0;
    std::optional<CaptureError> error;
    if (next_open_error_.has_value()) {
        error = std::move(*next_open_error_);
        next_open_error_.reset();
    }
    if (open_delay_seconds_ <= 0.0) {
        // Posted, never inline (seam contract 3): the pipeline's drain runs it.
        auto done = std::move(on_done);
        if (error.has_value()) {
            return completions_->post(
                runtime::CompletionPriority::Visible,
                [done, failed = *error]() mutable { done(std::unexpected(failed)); });
        }
        streaming_ = true;
        return completions_->post(runtime::CompletionPriority::Visible,
                                  [done]() mutable { done(std::expected<void, CaptureError>{}); });
    }
    pending_open_ =
        PendingOpen{std::move(on_done), clock_->now_seconds() + open_delay_seconds_, error};
    streaming_ = true;
    return true;
}

void FakeCaptureDevice::stop() {
    calls_.push_back(FakeCaptureCall{FakeCaptureCallKind::Stop, open_config_.device_id});
    streaming_ = false;
    sink_ = nullptr;
    event_sink_ = nullptr;
    pending_open_.reset();
}

void FakeCaptureDevice::capture_still(
    std::function<void(std::expected<StillResult, CaptureError>)> on_done) {
    calls_.push_back(FakeCaptureCall{FakeCaptureCallKind::CaptureStill, open_config_.device_id});
    StillResult result;
    result.width = open_config_.width;
    result.height = open_config_.height;
    result.rotation = open_config_.rotation;
    const std::size_t bytes = std::min(frame_bytes(open_config_), static_cast<std::size_t>(4096));
    result.bytes.assign(bytes, std::uint8_t{0xFF});
    fill_pattern(result.bytes, result.width, result.height, sequence_, clock_->now_seconds());
    auto done = std::move(on_done);
    (void)completions_->post(runtime::CompletionPriority::Visible,
                             [done, copy = result]() mutable { done(std::move(copy)); });
}

bool FakeCaptureDevice::start_recording(
    std::function<void(std::expected<RecordingResult, CaptureError>)> on_done) {
    return start_recording(RecordingConfig{}, std::move(on_done));
}

bool FakeCaptureDevice::supports_recording(const RecordingConfig& config) const noexcept {
    if (!recording_supported_) {
        return false;
    }
    if (config.include_video) {
        return open_config_.kind == CaptureDeviceKind::Camera &&
               config.container == kRecordingContainerMp4;
    }
    if (!config.include_audio) {
        return false;
    }
    return open_config_.kind == CaptureDeviceKind::Microphone &&
           config.container == kRecordingContainerM4a;
}

bool FakeCaptureDevice::start_recording(
    const RecordingConfig& config,
    std::function<void(std::expected<RecordingResult, CaptureError>)> on_done) {
    calls_.push_back(FakeCaptureCall{FakeCaptureCallKind::StartRecording, open_config_.device_id});
    if (!supports_recording(config)) {
        auto done = std::move(on_done);
        (void)completions_->post(runtime::CompletionPriority::Visible, [done]() mutable {
            done(std::unexpected(
                CaptureError{CaptureErrorKind::UnsupportedFormat, "recording unsupported"}));
        });
        return false;
    }
    if (next_recording_error_.has_value()) {
        CaptureError error = std::move(*next_recording_error_);
        next_recording_error_.reset();
        auto done = std::move(on_done);
        (void)completions_->post(runtime::CompletionPriority::Visible,
                                 [done, error = std::move(error)]() mutable {
                                     done(std::unexpected(std::move(error)));
                                 });
        return false;
    }
    recording_ = true;
    recording_started_at_ = clock_->now_seconds();
    recording_done_ = std::move(on_done);
    return true;
}

void FakeCaptureDevice::finish_recording(std::string_view reason) {
    if (!recording_) {
        return;
    }
    recording_ = false;
    RecordingResult result;
    result.duration_ms =
        static_cast<std::uint64_t>((clock_->now_seconds() - recording_started_at_) * 1000.0);
    // Deterministic byte count: at least one block for any non-zero recording, plus recorded
    // frames and elapsed time, so a zero-frame audio take still reports bytes written.
    result.bytes = frames_delivered_ * 1024 + result.duration_ms * 64 + 1024;
    result.stop_reason = std::string(reason);
    if (recording_done_.has_value()) {
        auto done = std::move(*recording_done_);
        recording_done_.reset();
        (void)completions_->post(runtime::CompletionPriority::Visible,
                                 [done, copy = result]() mutable { done(std::move(copy)); });
    }
}

void FakeCaptureDevice::stop_recording() {
    calls_.push_back(FakeCaptureCall{FakeCaptureCallKind::StopRecording, open_config_.device_id});
    finish_recording("stop");
}

void FakeCaptureDevice::set_rotation(std::uint32_t rotation) noexcept {
    open_config_.rotation = rotation;
}

std::optional<CaptureEvent> FakeCaptureDevice::poll_event() {
    if (pending_recording_stop_ && recording_) {
        pending_recording_stop_ = false;
        std::string reason = std::move(pending_recording_stop_reason_);
        pending_recording_stop_reason_.clear();
        finish_recording(reason);
    }
    if (pending_open_.has_value() && clock_->now_seconds() >= pending_open_->due_seconds) {
        PendingOpen pending = std::move(*pending_open_);
        pending_open_.reset();
        if (pending.error.has_value()) {
            streaming_ = false;
            auto done = std::move(pending.on_done);
            const CaptureError failed = *pending.error;
            if (done) {
                (void)completions_->post(
                    runtime::CompletionPriority::Visible,
                    [done, failed]() mutable { done(std::unexpected(failed)); });
            }
        } else if (pending.on_done) {
            auto done = std::move(pending.on_done);
            (void)completions_->post(runtime::CompletionPriority::Visible, [done]() mutable {
                done(std::expected<void, CaptureError>{});
            });
        }
        return std::nullopt;
    }
    if (!pending_events_.empty()) {
        CaptureEvent event = pending_events_.front();
        pending_events_.erase(pending_events_.begin());
        if (event_sink_) {
            event_sink_(event);
        }
        return event;
    }
    return std::nullopt;
}

} // namespace tessera::appfw
