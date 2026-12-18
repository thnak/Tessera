// SPDX-License-Identifier: MIT
//
// The capture back-end seam (docs/design/compute-dataflow.md section 4.1 `Source`; the
// `FakeCaptureDevice` spec in docs/specs/media-capture-v1.md section 11). This is the *only*
// place a platform source plugs in: Media Foundation, V4L2/PipeWire, Camera2 - or the fake in
// `capture_fake.hpp`. No vendor type appears here, exactly as `permission.hpp` is the whole
// platform boundary for permissions and `live_transport.hpp` is for live data.
//
// Contract every back end keeps (mirrors the PermissionBackend contract):
//   1. `start()` returns at once. Frames arrive through `FrameSink` on the back end's own
//      thread (a real back end: the OS callback thread; the fake: the pipeline thread that polls
//      it). The sink must not block - it hands the frame to a bounded ring.
//   2. `stop()` is cooperative and idempotent. After it returns, the back end delivers no more
//      frames and holds no thread of its own (or has joined the one it started).
//   3. Completion of a long operation (open, still capture) is a value posted through the
//      injected `CompletionQueue`, never a throw across threads (ADR-025) and never inline on the
//      caller's stack.
//   4. Cancellation is honoured loosely: a cancelled call may complete with `cancelled` or not
//      complete at all, but never completes after the pipeline has closed (media-capture-v1
//      contract test 12).
//   5. A device list is a snapshot. `list_devices` returns a fresh vector each call; a later
//      hot-plug never mutates a list already handed out (media-capture-v1 section 3 rule 2).
//
// Split from `capture_pipeline.hpp` so the header stays small and a stage implementer who only
// needs the value types does not pay for the service interface.

#pragma once

#include "tessera/appfw/capture_types.hpp"
#include "tessera/runtime/async.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::appfw {

class FramePool;

// What an open request asks for. `rotation` is the display rotation the pipeline has applied
// (media-capture-v1 section 4): a change re-applies it without reopening the session, which is
// why a rotation update is a command, not a reopen.
struct CaptureOpenConfig {
    std::string device_id;
    int width = 0;
    int height = 0;
    int fps = 30;
    std::uint32_t format = kFormatRgba8;
    std::uint32_t rotation = 0;
    bool mirror = false; // preview mirror (front camera); capture stays unmirrored by default
    // Appended: camera is the default so every existing aggregate keeps its meaning. A microphone
    // session has no video frames (the microphone stream is samples + metering, spec section 6).
    CaptureDeviceKind kind = CaptureDeviceKind::Camera;

    [[nodiscard]] friend bool operator==(const CaptureOpenConfig&,
                                         const CaptureOpenConfig&) = default;
};

// The outcome of a still capture (media-capture-v1 section 5), simplified to the CPU path: the
// bytes are the encoded still (the fake writes its pattern; a real back end writes JPEG). The
// storage-scope path rule lives in the storage module - the service resolves the destination
// there and records it in `path`; the back end only produces bytes.
struct StillResult {
    // Appended storage-module scoped location chosen by the service (empty for a bare back end).
    std::string path;
    std::vector<std::uint8_t> bytes;
    int width = 0;
    int height = 0;
    std::uint32_t rotation = 0;

    [[nodiscard]] friend bool operator==(const StillResult&, const StillResult&) = default;
};

struct RecordingResult {
    std::uint64_t duration_ms = 0;
    std::uint64_t bytes = 0;
    // Why the recording stopped: "stop", "interrupted", "device_lost", "storage_full",
    // "backgrounded" (media-capture-v1 sections 7 and 9). A stop by any reason other than an
    // explicit stop() still resolves with the bytes written so far.
    std::string stop_reason;
    // Appended storage-module scoped location chosen by the service (section 7).
    std::string path;

    [[nodiscard]] friend bool operator==(const RecordingResult&, const RecordingResult&) = default;
};

// Recording request options (media-capture-v1 section 7). The container is MP4 (H.264 + AAC)
// for video and M4A for audio-only; a back end that cannot encode the pair reports
// `unsupported_format` at start. The destination is always chosen by the service - there is no
// caller-supplied path field.
inline constexpr std::string_view kRecordingContainerMp4 = "mp4";
inline constexpr std::string_view kRecordingContainerM4a = "m4a";

struct RecordingConfig {
    std::string container = std::string(kRecordingContainerMp4);
    bool include_video = true;
    bool include_audio = false;

    [[nodiscard]] friend bool operator==(const RecordingConfig&, const RecordingConfig&) = default;
};

// The frame sink the pipeline installs. `sequence` is the back end's own counter; the pipeline
// re-stamps capture time on arrival (design 4.4 rule 1). The sink returns false when the frame
// was dropped (ring full under DropNewest) so the back end can count it.
using FrameSink = std::function<bool(FrameMeta meta, std::span<const std::uint8_t> pixels)>;

// Normalized device events (media-capture-v1 section 9; os-events-v1.md section 2.6). These are
// values, never errors thrown across a thread boundary. `Resumed` tells the app the interruption
// ended (it decides whether to restart); `Backgrounded` reports a session released because the
// app left the foreground (section 8).
enum class CaptureEventKind : std::uint8_t {
    Interrupted,
    DeviceLost,
    DevicesChanged,
    Resumed,
    Backgrounded,
};

