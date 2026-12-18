// SPDX-License-Identifier: MIT
//
// `FakeCaptureDevice`: the scripted back end of docs/specs/media-capture-v1.md section 11 - "the
// studio preview and a headless run use it as their only device", and the CI contract suite
// (section 12) passes against it. It implements the same `CaptureBackend` seam a real Media
// Foundation or V4L2 source implements, so the pipeline cannot tell them apart.
//
// **Determinism.** The fake never reads a wall clock, a file outside the repo or a real device.
// Frame pacing is an injected `Clock`: a test advances a `ManualClock` by hand and the pipeline's
// `step_once()` polls `next_frame()`. The pattern bytes are generated (a gradient/checker keyed by
// sequence and coordinates), never recordedcaptured - the same sequence always yields the same
// bytes, which is what a golden or a byte-exact contract assertion needs.
//
// ** scripting.** Every outcome in media-capture-v1 section 9 is reachable with data alone:
//   * a device list (`set_devices`), including the empty list (contract test 1);
//   * labels stripped before permission (`list_devices(false)` - rule 1 of section 3);
//   * an interruption at frame N and a device loss at frame M (`script_interruption_at`,
//     `script_device_loss_at`);
//   * a hot-plug (`script_devices_changed` after `add_device`) - `devices_changed` fires once per
//     call and the earlier snapshot list is unchanged (contract test 2);
//   * an unsupported recording format (`set_recording_supported(false)` - contract test 8);
//   * a silent then sounding microphone (`set_mic_level` - contract test 6).
//
// Every call is recorded in `calls()` in order, so a test asserts *the pipeline did not open
// hardware* (contract test 13: zero `start` calls under Denied) rather than hoping it did not.
//
// **Permission passthrough.** The fake does not prompt. The pipeline consults
// `PermissionService::status(Permission::Camera)` itself (`permission_service.hpp`); there is no
// permission state in the fake to disagree with the service's.
//
// **Threading.** The fake is driven single-threaded by polling (`next_frame`), mirroring how the
// pipeline thread drives a real callback source's ring. `start`/`stop` only record and flip
// `streaming_`; no thread is started here. That keeps CI deterministic (no wall clock, no sleeps)
// while the threaded path is exercised through the pipeline's own compute thread.

#pragma once

#include "tessera/appfw/capture_backend.hpp"
#include "tessera/runtime/async.hpp"
#include "tessera/runtime/clock.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::appfw {

enum class FakeCaptureCallKind : std::uint8_t {
    ListDevices,
    Start,
    Stop,
    CaptureStill,
    StartRecording,
    StopRecording,
};

struct FakeCaptureCall {
    FakeCaptureCallKind kind = FakeCaptureCallKind::ListDevices;
    std::string device_id;

    [[nodiscard]] friend bool operator==(const FakeCaptureCall&, const FakeCaptureCall&) = default;
};

struct FakeCaptureConfig {
    // Frames delivered per `poll_frame_size` clamp; the fake generates `width*height*4` RGBA
    // bytes per frame. 0 means "use the open config's dimensions".
    std::size_t frames_to_generate = 0;
    bool recording_supported = true;
};

class FakeCaptureDevice final : public CaptureBackend {
public:
    // `clock` is where frame timestamps come from; `completions` is where `start`'s outcome is
    // posted. Both borrowed, must outlive the fake.
    FakeCaptureDevice(runtime::Clock& clock, runtime::CompletionQueue& completions,
                      FakeCaptureConfig config = {});

    FakeCaptureDevice(const FakeCaptureDevice&) = delete;
    FakeCaptureDevice& operator=(const FakeCaptureDevice&) = delete;
    ~FakeCaptureDevice() override = default;

    // --- scripting -----------------------------------------------------------------------------

    void set_devices(std::vector<DeviceInfo> devices);
    void add_device(DeviceInfo device);
    void remove_device(std::string_view device_id);
    // Fire `devices_changed` on the next `poll_event()` (one event per scripted call).
    void script_devices_changed();
    // At sequence N (0-based frames delivered since start) the next poll reports an interruption
    // instead of a frame. `script_device_loss_at` similarly reports loss and stops streaming.
    void script_interruption_at(std::uint64_t sequence);
    void script_device_loss_at(std::uint64_t sequence);
    // Reports that the interruption ended on the next `poll_event()`.
    void script_resumed();
    // The back end finalizes an active recording on the next `poll_event()` with this stop reason
    // ("storage_full" for a full destination, or any other normalized reason).
    void script_recording_stop(std::string reason);
    void set_mic_level(double level) noexcept;
    void set_recording_supported(bool supported) noexcept;
    // Makes the next `start` fail with the given error (posted through on_done, never thrown).
    void fail_next_open(CaptureError error);
    // Makes the next `start_recording` fail with the given error (posted through on_done).
    void fail_next_recording(CaptureError error);
    // Delays `start`'s completion by this many seconds on the injected clock (0 = next drain).
    void set_open_delay_seconds(double seconds) noexcept;

