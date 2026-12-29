// SPDX-License-Identifier: MIT
//
// The full paint-op replay with every side table (issue #1723 added the path table), split out
// of paint_cache.cpp at the source-size limit. The older overloads forward here with empty
// tables; a DrawPath op whose segment list is absent replays as nothing.

#include "tessera/ui/paint/paint_cache.hpp"

namespace tessera::ui::paint {

void replay_paint_ops(const std::vector<PaintOp>& ops,
                      const std::vector<GradientPayload>& gradients,
                      const std::vector<ShapeClipDraw>& shape_clips, const PaintPathTable& paths,
                      PaintSink& sink) {
    // A recorded mask replays only while the sink agrees to mask: when it does not, everything up
    // to the matching EndLayerMask is skipped and the group paints unmasked, as it would live.
    bool skipping_mask = false;
    bool skipping_part = false; // a non-add mask layer the sink declined
    using Op = rendering::gpu::MaskCompositeOp;
    // A retained layer (issue #617): when the sink holds the layer's pixels, everything between its
    // push and its matching pop is skipped; the pop still runs, it composites. `retained_depth`
    // counts the layers opened since the retained push (0 = replaying).
    bool retain_pending = false;
    std::uint32_t retained_depth = 0;
    for (const PaintOp& op : ops) {
        if (retained_depth > 0) {
            if (op.kind == PaintOp::Kind::PushLayer) {
                ++retained_depth;
                continue;
            }
            if (op.kind != PaintOp::Kind::PopLayer || --retained_depth > 0) {
                continue;
            }
        }
        if (skipping_mask && op.kind != PaintOp::Kind::EndLayerMask) {
            continue;
        }
        if (skipping_part && op.kind != PaintOp::Kind::EndMaskLayer) {
            continue;
        }
        switch (op.kind) {
        case PaintOp::Kind::RetainLayer:
            retain_pending = sink.retain_layer(std::get<RetainLayerOp>(op.payload).retention);
            break;
        case PaintOp::Kind::BeginLayerMask:
            skipping_mask = !sink.begin_layer_mask();
            break;
        case PaintOp::Kind::BeginMaskSubtract:
            skipping_part = !sink.begin_mask_layer(Op::Subtract);
            break;
        case PaintOp::Kind::BeginMaskIntersect:
            skipping_part = !sink.begin_mask_layer(Op::Intersect);
            break;
        case PaintOp::Kind::BeginMaskExclude:
            skipping_part = !sink.begin_mask_layer(Op::Exclude);
            break;
        case PaintOp::Kind::EndMaskLayer:
            if (!skipping_part) {
                sink.end_mask_layer();
            }
            skipping_part = false;
            break;
        case PaintOp::Kind::EndLayerMask:
            if (!skipping_mask) {
                sink.end_layer_mask();
            }
            skipping_mask = false;
            break;
        case PaintOp::Kind::FillRect: {
            const auto& draw = std::get<FillRectOp>(op.payload);
            sink.fill_rect(draw.rect, draw.color);
            break;
        }
        case PaintOp::Kind::FillRoundedRect: {
            const auto& draw = std::get<FillRoundedRectOp>(op.payload);
            sink.fill_rounded_rect(draw.rect, draw.color, draw.radius);
            break;
        }
        case PaintOp::Kind::FillRoundedRing: {
            const auto& draw = std::get<FillRoundedRingOp>(op.payload);
            sink.fill_rounded_ring(draw.rect, draw.color, draw.radius, draw.width);
            break;
        }
        case PaintOp::Kind::FillBoxShadow: {
            const auto& draw = std::get<FillBoxShadowOp>(op.payload);
            BoxShadowDraw shadow;
            shadow.box = draw.box;
            shadow.carve = draw.carve;
            shadow.color = draw.color;
            shadow.radius = draw.radius;
            shadow.sigma = draw.sigma;
            shadow.inset = draw.inset;
            sink.fill_box_shadow(shadow);
            break;
        }
        case PaintOp::Kind::FillLinearGradient: {
            const auto& ref = std::get<GradientRefOp>(op.payload);
            sink.fill_linear_gradient(std::get<GradientDraw>(gradients[ref.index]));
            break;
        }
        case PaintOp::Kind::FillRadialGradient: {
            const auto& ref = std::get<GradientRefOp>(op.payload);
            sink.fill_radial_gradient(std::get<RadialGradientDraw>(gradients[ref.index]));
            break;
        }
        case PaintOp::Kind::FillConicGradient: {
            const auto& ref = std::get<GradientRefOp>(op.payload);
            sink.fill_conic_gradient(std::get<ConicGradientDraw>(gradients[ref.index]));
            break;
        }
        case PaintOp::Kind::PushClip:
            sink.push_clip(std::get<PushClipOp>(op.payload).clip);
            break;
        case PaintOp::Kind::PushShapeClip: {
            const auto& ref = std::get<ShapeClipRefOp>(op.payload);
            if (ref.index < shape_clips.size()) {
                sink.push_shape_clip(shape_clips[ref.index]);
            }
            break;
        }
        case PaintOp::Kind::PushTransform:
            sink.push_transform(std::get<PushTransformOp>(op.payload).transform);
            break;
        case PaintOp::Kind::PushLayer:
            sink.push_layer(std::get<PushLayerOp>(op.payload).layer);
            if (retain_pending) {
                retain_pending = false;
                retained_depth = 1;
            }
            break;
        case PaintOp::Kind::DrawText: {
            const auto& draw = std::get<DrawTextOp>(op.payload);
            TextDraw run;
            run.rect = draw.rect;
            run.text = draw.text;
            run.font_size = draw.font_size;
            run.font_weight = draw.font_weight;
            run.font_family = draw.font_family;
            run.features = draw.features;
            run.color = draw.color;
            run.baseline = draw.baseline;
            run.lcd = draw.lcd;
            sink.draw_text(run);
            break;
        }
        case PaintOp::Kind::DrawVector: {
            const auto& draw = std::get<DrawAssetOp>(op.payload);
            VectorDraw vector;
            vector.rect = draw.rect;
            vector.asset = draw.asset;
            vector.raster_width = draw.raster_width;
            vector.raster_height = draw.raster_height;
            vector.scale = draw.scale;
            vector.tint = draw.tint;
            decode_vector_overrides(draw.aux.vector, vector);
            sink.draw_vector(vector);
            break;
        }
        case PaintOp::Kind::DrawImage: {
            const auto& draw = std::get<DrawAssetOp>(op.payload);
            ImageDraw image;
            image.rect = draw.rect;
            image.asset = draw.asset;
            image.raster_width = draw.raster_width;
            image.raster_height = draw.raster_height;
            image.scale = draw.scale;
            image.tint = draw.tint;
            image.decode_original = draw.aux.image.decode_original;
            image.fit = draw.aux.image.fit;
            image.position = draw.aux.image.position;
            sink.draw_image(image);
            break;
        }
        case PaintOp::Kind::DrawPath: {
            const auto& draw = std::get<DrawPathOp>(op.payload);
            if (draw.segments_index < paths.size()) {
                PathDraw path;
                path.rect = draw.rect;
                path.segments = paths[draw.segments_index];
                path.fill_rule = draw.fill_rule;
                path.fill = draw.fill;
                path.stroke_color = draw.stroke_color;
                path.stroke_width = draw.stroke_width;
                path.stroke_cap = draw.stroke_cap;
                path.stroke_join = draw.stroke_join;
                path.stroke_miter_limit = draw.stroke_miter_limit;
                path.path_id = draw.path_id;
                path.path_version = draw.path_version;
                sink.draw_path(path);
            }
            break;
        }
        case PaintOp::Kind::DrawTexture:
            sink.draw_texture(std::get<TextureDraw>(op.payload));
            break;
        case PaintOp::Kind::DrawBackdrop:
            sink.draw_backdrop(std::get<DrawBackdropOp>(op.payload).draw);
            break;
        case PaintOp::Kind::PopClip:
            sink.pop_clip();
            break;
        case PaintOp::Kind::PopTransform:
            sink.pop_transform();
            break;
        case PaintOp::Kind::PopLayer:
            sink.pop_layer();
            break;
        }
    }
}

} // namespace tessera::ui::paint
