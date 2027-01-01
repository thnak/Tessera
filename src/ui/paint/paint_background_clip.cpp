// SPDX-License-Identifier: MIT
//
// `background-image: url()` and `background-clip: text` (docs/design/background-clip-text.md).

#include "paint_background_clip.hpp"
#include "paint_background_geometry.hpp"
#include "paint_box.hpp"
#include "paint_gradient.hpp"
#include "paint_mask_tiles.hpp"
#include "paint_properties.hpp"
#include "paint_text.hpp"

namespace tessera::ui::paint::detail {
namespace {

void paint_background_url(const style::ComputedStyle& style, const rhi::Rect& rect,
                          const Frame& frame, float opacity, PaintSink& sink, PaintStats& stats) {
    const std::string& asset = parsed_paint_style(style).background_url;
    if (asset.empty() || opacity <= 0.0f || rect.width <= 0.0f || rect.height <= 0.0f) {
        return;
    }
    const BackgroundGeometry geometry = resolve_background_geometry(style);
    const std::optional<RoundedClip> clip = device_clip(corner_clip(style, rect), frame);
    if (clip) {
        sink.push_clip(*clip);
    }
    if (emit_url_image(asset, rect, geometry.sizes.at_layer(0), geometry.positions.at_layer(0),
                       geometry.repeats.at_layer(0), opacity, sink, stats)) {
        ++stats.background_layers_truncated;
    }
    if (clip) {
        sink.pop_clip();
    }
}

// Keeps only the glyphs of a text emission: the mask of `background-clip: text`.
class GlyphMaskSink final : public PaintSink {
public:
    explicit GlyphMaskSink(PaintSink& target)
        : target_(target) {}
    void fill_rect(const rhi::Rect&, const rhi::Color&) override {}
    void fill_rounded_rect(const rhi::Rect&, const rhi::Color&, float) override {}
    void draw_text(const TextDraw& run) override {
        TextDraw glyphs = run;
        glyphs.color = kMaskColor;
        glyphs.lcd = false;
        target_.draw_text(glyphs);
    }
    void push_clip(const RoundedClip& clip) override {
        target_.push_clip(clip);
    }
    void pop_clip() override {
        target_.pop_clip();
    }
    [[nodiscard]] bool supports_transform() const override {
        return target_.supports_transform();
    }
    void push_transform(const rhi::Mat3& transform) override {
        target_.push_transform(transform);
    }
    void pop_transform() override {
        target_.pop_transform();
    }

    static constexpr rhi::Color kMaskColor{1.0f, 1.0f, 1.0f, 1.0f};

private:
    PaintSink& target_;
};

} // namespace

bool emit_url_image(std::string_view asset, const rhi::Rect& area, const style::LayerSize& size,
                    const style::LayerPosition& position, const style::LayerRepeat& repeat,
                    float opacity, PaintSink& sink, PaintStats& stats) {
    ImageDraw draw;
    draw.rect = area;
    draw.asset = asset;
    draw.tint = rhi::Color{1.0f, 1.0f, 1.0f, opacity};
    const bool automatic = size.width.kind == style::LayerLength::Kind::Auto &&
                           size.height.kind == style::LayerLength::Kind::Auto;
    if (size.cover || size.contain || automatic) {
        draw.fit = size.cover ? ImageFit::Cover : size.contain ? ImageFit::Contain : ImageFit::None;
        draw.position = {{position.x.fraction, position.x.px},
                         {position.y.fraction, position.y.px}};
        sink.draw_image(draw);
        ++stats.images;
        return false;
    }
    const MaskTiling tiling = compute_mask_tiles(area, size, position, repeat);
    draw.fit = ImageFit::Fill;
    for (std::size_t tile = 0; tile < tiling.count; ++tile) {
        draw.rect = tiling.tiles[tile];
        sink.draw_image(draw);
        ++stats.images;
    }
    return tiling.truncated;
}

void paint_box_background(const Node& node, const style::ComputedStyle& style,
                          const rhi::Rect& rect, const Frame& frame, float opacity,
                          const rhi::Color& current, PaintSink& sink, PaintStats& stats,
                          BackgroundLayerCache* const cache) {
    paint_background(style, rect, frame, opacity, current, sink, stats);
    paint_background_url(style, rect, frame, opacity, sink, stats);
    paint_gradient(node, style, rect, frame, opacity, sink, stats, cache);
}

void paint_text_clipped_background(const Node& node, const style::ComputedStyle& style,
                                   const rhi::Rect& rect, const Frame& frame, float opacity,
                                   const rhi::Color& current, const PaintContext& context,
                                   PaintSink& sink, PaintStats& stats) {
    if (opacity <= 0.0f || rect.width <= 0.0f || rect.height <= 0.0f) {
        return;
    }
    if (!sink.supports_layers()) {
        paint_box_background(node, style, rect, frame, opacity, current, sink, stats,
                             context.background_layers);
        return;
    }
    constexpr float kReach = 1.0e6f;
    sink.push_layer(LayerDraw{{-kReach, -kReach, 2.0f * kReach, 2.0f * kReach}, 1.0f});
    ++stats.layers;
    paint_box_background(node, style, rect, frame, opacity, current, sink, stats,
                         context.background_layers);
    if (sink.begin_layer_mask()) {
        GlyphMaskSink glyphs(sink);
        PaintStats mask_stats; // the glyphs are counted once, by the visible text pass
        paint_text_lines(node, style, rect, 1.0f, glyphs, mask_stats, context, false,
                         &GlyphMaskSink::kMaskColor);
        sink.end_layer_mask();
    }
    sink.pop_layer();
}

} // namespace tessera::ui::paint::detail
