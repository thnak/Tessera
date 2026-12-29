// SPDX-License-Identifier: MIT
//
// The canvas colour of a scene (split out of paint_pass.cpp, which holds the node walk).

#include "paint_canvas.hpp"
#include "paint_frame.hpp"
#include "paint_gradient.hpp"
#include "paint_properties.hpp"
#include "tessera/foundation/value/keyword.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/scene/node.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <optional>
#include <string_view>

namespace tessera::ui::paint {

// The canvas background. A browser paints the root element's background over the whole canvas, and
// when the root has none, the first child's (`body`) takes its place, so a page colour reaches
// every edge of the window however short the content is. The window root here is the canvas: it is
// the size of the window, its child is the app's root view, and the app's own children are the
// author's code. It is painted under the root's own box, before everything, so the app's root view
// keeps the size its layout gave it and only its colour is extended. An opaque colour only: a
// translucent one would be blended twice (canvas, then the child's own box).
std::optional<rhi::Color> canvas_background(const Node& root, StyleProvider& styles) {
    if (!root.rendered() || root.children().empty()) {
        return std::nullopt;
    }
    const auto background = [&styles](const Node& node) {
        const style::ComputedStyle& style = styles.resolve(node);
        return detail::background_color(style, detail::current_color(style));
    };
    // The root's own background wins, translucent or not: its own pass paints it.
    if (const auto own = background(root); own && own->a > 0.0f) {
        return std::nullopt;
    }
    const Node& first = *root.children().front();
    if (!first.rendered()) {
        return std::nullopt;
    }
    const std::optional<rhi::Color> color = background(first);
    if (!color || color->a < 1.0f) {
        return std::nullopt;
    }
    return color;
}

namespace {

// The first child, when its background image stands in for the canvas's (the rule of
// `canvas_background`, for the image).
const Node* canvas_image_source(const Node& root, StyleProvider& styles) {
    if (!root.rendered() || root.children().empty()) {
        return nullptr;
    }
    const Node& first = *root.children().front();
    if (!first.rendered()) {
        return nullptr;
    }
    const style::ComputedStyle& own = styles.resolve(root);
    const auto color = detail::background_color(own, detail::current_color(own));
    if ((color && color->a > 0.0f) || detail::parsed_paint_style(own).has_background_image) {
        return nullptr;
    }
    return detail::parsed_paint_style(styles.resolve(first)).has_background_image ? &first
                                                                                  : nullptr;
}

std::uint64_t mix_key(std::uint64_t key, std::uint64_t value) noexcept {
    return (key ^ value) * 0x100000001B3ULL;
}

// Whole repeats of `size` in `distance`, rounded outward and bounded: a hairline root view must
// not emit a draw per pixel row.
constexpr int kMaxCanvasTiles = 64;

int repeats(float distance, float size) noexcept {
    const float count = distance < 0.0f ? std::floor(distance / size) : std::ceil(distance / size);
    constexpr float kLimit = static_cast<float>(kMaxCanvasTiles);
    return static_cast<int>(std::clamp(count, -kLimit, kLimit));
}

} // namespace

std::uint64_t canvas_image_key(const Node& root, StyleProvider& styles) {
    const Node* const source = canvas_image_source(root, styles);
    if (source == nullptr) {
        return 0;
    }
    const style::ComputedStyle& style = styles.resolve(*source);
    std::optional<std::string_view> image =
        style.aggregate_text(style::PropertyId::BackgroundImage);
    if (!image) {
        if (const style::StyleValue raw =
                style.keyword_or_raw(style::PropertyId::BackgroundImage)) {
            image = *raw;
        }
    }
    if (!image ||
        style.keyword(style::PropertyId::BackgroundImage) == style::KeywordRef{"none"}.id) {
        return 0;
    }
    std::uint64_t key = 0xCBF29CE484222325ULL;
    for (const char c : *image) {
        key = mix_key(key, static_cast<unsigned char>(c));
    }
    for (const float side : {source->bounds().x, source->bounds().y, source->bounds().width,
                             source->bounds().height, root.bounds().width, root.bounds().height}) {
        key = mix_key(key, std::bit_cast<std::uint32_t>(side));
    }
    return key;
}

namespace detail {

void paint_canvas_image(const Node& root, StyleProvider& styles, PaintSink& sink, PaintStats& stats,
                        BackgroundLayerCache* cache) {
    const Node* const source = canvas_image_source(root, styles);
    if (source == nullptr) {
        return;
    }
    const rhi::Rect canvas = paint_rect(root, Frame{}, false, root.world_transform());
    const rhi::Rect box = paint_rect(*source, Frame{}, false, source->world_transform());
    if (!(box.width > 0.0f) || !(box.height > 0.0f)) {
        return;
    }
    const int first_x = repeats(canvas.x - box.x, box.width);
    const int last_x = repeats(canvas.x + canvas.width - box.x, box.width);
    const int first_y = repeats(canvas.y - box.y, box.height);
    const int last_y = repeats(canvas.y + canvas.height - box.y, box.height);
    const style::ComputedStyle& style = styles.resolve(*source);
    int drawn = 0;
    for (int y = first_y; y < last_y && drawn < kMaxCanvasTiles; ++y) {
        for (int x = first_x; x < last_x && drawn < kMaxCanvasTiles; ++x) {
            if (x == 0 && y == 0) {
                continue; // the view paints its own box
            }
            const rhi::Rect tile{box.x + static_cast<float>(x) * box.width,
                                 box.y + static_cast<float>(y) * box.height, box.width, box.height};
            paint_gradient(*source, style, tile, Frame{}, 1.0f, sink, stats, cache, true);
            ++drawn;
        }
    }
}

} // namespace detail

} // namespace tessera::ui::paint
