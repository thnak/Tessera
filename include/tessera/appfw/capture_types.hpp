// SPDX-License-Identifier: MIT
//
// The capture data-plane value types (docs/design/compute-dataflow.md section 4, sections 6.1/6.2;
// docs/specs/media-capture-v1.md sections 3, 9). These are the small POD values that cross the
// service seam: a frame header, a device entry, the state/metrics records the UI observes, and the
// error vocabulary. Frames themselves never go through an observable (design section 6.1); they
// travel as leases over the pool in capture_pool.hpp.
//
// The names follow media-capture-v1 section 9 (`CaptureError` codes) and section 3
// (`DeviceInfo`). This header is the S1-seam-local copy: when the S1 primitives land, the ring and
// publisher types move, but these value shapes stay.

#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace tessera::appfw {

// --- errors (media-capture-v1 section 9) -------------------------------------------------------

enum class CaptureErrorKind : std::uint8_t {
    PermissionDenied,
    DeviceNotFound,
    DeviceLost,
    DeviceBusy,
    UnsupportedFormat,
    StorageFull,
    Busy,
    Cancelled,
    // The pipeline's own refusals: a full command queue, a full pool, a bad argument. Kept distinct
    // from the spec's platform codes so a caller can tell "the device said no" from "we were full".
    QueueFull,
    InvalidArgument,
    StageFailed,
    InvalidState,
    // The pipeline's declared `HeavyBudget` refused a pool lease (docs/specs/heavy-memory-v1.md
    // section 4.3). Appended after `InvalidState` so existing enumerator values never renumber;
    // the pipeline lands this code in `error()` exactly like `QueueFull`.
    BudgetExceeded,
};

[[nodiscard]] constexpr std::string_view capture_error_name(CaptureErrorKind kind) noexcept {
    switch (kind) {
    case CaptureErrorKind::PermissionDenied:
        return "permission_denied";
    case CaptureErrorKind::DeviceNotFound:
        return "device_not_found";
    case CaptureErrorKind::DeviceLost:
        return "device_lost";
    case CaptureErrorKind::DeviceBusy:
        return "device_busy";
    case CaptureErrorKind::UnsupportedFormat:
        return "unsupported_format";
    case CaptureErrorKind::StorageFull:
        return "storage_full";
    case CaptureErrorKind::Busy:
        return "busy";
    case CaptureErrorKind::Cancelled:
        return "cancelled";
    case CaptureErrorKind::QueueFull:
        return "queue_full";
    case CaptureErrorKind::InvalidArgument:
        return "invalid_argument";
    case CaptureErrorKind::StageFailed:
        return "stage_failed";
    case CaptureErrorKind::InvalidState:
        return "invalid_state";
    case CaptureErrorKind::BudgetExceeded:
        return "budget_exceeded";
    }
    return "unknown";
}

struct CaptureError {
    CaptureErrorKind kind = CaptureErrorKind::InvalidState;
    // Stable, non-localised token; never a path or user data (permissions-v1 section 10 rule 10).
    std::string detail;

    [[nodiscard]] friend bool operator==(const CaptureError&, const CaptureError&) = default;
};

// --- devices (media-capture-v1 section 3) ------------------------------------------------------

// The closed capture device set (spec section 3): one camera or one microphone per session. The
// kind is part of the device identity, so a camera and a microphone never share an id namespace
// and the permission gate knows which permission (`camera` or `microphone`) an operation needs.
enum class CaptureDeviceKind : std::uint8_t {
    Camera,
    Microphone,
};

[[nodiscard]] constexpr std::string_view capture_device_kind_name(CaptureDeviceKind kind) noexcept {
    switch (kind) {
    case CaptureDeviceKind::Camera:
        return "camera";
    case CaptureDeviceKind::Microphone:
        return "microphone";
    }
    return "unknown";
}

enum class Facing : std::uint8_t {
    Front,
    Back,
    External,
    Unknown,
};

[[nodiscard]] constexpr std::string_view facing_name(Facing facing) noexcept {
    switch (facing) {
    case Facing::Front:
        return "front";
    case Facing::Back:
        return "back";
    case Facing::External:
        return "external";
    case Facing::Unknown:
        return "unknown";
    }
    return "unknown";
}

