// SPDX-License-Identifier: MIT

// The external-texture quad of the batched 2D renderer (RHI 1.37, issue #1302): a decoder's or
// camera's texture drawn with the clip, transform, opacity and blend rules of every other quad. An
// NV12 texture draws with the `batched2d_nv12` program and its conversion in the push constants.

#include "tessera/rendering/gpu/batched2d_renderer.hpp"
#include "tessera/rendering/gpu/yuv_conversion.hpp"

#include <algorithm>
#include <stdexcept>

namespace tessera::rendering::gpu {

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
    const bool nv12 = texture.format() == rhi::ExternalTextureFormat::Nv12;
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
    if (quad.texture->format() == rhi::ExternalTextureFormat::Nv12) {
        Nv12PushConstants push;
        clips_.pack_push_constants(batch.clip_state, extent_, aa_radius(), push.base);
        push.set_color(quad.texture->color());
        push.uv_bounds = quad.uv_bounds;
        commands_->push_constants(&push, sizeof(push));
    }
    commands_->bind_external_texture(0, *quad.texture);
}

} // namespace tessera::rendering::gpu
