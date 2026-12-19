// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/rhi/geometry.hpp"
#include "tessera/ui/paint/image_draw.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <optional>
#include <string_view>
#include <utility>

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

namespace detail {

// One `object-position` token as an axis: a keyword (left/top 0, center 0.5, right/bottom 1), a
// percentage, a px length or a bare 0. Other units have no box or font to resolve against here.
[[nodiscard]] inline std::optional<ObjectPositionAxis>
position_token(std::string_view token) noexcept {
    if (token == "left" || token == "top") {
        return ObjectPositionAxis{0.0f, 0.0f};
    }
    if (token == "center") {
        return ObjectPositionAxis{0.5f, 0.0f};
    }
    if (token == "right" || token == "bottom") {
        return ObjectPositionAxis{1.0f, 0.0f};
    }
    char buffer[32];
    if (token.empty() || token.size() >= sizeof buffer) {
        return std::nullopt;
    }
    token.copy(buffer, token.size());
    buffer[token.size()] = '\0';
    char* end = nullptr;
    const float number = std::strtof(buffer, &end);
    if (end == buffer || !std::isfinite(number)) {
        return std::nullopt;
    }
    const std::string_view unit(end);
    if (unit == "%") {
        return ObjectPositionAxis{number / 100.0f, 0.0f};
    }
    if (unit == "px" || (unit.empty() && number == 0.0f)) {
        return ObjectPositionAxis{0.0f, number};
    }
    return std::nullopt;
}

[[nodiscard]] inline bool is_horizontal_keyword(std::string_view t) noexcept {
    return t == "left" || t == "right";
}
[[nodiscard]] inline bool is_vertical_keyword(std::string_view t) noexcept {
    return t == "top" || t == "bottom";
}

[[nodiscard]] inline bool is_keyword(std::string_view t) noexcept {
    return t == "center" || is_horizontal_keyword(t) || is_vertical_keyword(t);
}

} // namespace detail

// `object-position` (CSS Images 3 section 5.3, the `<position>` grammar): one to four tokens
// `[left|center|right|<lp>] [top|center|bottom|<lp>]`, keywords in either order, or the edge-offset
// form `right 10px bottom 5px`. Lengths are px or %; any other unit, a malformed or over-long
// value yields nullopt and the caller keeps the initial `50% 50%`. `value` is lower-case.
[[nodiscard]] inline std::optional<ObjectPosition>
parse_object_position(std::string_view value) noexcept {
    std::string_view tokens[4];
    std::size_t count = 0;
    std::size_t i = 0;
    while (i < value.size()) {
        while (i < value.size() && value[i] == ' ') {
            ++i;
        }
        const std::size_t start = i;
        while (i < value.size() && value[i] != ' ') {
            ++i;
        }
        if (i > start) {
            if (count == 4) {
                return std::nullopt;
            }
            tokens[count++] = value.substr(start, i - start);
        }
    }
    if (count == 0) {
        return std::nullopt;
    }
    ObjectPosition out;
    if (count == 1) {
        const auto first = detail::position_token(tokens[0]);
        if (!first) {
            return std::nullopt;
        }
        if (detail::is_vertical_keyword(tokens[0])) {
            out.y = *first;
        } else {
            out.x = *first; // a lone `center` keeps the other axis centred
        }
        return out;
    }
    if (count == 2) {
        std::string_view horizontal = tokens[0];
        std::string_view vertical = tokens[1];
        if (detail::is_vertical_keyword(horizontal) || detail::is_horizontal_keyword(vertical)) {
            std::swap(horizontal, vertical); // `top left`: keywords only, in either order
            if (!detail::is_keyword(horizontal) || !detail::is_keyword(vertical)) {
                return std::nullopt;
            }
        }
        const auto x = detail::position_token(horizontal);
        const auto y = detail::position_token(vertical);
        if (!x || !y || detail::is_vertical_keyword(horizontal) ||
            detail::is_horizontal_keyword(vertical)) {
            return std::nullopt;
        }
        out.x = *x;
        out.y = *y;
        return out;
    }
    // Edge-offset form: each of two edge keywords may be followed by an offset; `center` takes
    // none.
    bool have_x = false;
    bool have_y = false;
    for (std::size_t t = 0; t < count;) {
        const std::string_view keyword = tokens[t++];
        const bool horizontal = detail::is_horizontal_keyword(keyword);
        const bool vertical = detail::is_vertical_keyword(keyword);
        if (!horizontal && !vertical) {
            return std::nullopt;
        }
        std::optional<ObjectPositionAxis> offset;
        if (t < count && !detail::is_horizontal_keyword(tokens[t]) &&
            !detail::is_vertical_keyword(tokens[t]) && tokens[t] != "center") {
            offset = detail::position_token(tokens[t++]);
            if (!offset) {
                return std::nullopt;
            }
        }
        const bool far_edge = keyword == "right" || keyword == "bottom";
        ObjectPositionAxis axis{far_edge ? 1.0f : 0.0f, 0.0f};
        if (offset) {
            // An offset from the far edge moves the content back toward the start.
            axis.fraction += offset->fraction * (far_edge ? -1.0f : 1.0f);
            axis.px += offset->px * (far_edge ? -1.0f : 1.0f);
        }
        if ((horizontal && have_x) || (vertical && have_y)) {
            return std::nullopt;
        }
        (horizontal ? out.x : out.y) = axis;
        (horizontal ? have_x : have_y) = true;
    }
    return out;
}

