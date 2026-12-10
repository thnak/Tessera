// SPDX-License-Identifier: MIT

#pragma once

#include <cstdint>
#include <expected>
#include <string>
#include <string_view>

namespace tessera::identity {

// True when this build can rasterize an SVG (the ThorVG-backed path seam is compiled in).
[[nodiscard]] bool render_available() noexcept;

// Renders the square SVG master to a `size` x `size` PNG through the engine's own vector path
// (rendering/path): the same loader and rasterizer the UI draws icons with, single-threaded, no
// clock and no system font, so the bytes are a pure function of the SVG and `size`. The error is a
// sentence for a diagnostic.
[[nodiscard]] std::expected<std::string, std::string> render_svg_png(std::string_view svg,
                                                                     std::uint32_t size);

} // namespace tessera::identity
