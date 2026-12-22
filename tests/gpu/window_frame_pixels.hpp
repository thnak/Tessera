// SPDX-License-Identifier: MIT
//
// Reads single pixels of a window's captured frame target at points given in CSS pixels, so a
// window test holds on a display at any scale.

#pragma once

#include "tessera/app/window.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace tessera::testing {

// The frame's pixel at a point in CSS pixels. The frame target is in physical pixels, so a display
// at 150% puts the point 1.5 times further in.
inline std::array<std::uint8_t, 4> pixel_at(app::WindowHost& host, const app::CapturedFrame& frame,
                                            float x, float y) {
    const float scale = host.host().dpi_scale();
    const auto column = std::min(static_cast<std::uint32_t>(x * scale), frame.width - 1U);
    const auto row = std::min(static_cast<std::uint32_t>(y * scale), frame.height - 1U);
    const std::size_t index = (static_cast<std::size_t>(row) * frame.width + column) * 4U;
    return {frame.rgba[index], frame.rgba[index + 1], frame.rgba[index + 2], frame.rgba[index + 3]};
}

// The centre of the window, where a reveal starts. The window is the one the platform made, not the
// one asked for (Windows widens a tiny window to its minimum), and not the frame target: an
// oversized swapchain (vulkan_present_scaling.hpp) makes that larger than the window, with the
// scene in its top-left corner.
inline std::array<std::uint8_t, 4> center_pixel(app::WindowHost& host,
                                                const app::CapturedFrame& frame) {
    return pixel_at(host, frame, host.host().width() * 0.5f, host.host().height() * 0.5f);
}

inline std::array<std::uint8_t, 4> corner_pixel(app::WindowHost& host,
                                                const app::CapturedFrame& frame) {
    return pixel_at(host, frame, 2.0f, 2.0f);
}

// The two points left and right of the window's centre, `distance` CSS pixels away.
inline std::array<std::array<std::uint8_t, 4>, 2>
beside_center(app::WindowHost& host, const app::CapturedFrame& frame, float distance) {
    const float x = host.host().width() * 0.5f;
    const float y = host.host().height() * 0.5f;
    return {pixel_at(host, frame, x - distance, y), pixel_at(host, frame, x + distance, y)};
}

// `rrggbbaa` in the frame's own channel order, for a failure message.
inline std::string hex_color(std::array<std::uint8_t, 4> pixel) {
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out;
    for (std::size_t i = 0; i < pixel.size(); ++i) {
        out.push_back(kHex[pixel[i] >> 4]);
        out.push_back(kHex[pixel[i] & 0x0f]);
    }
    return out;
}

} // namespace tessera::testing