    // --- driving -------------------------------------------------------------------------------

    // Produces the next frame into `out` (sequence-stamped, pattern-filled) and pushes it
    // through the installed sink. Returns nullopt when not streaming, when the script says
    // interruption/loss at this sequence, or when the session has ended. The pipeline calls
    // this once per step through `poll_frame` - the deterministic poll a real back end's
    // callback thread replaces.
    [[nodiscard]] std::optional<FrameMeta> next_frame(std::span<std::uint8_t> out);

    // --- observation ---------------------------------------------------------------------------

    [[nodiscard]] const std::vector<FakeCaptureCall>& calls() const noexcept {
        return calls_;
    }
    [[nodiscard]] std::size_t count_kind(FakeCaptureCallKind kind) const noexcept;
    [[nodiscard]] std::size_t start_count() const noexcept {
        return count_kind(FakeCaptureCallKind::Start);
    }
    [[nodiscard]] std::uint64_t frames_delivered() const noexcept {
        return frames_delivered_;
    }
    [[nodiscard]] bool streaming() const noexcept override {
        return streaming_;
    }
    [[nodiscard]] bool recording() const noexcept {
        return recording_;
    }
    [[nodiscard]] const CaptureOpenConfig& open_config() const noexcept {
        return open_config_;
    }

    // CaptureBackend.
    [[nodiscard]] std::string_view name() const noexcept override {
        return "fake-capture";
    }
    [[nodiscard]] std::expected<std::vector<DeviceInfo>, CaptureError>
    list_devices(bool with_labels) override;
    [[nodiscard]] std::expected<std::vector<DeviceInfo>, CaptureError>
    list_devices(CaptureDeviceKind kind, bool with_labels) override;
    bool start(const CaptureOpenConfig& config, FrameSink sink,
               std::function<void(CaptureEvent)> on_event,
               std::function<void(std::expected<void, CaptureError>)> on_done) override;
    void stop() override;
    void
    capture_still(std::function<void(std::expected<StillResult, CaptureError>)> on_done) override;
    bool start_recording(
        std::function<void(std::expected<RecordingResult, CaptureError>)> on_done) override;
    bool start_recording(
        const RecordingConfig& config,
        std::function<void(std::expected<RecordingResult, CaptureError>)> on_done) override;
    void stop_recording() override;
    [[nodiscard]] bool supports_recording() const noexcept override {
        return recording_supported_;
    }
    [[nodiscard]] bool supports_recording(const RecordingConfig& config) const noexcept override;
    void set_rotation(std::uint32_t rotation) noexcept override;
    [[nodiscard]] double mic_level() const noexcept override {
        return mic_level_;
    }
    [[nodiscard]] std::optional<CaptureEvent> poll_event() override;
    [[nodiscard]] std::optional<FrameMeta> poll_frame(std::span<std::uint8_t> out) override;

    // Test helpers: the size a frame of the current open config occupies.
    [[nodiscard]] std::size_t frame_bytes(const CaptureOpenConfig& config) const noexcept;

private:
    struct PendingOpen {
        std::function<void(std::expected<void, CaptureError>)> on_done;
        double due_seconds = 0.0;
        std::optional<CaptureError> error;
    };

    void finish_recording(std::string_view reason);
    [[nodiscard]] std::expected<std::vector<DeviceInfo>, CaptureError>
    list_devices_filter(std::optional<CaptureDeviceKind> kind, bool with_labels);

    runtime::Clock* clock_ = nullptr;
    runtime::CompletionQueue* completions_ = nullptr;
    std::vector<DeviceInfo> devices_;
    std::vector<FakeCaptureCall> calls_;
    std::vector<CaptureEvent> pending_events_;
    std::optional<PendingOpen> pending_open_;
    std::optional<CaptureError> next_open_error_;
    std::optional<CaptureError> next_recording_error_;
    CaptureOpenConfig open_config_;
    FrameSink sink_;
    std::function<void(CaptureEvent)> event_sink_;
    std::optional<std::uint64_t> interrupt_at_;
    std::optional<std::uint64_t> loss_at_;
    std::uint64_t sequence_ = 0;
    std::uint64_t frames_delivered_ = 0;
    double mic_level_ = 0.0;
    double open_delay_seconds_ = 0.0;
    bool recording_supported_ = true;
    bool streaming_ = false;
    bool recording_ = false;
    bool pending_recording_stop_ = false;
    std::string pending_recording_stop_reason_;
    double recording_started_at_ = 0.0;
    std::optional<std::function<void(std::expected<RecordingResult, CaptureError>)>>
        recording_done_;
};

} // namespace tessera::appfw
