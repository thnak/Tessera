// SPDX-License-Identifier: MIT

#include "external_texture_draw.hpp"
#include "image_filter.hpp"
#include "tessera/rendering/gpu/batched2d_renderer.hpp"
#include "tessera/rendering/image/image_resize.hpp"
#include "tessera/rendering/path/path_model.hpp"
#include "tessera/rendering/path/path_texture_cache.hpp"
#include "tessera/rendering/path/path_texture_key.hpp"
#include "tessera/rendering/path/svg_document_cache.hpp"
#include "tessera/rendering/path/svg_loader.hpp"
#include "tessera/rendering/path/svg_texture.hpp"
#include "tessera/ui/assets/asset_image.hpp"
#include "tessera/ui/assets/asset_svg.hpp"
#include "tessera/ui/paint/batched2d_sink.hpp"
#include "tessera/ui/paint/image_fit.hpp"
#include "tessera/ui/paint/vector_paint_override.hpp"
#include "tessera/ui/paint/vector_raster.hpp"
#include "tessera/ui/perf_counters.hpp"
#include "tessera/ui/text/text_renderer.hpp"
#include "tessera/ui/text/text_shaper.hpp"
#include "text_request_cache.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <vector>

namespace tessera::ui::paint {
namespace {

constexpr float kMinPixelSize = 1.0f;
constexpr float kMaxPixelSize = 4096.0f;
// The SVG decode API takes std::uint8_t spans; the bundle stores std::byte. char-like types may
// alias any object, so this is a view cast, not a copy.
[[nodiscard]] std::span<const std::uint8_t> as_u8(std::span<const std::byte> bytes) noexcept {
    return {reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size()};
}

// Enough for the distinct strings of a screenful or two; the least recently drawn run goes first.
constexpr std::size_t kShapeCacheEntries = 2048;

} // namespace

struct Batched2DSink::ShapeCache {
    detail::TextRequestCache<text::ShapedRun> runs{kShapeCacheEntries};
};

Batched2DSink::Batched2DSink(rendering::gpu::Batched2DRenderer& renderer,
                             text::TextRenderer* text_renderer, text::TextShaper* shaper,
                             VectorPaintConfig vector, ImagePaintConfig image)
    : renderer_(&renderer),
      text_renderer_(text_renderer),
      shaper_(shaper),
      shapes_(std::make_shared<ShapeCache>()),
      vector_(vector),
      image_(image) {}

void Batched2DSink::fill_rect(const rhi::Rect& rect, const rhi::Color& color) {
    renderer_->push_rect(rect, color);
}

void Batched2DSink::fill_rounded_rect(const rhi::Rect& rect, const rhi::Color& color,
                                      float radius) {
    renderer_->push_rounded_rect(rect, color, radius);
}

void Batched2DSink::fill_rounded_ring(const rhi::Rect& rect, const rhi::Color& color, float radius,
                                      float width) {
    renderer_->push_rounded_ring(rect, color, radius, width);
}

void Batched2DSink::fill_box_shadow(const BoxShadowDraw& draw) {
    if (draw.inset) {
        renderer_->push_inset_shadow(draw.box, draw.carve.rect, draw.color, draw.radius,
                                     draw.sigma);
        return;
    }
    renderer_->push_soft_shadow(draw.box, draw.carve.rect, draw.color, draw.radius, draw.sigma);
}

void Batched2DSink::push_clip(const RoundedClip& clip) {
    renderer_->push_clip(rendering::gpu::clip::RoundedRect{clip.rect, clip.top_left, clip.top_right,
                                                           clip.bottom_right, clip.bottom_left});
}

void Batched2DSink::push_shape_clip(const ShapeClipDraw& clip) {
    renderer_->push_clip_shape(rendering::gpu::clip::ShapeClip{clip.record, clip.vertices});
}

void Batched2DSink::pop_clip() {
    renderer_->pop_clip();
}

void Batched2DSink::push_transform(const rhi::Mat3& transform) {
    renderer_->push_transform(transform);
}

void Batched2DSink::pop_transform() {
    renderer_->pop_transform();
}

void Batched2DSink::begin_text_frame() {
    if (text_renderer_ != nullptr) {
        text_renderer_->begin_frame();
    }
}

bool Batched2DSink::supports_backdrop() const {
    return renderer_->glass_supported();
}

void Batched2DSink::draw_text(const TextDraw& run) {
    if (run.text.empty()) {
        return;
    }
    if (text_renderer_ == nullptr || shaper_ == nullptr) {
        // Paint-critical path: never throw out of a frame. A sink built without a text stack
        // paints no glyphs (the box/background still painted), counted like the vector/image
        // missing-resource no-ops above so the loss stays attributable.
        ++text_stats_.missing_resources;
        return;
    }

    text::TextStyle style;
    style.font_size = run.font_size;
    style.font_weight = run.font_weight;
    style.font_family = run.font_family;
    style.features = run.features;
    static const text::TextConstraints kNoConstraints{};
    const text::ShapedRun* cached = shapes_->runs.find(run.text, style, kNoConstraints);
    // One relaxed add per drawn run (Phase 1): is the 2048-entry shape cache hitting, or has it
    // thrashed past capacity (audit section 2 R5)? A miss shapes and inserts below.
    perf::bump(cached != nullptr ? perf::Counter::SinkShapeHit : perf::Counter::SinkShapeMiss);
    if (cached == nullptr) {
        cached =
            &shapes_->runs.insert(run.text, style, kNoConstraints, shaper_->shape(run.text, style));
    }
    const text::ShapedRun& shaped = *cached;
    if (shaped.glyphs.empty()) {
        return;
    }

    const float size = std::clamp(run.font_size, kMinPixelSize, kMaxPixelSize);
    const auto pixel_size = static_cast<std::uint16_t>(std::lround(size));
    // Wrapped lines carry an absolute baseline from the shared line-box layout; single-line runs
    // keep the previous top-aligned behavior.
    const float baseline = run.baseline.value_or(run.rect.y + shaped.ascent);
    // TextRenderer pushes textured quads through the same renderer: a texture change flushes the
    // current rect batch, and the active scissor/rounded-clip state applies to the glyphs.
    text_renderer_->draw(*renderer_, shaped, run.rect.x, baseline, pixel_size, run.color, run.lcd);
}

void Batched2DSink::draw_vector(const VectorDraw& draw) {
    if (draw.asset.empty() || draw.rect.width <= 0.0f || draw.rect.height <= 0.0f) {
        return;
    }
    if ((vector_.bundles == nullptr && vector_.bundle == nullptr) || vector_.documents == nullptr ||
        vector_.textures == nullptr) {
        // Documented no-op: a sink without vector resources (or a ThorVG-OFF build) paints the
        // node's box visuals only.
        ++vector_stats_.missing_resources;
        renderer_->note_layer_degraded();
        return;
    }

    // A configured composition is the whole lookup source; the single bundle stays the default for
    // one-bundle callers. Both are allocation-free value lookups over read-only tables.
    const auto asset = vector_.bundles != nullptr ? vector_.bundles->find(draw.asset)
                                                  : vector_.bundle->find(draw.asset);
    if (!asset.has_value()) {
        ++vector_stats_.missing_assets;
        renderer_->note_layer_degraded();
        return;
    }

    rhi::Color tint = draw.tint;
    tint.a = std::clamp(tint.a, 0.0f, 1.0f);
    if (tint.a <= 0.0f) {
        return;
    }

    // Decode once per asset content (keyed by hash inside SvgDocumentCache).
    const auto document =
        vector_.bundles != nullptr
            ? ui::assets::load_asset_svg(*vector_.bundles, draw.asset, *vector_.documents)
            : ui::assets::load_asset_svg(*vector_.bundle, draw.asset, *vector_.documents);
    if (!document.has_value()) {
        switch (document.error()) {
        case ui::assets::AssetSvgError::not_found:
        case ui::assets::AssetSvgError::invalid_name:
            ++vector_stats_.missing_assets;
            renderer_->note_layer_degraded();
            break;
        case ui::assets::AssetSvgError::backend_unavailable:
            ++vector_stats_.unavailable_backend;
            renderer_->note_layer_degraded();
            break;
        default:
            ++vector_stats_.failed_assets;
            renderer_->note_layer_degraded();
            break;
        }
        return;
    }

    const auto& decoded = **document;
    // One size/scale rule for GPU and CPU sinks (vector_raster.hpp): derived or explicit
    // device-pixel raster extents plus the uniform scale_milli. Nullopt means a degenerate request
    // -> no-op.
    const auto request =
        resolve_vector_raster(draw, decoded.width, decoded.height, vector_.device_scale);
    if (!request.has_value()) {
        return;
    }

    // One texture per (document content, raster scale). CSS paint overrides (issue #1883 slice 6)
    // derive a document with the overridden shape paint and fold the override identity into the
    // key, so distinct overrides never alias each other or the un-overridden document. With no
    // overrides the decoded document and key are exactly the pre-existing path.
    // A dash phase is per raster, not geometry: the document's encoded offsets are grounded and
    // the GPU document cache shares the encoding across phases (issue #1322).
    const std::array<float, 1> dash_phase_storage{draw.dash_offset};
    const std::span<const float> dash_phase =
        draw.dash.empty() ? std::span<const float>{} : std::span<const float>(dash_phase_storage);
    std::expected<rendering::path::CachedPathTexture, rendering::path::PathTextureError> texture;
    if (!has_vector_paint_overrides(draw)) {
        const rendering::path::SvgDocumentKey document_key =
            rendering::path::make_svg_document_key(as_u8(asset->bytes));
        const rendering::path::SvgTextureKey texture_key = rendering::path::make_svg_texture_key(
            document_key.content_hash, 0, decoded, request->scale_milli);
        texture = rendering::path::acquire_svg_texture(*vector_.textures, texture_key, decoded,
                                                       dash_phase);
    } else {
        const rendering::path::SvgDocumentKey document_key =
            rendering::path::make_svg_document_key(as_u8(asset->bytes));
        const rendering::path::SvgDocument derived = apply_vector_paint_overrides(decoded, draw);
        const rendering::path::SvgTextureKey texture_key = make_vector_override_texture_key(
            document_key.content_hash, draw, derived, request->scale_milli);
        texture = rendering::path::acquire_svg_texture(*vector_.textures, texture_key, derived,
                                                       dash_phase);
    }
    if (!texture.has_value()) {
        ++vector_stats_.failed_assets;
        renderer_->note_layer_degraded();
        return;
    }
    renderer_->push_texture(draw.rect, *texture->texture, {0.0f, 0.0f, 1.0f, 1.0f}, tint);
    ++vector_stats_.draws;
}

void Batched2DSink::draw_texture(const TextureDraw& draw) {
    if ((draw.texture == nullptr && draw.external == nullptr) || draw.rect.width <= 0.0f ||
        draw.rect.height <= 0.0f) {
        return;
    }
    rhi::Color tint = draw.tint;
    tint.a = std::clamp(tint.a, 0.0f, 1.0f);
    if (tint.a <= 0.0f) {
        return;
    }
    if (draw.external != nullptr) {
        (void)detail::push_external_texture(*renderer_, draw, tint);
        return;
    }
    renderer_->push_texture(draw.rect, *draw.texture, draw.uv, tint);
}

namespace {

[[nodiscard]] rendering::path::Rgba8 to_rgba8(const rhi::Color& color) noexcept {
    const auto byte = [](float channel) {
        return static_cast<std::uint8_t>(std::clamp(channel, 0.0f, 1.0f) * 255.0f + 0.5f);
    };
    return {byte(color.r), byte(color.g), byte(color.b), byte(color.a)};
}

// The texture cache's scale rule: the key carries the logical (CSS-pixel) box and its scale
// x1000, and the cache rasterizes geometry scaled by scale_milli/1000 into the device-pixel
// extent. Device scale outside (0, 64] falls back to 1x, matching the vector raster clamp's
// spirit without importing its document-aspect arithmetic.
[[nodiscard]] std::uint32_t scale_milli_for(float device_scale) noexcept {
    if (!(device_scale > 0.0f) || device_scale > 64.0f) {
        return 1000;
    }
    return static_cast<std::uint32_t>(std::llround(static_cast<double>(device_scale) * 1000.0));
}

// The geometry with its origin moved to the draw rect's top-left: the texture (and the CPU
// raster target) starts at (0, 0), while the draw's segments are absolute paint coordinates.
[[nodiscard]] std::vector<rendering::path::PathSegment> translated_segments(const PathDraw& draw) {
    std::vector<rendering::path::PathSegment> segments(draw.segments.begin(), draw.segments.end());
    for (rendering::path::PathSegment& segment : segments) {
        segment.p0.x -= draw.rect.x;
        segment.p0.y -= draw.rect.y;
        segment.p1.x -= draw.rect.x;
        segment.p1.y -= draw.rect.y;
        segment.p2.x -= draw.rect.x;
        segment.p2.y -= draw.rect.y;
    }
    return segments;
}

} // namespace

bool Batched2DSink::supports_path() const {
    return vector_.textures != nullptr;
}

void Batched2DSink::draw_path(const PathDraw& draw) {
    if (draw.rect.width <= 0.0f || draw.rect.height <= 0.0f || draw.segments.empty()) {
        return;
    }
    if (vector_.textures == nullptr) {
        ++path_stats_.missing_resources;
        renderer_->note_layer_degraded();
        return;
    }
    const bool paintable =
        (draw.fill.has_value() && draw.fill->a > 0.0f) ||
        (draw.stroke_width > 0.0f && draw.stroke_color.has_value() && draw.stroke_color->a > 0.0f);
    if (!paintable) {
        return;
    }
    rendering::path::PathShape shape;
    shape.path.segments = translated_segments(draw);
    shape.path.fill_rule = draw.fill_rule;
    if (draw.fill.has_value()) {
        shape.paint.fill = to_rgba8(*draw.fill);
    }
    if (draw.stroke_width > 0.0f && draw.stroke_color.has_value()) {
        rendering::path::StrokeStyle stroke;
        stroke.color = to_rgba8(*draw.stroke_color);
        stroke.width = draw.stroke_width;
        stroke.cap = draw.stroke_cap;
        stroke.join = draw.stroke_join;
        stroke.miter_limit = draw.stroke_miter_limit;
        shape.paint.stroke = stroke;
    }
    // Logical box + device scale, the vector draws' key rule: the cache rasterizes the translated
    // geometry at `scale` into a device-pixel texture, drawn back into `rect`.
    const float scale = vector_.device_scale > 0.0f ? vector_.device_scale : 1.0f;
    const std::uint32_t width = static_cast<std::uint32_t>(
        std::clamp(std::ceil(static_cast<double>(draw.rect.width)), 1.0, 16384.0));
    const std::uint32_t height = static_cast<std::uint32_t>(
        std::clamp(std::ceil(static_cast<double>(draw.rect.height)), 1.0, 16384.0));
    const std::uint32_t scale_milli = scale_milli_for(scale);
    const rendering::path::PathTextureKey key = rendering::path::make_path_texture_key(
        draw.path_id, draw.path_version, width, height, scale_milli, shape);
    const auto texture = vector_.textures->acquire(key, shape);
    if (!texture.has_value()) {
        ++path_stats_.failed;
        renderer_->note_layer_degraded();
        return;
    }
    renderer_->push_texture(draw.rect, *texture->texture, {0.0f, 0.0f, 1.0f, 1.0f},
                            rhi::Color{1.0f, 1.0f, 1.0f, 1.0f});
    ++path_stats_.draws;
}

bool Batched2DSink::supports_layers() const {
    return renderer_->layers_supported();
}

void Batched2DSink::push_layer(const LayerDraw& layer) {
    renderer_->push_layer(layer.box, layer.opacity, layer.filter, layer.blend);
}

void Batched2DSink::pop_layer() {
    renderer_->pop_layer();
}

bool Batched2DSink::retain_layer(const LayerRetention& retention) {
    return renderer_->retain_layer(retention.owner, retention.key, retention.clean);
}

void Batched2DSink::release_layer(std::uint64_t owner) {
    renderer_->release_retained_layer(owner);
}

bool Batched2DSink::begin_layer_mask() {
    return renderer_->begin_layer_mask();
}

void Batched2DSink::end_layer_mask() {
    renderer_->end_layer_mask();
}

bool Batched2DSink::begin_mask_layer(rendering::gpu::MaskCompositeOp op) {
    return renderer_->begin_mask_layer(op);
}

void Batched2DSink::end_mask_layer() {
    renderer_->end_mask_layer();
}

void Batched2DSink::draw_backdrop(const BackdropDraw& draw) {
    // The paint pass segments the frame at this call (glass-v1 section 4): everything before the
    // glass node is already recorded, so the renderer can break the pass here and read what the
    // frame holds. The renderer records copy -> horizontal blur -> vertical blur + composite on the
    // frame's own command list (see Batched2DRenderer::draw_backdrop), so this call never blocks.
    rendering::gpu::GlassBackdropDraw glass;
    glass.clip =
        rendering::gpu::clip::RoundedRect{draw.clip.rect, draw.clip.top_left, draw.clip.top_right,
                                          draw.clip.bottom_right, draw.clip.bottom_left};
    glass.sigma = draw.sigma;
    glass.opacity = draw.opacity;
    glass.saturate = draw.saturate;
    glass.brightness = draw.brightness;
    glass.contrast = draw.contrast;
    if (renderer_->draw_backdrop(glass)) {
        ++glass_stats_.draws;
        return;
    }
    // Bounded fallback (glass-v1 section 8): no glass pipelines, a frame target that cannot be
    // read, or the pool having no free target this frame. The node paints without the effect and
    // the draw is counted so a frame that silently paints no glass stays attributable.
    ++glass_stats_.unsupported;
    renderer_->note_layer_degraded();
}

} // namespace tessera::ui::paint
