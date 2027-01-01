// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/paint/paint_sink.hpp"

#include <algorithm>
#include <vector>

namespace tessera::ui::paint {

namespace rhi = tessera::rendering::rhi;

namespace detail {

inline rhi::Rect region_rect(const rhi::Scissor& scissor) {
    return rhi::Rect{static_cast<float>(scissor.x), static_cast<float>(scissor.y),
                     static_cast<float>(scissor.width), static_cast<float>(scissor.height)};
}

inline rhi::Rect clipped_rect(const rhi::Rect& rect, const rhi::Rect& region) {
    const float x0 = std::max(rect.x, region.x);
    const float y0 = std::max(rect.y, region.y);
    const float x1 = std::min(rect.right(), region.right());
    const float y1 = std::min(rect.bottom(), region.bottom());
    if (x1 <= x0 || y1 <= y0) {
        return rhi::Rect{};
    }
    return rhi::Rect{x0, y0, x1 - x0, y1 - y0};
}

inline bool covers(const rhi::Rect& region, const rhi::Rect& rect) {
    return rect.x >= region.x && rect.y >= region.y && rect.right() <= region.right() &&
           rect.bottom() <= region.bottom();
}

} // namespace detail

// Damage-clipped replay sink. Mirrors Batched2DRenderer::begin_damaged at the paint level: every
// command is clipped to each redraw region, in region order. Regions from make_redraw_plan are
// disjoint (the damage accumulator AABB-merges touching rects), so no pixel is emitted twice; an
// overlapping caller plan deterministically emits the overlap once per covering region.
//
// Text and vector runs cannot be trimmed like a rect: they are replayed once per intersecting
// damage region under a square clip for that region, with their origin unchanged, so glyph/asset
// positions match a full paint while pixels outside every region are not repainted.
class ClippedPaintSink final : public PaintSink {
public:
    // `region_scale` maps the regions into the sink's coordinates: regions are device pixels and
    // the paint pass emits CSS pixels that the target scales by the window's device scale (ADR-083
    // window path). A region is then region / scale in sink space, so a trimmed rect or a region
    // clip lands back on whole device pixels. 1 (the frame pipeline) leaves regions unchanged.
    ClippedPaintSink(PaintSink& target, const std::vector<rhi::Scissor>& regions,
                     float region_scale = 1.0f)
        : target_(&target),
          regions_(&regions),
          region_scale_(region_scale > 0.0f ? region_scale : 1.0f) {}

    void fill_rect(const rhi::Rect& rect, const rhi::Color& color) override {
        if (transformed()) {
            replay([this, &rect, &color] { target_->fill_rect(rect, color); }, device_bounds(rect));
            return;
        }
        for (const rhi::Scissor& scissor : *regions_) {
            const rhi::Rect clipped = detail::clipped_rect(rect, region_of(scissor));
            if (clipped.width > 0.0f && clipped.height > 0.0f) {
                target_->fill_rect(clipped, color);
            }
        }
    }

    void fill_rounded_rect(const rhi::Rect& rect, const rhi::Color& color, float radius) override {
        if (transformed()) {
            replay(
                [this, &rect, &color, radius] { target_->fill_rounded_rect(rect, color, radius); },
                device_bounds(rect));
            return;
        }
        for (const rhi::Scissor& scissor : *regions_) {
            const rhi::Rect region = region_of(scissor);
            if (detail::covers(region, rect)) {
                target_->fill_rounded_rect(rect, color, radius);
                continue;
            }
            const rhi::Rect clipped = detail::clipped_rect(rect, region);
            if (clipped.width > 0.0f && clipped.height > 0.0f) {
                // A rounded rect cut by a region is replayed whole under that region's clip, like a
                // text run: a plain-rect stand-in would fill the corners the full paint leaves
                // empty (ADR-083 window equivalence test).
                RoundedClip clip;
                clip.rect = region;
                target_->push_clip(clip);
                target_->fill_rounded_rect(rect, color, radius);
                target_->pop_clip();
            }
        }
    }