[[nodiscard]] constexpr std::string_view capture_event_kind_name(CaptureEventKind kind) noexcept {
    switch (kind) {
    case CaptureEventKind::Interrupted:
        return "interrupted";
    case CaptureEventKind::DeviceLost:
        return "device_lost";
    case CaptureEventKind::DevicesChanged:
        return "devices_changed";
    case CaptureEventKind::Resumed:
        return "resumed";
    case CaptureEventKind::Backgrounded:
        return "backgrounded";
    }
    return "unknown";
}

struct CaptureEvent {
    CaptureEventKind kind = CaptureEventKind::Interrupted;
    // The device the event applies to; empty for a device-list change that is not tied to one
    // session.
    std::string device_id;

    [[nodiscard]] friend bool operator==(const CaptureEvent&, const CaptureEvent&) = default;
};

class CaptureBackend {
public:
    CaptureBackend() = default;
    CaptureBackend(const CaptureBackend&) = delete;
    CaptureBackend& operator=(const CaptureBackend&) = delete;
    virtual ~CaptureBackend() = default;

    [[nodiscard]] virtual std::string_view name() const noexcept = 0;

    // Snapshot enumeration (media-capture-v1 section 3). Never prompts; an empty list is not an
    // error. Labels may be empty before permission - the back end reports what it has and never
    // fabricates a name. `with_labels` is the caller's permission state: false means "strip the
    // labels", which the pipeline turns on from PermissionService::status().
    [[nodiscard]] virtual std::expected<std::vector<DeviceInfo>, CaptureError>
    list_devices(bool with_labels) = 0;

    // Kind-filtered enumeration (spec section 3). A back end that keeps one flat list gets the
    // filtering default; one that enumerates per subsystem (V4L2 vs PipeWire/AAudio) overrides it
    // and records one call per kind.
    [[nodiscard]] virtual std::expected<std::vector<DeviceInfo>, CaptureError>
    list_devices(CaptureDeviceKind kind, bool with_labels) {
        auto all = list_devices(with_labels);
        if (!all.has_value()) {
            return all;
        }
        std::erase_if(*all, [kind](const DeviceInfo& info) { return info.kind != kind; });
        return all;
    }

    // Opens the device. Returns at once; the outcome arrives through `on_done` posted on the
    // completion queue. False means the back end refused synchronously (unsupported format is
    // reported as an error value through `on_done`, not here - a refusal at start, never after
    // minutes of capture, is media-capture-v1 section 7's rule for recording and the same rule
    // applied to open).
    virtual bool start(const CaptureOpenConfig& config, FrameSink sink,
                       std::function<void(CaptureEvent)> on_event,
                       std::function<void(std::expected<void, CaptureError>)> on_done) = 0;

    // Cooperative stop. Idempotent; after it returns no frame is delivered and no completion
    // fires. Joins the back end's own capture thread if it started one, but is called from the
    // pipeline thread, never from the back end's own callback.
    virtual void stop() = 0;

    // One still capture. Busy (a second concurrent call) is `busy` (media-capture-v1 section 5).
    virtual void
    capture_still(std::function<void(std::expected<StillResult, CaptureError>)> on_done) = 0;

    // Recording. `unsupported_format` is reported at start. `on_done` fires exactly once, at stop
    // (explicit, interrupted, device lost or storage full), with the result so far.
    virtual bool
    start_recording(std::function<void(std::expected<RecordingResult, CaptureError>)> on_done) = 0;
    // The option-aware recording entry (spec section 7). A back end that ignores containers may
    // inherit this forwarding default; one that maps a native encoder overrides it.
    virtual bool
    start_recording(const RecordingConfig& config,
                    std::function<void(std::expected<RecordingResult, CaptureError>)> on_done) {
        (void)config;
        return start_recording(std::move(on_done));
    }
    virtual void stop_recording() = 0;
    // True when the back end can encode this recording pair (container + media). Checked before
    // start, so `unsupported_format` is a refusal at start and never after minutes of capture
    // (spec section 7).
    [[nodiscard]] virtual bool supports_recording(const RecordingConfig& config) const noexcept {
        (void)config;
        return supports_recording();
    }
    // Re-applies the display rotation for the open session without reopening it (spec section 4).
    virtual void set_rotation(std::uint32_t rotation) noexcept {
        (void)rotation;
    }

    // Level metering (media-capture-v1 section 6): normalized peak/RMS in [0,1], coalesced to
    // the newest value. A silent device reports 0, not an error.
    [[nodiscard]] virtual double mic_level() const noexcept {
        return 0.0;
    }
    [[nodiscard]] virtual bool supports_recording() const noexcept {
        return false;
    }
    [[nodiscard]] virtual bool streaming() const noexcept {
        return false;
    }

    // The fake scripts these; a real back end reports the OS state. The pipeline polls them
    // between frames rather than taking a callback, because a poll is what a deterministic test
    // can advance by hand.
    [[nodiscard]] virtual std::optional<CaptureEvent> poll_event() {
        return std::nullopt;
    }

    // Poll-style frame source: produce the next frame into `out` and push it through the
    // installed sink. The fake implements it (a test advances the clock and polls); a real
    // callback back end returns nullopt and pushes from its OS thread instead. Either way the
    // sink is the one ingress, so ring accounting is identical on both paths.
    [[nodiscard]] virtual std::optional<FrameMeta> poll_frame(std::span<std::uint8_t> out) {
        (void)out;
        return std::nullopt;
    }
};

} // namespace tessera::appfw
