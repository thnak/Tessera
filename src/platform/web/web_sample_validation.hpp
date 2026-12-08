// SPDX-License-Identifier: MIT

#pragma once

#include "web_host.hpp"

// Validation of the numbers the host page hands the `extern "C"` exports (issue #1499). The page
// is untrusted input like any other: a flattened DOM event can carry NaN, an infinity or a value
// far outside any real canvas, and each of those would otherwise reach hit-testing transforms, the
// wheel accumulator or `AppHost::resize`. The native back ends read their values from an OS that
// already normalized them; the web export is the one producer that needs the check, so it lives
// here as plain C++ the host unit tests exercise without Emscripten.

namespace tessera::hal::web {

// Canvas-relative CSS pixels: the largest canvas the web target supports is 8192 CSS px
// (`kWebMaxSurfaceDimension`), so this bound leaves ample room for an off-canvas point from a
// capture drag while refusing the 1e38 values that turn every transform into garbage.
inline constexpr float kMaxPointerCoordinate = 65536.0F;

// Wheel deltas are CSS pixels (one notch is 100) or notches; a single event larger than this many
// pixels is not a wheel movement.
inline constexpr float kMaxWheelDelta = 1.0e7F;

// `Event.timeStamp` and `performance.now()` count milliseconds since the page loaded. A page open
// for 31 years is not one of ours; accepting larger values would poison the animation clock.
inline constexpr double kMaxTimestampMilliseconds = 1.0e12;

// The canvas the app host accepts (`AppHost::resize`: 1..65535 logical pixels per axis, a scale of
// at most 8). A value outside this range throws at the app boundary, so the export drops the
// resize instead of forwarding a request the host must refuse.
inline constexpr float kMinSurfaceExtent = 1.0F;
inline constexpr float kMaxSurfaceExtent = 65535.0F;
inline constexpr float kMaxDevicePixelRatio = 8.0F;

// True when the timestamp is finite, non-negative and within `kMaxTimestampMilliseconds`.
[[nodiscard]] bool valid_timestamp(double milliseconds) noexcept;

// True when every value is finite and inside its documented range. The caller drops the sample
// otherwise: a bad pointer position is not a pointer position, and no partial event is queued.
[[nodiscard]] bool valid_pointer_sample(const DomPointerSample& sample) noexcept;
[[nodiscard]] bool valid_wheel_sample(const DomWheelSample& sample) noexcept;
[[nodiscard]] bool valid_surface_metrics(const WebSurfaceMetrics& metrics) noexcept;

} // namespace tessera::hal::web
