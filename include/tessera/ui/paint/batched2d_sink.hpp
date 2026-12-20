// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/image/image_decode_cache.hpp"
#include "tessera/rendering/image/image_texture_cache.hpp"
#include "tessera/rendering/path/path_texture_cache.hpp"
#include "tessera/rendering/path/svg_document_cache.hpp"
#include "tessera/ui/assets/asset_bundle.hpp"
#include "tessera/ui/assets/asset_bundle_compose.hpp"
#include "tessera/ui/paint/paint_sink.hpp"

#include <cstdint>
#include <memory>
#include <string_view>

namespace tessera::rendering::gpu {
class Batched2DRenderer;
} // namespace tessera::rendering::gpu

namespace tessera::ui::text {
class TextRenderer;
class TextShaper;
} // namespace tessera::ui::text

namespace tessera::ui::paint {

class AsyncImageDecoder;

// Vector-paint resources for Batched2DSink. All pointers are BORROWED and must outlive the sink:
// the composition root (frame/app code or a test) owns the embedded bundle and both caches.
//
// Ownership/lifetime rules:
// - `bundle` must be the generated AssetBundle for this app; names are looked up per draw.
// - `bundles` is the alternative when the app has more than one bundle (a generated vector bundle
//   plus the project manifest bundle). When set it is the lookup source and `bundle` is ignored;
//   precedence is ComposedAssetBundle's first-bundle-wins order. The composition borrows an array
//   of AssetBundle values, so the array, the bundles and `bundles` itself must outlive the sink.
//   Wiring it once here is the whole per-app integration: PaintData and the RHI are unchanged.
// - `documents` caches decoded SVG documents by content hash; safe to share across sinks/frames.
// - `textures` caches uploaded document textures (one per document/size/scale). It polls the RHI
//   device for D7 loss, so the caller must call `notify_device_lost()` before `Device::recover()`
//   (the same rule as any PathTextureCache owner). Eviction parks the texture until the frame
//   owner calls `end_frame()` on the cache after the frame's commands were submitted, so a frame
//   may draw more distinct assets than the cache holds. With more than one frame in flight, call
//   `end_frame()` only once the older frames have finished (or size the cache to keep their assets
//   resident); the parking lot is bounded and overflow is destroyed early.
// - `texture_format` must match the destination color space: UNORM targets keep the raster bytes
//   (deterministic goldens), sRGB targets need R8G8B8A8Srgb so sampling/target encoding round-trips
//   (D2).
// - With any pointer null (or in a ThorVG-OFF build) vector draws become documented no-ops; the
//   rest of the paint pass is unaffected.
struct VectorPaintConfig {
    const ui::assets::AssetBundle* bundle = nullptr;
    rendering::path::SvgDocumentCache* documents = nullptr;
    rendering::path::PathTextureCache* textures = nullptr;
    float device_scale = 1.0f;
    rendering::rhi::TextureFormat texture_format = rendering::rhi::TextureFormat::R8G8B8A8Unorm;
    // Ordered composition of several bundles; takes precedence over `bundle` when non-null. Use it
    // when the generated vector bundle and the project manifest bundle are separate values. It is
    // last so existing positional aggregate initialization of this config stays source-compatible.
    const ui::assets::ComposedAssetBundle* bundles = nullptr;
};

// Raster-image resources for Batched2DSink (D12). Borrowed pointers, same lifetime rules as
// VectorPaintConfig: the composition root owns the bundle and both caches. `texture_format` must
// also be set on the cache config and must match the destination color space (authored sRGB images:
// UNORM for UNORM targets, sRGB for sRGB targets so sampling/target encoding round-trips).
struct ImagePaintConfig {
    // May be null for an app with network images only (#1300): asset sources then fail as missing.
    const ui::assets::AssetBundle* bundle = nullptr;
    rendering::image::ImageDecodeCache* decoded = nullptr;
    rendering::image::ImageTextureCache* textures = nullptr;
    float device_scale = 1.0f;
    rendering::image::ImageLimits limits{};
    rendering::rhi::TextureFormat texture_format = rendering::rhi::TextureFormat::R8G8B8A8Unorm;
    // Optional off-thread decode (issue #1859). When set, a cache miss posts the decode and the
    // draw paints its placeholder until the completion stores it; null keeps the synchronous
    // decode. Owned by the composition root (the `ImageStack`), must outlive the sink.
    AsyncImageDecoder* async = nullptr;
};

// Counting outcomes for raster-image draws. Missing/corrupt assets are documented no-ops.
struct ImagePaintStats {
    std::uint64_t draws = 0;
    std::uint64_t missing_assets = 0;
    std::uint64_t corrupted_assets = 0;
    std::uint64_t missing_resources = 0;
    std::uint64_t texture_failures = 0;
    std::uint64_t remote_pending = 0;  // a network source with no bytes yet (#1300)
    std::uint64_t remote_failures = 0; // a network source that failed or had no handle
    std::uint64_t placeholders = 0;    // placeholder draws (colour or embedded asset)
    // Decode misses painted as a placeholder while the off-thread decode runs (#1859). Bounded by
    // the decoder's pending bound; the completion wakes a frame that draws the image.
    std::uint64_t decode_pending = 0;
};

// Counting outcomes for text draws with no text stack configured. `draw_text` on a sink built
// without a `TextRenderer`/`TextShaper` paints no glyphs - a counted no-op, never an exception
// out of the paint pass (frame-critical code must not throw).
struct TextPaintStats {
    std::uint64_t missing_resources = 0;
};

// Counting outcomes for tests/diagnostics. A vector draw either draws one textured quad or is a
// silent no-op (missing asset, unsupported/malformed asset, backend unavailable, or no resources).
struct VectorPaintStats {
    std::uint64_t draws = 0;
    std::uint64_t missing_assets = 0;
    std::uint64_t unavailable_backend = 0;
    std::uint64_t failed_assets = 0;
    std::uint64_t missing_resources = 0;
};

// Counting outcomes for glass backdrop draws. `draws` counts the composites the renderer executed
// (copy -> blur -> composite recorded this frame); `unsupported` counts the ones it could not
// apply - a renderer without glass pipelines, a frame target that cannot be read, or the bounded
// blur-target pool with no free target this frame (docs/design/gpu/offscreen-layers.md section 5.3,
// glass-v1 section 8). Counting the fallback keeps a frame that paints no glass attributable
// instead of looking like a stylesheet bug.
struct GlassPaintStats {
    std::uint64_t draws = 0;
    std::uint64_t unsupported = 0;
};

// Counting outcomes for path draws (issue #1723). `draws` counts the textured quads issued;
// `missing_resources` counts builds with no path texture cache (a documented no-op, like a
// resource-less vector draw); `failed` counts invalid geometry or a refused raster/upload.
struct PathPaintStats {
    std::uint64_t draws = 0;
    std::uint64_t missing_resources = 0;
    std::uint64_t failed = 0;
};

// Forwards paint commands to the batched 2D renderer. Deliberately not a backend adapter: the
// renderer already owns the only GPU seam (rhi::CommandList), so this header stays free of
// Vulkan/WebGPU includes.
//
// Text (D9): draw_text shapes the UTF-8 run with the supplied TextShaper and draws it through the
// existing TextRenderer/glyph-atlas path. Fonts/atlases are owned by the caller; pass both pointers
// to enable text and call `begin_text_frame()` once per painted frame (atlas frame bookkeeping).
// With either pointer null, `draw_text` is a counted no-op (`TextPaintStats`): it paints no glyphs
// and never throws, so a frame can never be aborted mid-paint by a misconfigured sink.
//
// Vectors: draw_vector decodes the embedded asset through SvgDocumentCache (decode once, keyed by
// content hash), rasterizes/uploads through PathTextureCache (one texture per document/size/scale)
// and draws it as one textured quad with the resolved tint. Missing assets are a no-op (see
// VectorPaintStats); nothing throws.
class Batched2DSink final : public PaintSink {
public:
    explicit Batched2DSink(rendering::gpu::Batched2DRenderer& renderer,
                           text::TextRenderer* text_renderer = nullptr,
                           text::TextShaper* shaper = nullptr, VectorPaintConfig vector = {},
                           ImagePaintConfig image = {});

