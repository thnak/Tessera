// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/rhi/types.hpp"
#include "tessera/ui/paint/image_draw.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <optional>
#include <string_view>

// CSS `object-fit` placement (issue #1311): where the decoded raster goes inside the content box
// and which part of the texture is sampled. A pure function of the box, the source extent and the
// mode, so it is unit-tested without a GPU and the sink's only job is to hand the two rects to the
// renderer's textured quad (`push_texture(rect, texture, uv, color)`).
//
// `box` and the returned `dest` are in the draw's pixel space; `uv` is a normalized sub-rectangle
// of the decoded texture (0..1 on both axes). A degenerate box or source (a zero side) is returned
// as "draw nothing".
namespace tessera::ui::paint {

namespace rhi = tessera::rendering::rhi;

struct ImagePlacement {
    rhi::Rect dest; // where the texture quad lands (a sub-rect of the box for `none`)
    rhi::Rect uv;   // the sampled sub-rectangle of the decoded texture
    bool visible = false;
};

// The CSS `object-fit` keyword -> the draw's fit, or nullopt for an unparsable value (the validator
// rejects such a value before it reaches the cascade, so this is "unknown, keep the payload's").
// `scale-down` is not a value the `Image fit=` prop accepts, but the property does: it is
// `min(contain, none)` -- the intrinsic size when it already fits, else `contain`. The caller
// resolves it against the box, so here it maps to `None` and the placement helper folds it.
[[nodiscard]] inline std::optional<ImageFit> parse_object_fit(std::string_view keyword) noexcept {
    if (keyword == "contain") {
        return ImageFit::Contain;
    }
    if (keyword == "cover") {
        return ImageFit::Cover;
    }
    if (keyword == "fill") {
        return ImageFit::Fill;
    }
    if (keyword == "none") {
        return ImageFit::None;
    }
    if (keyword == "scale-down") {
        return ImageFit::ScaleDown;
    }
    return std::nullopt;
}

// `source_width`/`source_height` are the decoded raster's pixel extent. `natural_scale` converts
// one source pixel to draw pixels for `ImageFit::None` (the decoded extent is at display x DPR, so
// a caller passes 1/device_scale to get CSS-pixel natural size); ignored by the other modes.
[[nodiscard]] inline ImagePlacement image_fit_placement(const rhi::Rect& box, float source_width,
                                                        float source_height, ImageFit fit,
                                                        float natural_scale = 1.0f) noexcept {
    ImagePlacement placement;
    placement.dest = box;
    placement.uv = rhi::Rect{0.0f, 0.0f, 1.0f, 1.0f};
    if (!(box.width > 0.0f) || !(box.height > 0.0f) || !(source_width > 0.0f) ||
        !(source_height > 0.0f)) {
        return placement;
    }
    const float source_aspect = source_width / source_height;
    const float box_aspect = box.width / box.height;
    // `scale-down` is `min(contain, none)`: with the natural scale the intrinsic size fits the box,
    // draw `none`; otherwise `contain`.
    ImageFit mode = fit;
    if (mode == ImageFit::ScaleDown) {
        const bool fits = source_width * natural_scale <= box.width &&
                          source_height * natural_scale <= box.height;
        mode = fits ? ImageFit::None : ImageFit::Contain;
    }
    switch (mode) {
    case ImageFit::Fill:
        // Stretch to the box; whole texture.
        placement.visible = true;
        return placement;
    case ImageFit::Contain: {
        // Whole texture, aspect preserved, fitted inside the box and centred.
        float width = box.width;
        float height = box.height;
        if (box_aspect > source_aspect) {
            width = height * source_aspect; // box wider: letterbox on the sides
        } else {
            height = width / source_aspect; // box taller: letterbox top and bottom
        }
        placement.dest = rhi::Rect{box.x + (box.width - width) * 0.5f,
                                   box.y + (box.height - height) * 0.5f, width, height};
        placement.visible = true;
        return placement;
    }
    case ImageFit::Cover: {
        // Fill the box, aspect preserved: draw into the whole box and crop the long axis of the
        // texture (sample the centred sub-rectangle).
        float u_width = 1.0f;
        float v_height = 1.0f;
        if (box_aspect > source_aspect) {
            // Box is relatively wider: the source's height overflows, crop top/bottom.
            v_height = source_aspect / box_aspect;
        } else {
            // Box is relatively taller: the source's width overflows, crop left/right.
            u_width = box_aspect / source_aspect;
        }
        placement.uv =
            rhi::Rect{(1.0f - u_width) * 0.5f, (1.0f - v_height) * 0.5f, u_width, v_height};
        placement.visible = true;
        return placement;
    }
    case ImageFit::None:
    case ImageFit::ScaleDown: { // ScaleDown reached here only via recursion below; treat as None
        // Intrinsic size, centred, no scaling; the box clips what overflows.
        const float width = source_width * natural_scale;
        const float height = source_height * natural_scale;
        placement.dest = rhi::Rect{box.x + (box.width - width) * 0.5f,
                                   box.y + (box.height - height) * 0.5f, width, height};
        placement.visible = true;
        return placement;
    }
    }
    return placement;
}

} // namespace tessera::ui::paint
