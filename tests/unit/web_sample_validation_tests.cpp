// SPDX-License-Identifier: MIT

// Issue #1499: the numbers the host page hands the `extern "C"` exports are untrusted input. The
// export validates every float before it becomes a sample, so a NaN, an infinity or a value no
// canvas could have is dropped rather than forwarded into hit-testing, the wheel accumulator or
// `AppHost::resize`.

#include "tessera/testing/err_stream.hpp"
#include "web_sample_validation.hpp"

#include <limits>

namespace {

using namespace tessera::hal::web;

int g_failures = 0;

void expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "web_sample_validation: " << message << "\n";
        ++g_failures;
    }
}

DomPointerSample pointer_at(float x, float y) {
    DomPointerSample sample;
    sample.x = x;
    sample.y = y;
    return sample;
}

DomWheelSample wheel_at(float x, float y, float dx, float dy) {
    DomWheelSample sample;
    sample.x = x;
    sample.y = y;
    sample.delta_x = dx;
    sample.delta_y = dy;
    return sample;
}

} // namespace

int main() {
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float inf = std::numeric_limits<float>::infinity();
    const double dnan = std::numeric_limits<double>::quiet_NaN();
    const double dinf = std::numeric_limits<double>::infinity();
    const float huge = 1.0e38F;

    // Pointer samples.
    expect(valid_pointer_sample(pointer_at(0.0F, 0.0F)), "the canvas origin is valid");
    expect(valid_pointer_sample(pointer_at(320.5F, 240.25F)), "a normal point is valid");
    expect(valid_pointer_sample(pointer_at(-5000.0F, 5000.0F)),
           "a captured drag may leave the canvas, still within the bound");
    expect(valid_pointer_sample(pointer_at(-kMaxPointerCoordinate, kMaxPointerCoordinate)),
           "the coordinate bound itself is inclusive");
    expect(!valid_pointer_sample(pointer_at(nan, 0.0F)), "a NaN x is rejected");
    expect(!valid_pointer_sample(pointer_at(0.0F, inf)), "an infinite y is rejected");
    expect(!valid_pointer_sample(pointer_at(-inf, 0.0F)), "a negative infinity is rejected");
    expect(!valid_pointer_sample(pointer_at(huge, 0.0F)), "a huge x is rejected");
    expect(!valid_pointer_sample(pointer_at(0.0F, -huge)), "a huge negative y is rejected");
    expect(!valid_pointer_sample(pointer_at(kMaxPointerCoordinate + 1.0F, 0.0F)),
           "just past the coordinate bound is rejected");

    DomPointerSample pressure = pointer_at(1.0F, 1.0F);
    pressure.pressure = nan;
    expect(!valid_pointer_sample(pressure), "a NaN pressure is rejected");
    pressure.pressure = inf;
    expect(!valid_pointer_sample(pressure), "an infinite pressure is rejected");
    pressure.pressure = 1.7F;
    expect(valid_pointer_sample(pressure),
           "a finite out-of-range pressure is valid here: the translator clamps it");
    pressure.pressure = -3.0F;
    expect(valid_pointer_sample(pressure), "a finite negative pressure is clamped downstream");

    DomPointerSample stamp = pointer_at(1.0F, 1.0F);
    stamp.timestamp_ms = dnan;
    expect(!valid_pointer_sample(stamp), "a NaN timestamp is rejected");
    stamp.timestamp_ms = dinf;
    expect(!valid_pointer_sample(stamp), "an infinite timestamp is rejected");
    stamp.timestamp_ms = -1.0;
    expect(!valid_pointer_sample(stamp), "a negative timestamp is rejected");
    stamp.timestamp_ms = 0.0;
    expect(valid_pointer_sample(stamp), "the page-load instant is valid");
    stamp.timestamp_ms = 1.0e13;
    expect(!valid_pointer_sample(stamp), "a timestamp past the documented bound is rejected");
    stamp.timestamp_ms = kMaxTimestampMilliseconds;
    expect(valid_pointer_sample(stamp), "the timestamp bound itself is inclusive");
    stamp.timestamp_ms = 1500.0;
    expect(valid_pointer_sample(stamp), "a normal page timestamp is valid");

    // Wheel samples.
    expect(valid_wheel_sample(wheel_at(10.0F, 20.0F, -50.0F, 100.0F)),
           "a normal wheel notch is valid");
    expect(valid_wheel_sample(wheel_at(0.0F, 0.0F, 0.0F, 0.0F)), "a zero delta is valid");
    expect(!valid_wheel_sample(wheel_at(nan, 0.0F, 0.0F, 100.0F)), "a NaN wheel x is rejected");
    expect(!valid_wheel_sample(wheel_at(0.0F, inf, 0.0F, 100.0F)),
           "an infinite wheel y is rejected");
    expect(!valid_wheel_sample(wheel_at(0.0F, 0.0F, nan, 0.0F)), "a NaN dx is rejected");
    expect(!valid_wheel_sample(wheel_at(0.0F, 0.0F, 0.0F, inf)), "an infinite dy is rejected");
    expect(!valid_wheel_sample(wheel_at(0.0F, 0.0F, 0.0F, huge)), "a huge delta is rejected");
    expect(!valid_wheel_sample(wheel_at(huge, 0.0F, 0.0F, 0.0F)),
           "a wheel origin is held to the pointer bound");
    DomWheelSample wheel_stamp = wheel_at(0.0F, 0.0F, 0.0F, 100.0F);
    wheel_stamp.timestamp_ms = dnan;
    expect(!valid_wheel_sample(wheel_stamp), "a NaN wheel timestamp is rejected");

    // Surface metrics: the `AppHost::resize` bounds, not a clamp.
    expect(valid_surface_metrics({800.0F, 600.0F, 1.0F}), "a normal canvas is valid");
    expect(valid_surface_metrics({kMinSurfaceExtent, kMaxSurfaceExtent, kMaxDevicePixelRatio}),
           "the documented bounds are inclusive");
    expect(!valid_surface_metrics({nan, 600.0F, 1.0F}), "a NaN width is rejected");
    expect(!valid_surface_metrics({800.0F, inf, 1.0F}), "an infinite height is rejected");
    expect(!valid_surface_metrics({0.0F, 600.0F, 1.0F}), "a zero width is rejected");
    expect(!valid_surface_metrics({-1.0F, 600.0F, 1.0F}), "a negative width is rejected");
    expect(!valid_surface_metrics({70000.0F, 600.0F, 1.0F}), "a width past 65535 is rejected");
    expect(!valid_surface_metrics({800.0F, 600.0F, 0.0F}), "a zero scale is rejected");
    expect(!valid_surface_metrics({800.0F, 600.0F, -2.0F}), "a negative scale is rejected");
    expect(!valid_surface_metrics({800.0F, 600.0F, nan}), "a NaN scale is rejected");
    expect(!valid_surface_metrics({800.0F, 600.0F, inf}), "an infinite scale is rejected");
    expect(!valid_surface_metrics({800.0F, 600.0F, 9.0F}), "a scale past 8 is rejected");

    expect(valid_timestamp(0.0), "timestamp of zero is valid");
    expect(!valid_timestamp(-0.5), "a timestamp just below zero is invalid");

    if (g_failures == 0) {
        tessera::testing::out() << "web_sample_validation: ok\n";
    }
    return g_failures == 0 ? 0 : 1;
}