    void fill_rect(const rhi::Rect& rect, const rhi::Color& color) override;
    void fill_rounded_rect(const rhi::Rect& rect, const rhi::Color& color, float radius) override;
    void fill_rounded_ring(const rhi::Rect& rect, const rhi::Color& color, float radius,
                           float width) override;
    [[nodiscard]] bool supports_box_shadow() const override {
        return true;
    }
    void fill_box_shadow(const BoxShadowDraw& draw) override;
    void fill_linear_gradient(const GradientDraw& draw) override;
    void fill_radial_gradient(const RadialGradientDraw& draw) override;
    void fill_conic_gradient(const ConicGradientDraw& draw) override;
    void push_clip(const RoundedClip& clip) override;
    void pop_clip() override;
    [[nodiscard]] bool supports_shape_clip() const override {
        return true;
    }
    void push_shape_clip(const ShapeClipDraw& clip) override;
    [[nodiscard]] bool supports_transform() const override {
        return true;
    }
    void push_transform(const rhi::Mat3& transform) override;
    void pop_transform() override;
    void draw_text(const TextDraw& run) override;
    void draw_vector(const VectorDraw& draw) override;
    void draw_image(const ImageDraw& draw) override;
    // Caller-owned texture as one quad (chart surfaces, canvas mode (b)); a null texture or
    // empty tint draws nothing. Always honored: this sink has the RHI renderer behind it.
    [[nodiscard]] bool supports_texture() const override {
        return true;
    }
    void draw_texture(const TextureDraw& draw) override;
    // Path draws (issue #1723) rasterize through the same PathTextureCache as vectors (one texture
    // per path_id/version/size/scale; the frame owner flushes GPU rasters before submitting, as it
    // already does for vectors). True only with a texture cache configured.
    [[nodiscard]] bool supports_path() const override;
    void draw_path(const PathDraw& draw) override;
    void draw_backdrop(const BackdropDraw& draw) override;
    // True when the renderer behind this sink can execute a backdrop composite (glass pipelines and
    // an enabled blur-target pool). A sink without them paints the node without the effect, which
    // is the documented CPU-reference behavior of glass-v1 section 9.
    [[nodiscard]] bool supports_backdrop() const override;
    // Isolated layers (issue #227): true when the renderer has the composite pipeline and the
    // offscreen pool. A layer the renderer cannot isolate on a given frame paints flat, scaled by
    // its opacity, so a producer may rely on this for the whole frame.
    [[nodiscard]] bool supports_layers() const override;
    void push_layer(const LayerDraw& layer) override;
    void pop_layer() override;
    // Retained layers (issue #617): true when the renderer holds this layer's pixels. Image and
    // glass draws that could not complete tell the renderer, so such a layer is not kept.
    [[nodiscard]] bool retain_layer(const LayerRetention& retention) override;
    void release_layer(std::uint64_t owner) override;
    // Masks the innermost layer (issue #617): true when the renderer opened the mask target.
    [[nodiscard]] bool begin_layer_mask() override;
    void end_layer_mask() override;
    // One non-`add` mask layer, drawn into its own target and combined once (section 5.2e).
    [[nodiscard]] bool begin_mask_layer(rendering::gpu::MaskCompositeOp op) override;
    void end_mask_layer() override;

