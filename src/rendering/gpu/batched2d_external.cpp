// SPDX-License-Identifier: MIT

// The external-texture quad of the batched 2D renderer (RHI 1.37, issue #1302): a decoder's or
// camera's texture drawn with the clip, transform, opacity and blend rules of every other quad. An
// NV12 texture draws with the `batched2d_nv12` program and its conversion in the push constants.

#include "tessera/rendering/gpu/batched2d_renderer.hpp"
#include "tessera/rendering/gpu/yuv_conversion.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace tessera::rendering::gpu {
namespace {

// SMPTE ST 2084, light in cd/m2 to signal.
[[nodiscard]] double pq_signal(double nits) noexcept {
    const double y = std::pow(nits / 10000.0, 0.1593017578125);
    return std::pow((0.8359375 + 18.8515625 * y) / (1.0 + 18.6875 * y), 78.84375);
}

} // namespace

ToneCurve tone_curve(float nits) noexcept {
    constexpr double kWhite = 203.0; // BT.2408 HDR reference white, shown as SDR white
    const double peak =
        nits > 0.0f ? std::clamp(static_cast<double>(nits), kWhite, 10000.0) : 1000.0;
    const double peak_pq = pq_signal(peak);
    const double max_lum = pq_signal(kWhite) / peak_pq;
    return {static_cast<float>(peak), static_cast<float>(peak_pq), static_cast<float>(max_lum),
            static_cast<float>(1.5 * max_lum - 0.5)};
}

void Batched2DRenderer::set_nv12_pipeline(rhi::Pipeline* pipeline) {
    if (pipeline != nullptr && !pipeline->samples_nv12()) {
        throw std::invalid_argument("set_nv12_pipeline: the pipeline does not sample NV12");
    }
    external_.nv12_pipeline = pipeline;
}

bool Batched2DRenderer::push_external_texture(const rhi::Rect& rect,
                                              const rhi::ExternalTexture& texture,
                                              const rhi::Rect& uv, rhi::Color color,
                                              QuarterTurn turn) {
    const bool nv12 = rhi::is_yuv_format(texture.format());
    if (!in_frame_ || (nv12 && external_.nv12_pipeline == nullptr)) {
        return false;
    }
    const auto index = static_cast<std::uint32_t>(external_.quads.size());
    external_.quads.push_back(
        ExternalQuad{&texture,
                     {std::min(uv.x, uv.x + uv.width), std::min(uv.y, uv.y + uv.height),
                      std::max(uv.x, uv.x + uv.width), std::max(uv.y, uv.y + uv.height)}});
    external_.emitting = index;
    // Corners run clockwise, so a clockwise turn brings each one's predecessor to its place.
    external_.corner_shift = (4U - static_cast<std::uint32_t>(turn)) & 3U;
    quad_pipeline_ = nv12 ? external_.nv12_pipeline : nullptr;
    emit_quad(rect, uv, color, 0.0f, 2.0f, white_texture_);
    quad_pipeline_ = nullptr;
    external_.emitting = kNoExternalQuad;
    external_.corner_shift = 0;
    if (current_batch_.external != index) {
        external_.quads.pop_back(); // culled: nothing will sample the texture
        return false;
    }
    flush_batch(BatchSplitReason::Texture);
    // Declared here and not only by the bind: a damage region can still drop the draw, and the
    // caller's acquire/release edges need a list that carries them either way.
    commands_->use_external_texture(texture);
    return true;
}

void Batched2DRenderer::begin_external_batch() {
    flush_batch(BatchSplitReason::Texture);
    current_batch_.pipeline = quad_pipeline_;
    current_batch_.texture_array = false;
    current_batch_.external = external_.emitting;
}

void Batched2DRenderer::bind_external_batch(const Batch& batch) {
    const ExternalQuad& quad = external_.quads[batch.external];
    if (rhi::is_yuv_format(quad.texture->format())) {
        Nv12PushConstants push;
        clips_.pack_push_constants(batch.clip_state, extent_, aa_radius(), push.base);
        push.set_color(quad.texture->color(), quad.texture->format());
        push.uv_bounds = quad.uv_bounds;
        commands_->push_constants(&push, sizeof(push));
    }
    commands_->bind_external_texture(0, *quad.texture);
}

} // namespace tessera::rendering::gpu
