// SPDX-License-Identifier: MIT

#include "web_sample_validation.hpp"

#include <cmath>

namespace tessera::hal::web {
namespace {

bool in_coordinate_range(float value) noexcept {
    return std::isfinite(value) && value >= -kMaxPointerCoordinate &&
           value <= kMaxPointerCoordinate;
}

bool in_delta_range(float value) noexcept {
    return std::isfinite(value) && value >= -kMaxWheelDelta && value <= kMaxWheelDelta;
}

bool in_extent_range(float value) noexcept {
    return std::isfinite(value) && value >= kMinSurfaceExtent && value <= kMaxSurfaceExtent;
}

} // namespace

bool valid_timestamp(double milliseconds) noexcept {
    return std::isfinite(milliseconds) && milliseconds >= 0.0 &&
           milliseconds <= kMaxTimestampMilliseconds;
}

bool valid_pointer_sample(const DomPointerSample& sample) noexcept {
    return in_coordinate_range(sample.x) && in_coordinate_range(sample.y) &&
           std::isfinite(sample.pressure) && valid_timestamp(sample.timestamp_ms);
}

bool valid_wheel_sample(const DomWheelSample& sample) noexcept {
    return in_coordinate_range(sample.x) && in_coordinate_range(sample.y) &&
           in_delta_range(sample.delta_x) && in_delta_range(sample.delta_y) &&
           valid_timestamp(sample.timestamp_ms);
}

bool valid_surface_metrics(const WebSurfaceMetrics& metrics) noexcept {
    return in_extent_range(metrics.width) && in_extent_range(metrics.height) &&
           std::isfinite(metrics.device_pixel_ratio) && metrics.device_pixel_ratio > 0.0F &&
           metrics.device_pixel_ratio <= kMaxDevicePixelRatio;
}

} // namespace tessera::hal::web