    // A ring wholly inside a damage region goes through unchanged. A ring cut by a region is
    // replayed whole under each intersecting region's clip, so its rounded corners match the full
    // paint (edge strips would square them off).
    void fill_rounded_ring(const rhi::Rect& rect, const rhi::Color& color, float radius,
                           float width) override {
        if (!transformed()) {
            bool covered = !regions_->empty();
            for (const rhi::Scissor& scissor : *regions_) {
                covered = covered && detail::covers(region_of(scissor), rect);
            }
            if (covered) {
                for (std::size_t i = 0; i < regions_->size(); ++i) {
                    target_->fill_rounded_ring(rect, color, radius, width);
                }
                return;
            }
        }
        replay([this, &rect, &color, radius,
                width] { target_->fill_rounded_ring(rect, color, radius, width); },
               device_bounds(rect));
    }

    // A shadow quad reaches 2 sigma past its box, so it replays like a text run: once per damage
    // region it touches, under a clip for that region, with its geometry unchanged. The carve box
    // only removes coverage, so it never widens the reach.
    [[nodiscard]] bool supports_box_shadow() const override {
        return target_->supports_box_shadow();
    }
    void fill_box_shadow(const BoxShadowDraw& draw) override {
        const float reach = 2.0f * draw.sigma;
        const rhi::Rect bounds{draw.box.x - reach, draw.box.y - reach,
                               draw.box.width + 2.0f * reach, draw.box.height + 2.0f * reach};
        replay([this, &draw] { target_->fill_box_shadow(draw); }, device_bounds(bounds));
    }

    // Clips are orthogonal to damage: forward them unchanged so the target sink applies the same
    // rounded-clip stack the full paint would have used.
    void push_clip(const RoundedClip& clip) override {
        target_->push_clip(clip);
    }
    void pop_clip() override {
        target_->pop_clip();
    }
    [[nodiscard]] bool supports_shape_clip() const override {
        return target_->supports_shape_clip();
    }
    void push_shape_clip(const ShapeClipDraw& clip) override {
        target_->push_shape_clip(clip);
    }

    void fill_linear_gradient(const GradientDraw& draw) override {
        replay([this, &draw] { target_->fill_linear_gradient(draw); }, device_bounds(draw.rect));
    }

    void fill_radial_gradient(const RadialGradientDraw& draw) override {
        replay([this, &draw] { target_->fill_radial_gradient(draw); }, device_bounds(draw.rect));
    }

    void draw_text(const TextDraw& run) override {
        replay([this, &run] { target_->draw_text(run); }, device_bounds(run.rect));
    }

    void draw_vector(const VectorDraw& draw) override {
        replay([this, &draw] { target_->draw_vector(draw); }, device_bounds(draw.rect));
    }

    void draw_image(const ImageDraw& draw) override {
        replay([this, &draw] { target_->draw_image(draw); }, device_bounds(draw.rect));
    }

    [[nodiscard]] bool supports_texture() const override {
        return target_->supports_texture();
    }
    void draw_texture(const TextureDraw& draw) override {
        replay([this, &draw] { target_->draw_texture(draw); }, device_bounds(draw.rect));
    }

    // A path replays whole under each intersecting region's clip, like a text run: its geometry
    // cannot be trimmed to the region, and the region clip keeps pixels outside the damage.
    [[nodiscard]] bool supports_path() const override {
        return target_->supports_path();
    }
    void draw_path(const PathDraw& draw) override {
        replay([this, &draw] { target_->draw_path(draw); }, device_bounds(draw.rect));
    }

    // A glass backdrop is replayed once per intersecting damage region under that region's clip,
    // like the other segment-like draws: the blurred result is recomputed for the painted regions
    // only, and pixels outside every region are not repainted.
    void draw_backdrop(const BackdropDraw& draw) override {
        replay([this, &draw] { target_->draw_backdrop(draw); }, device_bounds(draw.rect));
    }

    [[nodiscard]] bool supports_backdrop() const override {
        return target_->supports_backdrop();
    }

