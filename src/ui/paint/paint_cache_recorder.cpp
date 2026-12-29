// SPDX-License-Identifier: MIT
//
// The recording sink of the per-node paint cache: it forwards every call to the real sink while
// capturing the node's emission as ops (and the pop state as flags, or as ops for the subtree
// draw list). Split out of paint_cache.cpp, which holds the keys, the LRU and the replay.

#include "tessera/ui/paint/paint_cache.hpp"

#include <utility>

namespace tessera::ui::paint {

PaintCache::Recorder::Recorder(PaintSink& target, bool record_pops)
    : target_(target),
      record_pops_(record_pops) {}

void PaintCache::Recorder::record(PaintOp op) {
    ops_.push_back(std::move(op));
}

void PaintCache::Recorder::fill_rect(const rhi::Rect& rect, const rhi::Color& color) {
    record(PaintOp{PaintOp::Kind::FillRect, FillRectOp{rect, color}});
    if (retained_depth_ == 0) {
        target_.fill_rect(rect, color);
    }
}

void PaintCache::Recorder::fill_rounded_rect(const rhi::Rect& rect, const rhi::Color& color,
                                             float radius) {
    record(PaintOp{PaintOp::Kind::FillRoundedRect, FillRoundedRectOp{rect, color, radius}});
    if (retained_depth_ == 0) {
        target_.fill_rounded_rect(rect, color, radius);
    }
}

void PaintCache::Recorder::fill_rounded_ring(const rhi::Rect& rect, const rhi::Color& color,
                                             float radius, float width) {
    record(PaintOp{PaintOp::Kind::FillRoundedRing, FillRoundedRingOp{rect, color, radius, width}});
    if (retained_depth_ == 0) {
        target_.fill_rounded_ring(rect, color, radius, width);
    }
}

bool PaintCache::Recorder::supports_box_shadow() const {
    return target_.supports_box_shadow();
}

void PaintCache::Recorder::fill_box_shadow(const BoxShadowDraw& draw) {
    // The carve box rides in `carve`, whose radii already carry the border radius, so the record
    // needs no second rect.
    record(PaintOp{
        PaintOp::Kind::FillBoxShadow,
        FillBoxShadowOp{draw.box, draw.carve, draw.color, draw.radius, draw.sigma, draw.inset}});
    if (retained_depth_ == 0) {
        target_.fill_box_shadow(draw);
    }
}

void PaintCache::Recorder::fill_linear_gradient(const GradientDraw& draw) {
    gradients_.emplace_back(draw);
    record(PaintOp{PaintOp::Kind::FillLinearGradient,
                   GradientRefOp{static_cast<std::uint32_t>(gradients_.size() - 1)}});
    if (retained_depth_ == 0 && (!in_mask_ || (mask_live_ && part_live_))) {
        target_.fill_linear_gradient(draw);
    }
}

void PaintCache::Recorder::fill_conic_gradient(const ConicGradientDraw& draw) {
    gradients_.emplace_back(draw);
    record(PaintOp{PaintOp::Kind::FillConicGradient,
                   GradientRefOp{static_cast<std::uint32_t>(gradients_.size() - 1)}});
    if (retained_depth_ == 0 && (!in_mask_ || (mask_live_ && part_live_))) {
        target_.fill_conic_gradient(draw);
    }
}

void PaintCache::Recorder::fill_radial_gradient(const RadialGradientDraw& draw) {
    gradients_.emplace_back(draw);
    record(PaintOp{PaintOp::Kind::FillRadialGradient,
                   GradientRefOp{static_cast<std::uint32_t>(gradients_.size() - 1)}});
    if (retained_depth_ == 0 && (!in_mask_ || (mask_live_ && part_live_))) {
        target_.fill_radial_gradient(draw);
    }
}

bool PaintCache::Recorder::supports_shape_clip() const {
    return target_.supports_shape_clip();
}

void PaintCache::Recorder::push_shape_clip(const ShapeClipDraw& clip) {
    shape_clips_.push_back(clip);
    record(PaintOp{PaintOp::Kind::PushShapeClip,
                   ShapeClipRefOp{static_cast<std::uint32_t>(shape_clips_.size() - 1)}});
    pushed_shape_clip_ = true;
    if (retained_depth_ == 0) {
        target_.push_shape_clip(clip);
    }
}

void PaintCache::Recorder::push_clip(const RoundedClip& clip) {
    record(PaintOp{PaintOp::Kind::PushClip, PushClipOp{clip}});
    clip_ = clip;
    pushed_clip_ = true;
    if (retained_depth_ == 0) {
        target_.push_clip(clip);
    }
}

void PaintCache::Recorder::pop_clip() {
    if (record_pops_) {
        record(PaintOp{PaintOp::Kind::PopClip, FillRectOp{}});
    }
    if (retained_depth_ == 0) {
        target_.pop_clip();
    }
}

bool PaintCache::Recorder::supports_layers() const {
    return target_.supports_layers();
}

// Like a clip: the push is an op, the pop a flag on a per-node record (the pass closes the layer
// after the children) and an explicit op in the subtree draw list.
void PaintCache::Recorder::push_layer(const LayerDraw& layer) {
    record(PaintOp{PaintOp::Kind::PushLayer, PushLayerOp{layer}});
    pushed_layer_ = true;
    if (retained_depth_ > 0) {
        ++retained_depth_; // a layer inside a retained one: recorded, never forwarded
        return;
    }
    target_.push_layer(layer);
    if (retain_pending_) {
        retain_pending_ = false;
        retained_depth_ = 1;
    }
}

void PaintCache::Recorder::pop_layer() {
    if (record_pops_) {
        record(PaintOp{PaintOp::Kind::PopLayer, FillRectOp{}});
    }
    if (retained_depth_ > 1) {
        --retained_depth_;
        return;
    }
    retained_depth_ = 0; // the retained layer's own pop is forwarded: it composites
    target_.pop_layer();
}

// The op is recorded so a replay can ask again. The pass is always told "no": a recording pass
// must paint the layer's whole content (a later replay may need it if the target lets go of the
// pixels), so a "yes" from the target only stops the forwarding, see `retained_depth_`.
bool PaintCache::Recorder::retain_layer(const LayerRetention& retention) {
    if (!record_pops_) {
        return target_.retain_layer(retention);
    }
    record(PaintOp{PaintOp::Kind::RetainLayer, RetainLayerOp{retention}});
    retain_pending_ = retained_depth_ == 0 && target_.retain_layer(retention);
    return false;
}

// A side effect on the target, not paint: nothing is recorded, so a replay never repeats it.
void PaintCache::Recorder::release_layer(std::uint64_t owner) {
    target_.release_layer(owner);
}

// A mask is recorded only into a subtree draw list (`record_pops`): a masked node is never recorded
// per node, because its mask paints after its children. The gradient fills between the two calls
// are always recorded so a later replay on a capable sink still masks, and are forwarded only while
// the target agreed to mask (see paint_cache.hpp `in_mask_`).
bool PaintCache::Recorder::begin_layer_mask() {
    if (!record_pops_) {
        return target_.begin_layer_mask();
    }
    record(PaintOp{PaintOp::Kind::BeginLayerMask, FillRectOp{}});
    in_mask_ = true;
    mask_live_ = retained_depth_ == 0 && target_.begin_layer_mask();
    return true;
}

void PaintCache::Recorder::end_layer_mask() {
    if (!record_pops_) {
        target_.end_layer_mask();
        return;
    }
    record(PaintOp{PaintOp::Kind::EndLayerMask, FillRectOp{}});
    if (mask_live_) {
        target_.end_layer_mask();
    }
    in_mask_ = false;
    mask_live_ = false;
}

bool PaintCache::Recorder::begin_mask_layer(rendering::gpu::MaskCompositeOp op) {
    if (!record_pops_) {
        return target_.begin_mask_layer(op);
    }
    using Kind = PaintOp::Kind;
    record(PaintOp{op == rendering::gpu::MaskCompositeOp::Subtract    ? Kind::BeginMaskSubtract
                   : op == rendering::gpu::MaskCompositeOp::Intersect ? Kind::BeginMaskIntersect
                                                                      : Kind::BeginMaskExclude,
                   FillRectOp{}});
    part_live_ = mask_live_ && target_.begin_mask_layer(op);
    return true;
}

void PaintCache::Recorder::end_mask_layer() {
    if (!record_pops_) {
        target_.end_mask_layer();
        return;
    }
    record(PaintOp{PaintOp::Kind::EndMaskLayer, FillRectOp{}});
    if (mask_live_ && part_live_) {
        target_.end_mask_layer();
    }
    part_live_ = true;
}

bool PaintCache::Recorder::supports_transform() const {
    return target_.supports_transform();
}

bool PaintCache::Recorder::supports_backdrop() const {
    return target_.supports_backdrop();
}

void PaintCache::Recorder::push_transform(const rhi::Mat3& transform) {
    record(PaintOp{PaintOp::Kind::PushTransform, PushTransformOp{transform}});
    pushed_transform_ = true;
    if (retained_depth_ == 0) {
        target_.push_transform(transform);
    }
}

void PaintCache::Recorder::pop_transform() {
    if (record_pops_) {
        record(PaintOp{PaintOp::Kind::PopTransform, FillRectOp{}});
    }
    if (retained_depth_ == 0) {
        target_.pop_transform();
    }
}

bool PaintCache::Recorder::supports_path() const {
    return target_.supports_path();
}

bool PaintCache::Recorder::supports_texture() const {
    return target_.supports_texture();
}

void PaintCache::Recorder::draw_path(const PathDraw& draw) {
    DrawPathOp path;
    path.rect = draw.rect;
    path.fill_rule = draw.fill_rule;
    path.fill = draw.fill;
    path.stroke_color = draw.stroke_color;
    path.stroke_width = draw.stroke_width;
    path.stroke_cap = draw.stroke_cap;
    path.stroke_join = draw.stroke_join;
    path.stroke_miter_limit = draw.stroke_miter_limit;
    path.path_id = draw.path_id;
    path.path_version = draw.path_version;
    path.segments_index = static_cast<std::uint32_t>(paths_.size());
    paths_.emplace_back(draw.segments.begin(), draw.segments.end());
    record(PaintOp{PaintOp::Kind::DrawPath, std::move(path)});
    if (retained_depth_ == 0) {
        target_.draw_path(draw);
    }
}

void PaintCache::Recorder::draw_text(const TextDraw& run) {
    DrawTextOp draw;
    draw.rect = run.rect;
    if (!run.text.empty()) {
        draw.text.assign(run.text.data(), run.text.size());
    }
    draw.font_size = run.font_size;
    draw.font_weight = run.font_weight;
    draw.font_family = run.font_family;
    draw.features = run.features;
    draw.color = run.color;
    draw.baseline = run.baseline;
    draw.lcd = run.lcd;
    record(PaintOp{PaintOp::Kind::DrawText, std::move(draw)});
    if (retained_depth_ == 0) {
        target_.draw_text(run);
    }
}

void PaintCache::Recorder::draw_vector(const VectorDraw& draw) {
    // A CSS `d` or dash override borrows geometry the op encoding cannot hold; the record is
    // painted live and never replayed (see `has_volatile_vector`).
    if (draw.has_geometry_override()) {
        volatile_vector_ = true;
    }
    DrawAssetOp asset;
    asset.rect = draw.rect;
    if (!draw.asset.empty()) {
        asset.asset.assign(draw.asset.data(), draw.asset.size());
    }
    asset.raster_width = draw.raster_width;
    asset.raster_height = draw.raster_height;
    asset.scale = draw.scale;
    asset.tint = draw.tint;
    asset.aux = DrawAssetAuxOp(encode_vector_overrides(draw));
    record(PaintOp{PaintOp::Kind::DrawVector, std::move(asset)});
    if (retained_depth_ == 0) {
        target_.draw_vector(draw);
    }
}

void PaintCache::Recorder::draw_image(const ImageDraw& draw) {
    DrawAssetOp asset;
    asset.rect = draw.rect;
    if (!draw.asset.empty()) {
        asset.asset.assign(draw.asset.data(), draw.asset.size());
    }
    asset.raster_width = draw.raster_width;
    asset.raster_height = draw.raster_height;
    asset.scale = draw.scale;
    asset.tint = draw.tint;
    DrawImageAuxOp image;
    image.decode_original = draw.decode_original;
    image.fit = draw.fit;
    image.position = draw.position;
    asset.aux = DrawAssetAuxOp(image);
    remote_image_ = remote_image_ || draw.remote != nullptr;
    record(PaintOp{PaintOp::Kind::DrawImage, std::move(asset)});
    if (retained_depth_ == 0) {
        target_.draw_image(draw);
    }
}

// Recorded with the borrowed texture pointer (issue #1112): the quad geometry is what the record
// holds, the texels are sampled at draw time. The owner marks the node dirty on any change.
void PaintCache::Recorder::draw_texture(const TextureDraw& draw) {
    record(PaintOp{PaintOp::Kind::DrawTexture, draw});
    if (retained_depth_ == 0) {
        target_.draw_texture(draw);
    }
}

void PaintCache::Recorder::draw_backdrop(const BackdropDraw& draw) {
    record(PaintOp{PaintOp::Kind::DrawBackdrop, DrawBackdropOp{draw}});
    if (retained_depth_ == 0) {
        target_.draw_backdrop(draw);
    }
}

PaintRecord PaintCache::Recorder::finish() {
    PaintRecord record;
    record.ops = std::move(ops_);
    record.gradients_mut() = std::move(gradients_);
    record.shape_clips_mut() = std::move(shape_clips_);
    record.set_paths(std::move(paths_));
    record.pushed_transform = pushed_transform_;
    record.pushed_clip = pushed_clip_;
    record.pushed_shape_clip = pushed_shape_clip_;
    record.pushed_layer = pushed_layer_;
    record.set_clip(clip_);
    return record;
}

} // namespace tessera::ui::paint
