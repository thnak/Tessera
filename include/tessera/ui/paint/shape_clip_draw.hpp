// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/gpu/clip_records.hpp"

#include <vector>

namespace tessera::ui::paint {

// One resolved `clip-path` basic shape in device pixels (ADR-068, issue #615): the clip
// record the renderer and the CPU reference both read, plus the owned polygon vertices its
// `Polygon` kind names (empty for every other kind). Owned because the paint cache keeps it
// across frames; `first_vertex` is assigned by the renderer's table and ignored here.
struct ShapeClipDraw {
    rendering::gpu::clip::ClipRecord record;
    std::vector<rendering::gpu::clip::ClipVertex> vertices;
};

} // namespace tessera::ui::paint