    // A layer is pushed, masked and popped once; only the draws inside replay per region. The layer
    // is transparent outside the damage and the renderer composites it under the damage scissors,
    // so untouched pixels stay. Blur and drop-shadow are dropped here: they read past the damage,
    // which this frame does not paint.
    [[nodiscard]] bool supports_layers() const override {
        return target_->supports_layers();
    }
    void push_layer(const LayerDraw& layer) override {
        LayerDraw pointwise = layer;
        pointwise.filter = {};
        for (std::uint8_t i = 0; i < layer.filter.count; ++i) {
            const rendering::gpu::LayerFilterOp& op = layer.filter.ops[i];
            if (op.kind == rendering::gpu::LayerFilterOp::Kind::ColorFunctions) {
                (void)pointwise.filter.push(op);
            }
        }
        target_->push_layer(pointwise);
    }
    void pop_layer() override {
        target_->pop_layer();
    }
    [[nodiscard]] bool begin_layer_mask() override {
        return target_->begin_layer_mask();
    }
    void end_layer_mask() override {
        target_->end_layer_mask();
    }
    [[nodiscard]] bool begin_mask_layer(rendering::gpu::MaskCompositeOp op) override {
        return target_->begin_mask_layer(op);
    }
    void end_mask_layer() override {
        target_->end_mask_layer();
    }

    // Matrices pass through to the target; damage regions stay in device space. Commands issued
    // under a matrix are replayed per region under a device-space clip (like text), because their
    // rects are frame-local and cannot be trimmed arithmetically. Clips arriving from the paint
    // pass are already device space and are forwarded unchanged.
    [[nodiscard]] bool supports_transform() const override {
        return target_->supports_transform();
    }
    void push_transform(const rhi::Mat3& transform) override {
        composed_.push_back(composed_.empty() ? transform : composed_.back() * transform);
        target_->push_transform(transform);
    }
    void pop_transform() override {
        if (!composed_.empty()) {
            composed_.pop_back();
        }
        target_->pop_transform();
    }

private:
    [[nodiscard]] bool transformed() const {
        return !composed_.empty();
    }

    [[nodiscard]] rhi::Rect region_of(const rhi::Scissor& scissor) const {
        const rhi::Rect device = detail::region_rect(scissor);
        if (region_scale_ == 1.0f) {
            return device;
        }
        return rhi::Rect{device.x / region_scale_, device.y / region_scale_,
                         device.width / region_scale_, device.height / region_scale_};
    }

    // Device-space bounding box of a frame-local rect under the active matrix.
    [[nodiscard]] rhi::Rect device_bounds(const rhi::Rect& rect) const {
        if (composed_.empty()) {
            return rect;
        }
        const rhi::Mat3& m = composed_.back();
        float xs[4];
        float ys[4];
        m.transform_point(rect.x, rect.y, xs[0], ys[0]);
        m.transform_point(rect.right(), rect.y, xs[1], ys[1]);
        m.transform_point(rect.right(), rect.bottom(), xs[2], ys[2]);
        m.transform_point(rect.x, rect.bottom(), xs[3], ys[3]);
        const auto [min_x, max_x] = std::minmax_element(xs, xs + 4);
        const auto [min_y, max_y] = std::minmax_element(ys, ys + 4);
        return rhi::Rect{*min_x, *min_y, *max_x - *min_x, *max_y - *min_y};
    }

    template<typename Draw> void replay(Draw&& draw, const rhi::Rect& bounds) {
        for (const rhi::Scissor& scissor : *regions_) {
            const rhi::Rect region = region_of(scissor);
            const rhi::Rect overlap = detail::clipped_rect(bounds, region);
            if (overlap.width <= 0.0f || overlap.height <= 0.0f) {
                continue;
            }
            RoundedClip clip;
            clip.rect = region;
            target_->push_clip(clip);
            draw();
            target_->pop_clip();
        }
    }

    PaintSink* target_ = nullptr;
    const std::vector<rhi::Scissor>* regions_ = nullptr;
    float region_scale_ = 1.0f;
    std::vector<rhi::Mat3> composed_;
};

} // namespace tessera::ui::paint
