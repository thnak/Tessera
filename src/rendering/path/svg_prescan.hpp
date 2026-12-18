// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/path/svg_loader.hpp"

#include <cstdint>
#include <expected>
#include <span>

namespace tessera::rendering::path {

// Conservative tag/reference pre-scan of an SVG document. It runs before ThorVG sees the bytes so a
// rejected asset (text, images, conic gradients, filters, `use`, external references, ...) is
// rejected for a documented, testable reason rather than by loader behavior. Contains no ThorVG
// code.
//
// It also enforces the element-nesting budget before the bytes reach ThorVG: the loader and its
// accessor recurse once per nesting level, so a document nested deeper than `max_depth` would
// overflow the stack before the decode walk could apply the same budget. Nesting counts every
// open element (the root `<svg>` is depth 1), so the check is conservative: a document whose
// non-drawing metadata nests past the budget is rejected too.
[[nodiscard]] std::expected<void, SvgError>
scan_unsupported_svg(std::span<const std::uint8_t> bytes, std::uint32_t max_depth);

} // namespace tessera::rendering::path