// Boundary spellings used by the paint pass (ADR-086 slice 86f): the parsers stay available for
// tests and callers, while hot-pass code calls these non-parser names.
[[nodiscard]] inline std::optional<ImageFit> image_fit_of(std::string_view keyword) noexcept {
    return parse_object_fit(keyword);
}
[[nodiscard]] inline std::optional<ObjectPosition>
image_position_of(std::string_view value) noexcept {
    return parse_object_position(value);
}

// `source_width`/`source_height` are the decoded raster's pixel extent. `natural_scale` converts
// one source pixel to draw pixels for `ImageFit::None` (the decoded extent is at display x DPR, so
// a caller passes 1/device_scale to get CSS-pixel natural size); ignored by the other modes.
[[nodiscard]] inline ImagePlacement
image_fit_placement(const rhi::Rect& box, float source_width, float source_height, ImageFit fit,
                    float natural_scale = 1.0f, const ObjectPosition& position = {}) noexcept {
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
        placement.dest = rhi::Rect{
            box.x + (box.width - width) * position.x.fraction + position.x.px,
            box.y + (box.height - height) * position.y.fraction + position.y.px, width, height};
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
        // The cropped axis: the content is `box / fraction` long, so the position offsets it
        // against the box and the sampled window starts where the box does (kept inside the
        // texture: cover never shows a gap).
        const auto window = [](float fraction_visible, float box_extent,
                               const ObjectPositionAxis& axis) {
            if (!(fraction_visible < 1.0f)) {
                return 0.0f;
            }
            const float content = box_extent / fraction_visible;
            const float offset = (box_extent - content) * axis.fraction + axis.px;
            return std::clamp(-offset / content, 0.0f, 1.0f - fraction_visible);
        };
        placement.uv = rhi::Rect{window(u_width, box.width, position.x),
                                 window(v_height, box.height, position.y), u_width, v_height};
        placement.visible = true;
        return placement;
    }
    case ImageFit::None:
    case ImageFit::ScaleDown: { // ScaleDown reached here only via recursion below; treat as None
        // Intrinsic size, centred, no scaling; the box clips what overflows.
        const float width = source_width * natural_scale;
        const float height = source_height * natural_scale;
        placement.dest = rhi::Rect{
            box.x + (box.width - width) * position.x.fraction + position.x.px,
            box.y + (box.height - height) * position.y.fraction + position.y.px, width, height};
        placement.visible = true;
        return placement;
    }
    }
    return placement;
}

} // namespace tessera::ui::paint
