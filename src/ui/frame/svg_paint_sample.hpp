// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/frame_interpolation.hpp"
#include "tessera/ui/style/syntax/parser.hpp"

#include <memory>
#include <vector>

// Capture and between-tick blending of the SVG presentation properties (issue #1322), split from
// interpolation.cpp for the source-size budget. The values ride as CSS text because paint reads
// each one from the same computed-style lookup a static declaration uses.
namespace tessera::ui::frame {

// The SVG declarations among `declarations`, or null when none is present.
[[nodiscard]] std::shared_ptr<const SvgPaintSample>
capture_svg_paint(const std::vector<style::Declaration>& declarations);

// The text between two ticks. `source` may be null (the first tick); `target` must not be.
[[nodiscard]] std::shared_ptr<const SvgPaintSample>
blend_svg_paint(const SvgPaintSample* source, const std::shared_ptr<const SvgPaintSample>& target,
                double fraction);

} // namespace tessera::ui::frame
