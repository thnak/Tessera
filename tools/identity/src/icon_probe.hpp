// SPDX-License-Identifier: MIT

#pragma once

#include <cstdint>
#include <string>
#include <string_view>

// Cheap header-level probes of the icon files: the SVG root's size (to enforce a 1:1 aspect before
// any rasterizer runs) and a PNG's IHDR (to check an override's size without decoding pixels).
namespace tessera::identity {

struct SvgProbe {
    bool ok = false;
    std::string why; // when !ok
    double width = 0.0;
    double height = 0.0;
    // True within 0.5%: a viewBox of 0 0 24 24.01 is a square drawn by a human.
    [[nodiscard]] bool square() const noexcept;
    [[nodiscard]] std::string describe() const; // "64 x 48"
};

// Reads `viewBox` of the root `<svg>` element, else its `width` and `height` (unitless or px).
[[nodiscard]] SvgProbe probe_svg(std::string_view text);

struct PngProbe {
    bool ok = false;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
};

[[nodiscard]] PngProbe probe_png(std::string_view bytes) noexcept;

} // namespace tessera::identity
