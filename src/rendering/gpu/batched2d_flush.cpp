// SPDX-License-Identifier: MIT

// The flush of `Batched2DRenderer`: uploads the staged vertices and records one draw per batch,
// with only the state that changed since the batch before it. Split out of batched2d_renderer.cpp,
// which is at its size budget.

#include "batch_state_cache.hpp"
#include "tessera/rendering/gpu/batched2d_renderer.hpp"

namespace tessera::rendering::gpu {

void Batched2DRenderer::flush() {
    if (!in_frame_ || vertices_.staged_vertices() == 0) {
        return;
    }

    flush_batch(BatchSplitReason::Flush);

    // Append after whatever earlier flushes of this frame wrote: their draws are recorded but not
    // executed yet, so overwriting offset 0 would change what they draw.
    const VertexArena::Span span = vertices_.upload();
    commands_->bind_vertex_buffer(*span.buffer);
    const std::uint32_t base = span.base_vertex;

    std::uint32_t emitted_draws = 0;
    // The pipeline the command list actually has bound. A glass composite records its own pipeline
    // in the middle of the frame's pass, so the renderer cannot assume `pipeline_` is current; it
    // tracks what it last bound itself and rebinds when that is not what the batch needs.
    // `bind_frame_state` and `resume_pass` reset this to null because they bind outside this
    // function.
    rhi::Pipeline* bound_pipeline = bound_pipeline_;
    if (damage_regions_.empty()) {
        // A batch records only the state that changed since the previous batch of this flush
        // (batch_state_cache.hpp); a pipeline switch forgets it.
        detail::BatchStateCache state;
        for (const Batch& batch : batches_) {
            rhi::Pipeline* const before = bound_pipeline;
            bind_batch_pipeline(batch, bound_pipeline);
            // An external quad pushes its own constants and takes the texture slot, so nothing the
            // batches around it set is shared with it.
            const bool external = batch.external != kNoExternalQuad;
            if (bound_pipeline != before || external) {
                state.invalidate();
            }
            if (state.scissor_changed(batch.scissor)) {
                commands_->set_scissor(batch.scissor);
            } else {
                ++split_stats_.state_skipped;
            }
            if (state.clip_changed(batch.clip_state)) {
                update_push_constants(batch.clip_state);
            } else {
                ++split_stats_.state_skipped;
            }
            if (state.textures_changed(batch.texture, batch.texture_array)) {
                bind_batch_textures(batch);
            } else {
                ++split_stats_.state_skipped;
            }
            state.note(batch.scissor, batch.clip_state, batch.texture, batch.texture_array);
            if (external) {
                state.invalidate();
            }
            commands_->draw(batch.vertex_count, base + batch.first_vertex);
            ++emitted_draws;
        }
    } else {
        // Replay each batch once per damage region. Regions are disjoint, so a pixel is never
        // blended twice even when several regions intersect the same batch.
        for (const Batch& batch : batches_) {
            bool state_bound = false;
            for (const rhi::Scissor& region : damage_regions_) {
                const rhi::Scissor clipped = rhi::intersect(batch.scissor, region);
                if (clipped.width == 0 || clipped.height == 0) {
                    continue;
                }
                if (!state_bound) {
                    bind_batch_pipeline(batch, bound_pipeline);
                    update_push_constants(batch.clip_state);
                    bind_batch_textures(batch);
                    state_bound = true;
                }
                commands_->set_scissor(clipped);
                commands_->draw(batch.vertex_count, base + batch.first_vertex);
                ++emitted_draws;
            }
        }
    }

    bind_batch_pipeline(Batch{}, bound_pipeline);
    // Remember what the command list has bound, so the next flush does not rebind needlessly and
    // does not assume the frame pipeline is current after a glass composite.
    bound_pipeline_ = bound_pipeline;
    draw_calls_ += emitted_draws;
    vertices_.clear();
    batches_.clear();
    current_batch_ = Batch{scissor_, current_texture_, clips_.index(), 0, 0};
}

} // namespace tessera::rendering::gpu
