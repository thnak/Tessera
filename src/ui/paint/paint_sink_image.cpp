// SPDX-License-Identifier: MIT
//
// Batched2DSink raster-image draws (D12, #1299, #1300): the source chain, the network pending state
// and its placeholder, and the decode -> texture -> quad attempt. Split from paint_sinks.cpp, which
// keeps the text, vector, box and layer forwards.

#include "image_filter.hpp"
#include "tessera/rendering/gpu/batched2d_renderer.hpp"
#include "tessera/rendering/image/image_resize.hpp"
#include "tessera/ui/assets/asset_image.hpp"
#include "tessera/ui/paint/async_image_decode.hpp"
#include "tessera/ui/paint/batched2d_sink.hpp"
#include "tessera/ui/paint/image_fit.hpp"
#include "tessera/ui/paint/image_src.hpp"
#include "tessera/ui/paint/remote_image.hpp"
#include "tessera/ui/paint/vector_raster.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string_view>

namespace tessera::ui::paint {

void Batched2DSink::draw_image(const ImageDraw& draw) {
    if (draw.rect.width <= 0.0f || draw.rect.height <= 0.0f) {
        return;
    }
    if (image_.decoded == nullptr || image_.textures == nullptr) {
        // Documented no-op: a sink without image resources paints the node's box visuals only.
        ++image_stats_.missing_resources;
        renderer_->note_layer_degraded();
        return;
    }
    if (draw.asset.empty() && draw.sources.empty()) {
        return;
    }
    // The chain (#1299 decision 5): the selected candidate (`draw.asset`) first, then the remaining
    // matching candidates in order. A single-source draw has an empty `sources`, so its chain is
    // the one asset -- exactly the pre-#1299 behaviour. A network candidate that is still loading
    // (#1300) ends the walk without a report: the placeholder shows, and the node is repainted when
    // the bytes arrive, so a later candidate is never drawn just because an earlier one is slow.
    const auto report = [&draw](ImageLoadOutcome outcome, std::size_t index) {
        if (draw.load_observer != nullptr) {
            draw.load_observer->on_image_load(ImageLoadReport{
                outcome, index,
                image_selection_key(draw.sources.data(), draw.sources.size(), draw.asset)});
        }
    };
    std::size_t selected = draw.sources.size();
    for (std::size_t index = 0; index < draw.sources.size(); ++index) {
        if (draw.sources[index].src == draw.asset) {
            selected = index;
            break;
        }
    }
    const ImageAttempt first = draw_image_attempt(draw, draw.asset);
    if (first == ImageAttempt::drawn) {
        ++image_stats_.draws;
        report(ImageLoadOutcome::loaded, selected < draw.sources.size() ? selected : 0);
        return;
    }
    if (first == ImageAttempt::pending) {
        draw_image_placeholder(draw);
        return;
    }
    for (std::size_t index =
             next_image_source_after(draw.sources.data(), draw.sources.size(), selected);
         index < draw.sources.size();
         index = next_image_source_after(draw.sources.data(), draw.sources.size(), index)) {
        const ImageAttempt attempt = draw_image_attempt(draw, draw.sources[index].src);
        if (attempt == ImageAttempt::drawn) {
            ++image_stats_.draws;
            report(ImageLoadOutcome::loaded, index);
            return;
        }
        if (attempt == ImageAttempt::pending) {
            draw_image_placeholder(draw);
            return;
        }
    }
    // Every candidate failed: the placeholder stays (an exhausted chain never decoded anything) and
    // `onError` fires once for this selection.
    draw_image_placeholder(draw);
    report(ImageLoadOutcome::exhausted, 0);
}

void Batched2DSink::draw_image_placeholder(const ImageDraw& draw) {
    // An embedded-asset placeholder (#1300) is drawn like any asset; the compiler accepts only a
    // project path there, so it never recurses into the network.
    if (!draw.placeholder_asset.empty() &&
        classify_image_src(draw.placeholder_asset) == ImageSrcKind::asset) {
        ImageDraw placeholder = draw;
        placeholder.sources = {};
        placeholder.remote = nullptr;
        if (draw_image_attempt(placeholder, draw.placeholder_asset) == ImageAttempt::drawn) {
            ++image_stats_.placeholders;
            return;
        }
    }
    if (draw.placeholder.has_value()) {
        rhi::Color color = *draw.placeholder;
        color.a = std::clamp(color.a * draw.tint.a, 0.0f, 1.0f);
        if (color.a > 0.0f) {
            fill_rect(draw.rect, color);
            ++image_stats_.placeholders;
        }
    }
}

Batched2DSink::ImageAttempt Batched2DSink::draw_image_attempt(const ImageDraw& draw,
                                                              std::string_view asset) {
    // Decode at the raster extent the draw will upload (issue #14): the explicit extents, else the
    // content box x scale. One extent given means the other is unknown, so the box is square.
    const rendering::image::DecodeTarget target = image_decode_target(draw, image_.device_scale);
    std::shared_ptr<const rendering::image::DecodedImage> decoded_image;
    // Off-thread decode (#1859): a decoded image is ready to upload; `pending` ends the attempt so
    // the draw's placeholder paints, and the decoder's completion wakes the repaint. `failed` is
    // the same outcome a synchronous decode error has.
    const auto request_async =
        [&](std::span<const std::uint8_t> bytes) -> std::optional<ImageAttempt> {
        const ImageDecodeResult result = image_.async->request(bytes, image_.limits, target);
        switch (result.state) {
        case ImageDecodeState::ready:
            decoded_image = result.image;
            return std::nullopt;
        case ImageDecodeState::pending:
        case ImageDecodeState::rejected:
            ++image_stats_.decode_pending;
            renderer_->note_layer_degraded();
            // Another size of this picture stands in until the wanted one lands.
            decoded_image = image_.decoded->largest(bytes, image_.limits);
            if (decoded_image != nullptr) {
                return std::nullopt;
            }
            return ImageAttempt::pending;
        case ImageDecodeState::failed:
            ++image_stats_.corrupted_assets;
            renderer_->note_layer_degraded();
            return ImageAttempt::failed;
        }
        return ImageAttempt::failed;
    };
    switch (classify_image_src(asset)) {
    case ImageSrcKind::network: {
        // A network source (#1300): the node's handle answers from the remote source's memory or
        // disk cache, or starts the fetch (a lazy image starts here, because the paint pass only
        // reaches nodes near the viewport). The bytes decode through the same cache as an asset,
        // keyed by content hash, so a URL and an asset with the same bytes share one raster.
        if (draw.remote == nullptr) {
            ++image_stats_.remote_failures;
            renderer_->note_layer_degraded();
            return ImageAttempt::failed;
        }
        const RemoteImageView view = draw.remote->resolve(asset);
        if (view.state == RemoteImageState::pending || view.state == RemoteImageState::idle) {
            ++image_stats_.remote_pending;
            renderer_->note_layer_degraded();
            return ImageAttempt::pending;
        }
        if (view.state == RemoteImageState::failed || view.bytes.empty()) {
            ++image_stats_.remote_failures;
            renderer_->note_layer_degraded();
            return ImageAttempt::failed;
        }
        if (image_.async != nullptr) {
            if (const auto early = request_async(view.bytes); early.has_value()) {
                return *early;
            }
            break;
        }
        auto decoded = image_.decoded->acquire(view.bytes, image_.limits, target);
        if (!decoded.has_value()) {
            ++image_stats_.corrupted_assets;
            renderer_->note_layer_degraded();
            return ImageAttempt::failed;
        }
        decoded_image = *std::move(decoded);
        break;
    }
    case ImageSrcKind::asset: {
        if (image_.bundle == nullptr) {
            ++image_stats_.missing_assets;
            renderer_->note_layer_degraded();
            return ImageAttempt::failed;
        }
        if (image_.async != nullptr) {
            const auto found = image_.bundle->find(asset);
            if (!found.has_value()) {
                ++image_stats_.missing_assets;
                renderer_->note_layer_degraded();
                return ImageAttempt::failed;
            }
            const std::span<const std::uint8_t> bytes(
                reinterpret_cast<const std::uint8_t*>(found->bytes.data()), found->bytes.size());
            if (const auto early = request_async(bytes); early.has_value()) {
                return *early;
            }
            break;
        }
        auto decoded = ui::assets::load_asset_image(*image_.bundle, asset, *image_.decoded,
                                                    image_.limits, target);
        if (!decoded.has_value()) {
            switch (decoded.error()) {
            case ui::assets::AssetImageError::not_found:
            case ui::assets::AssetImageError::invalid_name:
                ++image_stats_.missing_assets;
                break;
            default:
                ++image_stats_.corrupted_assets;
                break;
            }
            renderer_->note_layer_degraded();
            return ImageAttempt::failed;
        }
        decoded_image = *std::move(decoded);
        break;
    }
    case ImageSrcKind::empty:
    case ImageSrcKind::rejected:
        // The scheme rule (#1300 decision 1): `http:`, `file:`, `data:` and friends never load.
        ++image_stats_.missing_assets;
        renderer_->note_layer_degraded();
        return ImageAttempt::failed;
    }
    const std::shared_ptr<const rendering::image::DecodedImage>* decoded = &decoded_image;
    const auto request = resolve_image_raster(draw, (*decoded)->source_width,
                                              (*decoded)->source_height, image_.device_scale);
    if (!request.has_value()) {
        return ImageAttempt::failed;
    }
    rhi::Color tint = draw.tint;
    tint.a = std::clamp(tint.a, 0.0f, 1.0f);
    if (tint.a <= 0.0f) {
        return ImageAttempt::failed;
    }

    // The texture holds the decoded pixels at their own extent (#682): one upload per (content
    // hash, decoded extent, format, filter, levels), whatever raster extent a draw wants, so a
    // resize or a zoom inside a decode bucket re-uploads nothing and the CPU never resamples. The
    // draw maps the decoded pixels to the raster on the GPU.
    //
    // S8 rule, unchanged: a draw aligned 1:1 with the raster extent in device space is the
    // deterministic reference and samples nearest; every other draw samples linear. The aligned
    // draw goes through `push_texture_exact`, which applies the CPU resample rule in the shader, so
    // its pixels equal the old "resample on the CPU, then draw 1:1" bytes at every ratio (the
    // hardware nearest sampler would not: it picks the wrong neighbor on every pixel of a 2:1
    // downscale). A non-aligned draw samples the decoded texture linearly, with a mip chain when it
    // minifies (RHI 1.6); the key carries the level count because the sampler's LOD range is fixed
    // at creation. `device_scale` is the factor that chose the raster extent, so the comparison is
    // against the pixels the draw actually covers (the frame's adaptive render-scale factor is not
    // visible to the sink, exactly as it is not visible to the raster size rule).
    const float device_scale = image_.device_scale;
    const rhi::Rect device_rect{draw.rect.x * device_scale, draw.rect.y * device_scale,
                                draw.rect.width * device_scale, draw.rect.height * device_scale};
    // object-fit placement (issue #1311): where the decoded raster lands and which part of it is
    // sampled. `fill`/`contain`/`cover` all fill the box for the cull/filter arithmetic below (the
    // quad covers the box); `none` is the intrinsic size, centred, and may overhang (the box
    // clips). The placement is resolved against the raster extent, so the sample/filter choice
    // matches the pixels actually drawn.
    ObjectPosition position =
        draw.position; // px offsets are CSS px; the placement runs in device px
    position.x.px *= device_scale;
    position.y.px *= device_scale;
    const ImagePlacement fitted =
        image_fit_placement(device_rect, static_cast<float>((*decoded)->source_width),
                            static_cast<float>((*decoded)->source_height), draw.fit,
                            1.0f / (device_scale > 0.0f ? device_scale : 1.0f), position);
    if (!fitted.visible) {
        return ImageAttempt::failed;
    }
    // An explicit uv (ADR-135 slice 17) replaces the whole fit placement: the caller owns both
    // the sample window and the destination (a pattern cell must fill its clipped rect exactly,
    // not letterbox through contain). The fitted visibility above still gates degenerate draws.
    ImagePlacement placement = fitted;
    if (draw.uv) {
        placement.uv = *draw.uv;
        placement.dest = device_rect;
    }
    // A window into the texture, from the caller's uv or from the fit's own crop (`cover`).
    const rhi::Rect& window = placement.uv;
    const bool uv_is_partial = window.x > 0.0f || window.y > 0.0f ||
                               window.x + window.width < 1.0f || window.y + window.height < 1.0f;
    const rhi::Rect dest_rect = placement.dest;
    const rhi::Extent2D raster{request->raster_width, request->raster_height};
    const rhi::Filter filter = image_filter_for_draw(dest_rect, raster, dest_rect.x, dest_rect.y);
    // The exact (nearest, resampled-in-shader) path samples the WHOLE texture, so a partial uv
    // must take the regular uv quad even at an otherwise aligned ratio.
    const bool exact = filter == rhi::Filter::Nearest && !uv_is_partial;
    const bool mips = image_.textures->supports_mipmaps();
    const rhi::Extent2D source{(*decoded)->width, (*decoded)->height};
    const std::uint32_t levels = exact ? 1U : image_levels_for_draw(device_rect, source, mips);
    auto texture = image_.textures->acquire(
        **decoded,
        rendering::image::ImageTextureKey{(*decoded)->content_hash, source.width, source.height,
                                          image_.texture_format, filter, levels});
    if (!texture.has_value() &&
        texture.error() == rendering::image::ImageTextureError::entry_too_large) {
        // A decode too big to keep (a huge original drawn small) falls back to the old route: a
        // raster-sized texture, resampled once on the CPU, which fits where the original does not.
        texture = image_.textures->acquire(
            **decoded,
            rendering::image::ImageTextureKey{
                (*decoded)->content_hash, raster.width, raster.height, image_.texture_format,
                filter, exact ? 1U : image_levels_for_draw(device_rect, raster, mips)});
    }
    if (!texture.has_value()) {
        ++image_stats_.texture_failures;
        renderer_->note_layer_degraded();
        return ImageAttempt::failed;
    }
    // The quad is in draw-space pixels (the renderer applies content_scale_x_/y_), the placement's
    // dest is in device pixels, so convert back to the draw's coordinate space for the engine.
    const float inverse_scale = device_scale > 0.0f ? 1.0f / device_scale : 1.0f;
    const rhi::Rect dest_draw{dest_rect.x * inverse_scale, dest_rect.y * inverse_scale,
                              dest_rect.width * inverse_scale, dest_rect.height * inverse_scale};
    if (exact) {
        renderer_->push_texture_exact(dest_draw, *texture->texture, tint);
    } else {
        renderer_->push_texture(dest_draw, *texture->texture, placement.uv, tint);
    }
    return ImageAttempt::drawn;
}

} // namespace tessera::ui::paint
