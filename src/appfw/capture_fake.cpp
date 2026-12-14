// SPDX-License-Identifier: MIT

#include "tessera/appfw/capture_fake.hpp"

#include <algorithm>
#include <utility>

namespace tessera::appfw {

namespace {

void fill_pattern(std::span<std::uint8_t> out, int width, int height, std::uint64_t sequence,
                  double capture_t) noexcept {
    // Deterministic gradient/checker keyed by (x, y, sequence): the same inputs always produce
    // the same bytes, which is what a byte-exact contract assertion and a golden need. No RNG,
    // no wall clock, no file. Only RGBA8 is patterned; other formats get a flat ramp.
    const auto seq = static_cast<std::uint32_t>(sequence & 0xFFU);
    const auto ticks = static_cast<std::uint32_t>(capture_t * 1000.0) & 0xFFU;
    std::size_t index = 0;
    for (int y = 0; y < height && index < out.size(); ++y) {
        for (int x = 0; x < width && index + 3 < out.size(); ++x) {
            out[index] = static_cast<std::uint8_t>((x + static_cast<int>(seq)) & 0xFF);
            out[index + 1] = static_cast<std::uint8_t>((y + static_cast<int>(ticks)) & 0xFF);
            out[index + 2] = static_cast<std::uint8_t>((((x >> 3) ^ (y >> 3)) & 1) ? 0xFF : 0x00);
            out[index + 3] = 0xFF;
            index += 4;
        }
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
    pending_events_.push_back(CaptureEvent{CaptureEventKind::DevicesChanged});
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
    if (!streaming_) {
        return std::nullopt;
    }
    if (loss_at_.has_value() && sequence_ >= *loss_at_) {
        streaming_ = false;
        pending_events_.push_back(CaptureEvent{CaptureEventKind::DeviceLost});
        return std::nullopt;
    }
    if (interrupt_at_.has_value() && sequence_ >= *interrupt_at_) {
        pending_events_.push_back(CaptureEvent{CaptureEventKind::Interrupted});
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
FakeCaptureDevice::list_devices(bool with_labels) {
    calls_.push_back(FakeCaptureCall{FakeCaptureCallKind::ListDevices, {}});
    std::vector<DeviceInfo> snapshot = devices_;
    if (!with_labels) {
        for (DeviceInfo& info : snapshot) {
            info.label.clear(); // section 3 rule 1: never fabricate a name
        }
    }
    return snapshot;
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
    calls_.push_back(FakeCaptureCall{FakeCaptureCallKind::StartRecording, open_config_.device_id});
    if (!recording_supported_) {
        auto done = std::move(on_done);
        (void)completions_->post(runtime::CompletionPriority::Visible, [done]() mutable {
            done(std::unexpected(
                CaptureError{CaptureErrorKind::UnsupportedFormat, "recording unsupported"}));
        });
        return false;
    }
    recording_ = true;
    recording_started_at_ = clock_->now_seconds();
    recording_done_ = std::move(on_done);
    return true;
}

void FakeCaptureDevice::stop_recording() {
    calls_.push_back(FakeCaptureCall{FakeCaptureCallKind::StopRecording, open_config_.device_id});
    if (!recording_) {
        return;
    }
    recording_ = false;
    RecordingResult result;
    result.duration_ms =
        static_cast<std::uint64_t>((clock_->now_seconds() - recording_started_at_) * 1000.0);
    result.bytes = frames_delivered_ * 1024;
    result.stop_reason = "stop";
    if (recording_done_.has_value()) {
        auto done = std::move(*recording_done_);
        recording_done_.reset();
        (void)completions_->post(runtime::CompletionPriority::Visible,
                                 [done, copy = result]() mutable { done(std::move(copy)); });
    }
}

std::optional<CaptureEvent> FakeCaptureDevice::poll_event() {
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