struct DeviceInfo {
    std::string id;
    std::string label;
    Facing facing = Facing::Unknown;
    bool is_default = false;
    // Appended so existing aggregate initialisers keep their meaning; microphones report Unknown
    // facing.
    CaptureDeviceKind kind = CaptureDeviceKind::Camera;

    [[nodiscard]] friend bool operator==(const DeviceInfo&, const DeviceInfo&) = default;
};

// --- frames (design section 4.4, simplified to Clock seconds) ----------------------------------

// Pixel formats the CPU path speaks. A platform back end maps its native format onto one of these;
// a format it cannot map is unsupported_format at open, never mid-stream (media-capture section 7).
inline constexpr std::uint32_t kFormatRgba8 = 1;
inline constexpr std::uint32_t kFormatGray8 = 2;
inline constexpr std::uint32_t kFormatRgb8 = 3;

// Frame flags (design 4.4's `flags` word, reduced to the one bit this slice honours).
inline constexpr std::uint32_t kFrameMirrored = 1U;

struct FrameMeta {
    std::uint64_t sequence = 0;
    double capture_t = 0.0; // Clock seconds (design 4.4; nanoseconds there, seconds here)
    int width = 0;
    int height = 0;
    std::uint32_t format = kFormatRgba8;
    std::uint32_t rotation = 0; // degrees, clockwise, multiples of 90
    std::uint32_t flags = 0;    // kFrameMirrored: preview-mirrored (media-capture-v1 section 4)

    [[nodiscard]] friend bool operator==(const FrameMeta&, const FrameMeta&) = default;
};

// --- state and metrics observables (design sections 6.1, 6.2; media-capture section 9) ---------

enum class CaptureStateKind : std::uint8_t {
    Idle,
    Opening,
    Ready,
    Recording,
    Interrupted,
    DeviceLost,
    StageFailed,
    NeedsPermission,
    Denied,
    DeniedPermanently,
    Restricted,
    Closed,
};

[[nodiscard]] constexpr std::string_view capture_state_name(CaptureStateKind kind) noexcept {
    switch (kind) {
    case CaptureStateKind::Idle:
        return "idle";
    case CaptureStateKind::Opening:
        return "opening";
    case CaptureStateKind::Ready:
        return "ready";
    case CaptureStateKind::Recording:
        return "recording";
    case CaptureStateKind::Interrupted:
        return "interrupted";
    case CaptureStateKind::DeviceLost:
        return "device_lost";
    case CaptureStateKind::StageFailed:
        return "stage_failed";
    case CaptureStateKind::NeedsPermission:
        return "needs_permission";
    case CaptureStateKind::Denied:
        return "denied";
    case CaptureStateKind::DeniedPermanently:
        return "denied_permanently";
    case CaptureStateKind::Restricted:
        return "restricted";
    case CaptureStateKind::Closed:
        return "closed";
    }
    return "unknown";
}

// The state observable's value: a kind plus the human-readable companions a TSX page shows
// (design section 6.1: `{state, error, device}`). `error` is empty while healthy.
struct CaptureState {
    CaptureStateKind kind = CaptureStateKind::Idle;
    std::string error;
    std::string device;

    [[nodiscard]] friend bool operator==(const CaptureState&, const CaptureState&) = default;
};

enum class StageKind : std::uint8_t {
    Cpu,
    Rhi,
    User,
};

[[nodiscard]] constexpr std::string_view stage_kind_name(StageKind kind) noexcept {
    switch (kind) {
    case StageKind::Cpu:
        return "cpu";
    case StageKind::Rhi:
        return "rhi";
    case StageKind::User:
        return "user";
    }
    return "cpu";
}

struct CaptureMetrics {
    double fps = 0.0;
    double latency_ms = 0.0;
    std::uint64_t frames_in = 0;
    std::uint64_t frames_out = 0;
    std::uint64_t dropped = 0;
    StageKind stage = StageKind::Cpu;

    [[nodiscard]] friend bool operator==(const CaptureMetrics&, const CaptureMetrics&) = default;
};

} // namespace tessera::appfw