    // Forwards to TextRenderer::begin_frame. Call once per painted frame before any draw_text so
    // atlas pages are not evicted while still referenced by this frame.
    void begin_text_frame();

    // The window's device scale changes with its monitor, so the vector raster extent follows it
    // per frame instead of being fixed when the sink was built.
    void set_vector_device_scale(float device_scale) {
        vector_.device_scale = device_scale;
    }
    [[nodiscard]] const TextPaintStats& text_stats() const {
        return text_stats_;
    }
    [[nodiscard]] const VectorPaintStats& vector_stats() const {
        return vector_stats_;
    }
    [[nodiscard]] const ImagePaintStats& image_stats() const {
        return image_stats_;
    }
    [[nodiscard]] const GlassPaintStats& glass_stats() const {
        return glass_stats_;
    }
    [[nodiscard]] const PathPaintStats& path_stats() const {
        return path_stats_;
    }

private:
    // One decode -> texture -> draw attempt for `asset` (#1299 fallback chain): `drawn` when the
    // draw was issued; `failed` when the source is missing/corrupt/too big/rejected, which lets
    // draw_image advance to the next matching candidate; `pending` when a network source (#1300)
    // has no bytes yet, which ends the walk and shows the placeholder.
    enum class ImageAttempt : std::uint8_t { drawn, failed, pending };
    [[nodiscard]] ImageAttempt draw_image_attempt(const ImageDraw& draw, std::string_view asset);
    // The `placeholder` of a draw whose chain did not paint: an embedded asset, else a colour.
    void draw_image_placeholder(const ImageDraw& draw);
    rendering::gpu::Batched2DRenderer* renderer_ = nullptr;
    text::TextRenderer* text_renderer_ = nullptr;
    text::TextShaper* shaper_ = nullptr;
    // Shaped runs of the text drawn so far: a repaint (a hover, a live tick) re-issues every
    // visible run, and HarfBuzz would shape each again. Defined in paint_sinks.cpp.
    struct ShapeCache;
    std::shared_ptr<ShapeCache> shapes_;
    TextPaintStats text_stats_;
    VectorPaintConfig vector_;
    VectorPaintStats vector_stats_;
    ImagePaintConfig image_;
    ImagePaintStats image_stats_;
    GlassPaintStats glass_stats_;
    PathPaintStats path_stats_;
};

} // namespace tessera::ui::paint
